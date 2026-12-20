/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen and controls, over Fune. Flow owns the screen and the controls while active; the sound pages
 * (SOUND, EDIT, ENV, LFO, FX, GLO, ARP) are Fune's own, for the track in hand, and HOME or SEQ comes back to Flow.
 *
 * Controls (the FM-1's):
 *   SELECT encoder     the focus: along a track's chain, then on to the next track (its last place is the "+" slot)
 *   ALGORITHM encoder  the focused node's kind (on "+": a transform to add; on a transform: "-" removes it)
 *   K1..K4             the focused node's values; on a PAD with any key held, the selected step's: NOTE (ALT NOTE when it
 *                      alternates), RATCHET, LENGTH, CHANCE
 *   PAD  black keys    left to right: step -1, +1, -4, to step 1, +4, alternation on/off, clear the step; then the selected
 *                      step's number in binary (8 4 2 1: lit when set, a press flips the bit)
 *   PAD  white keys    the selected step's note: scale degrees 0..15 (lit: its note; half: its alternate); its note again: a rest
 *   BEAT white keys    the 16 steps: tap toggles (the playing step's light turned over)
 *   BEAT black keys    the lane in hand (the first eight)
 *   OCT- / OCT+        the PAD's octave
 *   PLAY               start / stop (from the top)
 *   HOME held + K1     tempo
 */
#ifndef FL_UI_H
#define FL_UI_H
#include "kreisel.h"
#include "gfx.h"
#include "fl_graph.h"
#include "fl_sched.h"

typedef struct {
    FlProject proj;
    FlSched *sched;
    KApp *app;
    void (*lock)(int on);   /* keeps the audio out while the scheduler's programs change (NULL: no audio) */
    int active;
    int track, node;        /* the focus; node == the chain's length: the "+" slot */
    int add_kind;           /* the "+" slot's choice */
    int cursor;             /* a Pad's selected step (the black keys' number) */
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
 * 0..15 white (the steps), 16..26 black (a Beat's lanes; a held Pad step's alternation) */
int fl_ui_key_level(FlUi *u, int id);

#endif
