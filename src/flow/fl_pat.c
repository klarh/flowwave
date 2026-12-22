/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the pattern engine's queries. Written from Strudel's documented behaviour (strudel.cc technical manual); the
 * differential tests (tests/flow/) are what says it matches. */
#include <string.h>
#include "fl_pat.h"

int fl_rat_overflow;
FL_MUL64_IMPL

/* ---- the pool ---- */

void fl_pool_reset(FPool *p) { p->nn = 0; p->nk = 0; p->full = 0; }

static int node_new(FPool *p, FOp op)
{
    FNode *n;
    if (p->nn >= FL_MAX_NODES) { p->full = 1; return -1; }
    n = &p->node[p->nn];
    memset(n, 0, sizeof *n);
    n->op = (uint8_t)op;
    n->r = fr_int(1);
    return p->nn++;
}

int fl_silence(FPool *p) { return node_new(p, FP_SILENCE); }

int fl_pure(FPool *p, FVal v)
{
    int i = node_new(p, FP_PURE);
    if (i >= 0) p->node[i].val = v;
    return i;
}

int fl_list(FPool *p, FOp op, const int *kids, const uint16_t *weights, int n)
{
    int i, k;
    if (n <= 0) return fl_silence(p);
    if (n > 255 || p->nk + n > FL_MAX_KIDS) { p->full = 1; return -1; }
    for (k = 0; k < n; k++) if (kids[k] < 0) return -1;
    i = node_new(p, op);
    if (i < 0) return -1;
    p->node[i].nkids = (uint8_t)n;
    p->node[i].kid0 = (uint16_t)p->nk;
    for (k = 0; k < n; k++) {
        p->kids[p->nk] = (uint16_t)kids[k];
        p->weight[p->nk] = weights ? (weights[k] ? weights[k] : 1) : 1;
        p->nk++;
    }
    return i;
}

int fl_unary(FPool *p, FOp op, int kid, FRat r, int i0, int i1, int i2)
{
    int i;
    if (kid < 0) return -1;
    i = fl_list(p, op, &kid, NULL, 1);
    if (i < 0) return -1;
    p->node[i].r = r;
    p->node[i].i0 = (int16_t)i0; p->node[i].i1 = (int16_t)i1; p->node[i].i2 = (int16_t)i2;
    return i;
}

int fl_fast(FPool *p, int kid, FRat f) { return fl_unary(p, FP_FAST, kid, f, 0, 0, 0); }
int fl_slow(FPool *p, int kid, FRat f) { return f.n == 0 ? fl_silence(p) : fl_unary(p, FP_FAST, kid, fr_div(fr_int(1), f), 0, 0, 0); }
int fl_late(FPool *p, int kid, FRat t) { return fl_unary(p, FP_LATE, kid, t, 0, 0, 0); }
int fl_rev(FPool *p, int kid) { return fl_unary(p, FP_REV, kid, fr_int(1), 0, 0, 0); }
int fl_ply(FPool *p, int kid, int n) { return fl_unary(p, FP_PLY, kid, fr_int(1), n, 0, 0); }
int fl_euclid(FPool *p, int kid, int pulses, int steps, int rot) { return fl_unary(p, FP_EUCLID, kid, fr_int(1), pulses, steps, rot); }
int fl_degrade(FPool *p, int kid, FRat amount, int seed) { return fl_unary(p, FP_DEGRADE, kid, amount, seed, 0, 0); }

static int of(FPool *p, int n, int which, int transformed, int plain)
{
    int k[2] = {transformed, plain}, i = fl_list(p, FP_OF, k, NULL, 2);
    if (i >= 0) { p->node[i].i0 = (int16_t)n; p->node[i].i1 = (int16_t)which; }
    return i;
}
int fl_first_of(FPool *p, int n, int transformed, int plain) { return of(p, n, 0, transformed, plain); }
int fl_last_of(FPool *p, int n, int transformed, int plain) { return of(p, n, n - 1, transformed, plain); }
int fl_palindrome(FPool *p, int kid) { return fl_last_of(p, 2, fl_rev(p, kid), kid); }
int fl_add(FPool *p, int kid, int n) { return fl_unary(p, FP_ADD, kid, fr_int(1), n, 0, 0); }
int fl_transpose(FPool *p, int kid, int n) { return fl_unary(p, FP_ADD, kid, fr_int(1), n, 1, 0); }
int fl_swing(FPool *p, int kid, FRat swing, int n) { return n < 1 ? -1 : fl_unary(p, FP_SWING, kid, swing, n, 0, 0); }
int fl_undegrade(FPool *p, int kid, FRat amount) { return fl_unary(p, FP_DEGRADE, kid, amount, 0, 1, 0); }
int fl_arp(FPool *p, int kid, int indices)
{
    int k[2];
    if (kid < 0 || indices < 0) return -1;
    k[0] = kid; k[1] = indices;
    return fl_list(p, FP_ARP, k, NULL, 2);
}
int fl_voice(FPool *p, int kid, int anchor, int mode)
{
    return fl_unary(p, FP_VOICE, kid, fr_int(1), anchor, mode, 0);
}
int fl_follow(FPool *p, int degrees, int chords, int anchor, int mode)
{
    int k[2], i;
    if (degrees < 0 || chords < 0) return -1;
    k[0] = degrees; k[1] = chords;
    i = fl_list(p, FP_FOLLOW, k, NULL, 2);
    if (i >= 0) { p->node[i].i0 = (int16_t)anchor; p->node[i].i1 = (int16_t)mode; }
    return i;
}

/* ---- chords ---- */

#include "fl_voicings.h"
#define NQUAL ((int)(sizeof QUAL / sizeof *QUAL))
int fl_chord_count(void) { return NQUAL; }
const char *fl_chord_sym(int q) { return q >= 0 && q < NQUAL ? QUAL[q].sym : "?"; }
int fl_chord_find(const char *s, int len)
{
    int q;
    for (q = 0; q < NQUAL; q++) if ((int)strlen(QUAL[q].sym) == len && !strncmp(QUAL[q].sym, s, (size_t)len)) return q;
    return -1;
}
static int vmod(int n, int m) { return ((n % m) + m) % m; }
/* renderVoicing: the voicing whose target (top: below, duck; bottom: above, root) is the fewest semitones from the anchor's
 * pitch class (the first of the nearest; root: always the first), placed so that its target is that far from the anchor */
int fl_chord_notes(int chord, int anchor, int mode, int *out)
{
    const int q = chord & 31, rc = (chord >> 5) % 12, ac = vmod(anchor, 12);
    const int top = mode == FL_VMODE_BELOW || mode == FL_VMODE_DUCK, mult = top ? 1 : -1;
    const uint8_t *v, *best = NULL;
    int i, k, n = 0, min = 99, bd = 0;
    if (q >= NQUAL) return 0;
    v = &VDATA[QUAL[q].at];
    for (i = 0; i < QUAL[q].nv; i++, v += v[0] + 1) {
        const int t = top ? v[v[0]] : v[1], d = vmod((ac - t - rc) * mult, 12);
        if (d < min || (mode == FL_VMODE_ROOT && !i)) { min = d; best = v; bd = d * mult; }
        if (mode == FL_VMODE_ROOT) break;
    }
    if (!best) return 0;
    {
        const int t = top ? best[best[0]] : best[1], base = anchor - bd - t;
        for (k = 1; k <= best[0]; k++) {
            const int m = base + best[k];
            if (mode == FL_VMODE_DUCK && m == anchor) continue;
            out[n++] = m;
        }
    }
    return n;
}

int fl_chunk(FPool *p, int n, int transformed, int plain)
{
    int k[2] = {transformed, plain}, i = fl_list(p, FP_CHUNK, k, NULL, 2);
    if (i >= 0) p->node[i].i0 = (int16_t)(n > 0 ? n : 1);
    return i;
}

/* ---- the arena ---- */

static int push(FArena *a, const FHap *h)
{
    if (a->n >= a->cap) { a->overflow = 1; return -1; }
    a->h[a->n++] = *h;
    return 0;
}

static FSpan span(FRat b, FRat e) { FSpan s; s.b = b; s.e = e; return s; }
static FSpan span_add(FSpan s, FRat t) { return span(fr_add(s.b, t), fr_add(s.e, t)); }
static FSpan span_mul(FSpan s, FRat f) { return span(fr_mul(s.b, f), fr_mul(s.e, f)); }

/* Strudel's TimeSpan.intersection: a touching zero-width end does not count */
static int sect(FSpan x, FSpan y, FSpan *o)
{
    FRat b = fr_max(x.b, y.b), e = fr_min(x.e, y.e);
    if (fr_lt(e, b)) return 0;
    if (fr_eq(b, e)) {
        if (fr_eq(b, x.e) && fr_lt(x.b, x.e)) return 0;
        if (fr_eq(b, y.e) && fr_lt(y.b, y.e)) return 0;
    }
    *o = span(b, e);
    return 1;
}

static void haps_add(FArena *a, int from, FRat t)
{
    int i;
    for (i = from; i < a->n; i++) {
        a->h[i].part = span_add(a->h[i].part, t);
        if (a->h[i].has_whole) a->h[i].whole = span_add(a->h[i].whole, t);
    }
}

static void haps_mul(FArena *a, int from, FRat f)
{
    int i;
    for (i = from; i < a->n; i++) {
        a->h[i].part = span_mul(a->h[i].part, f);
        if (a->h[i].has_whole) a->h[i].whole = span_mul(a->h[i].whole, f);
    }
}

/* ---- the queries ---- */

typedef int (*cycle_fn)(const FPool *p, const FNode *n, FSpan s, FArena *a);

/* Strudel's splitQueries: the span cut at cycle boundaries (a zero-width span stays whole) */
static int split(const FPool *p, const FNode *n, FSpan s, FArena *a, cycle_fn fn)
{
    FRat b = s.b;
    if (fr_eq(s.b, s.e)) return fn(p, n, s, a);
    while (fr_lt(b, s.e)) {
        FRat e = fr_min(fr_next_sam(b), s.e);
        if (fn(p, n, span(b, e), a) < 0) return -1;
        b = e;
    }
    return 0;
}

static int q_pure(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    FHap h;
    (void)p;
    h.whole = span(fr_sam(s.b), fr_next_sam(s.b));
    h.part = s;
    h.v = n->val;
    h.has_whole = 1;
    return push(a, &h);
}

static int q_cat(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int64_t len = n->nkids, c = fr_floor_i(s.b);
    const int kid = p->kids[n->kid0 + fl_mod64(c, len)];
    const FRat offset = fr_int(c - fr_floor_i(fr_div(s.b, fr_int(len))));
    const int from = a->n;
    if (fl_query(p, kid, span_add(s, fr_sub(fr_int(0), offset)), a) < 0) return -1;
    haps_add(a, from, offset);
    return 0;
}

/* Strudel's _fastGap: each cycle of the kid squeezed into the start of the cycle, 1/factor of it, the rest silent.
 * (n: a node made on the stack: r the factor, i0 the kid) */
static int q_fastgap_cycle(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const FRat factor = n->r, one = fr_int(1), cycle = fr_sam(s.b);
    const FRat bpos = fr_min(fr_mul(fr_sub(s.b, cycle), factor), one), epos = fr_min(fr_mul(fr_sub(s.e, cycle), factor), one);
    int from = a->n, i;
    if (!fr_lt(bpos, one)) return 0;
    if (fl_query(p, n->i0, span(fr_add(cycle, bpos), fr_add(cycle, epos)), a) < 0) return -1;
    for (i = from; i < a->n; i++) {
        FHap *h = &a->h[i];
        const FRat begin = h->part.b, end = h->part.e, hc = fr_sam(begin);
        const FRat bp = fr_min(fr_div(fr_sub(begin, hc), factor), one), ep = fr_min(fr_div(fr_sub(end, hc), factor), one);
        const FSpan np = span(fr_add(hc, bp), fr_add(hc, ep));
        if (h->has_whole)
            h->whole = span(fr_sub(np.b, fr_div(fr_sub(begin, h->whole.b), factor)), fr_add(np.e, fr_div(fr_sub(h->whole.e, end), factor)));
        h->part = np;
    }
    return 0;
}

static int q_fastgap(const FPool *p, int kid, FRat factor, FSpan s, FArena *a)
{
    FNode tmp;
    if (fr_cmp(factor, fr_int(0)) <= 0) return 0;
    memset(&tmp, 0, sizeof tmp);
    tmp.op = FP_FASTGAP; tmp.r = factor; tmp.i0 = (int16_t)kid;
    return split(p, &tmp, s, a, q_fastgap_cycle);
}

/* Strudel's _compress(b, e): the kid's cycle played inside [b, e) of each cycle */
static int q_compress(const FPool *p, int kid, FRat b, FRat e, FSpan s, FArena *a)
{
    const FRat zero = fr_int(0), one = fr_int(1);
    int from = a->n;
    if (fr_lt(e, b) || fr_lt(one, b) || fr_lt(one, e) || fr_lt(b, zero) || fr_lt(e, zero) || fr_eq(b, e)) return 0;
    if (q_fastgap(p, kid, fr_div(one, fr_sub(e, b)), span_add(s, fr_sub(zero, b)), a) < 0) return -1;
    haps_add(a, from, b);
    return 0;
}

static int q_seq(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    int k;
    uint32_t total = 0, at = 0;
    for (k = 0; k < n->nkids; k++) total += p->weight[n->kid0 + k];
    for (k = 0; k < n->nkids; k++) {
        const uint32_t w = p->weight[n->kid0 + k];
        if (q_compress(p, p->kids[n->kid0 + k], fr_make(at, total), fr_make(at + w, total), s, a) < 0) return -1;
        at += w;
    }
    return 0;
}

static FSpan reflect(FSpan x, FRat cycle, FRat next)
{
    const FRat c = fr_add(cycle, next);
    return span(fr_sub(c, x.e), fr_sub(c, x.b));
}

static int q_rev(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const FRat cycle = fr_sam(s.b), next = fr_next_sam(s.b);
    int from = a->n, i;
    if (fl_query(p, p->kids[n->kid0], reflect(s, cycle, next), a) < 0) return -1;
    for (i = from; i < a->n; i++) {
        a->h[i].part = reflect(a->h[i].part, cycle, next);
        if (a->h[i].has_whole) a->h[i].whole = reflect(a->h[i].whole, cycle, next);
    }
    return 0;
}

static int q_of(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int64_t c = fr_floor_i(s.b);
    return fl_query(p, p->kids[n->kid0 + (fl_mod64(c, n->i0 > 0 ? n->i0 : 1) == n->i1 ? 0 : 1)], s, a);
}

/* (the kid's events at [from, mid), new ones written from mid on, then moved down to from) */
static int settle(FArena *a, int from, int mid)
{
    const int cnt = a->n - mid;
    memmove(&a->h[from], &a->h[mid], (size_t)cnt * sizeof(FHap));
    a->n = from + cnt;
    return 0;
}

/* ply n: each event split into n inside its whole (Strudel: fmap(pure(x).fast(n)).squeezeJoin()) */
static int q_ply(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int from = a->n, times = n->i0 > 0 ? n->i0 : 1;
    int mid, i, k;
    if (fl_query(p, p->kids[n->kid0], s, a) < 0) return -1;
    mid = a->n;
    for (i = from; i < mid; i++) {
        const FHap h = a->h[i];
        FRat len;
        if (!h.has_whole) continue;
        len = fr_sub(h.whole.e, h.whole.b);
        for (k = 0; k < times; k++) {
            FHap o = h;
            const FSpan sub = span(fr_add(h.whole.b, fr_mul(len, fr_make(k, times))), fr_add(h.whole.b, fr_mul(len, fr_make(k + 1, times))));
            if (!sect(sub, h.part, &o.part)) continue;
            o.whole = sub;
            if (push(a, &o) < 0) return -1;
        }
    }
    return settle(a, from, mid);
}

int fl_bjorklund(int pulses, int steps, int rot, uint8_t *out, int max)
{
    /* Tidal's / Strudel's: groups of bits, xs (starting [1]) and ys (starting [0]), folded until either count is <= 1 */
    uint64_t xs[64], ys[64];
    uint8_t xl[64], yl[64];
    int ons, offs, i, nx, ny, o = 0;
    uint8_t tmp[64];
    if (steps <= 0 || steps > 64 || steps > max) return -1;
    if (pulses < 0) pulses = 0;
    if (pulses > steps) pulses = steps;
    ons = pulses; offs = steps - pulses;
    for (i = 0; i < ons; i++) { xs[i] = 1; xl[i] = 1; }
    for (i = 0; i < offs; i++) { ys[i] = 0; yl[i] = 1; }
    nx = ons; ny = offs;
    while ((ons < offs ? ons : offs) > 1) {
        if (ons > offs) {   /* left: the first offs xs take a y each; the rest of xs become the ys */
            uint64_t nxs[64], nys[64]; uint8_t nxl[64], nyl[64]; int k, cut = offs, nnx = 0, nny = 0;
            for (k = 0; k < cut && k < ny; k++) { nxs[nnx] = xs[k] | ys[k] << xl[k]; nxl[nnx] = (uint8_t)(xl[k] + yl[k]); nnx++; }
            for (k = cut; k < nx; k++) { nys[nny] = xs[k]; nyl[nny] = xl[k]; nny++; }
            memcpy(xs, nxs, sizeof nxs); memcpy(xl, nxl, sizeof nxl); memcpy(ys, nys, sizeof nys); memcpy(yl, nyl, sizeof nyl);
            nx = nnx; ny = nny;
            { int t = ons; ons = offs; offs = t - offs; }
        } else {            /* right: each x takes one of the first ons ys; the rest of ys stay */
            uint64_t nys[64]; uint8_t nyl[64]; int k, nny = 0;
            for (k = 0; k < nx && k < ny; k++) { xs[k] = xs[k] | ys[k] << xl[k]; xl[k] = (uint8_t)(xl[k] + yl[k]); }
            for (k = ons; k < ny; k++) { nys[nny] = ys[k]; nyl[nny] = yl[k]; nny++; }
            memcpy(ys, nys, sizeof nys); memcpy(yl, nyl, sizeof nyl);
            ny = nny;
            offs = offs - ons;
        }
    }
    for (i = 0; i < nx; i++) { int b; for (b = 0; b < xl[i]; b++) tmp[o++] = (uint8_t)((xs[i] >> b) & 1u); }
    for (i = 0; i < ny; i++) { int b; for (b = 0; b < yl[i]; b++) tmp[o++] = (uint8_t)((ys[i] >> b) & 1u); }
    for (i = 0; i < steps; i++) out[i] = tmp[fl_mod64((int64_t)i - rot, steps)];   /* (Strudel's euclidRot: the rhythm moved later by rot) */
    return steps;
}

/* euclid: the kid's values on the steps of a Euclidean rhythm (Strudel: pat.struct(bjorklund...), the structure the rhythm's) */
static int q_euclid_cycle(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    uint8_t bits[64];
    const int steps = fl_bjorklund(n->i0, n->i1, n->i2, bits, 64);
    const FRat c = fr_sam(s.b);
    int k;
    if (steps <= 0) return 0;
    for (k = 0; k < steps; k++) {
        FSpan step, rpart;
        int from, mid, i;
        if (!bits[k]) continue;
        step = span(fr_add(c, fr_make(k, steps)), fr_add(c, fr_make(k + 1, steps)));
        if (!sect(step, s, &rpart)) continue;
        from = a->n;
        if (fl_query(p, p->kids[n->kid0], step, a) < 0) return -1;
        mid = a->n;
        for (i = from; i < mid; i++) {
            FHap o = a->h[i];
            if (!sect(a->h[i].part, rpart, &o.part)) continue;
            o.whole = step; o.has_whole = 1;
            if (push(a, &o) < 0) return -1;
        }
        settle(a, from, mid);
    }
    return 0;
}

double fl_time_rand(double x)
{
    /* Strudel's timeToRand: xorwise(trunc(frac(x / 300) * 2^29)), as JavaScript's 32-bit integer operations do it */
    double f = x / 300.0;
    int32_t s, t;
    f = f - fl_trunc(f);
    s = (int32_t)fl_trunc(f * 536870912.0);
    t = (int32_t)((uint32_t)s << 13) ^ s;
    t = (t >> 17) ^ t;
    t = (int32_t)((uint32_t)t << 5) ^ t;
    return fl_fabs((double)(t % 536870912) / 536870912.0);
}

static int q_degrade(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int from = a->n;
    const double amount = fr_to_d(n->r);
    const FRat off = fr_make(fl_mul64(3, n->i0), 10000);   /* mini '?': rand.early(0.0003 * seed) (Strudel 1.3's randOffset) */
    int i, o = from;
    if (fl_query(p, p->kids[n->kid0], s, a) < 0) return -1;
    for (i = from; i < a->n; i++) {
        const FRat t = a->h[i].has_whole ? a->h[i].whole.b : a->h[i].part.b;
        const double r = fl_time_rand(fr_to_d(fr_add(t, off)));
        if (n->i1 ? 1.0 - r > 1.0 - amount : r > amount) a->h[o++] = a->h[i];   /* (kept when rand > amount; i1: undegradeBy, as Strudel computes it) */
    }
    a->n = o;
    return 0;
}

/* swingBy(sw, n) = inside(n, late(stack(seq(0, ~), seq(~, sw/2).late(sw/2)))): in each 1/n window (w), its first half as it is,
 * and [w/2 + sw*w/2, w + sw*w/2) from the pattern later by sw*w/2 (the next window's start included); each part queried alone */
static int q_swing(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const FRat w = fr_make(1, n->i0), half = fr_mul(w, fr_make(1, 2)), sh = fr_mul(fr_mul(n->r, fr_make(1, 2)), w);
    const int kid = p->kids[n->kid0];
    const int64_t k0 = fr_floor_i(fr_div(s.b, w)) - 1, ke = fr_floor_i(fr_div(s.e, w)) + 1;
    int64_t k;
    for (k = k0; k <= ke; k++) {   /* the first halves, then the second (as Strudel's stack gives them: the order arp picks in) */
        const FRat b = fr_mul(fr_int(k), w);
        FSpan part;
        if (sect(span(b, fr_add(b, half)), s, &part)) { if (fl_query(p, kid, part, a) < 0) return -1; }
    }
    for (k = k0; k <= ke; k++) {
        const FRat b = fr_mul(fr_int(k), w);
        FSpan part;
        if (sect(span(fr_add(fr_add(b, half), sh), fr_add(fr_add(b, w), sh)), s, &part)) {
            const int from = a->n;
            if (fl_query(p, kid, span_add(part, fr_sub(fr_int(0), sh)), a) < 0) return -1;
            haps_add(a, from, sh);
        }
    }
    return 0;
}

/* fastChunk(n, f) = when(iterBack(n, seq(1, 0, ...)), f): cycle c's (c mod n)th window from f, the others plain, each window
 * queried alone */
static int q_chunk(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int64_t c = fr_floor_i(s.b), on = fl_mod64(c, n->i0);
    const FRat w = fr_make(1, n->i0);
    int k;
    for (k = 0; k < n->i0; k++) {
        const FRat b = fr_add(fr_int(c), fr_mul(fr_int(k), w));
        FSpan part;
        if (!sect(span(b, fr_add(b, w)), s, &part)) continue;
        if (fl_query(p, p->kids[n->kid0 + (k == on ? 0 : 1)], part, a) < 0) return -1;
    }
    return 0;
}

static int congruent(const FHap *x, const FHap *y)
{
    if (!x->has_whole || !y->has_whole) return !x->has_whole && !y->has_whole;
    return fr_eq(x->whole.b, y->whole.b) && fr_eq(x->whole.e, y->whole.e);
}

/* arp = arpWith(haps => indices.fmap(i => haps[i mod n])): pat.collect() (the events with the same whole, a group, in the
 * order queried; the group's part its first's), each group's indices queried over that part, each index an event with the
 * index's whole and part and the picked event's value (innerJoin) */
static int q_arp(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int from = a->n;
    int mid, i, j, k;
    if (fl_query(p, p->kids[n->kid0], s, a) < 0) return -1;
    mid = a->n;
    for (i = from; i < mid; i++) {
        int first = 1, cnt = 0, q0, q1;
        for (j = from; j < i && first; j++) if (congruent(&a->h[j], &a->h[i])) first = 0;
        if (!first) continue;   /* (in an earlier one's group) */
        for (j = i; j < mid; j++) if (congruent(&a->h[j], &a->h[i])) cnt++;
        q0 = a->n;
        if (fl_query(p, p->kids[n->kid0 + 1], a->h[i].part, a) < 0) return -1;
        q1 = a->n;
        for (k = q0; k < q1; k++) {
            const int vn = a->h[k].v.n;
            int pick = ((vn % cnt) + cnt) % cnt, c = 0;   /* (32-bit: the FM-1's compiler and a 64-bit op beside a 16-bit load: build.sh) */
            for (j = i; j < mid; j++) if (congruent(&a->h[j], &a->h[i]) && c++ == pick) break;
            a->h[k].v = a->h[j].v;
        }
    }
    return settle(a, from, mid);
}

/* a hap's part cut where cycles start (a pure's events, under an outer join): the rest pushed as haps of their own */
static int cut_cycles(FArena *a, int k)
{
    while (fr_lt(fr_next_sam(a->h[k].part.b), a->h[k].part.e)) {
        FHap rest = a->h[k];
        rest.part.b = fr_next_sam(a->h[k].part.b);
        a->h[k].part.e = rest.part.b;
        if (push(a, &rest) < 0) return -1;
        k = a->n - 1;
    }
    return 0;
}

/* voicing(): each chord event its notes, in the voicing's order (stack), each part cut at cycles; other values dropped */
static int q_voice(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int from = a->n;
    int mid, i, k, out[FL_VOICE_NOTES], keep = from;
    if (fl_query(p, p->kids[n->kid0], s, a) < 0) return -1;
    mid = a->n;
    for (i = from; i < mid; i++) {
        const FHap h = a->h[i];
        int cnt;
        if (h.v.kind != FV_CHORD) continue;
        cnt = fl_chord_notes(h.v.n, n->i0, n->i1, out);
        for (k = 0; k < cnt; k++) {
            FHap x = h;
            x.v.kind = FV_NOTE; x.v.n = (int16_t)out[k];
            if (push(a, &x) < 0) return -1;
        }
    }
    for (i = mid; i < a->n; i++) a->h[keep++] = a->h[i];   /* (the chords out, their notes in their place) */
    a->n = keep;
    for (i = from; i < keep; i++) if (cut_cycles(a, i) < 0) return -1;
    return 0;
}

/* n(degrees).set(chords).voicing(): appLeft (each degree's whole or part queried in the chords; part the intersection,
 * whole the degree's), then each the voicing's note it counts to (scaleStep: past the top, an octave up), cut at cycles */
static int q_follow(const FPool *p, const FNode *n, FSpan s, FArena *a)
{
    const int from = a->n;
    int mid, i, j;
    if (fl_query(p, p->kids[n->kid0], s, a) < 0) return -1;
    mid = a->n;
    for (i = from; i < mid; i++) {
        const FHap h = a->h[i];
        const int q0 = a->n;
        int q1;
        if (fl_query(p, p->kids[n->kid0 + 1], h.has_whole ? h.whole : h.part, a) < 0) return -1;
        q1 = a->n;
        for (j = q0; j < q1; j++) {
            FHap x = a->h[j];
            FSpan part;
            int notes[FL_VOICE_NOTES], cnt, d, len;
            if (x.v.kind != FV_CHORD || h.v.kind != FV_DEGREE || !sect(h.part, x.part, &part)) { x.v.kind = 0xFF; a->h[j] = x; continue; }
            cnt = fl_chord_notes(x.v.n, n->i0, n->i1, notes);
            if (!cnt) { x.v.kind = 0xFF; a->h[j] = x; continue; }
            len = cnt; d = h.v.n;
            x.whole = h.whole; x.has_whole = h.has_whole; x.part = part;
            x.v = h.v; x.v.kind = FV_NOTE;
            x.v.n = (int16_t)(notes[vmod(d, len)] + (d >= 0 ? d / len : -((-d + len - 1) / len)) * 12);
            a->h[j] = x;
        }
    }
    {   /* the degrees out, the notes (not the dropped ones) in their place */
        int keep = from;
        for (i = mid; i < a->n; i++) if (a->h[i].v.kind != 0xFF) a->h[keep++] = a->h[i];
        a->n = keep;
        for (i = from; i < keep; i++) if (cut_cycles(a, i) < 0) return -1;
    }
    return 0;
}

int fl_query(const FPool *p, int node, FSpan s, FArena *a)
{
    const FNode *n;
    int from = a->n, k;
    if (node < 0 || node >= p->nn) return 0;
    n = &p->node[node];
    switch ((FOp)n->op) {
    case FP_SILENCE: break;
    case FP_PURE: if (split(p, n, s, a, q_pure) < 0) return -1; break;
    case FP_STACK:
        for (k = 0; k < n->nkids; k++) if (fl_query(p, p->kids[n->kid0 + k], s, a) < 0) return -1;
        break;
    case FP_CAT: if (split(p, n, s, a, q_cat) < 0) return -1; break;
    case FP_SEQ: if (q_seq(p, n, s, a) < 0) return -1; break;
    case FP_FAST:
        if (n->r.n == 0) break;
        if (fl_query(p, p->kids[n->kid0], span_mul(s, n->r), a) < 0) return -1;
        haps_mul(a, from, fr_div(fr_int(1), n->r));
        break;
    case FP_LATE:
        if (fl_query(p, p->kids[n->kid0], span_add(s, fr_sub(fr_int(0), n->r)), a) < 0) return -1;
        haps_add(a, from, n->r);
        break;
    case FP_FASTGAP: if (q_fastgap(p, p->kids[n->kid0], n->r, s, a) < 0) return -1; break;
    case FP_REV: if (split(p, n, s, a, q_rev) < 0) return -1; break;
    case FP_PLY: if (q_ply(p, n, s, a) < 0) return -1; break;
    case FP_EUCLID: if (split(p, n, s, a, q_euclid_cycle) < 0) return -1; break;
    case FP_DEGRADE: if (q_degrade(p, n, s, a) < 0) return -1; break;
    case FP_OF: if (split(p, n, s, a, q_of) < 0) return -1; break;
    case FP_ADD: {   /* Strudel's add(k): appLeft against pure(k), whose events are cycles: each part cut where a cycle starts */
        const int end0 = (fl_query(p, p->kids[n->kid0], s, a) < 0) ? -1 : a->n;
        if (end0 < 0) return -1;
        for (k = from; k < end0; k++) {
            FHap *h = &a->h[k];
            if (h->v.kind != FV_LANE) h->v.n = (int16_t)(h->v.n + n->i0);
            while (!n->i1 && fr_lt(fr_next_sam(h->part.b), h->part.e)) {   /* (the rest of it from the next cycle: a hap of its own) */
                FHap rest = *h;
                rest.part.b = fr_next_sam(h->part.b);
                h->part.e = rest.part.b;
                if (push(a, &rest) < 0) return -1;
                h = &a->h[a->n - 1];
            }
        }
        break; }
    case FP_SWING: if (q_swing(p, n, s, a) < 0) return -1; break;
    case FP_CHUNK: if (split(p, n, s, a, q_chunk) < 0) return -1; break;
    case FP_ARP: if (q_arp(p, n, s, a) < 0) return -1; break;
    case FP_VOICE: if (q_voice(p, n, s, a) < 0) return -1; break;
    case FP_FOLLOW: if (q_follow(p, n, s, a) < 0) return -1; break;
    default: break;
    }
    return a->overflow ? -1 : a->n - from;
}

int fl_val_str(FVal v, char *buf, int n)
{
    static const char *names[12] = {"c", "db", "d", "eb", "e", "f", "gb", "g", "ab", "a", "bb", "b"};
    static const char *lanes[] = {"bd", "sd", "hh", "oh", "cp", "lt", "ht", "rim", "cr", "rd", "cb", "mt"};
    int len = 0;
    if (n <= 0) return 0;
    if (v.kind == FV_NOTE && v.n >= 0 && v.n < 128) {
        const char *nm = names[v.n % 12];
        int oct = v.n / 12 - 1;
        while (*nm && len < n - 1) buf[len++] = *nm++;
        if (len < n - 2) {
            if (oct < 0) { buf[len++] = '-'; oct = -oct; }
            buf[len++] = (char)('0' + oct % 10);
        }
    } else if (v.kind == FV_LANE && v.n >= 0 && v.n < (int)(sizeof lanes / sizeof *lanes)) {
        const char *nm = lanes[v.n];
        while (*nm && len < n - 1) buf[len++] = *nm++;
    } else {
        int x = v.n, d = 1;
        if (x < 0 && len < n - 1) { buf[len++] = '-'; x = -x; }
        while (x / d >= 10) d *= 10;
        for (; d && len < n - 1; d /= 10) buf[len++] = (char)('0' + (x / d) % 10);
    }
    buf[len] = 0;
    return len;
}
