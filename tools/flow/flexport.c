/* SPDX-License-Identifier: MPL-2.0
 * flexport: a flowwave project (.flw: fm1_slots.py pull flow N, or the simulator's <data>/flow/songN.flw) to
 *   flexport strudel FILE.flw [OUT.js]            the whole project as one Strudel program (paste it into strudel.cc)
 *   flexport midi FILE.flw OUT.mid [--bars N]     a Standard MIDI File: a track a line, as the FM-1 plays it (N bars; default:
 *                                                 the song once when it is on, else the longest chain, at least 4)
 *   flexport count FILE.flw BARS                  each line's notes in BARS bars (the tests: against Strudel's own count)
 *   flexport random SEED OUT.flw                  a random project (the tests)
 * The MIDI is the scheduler's own output (tools/flow/flow_render.c's way): velocities, nudges, conditions, chances, holds, the
 * song. Synth lines on channels 1-4 (their instrument), drum lines on channel 10 (General MIDI drums). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fl_graph.h"
#include "fl_sched.h"
#include "fl_save.h"

static FlProject proj, one;
static FlSched sch;

static int load(const char *path, FlProject *p)
{
    static uint8_t buf[FL_SAVE_MAX + 16];
    FILE *f = fopen(path, "rb");
    size_t n;
    int rc;
    if (!f) { fprintf(stderr, "flexport: %s: cannot open\n", path); return -1; }
    n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    if ((rc = fl_load_mem(p, buf, (uint32_t)n)) != FL_LOAD_OK) { fprintf(stderr, "flexport: %s: not a flowwave project (%d)\n", path, rc); return -1; }
    return 0;
}

static int line_used(const FlProject *p, int i)
{
    int k;
    for (k = 0; k < FL_PIECES; k++) if (!fl_piece_empty(&p->line[i], &p->line[i].piece[k])) return 1;
    return 0;
}

/* ---- Strudel ---- */

static const char *const SYNTH[FL_INSTR] = {"sawtooth", "square", "triangle", "sine"};   /* (stand-ins for Fune's engines) */

static int strudel(const FlProject *p, FILE *o)
{
    static char code[16384];
    int i, any = 0;
    fprintf(o, "// flowwave project, exported by flexport.\n");
    fprintf(o, "// %d BPM: a cycle is one bar of four beats. The sounds are Strudel's stand-ins for flowwave's instruments;\n", p->bpm);
    fprintf(o, "// velocities, nudges, locks and MOTION are flowwave's own and are not in this code.\n");
    fprintf(o, "setcpm(%d/4)\n\nstack(\n", p->bpm);
    for (i = 0; i < FL_LINES; i++) {
        const FlLine *l = &p->line[i];
        if (!line_used(p, i)) continue;
        fl_project_line_code(p, i, code, (int)sizeof code, FL_CODE_STRUDEL);
        fprintf(o, "  // line %d: %s on instrument %d%s\n", i + 1, fl_kind_name(l->kind), l->inst + 1, l->mute ? " (muted)" : "");
        if (l->kind == FK_BEAT) fprintf(o, "  %s%s,\n", l->mute ? "// " : "", code);
        else fprintf(o, "  %s%s.s(\"%s\"),\n", l->mute ? "// " : "", code, SYNTH[l->inst % FL_INSTR]);
        any = 1;
    }
    if (!any) fprintf(o, "  silence,\n");
    fprintf(o, ")\n");
    return 0;
}

/* ---- the scheduler, offline ---- */

#define RATE 48000u
typedef struct { uint32_t tick; uint8_t st, a, b; } MEv;
static MEv *ev;
static size_t nev, cap;
static int cur_line, cur_ch, cur_drum;
static double ticks_per_frame;
static long counted;
static const uint8_t GM[FL_LANES] = {36, 38, 42, 46, 39, 45, 50, 37};   /* BD SD CH OH CP LT HT RIM */

static void push(uint32_t t, int st, int a, int b)
{
    if (nev == cap) { cap = cap ? cap * 2 : 1024; ev = realloc(ev, cap * sizeof *ev); if (!ev) { fprintf(stderr, "flexport: out of memory\n"); exit(1); } }
    ev[nev].tick = t; ev[nev].st = (uint8_t)st; ev[nev].a = (uint8_t)a; ev[nev].b = (uint8_t)b; nev++;
}
static void note(void *ctx, int t, int n, int vel, int on)
{
    const uint32_t tick = (uint32_t)((double)sch.firing * ticks_per_frame + 0.5);
    (void)t;
    if (on) counted++;
    if (!ctx) return;   /* (only counted) */
    if (cur_drum) {
        if (!on || n < 0 || n >= FL_LANES) return;
        push(tick, 0x99, GM[n], vel);
        push(tick + 12, 0x89, GM[n], 0);   /* (a hit: let go a 32nd later) */
        return;
    }
    push(tick, (on ? 0x90 : 0x80) | cur_ch, n & 127, on ? vel : 0);
}
static void render(void *ctx, uint32_t off, uint32_t n) { (void)ctx; (void)off; (void)n; }

/* line i alone (the others muted), for `bars` bars, through the scheduler; its notes into ev (rec) or only counted */
static long run_line(const FlProject *p, int i, int bars, int rec)
{
    const uint32_t per_bar = (uint32_t)((uint64_t)RATE * 240u / p->bpm);
    uint64_t done = 0, total = (uint64_t)per_bar * (uint64_t)bars;
    int k;
    memcpy(&one, p, sizeof one);
    for (k = 0; k < FL_LINES; k++) if (k != i) one.line[k].mute = 1;
    counted = 0;
    nev = 0;
    cur_line = i; cur_drum = p->line[i].kind == FK_BEAT; cur_ch = p->line[i].inst % FL_INSTR;
    fl_sched_init(&sch, RATE, note, rec ? (void *)1 : NULL);
    sch.bpm = p->bpm;
    if (fl_sched_publish(&sch, &one, NULL) != 0) fprintf(stderr, "flexport: line %d did not compile whole\n", i + 1);
    sch.playing = 1;
    while (done < total) {
        const uint32_t blk = total - done < 480 ? (uint32_t)(total - done) : 480u;
        fl_sched_pump(&sch, NULL);
        fl_sched_block(&sch, blk, render, NULL);
        done += blk;
    }
    sch.playing = 0;
    fl_sched_pump(&sch, NULL);   /* (stopped: what still sounds let go) */
    fl_sched_block(&sch, 480, render, NULL);
    return counted;
}

static int default_bars(const FlProject *p)
{
    int i, b = 4;
    if (fl_song_active(p)) return fl_song_total(p);
    for (i = 0; i < FL_LINES; i++) if (p->line[i].nchain > b) b = p->line[i].nchain;
    return b;
}

static int cmp_ev(const void *x, const void *y)
{
    const MEv *a = x, *b = y;
    if (a->tick != b->tick) return a->tick < b->tick ? -1 : 1;
    return ((a->st & 0xF0) == 0x80 ? 0 : 1) - ((b->st & 0xF0) == 0x80 ? 0 : 1);   /* (offs before ons at one time) */
}

static void be32(FILE *o, uint32_t v) { fputc((int)(v >> 24), o); fputc((int)(v >> 16 & 255), o); fputc((int)(v >> 8 & 255), o); fputc((int)(v & 255), o); }
static int vlq(uint8_t *b, uint32_t v)
{
    uint8_t t[5];
    int n = 0, k = 0;
    t[n++] = (uint8_t)(v & 127);
    while (v >>= 7) t[n++] = (uint8_t)((v & 127) | 128);
    while (n) b[k++] = t[--n];
    return k;
}
static void track(FILE *o, const uint8_t *d, uint32_t n) { fputs("MTrk", o); be32(o, n); fwrite(d, 1, n, o); }

#define PPQ 96
static int midi(const FlProject *p, const char *path, int bars)
{
    static uint8_t t[1 << 22];
    FILE *o = fopen(path, "wb");
    uint32_t n, us = (uint32_t)(60000000u / p->bpm);
    int i, ntr = 1;
    if (!o) { fprintf(stderr, "flexport: %s: cannot write\n", path); return 1; }
    for (i = 0; i < FL_LINES; i++) ntr += line_used(p, i);
    fputs("MThd", o); be32(o, 6); fputc(0, o); fputc(1, o); fputc(0, o); fputc(ntr, o); fputc(0, o); fputc(PPQ, o);
    n = 0;   /* the tempo track */
    t[n++] = 0; t[n++] = 0xFF; t[n++] = 0x51; t[n++] = 3; t[n++] = (uint8_t)(us >> 16); t[n++] = (uint8_t)(us >> 8); t[n++] = (uint8_t)us;
    t[n++] = 0; t[n++] = 0xFF; t[n++] = 0x58; t[n++] = 4; t[n++] = 4; t[n++] = 2; t[n++] = 24; t[n++] = 8;
    t[n++] = 0; t[n++] = 0xFF; t[n++] = 0x2F; t[n++] = 0;
    track(o, t, n);
    ticks_per_frame = (double)PPQ * p->bpm / 60.0 / RATE;
    for (i = 0; i < FL_LINES; i++) {
        char name[48];
        uint32_t last = 0;
        size_t k;
        int len;
        if (!line_used(p, i)) continue;
        run_line(p, i, bars, 1);
        qsort(ev, nev, sizeof *ev, cmp_ev);
        {   /* a note still held at the end: let go there (no stuck notes) */
            static int depth[16][128];
            const uint32_t end = (uint32_t)((double)bars * PPQ * 4 + 0.5);
            size_t m, n0 = nev;
            memset(depth, 0, sizeof depth);
            for (m = 0; m < n0; m++) {
                const int ch = ev[m].st & 15;
                if ((ev[m].st & 0xF0) == 0x90) depth[ch][ev[m].a]++;
                else if (depth[ch][ev[m].a] > 0) depth[ch][ev[m].a]--;
            }
            for (m = 0; m < 16 * 128; m++)
                while (depth[m / 128][m % 128]-- > 0) push(end > (nev ? ev[n0 - 1].tick : 0) ? end : ev[n0 - 1].tick, 0x80 | (int)(m / 128), (int)(m % 128), 0);
        }
        n = 0;
        len = snprintf(name, sizeof name, "line %d %s", i + 1, fl_kind_name(p->line[i].kind));
        t[n++] = 0; t[n++] = 0xFF; t[n++] = 0x03; t[n++] = (uint8_t)len; memcpy(t + n, name, (size_t)len); n += (uint32_t)len;
        for (k = 0; k < nev && n < sizeof t - 16; k++) {
            n += (uint32_t)vlq(t + n, ev[k].tick - last);
            last = ev[k].tick;
            t[n++] = ev[k].st; t[n++] = ev[k].a; t[n++] = ev[k].b;
        }
        t[n++] = 0; t[n++] = 0xFF; t[n++] = 0x2F; t[n++] = 0;
        track(o, t, n);
        fprintf(stderr, "line %d: %zu events\n", i + 1, nev);
    }
    if (fclose(o) != 0) { fprintf(stderr, "flexport: %s: write failed\n", path); return 1; }
    fprintf(stderr, "%s: %d bars at %d BPM\n", path, bars, p->bpm);
    return 0;
}

/* ---- the tests' helpers ---- */

static uint32_t rng = 1;
static int rnd(int n) { rng = rng * 1664525u + 1013904223u; return (int)((rng >> 8) % (uint32_t)n); }
static void random_project(FlProject *p)
{
    int i, k, j;
    fl_project_init(p);
    p->bpm = (uint16_t)(80 + rnd(80));
    for (i = 0; i < FL_LINES; i++) {
        FlLine *l = &p->line[i];
        l->mute = (uint8_t)(rnd(6) == 0);
        if (!rnd(3)) l->level = (uint8_t)(5 * (4 + rnd(16)));   /* (a LEVEL: .gain) */
        l->nchain = (uint8_t)(1 + rnd(4));
        for (k = 0; k < l->nchain; k++) l->chain[k] = (uint8_t)rnd(3);
        if (i == 2 && rnd(2)) l->kind = FK_CHORD;   /* (chords, and line 4 sometimes following them) */
        if (i == 3 && p->line[2].kind == FK_CHORD && rnd(2)) { fl_xf_init(&l->xf[l->nxf], FK_VOICE); l->xf[l->nxf++].p[2] = 3; }
        if (rnd(3) == 0) { l->nxf = 1; fl_xf_init(&l->xf[0], rnd(2) ? FK_FAST : FK_PLY); }
        if (rnd(3) == 0) { fl_xf_init(&l->xf[l->nxf], FK_GATE); l->xf[l->nxf++].p[0] = (int8_t)(1 + rnd(40)); }
        if (rnd(3) == 0) continue;   /* (an empty line) */
        for (k = 0; k < 3; k++) {
            FlPiece *pc = &l->piece[k];
            pc->len = (uint8_t)(rnd(3) ? 16 : 4 + rnd(12));
            for (j = 0; j < FL_LANES; j++) pc->lane[j] = (uint16_t)(rnd(2) ? 0 : rnd(65536));
            for (j = 0; j < FL_STEPS; j++) {
                FlStep *st = &pc->step[j];
                if (rnd(3)) continue;
                st->on = 1; st->deg = (int8_t)rnd(10);
                if (!rnd(5)) st->ratchet = (uint8_t)(2 + rnd(2));
                if (!rnd(8)) st->len = (uint8_t)(2 + rnd(15));
                if (!rnd(6)) st->chord[0] = (int8_t)(2 + rnd(3));
                if (!rnd(6)) st->cond = (uint8_t)(1 + rnd(FL_CONDS - 1));
            }
        }
    }
    if (rnd(3) == 0) {   /* a song of two scenes */
        p->scene[0].used = 1; memset(p->scene[0].hold, FL_HOLD_NONE, sizeof p->scene[0].hold);
        p->scene[1].used = 1; p->scene[1].mute = (uint8_t)rnd(256); memset(p->scene[1].hold, FL_HOLD_NONE, sizeof p->scene[1].hold);
        p->song[0].scene = 0; p->song[0].bars = (uint8_t)(1 + rnd(3));
        p->song[1].scene = 1; p->song[1].bars = (uint8_t)(1 + rnd(3));
        p->nsong = 2; p->song_on = 1;
    }
}
static void put_file(void *ctx, const uint8_t *b, uint32_t n) { fwrite(b, 1, n, (FILE *)ctx); }

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "strudel")) {
        FILE *o = stdout;
        int rc;
        if (load(argv[2], &proj)) return 1;
        if (argc >= 4 && !(o = fopen(argv[3], "w"))) { fprintf(stderr, "flexport: %s: cannot write\n", argv[3]); return 1; }
        rc = strudel(&proj, o);
        if (o != stdout) fclose(o);
        return rc;
    }
    if (argc >= 4 && !strcmp(argv[1], "midi")) {
        int bars;
        if (load(argv[2], &proj)) return 1;
        bars = default_bars(&proj);
        if (argc >= 6 && !strcmp(argv[4], "--bars")) bars = atoi(argv[5]);
        if (bars < 1 || bars > 1024) { fprintf(stderr, "flexport: --bars 1..1024\n"); return 1; }
        return midi(&proj, argv[3], bars);
    }
    if (argc >= 4 && !strcmp(argv[1], "count")) {
        int i, bars = atoi(argv[3]);
        if (load(argv[2], &proj)) return 1;
        for (i = 0; i < FL_LINES; i++)
            if (line_used(&proj, i) && !proj.line[i].mute) printf("%d %ld\n", i + 1, run_line(&proj, i, bars, 0));   /* (a muted line: commented out in the Strudel too) */
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "random")) {
        FILE *o = fopen(argv[3], "wb");
        FlSink k = {put_file, NULL, 0, 0};
        if (!o) return 1;
        rng = (uint32_t)strtoul(argv[2], NULL, 10) * 2654435761u + 1u;
        random_project(&proj);
        k.ctx = o;
        fl_save(&proj, &k);
        return fclose(o) != 0;
    }
    fprintf(stderr, "usage: flexport strudel FILE.flw [OUT.js] | midi FILE.flw OUT.mid [--bars N] | count FILE.flw BARS | random SEED OUT.flw\n");
    return 2;
}
