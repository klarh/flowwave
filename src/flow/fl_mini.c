/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the mini-notation subset the device writes (and the code view shows): sequences, [ ] subdivision, < > alternation,
 * , stacks, ~ rests, * and / (numbers), ! and @, _ elongation, ? (with a seed per '?' as Strudel counts them), Euclid (p,s[,r]).
 * Atoms: numbers (scale degrees), note names (c4 = 60, octave 3 when none), drum names (bd sd hh ...) with FL_MINI_DRUMS. */
#include <string.h>
#include "fl_pat.h"
#include "fl_mini.h"

#define MAX_STEPS 64

typedef struct {
    FPool *p;
    const char *s, *err;
    int seed, flags;
} Mini;

static const char *const DRUMS[] = {"bd", "sd", "hh", "oh", "cp", "lt", "ht", "rim", "cr", "rd", "cb", "mt"};   /* (the first eight: Fune's drum lanes, in order) */

int fl_mini_drum_count(void) { return (int)(sizeof DRUMS / sizeof *DRUMS); }
const char *fl_mini_drum_name(int lane) { return lane >= 0 && lane < fl_mini_drum_count() ? DRUMS[lane] : "?"; }

static void ws(Mini *m) { while (*m->s == ' ' || *m->s == '\t' || *m->s == '\n' || *m->s == '\r') m->s++; }
static int fail(Mini *m, const char *at) { if (!m->err) m->err = at; return -1; }
static int is_atom_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '#' || c == '-' || c == '.'; }

/* a number: an integer or a decimal (1.5), as a rational */
static int number(Mini *m, FRat *out)
{
    int64_t n = 0, d = 1;
    int neg = 0, any = 0;
    if (*m->s == '-') { neg = 1; m->s++; }
    while (*m->s >= '0' && *m->s <= '9') { n = n * 10 + (*m->s++ - '0'); any = 1; if (n > 100000000) return fail(m, m->s); }
    if (*m->s == '.') {
        m->s++;
        while (*m->s >= '0' && *m->s <= '9') { if (d < 100000) { n = n * 10 + (*m->s - '0'); d *= 10; } m->s++; any = 1; }
    }
    if (!any) return fail(m, m->s);
    *out = fr_make(neg ? -n : n, d);
    return 0;
}

static int int_arg(Mini *m, int *out)
{
    FRat r;
    ws(m);
    if (number(m, &r) < 0 || r.d != 1) return fail(m, m->s);
    *out = r.n;
    ws(m);
    return 0;
}

int fl_mini_atom(const char *a, int len, int flags, FVal *v)
{
    static const int chroma[7] = {9, 11, 0, 2, 4, 5, 7};   /* a b c d e f g */
    int i = 0, n, oct = 3, neg = 0;
    v->vel = 100; v->tag = 0;
    if (len <= 0) return -1;
    if ((a[0] >= '0' && a[0] <= '9') || (a[0] == '-' && len > 1)) {
        n = 0;
        if (a[0] == '-') { neg = 1; i = 1; }
        for (; i < len; i++) { if (a[i] < '0' || a[i] > '9') return -1; n = n * 10 + (a[i] - '0'); if (n > 9999) return -1; }
        v->kind = FV_DEGREE; v->n = (int16_t)(neg ? -n : n);
        return 0;
    }
    if (flags & FL_MINI_CHORDS) {   /* a root (A..G, then b or #s), then the quality's symbol */
        static const int pc[7] = {9, 11, 0, 2, 4, 5, 7};
        int r, q;
        if (a[0] < 'A' || a[0] > 'G') return -1;
        r = pc[a[0] - 'A'];
        for (i = 1; i < len && (a[i] == 'b' || a[i] == '#'); i++) r += a[i] == '#' ? 1 : -1;
        if ((q = fl_chord_find(a + i, len - i)) < 0) return -1;
        v->kind = FV_CHORD; v->n = (int16_t)((((r % 12) + 12) % 12) * 32 + q);
        return 0;
    }
    if (flags & FL_MINI_DRUMS) {
        int k;
        for (k = 0; k < fl_mini_drum_count(); k++)
            if ((int)strlen(DRUMS[k]) == len && !strncmp(DRUMS[k], a, (size_t)len)) { v->kind = FV_LANE; v->n = (int16_t)k; return 0; }
    }
    {
        char c = a[0] | 0x20;
        if (c < 'a' || c > 'g') return -1;
        n = chroma[c - 'a'];
        for (i = 1; i < len && (a[i] == '#' || a[i] == 's' || a[i] == 'b' || a[i] == 'f'); i++) n += (a[i] == '#' || a[i] == 's') ? 1 : -1;
        if (i < len) {
            int o = 0, sgn = 1;
            if (a[i] == '-') { sgn = -1; i++; }
            if (i >= len) return -1;
            for (; i < len; i++) { if (a[i] < '0' || a[i] > '9') return -1; o = o * 10 + (a[i] - '0'); }
            oct = sgn * o;
        }
        n += (oct + 1) * 12;
        if (n < 0 || n > 127) return -1;
        v->kind = FV_NOTE; v->n = (int16_t)n;
    }
    return 0;
}

static int stack(Mini *m, char close, int alternate);
static int sequence(Mini *m, char close, int alternate, uint32_t *wsum);

/* "{a b c, d e}%n": each sequence at n steps a cycle (n: the first's steps when not given; Strudel's polymeter) */
static int polymeter(Mini *m)
{
    int kids[16], n = 0, k;
    uint32_t w[16];
    FRat steps;
    for (;;) {
        int s;
        if (n >= 16) return fail(m, m->s);
        if ((s = sequence(m, '}', 0, &w[n])) < 0) return -1;
        kids[n++] = s;
        if (*m->s == ',') { m->s++; continue; }
        break;
    }
    if (*m->s != '}') return fail(m, m->s);
    m->s++;
    steps = fr_int(w[0]);
    if (*m->s == '%') { m->s++; if (number(m, &steps) < 0 || steps.n <= 0) return fail(m, m->s); }
    for (k = 0; k < n; k++) {
        if (!w[k]) continue;
        if (!fr_eq(steps, fr_int(w[k]))) kids[k] = fl_fast(m->p, kids[k], fr_div(steps, fr_int(w[k])));
        if (kids[k] < 0) return -1;
    }
    return n == 1 ? kids[0] : fl_list(m->p, FP_STACK, kids, NULL, n);
}

static int term(Mini *m)
{
    const char *at = m->s;
    if (*m->s == '~') { m->s++; return fl_silence(m->p); }
    if (*m->s == '[') { int r; m->s++; r = stack(m, ']', 0); if (r < 0) return -1; if (*m->s != ']') return fail(m, m->s); m->s++; return r; }
    if (*m->s == '<') { int r; m->s++; r = stack(m, '>', 1); if (r < 0) return -1; if (*m->s != '>') return fail(m, m->s); m->s++; return r; }
    if (*m->s == '{') { m->s++; return polymeter(m); }
    while (is_atom_char(*m->s)) m->s++;
    if (m->s == at) return fail(m, at);
    {
        FVal v;
        if (fl_mini_atom(at, (int)(m->s - at), m->flags, &v) < 0) return fail(m, at);
        return fl_pure(m->p, v);
    }
}

/* a step: a term and its modifiers, left to right. *weight and *reps say how it sits in its sequence. */
static int step(Mini *m, uint16_t *weight, int *reps)
{
    int node = term(m);
    *weight = 1; *reps = 1;
    while (node >= 0) {
        const char c = *m->s;
        FRat r;
        if (c == '*' || c == '/') {
            m->s++;
            if (number(m, &r) < 0) return -1;
            if (r.n <= 0) return fail(m, m->s);
            node = c == '*' ? fl_fast(m->p, node, r) : fl_slow(m->p, node, r);
        } else if (c == '@') {
            m->s++;
            if (number(m, &r) < 0 || r.n <= 0) return fail(m, m->s);
            *weight = (uint16_t)(r.n / r.d > 0 ? r.n / r.d : 1);   /* (whole weights only, for now) */
        } else if (c == '!') {
            int k = 2;
            m->s++;
            if (*m->s >= '0' && *m->s <= '9') { if (number(m, &r) < 0 || r.d != 1) return -1; k = r.n; }
            *reps += k - 1;
            if (*reps < 1 || *reps > MAX_STEPS) return fail(m, m->s);
        } else if (c == '?') {
            FRat amt = fr_make(1, 2);
            m->s++;
            if ((*m->s >= '0' && *m->s <= '9') || *m->s == '.') { if (number(m, &amt) < 0) return -1; }
            node = fl_degrade(m->p, node, amt, m->seed++);
        } else if (c == '(') {
            int k, n, rot = 0;
            m->s++;
            if (int_arg(m, &k) < 0) return -1;
            if (*m->s != ',') return fail(m, m->s);
            m->s++;
            if (int_arg(m, &n) < 0) return -1;
            if (*m->s == ',') { m->s++; if (int_arg(m, &rot) < 0) return -1; }
            if (*m->s != ')') return fail(m, m->s);
            m->s++;
            if (n < 1 || n > 64) return fail(m, m->s);
            node = fl_euclid(m->p, node, k, n, rot);
        } else break;
    }
    return node;
}

/* a sequence up to ',' or the close: SEQ with weights, or (alternate) CAT */
static int sequence(Mini *m, char close, int alternate, uint32_t *wsum)
{
    int kids[MAX_STEPS], n = 0, k;
    uint16_t w[MAX_STEPS];
    for (;;) {
        ws(m);
        if (!*m->s || *m->s == close || *m->s == ',') break;
        if (*m->s == '!' && n > 0) {   /* a bare '!': the step before, again */
            m->s++;
            if (n >= MAX_STEPS) return fail(m, m->s);
            kids[n] = kids[n - 1]; w[n] = w[n - 1]; n++;
            continue;
        }
        if (*m->s == '_' && n > 0) { m->s++; w[n - 1]++; continue; }
        {
            uint16_t weight; int reps, node = step(m, &weight, &reps), k;
            if (node < 0) return -1;
            for (k = 0; k < reps; k++) {
                if (n >= MAX_STEPS) return fail(m, m->s);
                kids[n] = node; w[n] = weight; n++;
            }
        }
    }
    if (wsum) { *wsum = 0; for (k = 0; k < n; k++) *wsum += w[k]; }
    if (n == 0) return fl_silence(m->p);
    if (n == 1 && w[0] == 1) return kids[0];
    return fl_list(m->p, alternate ? FP_CAT : FP_SEQ, kids, alternate ? NULL : w, n);
}

static int stack(Mini *m, char close, int alternate)
{
    int kids[16], n = 0;
    for (;;) {
        int s = sequence(m, close, alternate, NULL);
        if (s < 0) return -1;
        if (n >= 16) return fail(m, m->s);
        kids[n++] = s;
        if (*m->s == ',') { m->s++; continue; }
        break;
    }
    if (close && *m->s != close) return fail(m, m->s);
    if (!close && *m->s) return fail(m, m->s);
    return n == 1 ? kids[0] : fl_list(m->p, FP_STACK, kids, NULL, n);
}

int fl_mini_ex(FPool *p, const char *s, int flags, const char **err)
{
    Mini m;
    int r;
    m.p = p; m.s = s; m.err = NULL; m.seed = 0; m.flags = flags;
    r = stack(&m, 0, 0);
    if (r < 0 || p->full) { if (err) *err = m.err ? m.err : s; return -1; }
    if (err) *err = NULL;
    return r;
}

int fl_mini(FPool *p, const char *s, const char **err) { return fl_mini_ex(p, s, 0, err); }
