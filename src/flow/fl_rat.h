/* SPDX-License-Identifier: MPL-2.0
 * flowwave: exact rational time (Strudel's Fraction), 32-bit numerator and denominator, int64 in between. */
#ifndef FL_RAT_H
#define FL_RAT_H
#include <stdint.h>

typedef struct { int32_t n, d; } FRat;   /* d > 0, reduced */

extern int fl_rat_overflow;   /* set (never cleared here) when a result did not fit in 32 bits: it is then approximated */

static inline int64_t fl_gcd64(int64_t a, int64_t b)
{
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { int64_t t = a % b; a = b; b = t; }
    return a;
}

static inline FRat fr_make(int64_t n, int64_t d)
{
    FRat r;
    int64_t g;
    if (d == 0) { fl_rat_overflow = 1; d = 1; }
    if (d < 0) { n = -n; d = -d; }
    g = fl_gcd64(n, d);
    if (g > 1) { n /= g; d /= g; }
    while (n > INT32_MAX || n < -INT32_MAX || d > INT32_MAX) {   /* too fine: halve the resolution (never on sane patterns) */
        fl_rat_overflow = 1;
        n /= 2; d /= 2;
        if (d == 0) d = 1;
    }
    r.n = (int32_t)n; r.d = (int32_t)d;
    return r;
}

static inline FRat fr_int(int64_t n) { return fr_make(n, 1); }
static inline FRat fr_add(FRat a, FRat b) { return fr_make((int64_t)a.n * b.d + (int64_t)b.n * a.d, (int64_t)a.d * b.d); }
static inline FRat fr_sub(FRat a, FRat b) { return fr_make((int64_t)a.n * b.d - (int64_t)b.n * a.d, (int64_t)a.d * b.d); }
static inline FRat fr_mul(FRat a, FRat b) { return fr_make((int64_t)a.n * b.n, (int64_t)a.d * b.d); }
static inline FRat fr_div(FRat a, FRat b) { return fr_make((int64_t)a.n * b.d, (int64_t)a.d * b.n); }
static inline int fr_cmp(FRat a, FRat b)
{
    int64_t l = (int64_t)a.n * b.d, r = (int64_t)b.n * a.d;
    return l < r ? -1 : l > r;
}
static inline int fr_eq(FRat a, FRat b) { return a.n == b.n && a.d == b.d; }
static inline int fr_lt(FRat a, FRat b) { return fr_cmp(a, b) < 0; }
static inline int fr_le(FRat a, FRat b) { return fr_cmp(a, b) <= 0; }
static inline FRat fr_min(FRat a, FRat b) { return fr_lt(b, a) ? b : a; }
static inline FRat fr_max(FRat a, FRat b) { return fr_lt(a, b) ? b : a; }
static inline int64_t fr_floor_i(FRat a)   /* floor, toward -inf */
{
    int64_t q = a.n / a.d;
    if ((a.n % a.d) != 0 && a.n < 0) q--;
    return q;
}
static inline FRat fr_sam(FRat a) { return fr_int(fr_floor_i(a)); }               /* the cycle's start */
static inline FRat fr_next_sam(FRat a) { return fr_int(fr_floor_i(a) + 1); }
static inline int fr_is_int(FRat a) { return a.d == 1; }
static inline double fr_to_d(FRat a) { return (double)a.n / (double)a.d; }
static inline int64_t fl_mod64(int64_t a, int64_t n) { int64_t m = a % n; return m < 0 ? m + n : m; }

#endif
