/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the project. Lines of music, each played on one of the instruments (Fune's tracks): several lines can share
 * an instrument (a kick line and a hat line on the drum kit; a bass and a counter-line on one synth). A line is
 *   pieces    up to FL_PIECES short patterns (A..H): a Pad's steps (scale degrees) or a Beat's drum lanes, one cycle each
 *   chain     the order they play in, one a cycle (Strudel's cat): A A B A
 *   xf        transforms over the whole chain (.fast(2), .firstOf(4, x => x.rev()) ...)
 * A line compiles to Strudel code (each distinct piece one mini-notation string, so a piece repeated in the chain plays
 * the same every time, as in Strudel), and the engine plays exactly that code (tests/flow: checked against Strudel). */
#ifndef FL_GRAPH_H
#define FL_GRAPH_H
#include <stdint.h>
#include "fl_pat.h"

#define FL_LINES 8
#define FL_INSTR 4          /* instruments: Fune's tracks on the FM-1 */
#define FL_PIECES 8         /* a line's pieces, A..H */
#define FL_CHAIN 16         /* a line's chain: entries */
#define FL_XF 6             /* a line's transforms */
#define FL_STEPS 16
#define FL_LANES 8          /* Fune's drum lanes: BD SD CH OH CP LT HT RIM */
#define FL_PARAMS 4         /* a node's values (the four knobs) */
#define FL_CHORD 2          /* a Pad step's notes besides its own: up to a triad */
#define FL_LOCKS 4          /* a step's locks: the instrument's four macros (a kit: its lane's TUNE DCAY CRSH HUMN) */
#define FL_LOCK_NONE 0xFF
#define FL_NO_NOTE (-128)
#define FL_SCENES 8
#define FL_HOLD_NONE 0xFF
#define FL_SONG 16          /* a song's entries */

typedef enum {
    FK_NONE,                /* an empty transform slot (turned to none: removed when the focus leaves it) */
    FK_PAD, FK_BEAT,        /* a line's kind (its instrument's: a drum kit plays a Beat) */
    FK_FAST, FK_SLOW, FK_REV, FK_PALIN, FK_PLY, FK_DEGRADE, FK_EUCLID, FK_LATE, FK_EVERY,   /* transforms */
    FK_SWING, FK_OFF, FK_ITER, FK_CHUNK, FK_SOMETIMES,
    FK_ARP,                 /* .arp("{0 1 2}%16"): a chord's notes one at a time */
    FK_MOTION,              /* not a transform of the notes: a slow movement of one of the instrument's four macros (or the gate) */
    FK_GATE,                /* .clip(x): how long each note sounds, of its whole (5..200 %; none: FL_GATE_DEFAULT) */
    FK_VOICE,               /* not a transform either: how chords are voiced (.anchor .mode), and a Pad following a Chord line's
                             * chords (n(..).set(chord(..)).voicing()): MODE, ANCHOR, FOLLOW */
    FK_CHORD,               /* a line's kind: a chord a step (chord("<C Am F G>").voicing()) */
    FK_COUNT
} FlKind;
#define FK_FIRST_XF FK_FAST
#define FK_LAST_XF FK_VOICE
#define FL_GATE_DEFAULT 90  /* % of its whole a note sounds when its line has no GATE */
#define FL_MOVE_GATE FL_LOCKS   /* MOTION's MOVES past the four macros: the gate */

/* a step condition: which of the piece's turns it plays on (mini-notation's < >: 2:4 is "<~ d ~ ~>"); 0 always */
#define FL_CONDS 17
const char *fl_cond_name(int c);
int fl_cond_period(int c);   /* the rounds a condition counts over (1:4: 4); 0 none */

/* a Chord line's step: deg its root as a degree of the line's scale, chord[0] its quality (FL_CQ_*; FL_CQ_FIRST + q: Strudel's
 * symbol q, fl_chord_sym), chord[1] the root a semitone down (-1) or up (1) */
enum { FL_CQ_AUTO, FL_CQ_AUTO7, FL_CQ_FIRST };   /* the scale's own triad, seventh (AUTO: also FL_NO_NOTE) */

/* a Pad step: on, its scale degree (and up to two more: a chord), and the per-step modifiers (mini-notation's *, @, ?, < >).
 * A Beat's steps are its lanes' bits; their locks are kept here too. */
typedef struct {
    uint8_t on;
    int8_t deg;             /* scale degree, -24 .. 48 */
    uint8_t ratchet;        /* 1..4: "d*n" */
    uint8_t len;            /* 1..16: "d@n", the following steps held */
    uint8_t chance;         /* 0..3: always, 75 %, 50 %, 25 %: "d?0.25" ... */
    uint8_t cond;           /* 0..FL_CONDS-1 */
    int8_t chord[FL_CHORD]; /* more degrees sounding with it ("[d,c,e]"), FL_NO_NOTE none */
    uint8_t lk[FL_LOCKS];   /* locked values, 0..200 across the parameter's range; FL_LOCK_NONE: the instrument's own */
    uint8_t ex;             /* bits 0-1 the velocity (FL_VEL_*), bits 2-4 the nudge (signed, -3..3: 1/96 of a cycle each),
                             * bits 5-6 a Pad chord's arp (FL_ARP_*: its notes one after another inside the step, "[0 2 4]") */
} FlStep;
enum { FL_VEL_NORMAL, FL_VEL_ACCENT, FL_VEL_SOFT, FL_VELS };
int fl_step_vel(const FlStep *s);          /* FL_VEL_* */
int fl_step_nudge(const FlStep *s);        /* -3..3 */
void fl_step_set_vel(FlStep *s, int v);
void fl_step_set_nudge(FlStep *s, int n);
enum { FL_ARP_OFF, FL_ARP_UP, FL_ARP_DOWN, FL_ARP_UPDOWN, FL_ARPS };
int fl_step_arp(const FlStep *s);
void fl_step_set_arp(FlStep *s, int a);
const char *fl_arp_name(int a);
int fl_vel_value(int v);                   /* the MIDI velocity of FL_VEL_* */
#define FL_NUDGE_DIV 96     /* a nudge unit: this many to the cycle (a 16th is 6) */

typedef struct {
    uint8_t len;            /* steps, 1..16: squeezed into its cycle */
    FlStep step[FL_STEPS];  /* (a Pad's) */
    uint16_t lane[FL_LANES];   /* (a Beat's: a bit a step; both kept, a line turned from one kind to the other keeps its notes) */
} FlPiece;

typedef struct { uint8_t kind; int8_t p[FL_PARAMS]; } FlXf;

typedef struct {
    uint8_t kind;           /* FK_PAD or FK_BEAT */
    uint8_t inst;           /* the instrument it plays */
    int8_t oct, scale, key; /* a Pad's */
    uint8_t mute;
    uint8_t level;          /* 0..100 %: its notes' velocity scaled (a mix of the lines on one instrument) */
    FlPiece piece[FL_PIECES];
    uint8_t chain[FL_CHAIN], nchain;   /* piece indices; nchain >= 1 */
    FlXf xf[FL_XF];
    uint8_t nxf;
} FlLine;

int fl_step_chord(const FlLine *l, const FlStep *s);   /* a Chord line's step: FV_CHORD's n (root * 32 + Strudel's quality) */
int fl_chord_text(int chord, char *buf, int len);      /* "Am7" */
/* a line's VOICE: its mode, anchor and the line it follows (-1 none); a Chord line's or a following Pad's (else defaults) */
void fl_line_voice(const FlLine *l, int *mode, int *anchor, int *follow);

/* a scene: which lines are muted and which hold one piece (FL_HOLD_NONE: they play their chain) */
typedef struct { uint8_t used, mute; uint8_t hold[FL_LINES]; } FlScene;

/* a song: scenes in order, each for some bars (Strudel's arrange). While it is on, a line plays in each entry what the
 * entry's scene says (muted: nothing; holding a piece: that; else its chain), and the holds and scenes played by hand
 * wait. A scene never stored: every line its chain. */
typedef struct { uint8_t scene, bars; } FlSongEntry;

/* perform: transforms held on the keys, over the lines picked (bits) */
enum { FX_FAST2, FX_HALF, FX_REV, FX_PLY2, FX_PLY4, FX_THIN, FX_ECHO, FX_NUDGE, FX_ITER4, FX_SWING8, FL_PERF_N };
const char *fl_perf_name(int k);

typedef struct {
    FlLine line[FL_LINES];
    uint8_t hold[FL_LINES]; /* a line holding one piece (looped) instead of its chain; FL_HOLD_NONE: its chain */
    FlScene scene[FL_SCENES];
    uint16_t perf;          /* the perform transforms held (bit FX_*), in key order */
    uint8_t perf_every[FL_PERF_N];   /* each one's: only the first of every n cycles (firstOf); 0, 1: every cycle */
    uint8_t perf_lines;     /* the lines they act on */
    uint16_t bpm;           /* one cycle is one bar of four beats: cps = bpm / 240 */
    FlSongEntry song[FL_SONG];
    uint8_t nsong, song_on;
    uint32_t song_start;    /* the cycle the song's first bar falls on (.late(n): started, or jumped to, while playing) */
} FlProject;

int fl_song_active(const FlProject *p);    /* on, and something in it */
int fl_song_total(const FlProject *p);     /* its bars */
int fl_song_entry_start(const FlProject *p, int e);   /* the bar entry e starts on */
/* where cycle c falls: the entry (-1: no song), and *local, the cycle inside that entry as arrange counts it there */
int fl_song_at(const FlProject *p, long c, long *local);
/* what a line plays in entry e: its chain, or the piece the scene holds (1); 0: muted there */
int fl_song_line(const FlProject *p, int e, int line, const uint8_t **chain);

/* what a compiled line plays through: how its values become notes, on which instrument */
typedef struct {
    int root;               /* the node to query, -1: silent */
    uint8_t drum, inst;
    uint8_t scale, key, octave;
} FlOut;

typedef struct {
    FPool pool;
    FlOut out[FL_LINES];
    const FlProject *proj;  /* (where the locks are read, at the note: an edit to one is heard at once) */
    uint32_t gen;
} FlProgram;

void fl_project_init(FlProject *p);          /* empty: the lines, their kinds and instruments, no notes */
void fl_project_demo(FlProject *p);          /* (the tests' and tools'): a beat on line 1 and a bass on line 2 */
void fl_line_init(FlLine *l, int kind, int inst);
void fl_piece_init(FlPiece *pc);
int fl_piece_empty(const FlLine *l, const FlPiece *pc);
const char *fl_kind_name(int kind);                 /* the chip's word: PAD, FAST ... */

/* a transform's values (the four knobs) */
void fl_xf_init(FlXf *x, int kind);
int fl_xf_param_count(const FlXf *x);
const char *fl_xf_param_name(const FlXf *x, int i);
int fl_xf_param_text(const FlXf *x, int i, char *buf, int len);
void fl_xf_param_delta(FlXf *x, int i, int d);
/* the source's values: a Pad's STEPS LEVEL SCALE KEY, a Beat's STEPS LEVEL (the piece's length is STEPS; the octave: OCT-/+) */
int fl_src_param_count(const FlLine *l);
const char *fl_src_param_name(const FlLine *l, int i);
int fl_src_param_text(const FlLine *l, const FlPiece *pc, int i, char *buf, int len);
void fl_src_param_delta(FlLine *l, FlPiece *pc, int i, int d);

/* a piece as mini-notation (what fl_mini parses); flags gets FL_MINI_DRUMS for a Beat. Returns its length. */
int fl_piece_mini(const FlLine *l, const FlPiece *pc, char *buf, int len, int *flags);
int fl_piece_locked(const FlLine *l, const FlPiece *pc);   /* any step has what is read at its note (locks, velocity, nudge) */
int fl_step_locked(const FlStep *s);                       /* the step locks something */
int fl_step_tagged(const FlStep *s);                       /* locks, or a velocity or a nudge of its own */

/* motion: a line's FK_MOTION transforms at cycle position pos, as each macro's offset (-100..100 % of its range;
 * FL_MOD_NONE untouched); returns 0 when none moves */
#define FL_MOD_NONE (-128)
int fl_line_motion(const FlLine *l, double pos, int8_t mod[FL_LOCKS]);
/* the gate at cycle position pos: % of its whole a note starting there sounds (its GATE, or FL_GATE_DEFAULT; moved by a
 * MOTION on FL_MOVE_GATE, by DEPTH percentage points), 5..200 */
int fl_line_gate(const FlLine *l, double pos);
/* a line's code. FL_CODE_STRUDEL: as Strudel's REPL reads it (n(cat("..", ..)).scale(..).fast(2)); FL_CODE_TEST: the
 * values alone (cat(mini(".."), ..).fast(2): scale degrees or drum names), for the differential test. Returns its length. */
enum { FL_CODE_STRUDEL, FL_CODE_TEST };
int fl_line_code(const FlLine *l, char *buf, int len, int style);
/* a line's code as it plays in the project: its hold and the perform transforms on it too */
int fl_project_line_code(const FlProject *p, int line, char *buf, int len, int style);
/* the chain it plays: its own, or the piece it holds; returns the entries */
int fl_line_chain(const FlProject *p, int line, const uint8_t **chain);
/* compile the project; 0, or -1 when something did not fit (the line that failed plays nothing) */
int fl_compile(const FlProject *p, FlProgram *out);
/* an event's value as a MIDI note (a Pad's degree through its scale) or a lane; -1: none */
int fl_out_note(const FlOut *o, FVal v);

int fl_scale_count(void);
const char *fl_scale_name(int i);
const char *fl_key_name(int k);

#endif
