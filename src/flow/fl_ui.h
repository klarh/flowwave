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

/* where a platform keeps each song slot's patterns (Fune's slot keeps the sounds): 0 written / loaded */
enum { FL_STORE_NONE = -10 };   /* read: nothing kept for that slot */
typedef struct {
    int (*write)(void *ctx, int slot, const FlProject *p);
    int (*read)(void *ctx, int slot, FlProject *p);   /* refused (damaged, none): p as it was */
    void (*erase)(void *ctx, int slot);
    void *ctx;
} FlStore;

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
    struct { int8_t inst, note, drum, step, piece; int16_t chord; float at; } live[27];   /* KEYS: each key's note sounding (note -1 none;
                                                                  * chord >= 0: a Chord line's, its voicing's notes) */
    uint32_t rec_ms; int rec_step;   /* (a chord: keys struck together go to one step) */
    GCanvas *cv;            /* where it draws: the host's (the FM-1: Fune's own canvas), or own_cv */
    GCanvas own_cv;
    KTheme th;
    uint32_t now_ms;
    uint32_t toast_ms; char toast[40];   /* a word over the nodes for a moment (the sound changed) */
    int pend_off, pend_step;   /* STEP, a Pad: the step's own note key held: made a rest when let go, unless something was edited */
    int edited;             /* (a knob or SELECT turned while a key was held) */
    int goto_held;          /* STEP, a Pad: GO TO held: the white keys are the steps */
    int auto_next;          /* STEP, a Pad: a note entered moves the cursor on (by its length) when its key is let go */
    int adv_id;             /* (that key, -1 none) */
    uint32_t shift_ms, home_ms;   /* when SHIFT, HOME went down (held alone a moment: the key map) */
    int help_off;           /* (a knob turned meanwhile: not shown) */
    int song_cur;           /* SONG: the cursor in its entries */
    int step_page;          /* STEP, a step held: its knobs' page (0: COND RATCHET LENGTH CHANCE, a Beat's locks; 1: VELOCITY NUDGE) */
    uint32_t gen_seed;      /* SHIFT + pair 2's first: the next variation */
    int gen_n;
    uint32_t tap_ms[5]; int ntap;   /* HOME + any key: the taps (tap tempo) */
    uint32_t tap_keys;      /* (their ends, swallowed) */
    int in_save;            /* SAVE: Fune's overlay has the screen and the controls until it closes */
    uint32_t balloon_seen;  /* (Fune's SAVE balloons, said on Flow's screen) */
    const FlStore *store;
} FlUi;

/* canvas: a 240 x 240 canvas to draw on (shared with Fune's UI on the FM-1: no second 115 KB), or NULL for one of its own */
int fl_ui_init(FlUi *u, KApp *app, FlSched *sched, void (*lock)(int on), GCanvas *canvas);
/* an action from the controls: 1 if Flow took it, 0 to let Fune have it */
int fl_ui_action(FlUi *u, const KAction *e);
/* the frame (when active); returns 1 while it moves (playing) */
int fl_ui_draw(FlUi *u, uint32_t now_ms);
const GCanvas *fl_ui_canvas(const FlUi *u);
void fl_ui_publish(FlUi *u);   /* compile and hand the project to the scheduler */
/* SAVE's song slots keep the patterns too, in store (Fune's SAVE calls it: kreisel_save.h's companion) */
void fl_ui_set_store(FlUi *u, const FlStore *store);
/* the patterns of the slot the song was loaded from (power-on: Fune's song is loaded before Flow starts) */
void fl_ui_load_slot(FlUi *u, int slot);
/* every frame, Flow's or Fune's: hands the screen back when Fune's SAVE overlay closes */
void fl_ui_tick(FlUi *u, uint32_t now_ms);
/* a key's light while Flow has the screen, 0..64 (Fune's levels); -1: not Flow's (Fune lights it). Keys as KAction ids:
 * 0..15 white, 16..26 black */
int fl_ui_key_level(FlUi *u, int id);

#endif
