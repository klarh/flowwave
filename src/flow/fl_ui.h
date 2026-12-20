/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen and controls, over Fune. Flow owns the screen and the controls while active; the sound pages
 * (SOUND, EDIT, ENV, LFO, FX, GLO, ARP) are Fune's own, for the focused line's instrument, and HOME or SEQ comes back.
 *
 * Two views. STEP edits a piece of the focused line; ARRANGE (SEQ) edits the line's chain of pieces.
 * The FM-1's black keys come in groups, left to right: trio 1 (F# G# A#), pair 1 (C# D#), trio 2, pair 2, one.
 *
 *   SELECT encoder     the focus along the line: its source, its transforms, "+"; on to the next line
 *   ALGORITHM encoder  on the source: the instrument it plays (a drum kit: a BEAT, a synth: a PAD); on "+": a transform
 *                      to add; on a transform: its kind ("-" removes it)
 *   K1..K4             the focused node's values (the source's: STEPS of the piece, OCT, SCALE, KEY); on a PAD with any
 *                      key held, the selected step's NOTE (ALT NOTE when it alternates), RATCHET, LENGTH, CHANCE
 *   OCT- / OCT+        a PAD's octave       PLAY  start / stop       HOME held + K1  tempo       SEQ  STEP <-> ARRANGE
 *
 * STEP, a PAD:   trio 1   piece <, piece >, copy the piece into the next
 *                pair 1   the selected step's beat (1..4, in binary)
 *                trio 2   step <, step >, clear the step
 *                pair 2   the step's sixteenth within its beat (in binary)
 *                one      alternation on / off
 *                white    the selected step's note: scale degrees 0..15 (lit: its note; half: its alternate); again: a rest
 * STEP, a BEAT:  trio 1 as a PAD's; the other eight black keys the lanes (BD SD CH OH CP LT HT RIM); white: the 16 steps
 * ARRANGE:       white 1..8  pieces A..H: written at the chain's cursor, which moves on    white 9..16  lines 1..8
 *                trio 1   cursor <, cursor >, delete the entry       pair 1   repeat the entry, clear the chain
 *                trio 2   mute, instrument <, instrument >
 */
#ifndef FL_UI_H
#define FL_UI_H
#include "kreisel.h"
#include "gfx.h"
#include "fl_graph.h"
#include "fl_sched.h"

enum { FL_VIEW_STEP, FL_VIEW_ARRANGE };

typedef struct {
    FlProject proj;
    FlSched *sched;
    KApp *app;
    void (*lock)(int on);   /* (unused now: the scheduler's halves meet under its own lock) */
    int active, view;
    int line, node;         /* the focus: node 0 the source, 1..nxf the transforms, nxf + 1 the "+" slot */
    int piece[FL_LINES];    /* each line's piece in hand */
    int lane[FL_LINES];     /* each Beat line's lane in hand */
    int cursor;             /* a Pad's selected step */
    int arr;                /* ARRANGE: the chain's cursor */
    int add_kind;           /* the "+" slot's choice */
    int keys_down;          /* a Pad's keys held: the knobs are the selected step's */
    int home_held, swallow_home_up;
    int compile_failed;
    GCanvas *cv;            /* where it draws: the host's (the FM-1: Fune's own canvas), or own_cv */
    GCanvas own_cv;
    KTheme th;
} FlUi;

/* canvas: a 240 x 240 canvas to draw on (shared with Fune's UI on the FM-1: no second 115 KB), or NULL for one of its own */
int fl_ui_init(FlUi *u, KApp *app, FlSched *sched, void (*lock)(int on), GCanvas *canvas);
/* an action from the controls: 1 if Flow took it, 0 to let Fune have it */
int fl_ui_action(FlUi *u, const KAction *e);
/* the frame (when active); returns 1 while it moves (playing) */
int fl_ui_draw(FlUi *u, uint32_t now_ms);
const GCanvas *fl_ui_canvas(const FlUi *u);
void fl_ui_publish(FlUi *u);   /* compile and hand the project to the scheduler */
/* a key's light while Flow has the screen, 0..64 (Fune's levels); -1: not Flow's (Fune lights it). Keys as KAction ids:
 * 0..15 white, 16..26 black */
int fl_ui_key_level(FlUi *u, int id);

#endif
