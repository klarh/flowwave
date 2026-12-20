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
static const char *const EVERY_NAME[EV_COUNT] = {"REV", "FAST 2", "PLY 2", "DEGRADE"};

int fl_scale_count(void) { return NSCALES; }
const char *fl_scale_name(int i) { return i >= 0 && i < NSCALES ? SCALES[i].name : "?"; }

static const char *const KIND_NAME[FK_COUNT] = {"-", "PAD", "BEAT", "FAST", "SLOW", "REV", "PALIN", "PLY", "DEGRADE", "EUCLID", "LATE", "EVERY"};
const char *fl_kind_name(int k) { return k >= 0 && k < FK_COUNT ? KIND_NAME[k] : "?"; }

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void fl_node_init(FlNode *n, int kind)
{
    int i;
    memset(n, 0, sizeof *n);
    n->kind = (uint8_t)kind;
    switch (kind) {
    case FK_PAD:
        n->p[0] = 16; n->p[1] = 3; n->p[2] = 0; n->p[3] = 0;
        for (i = 0; i < FL_STEPS; i++) { n->u.step[i].ratchet = 1; n->u.step[i].len = 1; }
        break;
    case FK_BEAT: n->p[0] = 16; n->p[1] = 0; break;
    case FK_FAST: case FK_SLOW: n->p[0] = 5; break;   /* 2 */
    case FK_PLY: n->p[0] = 2; break;
    case FK_DEGRADE: n->p[0] = 10; break;           /* 50 % */
    case FK_EUCLID: n->p[0] = 3; n->p[1] = 8; n->p[2] = 0; break;
    case FK_LATE: n->p[0] = 1; break;
    case FK_EVERY: n->p[0] = 4; n->p[1] = EV_REV; break;
    default: break;
    }
}

void fl_project_init(FlProject *p)
{
    int t;
    memset(p, 0, sizeof *p);
    p->bpm = 120;
    for (t = 0; t < FL_TRACKS; t++) {
        fl_node_init(&p->track[t].chain[0], t == 0 ? FK_BEAT : FK_PAD);
        p->track[t].n = 1;
    }
    /* something to start from: a beat, and a bass line on track 2 */
    p->track[0].chain[0].u.lane[0] = 0x1111;
    p->track[0].chain[0].u.lane[1] = 0x1010;
    p->track[0].chain[0].u.lane[2] = 0x5555;
    {
        static const int8_t deg[16] = {0, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 3, 0, 0, 0};
        FlNode *pad = &p->track[1].chain[0];
        int i;
        pad->p[1] = 2;
        for (i = 0; i < 16; i += 4) { pad->u.step[i].on = 1; pad->u.step[i].deg = deg[i]; }
    }
}

int fl_pad_len(const FlNode *n) { return fl_kind_is_source(n->kind) ? clampi(n->p[0], 1, FL_STEPS) : 0; }

int fl_param_count(const FlNode *n)
{
    switch (n->kind) {
    case FK_PAD: return 4;
    case FK_BEAT: return 2;
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_DEGRADE: case FK_LATE: return 1;
    case FK_EUCLID: return 3;
    case FK_EVERY: return 2;
    default: return 0;
    }
}

const char *fl_param_name(const FlNode *n, int i)
{
    static const char *const pad[4] = {"STEPS", "OCT", "SCALE", "KEY"}, *const beat[2] = {"STEPS", "LANE"},
                             *const euc[3] = {"PULSES", "STEPS", "ROT"}, *const every[2] = {"EVERY", "DO"};
    switch (n->kind) {
    case FK_PAD: return i < 4 ? pad[i] : "";
    case FK_BEAT: return i < 2 ? beat[i] : "";
    case FK_FAST: case FK_SLOW: return i == 0 ? "BY" : "";
    case FK_PLY: return i == 0 ? "TIMES" : "";
    case FK_DEGRADE: return i == 0 ? "DROP" : "";
    case FK_LATE: return i == 0 ? "SHIFT" : "";
    case FK_EUCLID: return i < 3 ? euc[i] : "";
    case FK_EVERY: return i < 2 ? every[i] : "";
    default: return "";
    }
}

int fl_param_text(const FlNode *n, int i, char *b, int len)
{
    static const char *const lanes[FL_LANES] = {"BD", "SD", "CH", "OH", "CP", "LT", "HT", "RIM"};
    const int v = n->p[i];
    switch (n->kind) {
    case FK_PAD:
        if (i == 2) return snprintf(b, (size_t)len, "%s", fl_scale_name(v));
        if (i == 3) return snprintf(b, (size_t)len, "%s", KEYS[clampi(v, 0, 11)]);
        return snprintf(b, (size_t)len, "%d", v);
    case FK_BEAT: return i == 1 ? snprintf(b, (size_t)len, "%s", lanes[clampi(v, 0, FL_LANES - 1)]) : snprintf(b, (size_t)len, "%d", v);
    case FK_FAST: case FK_SLOW: {
        const int k = clampi(v, 0, NFACT - 1);
        return FACT[k].d == 1 ? snprintf(b, (size_t)len, "%d", FACT[k].n) : snprintf(b, (size_t)len, "%d/%d", FACT[k].n, FACT[k].d);
    }
    case FK_DEGRADE: return snprintf(b, (size_t)len, "%d%%", v * 5);
    case FK_LATE: return snprintf(b, (size_t)len, "%d/16", v);
    case FK_EVERY: return i == 1 ? snprintf(b, (size_t)len, "%s", EVERY_NAME[clampi(v, 0, EV_COUNT - 1)]) : snprintf(b, (size_t)len, "%d", v);
    default: return snprintf(b, (size_t)len, "%d", v);
    }
}

void fl_param_delta(FlNode *n, int i, int d)
{
    int v, lo = 0, hi = 0;
    if (i < 0 || i >= fl_param_count(n)) return;
    v = n->p[i] + d;
    switch (n->kind) {
    case FK_PAD: lo = i == 0 ? 1 : i == 1 ? 0 : 0; hi = i == 0 ? 16 : i == 1 ? 7 : i == 2 ? NSCALES - 1 : 11; break;
    case FK_BEAT: lo = i == 0 ? 1 : 0; hi = i == 0 ? 16 : FL_LANES - 1; break;
    case FK_FAST: case FK_SLOW: lo = 0; hi = NFACT - 1; break;
    case FK_PLY: lo = 2; hi = 8; break;
    case FK_DEGRADE: lo = 0; hi = 20; break;
    case FK_LATE: lo = 0; hi = 15; break;
    case FK_EUCLID: lo = i == 1 ? 1 : 0; hi = 16; break;
    case FK_EVERY: lo = i == 0 ? 2 : 0; hi = i == 0 ? 16 : EV_COUNT - 1; break;
    default: return;
    }
    n->p[i] = (int8_t)clampi(v, lo, hi);
    if (n->kind == FK_EUCLID) {   /* pulses and rotation within the steps */
        n->p[0] = (int8_t)clampi(n->p[0], 0, n->p[1]);
        n->p[2] = (int8_t)clampi(n->p[2], 0, n->p[1] - 1);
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
#define TOK 24
static void seq_text(Out *o, char (*tok)[TOK], const uint8_t *w, int n)
{
    int per = n, i, p2;
    for (i = 0; i < n; i++) if (strchr(tok[i], '<')) break;   /* (an alternation in a repeated part would turn each repeat, not each cycle) */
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

int fl_source_mini(const FlNode *n, char *buf, int len, int *flags)
{
    Out o = {buf, 0, len};
    const int steps = fl_pad_len(n);
    char tok[FL_STEPS][TOK];
    uint8_t w[FL_STEPS];
    int i, nt = 0;
    if (len > 0) buf[0] = 0;
    if (flags) *flags = n->kind == FK_BEAT ? FL_MINI_DRUMS : 0;
    if (n->kind == FK_PAD) {
        static const char *const chance[4] = {"", "?0.25", "?0.5", "?0.75"};
        for (i = 0; i < steps;) {
            const FlStep *s = &n->u.step[i];
            const int wt = s->on ? clampi(s->len, 1, steps - i) : 1;
            Out t = {tok[nt], 0, TOK};
            tok[nt][0] = 0;
            if (!s->on) put(&t, "~");
            else {
                if (s->alt_on) putf(&t, "<%d %d>", s->deg, s->alt); else putf(&t, "%d", s->deg, 0);
                if (s->ratchet > 1) putf(&t, "*%d", s->ratchet, 0);
                put(&t, chance[s->chance & 3]);
            }
            w[nt++] = (uint8_t)wt;
            i += wt;
        }
        seq_text(&o, tok, w, nt);
    } else if (n->kind == FK_BEAT) {
        int l, any = 0;
        const uint16_t mask = (uint16_t)((1u << steps) - 1u);
        for (l = 0; l < FL_LANES; l++) {
            const uint16_t bits = n->u.lane[l] & mask;
            if (!bits) continue;
            if (any) put(&o, ", ");
            any = 1;
            for (i = 0; i < steps; i++) { snprintf(tok[i], TOK, "%s", (bits >> i) & 1u ? fl_mini_drum_name(l) : "~"); w[i] = 1; }
            seq_text(&o, tok, w, steps);
        }
        if (!any) put(&o, "~");
    }
    return o.n;
}

static void factor_text(Out *o, int k)
{
    k = clampi(k, 0, NFACT - 1);
    if (FACT[k].d == 1) putf(o, "%d", FACT[k].n, 0); else putf(o, "%d/%d", FACT[k].n, FACT[k].d);
}

static void xf_code(Out *o, const FlNode *n)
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
    default: break;
    }
}

int fl_track_code(const FlTrack *t, char *buf, int len)
{
    Out o = {buf, 0, len};
    char mini[512];
    const FlNode *src = &t->chain[0];
    int i;
    if (len > 0) buf[0] = 0;
    if (!t->n || !fl_kind_is_source(src->kind)) { put(&o, "silence"); return o.n; }
    fl_source_mini(src, mini, sizeof mini, NULL);
    put(&o, src->kind == FK_BEAT ? "s(\"" : "n(\"");
    put(&o, mini);
    put(&o, "\")");
    if (src->kind == FK_PAD) {
        char sc[64];
        snprintf(sc, sizeof sc, ".scale(\"%s%d:%s\")", KEYS[clampi(src->p[3], 0, 11)], src->p[1], SCALES[clampi(src->p[2], 0, NSCALES - 1)].code);
        put(&o, sc);
    }
    for (i = 1; i < t->n; i++) xf_code(&o, &t->chain[i]);
    return o.n;
}

/* ---- compilation ---- */

static FRat fact(int k) { k = clampi(k, 0, NFACT - 1); return fr_make(FACT[k].n, FACT[k].d); }

static int xf_build(FPool *p, const FlNode *n, int in)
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
    default: return in;   /* FK_NONE: passes through */
    }
}

int fl_compile(const FlProject *pr, FlProgram *out)
{
    int t, bad = 0;
    fl_pool_reset(&out->pool);
    out->gen++;
    for (t = 0; t < FL_TRACKS; t++) {
        const FlTrack *tr = &pr->track[t];
        const FlNode *src = &tr->chain[0];
        char mini[512];
        const char *err;
        int flags, root, i;
        FlOut *o = &out->out[t];
        o->root = -1;
        o->drum = src->kind == FK_BEAT;
        o->scale = (uint8_t)clampi(src->p[2], 0, NSCALES - 1);
        o->key = (uint8_t)clampi(src->p[3], 0, 11);
        o->octave = (uint8_t)clampi(src->p[1], 0, 7);
        if (!tr->n || !fl_kind_is_source(src->kind)) continue;
        if (fl_source_mini(src, mini, sizeof mini, &flags) >= (int)sizeof mini) { bad = 1; continue; }
        root = fl_mini_ex(&out->pool, mini, flags, &err);
        for (i = 1; root >= 0 && i < tr->n; i++) root = xf_build(&out->pool, &tr->chain[i], root);
        if (root < 0) { bad = 1; continue; }
        o->root = root;
    }
    return bad || out->pool.full ? -1 : 0;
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
