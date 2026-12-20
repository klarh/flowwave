/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the scheduler, in two halves.
 *   The main loop (fl_sched_pump): queries the live program a little ahead of the sound (FL_AHEAD_MS), into a list of events
 *   in cycle time; starts and stops; swaps in a newly compiled program at the next cycle boundary (an edit made after that
 *   boundary was queried rewinds to it: never a glitch, never a cycle late).
 *   The audio (fl_sched_block): takes the events due in its block, turns them into frames, sends them between 32-frame slices.
 *   No pattern query ever runs in the audio interrupt (on the FM-1 a query of four full tracks outran the 5.8 ms block).
 * Three programs: the live one, a pending one (waiting for the boundary) and a free one (the editor compiles into it). */
#ifndef FL_SCHED_H
#define FL_SCHED_H
#include <stdint.h>
#include "fl_graph.h"

#define FL_QUEUE 256        /* notes waiting for their frame (ons and offs), and the same again queried ahead */
#ifndef FL_AHEAD_MS
#define FL_AHEAD_MS 250     /* how far ahead the main loop queries: longer than its longest pass (a full redraw) */
#endif
#ifndef FL_SCRATCH
#define FL_SCRATCH 512     /* the events one track's query can give at once */
#endif
#define FL_GRID 1920        /* the query grid: a cycle in 1920ths (spans tile time; events keep their exact times) */

typedef void (*FlNoteFn)(void *ctx, int track, int note, int vel, int on);

typedef struct { uint64_t frame; int16_t note; uint8_t track, vel, on; } FlEv;
typedef struct { double t; int32_t src; int16_t note; uint8_t track, vel, on; } FlAhead;   /* t in cycles; src: its onset's cycle */

typedef struct {
    FlProgram prog[3];
    int live, pending;                 /* indices (the main loop's); pending -1: none */
    /* the main loop's */
    int64_t q;                         /* the query cursor, in grid units: [q / FL_GRID ...) not yet queried */
    FlAhead stage[FL_QUEUE];           /* one chunk's events, before they go to `ahead` */
    FHap scratch[FL_SCRATCH];
    /* shared (changed under the lock) */
    FlAhead ahead[FL_QUEUE];           /* queried, not yet due */
    int nahead;
    /* the audio's */
    uint32_t rate;
    volatile uint16_t bpm;
    volatile int playing;              /* the editor's wish */
    volatile int running;              /* set and cleared by the pump, under the lock */
    uint64_t frame;                    /* frames rendered since start */
    double pos;                        /* the cycle position at `frame` */
    uint64_t base_frame;               /* the position is base_pos + (frame - base_frame) * cps / rate: no drift */
    double base_pos;
    uint16_t base_bpm;
    FlEv ev[FL_QUEUE];
    int nev;
    uint8_t held[FL_TRACKS][128];      /* notes sounding (a count each), let go at stop */
    uint64_t firing;                   /* the frame of the note being sent (for the note callback: MIDI out, tests) */
    volatile double shown_pos;         /* for the UI: the position, -1 stopped */
    volatile uint32_t dropped;         /* events that did not fit (queue or arena) */
    FlNoteFn note;
    void *ctx;
} FlSched;

void fl_sched_init(FlSched *s, uint32_t rate, FlNoteFn note, void *ctx);
/* the editor: compile into the free program and hand it over (lock: what keeps the audio out while the indices change;
 * NULL when the caller already holds it). Returns fl_compile's result. */
int fl_sched_publish(FlSched *s, const FlProject *p, void (*lock)(int on));
/* the main loop, often (every pass; at least every FL_AHEAD_MS / 2): start, stop, edits, the queries ahead. lock as above. */
void fl_sched_pump(FlSched *s, void (*lock)(int on));
/* the audio thread: render n frames through render(ctx, offset, frames) after the notes due before each slice */
typedef void (*FlRenderFn)(void *ctx, uint32_t offset, uint32_t frames);
void fl_sched_block(FlSched *s, uint32_t frames, FlRenderFn render, void *rctx);

#endif
