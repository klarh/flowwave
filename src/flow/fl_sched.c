/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the scheduler (fl_sched.h: the main loop queries ahead, the audio only sends what is due) */
#include <string.h>
#include "fl_sched.h"

#define SLICE 32u           /* frames between the notes' checks (0.7 ms at 44.1 kHz; Fune's control block is 32 too) */
#define CHUNK (FL_GRID / 16)   /* the most one query spans (a 16th of a cycle) */
#define MOD_FRAMES 256u     /* motion sent this often (5 ms at 48 kHz) */

void fl_sched_init(FlSched *s, uint32_t rate, FlNoteFn note, void *ctx)
{
    int t;
    memset(s, 0, sizeof *s);
    s->rate = rate ? rate : 44100;
    s->bpm = 120;
    s->live = 0;
    s->pending = -1;
    s->land_q = -1;
    s->quant = FL_GRID;
    for (t = 0; t < FL_LINES; t++) s->prog[0].out[t].root = s->prog[1].out[t].root = -1;
    for (t = 0; t < FL_INSTR; t++) s->last[t].line = FL_LINE_NONE;
    s->shown_q = -1;
    s->note = note;
    s->ctx = ctx;
}

int fl_sched_publish_q(FlSched *s, const FlProject *p, int32_t quant)
{
    const int f = !s->live;   /* (the other one; a pending one not yet live is replaced) */
    int r;
    r = fl_compile(p, &s->prog[f]);
    s->proj = p;
    s->bpm = p->bpm;   /* (a 16-bit store: the audio reads it whole) */
    if (quant <= 0) quant = FL_GRID;
    if (s->running) {   /* at the next boundary (fl_sched_pump): the sooner of this one's and one already waiting */
        if (s->pending >= 0 && s->quant < quant) quant = s->quant;
        s->pending = f; s->quant = quant; s->land_q = -1;
    } else { s->live = f; s->pending = -1; s->land_q = -1; }
    return r;
}

int fl_sched_publish(FlSched *s, const FlProject *p, void (*lock)(int on))
{
    (void)lock;
    return fl_sched_publish_q(s, p, FL_GRID);
}

static void lk(void (*lock)(int), int on) { if (lock) lock(on); }

/* every synth note sounding: its end, now (the caller keeps the audio out) */
static void release_all(FlSched *s)
{
    int t, k;
    for (t = 0; t < FL_INSTR; t++)
        for (k = 0; k < 128; k++)
            if (s->held[t][k]) { s->held[t][k] = 0; s->firing = s->frame; s->note(s->ctx, t, k, 0, 0); }
}

/* the step a tag names (piece * 16 + step + 1 of `line`); NULL: none */
static const FlStep *tag_step(const FlSched *s, int line, int tag)
{
    if (!tag || !s->proj || line >= FL_LINES) return NULL;
    return &s->proj->line[line].piece[((tag - 1) / FL_STEPS) % FL_PIECES].step[(tag - 1) % FL_STEPS];
}

/* ---- the main loop's half ---- */

/* the notes with onsets in [q0, q1) (grid units, inside one cycle) into `stage`; returns how many */
static int query(FlSched *s, int64_t q0, int64_t q1)
{
    const FlProgram *pg = &s->prog[s->live];
    const FSpan span = {fr_make(q0, FL_GRID), fr_make(q1, FL_GRID)};
    int t, i, n = 0;
    for (t = 0; t < FL_LINES; t++) {
        const FlOut *o = &pg->out[t];
        FArena a = {s->scratch, 0, (int)(sizeof s->scratch / sizeof *s->scratch), 0};
        if (o->root < 0) continue;
        if (fl_query(&pg->pool, o->root, span, &a) < 0) s->dropped++;
        for (i = 0; i < a.n; i++) {
            const FHap *h = &a.h[i];
            FlAhead *e;
            int note;
            if (!h->has_whole || !fr_eq(h->part.b, h->whole.b)) continue;   /* (a fragment: its onset was in another span) */
            note = fl_out_note(o, h->v);
            if (note < 0) continue;
            if (n >= FL_SCRATCH) { s->dropped++; continue; }
            e = &s->stage[n++];
            e->t = fr_to_d(h->whole.b);
            e->len = o->drum ? 0.f : (float)(fr_to_d(fr_sub(h->whole.e, h->whole.b)) *   /* (its gate: the line's GATE, and MOTION on it) */
                                             (s->proj ? fl_line_gate(&s->proj->line[t], e->t) : FL_GATE_DEFAULT) / 100.0);
            e->track = o->inst; e->note = (int16_t)note; e->vel = (uint8_t)(h->v.vel ? h->v.vel : 100);
            e->drum = o->drum; e->line = (uint8_t)t; e->tag = h->v.tag; e->nud = 0;
            {
                const FlStep *st = tag_step(s, t, h->v.tag);   /* (the step's velocity and nudge, read as it is queried) */
                if (st && st->ex) { e->vel = (uint8_t)fl_vel_value(fl_step_vel(st)); e->nud = (int8_t)fl_step_nudge(st); }
            }
            if (s->proj && s->proj->line[t].level < 100) {   /* (its LEVEL: none at 0) */
                const int v = e->vel * s->proj->line[t].level / 100;
                if (v <= 0) { n--; continue; }
                e->vel = (uint8_t)v;
            }
        }
    }
    return n;
}

/* query on to `upto` cycles (no further than the room in `ahead` allows) */
static void fill(FlSched *s, double upto, void (*lock)(int on))
{
    const int64_t qe = (int64_t)fl_ceil(upto * FL_GRID);
    while (s->q < qe) {
        const int64_t c = s->q / FL_GRID, next = fl_mul64(c + 1, FL_GRID);
        int64_t q1 = s->q + CHUNK;
        int n, i, ok;
        if (q1 > next) q1 = next;
        if (s->pending >= 0 && s->land_q >= 0) {
            if (s->q >= s->land_q) { s->live = s->pending; s->pending = -1; s->land_q = -1; }   /* the boundary: the edit lands */
            else if (q1 > s->land_q) q1 = s->land_q;
        }
        n = query(s, s->q, q1);
        lk(lock, 1);
        ok = n <= FL_AHEAD_N - s->nahead;
        if (ok) for (i = 0; i < n; i++) s->ahead[s->nahead++] = s->stage[i];
        lk(lock, 0);
        if (!ok) return;   /* full: again on the next pump (the audio takes some meanwhile) */
        s->q = q1;
    }
}

void fl_sched_pump(FlSched *s, void (*lock)(int on))
{
    const uint16_t bpm = s->bpm ? s->bpm : 120;
    uint64_t frame;
    uint32_t gap, ms;
    double pos, ahead;
    lk(lock, 1);
    frame = s->frame; pos = s->pos;   /* (64-bit and double: read whole, under the lock) */
    lk(lock, 0);
    gap = s->pump_frame && frame > s->pump_frame ? (uint32_t)(frame - s->pump_frame) : 0;
    s->pump_frame = frame;
    s->gap_frames = gap > s->gap_frames ? gap : s->gap_frames - (s->gap_frames >> 6);   /* (a slow decay: ~64 pumps) */
    ms = (uint32_t)((uint64_t)gap * 1000u / s->rate);
    if (ms > s->gap_max_ms) s->gap_max_ms = ms;
    ms = (uint32_t)((uint64_t)s->gap_frames * 2000u / s->rate);   /* twice the recent gaps */
    if (ms < FL_AHEAD_MS) ms = FL_AHEAD_MS;
    if (ms > FL_AHEAD_MAX_MS) ms = FL_AHEAD_MAX_MS;
    ahead = (double)ms * bpm / 240000.0;   /* in cycles */

    if (s->playing && !s->running) {   /* start, from the top: queried before the audio sees it running */
        if (s->pending >= 0) { s->live = s->pending; s->pending = -1; s->land_q = -1; }
        s->q = 0; s->nahead = 0;
        fill(s, ahead, NULL);   /* (the audio does not touch `ahead` while not running) */
        lk(lock, 1);
        s->pos = 0; s->base_pos = 0; s->base_frame = s->frame; s->base_bpm = bpm;
        s->running = 1;
        lk(lock, 0);
        return;
    }
    if (!s->playing && s->running) {   /* stop: every note let go */
        lk(lock, 1);
        s->running = 0;
        s->nev = 0; s->nahead = 0;
        release_all(s);
        s->shown_q = -1;
        lk(lock, 0);
        return;
    }
    if (!s->running) return;
    if (s->pending >= 0) {   /* an edit: if its boundary is already queried, back to it (nothing of it is due yet) */
        lk(lock, 1);
        if (s->land_q < 0) {   /* the next boundary from where the audio is now (under the lock: it cannot move on meanwhile) */
            const int64_t now = (int64_t)fl_ceil(s->pos * FL_GRID), qt = s->quant;
            s->land_q = fl_mul64((now + qt - 1) / qt, qt);
        }
        if (s->q > s->land_q) {
            const double tb = (double)s->land_q / FL_GRID - 1e-9;
            int i;
            for (i = 0; i < s->nahead;)
                if (s->ahead[i].t >= tb) s->ahead[i] = s->ahead[--s->nahead];
                else i++;
            s->q = s->land_q;
        }
        lk(lock, 0);
    }
    fill(s, pos + ahead, lock);
}

/* ---- the audio's half ---- */

static FlEv *queue(FlSched *s, uint64_t frame, uint32_t len, int track, int note, int vel, int on, int drum)
{
    FlEv *e;
    if (s->nev >= FL_QUEUE) { s->dropped++; return NULL; }
    e = &s->ev[s->nev++];
    e->frame = frame; e->len = len; e->track = (uint8_t)track; e->note = (int16_t)note; e->vel = (uint8_t)vel;
    e->on = (uint8_t)on; e->drum = (uint8_t)drum; e->line = FL_LINE_NONE; e->tag = 0;
    return e;
}

void fl_sched_live(FlSched *s, void (*lock)(int on), int inst, int note, int vel, int on, int drum)
{
    if (inst < 0 || inst >= FL_INSTR || note < 0 || note > 127 || (drum && !on)) return;
    lk(lock, 1);
    queue(s, s->frame, on ? FL_HELD : 0, inst, note, vel, on, drum);
    lk(lock, 0);
}

void fl_sched_preview(FlSched *s, void (*lock)(int on), int inst, int note, int drum, uint32_t ms, int line, int tag)
{
    FlEv *e;
    if (inst < 0 || inst >= FL_INSTR || note < 0 || note > 127 || line < 0 || line >= FL_LINES) return;
    lk(lock, 1);
    e = queue(s, s->frame, drum ? 0u : (uint32_t)((uint64_t)ms * s->rate / 1000u) + 1u, inst, note, 100, 1, drum);
    if (e) { e->line = (uint8_t)line; e->tag = (uint8_t)tag; }
    lk(lock, 0);
}

/* a step's locks, from its tag (piece * 16 + step + 1); NULL: none */
static const uint8_t *step_locks(const FlSched *s, int line, int tag)
{
    const FlStep *st = tag_step(s, line, tag);
    return st && fl_step_locked(st) ? st->lk : NULL;
}

/* the cycle position at frame f (stopped: where it stopped) */
static double pos_at(const FlSched *s, uint64_t f)
{
    const uint16_t bpm = s->bpm ? s->bpm : 120;
    if (!s->running || f < s->base_frame) return s->pos;
    return s->base_pos + (double)(f - s->base_frame) * (bpm / 240.0) / (double)s->rate;
}

/* the line's motion at frame f: into mod, or NULL when it has none */
static const int8_t *line_mod(const FlSched *s, int line, uint64_t f, int8_t *mod)
{
    if (line >= FL_LINES || !s->proj) return NULL;
    return fl_line_motion(&s->proj->line[line], pos_at(s, f), mod) ? mod : NULL;
}

/* send what is due by `upto`: ends first (a note struck again on the same frame sounds); a start queues its own end */
static void fire(FlSched *s, uint64_t upto)
{
    int pass, i;
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < s->nev;) {
            const FlEv e = s->ev[i];
            if (e.frame > upto || e.on != pass) { i++; continue; }
            s->ev[i] = s->ev[--s->nev];
            s->firing = e.frame;
            if (e.on) {
                if (!e.drum) {
                    uint8_t *h = &s->held[e.track][e.note & 127];
                    if (*h < 255) (*h)++;
                    if (e.len != FL_HELD) queue(s, e.frame + (e.len ? e.len : 1u), 0, e.track, e.note, 0, 0, 0);
                }
                if (s->locks) {
                    int8_t mod[FL_LOCKS];
                    s->locks(s->ctx, e.track, e.note, e.drum, step_locks(s, e.line, e.tag), line_mod(s, e.line, e.frame, mod));
                }
                if (e.track < FL_INSTR && !e.drum) { s->last[e.track].line = e.line; s->last[e.track].tag = e.tag; s->last[e.track].note = e.note; }
                s->note(s->ctx, e.track, e.note, e.vel, 1);
            } else {
                uint8_t *h = &s->held[e.track][e.note & 127];
                if (*h && --*h == 0) s->note(s->ctx, e.track, e.note, 0, 0);   /* (the last of its overlapping notes) */
            }
        }
}

void fl_sched_block(FlSched *s, uint32_t frames, FlRenderFn render, void *rctx)
{
    uint32_t off;
    if (s->running) {
        const uint16_t bpm = s->bpm ? s->bpm : 120;
        const double cps = bpm / 240.0, fpc = (double)s->rate / cps, late = -(double)FL_LATE_MS * s->rate / 1000.0;
        double end;
        int i;
        if (bpm != s->base_bpm) { s->base_frame = s->frame; s->base_pos = s->pos; s->base_bpm = bpm; }   /* (a new tempo from here) */
        end = s->base_pos + (double)(s->frame + frames - s->base_frame) * cps / (double)s->rate;
        for (i = 0; i < s->nahead;) {   /* the notes due in this block: to frames */
            const FlAhead a = s->ahead[i];
            double at = a.t + (double)a.nud / FL_NUDGE_DIV;   /* (nudged: earlier or later than its place) */
            if (at < 0) at = 0;
            if (at >= end) { i++; continue; }
            s->ahead[i] = s->ahead[--s->nahead];
            {
                const double on = (at - s->pos) * fpc, len = a.len * fpc;
                if (on < late) { s->late++; continue; }   /* (the main loop fell behind: skipped, not sent in a bunch) */
                FlEv *e = queue(s, s->frame + (uint64_t)(on > 0 ? fl_floor(on + 0.5) : 0), a.drum ? 0u : (uint32_t)(len < 1 ? 1 : len),
                                a.track, a.note, a.vel, 1, a.drum);
                if (e) { e->line = a.line; e->tag = a.tag; }
            }
        }
        for (off = 0; off < frames; off += SLICE) {
            const uint32_t n = frames - off < SLICE ? frames - off : SLICE;
            fire(s, s->frame + off);
            render(rctx, off, n);
        }
        s->mod_frames += frames;
        if (s->locks && s->mod_frames >= MOD_FRAMES) {   /* motion, moving on under the synth notes held (a drum's: at its hits) */
            int t;
            s->mod_frames = 0;
            for (t = 0; t < FL_INSTR; t++) {
                int8_t mod[FL_LOCKS];
                const int8_t *m = s->last[t].line != FL_LINE_NONE ? line_mod(s, s->last[t].line, s->frame + frames, mod) : NULL;
                if (m) s->locks(s->ctx, t, s->last[t].note, 0, step_locks(s, s->last[t].line, s->last[t].tag), m);
            }
        }
        s->frame += frames;
        s->pos = end;
        s->shown_q = (int32_t)(end * FL_GRID);
    } else {   /* (stopped: the keys played live still sound) */
        for (off = 0; off < frames; off += SLICE) {
            const uint32_t n = frames - off < SLICE ? frames - off : SLICE;
            if (s->nev) fire(s, s->frame + off);
            render(rctx, off, n);
        }
        s->frame += frames;
    }
}
