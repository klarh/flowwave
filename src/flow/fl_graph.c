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
const char *fl_key_name(int k) { return KEYS[clampi(k, 0, 11)]; }

void fl_piece_init(FlPiece *pc)
{
    int i;
    memset(pc, 0, sizeof *pc);
    pc->len = 16;
    for (i = 0; i < FL_STEPS; i++) { pc->step[i].ratchet = 1; pc->step[i].len = 1; }
}

void fl_line_init(FlLine *l, int kind, int inst)
{
    int i;
    memset(l, 0, sizeof *l);
    l->kind = (uint8_t)kind;
    l->inst = (uint8_t)inst;
    l->oct = 3;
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
    default: break;
    }
}

void fl_project_init(FlProject *p)
{
    static const uint8_t kind[FL_LINES] = {FK_BEAT, FK_PAD, FK_PAD, FK_PAD, FK_BEAT, FK_PAD, FK_PAD, FK_PAD};
    int i;
    memset(p, 0, sizeof *p);
    p->bpm = 120;
    for (i = 0; i < FL_LINES; i++) fl_line_init(&p->line[i], kind[i], i % FL_INSTR);
    /* something to start from: a beat, and a bass line */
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
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_DEGRADE: case FK_LATE: return 1;
    case FK_EUCLID: return 3;
    case FK_EVERY: return 2;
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
    case FK_DEGRADE: return snprintf(b, (size_t)len, "%d%%", v * 5);
    case FK_LATE: return snprintf(b, (size_t)len, "%d/16", v);
    case FK_EVERY: return i == 1 ? snprintf(b, (size_t)len, "%s", EVERY_NAME[clampi(v, 0, EV_COUNT - 1)]) : snprintf(b, (size_t)len, "%d", v);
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
    default: return;
    }
    x->p[i] = (int8_t)clampi(x->p[i] + d, lo, hi);
    if (x->kind == FK_EUCLID) {   /* pulses and rotation within the steps */
        x->p[0] = (int8_t)clampi(x->p[0], 0, x->p[1]);
        x->p[2] = (int8_t)clampi(x->p[2], 0, x->p[1] - 1);
    }
}

int fl_src_param_count(const FlLine *l) { return l->kind == FK_BEAT ? 1 : 4; }

const char *fl_src_param_name(const FlLine *l, int i)
{
    static const char *const pad[4] = {"STEPS", "OCT", "SCALE", "KEY"};
    if (l->kind == FK_BEAT) return i == 0 ? "STEPS" : "";
    return i >= 0 && i < 4 ? pad[i] : "";
}

int fl_src_param_text(const FlLine *l, const FlPiece *pc, int i, char *b, int len)
{
    switch (i) {
    case 0: return snprintf(b, (size_t)len, "%d", pc->len);
    case 1: return snprintf(b, (size_t)len, "%d", l->oct);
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
    case 1: l->oct = (int8_t)clampi(l->oct + d, 0, 7); break;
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

int fl_piece_mini(const FlLine *l, const FlPiece *pc, char *buf, int len, int *flags)
{
    Out o = {buf, 0, len};
    const int steps = clampi(pc->len, 1, FL_STEPS);
    char tok[FL_STEPS][TOK];
    uint8_t w[FL_STEPS];
    int i, nt = 0;
    if (len > 0) buf[0] = 0;
    if (flags) *flags = l->kind == FK_BEAT ? FL_MINI_DRUMS : 0;
    if (l->kind == FK_PAD) {
        static const char *const chance[4] = {"", "?0.25", "?0.5", "?0.75"};
        for (i = 0; i < steps;) {
            const FlStep *s = &pc->step[i];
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
    } else {
        int ln, any = 0;
        const uint16_t mask = (uint16_t)((1u << steps) - 1u);
        for (ln = 0; ln < FL_LANES; ln++) {
            const uint16_t bits = pc->lane[ln] & mask;
            if (!bits) continue;
            if (any) put(&o, ", ");
            any = 1;
            for (i = 0; i < steps; i++) { snprintf(tok[i], TOK, "%s", (bits >> i) & 1u ? fl_mini_drum_name(ln) : "~"); w[i] = 1; }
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

static void xf_code(Out *o, const FlXf *n)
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

int fl_line_code(const FlLine *l, char *buf, int len, int style)
{
    Out o = {buf, 0, len};
    char mini[512];
    const int test = style == FL_CODE_TEST, many = l->nchain > 1;
    int i;
    if (len > 0) buf[0] = 0;
    if (!test) put(&o, l->kind == FK_BEAT ? "s(" : "n(");
    if (many) put(&o, "cat(");
    for (i = 0; i < l->nchain; i++) {
        if (i) put(&o, ", ");
        fl_piece_mini(l, &l->piece[l->chain[i] % FL_PIECES], mini, sizeof mini, NULL);
        put(&o, test ? "mini(\"" : "\"");
        put(&o, mini);
        put(&o, test ? "\")" : "\"");
    }
    if (many) put(&o, ")");
    if (!test) put(&o, ")");
    if (!test && l->kind == FK_PAD) {
        char sc[64];
        snprintf(sc, sizeof sc, ".scale(\"%s%d:%s\")", KEYS[clampi(l->key, 0, 11)], l->oct, SCALES[clampi(l->scale, 0, NSCALES - 1)].code);
        put(&o, sc);
    }
    for (i = 0; i < l->nxf; i++) xf_code(&o, &l->xf[i]);
    return o.n;
}

/* ---- compilation ---- */

static FRat fact(int k) { k = clampi(k, 0, NFACT - 1); return fr_make(FACT[k].n, FACT[k].d); }

static int xf_build(FPool *p, const FlXf *n, int in)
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
    int ln, bad = 0;
    fl_pool_reset(&out->pool);
    out->gen++;
    for (ln = 0; ln < FL_LINES; ln++) {
        const FlLine *l = &pr->line[ln];
        int root = -1, i, pr_root[FL_PIECES], kids[FL_CHAIN], any = 0;
        FlOut *o = &out->out[ln];
        o->root = -1;
        o->drum = l->kind == FK_BEAT;
        o->inst = (uint8_t)clampi(l->inst, 0, FL_INSTR - 1);
        o->scale = (uint8_t)clampi(l->scale, 0, NSCALES - 1);
        o->key = (uint8_t)clampi(l->key, 0, 11);
        o->octave = (uint8_t)clampi(l->oct, 0, 7);
        if (l->mute || !l->nchain) continue;
        for (i = 0; i < l->nchain; i++) if (!fl_piece_empty(l, &l->piece[l->chain[i] % FL_PIECES])) any = 1;
        if (!any) continue;   /* (nothing to play: no nodes spent) */
        for (i = 0; i < FL_PIECES; i++) pr_root[i] = -2;
        for (i = 0; i < l->nchain && !bad; i++) {   /* each distinct piece parsed once (as Strudel: a string, its own seeds) */
            const int k = l->chain[i] % FL_PIECES;
            if (pr_root[k] == -2) {
                char mini[512];
                const char *err;
                int flags;
                if (fl_piece_mini(l, &l->piece[k], mini, sizeof mini, &flags) >= (int)sizeof mini) { bad = 1; break; }
                pr_root[k] = fl_mini_ex(&out->pool, mini, flags, &err);
            }
            if ((kids[i] = pr_root[k]) < 0) bad = 1;
        }
        if (bad) { bad = 0; out->pool.full = 1; continue; }
        root = l->nchain == 1 ? kids[0] : fl_list(&out->pool, FP_CAT, kids, NULL, l->nchain);
        for (i = 0; root >= 0 && i < l->nxf; i++) root = xf_build(&out->pool, &l->xf[i], root);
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
