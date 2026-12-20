/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the scheduler. On the audio side it queries the live program for each block, turns onsets into note-ons and
 * note-offs at their frames, and swaps in a newly compiled program at the next cycle boundary (so an edit never glitches).
 * Three programs: the live one (audio's), a pending one (waiting for the boundary) and a free one (the editor compiles into it). */
#ifndef FL_SCHED_H
#define FL_SCHED_H
#include <stdint.h>
#include "fl_graph.h"

#define FL_QUEUE 256        /* notes waiting for their frame (ons and offs) */
#ifndef FL_SCRATCH
#define FL_SCRATCH 512     /* the events one track's query can give at once */
#endif
#define FL_GRID 1920        /* the query grid: a cycle in 1920ths (spans tile time; events keep their exact times) */

typedef void (*FlNoteFn)(void *ctx, int track, int note, int vel, int on);

typedef struct { uint64_t frame; int16_t note; uint8_t track, vel, on; } FlEv;

typedef struct {
    FlProgram prog[3];
    volatile int live, pending;        /* indices; pending -1: none */
    /* the audio side */
    uint32_t rate;
    volatile uint16_t bpm;
    volatile int playing;              /* the editor's wish */
    int running;                       /* the audio's state */
    uint64_t frame;                    /* frames rendered since start */
    double pos;                        /* the cycle position at `frame` */
    uint64_t base_frame;               /* the position is base_pos + (frame - base_frame) * cps / rate: no drift */
    double base_pos;
    uint16_t base_bpm;
    int64_t q;                         /* the query cursor, in grid units: [q / FL_GRID ...) not yet queried */
    FlEv ev[FL_QUEUE];
    int nev;
    uint8_t held[FL_TRACKS][128];      /* notes sounding (a count each), let go at stop */
    uint64_t firing;                   /* the frame of the note being sent (for the note callback: MIDI out, tests) */
    FHap scratch[FL_SCRATCH];
    volatile double shown_pos;         /* for the UI: the position, -1 stopped */
    volatile uint32_t dropped;         /* events that did not fit (queue or arena) */
    FlNoteFn note;
    void *ctx;
} FlSched;

void fl_sched_init(FlSched *s, uint32_t rate, FlNoteFn note, void *ctx);
/* the editor: compile into the free program and hand it over (lock: what keeps the audio out while the indices change;
 * NULL when the caller already holds it). Returns fl_compile's result. */
int fl_sched_publish(FlSched *s, const FlProject *p, void (*lock)(int on));
/* the audio thread: render n frames through render(ctx, offset, frames) after the notes due before each slice */
typedef void (*FlRenderFn)(void *ctx, uint32_t offset, uint32_t frames);
void fl_sched_block(FlSched *s, uint32_t frames, FlRenderFn render, void *rctx);

#endif
