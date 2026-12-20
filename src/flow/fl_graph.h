/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the project. Each track is a chain: a source (a Pad of steps, or a Beat of drum lanes) and the transforms after it,
 * ending in the track's Out (a Fune track and its sound). A chain compiles to mini-notation for the source plus method calls for
 * the transforms: the code view shows exactly that text, and the engine plays exactly that text. */
#ifndef FL_GRAPH_H
#define FL_GRAPH_H
#include <stdint.h>
#include "fl_pat.h"

#define FL_TRACKS 4
#define FL_CHAIN 8          /* nodes a chain: its source and up to 7 transforms */
#define FL_STEPS 16
#define FL_LANES 8          /* Fune's drum lanes: BD SD CH OH CP LT HT RIM */
#define FL_PARAMS 4         /* a node's values (the four knobs) */

typedef enum {
    FK_NONE,                /* an empty slot (a transform turned to none: removed when the focus leaves it) */
    FK_PAD, FK_BEAT,        /* sources */
    FK_FAST, FK_SLOW, FK_REV, FK_PALIN, FK_PLY, FK_DEGRADE, FK_EUCLID, FK_LATE, FK_EVERY,   /* transforms */
    FK_COUNT
} FlKind;
#define FK_FIRST_SOURCE FK_PAD
#define FK_LAST_SOURCE FK_BEAT
#define FK_FIRST_XF FK_FAST
#define FK_LAST_XF FK_EVERY
static inline int fl_kind_is_source(int k) { return k >= FK_FIRST_SOURCE && k <= FK_LAST_SOURCE; }

/* a Pad step: on, its scale degree, and the per-step modifiers (mini-notation's *, @, ?, < >) */
typedef struct {
    uint8_t on;
    int8_t deg;             /* scale degree, -24 .. 48 */
    uint8_t ratchet;        /* 1..4: "d*n" */
    uint8_t len;            /* 1..4: "d@n", the following steps held */
    uint8_t chance;         /* 0..3: always, 75 %, 50 %, 25 %: "d?0.25" ... */
    uint8_t alt_on;         /* alternation: "<d a>" */
    int8_t alt;
} FlStep;

typedef struct {
    uint8_t kind;
    int8_t p[FL_PARAMS];
    struct {   /* (both kept: a source turned from PAD to BEAT and back keeps its steps) */
        FlStep step[FL_STEPS];             /* FK_PAD */
        uint16_t lane[FL_LANES];           /* FK_BEAT: a bit a step */
    } u;
} FlNode;

typedef struct {
    FlNode chain[FL_CHAIN];
    uint8_t n;              /* nodes in use (chain[0] is the source) */
} FlTrack;

typedef struct {
    FlTrack track[FL_TRACKS];
    uint16_t bpm;           /* one cycle is one bar of four beats: cps = bpm / 240 */
} FlProject;

/* what a compiled track plays through: how its values become notes */
typedef struct {
    int root;               /* the node to query, -1: silent */
    uint8_t drum;           /* lanes, not notes */
    uint8_t scale, key, octave;
} FlOut;

typedef struct {
    FPool pool;
    FlOut out[FL_TRACKS];
    uint32_t gen;
} FlProgram;

void fl_project_init(FlProject *p);
void fl_node_init(FlNode *n, int kind);
const char *fl_kind_name(int kind);                 /* the chip's word: PAD, FAST ... */
int fl_param_count(const FlNode *n);
const char *fl_param_name(const FlNode *n, int i);
int fl_param_text(const FlNode *n, int i, char *buf, int len);   /* the value as the card shows it */
void fl_param_delta(FlNode *n, int i, int d);       /* a knob turned on the node */
int fl_pad_len(const FlNode *n);                    /* a source's steps (1..16) */

/* the track's code: mini-notation and method calls, as Strudel would read it. Returns its length. */
int fl_track_code(const FlTrack *t, char *buf, int len);
/* the source's mini-notation alone (what fl_mini parses); flags gets FL_MINI_DRUMS for a Beat */
int fl_source_mini(const FlNode *n, char *buf, int len, int *flags);
/* compile the whole project; 0, or -1 when something did not fit (the track that failed plays nothing) */
int fl_compile(const FlProject *p, FlProgram *out);
/* an event's value as a MIDI note (a Pad's degree through its scale) or a lane; -1: none */
int fl_out_note(const FlOut *o, FVal v);

int fl_scale_count(void);
const char *fl_scale_name(int i);

#endif
