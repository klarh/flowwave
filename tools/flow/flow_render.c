/* SPDX-License-Identifier: MPL-2.0
 * flow_render: Flow through Fune's real audio, as the FM-1 runs it, offline. The audio interrupt's 256-frame halves at
 * 44117 Hz, rendered with k_audio_render_s32 in the scheduler's slices; the main loop's pump and k_audio_sync between, at a
 * jittered main-loop period. A scenario of edits while playing (the user's: track 4's steps turned on one by one).
 * Logs every note the scheduler sends and checks them: notes held too long (stuck), notes struck again too soon (a buzz),
 * offs without ons; writes a WAV to listen to.
 *
 *   flow_render [OUT.wav] [--loop-ms N]     (N: the main loop's longest pass, default 80) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kreisel.h"
#include "kreisel_audio.h"
#include "fl_sched.h"

#define RATE 44117u
#define HALF 256u
#define SECONDS 22
#define STOP_AT 16     /* PLAY pressed again here: the rest should fall silent */

static KApp app;
static KAudio audio;
static FlSched sched;
static FlProject proj;
static uint64_t now_frame;

typedef struct { uint64_t on_frame; int n; } Held;
static Held held[FL_TRACKS][128];
static int bad, ons[FL_TRACKS], offs[FL_TRACKS], max_poly[FL_TRACKS], poly[FL_TRACKS];
static uint64_t last_on[FL_TRACKS][128];
static int fast_retrig, stuck, stray_off;
static int32_t stopped_peak;

static void note(void *ctx, int t, int n, int vel, int on)
{
    (void)ctx;
    k_audio_note(&audio, t, n, vel, on);
    if (on) {
        if (held[t][n].n == 0) held[t][n].on_frame = sched.firing;
        if (last_on[t][n] && sched.firing - last_on[t][n] < RATE / 50u) {   /* the same note again inside 20 ms */
            if (fast_retrig++ < 10) printf("  retrigger: track %d note %d after %llu frames\n", t + 1, n,
                                           (unsigned long long)(sched.firing - last_on[t][n]));
        }
        last_on[t][n] = sched.firing;
        ons[t]++;
        if (!held[t][n].n) { held[t][n].n = 1; if (++poly[t] > max_poly[t]) max_poly[t] = poly[t]; }   /* (Fune: one voice a pitch, restarted) */
    } else {
        if (!held[t][n].n) { stray_off++; return; }
        held[t][n].n = 0; offs[t]++; poly[t]--;
    }
}

static void render(void *ctx, uint32_t off, uint32_t n) { k_audio_render_s32(&audio, (int32_t *)ctx + 2u * off, n); }

static void wav_header(FILE *f, uint32_t frames)
{
    const uint32_t bytes = frames * 4u, r = RATE, br = RATE * 4u;
    const uint16_t fmt = 1, ch = 2, ba = 4, bits = 16;
    const uint32_t riff = 36u + bytes, sixteen = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sixteen, 4, 1, f);
    fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&r, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f);
    fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
}

static int drum_engine(void)
{
    int e;
    for (e = 0; e < k_engine_count(); e++) if (k_engine_at(e)->drum) return e;
    return -1;
}

int main(int argc, char **argv)
{
    const char *out = "build/flow_render.wav";
    uint32_t loop_ms = 80, next_loop = 0, rng = 12345u, edits = 0;
    static int32_t buf[HALF * 2];
    FILE *f;
    int i, t, k;
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--loop-ms") && i + 1 < argc) loop_ms = (uint32_t)atoi(argv[++i]);
        else out = argv[i];
    k_init(&app);
    fl_project_init(&proj);
    for (t = 0; t < FL_TRACKS; t++)   /* (as fl_ui's out_follow: a BEAT on a drum engine, a PAD on a synth) */
        if (proj.track[t].chain[0].kind == FK_BEAT) k_track_engine(&app, t, drum_engine());
        else if (k_engine_at(app.sound[t])->drum) k_track_engine(&app, t, 0);
    k_audio_init(&audio, RATE);
    k_audio_sync(&audio, &app);
    fl_sched_init(&sched, RATE, note, NULL);
    fl_sched_publish(&sched, &proj, NULL);
    sched.playing = 1;
    f = fopen(out, "wb");
    if (!f) { perror(out); return 1; }
    wav_header(f, SECONDS * RATE / HALF * HALF);
    for (uint64_t blk = 0; blk < (uint64_t)SECONDS * RATE / HALF; blk++) {
        const uint32_t ms = (uint32_t)(now_frame * 1000u / RATE);
        if (ms >= next_loop) {   /* a main-loop pass: edits (track 4, a step every 400 ms from 3 s), the pump, the sync */
            const uint32_t step = ms >= 3000u ? (ms - 3000u) / 400u : 0u;
            if (ms >= 3000u && step < 16u && step + 1u > edits) {
                proj.track[3].chain[0].u.step[step].on = 1;
                proj.track[3].chain[0].u.step[step].deg = (int8_t)(step % 7);
                fl_sched_publish(&sched, &proj, NULL);
                edits = step + 1u;
            }
            if (ms >= STOP_AT * 1000u) sched.playing = 0;
            fl_sched_pump(&sched, NULL);
            k_audio_sync(&audio, &app);
            rng = rng * 1103515245u + 12345u;
            next_loop = ms + 5u + (rng >> 16) % loop_ms;   /* (5 ms .. loop_ms: a redraw or not) */
        }
        fl_sched_block(&sched, HALF, render, buf);
        now_frame += HALF;
        for (i = 0; i < (int)(HALF * 2); i++) { const int16_t s16 = (int16_t)(buf[i] >> 8); fwrite(&s16, 2, 1, f); }
        if (now_frame > (STOP_AT + 3u) * (uint64_t)RATE)   /* 3 s after the stop: the loudest sample */
            for (i = 0; i < (int)(HALF * 2); i++) { const int32_t a = buf[i] < 0 ? -buf[i] : buf[i]; if (a > stopped_peak) stopped_peak = a; }
        for (t = 0; t < FL_TRACKS; t++)   /* stuck: a synth note held over a cycle (2 s at 120 BPM) */
            for (k = 0; k < 128; k++)
                if (held[t][k].n && now_frame - held[t][k].on_frame > 2u * RATE && !k_engine_at(app.sound[t])->drum) {
                    if (stuck++ < 10) printf("  stuck: track %d note %d since %.2f s\n", t + 1, k, held[t][k].on_frame / (double)RATE);
                    held[t][k].on_frame = now_frame;   /* (reported once a cycle) */
                }
    }
    fclose(f);
    for (t = 0; t < FL_TRACKS; t++)
        printf("track %d: %d ons, %d offs, most at once %d\n", t + 1, ons[t], offs[t], max_poly[t]);
    printf("retriggers < 20 ms: %d, stuck: %d, offs without ons: %d, dropped: %u, late: %u, longest pump gap %u ms -> %s\n",
           fast_retrig, stuck, stray_off, sched.dropped, sched.late, sched.gap_max_ms, out);
    printf("stopped (3 s after): peak %.1f dBFS\n", stopped_peak ? 20.0 * __builtin_log10(stopped_peak / 4194304.0) : -999.0);
    bad = fast_retrig || stuck || stray_off || sched.dropped || stopped_peak > 4194304 / 1000;   /* (-60 dBFS) */
    return bad;
}
