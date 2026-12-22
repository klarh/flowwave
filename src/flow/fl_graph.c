/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the project, its code text and its compilation */
#include <string.h>
#include <stdio.h>
#include "fl_graph.h"
#include "fl_mini.h"

static const struct { const char *name, *code; uint8_t n; int8_t iv[8]; } SCALES[] = {
    {"MAJOR", "major", 7, {0, 2, 4, 5, 7, 9, 11}},
    {"MINOR", "minor", 7, {0, 2, 3, 5, 7, 8, 10}},
    {"DORIAN", "dorian", 7, {0, 2, 3, 5, 7, 9, 10}},
    {"MIXO", "mixolydian", 7, {0, 2, 4, 5, 7, 9, 10}},
    {"PENTA", "major:pentatonic", 5, {0, 2, 4, 7, 9}},
    {"M PENTA", "minor:pentatonic", 5, {0, 3, 5, 7, 10}},
    {"HARM MIN", "harmonic:minor", 7, {0, 2, 3, 5, 7, 8, 11}},
    {"CHROM", "chromatic", 12, {0}},
};
#define NSCALES ((int)(sizeof SCALES / sizeof *SCALES))
static const char *const KEYS[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
/* FAST / SLOW factors */
static const struct { int16_t n, d; } FACT[] = {{1, 4}, {1, 3}, {1, 2}, {2, 3}, {3, 2}, {2, 1}, {3, 1}, {4, 1}};
#define NFACT ((int)(sizeof FACT / sizeof *FACT))
enum { EV_REV, EV_FAST, EV_PLY, EV_DEGRADE, EV_COUNT };
/* SWING amounts and windows */
static const struct { int16_t n, d; } SWING[] = {{1, 6}, {1, 4}, {1, 3}, {1, 2}};
#define NSWING ((int)(sizeof SWING / sizeof *SWING))
static const uint8_t SWING_N[] = {2, 4, 8, 16};
#define NSWING_N ((int)(sizeof SWING_N / sizeof *SWING_N))

static const struct { uint8_t a, b, neg; const char *name; } COND[FL_CONDS] = {
    {0, 0, 0, "ALWAYS"}, {1, 2, 0, "1:2"}, {2, 2, 0, "2:2"}, {1, 3, 0, "1:3"}, {2, 3, 0, "2:3"}, {3, 3, 0, "3:3"},
    {1, 4, 0, "1:4"}, {2, 4, 0, "2:4"}, {3, 4, 0, "3:4"}, {4, 4, 0, "4:4"},
    {1, 3, 1, "NOT 1:3"}, {2, 3, 1, "NOT 2:3"}, {3, 3, 1, "NOT 3:3"},
    {1, 4, 1, "NOT 1:4"}, {2, 4, 1, "NOT 2:4"}, {3, 4, 1, "NOT 3:4"}, {4, 4, 1, "NOT 4:4"},
};
const char *fl_cond_name(int c) { return c >= 0 && c < FL_CONDS ? COND[c].name : "?"; }
int fl_cond_period(int c) { return c >= 0 && c < FL_CONDS ? COND[c].b : 0; }

static const char *const PERF_NAME[FL_PERF_N] = {"FAST", "HALF", "REV", "PLY 2", "PLY 4", "THIN", "ECHO", "NUDGE", "ITER", "SWING"};
const char *fl_perf_name(int k) { return k >= 0 && k < FL_PERF_N ? PERF_NAME[k] : "?"; }
static const char *const VMODE_NAME[FL_VMODES] = {"BELOW", "ABOVE", "DUCK", "ROOT"};
static const char *const VMODE_CODE[FL_VMODES] = {"below", "above", "duck", "root"};
static const char *const EVERY_NAME[EV_COUNT] = {"REV", "FAST 2", "PLY 2", "DEGRADE"};
/* the arpeggiator: the order the chord's notes are picked in (mini-notation indices: Strudel's arp takes them modulo the
 * chord's size, lowest first), at a rate of notes a cycle */
enum { ARP_UP, ARP_DOWN, ARP_UPDOWN, ARP_CONVERGE, ARP_MODES };
static const char *const ARP_NAME[ARP_MODES] = {"UP", "DOWN", "UP-DN", "CONV"};
static const char *const ARP_IDX[ARP_MODES] = {"0 1 2", "2 1 0", "0 1 2 1", "0 2 1"};
static const uint8_t ARP_RATE[] = {4, 8, 16, 32};
#define NARP_RATE ((int)(sizeof ARP_RATE / sizeof *ARP_RATE))
/* motion: its shapes, its periods (cycles, as n/d) */
enum { MO_SINE, MO_TRI, MO_SAW, MO_RAMP, MO_SQUARE, MO_RANDOM, MO_SHAPES };
static const char *const MO_NAME[MO_SHAPES] = {"SINE", "TRI", "SAW", "RAMP", "SQUARE", "RANDOM"};
static const struct { uint8_t n, d; } MO_PERIOD[] = {{1, 4}, {1, 2}, {1, 1}, {2, 1}, {4, 1}, {8, 1}, {16, 1}};
#define NMO_PERIOD ((int)(sizeof MO_PERIOD / sizeof *MO_PERIOD))

int fl_step_vel(const FlStep *s) { return s->ex & 3; }
int fl_step_arp(const FlStep *s) { return s->ex >> 5 & 3; }
void fl_step_set_arp(FlStep *s, int a) { s->ex = (uint8_t)((s->ex & ~0x60u) | ((unsigned)(a < 0 ? 0 : a >= FL_ARPS ? FL_ARPS - 1 : a) << 5)); }
const char *fl_arp_name(int a) { static const char *const N[FL_ARPS] = {"OFF", "UP", "DOWN", "UP-DOWN"}; return N[a & 3]; }
int fl_step_nudge(const FlStep *s) { return (int8_t)(uint8_t)(s->ex << 3) >> 5; }
void fl_step_set_vel(FlStep *s, int v) { s->ex = (uint8_t)((s->ex & ~3u) | ((unsigned)(v < 0 ? 0 : v >= FL_VELS ? FL_VELS - 1 : v))); }
void fl_step_set_nudge(FlStep *s, int n)
{
    n = n < -3 ? -3 : n > 3 ? 3 : n;
    s->ex = (uint8_t)((s->ex & ~0x1Cu) | (((unsigned)n & 7u) << 2));
}
int fl_vel_value(int v) { return v == FL_VEL_ACCENT ? 127 : v == FL_VEL_SOFT ? 60 : 100; }

int fl_scale_count(void) { return NSCALES; }
const char *fl_scale_name(int i) { return i >= 0 && i < NSCALES ? SCALES[i].name : "?"; }

static const char *const KIND_NAME[FK_COUNT] = {"-", "PAD", "BEAT", "FAST", "SLOW", "REV", "PALIN", "PLY", "DEGRADE", "EUCLID", "LATE", "EVERY",
                                                "SWING", "OFF", "ITER", "CHUNK", "SOMETIMES", "ARP", "MOTION", "GATE", "VOICE",
                                                "CHORD"};
const char *fl_kind_name(int k) { return k >= 0 && k < FK_COUNT ? KIND_NAME[k] : "?"; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
const char *fl_key_name(int k) { return KEYS[clampi(k, 0, 11)]; }

/* ---- chords ---- */

/* a degree's semitones above the key, in the line's scale */
static int deg_semis(const FlLine *l, int d)
{
    const int s = clampi(l->scale, 0, NSCALES - 1), n = SCALES[s].n;
    const int q = d >= 0 ? d / n : -((-d + n - 1) / n), r = d - q * n;
    return (s == NSCALES - 1 ? r : SCALES[s].iv[r]) + 12 * q;
}

/* is the pitch class (semitones above the key) in the line's scale? */
static int in_scale(const FlLine *l, int pc)
{
    const int s = clampi(l->scale, 0, NSCALES - 1);
    int i;
    pc = ((pc % 12) + 12) % 12;
    if (s == NSCALES - 1) return 1;
    for (i = 0; i < SCALES[s].n; i++) if (SCALES[s].iv[i] == pc) return 1;
    return 0;
}

static int sym_q(const char *s) { const int q = fl_chord_find(s, (int)strlen(s)); return q < 0 ? 0 : q; }

/* the scale's own chord on a root: its third and fifth (a triad), then its seventh */
static int auto_quality(const FlLine *l, int r, int seventh)
{
    const int m3 = in_scale(l, r + 3), M3 = in_scale(l, r + 4), p5 = in_scale(l, r + 7);
    const char *t;
    if (M3 && p5) t = !seventh ? "" : in_scale(l, r + 11) ? "M7" : in_scale(l, r + 10) ? "7" : "6";
    else if (m3 && p5) t = !seventh ? "m" : in_scale(l, r + 10) ? "m7" : in_scale(l, r + 9) ? "m6" : "m";
    else if (m3 && in_scale(l, r + 6)) t = !seventh ? "o" : in_scale(l, r + 10) ? "h7" : in_scale(l, r + 9) ? "o7" : "o";
    else if (M3 && in_scale(l, r + 8)) t = "aug";
    else if (in_scale(l, r + 5) && p5) t = "sus";
    else if (in_scale(l, r + 2) && p5) t = "2";
    else t = M3 ? "" : m3 ? "m" : "";
    return sym_q(t);
}

int fl_step_chord(const FlLine *l, const FlStep *s)
{
    const int acc = s->chord[1] == 1 ? 1 : s->chord[1] == -1 ? -1 : 0, r = deg_semis(l, s->deg) + acc;
    const int cq = s->chord[0] > 0 ? s->chord[0] : FL_CQ_AUTO;
    const int q = cq >= FL_CQ_FIRST ? clampi(cq - FL_CQ_FIRST, 0, fl_chord_count() - 1) : auto_quality(l, r, cq == FL_CQ_AUTO7);
    return ((((l->key + r) % 12) + 12) % 12) * 32 + q;
}

int fl_chord_text(int chord, char *b, int len) { return snprintf(b, (size_t)len, "%s%s", KEYS[(chord >> 5) % 12], fl_chord_sym(chord & 31)); }

void fl_line_voice(const FlLine *l, int *mode, int *anchor, int *follow)
{
    int i;
    *mode = FL_VMODE_BELOW; *anchor = FL_VOICE_ANCHOR; *follow = -1;
    for (i = 0; i < l->nxf; i++) if (l->xf[i].kind == FK_VOICE) {   /* (the last one) */
        *mode = clampi(l->xf[i].p[0], 0, FL_VMODES - 1);
        *anchor = clampi(l->xf[i].p[1], 24, 108);
        *follow = l->kind == FK_PAD && l->xf[i].p[2] > 0 ? clampi(l->xf[i].p[2], 1, FL_LINES) - 1 : -1;
    }
}

void fl_piece_init(FlPiece *pc)
{
    int i;
    memset(pc, 0, sizeof *pc);
    pc->len = 16;
    for (i = 0; i < FL_STEPS; i++) {
        FlStep *st = &pc->step[i];
        st->ratchet = 1; st->len = 1;
        st->chord[0] = st->chord[1] = FL_NO_NOTE;
        memset(st->lk, FL_LOCK_NONE, sizeof st->lk);
    }
}

int fl_step_locked(const FlStep *st)
{
    int k;
    for (k = 0; k < FL_LOCKS; k++) if (st->lk[k] != FL_LOCK_NONE) return 1;
    return 0;
}

int fl_step_tagged(const FlStep *st) { return st->ex || fl_step_locked(st); }

int fl_piece_locked(const FlLine *l, const FlPiece *pc)
{
    int i;
    (void)l;
    for (i = 0; i < FL_STEPS; i++) if (fl_step_tagged(&pc->step[i])) return 1;
    return 0;
}

void fl_line_init(FlLine *l, int kind, int inst)
{
    int i;
    memset(l, 0, sizeof *l);
    l->kind = (uint8_t)kind;
    l->inst = (uint8_t)inst;
    l->oct = 3;
    l->level = 100;
    for (i = 0; i < FL_PIECES; i++) fl_piece_init(&l->piece[i]);
    l->nchain = 1;
}

int fl_piece_empty(const FlLine *l, const FlPiece *pc)
{
    int i;
    if (l->kind == FK_BEAT) { for (i = 0; i < FL_LANES; i++) if (pc->lane[i]) return 0; return 1; }
    for (i = 0; i < FL_STEPS; i++) if (pc->step[i].on) return 0;
    return 1;
}

void fl_xf_init(FlXf *x, int kind)
{
    memset(x, 0, sizeof *x);
    x->kind = (uint8_t)kind;
    switch (kind) {
    case FK_FAST: case FK_SLOW: x->p[0] = 5; break;   /* 2 */
    case FK_PLY: x->p[0] = 2; break;
    case FK_DEGRADE: x->p[0] = 10; break;           /* 50 % */
    case FK_EUCLID: x->p[0] = 3; x->p[1] = 8; x->p[2] = 0; break;
    case FK_LATE: x->p[0] = 1; break;
    case FK_EVERY: x->p[0] = 4; x->p[1] = EV_REV; break;
    case FK_SWING: x->p[0] = 2; x->p[1] = 2; break;   /* 1/3, in eighths */
    case FK_OFF: x->p[0] = 2; x->p[1] = 2; break;     /* 2/16 later, 2 degrees up */
    case FK_ITER: x->p[0] = 4; break;
    case FK_CHUNK: x->p[0] = 4; x->p[1] = EV_FAST; break;
    case FK_SOMETIMES: x->p[0] = 10; x->p[1] = EV_FAST; break;
    case FK_ARP: x->p[0] = ARP_UP; x->p[1] = 2; break;               /* up, 16 a cycle */
    case FK_MOTION: x->p[0] = 0; x->p[1] = MO_SINE; x->p[2] = 3; x->p[3] = 8; break;   /* K1, a sine over 2 cycles, 40 % */
    case FK_GATE: x->p[0] = 10; break;               /* 50 %: short enough to hear at once */
    case FK_VOICE: x->p[0] = FL_VMODE_BELOW; x->p[1] = FL_VOICE_ANCHOR; x->p[2] = 0; break;   /* voicing()'s own; following none */
    default: break;
    }
}

void fl_project_init(FlProject *p)
{
    static const uint8_t kind[FL_LINES] = {FK_BEAT, FK_PAD, FK_PAD, FK_PAD, FK_BEAT, FK_PAD, FK_PAD, FK_PAD};
    int i;
    memset(p, 0, sizeof *p);
    p->bpm = 120;
    memset(p->hold, FL_HOLD_NONE, sizeof p->hold);
    p->perf_lines = 0xFF;
    for (i = 0; i < FL_LINES; i++) fl_line_init(&p->line[i], kind[i], i % FL_INSTR);
}


void fl_project_demo(FlProject *p)
{
    int i;
    fl_project_init(p);
    p->line[0].piece[0].lane[0] = 0x1111;
    p->line[0].piece[0].lane[1] = 0x1010;
    p->line[0].piece[0].lane[2] = 0x5555;
    {
        static const int8_t deg[4] = {0, 2, 4, 3};
        FlLine *b = &p->line[1];
        b->oct = 2;
        for (i = 0; i < 4; i++) { b->piece[0].step[i * 4].on = 1; b->piece[0].step[i * 4].deg = deg[i]; }
    }
}

int fl_xf_param_count(const FlXf *x)
{
    switch (x->kind) {
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_DEGRADE: case FK_LATE: case FK_ITER: case FK_GATE: return 1;
    case FK_EUCLID: return 3;
    case FK_EVERY: case FK_SWING: case FK_OFF: case FK_CHUNK: case FK_SOMETIMES: case FK_ARP: return 2;
    case FK_MOTION: return 4;
    case FK_VOICE: return 3;
    default: return 0;
    }
}

const char *fl_xf_param_name(const FlXf *x, int i)
{
    static const char *const euc[3] = {"PULSES", "STEPS", "ROT"}, *const every[2] = {"EVERY", "DO"};
    switch (x->kind) {
    case FK_FAST: case FK_SLOW: return i == 0 ? "BY" : "";
    case FK_PLY: return i == 0 ? "TIMES" : "";
    case FK_DEGRADE: return i == 0 ? "DROP" : "";
    case FK_LATE: return i == 0 ? "SHIFT" : "";
    case FK_EUCLID: return i < 3 ? euc[i] : "";
    case FK_EVERY: return i < 2 ? every[i] : "";
    case FK_SWING: return i == 0 ? "SWING" : i == 1 ? "PER" : "";
    case FK_OFF: return i == 0 ? "AFTER" : i == 1 ? "ADD" : "";
    case FK_ITER: return i == 0 ? "PARTS" : "";
    case FK_CHUNK: return i == 0 ? "PARTS" : i == 1 ? "DO" : "";
    case FK_SOMETIMES: return i == 0 ? "CHANCE" : i == 1 ? "DO" : "";
    case FK_ARP: return i == 0 ? "ORDER" : i == 1 ? "RATE" : "";
    case FK_MOTION: { static const char *const mo[4] = {"MOVES", "SHAPE", "BARS", "DEPTH"}; return i >= 0 && i < 4 ? mo[i] : ""; }
    case FK_GATE: return i == 0 ? "GATE" : "";
    case FK_VOICE: { static const char *const vo[3] = {"MODE", "ANCHOR", "FOLLOW"}; return i >= 0 && i < 3 ? vo[i] : ""; }
    default: return "";
    }
}

int fl_xf_param_text(const FlXf *x, int i, char *b, int len)
{
    const int v = x->p[i];
    switch (x->kind) {
    case FK_FAST: case FK_SLOW: {
        const int k = clampi(v, 0, NFACT - 1);
        return FACT[k].d == 1 ? snprintf(b, (size_t)len, "%d", FACT[k].n) : snprintf(b, (size_t)len, "%d/%d", FACT[k].n, FACT[k].d);
    }
    case FK_DEGRADE: case FK_GATE: return snprintf(b, (size_t)len, "%d%%", v * 5);
    case FK_LATE: return snprintf(b, (size_t)len, "%d/16", v);
    case FK_EVERY: case FK_CHUNK: return i == 1 ? snprintf(b, (size_t)len, "%s", EVERY_NAME[clampi(v, 0, EV_COUNT - 1)]) : snprintf(b, (size_t)len, "%d", v);
    case FK_SOMETIMES: return i == 1 ? snprintf(b, (size_t)len, "%s", EVERY_NAME[clampi(v, 0, EV_COUNT - 1)]) : snprintf(b, (size_t)len, "%d%%", v * 5);
    case FK_SWING: {
        const int k = clampi(v, 0, i == 0 ? NSWING - 1 : NSWING_N - 1);
        return i == 0 ? snprintf(b, (size_t)len, "%d/%d", SWING[k].n, SWING[k].d) : snprintf(b, (size_t)len, "1/%d", SWING_N[k]);
    }
    case FK_OFF: return i == 0 ? snprintf(b, (size_t)len, "%d/16", v) : snprintf(b, (size_t)len, "%+d", v);
    case FK_ARP: return i == 0 ? snprintf(b, (size_t)len, "%s", ARP_NAME[clampi(v, 0, ARP_MODES - 1)])
                               : snprintf(b, (size_t)len, "%d", ARP_RATE[clampi(v, 0, NARP_RATE - 1)]);
    case FK_MOTION:
        switch (i) {
        case 0: return v >= FL_MOVE_GATE ? snprintf(b, (size_t)len, "GATE") : snprintf(b, (size_t)len, "K%d", v + 1);
        case 1: return snprintf(b, (size_t)len, "%s", MO_NAME[clampi(v, 0, MO_SHAPES - 1)]);
        case 2: { const int k = clampi(v, 0, NMO_PERIOD - 1);
                  return MO_PERIOD[k].d == 1 ? snprintf(b, (size_t)len, "%d", MO_PERIOD[k].n) : snprintf(b, (size_t)len, "%d/%d", MO_PERIOD[k].n, MO_PERIOD[k].d); }
        default: return snprintf(b, (size_t)len, "%+d%%", v * 5);
        }
    case FK_VOICE:
        if (i == 0) return snprintf(b, (size_t)len, "%s", VMODE_NAME[clampi(v, 0, FL_VMODES - 1)]);
        if (i == 1) return snprintf(b, (size_t)len, "%s%d", KEYS[v % 12], v / 12 - 1);
        return v ? snprintf(b, (size_t)len, "LINE %d", v) : snprintf(b, (size_t)len, "OFF");
    default: return snprintf(b, (size_t)len, "%d", v);
    }
}

void fl_xf_param_delta(FlXf *x, int i, int d)
{
    int lo = 0, hi = 0;
    if (i < 0 || i >= fl_xf_param_count(x)) return;
    switch (x->kind) {
    case FK_FAST: case FK_SLOW: lo = 0; hi = NFACT - 1; break;
    case FK_PLY: lo = 2; hi = 8; break;
    case FK_DEGRADE: lo = 0; hi = 20; break;
    case FK_LATE: lo = 0; hi = 15; break;
    case FK_EUCLID: lo = i == 1 ? 1 : 0; hi = 16; break;
    case FK_EVERY: lo = i == 0 ? 2 : 0; hi = i == 0 ? 16 : EV_COUNT - 1; break;
    case FK_SWING: lo = 0; hi = i == 0 ? NSWING - 1 : NSWING_N - 1; break;
    case FK_OFF: lo = i == 0 ? 1 : -7; hi = i == 0 ? 15 : 14; break;
    case FK_ITER: lo = 2; hi = 8; break;
    case FK_CHUNK: lo = i == 0 ? 2 : 0; hi = i == 0 ? 8 : EV_COUNT - 1; break;
    case FK_SOMETIMES: lo = i == 0 ? 1 : 0; hi = i == 0 ? 19 : EV_COUNT - 1; break;
    case FK_ARP: lo = 0; hi = i == 0 ? ARP_MODES - 1 : NARP_RATE - 1; break;
    case FK_GATE: lo = 1; hi = 40; break;
    case FK_VOICE: lo = i == 1 ? 24 : 0; hi = i == 0 ? FL_VMODES - 1 : i == 1 ? 108 : FL_LINES; break;
    case FK_MOTION: lo = i == 3 ? -20 : 0; hi = i == 0 ? FL_MOVE_GATE : i == 1 ? MO_SHAPES - 1 : i == 2 ? NMO_PERIOD - 1 : 20; break;
    default: return;
    }
    x->p[i] = (int8_t)clampi(x->p[i] + d, lo, hi);
    if (x->kind == FK_EUCLID) {   /* pulses and rotation within the steps */
        x->p[0] = (int8_t)clampi(x->p[0], 0, x->p[1]);
        x->p[2] = (int8_t)clampi(x->p[2], 0, x->p[1] - 1);
    }
}

int fl_src_param_count(const FlLine *l) { return l->kind == FK_BEAT ? 2 : 4; }

const char *fl_src_param_name(const FlLine *l, int i)
{
    static const char *const pad[4] = {"STEPS", "LEVEL", "SCALE", "KEY"};
    return i >= 0 && i < fl_src_param_count(l) ? pad[i] : "";
}

int fl_src_param_text(const FlLine *l, const FlPiece *pc, int i, char *b, int len)
{
    switch (i) {
    case 0: return snprintf(b, (size_t)len, "%d", pc->len);
    case 1: return snprintf(b, (size_t)len, "%d%%", l->level);
    case 2: return snprintf(b, (size_t)len, "%s", fl_scale_name(l->scale));
    case 3: return snprintf(b, (size_t)len, "%s", KEYS[clampi(l->key, 0, 11)]);
    default: return snprintf(b, (size_t)len, "%s", "");
    }
}

void fl_src_param_delta(FlLine *l, FlPiece *pc, int i, int d)
{
    if (i >= fl_src_param_count(l)) return;
    switch (i) {
    case 0: pc->len = (uint8_t)clampi(pc->len + d, 1, FL_STEPS); break;
    case 1: l->level = (uint8_t)clampi(l->level + 5 * d, 0, 100); break;
    case 2: l->scale = (int8_t)clampi(l->scale + d, 0, NSCALES - 1); break;
    case 3: l->key = (int8_t)clampi(l->key + d, 0, 11); break;
    default: break;
    }
}

/* ---- text ---- */

typedef struct { char *b; int n, len; } Out;
static void put(Out *o, const char *s) { while (*s) { if (o->n < o->len - 1) o->b[o->n] = *s; o->n++; s++; } if (o->len > 0) o->b[o->n < o->len ? o->n : o->len - 1] = 0; }
static void putf(Out *o, const char *fmt, int a, int b)
{
    char t[48];
    snprintf(t, sizeof t, fmt, a, b);
    put(o, t);
}

/* a sequence of tokens with weights, written short: its shortest repeating part as "[...]*k", and runs of rests as "~@n".
 * Both give the same events as the tokens written out one by one (tests/flow/flow_test.c checks it). */
#define TOK 32
static void seq_text(Out *o, char (*tok)[TOK], const uint8_t *w, int n, int whole)
{
    int per = n, i, p2;
    for (i = 0; i < n; i++) if (strchr(tok[i], '<')) break;   /* (an alternation in a repeated part would turn each repeat, not each cycle) */
    if (whole) i = 0;   /* (each step its own atoms: a locked piece's events are told apart by them) */
    for (p2 = i < n ? n : 1; p2 < n; p2++) {
        int ok = n % p2 == 0;
        for (i = p2; ok && i < n; i++) ok = w[i] == w[i - p2] && !strcmp(tok[i], tok[i - p2]);
        if (ok) { per = p2; break; }
    }
    if (per < n && per > 1) put(o, "[");
    for (i = 0; i < per;) {
        int run = 0, wsum = 0;
        if (i) put(o, " ");
        if (!strcmp(tok[i], "~")) {   /* a run of rests: one rest as long as all of them */
            while (i + run < per && !strcmp(tok[i + run], "~")) { wsum += w[i + run]; run++; }
            put(o, "~");
            if (wsum > 1) putf(o, "@%d", wsum, 0);
            i += run;
            continue;
        }
        put(o, tok[i]);
        if (w[i] > 1) putf(o, "@%d", w[i], 0);
        i++;
    }
    if (per < n) { if (per > 1) put(o, "]"); putf(o, "*%d", n / per, 0); }
}

/* the atoms written, in order, and the step each came from (when asked: a locked piece's) */
typedef struct { uint8_t *step; int n, max; } Atoms;
static void atom(Atoms *at, int step, int k) { if (at) { while (k-- > 0) { if (at->n < at->max) at->step[at->n] = (uint8_t)step; at->n++; } } }

static int piece_mini(const FlLine *l, const FlPiece *pc, char *buf, int len, int *flags, Atoms *at)
{
    Out o = {buf, 0, len};
    const int steps = clampi(pc->len, 1, FL_STEPS), whole = at != NULL;
    char tok[FL_STEPS][TOK];
    uint8_t w[FL_STEPS];
    int i, nt = 0;
    if (len > 0) buf[0] = 0;
    if (flags) *flags = l->kind == FK_BEAT ? FL_MINI_DRUMS : l->kind == FK_CHORD ? FL_MINI_CHORDS : 0;
    if (l->kind != FK_BEAT) {
        static const char *const chance[4] = {"", "?0.25", "?0.5", "?0.75"};
        for (i = 0; i < steps;) {
            const FlStep *s = &pc->step[i];
            const int wt = s->on ? clampi(s->len, 1, steps - i) : 1;
            Out t = {tok[nt], 0, TOK};
            tok[nt][0] = 0;
            if (!s->on) put(&t, "~");
            else {
                char core[TOK];
                Out c = {core, 0, TOK};
                int k, notes = 1;
                core[0] = 0;
                if (l->kind == FK_CHORD) fl_chord_text(fl_step_chord(l, s), core, TOK);   /* "Am7" */
                else for (k = 0; k < FL_CHORD; k++) notes += s->chord[k] != FL_NO_NOTE;
                if (l->kind == FK_CHORD) c.n = (int)strlen(core);
                else if (notes > 1 && fl_step_arp(s)) {   /* an arp: "[c d e]", low to high (DOWN: high to low; UP-DOWN: and back) */
                    int v[FL_CHORD + 1], m = 0, j, a = fl_step_arp(s);
                    v[m++] = s->deg;
                    for (k = 0; k < FL_CHORD; k++) if (s->chord[k] != FL_NO_NOTE) v[m++] = s->chord[k];
                    for (k = 1; k < m; k++) for (j = k; j > 0 && (a == FL_ARP_DOWN ? v[j] > v[j - 1] : v[j] < v[j - 1]); j--) { const int x = v[j]; v[j] = v[j - 1]; v[j - 1] = x; }
                    for (k = 0; k < m; k++) putf(&c, k ? " %d" : "[%d", v[k], 0);
                    if (a == FL_ARP_UPDOWN) for (k = m - 2; k > 0; k--) { putf(&c, " %d", v[k], 0); notes++; }
                    put(&c, "]");
                } else if (notes > 1) {   /* a chord: "[d,c,e]" */
                    putf(&c, "[%d", s->deg, 0);
                    for (k = 0; k < FL_CHORD; k++) if (s->chord[k] != FL_NO_NOTE) putf(&c, ",%d", s->chord[k], 0);
                    put(&c, "]");
                } else putf(&c, "%d", s->deg, 0);
                if (s->ratchet > 1) putf(&c, "*%d", s->ratchet, 0);
                put(&c, chance[s->chance & 3]);
                if (s->cond && s->cond < FL_CONDS) {   /* "<~ d ~ ~>": its turn of b */
                    const int b = COND[s->cond].b, a = COND[s->cond].a, neg = COND[s->cond].neg;
                    put(&t, "<");
                    for (k = 1; k <= b; k++) {
                        if (k > 1) put(&t, " ");
                        if ((k == a) != neg) { put(&t, core); atom(at, i, notes); } else put(&t, "~");
                    }
                    put(&t, ">");
                } else { put(&t, core); atom(at, i, notes); }
            }
            w[nt++] = (uint8_t)wt;
            i += wt;
        }
        seq_text(&o, tok, w, nt, whole);
    } else {
        int ln, any = 0;
        const uint16_t mask = (uint16_t)((1u << steps) - 1u);
        for (ln = 0; ln < FL_LANES; ln++) {
            const uint16_t bits = pc->lane[ln] & mask;
            if (!bits) continue;
            if (any) put(&o, ", ");
            any = 1;
            for (i = 0; i < steps; i++) {
                snprintf(tok[i], TOK, "%s", (bits >> i) & 1u ? fl_mini_drum_name(ln) : "~"); w[i] = 1;
                if ((bits >> i) & 1u) atom(at, i, 1);
            }
            seq_text(&o, tok, w, steps, whole);
        }
        if (!any) put(&o, "~");
    }
    return o.n;
}

int fl_piece_mini(const FlLine *l, const FlPiece *pc, char *buf, int len, int *flags)
{
    Atoms at = {NULL, 0, 0};
    return piece_mini(l, pc, buf, len, flags, fl_piece_locked(l, pc) ? &at : NULL);   /* (the text as compiled) */
}

static void factor_text(Out *o, int k)
{
    k = clampi(k, 0, NFACT - 1);
    if (FACT[k].d == 1) putf(o, "%d", FACT[k].n, 0); else putf(o, "%d/%d", FACT[k].n, FACT[k].d);
}

static void xf_code(Out *o, const FlXf *n, int drum, int test)
{
    switch (n->kind) {
    case FK_FAST: put(o, ".fast("); factor_text(o, n->p[0]); put(o, ")"); break;
    case FK_SLOW: put(o, ".slow("); factor_text(o, n->p[0]); put(o, ")"); break;
    case FK_REV: put(o, ".rev()"); break;
    case FK_PALIN: put(o, ".palindrome()"); break;
    case FK_PLY: putf(o, ".ply(%d)", n->p[0], 0); break;
    case FK_DEGRADE: putf(o, ".degradeBy(%d.%02d)", n->p[0] * 5 / 100, n->p[0] * 5 % 100); break;
    case FK_EUCLID:
        if (n->p[2]) { putf(o, ".euclidRot(%d,%d", n->p[0], n->p[1]); putf(o, ",%d)", n->p[2], 0); }
        else putf(o, ".euclid(%d,%d)", n->p[0], n->p[1]);
        break;
    case FK_LATE: putf(o, ".late(%d/16)", n->p[0], 0); break;
    case FK_EVERY: {
        static const char *const what[EV_COUNT] = {"x.rev()", "x.fast(2)", "x.ply(2)", "x.degrade()"};
        putf(o, ".firstOf(%d, x => ", n->p[0], 0);
        put(o, what[clampi(n->p[1], 0, EV_COUNT - 1)]);
        put(o, ")");
        break;
    }
    case FK_SWING: {
        const int k = clampi(n->p[0], 0, NSWING - 1);
        putf(o, ".swingBy(%d/%d", SWING[k].n, SWING[k].d);
        putf(o, ", %d)", SWING_N[clampi(n->p[1], 0, NSWING_N - 1)], 0);
        break;
    }
    case FK_OFF:
        putf(o, ".off(%d/16, x => ", n->p[0], 0);
        if (!n->p[1] || drum == 1) put(o, "x)");   /* (a Beat's names take no sums) */
        else if (drum == 2) putf(o, "x.transpose(%d))", n->p[1], 0);   /* (a Chord line's: its notes, in semitones) */
        else putf(o, test && drum != 3 ? "x.add(%d))" : "x.add(n(%d)))", n->p[1], 0);   /* (3: a following Pad's, n(..) even in the tests) */
        break;
    case FK_ITER: putf(o, ".iter(%d)", n->p[0], 0); break;
    case FK_CHUNK: case FK_SOMETIMES: {
        static const char *const what[EV_COUNT] = {"x.rev()", "x.fast(2)", "x.ply(2)", "x.degrade()"};
        if (n->kind == FK_CHUNK) putf(o, ".fastChunk(%d, x => ", n->p[0], 0);
        else putf(o, ".sometimesBy(%d.%02d, x => ", n->p[0] * 5 / 100, n->p[0] * 5 % 100);
        put(o, what[clampi(n->p[1], 0, EV_COUNT - 1)]);
        put(o, ")");
        break;
    }
    case FK_ARP:
        put(o, test ? ".arp(mini(\"{" : ".arp(\"{"); put(o, ARP_IDX[clampi(n->p[0], 0, ARP_MODES - 1)]);   /* (the REPL reads a string as mini) */
        putf(o, test ? "}%%%d\"))" : "}%%%d\")", ARP_RATE[clampi(n->p[1], 0, NARP_RATE - 1)], 0);
        break;
    case FK_MOTION:   /* (no Strudel of its own: the macros are Fune's. Said in a comment, which Strudel reads past) */
        if (!test) {
            char per[8];
            const int k = clampi(n->p[2], 0, NMO_PERIOD - 1);
            if (MO_PERIOD[k].d == 1) snprintf(per, sizeof per, "%d", MO_PERIOD[k].n); else snprintf(per, sizeof per, "%d/%d", MO_PERIOD[k].n, MO_PERIOD[k].d);
            if (n->p[0] >= FL_MOVE_GATE) put(o, " /* GATE: "); else putf(o, " /* K%d: ", n->p[0] + 1, 0);
            put(o, MO_NAME[clampi(n->p[1], 0, MO_SHAPES - 1)]);
            put(o, " / "); put(o, per);
            putf(o, " %+d%% */", n->p[3] * 5, 0);
        }
        break;
    case FK_GATE:   /* (a value on each note, not its structure: the tests' code leaves it out) */
        if (!test) { const int g = n->p[0] * 5; putf(o, ".clip(%d.%02d)", g / 100, g % 100); }
        break;
    default: break;
    }
}

/* the perform transforms as transforms */
static FlXf perf_xf(int k)
{
    FlXf x;
    static const struct { uint8_t kind; int8_t p0, p1; } P[FL_PERF_N] = {
        {FK_FAST, 5, 0}, {FK_SLOW, 5, 0}, {FK_REV, 0, 0}, {FK_PLY, 2, 0}, {FK_PLY, 4, 0}, {FK_DEGRADE, 10, 0},
        {FK_OFF, 3, 0}, {FK_LATE, 2, 0}, {FK_ITER, 4, 0}, {FK_SWING, 2, 2},
    };
    memset(&x, 0, sizeof x);
    x.kind = P[k].kind; x.p[0] = P[k].p0; x.p[1] = P[k].p1;
    return x;
}

/* a perform transform: every cycle, or only the first of every n (.firstOf(n, x => x.fast(2))) */
static void perf_code(Out *o, const uint8_t *every, int k, int drum, int test)
{
    const FlXf x = perf_xf(k);
    const int n = every ? every[k] : 0;
    if (n > 1) { putf(o, ".firstOf(%d, x => x", n, 0); xf_code(o, &x, drum, test); put(o, ")"); }
    else xf_code(o, &x, drum, test);
}

/* a chain's pieces: "..." alone, or cat("..", ..) */
static void chain_code(Out *o, const FlLine *l, const uint8_t *chain, int nchain, int test)
{
    char mini[768];
    int i;
    if (!nchain) { put(o, "silence"); return; }
    if (nchain > 1) put(o, "cat(");
    for (i = 0; i < nchain; i++) {
        if (i) put(o, ", ");
        fl_piece_mini(l, &l->piece[chain[i] % FL_PIECES], mini, sizeof mini, NULL);
        put(o, test ? "mini(\"" : "\"");
        put(o, mini);
        put(o, test ? "\")" : "\"");
    }
    if (nchain > 1) put(o, ")");
}

/* a line's music before its transforms, as code: its chain, or arrange([8, cat(..)], [4, silence], ..) in a song */
static void body_code(Out *o, const FlLine *l, const uint8_t *chain, int nchain, const FlProject *song, int line, int test)
{
    int i, first = 1;
    if (!song) { chain_code(o, l, chain, nchain, test); return; }
    put(o, "arrange(");
    for (i = 0; i < song->nsong; i++) {
        const uint8_t *ch;
        const int n = fl_song_line(song, i, line, &ch);
        if (!song->song[i].bars) continue;
        if (!first) put(o, ", ");
        first = 0;
        putf(o, "[%d, ", song->song[i].bars, 0);
        chain_code(o, l, ch, n, test);
        put(o, "]");
    }
    put(o, ")");
    if (song->song_start) putf(o, ".late(%d)", (int)song->song_start, 0);
}

/* .anchor(n).mode("..") when not voicing()'s own, then .voicing() */
static void voicing_code(Out *o, int mode, int anchor)
{
    if (anchor != FL_VOICE_ANCHOR) putf(o, ".anchor(%d)", anchor, 0);
    if (mode != FL_VMODE_BELOW) { put(o, ".mode(\""); put(o, VMODE_CODE[mode]); put(o, "\")"); }
    put(o, ".voicing()");
}

static int followed(const FlProject *pr, int ln);

/* proj: where a following Pad finds its chords (NULL: none); song: the project when its song plays */
static int line_code(const FlLine *l, const uint8_t *chain, int nchain, unsigned perf, const uint8_t *every, char *buf, int len, int style,
                     const FlProject *song, int line, const FlProject *proj)
{
    Out o = {buf, 0, len};
    const int test = style == FL_CODE_TEST, f = proj ? followed(proj, line) : -1;
    const int drum = l->kind == FK_BEAT ? 1 : l->kind == FK_CHORD ? 2 : f >= 0 ? 3 : 0;   /* (the values: xf_code's sums) */
    int i, mode, anchor, fl;
    if (len > 0) buf[0] = 0;
    fl_line_voice(l, &mode, &anchor, &fl);
    put(&o, l->kind == FK_CHORD ? "chord(" : f >= 0 ? "n(" : test ? "" : l->kind == FK_BEAT ? "s(" : "n(");   /* (the tests': values) */
    body_code(&o, l, chain, nchain, song, line, test);
    if (!test || l->kind == FK_CHORD || f >= 0) put(&o, ")");
    if (l->kind == FK_CHORD) voicing_code(&o, mode, anchor);
    if (!test && l->kind == FK_PAD && f < 0) {
        char sc[64];
        snprintf(sc, sizeof sc, ".scale(\"%s%d:%s\")", KEYS[clampi(l->key, 0, 11)], l->oct, SCALES[clampi(l->scale, 0, NSCALES - 1)].code);
        put(&o, sc);
    }
    if (!test && l->level != 100) putf(&o, ".gain(%d.%02d)", l->level / 100, l->level % 100);   /* (its LEVEL) */
    for (i = 0; i < l->nxf; i++) xf_code(&o, &l->xf[i], drum, test);
    if (f >= 0) {   /* the chords of line f (before its transforms) */
        const FlLine *c = &proj->line[f];
        const uint8_t *ch;
        const int nc = fl_line_chain(proj, f, &ch);
        put(&o, ".set(chord(");
        body_code(&o, c, ch, nc, song, f, test);
        put(&o, "))");
        voicing_code(&o, mode, anchor);
    }
    for (i = 0; i < FL_PERF_N; i++) if (perf >> i & 1u) perf_code(&o, every, i, drum, test);
    return o.n;
}

int fl_line_code(const FlLine *l, char *buf, int len, int style) { return line_code(l, l->chain, l->nchain, 0, NULL, buf, len, style, NULL, 0, NULL); }

int fl_line_chain(const FlProject *p, int line, const uint8_t **chain)
{
    const FlLine *l = &p->line[line];
    if (p->hold[line] != FL_HOLD_NONE) { *chain = &p->hold[line]; return 1; }
    *chain = l->chain;
    return l->nchain;
}

/* ---- the song ---- */

int fl_song_active(const FlProject *p) { return p->song_on && p->nsong > 0 && fl_song_total(p) > 0; }

int fl_song_total(const FlProject *p)
{
    int e, t = 0;
    for (e = 0; e < p->nsong && e < FL_SONG; e++) t += p->song[e].bars;
    return t;
}

int fl_song_entry_start(const FlProject *p, int e)
{
    int i, t = 0;
    for (i = 0; i < e && i < p->nsong; i++) t += p->song[i].bars;
    return t;
}

int fl_song_at(const FlProject *p, long c, long *local)
{
    const long total = fl_song_total(p);
    long per, r, at = 0;
    int e;
    if (!fl_song_active(p)) return -1;
    c -= (long)p->song_start;
    per = c >= 0 ? c / total : -((-c + total - 1) / total);
    r = c - per * total;
    for (e = 0; e < p->nsong; e++) {
        const long b = p->song[e].bars;
        if (b && r < at + b) { if (local) *local = per * b + (r - at); return e; }   /* (arrange: each section's own cycles, a turn at a time) */
        at += b;
    }
    return -1;
}

int fl_song_line(const FlProject *p, int e, int line, const uint8_t **chain)
{
    const FlScene *sc = &p->scene[p->song[e].scene % FL_SCENES];
    if (sc->used && (sc->mute >> line & 1u)) return 0;
    if (sc->used && sc->hold[line] != FL_HOLD_NONE) { *chain = &sc->hold[line]; return 1; }
    *chain = p->line[line].chain;
    return p->line[line].nchain;
}

static unsigned line_perf(const FlProject *p, int line) { return p->perf_lines >> line & 1u ? p->perf : 0u; }

int fl_project_line_code(const FlProject *p, int line, char *buf, int len, int style)
{
    const uint8_t *chain;
    const int n = fl_line_chain(p, line, &chain);
    return line_code(&p->line[line], chain, n, line_perf(p, line), p->perf_every, buf, len, style, fl_song_active(p) ? p : NULL, line, p);
}

/* ---- compilation ---- */

static FRat fact(int k) { k = clampi(k, 0, NFACT - 1); return fr_make(FACT[k].n, FACT[k].d); }

static int do_build(FPool *p, int what, int in)
{
    switch (clampi(what, 0, EV_COUNT - 1)) {
    case EV_REV: return fl_rev(p, in);
    case EV_FAST: return fl_fast(p, in, fr_int(2));
    case EV_PLY: return fl_ply(p, in, 2);
    default: return fl_degrade(p, in, fr_make(1, 2), 0);
    }
}

static int xf_build(FPool *p, const FlXf *n, int in, int drum)
{
    switch (n->kind) {
    case FK_FAST: return fl_fast(p, in, fact(n->p[0]));
    case FK_SLOW: return fl_slow(p, in, fact(n->p[0]));
    case FK_REV: return fl_rev(p, in);
    case FK_PALIN: return fl_palindrome(p, in);
    case FK_PLY: return fl_ply(p, in, n->p[0]);
    case FK_DEGRADE: return fl_degrade(p, in, fr_make(n->p[0] * 5, 100), 0);
    case FK_EUCLID: return fl_euclid(p, in, n->p[0], n->p[1], n->p[2]);
    case FK_LATE: return fl_late(p, in, fr_make(n->p[0], 16));
    case FK_EVERY: {
        int x;
        switch (clampi(n->p[1], 0, EV_COUNT - 1)) {
        case EV_REV: x = fl_rev(p, in); break;
        case EV_FAST: x = fl_fast(p, in, fr_int(2)); break;
        case EV_PLY: x = fl_ply(p, in, 2); break;
        default: x = fl_degrade(p, in, fr_make(1, 2), 0); break;
        }
        return fl_first_of(p, n->p[0], x, in);
    }
    case FK_SWING: {
        const int k = clampi(n->p[0], 0, NSWING - 1);
        return fl_swing(p, in, fr_make(SWING[k].n, SWING[k].d), SWING_N[clampi(n->p[1], 0, NSWING_N - 1)]);
    }
    case FK_OFF: {   /* stack(pat, f(pat.late(t))) */
        int k[2], late = fl_late(p, in, fr_make(n->p[0], 16));
        if (n->p[1] && drum != 1) late = drum == 2 ? fl_transpose(p, late, n->p[1]) : fl_add(p, late, n->p[1]);   /* (2: a Chord line's notes) */
        k[0] = in; k[1] = late;
        return late < 0 ? -1 : fl_list(p, FP_STACK, k, NULL, 2);
    }
    case FK_ITER: {   /* slowcat(pat, pat.early(1/n), ...) */
        int k[8], i, cnt = clampi(n->p[0], 1, 8);
        for (i = 0; i < cnt; i++) if ((k[i] = i ? fl_late(p, in, fr_make(-i, cnt)) : in) < 0) return -1;
        return fl_list(p, FP_CAT, k, NULL, cnt);
    }
    case FK_CHUNK: return fl_chunk(p, n->p[0], do_build(p, n->p[1], in), in);
    case FK_SOMETIMES: {   /* stack(pat.degradeBy(x), f(pat.undegradeBy(1 - x))) */
        const FRat x = fr_make(n->p[0] * 5, 100);
        int k[2];
        k[0] = fl_degrade(p, in, x, 0);
        k[1] = do_build(p, n->p[1], fl_undegrade(p, in, x));
        if (k[0] < 0 || k[1] < 0) return -1;
        return fl_add(p, fl_list(p, FP_STACK, k, NULL, 2), 0);   /* (Strudel joins over x, a pattern of cycles: parts cut where a cycle starts; add 0 cuts so) */
    }
    case FK_ARP: {
        char idx[32];
        const char *err;
        snprintf(idx, sizeof idx, "{%s}%%%d", ARP_IDX[clampi(n->p[0], 0, ARP_MODES - 1)], ARP_RATE[clampi(n->p[1], 0, NARP_RATE - 1)]);
        return fl_arp(p, in, fl_mini(p, idx, &err));
    }
    default: return in;   /* FK_NONE, FK_MOTION, FK_GATE: the notes pass through (the gate is the scheduler's) */
    }
}

/* a locked piece's atoms tagged with their steps (piece * 16 + step + 1): the nodes it just made, in the order written */
static void tag_piece(FPool *pool, int from, const FlLine *l, int k)
{
    uint8_t step[FL_STEPS * 3 * 4];
    Atoms at = {step, 0, (int)sizeof step};
    char mini[768];
    int i, j = 0;
    piece_mini(l, &l->piece[k], mini, sizeof mini, NULL, &at);
    if (at.n > at.max) return;
    for (i = from; i < pool->nn; i++) if (pool->node[i].op == FP_PURE) j++;
    if (j != at.n) return;   /* (not as written: untagged) */
    for (i = from, j = 0; i < pool->nn; i++)
        if (pool->node[i].op == FP_PURE) pool->node[i].val.tag = (uint8_t)(k * FL_STEPS + step[j++] + 1);
}

/* a piece's node, parsed once a line (as Strudel: a string, its own seeds); -1: it did not fit */
static int piece_node(FlProgram *out, const FlLine *l, int k, int *cache)
{
    if (cache[k] == -2) {
        char mini[768];
        const char *err;
        int flags;
        const int from = out->pool.nn;
        if (fl_piece_mini(l, &l->piece[k], mini, sizeof mini, &flags) >= (int)sizeof mini) return cache[k] = -1;
        cache[k] = fl_mini_ex(&out->pool, mini, flags, &err);
        if (cache[k] >= 0 && fl_piece_locked(l, &l->piece[k])) tag_piece(&out->pool, from, l, k);
    }
    return cache[k];
}

/* a chain's node: its pieces in turn (cat); nchain 0: silence */
static int chain_node(FlProgram *out, const FlLine *l, const uint8_t *chain, int nchain, int *cache)
{
    int kids[FL_CHAIN], i;
    if (!nchain) return fl_silence(&out->pool);
    for (i = 0; i < nchain; i++) if ((kids[i] = piece_node(out, l, chain[i] % FL_PIECES, cache)) < 0) return -1;
    return nchain == 1 ? kids[0] : fl_list(&out->pool, FP_CAT, kids, NULL, nchain);
}

/* does anything in these chains play? */
static int chain_any(const FlLine *l, const uint8_t *chain, int n)
{
    int i;
    for (i = 0; i < n; i++) if (!fl_piece_empty(l, &l->piece[chain[i] % FL_PIECES])) return 1;
    return 0;
}

/* a line's music before its transforms: its chain (or its hold), or in a song each entry's; -1 nothing to play, -2 full */
static int line_body(const FlProject *pr, FlProgram *out, int ln)
{
    const FlLine *l = &pr->line[ln];
    const uint8_t *chain;
    const int nchain = fl_line_chain(pr, ln, &chain);
    int root, i, cache[FL_PIECES], any = 0;
    for (i = 0; i < FL_PIECES; i++) cache[i] = -2;
    if (fl_song_active(pr)) {   /* arrange: each entry's chain sped up by its bars, in a sequence weighted by them, slowed by them all */
        int kids[FL_SONG], total = 0, n = 0;
        uint16_t w[FL_SONG];
        for (i = 0; i < pr->nsong; i++) {
            const uint8_t *ch;
            const int nc = fl_song_line(pr, i, ln, &ch), b = pr->song[i].bars;
            if (!b) continue;
            if (chain_any(l, ch, nc)) any = 1;
            kids[n] = chain_node(out, l, ch, nc, cache);
            if (kids[n] >= 0 && b > 1) kids[n] = fl_fast(&out->pool, kids[n], fr_int(b));
            if (kids[n] < 0) return -2;
            w[n++] = (uint16_t)b; total += b;
        }
        if (!any) return -1;
        root = n == 1 ? kids[0] : fl_list(&out->pool, FP_SEQ, kids, w, n);
        if (root >= 0 && total > 1) root = fl_slow(&out->pool, root, fr_int(total));
        if (root >= 0 && pr->song_start) root = fl_late(&out->pool, root, fr_int((int64_t)pr->song_start));
    } else {
        if (!nchain || !chain_any(l, chain, nchain)) return -1;   /* (nothing to play: no nodes spent) */
        root = chain_node(out, l, chain, nchain, cache);
    }
    return root < 0 ? -2 : root;
}

/* the chords a Pad follows: line f's, when it is a Chord line (muted or not); -1 none */
static int followed(const FlProject *pr, int ln)
{
    int mode, anchor, f;
    fl_line_voice(&pr->line[ln], &mode, &anchor, &f);
    return f >= 0 && f != ln && pr->line[f].kind == FK_CHORD ? f : -1;
}

int fl_compile(const FlProject *pr, FlProgram *out)
{
    int ln;
    fl_pool_reset(&out->pool);
    out->gen++;
    out->proj = pr;
    for (ln = 0; ln < FL_LINES; ln++) {
        const FlLine *l = &pr->line[ln];
        const unsigned perf = line_perf(pr, ln);
        const int f = followed(pr, ln);
        int root, i, mode, anchor, fl, vals;
        FlOut *o = &out->out[ln];
        o->root = -1;
        o->drum = l->kind == FK_BEAT;
        o->inst = (uint8_t)clampi(l->inst, 0, FL_INSTR - 1);
        o->scale = (uint8_t)clampi(l->scale, 0, NSCALES - 1);
        o->key = (uint8_t)clampi(l->key, 0, 11);
        o->octave = (uint8_t)clampi(l->oct, 0, 7);
        if (l->mute) continue;
        vals = o->drum ? 1 : l->kind == FK_CHORD ? 2 : 0;   /* (xf_build: what OFF's sums add to) */
        root = line_body(pr, out, ln);
        if (root == -2) { out->pool.full = 1; continue; }
        if (root < 0) continue;
        fl_line_voice(l, &mode, &anchor, &fl);
        if (l->kind == FK_CHORD) root = fl_voice(&out->pool, root, anchor, mode);   /* chord(..).voicing(), then the transforms */
        for (i = 0; root >= 0 && i < l->nxf; i++) root = xf_build(&out->pool, &l->xf[i], root, vals);
        if (root >= 0 && f >= 0) {   /* n(..).set(chord(..)).voicing(): the chord line's chords, before its transforms */
            const int ch = line_body(pr, out, f);
            if (ch == -2) { out->pool.full = 1; continue; }
            root = ch < 0 ? fl_silence(&out->pool) : fl_follow(&out->pool, root, ch, anchor, mode);
        }
        for (i = 0; root >= 0 && i < FL_PERF_N; i++) if (perf >> i & 1u) {
            const FlXf x = perf_xf(i);
            const int every = pr->perf_every[i];
            root = every > 1 ? fl_first_of(&out->pool, every, xf_build(&out->pool, &x, root, vals), root) : xf_build(&out->pool, &x, root, vals);
        }
        if (root < 0) continue;
        o->root = root;
    }
    return out->pool.full ? -1 : 0;
}

int fl_out_note(const FlOut *o, FVal v)
{
    if (o->drum) return v.kind == FV_LANE ? v.n % FL_LANES : ((v.n % FL_LANES) + FL_LANES) % FL_LANES;
    if (v.kind == FV_NOTE) return v.n;
    if (v.kind == FV_DEGREE) {
        const int n = SCALES[o->scale].n, d = v.n;
        const int q = d >= 0 ? d / n : -((-d + n - 1) / n), r = d - q * n;
        const int iv = o->scale == NSCALES - 1 ? r : SCALES[o->scale].iv[r];
        const int note = (o->octave + 1) * 12 + o->key + iv + 12 * q;
        return note < 0 || note > 127 ? -1 : note;
    }
    return -1;
}

/* ---- motion ---- */

static double mo_shape(int shape, double ph, double cyc)   /* ph: 0..1 through the period; -1..1 */
{
    switch (shape) {
    case MO_SINE: {   /* (a parabola a half: no libm) */
        const double x = ph < 0.5 ? ph : ph - 0.5, y = 16.0 * x * (0.5 - x);
        return ph < 0.5 ? y : -y;
    }
    case MO_TRI: return ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph;
    case MO_SAW: return 2.0 * ph - 1.0;
    case MO_RAMP: return 1.0 - 2.0 * ph;
    case MO_SQUARE: return ph < 0.5 ? 1.0 : -1.0;
    default: return 2.0 * fl_time_rand(cyc) - 1.0;   /* random: a new value each period, held */
    }
}

int fl_line_motion(const FlLine *l, double pos, int8_t mod[FL_LOCKS])
{
    int i, k, any = 0, acc[FL_LOCKS] = {0, 0, 0, 0}, on[FL_LOCKS] = {0, 0, 0, 0};
    for (i = 0; i < l->nxf; i++) {
        const FlXf *x = &l->xf[i];
        if (x->kind != FK_MOTION || !x->p[3] || x->p[0] >= FL_MOVE_GATE) continue;
        {
            const int pk = clampi(x->p[2], 0, NMO_PERIOD - 1), t = clampi(x->p[0], 0, FL_LOCKS - 1);
            const double per = (double)MO_PERIOD[pk].n / MO_PERIOD[pk].d, c = pos / per, ph = c - fl_floor(c);
            acc[t] += (int)(mo_shape(clampi(x->p[1], 0, MO_SHAPES - 1), ph, fl_floor(c)) * x->p[3] * 5.0);
            on[t] = 1; any = 1;
        }
    }
    for (k = 0; k < FL_LOCKS; k++) mod[k] = on[k] ? (int8_t)clampi(acc[k], -100, 100) : (int8_t)FL_MOD_NONE;
    return any;
}

int fl_line_gate(const FlLine *l, double pos)
{
    int i, g = FL_GATE_DEFAULT, acc = 0;
    for (i = 0; i < l->nxf; i++) if (l->xf[i].kind == FK_GATE) g = clampi(l->xf[i].p[0], 1, 40) * 5;   /* (the last one: as Strudel's) */
    for (i = 0; i < l->nxf; i++) {
        const FlXf *x = &l->xf[i];
        if (x->kind != FK_MOTION || !x->p[3] || x->p[0] < FL_MOVE_GATE) continue;
        {
            const int pk = clampi(x->p[2], 0, NMO_PERIOD - 1);
            const double per = (double)MO_PERIOD[pk].n / MO_PERIOD[pk].d, c = pos / per, ph = c - fl_floor(c);
            acc += (int)(mo_shape(clampi(x->p[1], 0, MO_SHAPES - 1), ph, fl_floor(c)) * x->p[3] * 5.0);
        }
    }
    return clampi(g + acc, 5, 200);
}
