/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the scheduler, in two halves.
 *   The main loop (fl_sched_pump): queries the live program a little ahead of the sound (FL_AHEAD_MS), into a list of events
 *   in cycle time; starts and stops; swaps in a newly compiled program at the next cycle boundary (an edit made after that
 *   boundary was queried rewinds to it: never a glitch, never a cycle late).
 *   The audio (fl_sched_block): takes the notes due in its block, turns them into frames, sends them between 32-frame slices.
 *   A note is one event (its start and its length): its end is queued when it starts, so an end never comes before its start.
 *   Ahead: at least FL_AHEAD_MS, and twice the longest recent gap between pumps (a slow main loop: further ahead), at most
 *   FL_AHEAD_MAX_MS. A note found late by over FL_LATE_MS is skipped (counted), never sent in a bunch.
 *   No pattern query ever runs in the audio interrupt (on the FM-1 a query of four full tracks outran the 5.8 ms block).
 * Two programs, both the main loop's: the live one, and the other (the editor compiles into it; pending until the boundary). */
#ifndef FL_SCHED_H
#define FL_SCHED_H
#include <stdint.h>
#include "fl_graph.h"

#ifndef FL_QUEUE
#define FL_QUEUE 256        /* notes waiting for their frame (starts and ends) */
#endif
#ifndef FL_AHEAD_N
#define FL_AHEAD_N 512      /* notes queried ahead */
#endif
#ifndef FL_AHEAD_MS
#define FL_AHEAD_MS 250     /* how far ahead the main loop queries, at least */
#endif
#define FL_AHEAD_MAX_MS 2000
#define FL_LATE_MS 40       /* a note this late is skipped */
#ifndef FL_SCRATCH
#define FL_SCRATCH 512     /* the events one track's query can give at once */
#endif
#define FL_GRID 1920        /* the query grid: a cycle in 1920ths (spans tile time; events keep their exact times) */

typedef void (*FlNoteFn)(void *ctx, int track, int note, int vel, int on);
/* before a start: the step's locks (FL_LOCKS values, FL_LOCK_NONE unset), or NULL: none (the instrument's own values back);
 * mod: the line's motion (FL_MOD_NONE untouched), or NULL. Also called again while a synth note sounds, as motion moves. */
typedef void (*FlLockFn)(void *ctx, int track, int note, int drum, const uint8_t *lk, const int8_t *mod);
#define FL_HELD 0xFFFFFFFFu  /* a start's len: held until its end is sent (a key played live) */

#define FL_LINE_NONE 0xFF  /* an event's line: none (a key played live) */
typedef struct { uint64_t frame; uint32_t len; int16_t note; uint8_t track, vel, on, drum, line, tag; } FlEv;   /* len: frames (a start) */
typedef struct { double t; float len; int16_t note; uint8_t track, vel, drum, line, tag; int8_t nud; } FlAhead;   /* t, len in cycles; track:
                                                                                  * the instrument; nud: the step's nudge (FL_NUDGE_DIV ths) */

typedef struct {
    FlProgram prog[2];
    int live, pending;                 /* indices (the main loop's); pending -1: none */
    int32_t quant;                     /* the pending one lands at the next multiple of this (grid units): a bar, or a 16th */
    int64_t land_q;                    /* where it lands (grid units); -1: not placed yet */
    const FlProject *proj;             /* the project published (its locks are read when a note starts) */
    /* the main loop's */
    int64_t q;                         /* the query cursor, in grid units: [q / FL_GRID ...) not yet queried */
    FlAhead stage[FL_SCRATCH];         /* one chunk's notes, before they go to `ahead` */
    uint64_t pump_frame;               /* the audio's frame at the last pump (its gaps: how far ahead to look) */
    uint32_t gap_frames;               /* the longest recent gap, decaying */
    FHap scratch[FL_SCRATCH];
    /* shared (changed under the lock) */
    FlAhead ahead[FL_AHEAD_N];         /* queried, not yet due */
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
    struct { uint8_t line, tag; int16_t note; } last[FL_INSTR];   /* each instrument's last start (its motion, moving on) */
    uint32_t mod_frames;               /* frames since motion was last sent */
    uint8_t held[FL_INSTR][128];      /* synth notes sounding (a count each: Fune plays one voice a pitch, its end sent at 0) */
    uint64_t firing;                   /* the frame of the note being sent (for the note callback: MIDI out, tests) */
    volatile int32_t shown_q;          /* for the UI: the position in grid units (one 32-bit store: never torn), -1 stopped */
    volatile uint32_t dropped;         /* notes that did not fit (a queue or the arena) */
    volatile uint32_t late;            /* notes skipped: found over FL_LATE_MS late */
    volatile uint32_t gap_max_ms;      /* the longest gap between pumps seen */
    FlNoteFn note;
    FlLockFn locks;                    /* (optional) */
    void *ctx;
} FlSched;

/* the position for the UI, in cycles; -1 stopped */
static inline double fl_sched_shown(const FlSched *s) { const int32_t q = s->shown_q; return q < 0 ? -1.0 : q / (double)FL_GRID; }

void fl_sched_init(FlSched *s, uint32_t rate, FlNoteFn note, void *ctx);
/* the editor: compile into the free program and hand it over (lock: what keeps the audio out while the indices change;
 * NULL when the caller already holds it). Returns fl_compile's result. */
int fl_sched_publish(FlSched *s, const FlProject *p, void (*lock)(int on));
/* as fl_sched_publish, landing at the next multiple of quant grid units (FL_GRID / 16: a perform key's, at the next 16th) */
int fl_sched_publish_q(FlSched *s, const FlProject *p, int32_t quant);
/* a key played live on an instrument: a start held until its end (on 0); sent at the next slice, playing or not */
void fl_sched_live(FlSched *s, void (*lock)(int on), int inst, int note, int vel, int on, int drum);
/* a step heard as it is edited: a start of ms, with the step's locks (tag: piece * 16 + step + 1 of `line`; 0 none); playing or not */
void fl_sched_preview(FlSched *s, void (*lock)(int on), int inst, int note, int drum, uint32_t ms, int line, int tag);
/* the main loop, often (every pass; at least every FL_AHEAD_MS / 2): start, stop, edits, the queries ahead. lock as above. */
void fl_sched_pump(FlSched *s, void (*lock)(int on));
/* the audio thread: render n frames through render(ctx, offset, frames) after the notes due before each slice */
typedef void (*FlRenderFn)(void *ctx, uint32_t offset, uint32_t frames);
void fl_sched_block(FlSched *s, uint32_t frames, FlRenderFn render, void *rctx);

#endif
