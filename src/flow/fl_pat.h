/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the pattern engine. A pattern answers "which events lie in this span?" (Strudel's query). Patterns are trees of
 * fixed-size nodes in a pool; a query appends events (haps) to an arena. No malloc anywhere: both are caller-owned arrays. */
#ifndef FL_PAT_H
#define FL_PAT_H
#include <stdint.h>
#include "fl_rat.h"

#ifndef FL_MAX_NODES
#define FL_MAX_NODES 512
#endif
#ifndef FL_MAX_KIDS
#define FL_MAX_KIDS 1024
#endif

/* An event's value: a note (MIDI number, or a scale degree when kind is FV_DEGREE), a drum lane, a velocity. */
enum { FV_NOTE, FV_DEGREE, FV_LANE };
typedef struct { int16_t n; uint8_t kind, vel, tag; } FVal;   /* tag: the step it came from (flowwave's locks), 0 none */

typedef struct { FRat b, e; } FSpan;

typedef struct {
    FSpan whole;          /* valid when has_whole: the event's full extent (its onset is whole.b) */
    FSpan part;           /* the fragment inside the query */
    FVal v;
    uint8_t has_whole;
} FHap;

typedef struct {
    FHap *h;
    int n, cap;
    int overflow;         /* set when an append did not fit */
} FArena;

typedef enum {
    FP_SILENCE,
    FP_PURE,        /* val */
    FP_STACK,       /* kids */
    FP_CAT,         /* kids: one a cycle, each continuing its own cycle count (slowcat, mini <a b>) */
    FP_SEQ,         /* kids with weights: squeezed into one cycle (timecat / fastcat, mini "a b@2") */
    FP_FAST,        /* kid, r */
    FP_LATE,        /* kid, r (early is a negative late) */
    FP_FASTGAP,     /* kid, r: Strudel's _fastGap */
    FP_REV,         /* kid */
    FP_PLY,         /* kid, i0 = times */
    FP_EUCLID,      /* kid, i0 pulses, i1 steps, i2 rotation */
    FP_DEGRADE,     /* kid, r = amount, i0 = seed (mini '?': rand early by seed * 0.0003; kept when rand > amount; i1: the
                     * opposite, kept when rand < amount: Strudel's undegradeBy(1 - amount)) */
    FP_OF,          /* kids[0] transformed, kids[1] plain; i0 = n, i1 = which cycle mod n gets the transform (firstOf: 0, lastOf: n-1) */
    FP_ADD,         /* kid, i0 added to each value (not a drum's) */
    FP_SWING,       /* kid, i0 = n, r = swing: Strudel's swingBy(r, n) (each 1/n's second half later by r/2 of it) */
    FP_CHUNK,       /* kids[0] transformed, kids[1] plain; i0 = n: Strudel's fastChunk (cycle c: its (c mod n)th 1/n transformed) */
    FP_ARP,         /* kids[0] the notes, kids[1] the indices: Strudel's arp (congruent events a chord; each index picks one) */
    FP_COUNT
} FOp;

typedef struct {
    uint8_t op, nkids;
    uint16_t kid0;        /* first index into the pool's kids[] */
    FRat r;
    int16_t i0, i1, i2;
    FVal val;
} FNode;

typedef struct {
    FNode node[FL_MAX_NODES];
    uint16_t kids[FL_MAX_KIDS];
    uint16_t weight[FL_MAX_KIDS];   /* FP_SEQ's step weights (mini '@'), parallel to kids */
    int nn, nk;
    int full;                        /* set when a node or a kid did not fit */
} FPool;

void fl_pool_reset(FPool *p);
/* builders: each returns a node index, or -1 when the pool is full (then p->full is set) */
int fl_silence(FPool *p);
int fl_pure(FPool *p, FVal v);
int fl_list(FPool *p, FOp op, const int *kids, const uint16_t *weights, int n);   /* STACK, CAT, SEQ (weights NULL: all 1) */
int fl_unary(FPool *p, FOp op, int kid, FRat r, int i0, int i1, int i2);
int fl_fast(FPool *p, int kid, FRat f);
int fl_slow(FPool *p, int kid, FRat f);
int fl_late(FPool *p, int kid, FRat t);
int fl_rev(FPool *p, int kid);
int fl_ply(FPool *p, int kid, int n);
int fl_euclid(FPool *p, int kid, int pulses, int steps, int rot);
int fl_degrade(FPool *p, int kid, FRat amount, int seed);
int fl_first_of(FPool *p, int n, int transformed, int plain);
int fl_last_of(FPool *p, int n, int transformed, int plain);
int fl_palindrome(FPool *p, int kid);
int fl_add(FPool *p, int kid, int n);
int fl_swing(FPool *p, int kid, FRat swing, int n);
int fl_chunk(FPool *p, int n, int transformed, int plain);
int fl_undegrade(FPool *p, int kid, FRat amount);   /* kept when rand < amount */
int fl_arp(FPool *p, int kid, int indices);

/* query: appends the events of `node` in span to a; returns the number appended or -1 (overflow) */
int fl_query(const FPool *p, int node, FSpan span, FArena *a);

/* Strudel's rand at time t (deterministic; xorwise of the time): 0 <= r < 1 */
double fl_time_rand(double t);
/* Bjorklund's (Tidal's / Strudel's) Euclidean rhythm, moved later by rot (Strudel's euclidRot): out[0..steps-1] 0/1; returns steps or -1 */
int fl_bjorklund(int pulses, int steps, int rot, uint8_t *out, int max);

/* mini-notation: parses s into the pool; returns the root node or -1 (then *err points at the problem) */
int fl_mini(FPool *p, const char *s, const char **err);

/* debugging and the code view: a value as text, a hap as JSON */
int fl_val_str(FVal v, char *buf, int n);

#endif
