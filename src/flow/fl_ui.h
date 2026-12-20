/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen and controls, over Fune. Flow owns the screen and the controls while active; the sound pages
 * (SOUND, EDIT, ENV, LFO, FX, GLO, ARP) are Fune's own, for the focused line's instrument, and HOME or SEQ comes back.
 *
 * Four views: STEP edits a piece of the focused line; ARRANGE (SEQ) its chain, the scenes; PERFORM (SHIFT + SEQ) transforms
 * held on the keys; KEYS (REC) plays the line live and records it. docs/flowwave/README.md: the whole map.
 * The FM-1's black keys come in groups, left to right: trio 1 (F# G# A#), pair 1 (C# D#), trio 2, pair 2, one. The one is
 * SHIFT in every view (held).
 */
#ifndef FL_UI_H
#define FL_UI_H
#include "kreisel.h"
#include "gfx.h"
#include "fl_graph.h"
#include "fl_sched.h"

enum { FL_VIEW_STEP, FL_VIEW_ARRANGE, FL_VIEW_PERFORM, FL_VIEW_KEYS, FL_VIEW_SONG };

typedef struct {
    FlProject proj;
    FlSched *sched;
    KApp *app;
    void (*lock)(int on);   /* what keeps the audio out (the live keys' notes) */
    int active, view;
    int line, node;         /* the focus: node 0 the source, 1..nxf the transforms, nxf + 1 the "+" slot */
    int piece[FL_LINES];    /* each line's piece in hand */
    int lane[FL_LINES];     /* each Beat line's lane in hand */
    int cursor;             /* the selected step (a Pad's; a Beat's last struck) */
    int arr;                /* ARRANGE: the chain's cursor */
    int add_kind;           /* the "+" slot's choice */
    int keys_down;          /* keys held (not SHIFT): a Pad's knobs are the selected step's */
    uint32_t held;          /* the keys held (bit id) */
    int shift;
    int home_held, swallow_home_up;
    int compile_failed;
    FlPiece clip;           /* SHIFT + trio 1: copied, pasted */
    int clip_full;
    int scene;              /* the scene last recalled or stored, -1 none */
    uint16_t perf_latch;    /* PERFORM: transforms latched on (SHIFT + the key) */
    int rec;                /* KEYS: recording into the piece playing */
    int keys_oct;           /* KEYS: the white keys' degrees moved by this */
    struct { int8_t inst, note, drum, step, piece; float at; } live[27];   /* KEYS: each key's note sounding (note -1 none) */
    uint32_t rec_ms; int rec_step;   /* (a chord: keys struck together go to one step) */
    GCanvas *cv;            /* where it draws: the host's (the FM-1: Fune's own canvas), or own_cv */
    GCanvas own_cv;
    KTheme th;
    uint32_t now_ms;
    uint32_t toast_ms; char toast[40];   /* a word over the nodes for a moment (the sound changed) */
    int pend_off, pend_step;   /* STEP, a Pad: the step's own note key held: made a rest when let go, unless something was edited */
    int edited;             /* (a knob or SELECT turned while a key was held) */
    uint32_t shift_ms, home_ms;   /* when SHIFT, HOME went down (held alone a moment: the key map) */
    int help_off;           /* (a knob turned meanwhile: not shown) */
    int song_cur;           /* SONG: the cursor in its entries */
    int step_page;          /* STEP, a step held: its knobs' page (0: COND RATCHET LENGTH CHANCE, a Beat's locks; 1: VELOCITY NUDGE) */
    uint32_t gen_seed;      /* SHIFT + pair 2's first: the next variation */
    int gen_n;
    uint32_t tap_ms[5]; int ntap;   /* HOME + any key: the taps (tap tempo) */
    uint32_t tap_keys;      /* (their ends, swallowed) */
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
