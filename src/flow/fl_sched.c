/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the scheduler */
#include <string.h>
#include <math.h>
#include "fl_sched.h"

#define SLICE 32u           /* frames between the notes' checks (0.7 ms at 44.1 kHz) */
#define GATE 0.9            /* a note sounds for this much of its whole */

void fl_sched_init(FlSched *s, uint32_t rate, FlNoteFn note, void *ctx)
{
    memset(s, 0, sizeof *s);
    s->rate = rate ? rate : 44100;
    s->bpm = 120;
    s->live = 0;
    s->pending = -1;
    s->prog[0].out[0].root = s->prog[0].out[1].root = s->prog[0].out[2].root = s->prog[0].out[3].root = -1;
    s->shown_pos = -1;
    s->note = note;
    s->ctx = ctx;
}

int fl_sched_publish(FlSched *s, const FlProject *p, void (*lock)(int on))
{
    int f, r;
    if (lock) lock(1);
    for (f = 0; f < 3 && (f == s->live || f == s->pending); f++) {}
    if (lock) lock(0);
    r = fl_compile(p, &s->prog[f]);   /* (the audio never reads the free one) */
    if (lock) lock(1);
    s->bpm = p->bpm;
    if (s->running) s->pending = f;   /* at the next cycle */
    else { s->live = f; s->pending = -1; }
    if (lock) lock(0);
    return r;
}

static void queue(FlSched *s, uint64_t frame, int track, int note, int vel, int on)
{
    FlEv *e;
    if (s->nev >= FL_QUEUE) { s->dropped++; return; }
    e = &s->ev[s->nev++];
    e->frame = frame; e->track = (uint8_t)track; e->note = (int16_t)note; e->vel = (uint8_t)vel; e->on = (uint8_t)on;
}

/* fire what is due by `upto` (all of it with upto ~0): offs first, so a note struck again on the same frame sounds */
static void fire(FlSched *s, uint64_t upto)
{
    int pass, i;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < s->nev;) {
            FlEv *e = &s->ev[i];
            if (e->frame <= upto && e->on == pass) {
                uint8_t *h = &s->held[e->track][e->note & 127];
                if (e->on) { if (*h < 255) (*h)++; }
                else if (*h) (*h)--;
                else { s->ev[i] = s->ev[--s->nev]; continue; }   /* (its on never sounded) */
                s->firing = e->frame;
                s->note(s->ctx, e->track, e->note, e->vel, e->on);
                s->ev[i] = s->ev[--s->nev];
            } else i++;
        }
}

static void query(FlSched *s, int64_t q0, int64_t q1, double cps)
{
    const FlProgram *pg = &s->prog[s->live];
    const FSpan span = {fr_make(q0, FL_GRID), fr_make(q1, FL_GRID)};
    const double fpc = (double)s->rate / cps;   /* frames a cycle */
    int t, i;
    for (t = 0; t < FL_TRACKS; t++) {
        const FlOut *o = &pg->out[t];
        FArena a = {s->scratch, 0, (int)(sizeof s->scratch / sizeof *s->scratch), 0};
        if (o->root < 0) continue;
        if (fl_query(&pg->pool, o->root, span, &a) < 0) s->dropped++;
        for (i = 0; i < a.n; i++) {
            const FHap *h = &a.h[i];
            double on, len;
            uint64_t f;
            int note;
            if (!h->has_whole || !fr_eq(h->part.b, h->whole.b)) continue;   /* (a fragment: its onset was in another span) */
            note = fl_out_note(o, h->v);
            if (note < 0) continue;
            on = (fr_to_d(h->whole.b) - s->pos) * fpc;
            f = s->frame + (uint64_t)(on > 0 ? floor(on + 0.5) : 0);
            queue(s, f, t, note, h->v.vel ? h->v.vel : 100, 1);
            if (!o->drum) {
                len = fr_to_d(fr_sub(h->whole.e, h->whole.b)) * fpc * GATE;
                queue(s, f + (uint64_t)(len < 1 ? 1 : len), t, note, 0, 0);
            }
        }
    }
}

void fl_sched_block(FlSched *s, uint32_t frames, FlRenderFn render, void *rctx)
{
    uint32_t off;
    if (s->playing && !s->running) {   /* start: from the top */
        s->running = 1; s->pos = 0; s->q = 0; s->nev = 0;
        s->base_frame = s->frame; s->base_pos = 0; s->base_bpm = s->bpm;
        if (s->pending >= 0) { s->live = s->pending; s->pending = -1; }
    } else if (!s->playing && s->running) {   /* stop: every note let go */
        int t, k;
        s->nev = 0;
        for (t = 0; t < FL_TRACKS; t++)
            for (k = 0; k < 128; k++)
                while (s->held[t][k]) { s->held[t][k]--; s->firing = s->frame; s->note(s->ctx, t, k, 0, 0); }
        s->running = 0;
        s->shown_pos = -1;
    }
    if (s->running) {
        const uint16_t bpm = s->bpm ? s->bpm : 120;
        const double cps = bpm / 240.0;
        double end;
        if (bpm != s->base_bpm) { s->base_frame = s->frame; s->base_pos = s->pos; s->base_bpm = bpm; }   /* (a new tempo from here) */
        end = s->base_pos + (double)(s->frame + frames - s->base_frame) * cps / (double)s->rate;
        const int64_t qe = (int64_t)ceil(end * FL_GRID);
        while (s->q < qe) {
            const int64_t c = s->q / FL_GRID, next = (c + 1) * FL_GRID, q1 = qe < next ? qe : next;
            if (s->q == c * FL_GRID && s->pending >= 0) { s->live = s->pending; s->pending = -1; }   /* a cycle starts: the edit lands */
            query(s, s->q, q1, cps);
            s->q = q1;
        }
        for (off = 0; off < frames; off += SLICE) {
            const uint32_t n = frames - off < SLICE ? frames - off : SLICE;
            fire(s, s->frame + off);
            render(rctx, off, n);
        }
        s->frame += frames;
        s->pos = end;
        s->shown_pos = end;
    } else {
        render(rctx, 0, frames);
        s->frame += frames;
    }
}
