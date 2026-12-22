/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen (240 x 240) and its controls (fl_ui.h; docs/flowwave/README.md: the map) */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "fl_ui.h"
#include "kreisel_engine.h"
#include "kreisel_save.h"
#include "fl_save.h"

#define W 240
#define H 240
#define HEAD_H 18
#define LINES_Y 21          /* the lines: two rows of four */
#define LINE_H 13
#define NODES_Y 52          /* the focused line: its source and transforms */
#define NODE_H 13
#define NODES_SHOWN 4
#define CHAIN_Y 69          /* its chain of pieces */
#define GRID_Y 87           /* the piece's steps (STEP, KEYS) / the chain at large (ARRANGE) / the transforms (PERFORM) */
#define CODE_Y 136
#define CODE_LINES 3
#define CARD_Y 184
#define CARD_H 54
#define FULL 64             /* a key's light, full */
#define CHORD_MS 60         /* KEYS: keys struck this close together go to one step */

uint32_t track_hue(int t);   /* (src/ui/draw.c: the track's colour) */
extern const KApp *hue_app;

/* the black keys, left to right in their groups (3-2-3-2-1); the one is SHIFT */
enum { BK_T1A, BK_T1B, BK_T1C, BK_P1A, BK_P1B, BK_T2A, BK_T2B, BK_T2C, BK_P2A, BK_P2B, BK_SHIFT };

static const char *const LANE_NAME[FL_LANES] = {"BD", "SD", "CH", "OH", "CP", "LT", "HT", "RIM"};
static const char *const KIT_LOCK[FL_LOCKS] = {"TUNE", "DCAY", "CRSH", "HUMN"};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int wrapn(int v, int n) { v %= n; return v < 0 ? v + n : v; }   /* a selection: round the ends */
static FlLine *ln(FlUi *u) { return &u->proj.line[u->line]; }
static FlPiece *pc(FlUi *u) { return &ln(u)->piece[u->piece[u->line]]; }
static int nslots(const FlLine *l) { return 1 + l->nxf + (l->nxf < FL_XF); }   /* source, transforms, "+" */
static FlXf *focused_xf(FlUi *u) { return u->node >= 1 && u->node <= ln(u)->nxf ? &ln(u)->xf[u->node - 1] : NULL; }

static const KEngine *engine_of(const FlUi *u, int inst)
{
    return inst >= 0 && inst < K_TRACKS ? k_engine_at(u->app->sound[inst]) : NULL;
}
static int engine_drum(const FlUi *u, int inst) { const KEngine *e = engine_of(u, inst); return e && e->drum; }

static int drum_engine(void)
{
    int e;
    for (e = 0; e < k_engine_count(); e++) if (k_engine_at(e)->drum) return e;
    return -1;
}

/* a first start's sounds: each instrument a named preset (PRESETS - then + comes back to it), a kit, a bass, keys, a lead.
 * Only on an instrument as k_init left it (its engine's defaults, no preset): a song or session loaded keeps its own. */
static void start_sound(KApp *a, int t)
{
    static const char *const START[4][2] = {{"Drum", "Classic"}, {"Retro", "Fat Bass"}, {"Digital", "E.Piano"}, {"Retro", "Saw Lead"}};
    const KEngine *k = k_engine_at(a->sound[t]);
    int e, i;
    if (t >= 4 || a->factory[t] >= 0 || a->preset_slot[t] >= 0) return;
    for (i = 0; i < k->nparams; i++) if (a->params[t][K_PAGE_SOUND][4 + i] != k->edit[i].def) return;   /* (its sound changed) */
    for (e = 0; e < k_engine_count(); e++) {
        if (strcmp(k_engine_at(e)->name, START[t][0])) continue;
        k_track_engine(a, t, e);
        for (i = 0; i < k_factory_count(k_engine_uid(e)); i++)
            if (!strcmp(k_factory_name(k_engine_uid(e), i), START[t][1])) { k_factory_apply(a, t, i); return; }
    }
}

/* a line made another kind: a Pad's chord notes and a Chord line's qualities are not each other's (cleared); an empty
 * piece of a new Chord line four steps, a chord a beat */
static void line_kind(FlLine *l, int k)
{
    int p, i;
    if ((l->kind == FK_CHORD) != (k == FK_CHORD))
        for (p = 0; p < FL_PIECES; p++) {
            FlPiece *P = &l->piece[p];
            if (k == FK_CHORD && fl_piece_empty(l, P)) P->len = 4;
            for (i = 0; i < FL_STEPS; i++) P->step[i].chord[0] = P->step[i].chord[1] = FL_NO_NOTE;
        }
    l->kind = (uint8_t)k;
}

/* a line's kind follows its instrument (a drum kit plays a Beat); 1 if any changed */
static int kinds_follow(FlUi *u)
{
    int i, changed = 0;
    for (i = 0; i < FL_LINES; i++) {
        FlLine *l = &u->proj.line[i];
        const int k = engine_drum(u, l->inst) ? FK_BEAT : l->kind == FK_CHORD ? FK_CHORD : FK_PAD;   /* (a Chord line stays one on a synth) */
        if (l->kind != k) { line_kind(l, k); changed = 1; }
    }
    return changed;
}

#define TOAST_MS 1500u
static void toast_show(FlUi *u) { u->toast_ms = u->now_ms ? u->now_ms : 1; }
/* what a press just did, in a word or two over the nodes */
static void say(FlUi *u, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(u->toast, sizeof u->toast, fmt, ap);
    va_end(ap);
    toast_show(u);
}
/* the line's instrument and its sound, named for a moment (PRESETS, ALGORITHM, a black key) */
static void sound_toast(FlUi *u)
{
    const FlLine *l = ln(u);
    const KEngine *e = engine_of(u, l->inst);
    const char *pre = l->inst < K_TRACKS ? u->app->preset_name[l->inst] : "";
    snprintf(u->toast, sizeof u->toast, "INST %d  %s%s%s", l->inst + 1, e ? e->name : "-", pre[0] ? " / " : "", pre);
    u->toast_ms = u->now_ms ? u->now_ms : 1;
}

void fl_ui_publish(FlUi *u)
{
    if (!u->sched) return;
    u->compile_failed = fl_sched_publish(u->sched, &u->proj, NULL) < 0;
}

/* a change made while performing: at the next 16th, not the next bar */
static void publish_now(FlUi *u)
{
    if (!u->sched) return;
    u->compile_failed = fl_sched_publish_q(u->sched, &u->proj, FL_GRID / 16) < 0;
}

int fl_ui_init(FlUi *u, KApp *app, FlSched *sched, void (*lock)(int on), GCanvas *canvas)
{
    int i;
    memset(u, 0, sizeof *u);
    u->app = app; u->sched = sched; u->lock = lock;
    u->active = 1;
    u->add_kind = FK_FAST;
    u->scene = -1;
    u->pend_off = -1; u->adv_id = -1;
    for (i = 0; i < 27; i++) { u->live[i].note = -1; u->live[i].chord = -1; }
    fl_project_init(&u->proj);
    k_theme(&u->th, K_THEME_DARK);
    if (canvas) u->cv = canvas;
    else if (g_init(&u->own_cv, W, H)) u->cv = &u->own_cv;
    else return 0;
    for (i = 0; i < FL_INSTR && i < K_TRACKS; i++) {   /* the instruments the starting lines want: a kit for a Beat */
        int j, beat = 0, pad = 0;
        for (j = 0; j < FL_LINES; j++) if (u->proj.line[j].inst == i) { if (u->proj.line[j].kind == FK_BEAT) beat++; else pad++; }
        if (beat > pad && !engine_drum(u, i) && drum_engine() >= 0) k_track_engine(app, i, drum_engine());
        else if (pad > beat && engine_drum(u, i)) k_track_engine(app, i, 0);
    }
    if (!app->song_from) for (i = 0; i < FL_INSTR && i < K_TRACKS; i++) start_sound(app, i);
    kinds_follow(u);
    fl_ui_publish(u);
    return 1;
}

const GCanvas *fl_ui_canvas(const FlUi *u) { return u->cv; }

/* ---- SAVE: Fune's song slots keep the patterns too ---- */

/* a project put in place (loaded): the UI's own state from the start, the line and piece in hand the first */
static void loaded(FlUi *u)
{
    int i;
    u->line = 0; u->node = 0; u->cursor = 0; u->arr = 0; u->song_cur = 0; u->scene = -1;
    for (i = 0; i < FL_LINES; i++) { u->piece[i] = 0; u->lane[i] = 0; }
    u->proj.perf = 0; u->perf_latch = 0; u->proj.song_start = 0;
    u->view = FL_VIEW_STEP; u->step_page = 0; u->rec = 0;
    if (u->app->bpm >= 40) u->proj.bpm = (uint16_t)u->app->bpm;   /* (Fune's song has it too: the two the same) */
    if (u->sched) u->sched->bpm = u->proj.bpm;
    kinds_follow(u);
    fl_ui_publish(u);
}

static int comp_save(void *ctx, int slot)
{
    FlUi *u = (FlUi *)ctx;
    return u->store && u->store->write ? u->store->write(u->store->ctx, slot, &u->proj) : -1;
}
void fl_ui_load_slot(FlUi *u, int slot)
{
    int rc;
    if (!u->store || !u->store->read) return;
    rc = u->store->read(u->store->ctx, slot, &u->proj);
    if (rc == FL_STORE_NONE) { fl_project_init(&u->proj); say(u, "SONG %d: NO PATTERNS KEPT", slot + 1); }
    else if (rc != 0) say(u, "SONG %d: PATTERNS DAMAGED", slot + 1);   /* (the ones in hand stay) */
    else say(u, "SONG %d LOADED", slot + 1);
    loaded(u);
}
static void comp_load(void *ctx, int slot) { fl_ui_load_slot((FlUi *)ctx, slot); }
static void comp_erase(void *ctx, int slot) { FlUi *u = (FlUi *)ctx; if (u->store && u->store->erase) u->store->erase(u->store->ctx, slot); }
static uint32_t comp_print(void *ctx) { return fl_save_print(&((FlUi *)ctx)->proj); }
static int comp_busy(void *ctx) { const FlUi *u = (const FlUi *)ctx; return u->sched && (u->sched->playing || u->sched->running); }

void fl_ui_set_store(FlUi *u, const FlStore *store)
{
    static KSaveCompanion c;
    u->store = store;
    c.save = comp_save; c.load = comp_load; c.erase = comp_erase; c.print = comp_print; c.busy = comp_busy; c.ctx = u;
    k_save_companion(store ? &c : 0);
}

void fl_ui_tick(FlUi *u, uint32_t now_ms)
{
    const KBalloon *b = &u->app->balloon;
    const uint32_t seen = b->in_ms * 31u + b->held_ms + (uint32_t)b->kind;
    u->now_ms = now_ms;
    if (seen != u->balloon_seen) {   /* what Fune's SAVE said, on Flow's screen too */
        u->balloon_seen = seen;
        switch (b->kind) {
        case K_BALLOON_SAVED: say(u, "SAVED: SONG %d", u->app->song_from); break;
        case K_BALLOON_SAVE_FAIL: say(u, "SAVE FAILED"); break;
        case K_BALLOON_SAVE_WAIT: say(u, "SAVES WHEN PLAY STOPS"); break;
        case K_BALLOON_STOP: say(u, "STOP PLAY FIRST"); break;
        case K_BALLOON_ERASED: say(u, "SONG ERASED"); break;
        default: break;
        }
    }
    if (u->in_save && !u->app->save_open) {   /* Fune's SAVE closed: the screen Flow's again */
        u->in_save = 0;
        u->active = 1;
    }
}

/* a transform turned to "-" goes when the focus leaves it */
static void tidy(FlUi *u, int li)
{
    FlLine *l = &u->proj.line[li];
    int i, o = 0;
    for (i = 0; i < l->nxf; i++) if (l->xf[i].kind != FK_NONE) l->xf[o++] = l->xf[i];
    if (o != l->nxf) { l->nxf = (uint8_t)o; fl_ui_publish(u); }
}

static void focus_move(FlUi *u, int d)
{
    while (d) {
        const int l0 = u->line;
        if (d > 0) {
            if (u->node < nslots(ln(u)) - 1) u->node++;
            else { u->line = (u->line + 1) % FL_LINES; u->node = 0; }   /* (round the end: the first line) */
            d--;
        } else {
            if (u->node > 0) u->node--;
            else { u->line = (u->line + FL_LINES - 1) % FL_LINES; u->node = nslots(ln(u)) - 1; }
            d++;
        }
        if (l0 != u->line) { tidy(u, l0); u->arr = 0; }
    }
    if (u->node > nslots(ln(u)) - 1) u->node = nslots(ln(u)) - 1;
}

static void line_select(FlUi *u, int li)
{
    if (li == u->line) return;
    tidy(u, u->line);
    u->line = li; u->node = 0; u->arr = 0;
}

static void kind_turn(FlUi *u, int d)
{
    FlLine *l = ln(u);
    FlXf *x = focused_xf(u);
    if (u->node == 0) {   /* the source: the instrument it plays, and on a synth a Pad or a Chord line (1 BEAT, 2 PAD, 2 CHORD ..) */
        int at[FL_INSTR * 2], n = 0, i, cur = 0;
        for (i = 0; i < FL_INSTR; i++) {
            if (engine_drum(u, i)) at[n++] = i * 2;
            else { at[n++] = i * 2; at[n++] = i * 2 + 1; }
        }
        for (i = 0; i < n; i++) if (at[i] == l->inst * 2 + (l->kind == FK_CHORD)) cur = i;
        cur = wrapn(cur + (d > 0 ? 1 : -1), n);
        l->inst = (uint8_t)(at[cur] / 2);
        line_kind(l, at[cur] & 1 ? FK_CHORD : l->kind == FK_BEAT ? FK_BEAT : FK_PAD);
        kinds_follow(u);
        sound_toast(u);
    } else if (!x) {   /* "+": a transform added at once, so it is heard */
        if (l->nxf >= FL_XF) return;
        fl_xf_init(&l->xf[l->nxf++], u->add_kind);
    } else {   /* a transform: its kind, or "-" before the first */
        const int n = FK_LAST_XF - FK_FIRST_XF + 2;   /* "-", then each kind, round the ends */
        int k = x->kind == FK_NONE ? 0 : x->kind - FK_FIRST_XF + 1;
        k = wrapn(k + (d > 0 ? 1 : -1), n);
        k = k == 0 ? FK_NONE : FK_FIRST_XF + k - 1;
        fl_xf_init(x, k);
        if (k != FK_NONE) u->add_kind = k;
    }
    fl_ui_publish(u);
}

/* ---- locks: what the four slots turn, and their values as the instrument shows them ---- */

static const char *lock_name(FlUi *u, int k)
{
    const FlLine *l = ln(u);
    const KEngine *e = engine_of(u, l->inst);
    if (l->kind == FK_BEAT || (e && e->drum)) return KIT_LOCK[k];
    if (!e || e->macro[k] >= e->nparams) return "-";
    return e->edit[e->macro[k]].label;
}

static void lock_text(FlUi *u, int k, int v, char *b, int len)
{
    const FlLine *l = ln(u);
    const KEngine *e = engine_of(u, l->inst);
    if (v == FL_LOCK_NONE) { snprintf(b, (size_t)len, "--"); return; }
    if (l->kind == FK_BEAT || !e || e->drum || e->macro[k] >= e->nparams) { snprintf(b, (size_t)len, "%d", (v * 127 + 100) / 200); return; }
    {
        const KParamDesc *d = &e->edit[e->macro[k]];
        const int x = d->min + ((d->max - d->min) * v + 100) / 200;
        if (d->fmt == KF_ENUM && d->names) {
            int i = 0;
            while (d->names[i] && i < x - d->min) i++;
            snprintf(b, (size_t)len, "%s", d->names[i] ? d->names[i] : "?");
        } else snprintf(b, (size_t)len, "%d", x);
    }
}

static void lock_turn(FlUi *u, FlStep *s, int k, int d)
{
    if (k < 0 || k >= FL_LOCKS) return;
    s->lk[k] = (uint8_t)clampi((s->lk[k] == FL_LOCK_NONE ? 100 : s->lk[k]) + d * 2, 0, 200);
    fl_ui_publish(u);   /* (the program reads locks live: heard at the next note) */
}

static void step_knob(FlUi *u, int k, int d)
{
    FlStep *s = &pc(u)->step[u->cursor];
    s->on = 1;
    switch (k) {
    case 0: s->cond = (uint8_t)clampi(s->cond + d, 0, FL_CONDS - 1); break;
    case 1: s->ratchet = (uint8_t)clampi(s->ratchet + d, 1, 4); break;
    case 2: s->len = (uint8_t)clampi(s->len + d, 1, FL_STEPS); break;
    case 3: s->chance = (uint8_t)clampi(s->chance + d, 0, 3); break;
    }
    fl_ui_publish(u);
}

/* a step's second page: its velocity (SOFT NORMAL ACCENT, as a dial) and its nudge */
static const char *const VEL_NAME[FL_VELS] = {"NORM", "ACC", "SOFT"};
static void step_ex_turn(FlUi *u, FlStep *s, int k, int d)
{
    if (k == 0) {
        static const int dial[FL_VELS] = {0, 1, -1}, back[3] = {FL_VEL_SOFT, FL_VEL_NORMAL, FL_VEL_ACCENT};
        fl_step_set_vel(s, back[clampi(dial[fl_step_vel(s)] + (d > 0 ? 1 : -1), -1, 1) + 1]);
    } else if (k == 1) fl_step_set_nudge(s, fl_step_nudge(s) + (d > 0 ? 1 : -1));
    else if (k == 2 && ln(u)->kind == FK_PAD) fl_step_set_arp(s, fl_step_arp(s) + (d > 0 ? 1 : -1));   /* (a Pad's chord) */
    else return;
    fl_ui_publish(u);
}

/* a beat's steps in a piece of len: a bar's quarter (16: 4, 12: 3, triplets; 8: 2); else 3 or 4 */
static int beat_steps(int len) { return len % 4 == 0 ? len / 4 : len % 3 == 0 ? 3 : 4; }
#define BEAT_OF(u, i) (i) / beat_steps(pc(u)->len) + 1, (i) % beat_steps(pc(u)->len) + 1

static void cursor_move(FlUi *u, int d)
{
    const int len = pc(u)->len;
    u->cursor = (int)fl_mod64((u->cursor < len ? u->cursor : 0) + d, len);
}

/* trio 1, STEP and KEYS: piece <, piece >, the piece copied into the next (and that one in hand);
 * with SHIFT: copy, paste, clear */
static void piece_keys(FlUi *u, int b)
{
    FlLine *l = ln(u);
    int *p = &u->piece[u->line];
    if (u->shift) {
        if (b == BK_T1A) { u->clip = l->piece[*p]; u->clip_full = 1; say(u, "PIECE %c COPIED", 'A' + *p); }
        else if (b == BK_T1B) {
            if (u->clip_full) { l->piece[*p] = u->clip; fl_ui_publish(u); say(u, "PASTED INTO PIECE %c", 'A' + *p); }
            else say(u, "NOTHING COPIED YET");
        } else { fl_piece_init(&l->piece[*p]); fl_ui_publish(u); say(u, "PIECE %c CLEARED", 'A' + *p); }
        return;
    }
    if (b == BK_T1A) *p = (*p + FL_PIECES - 1) % FL_PIECES;
    else if (b == BK_T1B) *p = (*p + 1) % FL_PIECES;
    else if (*p < FL_PIECES - 1) { l->piece[*p + 1] = l->piece[*p]; (*p)++; fl_ui_publish(u); say(u, "PIECE %c COPIED TO %c", 'A' + *p - 1, 'A' + *p); }
    else say(u, "H IS THE LAST PIECE");
}

/* SHIFT + a white key on a Pad: that degree in or out of the step's chord */
static void chord_toggle(FlUi *u, FlStep *s, int deg)
{
    int k;
    (void)u;
    if (!s->on) { s->on = 1; s->deg = (int8_t)deg; return; }
    if (s->deg == deg) return;
    for (k = 0; k < FL_CHORD; k++) if (s->chord[k] == deg) { s->chord[k] = FL_NO_NOTE; return; }
    for (k = 0; k < FL_CHORD; k++) if (s->chord[k] == FL_NO_NOTE) { s->chord[k] = (int8_t)deg; return; }
    s->chord[FL_CHORD - 1] = (int8_t)deg;
}

static void step_clear(FlStep *s)
{
    FlPiece t;
    fl_piece_init(&t);
    *s = t.step[0];
}

/* ---- what an edit is heard as ---- */

#define PREVIEW_MS 250u
static int stopped(const FlUi *u) { return !u->sched || !u->sched->running; }

/* a Pad's step, as it will sound (its chord, its locks), cut short; a Beat's lane hit (its step's locks when step >= 0) */
static void preview(FlUi *u, int step, int lane)
{
    const FlLine *l = ln(u);
    const FlPiece *P = pc(u);
    const int tag = step >= 0 ? u->piece[u->line] * FL_STEPS + step + 1 : 0;
    if (!u->sched || l->mute) return;
    if (l->kind == FK_BEAT) {
        if (lane >= 0 && lane < FL_LANES) fl_sched_preview(u->sched, u->lock, l->inst, lane, 1, 0, u->line, tag);
        return;
    }
    {
        const FlStep *s = &P->step[step];
        const FlOut o = {0, 0, l->inst, (uint8_t)l->scale, (uint8_t)l->key, (uint8_t)l->oct};
        const uint32_t step_ms = (uint32_t)(240000u / (u->proj.bpm ? u->proj.bpm : 120) / (P->len ? P->len : 16)) * (s->len ? s->len : 1);
        int k;
        if (!s->on) return;
        if (l->kind == FK_CHORD) {   /* its voicing's notes */
            int notes[8], mode, anchor, f, n = 0;
            fl_line_voice(l, &mode, &anchor, &f);
            n = fl_chord_notes(fl_step_chord(l, s), anchor, mode, notes);
            for (k = 0; k < n; k++) fl_sched_preview(u->sched, u->lock, l->inst, notes[k], 0, step_ms < PREVIEW_MS ? step_ms : PREVIEW_MS, u->line, tag);
            return;
        }
        for (k = -1; k < FL_CHORD; k++) {
            const int deg = k < 0 ? s->deg : s->chord[k];
            FVal v = {0, FV_DEGREE, 100, 0};
            if (deg == FL_NO_NOTE) continue;
            v.n = (int16_t)deg;
            fl_sched_preview(u->sched, u->lock, l->inst, fl_out_note(&o, v), 0, step_ms < PREVIEW_MS ? step_ms : PREVIEW_MS, u->line, tag);
        }
    }
}

/* ---- a piece made up (SHIFT + pair 2's first): each press another variation ---- */

static uint32_t rnd(FlUi *u)
{
    uint32_t x = u->gen_seed ? u->gen_seed : (u->now_ms | 1u) * 2654435761u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return u->gen_seed = x ? x : 1u;
}

/* a Chord line: a progression, a chord a quarter of the piece, the scale's own chords, from I to where the next turn
 * leads (IV, V, vi, ii ...), now and then a seventh */
static void gen_chords(FlUi *u, FlPiece *P)
{
    static const int8_t next[7][3] = {{3, 4, 5}, {4, 4, 6}, {5, 3, 5}, {4, 0, 1}, {0, 5, 3}, {1, 3, 4}, {0, 0, 2}};
    const int q = P->len >= 4 ? P->len / 4 : 1;
    int i, deg = 0;
    for (i = 0; i < FL_STEPS; i++) {   /* (each step cleared but its locks) */
        FlStep *s = &P->step[i];
        uint8_t lk[FL_LOCKS];
        memcpy(lk, s->lk, sizeof lk);
        step_clear(s);
        memcpy(s->lk, lk, sizeof lk);
    }
    for (i = 0; i < P->len; i += q) {
        FlStep *s = &P->step[i];
        if (i) deg = next[deg][rnd(u) % 3];
        s->on = 1; s->deg = (int8_t)deg; s->len = (uint8_t)q;
        s->chord[0] = (int8_t)(rnd(u) % 4 == 0 ? FL_CQ_AUTO7 : FL_CQ_AUTO);
    }
}

/* a Pad: notes on the strong steps more often, a melody wandering by small steps from the root */
static void gen_pad(FlUi *u, FlPiece *P)
{
    int i, deg = 0;
    for (i = 0; i < FL_STEPS; i++) {   /* each step cleared but its locks (they are its sound) */
        FlStep *s = &P->step[i];
        uint8_t lk[FL_LOCKS];
        memcpy(lk, s->lk, sizeof lk);
        step_clear(s);
        memcpy(s->lk, lk, sizeof lk);
    }
    for (i = 0; i < P->len; i++) {
        FlStep *s = &P->step[i];
        const int chance = i == 0 ? 90 : i % 4 == 0 ? 70 : i % 2 == 0 ? 40 : 22;
        if ((int)(rnd(u) % 100) >= chance) continue;
        {
            static const int8_t walk[8] = {-2, -1, -1, 0, 1, 1, 2, 3};
            if (i) deg = clampi(deg + walk[rnd(u) % 8], -3, 9);
        }
        s->on = 1; s->deg = (int8_t)deg;
        if (i + 1 < P->len && rnd(u) % 6 == 0) { s->len = 2; i++; }   /* (held over the next) */
    }
}

/* a Beat's lane in hand: a Euclidean rhythm of a size that suits the drum, turned at random (the snare and clap on the back beat) */
static void gen_lane(FlUi *u, FlPiece *P, int lane)
{
    static const uint8_t pulses[FL_LANES][3] = {{3, 4, 5}, {2, 2, 3}, {6, 8, 11}, {1, 2, 3}, {1, 2, 2}, {2, 3, 5}, {2, 3, 5}, {3, 5, 7}};
    uint8_t bits[64];
    const int len = P->len, k = clampi(pulses[lane & 7][rnd(u) % 3] * len / 16, 1, len);
    const int rot = lane == 0 ? 0 : (lane == 1 || lane == 4) ? len / 4 : (int)(rnd(u) % (uint32_t)len);
    uint16_t m = 0;
    int i;
    if (fl_bjorklund(k, len, rot, bits, 64) < 0) return;
    for (i = 0; i < len; i++) if (bits[i]) m |= (uint16_t)(1u << i);
    P->lane[lane] = m;
}

static void generate(FlUi *u)
{
    FlLine *l = ln(u);
    if (l->kind == FK_BEAT) gen_lane(u, pc(u), u->lane[u->line]); else if (l->kind == FK_CHORD) gen_chords(u, pc(u)); else gen_pad(u, pc(u));
    fl_ui_publish(u);
    snprintf(u->toast, sizeof u->toast, "MADE UP: VARIATION %d", ++u->gen_n);
    toast_show(u);
}

/* a chord's name for the screen (the pix5 font has capitals only: Dm7 would read DM7): its root (a flat drawn as one), and
 * its kind as jazz writes it, short (2: the grid's cells) or whole. Strudel's own names are in the code. In fl_chord_find's
 * order: '' m 7 m7 M7 9 m9 M9 6 m6 o o7 aug 2 sus add9 h7 */
static void chord_show(int chord, char *b, int len, int brief)
{
    static const char *const LONG[17] = {"", "-", "7", "-7", "^7", "9", "-9", "^9", "6", "-6", "O", "O7", "+", "SUS2", "SUS4", "ADD9", "@7"};
    static const char *const SHORT[17] = {"", "-", "7", "-7", "^7", "9", "-9", "^9", "6", "-6", "O", "O7", "+", "S2", "S4", "A9", "@7"};
    const int q = chord % 32;
    char r[16];
    fl_chord_text(chord, r, sizeof r);
    if (r[1] == 'b') r[1] = '`';
    r[r[1] == '`' || r[1] == '#' ? 2 : 1] = 0;
    snprintf(b, (size_t)len, "%s%s", r, q < 17 ? (brief ? SHORT : LONG)[q] : "?");
}

/* a Chord line's white key: 1-7 the scale's chord on I..VII, 9-15 its seventh, 8 and 16 the root a semitone down, up;
 * SHIFT + white n: Strudel Flow's chord n (MAJ MIN 7 MIN7 MAJ7 9 MIN9 MAJ9 6 MIN6 DIM DIM7 AUG SUS2 SUS4 ADD9; again: the
 * scale's own). Its own chord tapped: a rest (as a Pad's note) */
static void chord_key(FlUi *u, int id)
{
    FlLine *l = ln(u);
    FlStep *s = &pc(u)->step[u->cursor];
    char b[16];
    if (u->shift) {
        const int q = FL_CQ_FIRST + id;
        if (!s->on) { s->on = 1; s->deg = 0; s->chord[1] = FL_NO_NOTE; }
        s->chord[0] = (int8_t)(s->chord[0] == q ? FL_CQ_AUTO : q);
    } else if (id == 7 || id == 15) {
        const int a = id == 7 ? -1 : 1;
        if (!s->on) { say(u, "NO CHORD HERE TO SHARPEN OR FLATTEN"); return; }
        s->chord[1] = (int8_t)(s->chord[1] == a ? FL_NO_NOTE : a);
    } else {
        const int deg = id % 8, cq = id < 8 ? FL_CQ_AUTO : FL_CQ_AUTO7;
        if (s->on && s->deg == deg && (s->chord[0] > 0 ? s->chord[0] : FL_CQ_AUTO) == cq && s->chord[1] == FL_NO_NOTE && !u->auto_next) {
            u->pend_off = id; u->pend_step = u->cursor; preview(u, u->cursor, -1);   /* (a rest when let go, if only tapped) */
            return;
        }
        s->on = 1; s->deg = (int8_t)deg; s->chord[0] = (int8_t)cq; s->chord[1] = FL_NO_NOTE;
        if (u->auto_next) u->adv_id = id;
    }
    fl_ui_publish(u);
    preview(u, u->cursor, -1);
    chord_show(fl_step_chord(l, s), b, sizeof b, 0);
    say(u, "STEP %d.%d: %s", BEAT_OF(u, u->cursor), b);
}

/* TIE: the note before the cursor held on over it, and on */
static void step_tie(FlUi *u)
{
    FlPiece *P = pc(u);
    int j;
    for (j = u->cursor - 1; j >= 0 && !P->step[j].on; j--) {}
    if (j < 0) { say(u, "NOTHING BEFORE IT TO TIE"); return; }
    if (u->cursor - j + 1 > FL_STEPS) { say(u, "AS LONG AS A NOTE GETS"); return; }
    P->step[j].len = (uint8_t)(u->cursor - j + 1);
    P->step[u->cursor].on = 0;
    fl_ui_publish(u);
    say(u, "STEP %d.%d: TIED TO %d.%d", BEAT_OF(u, u->cursor), BEAT_OF(u, j));
    cursor_move(u, 1);
}

/* SHIFT + pair 1: the piece's notes a scale degree down, up (all of them or none: none goes past the ends) */
static int deg_ok(int d) { return d >= -24 && d <= 48; }
static void piece_transpose(FlUi *u, int d)
{
    FlPiece *P = pc(u);
    int i, k;
    for (i = 0; i < FL_STEPS; i++) {
        const FlStep *s = &P->step[i];
        if (!deg_ok(s->deg + d)) { say(u, "AS FAR AS IT GOES"); return; }
        if (ln(u)->kind == FK_CHORD) continue;   /* (a Chord line's chord[]: its quality, not notes) */
        for (k = 0; k < FL_CHORD; k++) if (s->chord[k] != FL_NO_NOTE && !deg_ok(s->chord[k] + d)) { say(u, "AS FAR AS IT GOES"); return; }
    }
    for (i = 0; i < FL_STEPS; i++) {
        FlStep *s = &P->step[i];
        s->deg = (int8_t)(s->deg + d);
        if (ln(u)->kind != FK_CHORD) for (k = 0; k < FL_CHORD; k++) if (s->chord[k] != FL_NO_NOTE) s->chord[k] = (int8_t)(s->chord[k] + d);
    }
    fl_ui_publish(u);
    if (stopped(u)) preview(u, u->cursor, -1);
    say(u, "PIECE %c %s", 'A' + u->piece[u->line], d < 0 ? "DOWN A DEGREE" : "UP A DEGREE");
}

/* SHIFT + trio 2's first two: the piece's steps a step earlier, later (round its length); the cursor goes with its step */
static void piece_rotate(FlUi *u, int d)
{
    FlPiece *P = pc(u);
    const int len = P->len;
    FlStep t[FL_STEPS];
    int i;
    if (len < 2) return;
    for (i = 0; i < len; i++) t[(int)fl_mod64(i + d, len)] = P->step[i];
    memcpy(P->step, t, sizeof t[0] * (size_t)len);
    if (u->cursor < len) u->cursor = (int)fl_mod64(u->cursor + d, len);
    fl_ui_publish(u);
    say(u, "PIECE %c %s A STEP", 'A' + u->piece[u->line], d < 0 ? "EARLIER" : "LATER");
}

/* a Pad's note key let go: the step's own note, tapped (nothing edited while held), makes it a rest */
static void step_release(FlUi *u, int id)
{
    if (id == 16 + BK_T2A) { u->goto_held = 0; return; }
    if (id == u->adv_id) {   /* ADVANCE: on past the note just entered */
        u->adv_id = -1;
        if (ln(u)->kind != FK_BEAT) cursor_move(u, clampi(pc(u)->step[u->cursor].len, 1, FL_STEPS));
        return;
    }
    if (id != u->pend_off) return;
    u->pend_off = -1;
    if (u->edited || ln(u)->kind == FK_BEAT) return;
    pc(u)->step[u->pend_step].on = 0;
    fl_ui_publish(u);
}

static void key_step(FlUi *u, int id)
{
    FlLine *l = ln(u);
    FlPiece *P = pc(u);
    const int b = id - 16;
    if (l->kind == FK_BEAT) {
        int *lane = &u->lane[u->line];
        if (id < 16) {
            if (id < P->len) {
                P->lane[*lane] ^= (uint16_t)(1u << id); u->cursor = id; fl_ui_publish(u);
                if (stopped(u) && (P->lane[*lane] >> id & 1u)) preview(u, id, *lane);   /* (playing: the next pass says it) */
            }
            return;
        }
        if (b <= BK_T1C) piece_keys(u, b);
        else if (u->shift && b == BK_P2A) generate(u);
        else if (u->shift && b == BK_P2B) { *lane = 7; if (stopped(u)) preview(u, -1, *lane); say(u, "LANE RIM"); }   /* RIM */
        else if (u->shift && b == BK_T2C) { P->lane[*lane] = 0; fl_ui_publish(u); say(u, "LANE %s CLEARED", LANE_NAME[*lane & 7]); }
        else if (b >= BK_P1A && b <= BK_P2B) { *lane = b - BK_P1A; if (stopped(u)) preview(u, -1, *lane); say(u, "LANE %s", LANE_NAME[*lane & 7]); }
        return;
    }
    if (id < 16 && u->goto_held) {   /* GO TO held: the white keys are the steps */
        if (id < P->len) { u->cursor = id; say(u, "STEP %d.%d", BEAT_OF(u, id)); }
        return;
    }
    if (id < 16 && l->kind == FK_CHORD) { chord_key(u, id); return; }
    if (id < 16) {   /* the selected step's note (SHIFT: a chord's) */
        FlStep *s = &P->step[u->cursor];
        if (u->shift) chord_toggle(u, s, id);
        else if (u->auto_next) { s->on = 1; s->deg = (int8_t)id; u->adv_id = id; }   /* (on when let go: the knobs still edit it while held) */
        else if (s->on && s->deg == id) { u->pend_off = id; u->pend_step = u->cursor; preview(u, u->cursor, -1); return; }   /* (a rest when let go, if only tapped) */
        else { s->on = 1; s->deg = (int8_t)id; }
        fl_ui_publish(u);
        preview(u, u->cursor, -1);   /* (a note on or changed: heard at once; off: nothing) */
        return;
    }
    if (u->shift && b == BK_P2A) { generate(u); return; }
    if (u->shift && (b == BK_P1A || b == BK_P1B)) { piece_transpose(u, b == BK_P1A ? -1 : 1); return; }
    if (u->shift && (b == BK_T2A || b == BK_T2B)) { piece_rotate(u, b == BK_T2A ? -1 : 1); return; }
    switch (b) {
    case BK_T1A: case BK_T1B: case BK_T1C: piece_keys(u, b); break;
    case BK_P1A: cursor_move(u, -1); break;
    case BK_P1B: cursor_move(u, 1); break;
    case BK_T2A: u->goto_held = 1; break;   /* (held: the white keys are the steps) */
    case BK_T2B: u->auto_next ^= 1; say(u, u->auto_next ? "ADVANCE ON: NOTES MOVE ON" : "ADVANCE OFF"); break;
    case BK_P2A:   /* REST: the step empty, and on */
        P->step[u->cursor].on = 0; fl_ui_publish(u);
        say(u, "STEP %d.%d: REST", BEAT_OF(u, u->cursor));
        cursor_move(u, 1);
        break;
    case BK_P2B: step_tie(u); break;
    case BK_T2C: {
        FlStep *s = &P->step[u->cursor];
        if (u->shift) { memset(s->lk, FL_LOCK_NONE, sizeof s->lk); say(u, "STEP %d: LOCKS CLEARED", u->cursor + 1); }   /* its locks */
        else { const int8_t deg = s->deg; step_clear(s); s->deg = deg; say(u, "STEP %d: RESET", u->cursor + 1); }
        fl_ui_publish(u);
        break; }
    default: break;
    }
}

static void scene_recall(FlUi *u, int k)
{
    const FlScene *sc = &u->proj.scene[k];
    int i;
    if (!sc->used) { say(u, "SCENE %d EMPTY: SHIFT+WHITE %d STORES", k + 1, k + 9); return; }
    for (i = 0; i < FL_LINES; i++) { u->proj.line[i].mute = (uint8_t)(sc->mute >> i & 1u); u->proj.hold[i] = sc->hold[i]; }
    u->scene = k;
    say(u, "SCENE %d AT THE NEXT BAR", k + 1);
    fl_ui_publish(u);   /* (at the next bar) */
}

static void scene_store(FlUi *u, int k)
{
    FlScene *sc = &u->proj.scene[k];
    int i;
    sc->used = 1; sc->mute = 0;
    for (i = 0; i < FL_LINES; i++) { sc->mute |= (uint8_t)((u->proj.line[i].mute ? 1u : 0u) << i); sc->hold[i] = u->proj.hold[i]; }
    u->scene = k;
    say(u, "SCENE %d STORED (MUTES+HOLDS)", k + 1);
}

static void key_arrange(FlUi *u, int id)
{
    FlLine *l = ln(u);
    int i;
    if (id < 16 && u->shift) { if (id < 8) scene_recall(u, id); else scene_store(u, id - 8); return; }
    if (id < 8) {   /* a piece, at the cursor (the end: appended); the cursor moves on */
        if (u->arr >= l->nchain && l->nchain < FL_CHAIN) l->nchain++;
        if (u->arr < l->nchain) l->chain[u->arr] = (uint8_t)id;
        u->piece[u->line] = id;
        say(u, "CHAIN ENTRY %d: %c", u->arr + 1, 'A' + id);
        if (u->arr < FL_CHAIN - 1) u->arr++;
        fl_ui_publish(u);
        return;
    }
    if (id < 16) {   /* a line; another line's key held: that line copied onto this one */
        int src;
        for (src = 8; src < 16; src++) if (src != id && (u->held >> src & 1u)) break;
        if (src < 16) {
            u->proj.line[id - 8] = u->proj.line[src - 8];
            u->piece[id - 8] = u->piece[src - 8]; u->lane[id - 8] = u->lane[src - 8];
            kinds_follow(u);
            fl_ui_publish(u);
            snprintf(u->toast, sizeof u->toast, "LINE %d COPIED TO %d", src - 7, id - 7);
            toast_show(u);
            return;
        }
        line_select(u, id - 8);
        return;
    }
    switch (id - 16) {
    case BK_T1A: case BK_T1B: {   /* the cursor: the entries and the empty slot after them, round the ends */
        const int n = l->nchain < FL_CHAIN ? l->nchain + 1 : FL_CHAIN;
        u->arr = wrapn(u->arr + (id - 16 == BK_T1A ? -1 : 1), n);
        break; }
    case BK_T1C:   /* the entry at the cursor out (one always stays) */
        if (u->arr < l->nchain && l->nchain > 1) {
            for (i = u->arr; i < l->nchain - 1; i++) l->chain[i] = l->chain[i + 1];
            l->nchain--;
            fl_ui_publish(u);
            say(u, "CHAIN: ENTRY %d REMOVED", u->arr + 1);
        } else say(u, l->nchain <= 1 ? "A CHAIN KEEPS ONE ENTRY" : "NO ENTRY HERE");
        break;
    case BK_P1A:   /* the entry at the cursor repeated after it */
        if (u->arr < l->nchain && l->nchain < FL_CHAIN) {
            for (i = l->nchain; i > u->arr; i--) l->chain[i] = l->chain[i - 1];
            l->nchain++; u->arr++;
            fl_ui_publish(u);
            say(u, "CHAIN: %c REPEATED", 'A' + l->chain[u->arr]);
        }
        break;
    case BK_P1B: l->chain[0] = (uint8_t)u->piece[u->line]; l->nchain = 1; u->arr = 1; fl_ui_publish(u); say(u, "CHAIN: JUST %c", 'A' + u->piece[u->line]); break;
    case BK_T2A: l->mute = !l->mute; fl_ui_publish(u); say(u, "LINE %d %s", u->line + 1, l->mute ? "MUTED" : "HEARD"); break;
    case BK_T2B: case BK_T2C: {
        l->inst = (uint8_t)wrapn(l->inst + (id - 16 == BK_T2B ? -1 : 1), FL_INSTR);
        kinds_follow(u); sound_toast(u); fl_ui_publish(u);
        break; }
    case BK_P2A: {   /* the line holds the piece in hand (looped), or plays its chain again */
        uint8_t *h = &u->proj.hold[u->line];
        *h = *h == FL_HOLD_NONE ? (uint8_t)u->piece[u->line] : FL_HOLD_NONE;
        fl_ui_publish(u);
        if (*h != FL_HOLD_NONE) say(u, "LINE %d HOLDS %c", u->line + 1, 'A' + *h); else say(u, "LINE %d: ITS CHAIN", u->line + 1);
        break; }
    case BK_P2B: memset(u->proj.hold, FL_HOLD_NONE, sizeof u->proj.hold); fl_ui_publish(u); say(u, "EVERY LINE: ITS CHAIN"); break;
    default: break;
    }
}

/* ---- SONG: scenes in order, each for some bars ---- */

static const uint8_t SONG_BARS[8] = {1, 2, 3, 4, 6, 8, 12, 16};   /* white 9..16 */

/* the song starts (or goes to entry e) at the next bar: where its first bar falls, so entry e begins there */
static void song_go(FlUi *u, int e)
{
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    const long next = pos < 0 ? 0 : (long)fl_floor(pos) + 1;
    long start = next - fl_song_entry_start(&u->proj, e);
    const long tot = fl_song_total(&u->proj);
    if (pos < 0 && e == 0) start = 0;
    else if (tot > 0) while (start < 0) start += tot;   /* (the same place, a turn of the song on) */
    u->proj.song_start = (uint32_t)start;
}

static void key_song(FlUi *u, int id)
{
    FlProject *p = &u->proj;
    int i, *c = &u->song_cur;
    if (id < 16 && u->shift) { if (id < 8) scene_recall(u, id); else scene_store(u, id - 8); return; }
    if (id < 8) {   /* scene n at the cursor (the end: appended, as long as the one before); the cursor moves on */
        if (*c >= p->nsong && p->nsong < FL_SONG) {
            p->song[p->nsong].bars = p->nsong ? p->song[p->nsong - 1].bars : 4;
            p->nsong++;
        }
        if (*c < p->nsong) { p->song[*c].scene = (uint8_t)id; say(u, "ENTRY %d: SCENE %d", *c + 1, id + 1); }
        if (*c < FL_SONG - 1) (*c)++;
        if (p->song_on) fl_ui_publish(u);
        return;
    }
    if (id < 16) {   /* the bars of the entry at the cursor (at the end: the last one, just put there) */
        const int at = *c < p->nsong ? *c : p->nsong - 1;
        if (at >= 0) { p->song[at].bars = SONG_BARS[id - 8]; if (p->song_on) fl_ui_publish(u); say(u, "ENTRY %d: %d BARS", at + 1, p->song[at].bars); }
        else say(u, "NO ENTRY YET: WHITE 1-8 ADDS ONE");
        return;
    }
    switch (id - 16) {
    case BK_T1A: case BK_T1B: {
        const int n = p->nsong < FL_SONG ? p->nsong + 1 : FL_SONG;
        *c = wrapn(*c + (id - 16 == BK_T1A ? -1 : 1), n);
        break; }
    case BK_T1C:   /* the entry at the cursor out */
        if (*c < p->nsong) {
            for (i = *c; i < p->nsong - 1; i++) p->song[i] = p->song[i + 1];
            p->nsong--;
            if (p->song_on) fl_ui_publish(u);
            say(u, "ENTRY %d REMOVED", *c + 1);
        }
        break;
    case BK_P1A:   /* the entry at the cursor again, after it */
        if (*c < p->nsong && p->nsong < FL_SONG) {
            for (i = p->nsong; i > *c; i--) p->song[i] = p->song[i - 1];
            p->nsong++; (*c)++;
            if (p->song_on) fl_ui_publish(u);
            say(u, "ENTRY %d REPEATED", *c);
        }
        break;
    case BK_P1B: p->nsong = 0; *c = 0; if (p->song_on) fl_ui_publish(u); say(u, "SONG CLEARED"); break;
    case BK_T2A:   /* the song on (from its top: now, or at the next bar while playing) or off */
        p->song_on = !p->song_on;
        if (p->song_on) song_go(u, 0);
        fl_ui_publish(u);
        snprintf(u->toast, sizeof u->toast, p->song_on ? "SONG ON" : "SONG OFF: THE CHAINS AND HOLDS");
        toast_show(u);
        break;
    case BK_T2B:   /* to the entry at the cursor, at the next bar (the song on) */
        if (*c < p->nsong) {
            p->song_on = 1;
            song_go(u, *c);
            fl_ui_publish(u);
            snprintf(u->toast, sizeof u->toast, "SONG FROM ENTRY %d", *c + 1);
            toast_show(u);
        }
        break;
    default: break;
    }
}

static void perf_update(FlUi *u)
{
    uint16_t on = u->perf_latch;
    int k;
    for (k = 0; k < FL_PERF_N; k++) if (u->held >> (16 + k) & 1u) on ^= (uint16_t)(1u << k);   /* (held: a latched one off while held) */
    if (on != u->proj.perf) { u->proj.perf = on; publish_now(u); }
}

static void key_perform(FlUi *u, int id, int down)
{
    if (id >= 16 && id - 16 < FL_PERF_N) {
        if (down && u->shift) {
            u->perf_latch ^= (uint16_t)(1u << (id - 16)); u->held &= ~(1u << id);   /* (a latch: not held as well) */
            if (!(u->perf_latch >> (id - 16) & 1u) && u->proj.perf_every[id - 16]) { u->proj.perf_every[id - 16] = 0; publish_now(u); }
        }
        perf_update(u);
        return;
    }
    if (!down) return;
    if (id < 8 && (u->held >> 16 & ((1u << FL_PERF_N) - 1u))) {   /* a transform held + white n: latched, on the first of every n cycles */
        int k;
        for (k = 0; k < FL_PERF_N; k++) {
            if (!(u->held >> (16 + k) & 1u)) continue;
            u->proj.perf_every[k] = (uint8_t)(id + 1);
            u->perf_latch |= (uint16_t)(1u << k);
            u->held &= ~(1u << (16 + k));
            snprintf(u->toast, sizeof u->toast, id ? "%s: 1ST OF EVERY %d" : "%s: EVERY CYCLE", fl_perf_name(k), id + 1);
        }
        toast_show(u);
        perf_update(u);
        publish_now(u);
        return;
    }
    if (id < 8) { u->proj.perf_lines ^= (uint8_t)(1u << id); publish_now(u); }
    else if (id < 16) { FlLine *l = &u->proj.line[id - 8]; l->mute = !l->mute; publish_now(u); }
}

/* ---- where the sound is ---- */

/* the chain entry playing on line li, the step within its piece, the piece; -1 when stopped */
/* what line li plays at pos: its chain and the cycle in it (a song: the entry's, as arrange counts it); 0 nothing */
static int line_now(const FlUi *u, int li, double pos, const uint8_t **chain, long *c)
{
    *c = (long)fl_floor(pos);
    if (fl_song_active(&u->proj)) {
        const int e = fl_song_at(&u->proj, *c, c);
        return e < 0 ? 0 : fl_song_line(&u->proj, e, li, chain);
    }
    return fl_line_chain(&u->proj, li, chain);
}

/* the chain entry playing (FL_CHAIN: a piece a song's scene holds, not one of the chain's), its piece and step; -1 none */
static int playing_entry(const FlUi *u, int li, double pos, int *step, int *piece)
{
    const uint8_t *chain;
    long c;
    int n, e, k;
    if (pos < 0) return -1;
    n = line_now(u, li, pos, &chain, &c);
    if (!n) return -1;
    e = (int)(((c % n) + n) % n);
    k = chain[e] % FL_PIECES;
    if (piece) *piece = k;
    if (step) *step = (int)fl_floor((pos - fl_floor(pos)) * u->proj.line[li].piece[k].len);
    return chain == u->proj.line[li].chain ? e : FL_CHAIN;
}

static int live_note(FlUi *u, int id, int *drum)
{
    const FlLine *l = ln(u);
    *drum = l->kind == FK_BEAT;
    if (*drum) return id < FL_LANES ? id : -1;
    {
        const FlOut o = {0, 0, l->inst, (uint8_t)l->scale, (uint8_t)l->key, (uint8_t)l->oct};
        const FVal v = {(int16_t)(id + u->keys_oct), FV_DEGREE, 100, 0};
        return fl_out_note(&o, v);
    }
}

/* KEYS: a white key into the piece playing, at the nearest step (keys struck together: one step, a chord) */
static void rec_note(FlUi *u, int id)
{
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    FlLine *l = ln(u);
    int k, step;
    FlPiece *P;
    if (playing_entry(u, u->line, pos, NULL, &k) < 0) return;
    P = &l->piece[k];
    step = (int)fl_floor((pos - fl_floor(pos)) * P->len + 0.5) % P->len;
    u->piece[u->line] = k;
    u->live[id].step = (int8_t)step; u->live[id].piece = (int8_t)k; u->live[id].at = (float)pos;
    if (l->kind == FK_BEAT) { if (id < FL_LANES) P->lane[id] |= (uint16_t)(1u << step); }
    else if (l->kind == FK_CHORD) {   /* the chord played, at the step */
        FlStep *s = &P->step[step];
        step_clear(s); s->on = 1; s->deg = (int8_t)(id % 8 + u->keys_oct);
        s->chord[0] = (int8_t)(id < 8 ? FL_CQ_AUTO : FL_CQ_AUTO7);
    } else {
        FlStep *s = &P->step[step];
        const int deg = id + u->keys_oct;
        if (s->on && u->rec_step == step && u->now_ms - u->rec_ms < CHORD_MS) chord_toggle(u, s, deg);
        else { step_clear(s); s->on = 1; s->deg = (int8_t)deg; }
        u->rec_step = step; u->rec_ms = u->now_ms;
    }
    u->cursor = step;
    fl_ui_publish(u);
}

/* KEYS: a recorded note let go: its length, in steps (1..4) */
static void rec_release(FlUi *u, int id)
{
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    FlLine *l = ln(u);
    FlPiece *P;
    FlStep *s;
    int steps;
    if (l->kind == FK_BEAT || u->live[id].step < 0 || pos < 0) return;
    P = &l->piece[u->live[id].piece % FL_PIECES];
    s = &P->step[u->live[id].step % FL_STEPS];
    steps = (int)fl_floor((pos - u->live[id].at) * P->len + 0.5);
    if (s->on && steps > 1) { s->len = (uint8_t)clampi(steps, 1, FL_STEPS); fl_ui_publish(u); }
}

/* KEYS on a Chord line: a white key's chord (1-7 the scale's on I..VII, 9-15 sevenths), its voicing's notes; returns how many */
static int live_chord(FlUi *u, int id, int *chord, int *notes)
{
    const FlLine *l = ln(u);
    FlStep st;
    int mode, anchor, f;
    if (id == 7 || id == 15) return 0;
    memset(&st, 0, sizeof st);
    st.on = 1; st.deg = (int8_t)(id % 8 + u->keys_oct); st.chord[0] = (int8_t)(id < 8 ? FL_CQ_AUTO : FL_CQ_AUTO7); st.chord[1] = FL_NO_NOTE;
    *chord = fl_step_chord(l, &st);
    fl_line_voice(l, &mode, &anchor, &f);
    return fl_chord_notes(*chord, anchor, mode, notes);
}

static void live_off(FlUi *u, int id)
{
    if (u->live[id].note < 0) return;
    if (u->sched && u->live[id].chord >= 0) {   /* (a chord: its notes again, as voiced) */
        int notes[8], mode, anchor, f, n, k;
        fl_line_voice(ln(u), &mode, &anchor, &f);
        n = fl_chord_notes(u->live[id].chord, anchor, mode, notes);
        for (k = 0; k < n; k++) fl_sched_live(u->sched, u->lock, u->live[id].inst, notes[k], 0, 0, 0);
    } else if (u->sched && !u->live[id].drum) fl_sched_live(u->sched, u->lock, u->live[id].inst, u->live[id].note, 0, 0, 0);
    u->live[id].note = -1; u->live[id].chord = -1;
}

static void key_keys(FlUi *u, int id, int down)
{
    if (id < 16 && ln(u)->kind == FK_CHORD) {   /* a chord a key */
        if (down) {
            int notes[8], chord, n = live_chord(u, id, &chord, notes), k;
            if (n <= 0) return;
            live_off(u, id);
            u->live[id].inst = (int8_t)ln(u)->inst; u->live[id].note = (int8_t)notes[0]; u->live[id].drum = 0;
            u->live[id].chord = (int16_t)chord; u->live[id].step = -1;
            for (k = 0; u->sched && k < n; k++) fl_sched_live(u->sched, u->lock, ln(u)->inst, notes[k], 100, 1, 0);
            if (u->rec && u->sched && u->sched->running) rec_note(u, id);
        } else if (u->live[id].note >= 0) {
            if (u->rec) rec_release(u, id);
            live_off(u, id);
        }
        return;
    }
    if (id < 16) {
        if (down) {
            int drum, note = live_note(u, id, &drum);
            if (note < 0) return;
            live_off(u, id);
            u->live[id].inst = (int8_t)ln(u)->inst; u->live[id].note = (int8_t)note; u->live[id].drum = (int8_t)drum;
            u->live[id].step = -1;
            if (u->sched) fl_sched_live(u->sched, u->lock, ln(u)->inst, note, 100, 1, drum);
            if (u->rec && u->sched && u->sched->running) rec_note(u, id);
        } else if (u->live[id].note >= 0) {
            if (u->rec) rec_release(u, id);
            live_off(u, id);
        }
        return;
    }
    if (!down) return;
    switch (id - 16) {
    case BK_T1A: case BK_T1B: if (!u->shift) piece_keys(u, id - 16); break;
    case BK_T1C: u->rec = !u->rec; say(u, u->rec ? "REC ON: KEYS WRITE WHILE PLAYING" : "REC OFF"); break;
    case BK_P1A: u->keys_oct = clampi(u->keys_oct - 7, -21, 21); say(u, "KEYS FROM DEGREE %d", u->keys_oct); break;
    case BK_P1B: u->keys_oct = clampi(u->keys_oct + 7, -21, 21); say(u, "KEYS FROM DEGREE %d", u->keys_oct); break;
    case BK_T2C: if (u->shift) { fl_piece_init(pc(u)); fl_ui_publish(u); say(u, "PIECE %c CLEARED", 'A' + u->piece[u->line]); } break;
    default: break;
    }
}

static void view_set(FlUi *u, int v)
{
    int i;
    for (i = 0; i < 16; i++) live_off(u, i);   /* (the keys sounding let go) */
    if (u->view == FL_VIEW_PERFORM && v != FL_VIEW_PERFORM && (u->proj.perf || u->perf_latch)) {
        u->proj.perf = u->perf_latch = 0;
        memset(u->proj.perf_every, 0, sizeof u->proj.perf_every);
        publish_now(u);
    }
    u->view = v;
}

/* tap tempo: the taps' average gap, from the second on (a pause of 2 s starts again) */
static void tap(FlUi *u)
{
    const uint32_t now = u->now_ms;
    int i;
    if (u->ntap && now - u->tap_ms[u->ntap - 1] > 2000u) u->ntap = 0;
    if (u->ntap == 5) { memmove(u->tap_ms, u->tap_ms + 1, 4 * sizeof *u->tap_ms); u->ntap = 4; }
    u->tap_ms[u->ntap++] = now;
    if (u->ntap < 2) { snprintf(u->toast, sizeof u->toast, "TAP"); toast_show(u); return; }
    {
        const uint32_t gap = (u->tap_ms[u->ntap - 1] - u->tap_ms[0]) / (uint32_t)(u->ntap - 1);
        if (!gap) return;
        i = clampi((int)((60000u + gap / 2) / gap), 40, 300);
    }
    u->proj.bpm = (uint16_t)i;
    if (u->sched) u->sched->bpm = u->proj.bpm;
    u->app->bpm = u->proj.bpm;
    snprintf(u->toast, sizeof u->toast, "TAP  %d BPM", i);
    toast_show(u);
}

int fl_ui_action(FlUi *u, const KAction *e)
{
    if (u->in_save) {   /* Fune's SAVE overlay: everything is its, until it closes */
        if (u->app->save_open) return 0;
        u->in_save = 0; u->active = 1;
        if (e->type == K_ACT_HOME_UP) return 1;   /* (the HOME that closed it) */
    }
    if (!u->active) {
        if (e->type == K_ACT_HOME_DOWN || (e->type == K_ACT_PAGE_GROUP_DOWN && e->a == K_GROUP_PATTERN)) {
            u->active = 1; u->swallow_home_up = e->type == K_ACT_HOME_DOWN;
            if (kinds_follow(u)) fl_ui_publish(u);   /* (an instrument changed on Fune's pages) */
            return 1;
        }
        if (e->type == K_ACT_PAGE_GROUP_UP && e->a == K_GROUP_PATTERN) return 1;
        if (e->type == K_ACT_HOME_UP && u->swallow_home_up) { u->swallow_home_up = 0; return 1; }
        return 0;
    }
    switch (e->type) {
    case K_ACT_KEY: {
        const int id = e->a, down = e->b != 0;
        if (id < 0 || id > 26) return 1;
        if (u->home_held && down) { tap(u); u->tap_keys |= 1u << id; u->help_off = 1; return 1; }   /* HOME + any key: tap tempo */
        if (!down && (u->tap_keys >> id & 1u)) { u->tap_keys &= ~(1u << id); return 1; }
        if (id == 16 + BK_SHIFT) { u->shift = down; if (down) { u->shift_ms = u->now_ms; u->help_off = 0; } return 1; }
        if (down) { u->held |= 1u << id; u->keys_down++; }
        else { u->held &= ~(1u << id); if (u->keys_down > 0) u->keys_down--; }
        switch (u->view) {
        case FL_VIEW_ARRANGE: if (down) key_arrange(u, id); break;
        case FL_VIEW_SONG: if (down) key_song(u, id); break;
        case FL_VIEW_PERFORM: key_perform(u, id, down); break;
        case FL_VIEW_KEYS: key_keys(u, id, down); break;
        default: if (down) key_step(u, id); else step_release(u, id); break;
        }
        if (!u->keys_down) { u->step_page = 0; u->edited = 0; u->pend_off = -1; u->goto_held = 0; u->adv_id = -1; }
        return 1;
    }
    case K_ACT_KNOB_TURN: case K_ACT_PARAM_DELTA: {
        const int d = clampi(e->b, -8, 8);   /* (detents, or a delta) */
        u->help_off = 1;   /* (a knob turned with SHIFT or HOME held: its cards, not the key map) */
        FlXf *x = focused_xf(u);
        FlLine *l = ln(u);
        if (!d) return 1;
        if (u->home_held && e->a == 0) {
            u->proj.bpm = (uint16_t)clampi(u->proj.bpm + d, 40, 300);
            if (u->sched) u->sched->bpm = u->proj.bpm;
            u->app->bpm = u->proj.bpm;
            return 1;
        }
        if (u->view == FL_VIEW_SONG) {   /* K1: the bars of the entry at the cursor */
            FlProject *p = &u->proj;
            const int at = u->song_cur < p->nsong ? u->song_cur : p->nsong - 1;
            if (e->a == 0 && at >= 0) {
                p->song[at].bars = (uint8_t)clampi(p->song[at].bars + d, 1, 64);
                if (p->song_on) fl_ui_publish(u);
            }
            return 1;
        }
        if (u->view == FL_VIEW_STEP) {
            if (u->keys_down > 0) u->edited = 1;   /* (a held note key: not a tap) */
            if (u->shift) { lock_turn(u, &pc(u)->step[u->cursor], e->a, d); return 1; }   /* the selected step's locks */
            if (u->keys_down > 0 && u->step_page == 1) {   /* the held step's (a Beat's: each held one's) velocity and nudge */
                int i;
                if (l->kind != FK_BEAT) step_ex_turn(u, &pc(u)->step[u->cursor], e->a, d);
                else for (i = 0; i < 16; i++) if (u->held >> i & 1u) step_ex_turn(u, &pc(u)->step[i], e->a, d);
                return 1;
            }
            if (u->keys_down > 0 && l->kind == FK_BEAT) {   /* a Beat's step held: its locks */
                int i;
                for (i = 0; i < 16; i++) if (u->held >> i & 1u) lock_turn(u, &pc(u)->step[i], e->a, d);
                return 1;
            }
            if (u->keys_down > 0) { step_knob(u, e->a, d); return 1; }
        }
        if (u->node == 0) { fl_src_param_delta(l, pc(u), e->a, d); fl_ui_publish(u); }
        else if (x) { fl_xf_param_delta(x, e->a, d); fl_ui_publish(u); }
        return 1;
    }
    case K_ACT_SELECT_DELTA:
        if (u->view == FL_VIEW_STEP && u->keys_down > 0) { if (e->a) { u->step_page ^= 1; u->edited = 1; } return 1; }   /* a step held: its other page */
        focus_move(u, e->a); return 1;
    case K_ACT_TYPE_DELTA: kind_turn(u, e->a); return 1;
    case K_ACT_PLAY:
        if (u->sched) u->sched->playing = !u->sched->playing;
        return 1;
    case K_ACT_SAVE:   /* Fune's SAVE overlay over Flow: the song slots (the sounds, and Flow's patterns beside them) */
        if (!u->store) { say(u, "NOWHERE TO SAVE"); return 1; }
        u->in_save = 1; u->active = 0;
        return 0;
    case K_ACT_REC: view_set(u, u->view == FL_VIEW_KEYS ? FL_VIEW_STEP : FL_VIEW_KEYS); return 1;
    case K_ACT_OCTAVE_DELTA:
        if (ln(u)->kind == FK_PAD && e->a) {   /* the line's octave (shown in the grid's header) */
            FlLine *l = ln(u);
            l->oct = (int8_t)clampi(l->oct + (e->a > 0 ? 1 : -1), 0, 7);
            fl_ui_publish(u);
            say(u, "OCTAVE %d", l->oct);
        }
        return 1;
    case K_ACT_HOME_DOWN: u->home_held = 1; u->home_ms = u->now_ms; u->help_off = 0; return 1;
    case K_ACT_HOME_UP: u->home_held = 0; return 1;
    case K_ACT_PAGE_GROUP_DOWN:
        if (e->a == K_GROUP_PATTERN) {   /* SEQ: STEP, ARRANGE, SONG in turn; SHIFT + SEQ: PERFORM */
            if (u->shift) view_set(u, u->view == FL_VIEW_PERFORM ? FL_VIEW_STEP : FL_VIEW_PERFORM);
            else view_set(u, u->view == FL_VIEW_STEP ? FL_VIEW_ARRANGE : u->view == FL_VIEW_ARRANGE ? FL_VIEW_SONG : FL_VIEW_STEP);
            return 1;
        }
        view_set(u, u->view == FL_VIEW_KEYS ? FL_VIEW_STEP : u->view);
        u->active = 0;   /* a sound page: Fune's, for the line's instrument */
        u->app->track = ln(u)->inst < K_TRACKS ? ln(u)->inst : 0;
        return 0;
    case K_ACT_PAGE_GROUP_UP: return e->a != K_GROUP_PATTERN ? 0 : 1;
    case K_ACT_MASTER_DELTA: return 0;
    case K_ACT_SOUND_DELTA:   /* PRESETS: the instrument's sound (Fune's list: every engine's presets, then the user's, round the end) */
        if (!e->a || ln(u)->inst >= K_TRACKS) return 1;
        u->app->track = ln(u)->inst;
        {
            const int drum = engine_drum(u, ln(u)->inst);
            int n;
            if (k_save_preset_step(u->app, e->a) < 0) {
                if (u->app->preset_dirty[ln(u)->inst]) {   /* (edited on Fune's pages: once more lets it go) */
                    snprintf(u->toast, sizeof u->toast, "SOUND EDITED: AGAIN TO LEAVE");
                    u->toast_ms = u->now_ms ? u->now_ms : 1;
                }
                return 1;
            }
            for (n = 0; n < 255 && engine_drum(u, ln(u)->inst) != drum; n++)   /* the kits for a kit, the synths' sounds for a synth */
                if (k_save_preset_step(u->app, e->a) < 0) break;
        }
        kinds_follow(u);   /* (a drum kit's preset makes a Beat of each line on it) */
        sound_toast(u);
        fl_ui_publish(u);
        return 1;
    default: return 1;
    }
}

/* ---- the key map: SHIFT held alone a moment (HOME: the buttons) ---- */

#define HELP_MS 450u
typedef struct { const char *k[10], *s[10], *foot[4]; } Help;   /* the black keys left to right (not SHIFT), with SHIFT, then the rest */
static const Help HELP_PAD = {
    {"PIECE <", "PIECE >", "COPY>NEXT", "STEP <", "STEP >", "GO TO", "ADVANCE", "RESET", "REST", "TIE"},
    {"COPY", "PASTE", "CLEAR", "TRANSP -", "TRANSP +", "ROTATE <", "ROTATE >", "UNLOCK", "MAKE UP", ""},
    {"WHITE: THE STEP'S NOTE. SHIFT: CHORD", "HOLD GO TO + WHITE: JUMP TO THAT STEP", "HOLD A KEY: KNOBS EDIT IT", "HOLD KEY+SELECT: VELOCITY NUDGE ARP"}};
static const Help HELP_CHORD = {
    {"PIECE <", "PIECE >", "COPY>NEXT", "STEP <", "STEP >", "GO TO", "ADVANCE", "RESET", "REST", "TIE"},
    {"COPY", "PASTE", "CLEAR", "ROOT -", "ROOT +", "ROTATE <", "ROTATE >", "UNLOCK", "MAKE UP", ""},
    {"WHITE 1-7: CHORD ON I-VII. 9-15: 7THS", "WHITE 8: ROOT FLAT. 16: ROOT SHARP", "SHIFT+WHITE: ITS KIND (MAJ MIN 7 ..)", "+ VOICE: MODE ANCHOR. A PAD: FOLLOW"}};
static const Help HELP_BEAT = {
    {"PIECE <", "PIECE >", "COPY>NEXT", "BD", "SD", "CH", "OH", "CP", "LT", "HT"},
    {"COPY", "PASTE", "CLEAR", "", "", "", "", "CLR LANE", "MAKE UP", "RIM"},
    {"PAIRS + TRIO 2: LANE. WHITE: ITS STEPS", "HOLD A STEP: KNOBS LOCK IT", "HOLD A STEP + SELECT: VELOCITY/NUDGE", ""}};
static const Help HELP_ARRANGE = {
    {"ENTRY <", "ENTRY >", "DELETE", "REPEAT", "JUST THIS", "MUTE", "INSTR <", "INSTR >", "HOLD", "ALL CHAIN"},
    {"", "", "", "", "", "", "", "", "", ""},
    {"WHITE 1-8: PIECE INTO THE CHAIN", "WHITE 9-16: PICK THE LINE", "HOLD A LINE + ANOTHER: COPY IT THERE", "SHIFT+WHITE: SCENE 1-8. 9-16: STORE"}};
static const Help HELP_SONG = {
    {"ENTRY <", "ENTRY >", "DELETE", "REPEAT", "CLEAR", "SONG ON", "GO HERE", "", "", ""},
    {"", "", "", "", "", "", "", "", "", ""},
    {"WHITE 1-8: SCENE INTO THE SONG", "WHITE 9-16: BARS 1 2 3 4 6 8 12 16", "K1: ANY BARS 1-64", "SHIFT+WHITE: SCENE 1-8. 9-16: STORE"}};
static const Help HELP_PERFORM = {
    {"FAST", "HALF", "REV", "PLY 2", "PLY 4", "THIN", "ECHO", "NUDGE", "ITER", "SWING"},
    {"LATCH", "LATCH", "LATCH", "LATCH", "LATCH", "LATCH", "LATCH", "LATCH", "LATCH", "LATCH"},
    {"HELD: ON. WHITE 1-8: LINES IT ACTS ON", "WHITE 9-16: MUTE LINES 1-8", "HOLD A KEY + WHITE N: 1ST OF EVERY N", ""}};
static const Help HELP_KEYS = {
    {"PIECE <", "PIECE >", "REC", "LOWER", "HIGHER", "", "", "", "", ""},
    {"", "", "", "", "", "", "", "CLEAR", "", ""},
    {"WHITE: PLAY THE LINE'S SOUND", "REC + PLAYING: KEYS WRITE INTO", "THE PIECE PLAYING AT THE NEAREST STEP", ""}};

static const Help *help_for(const FlUi *u)
{
    switch (u->view) {
    case FL_VIEW_ARRANGE: return &HELP_ARRANGE;
    case FL_VIEW_SONG: return &HELP_SONG;
    case FL_VIEW_PERFORM: return &HELP_PERFORM;
    case FL_VIEW_KEYS: return &HELP_KEYS;
    default: return ln((FlUi *)u)->kind == FK_BEAT ? &HELP_BEAT : ln((FlUi *)u)->kind == FK_CHORD ? &HELP_CHORD : &HELP_PAD;
    }
}

static int help_shown(const FlUi *u) { return u->shift && !u->help_off && u->now_ms - u->shift_ms >= HELP_MS; }
static int buttons_shown(const FlUi *u) { return u->home_held && !u->help_off && u->now_ms - u->home_ms >= HELP_MS; }

/* ---- the keys' lights ---- */

int fl_ui_key_level(FlUi *u, int id)
{
    const FlLine *l = ln(u);
    const FlPiece *P = pc(u);
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    const int b = id - 16;
    if (!u->active) return -1;
    if (b == BK_SHIFT) return u->shift ? FULL : 0;
    if (id >= 16 && help_shown(u)) { const Help *h = help_for(u); return h->k[b][0] || h->s[b][0] ? FULL / 2 : 0; }   /* (the keys that do something) */
    switch (u->view) {
    case FL_VIEW_ARRANGE:
        if (u->shift && id < 16) {   /* the scenes: stored a quarter, the last one full */
            const int k = id % 8;
            return k == u->scene ? FULL : u->proj.scene[k].used ? FULL / 4 : 0;
        }
        if (id < 8) {   /* the pieces: the one at the cursor full, the others with notes a quarter */
            const int at = u->arr < l->nchain ? l->chain[u->arr] : -1;
            return id == at ? FULL : !fl_piece_empty(l, &l->piece[id]) ? FULL / 4 : 0;
        }
        if (id < 16) return id - 8 == u->line ? FULL : 0;   /* the line in hand */
        if (b == BK_T2A) return l->mute ? FULL / 2 : 0;
        if (b == BK_P2A) return u->proj.hold[u->line] != FL_HOLD_NONE ? FULL : 0;
        return 0;
    case FL_VIEW_SONG: {
        const FlProject *p = &u->proj;
        const int at = u->song_cur < p->nsong ? u->song_cur : -1;
        if (id < 8) return at >= 0 && p->song[at].scene == id ? FULL : p->scene[id].used ? FULL / 4 : 0;   /* the scenes */
        if (id < 16) return at >= 0 && p->song[at].bars == SONG_BARS[id - 8] ? FULL : 0;              /* its bars */
        if (b == BK_T2A) return p->song_on ? FULL : 0;
        return 0; }
    case FL_VIEW_PERFORM:
        if (id < 8) return u->proj.perf_lines >> id & 1u ? FULL / 2 : 0;   /* the lines it acts on */
        if (id < 16) return u->proj.line[id - 8].mute ? 0 : FULL / 4;    /* the lines heard */
        if (b < FL_PERF_N) return u->proj.perf >> b & 1u ? FULL : u->perf_latch >> b & 1u ? FULL / 2 : 0;
        return 0;
    case FL_VIEW_KEYS:
        if (id < 16) return u->held >> id & 1u ? FULL : 0;
        if (b == BK_T1C) return u->rec ? FULL : 0;
        if (b == BK_P1A) return u->keys_oct < 0 ? FULL / 2 : 0;
        if (b == BK_P1B) return u->keys_oct > 0 ? FULL / 2 : 0;
        return 0;
    default: break;
    }
    if (l->kind == FK_BEAT) {
        const int lane = u->lane[u->line];
        if (id < 16) {   /* a step: lit when on; the step playing turned over (when this piece plays) */
            const int on = id < P->len && ((P->lane[lane] >> id) & 1u);
            int step = -1, k = -1;
            const int here = playing_entry(u, u->line, pos, &step, &k) >= 0 && k == u->piece[u->line];
            if (id >= P->len) return 0;
            return here && id == step ? (on ? 0 : FULL) : on ? FULL : 0;
        }
        if (b == BK_P2B && lane == 7) return FULL / 2;
        return b >= BK_P1A && b <= BK_P2B && b - BK_P1A == lane ? FULL / 2 : 0;
    }
    {   /* a Pad: the white keys the selected step's note (its chord's at half); GO TO held: the steps, as a Beat's */
        const FlStep *s = &P->step[u->cursor];
        if (id < 16 && u->goto_held) return id >= P->len ? 0 : id == u->cursor ? FULL : P->step[id].on ? FULL / 4 : 0;
        if (id < 16 && l->kind == FK_CHORD) {   /* its root's key (a seventh: 9-15), the flat or the sharp; SHIFT: its quality */
            const int cq = s->chord[0] > 0 ? s->chord[0] : FL_CQ_AUTO, d = ((s->deg % 7) + 7) % 7;
            if (!s->on) return 0;
            if (u->shift) return cq == FL_CQ_FIRST + id ? FULL : 0;
            if (id == 7 || id == 15) return s->chord[1] == (id == 7 ? -1 : 1) ? FULL / 2 : 0;
            return id == (cq == FL_CQ_AUTO7 ? d + 8 : d) ? FULL : 0;
        }
        if (id < 16) {
            int k;
            if (!s->on) return 0;
            if (s->deg == id) return FULL;
            for (k = 0; k < FL_CHORD; k++) if (s->chord[k] == id) return FULL / 2;
            return 0;
        }
        if (b == BK_T2A) return u->goto_held ? FULL : 0;
        if (b == BK_T2B) return u->auto_next ? FULL / 2 : 0;
        return 0;
    }
}

/* ---- drawing ---- */

static void text_fit(GCanvas *c, int x, int y, int w, GFont f, const char *s, uint32_t col)
{
    char b[64];
    int n = (int)strlen(s);
    if (n > 63) n = 63;
    memcpy(b, s, (size_t)n); b[n] = 0;
    while (n > 1 && g_text_w(f, b) > w) b[--n] = 0;
    g_text(c, x, y, f, b, col);
}

static void xf_label(const FlXf *x, char *b, int len)
{
    char v[16];
    switch (x->kind) {
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_LATE: case FK_DEGRADE: case FK_ITER:
        fl_xf_param_text(x, 0, v, sizeof v);
        snprintf(b, (size_t)len, "%s %s", x->kind == FK_DEGRADE ? "DGRD" : fl_kind_name(x->kind), v);
        break;
    case FK_EUCLID: snprintf(b, (size_t)len, "E(%d,%d)", x->p[0], x->p[1]); break;
    case FK_EVERY: snprintf(b, (size_t)len, "EVERY %d", x->p[0]); break;
    case FK_CHUNK: snprintf(b, (size_t)len, "CHUNK %d", x->p[0]); break;
    case FK_SOMETIMES: snprintf(b, (size_t)len, "SOME %d%%", x->p[0] * 5); break;
    case FK_SWING: fl_xf_param_text(x, 0, v, sizeof v); snprintf(b, (size_t)len, "SWING %s", v); break;
    case FK_OFF: snprintf(b, (size_t)len, "OFF %+d", x->p[1]); break;
    case FK_ARP: fl_xf_param_text(x, 0, v, sizeof v); snprintf(b, (size_t)len, "ARP %s", v); break;
    case FK_MOTION:
        fl_xf_param_text(x, 1, v, sizeof v);
        if (x->p[0] >= FL_MOVE_GATE) snprintf(b, (size_t)len, "GATE %.4s", v); else snprintf(b, (size_t)len, "K%d %.4s", x->p[0] + 1, v);
        break;
    case FK_GATE: snprintf(b, (size_t)len, "GATE %d%%", x->p[0] * 5); break;
    case FK_VOICE: if (x->p[2]) snprintf(b, (size_t)len, "FOLLOW %d", x->p[2]); else { fl_xf_param_text(x, 0, v, sizeof v); snprintf(b, (size_t)len, "%s", v); } break;
    default: snprintf(b, (size_t)len, "%s", fl_kind_name(x->kind)); break;
    }
}

static void draw_header(FlUi *u, double pos)
{
    static const char *const VIEW[5] = {"FLOW", "ARRANGE", "PERFORM", "KEYS", "SONG"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char b[32];
    g_fill(c, 0, 0, W, HEAD_H, t->surf);
    g_text(c, 6, 2, GF_S, u->view == FL_VIEW_STEP ? fl_kind_name(ln(u)->kind) : VIEW[clampi(u->view, 0, 4)],
           u->view == FL_VIEW_PERFORM ? t->accent : t->theme);   /* (STEP: the line's kind, which the keys follow) */
    if (pos >= 0) {
        const int beat = (int)fl_floor((pos - fl_floor(pos)) * 4.0);
        int i;
        const FlStep *st = &pc(u)->step[u->cursor];
        const int period = u->view == FL_VIEW_STEP && u->keys_down > 0 ? fl_cond_period(st->cond) : 0;
        const uint8_t *chain;
        long lc;
        const int n = line_now(u, u->line, pos, &chain, &lc);
        const long round = n ? (lc >= 0 ? lc : 0) / n : 0;   /* (each pass of the chain: what a step's condition counts) */
        int piece = -1, e = playing_entry(u, u->line, pos, NULL, &piece);
        uint32_t col = t->text;
        if (period) { snprintf(b, sizeof b, "%ld/%d", round % period + 1, period); col = t->accent; }   /* a step with a condition held */
        else if (fl_song_active(&u->proj)) {   /* a song: its entry, the bar in it */
            long local;
            const int se = fl_song_at(&u->proj, (long)fl_floor(pos), NULL);
            const long r = (long)fl_floor(pos) - (long)u->proj.song_start, tot = fl_song_total(&u->proj);
            local = ((r % tot) + tot) % tot - fl_song_entry_start(&u->proj, se);
            snprintf(b, sizeof b, "S%d %ld/%d", se + 1, local + 1, u->proj.song[se].bars);
            col = t->theme;
        } else if (e < 0) snprintf(b, sizeof b, "-");
        else if (e == FL_CHAIN || u->proj.hold[u->line] != FL_HOLD_NONE) snprintf(b, sizeof b, "%c HOLD", 'A' + piece);
        else snprintf(b, sizeof b, "%c %d/%d", 'A' + piece, e + 1, n);   /* the focused line: the piece, its place in the chain */
        g_text(c, 120 - g_text_w(GF_S, b), 2, GF_S, b, col);
        for (i = 0; i < 4; i++) g_rrect(c, 126 + i * 9, 6, 6, 6, 3, i == beat ? t->accent : k_mix(t->surf, t->text, 25));
    } else g_text(c, 120 - g_text_w(GF_S, "STOP"), 2, GF_S, "STOP", t->dim);
    snprintf(b, sizeof b, "%d", u->proj.bpm);
    g_text(c, W - 6 - g_text_w(GF_S, b), 2, GF_S, b, u->home_held ? t->accent : t->text);
    if (u->rec) g_rrect(c, 166, 4, 10, 10, 5, t->rec);
    if (u->shift) g_pix5(c, 180, 6, "SHIFT", t->accent, 1);
    else if (u->compile_failed) g_pix5(c, 180, 6, "FULL", t->rec, 1);
}

/* the eight lines: their instrument's colour, the piece playing; the focused one lit */
static void draw_lines(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    int i;
    for (i = 0; i < FL_LINES; i++) {
        const FlLine *l = &u->proj.line[i];
        const int x = 4 + (i % 4) * 59, y = LINES_Y + (i / 4) * (LINE_H + 2), w = 55, here = i == u->line;
        const uint32_t hue = track_hue(l->inst);
        const uint8_t *chain;
        const int n = fl_line_chain(&u->proj, i, &chain);
        const uint32_t face = here ? hue : l->mute ? k_mix(t->bg, t->surf, 60) : k_mix(t->bg, hue, 45);
        int empty = 1, k, piece = -1;
        char b[24];
        for (k = 0; k < n; k++) if (!fl_piece_empty(l, &l->piece[chain[k] % FL_PIECES])) empty = 0;
        const uint32_t fill = empty && !here && !l->mute ? k_mix(t->bg, hue, 18) : face;
        g_rrect(c, x, y, w, LINE_H, 3, fill);
        if (u->view == FL_VIEW_PERFORM && (u->proj.perf_lines >> i & 1u) && u->proj.perf) g_rrect_frame(c, x, y, w, LINE_H, 3, t->accent, fill);
        if (playing_entry(u, i, pos, NULL, &piece) >= 0 && !empty && !l->mute)
            snprintf(b, sizeof b, "%d %s %c%s", i + 1, fl_kind_name(l->kind), 'A' + piece, u->proj.hold[i] != FL_HOLD_NONE ? "!" : "");
        else snprintf(b, sizeof b, "%d %s%s", i + 1, fl_kind_name(l->kind), l->mute ? " M" : "");
        g_pix5(c, x + 4, y + 3, b, here ? t->ink : empty || l->mute ? t->dim : t->text, 1);
    }
}

/* the focused line: its source (the instrument) and transforms, four at a time */
static void draw_nodes(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const int n = nslots(l);
    int first = u->node >= NODES_SHOWN ? u->node - NODES_SHOWN + 1 : 0, i;
    for (i = first; i < n && i < first + NODES_SHOWN; i++) {
        const int x = 4 + (i - first) * 59, w = 55, foc = i == u->node, slot = i > l->nxf && i > 0;
        char b[24];
        uint32_t face = foc ? t->sel : t->surf, ink = t->text;
        if (i == 0) {
            const KEngine *e = engine_of(u, l->inst);   /* the preset's name when it has one (the engine's in the toast) */
            const char *pre = l->inst < K_TRACKS ? u->app->preset_name[l->inst] : "";
            snprintf(b, sizeof b, "%d %s", l->inst + 1, pre[0] ? pre : e ? e->name : "-");
            while (strlen(b) > 1 && g_pix5_w(b, 1) > w - 6) b[strlen(b) - 1] = 0;
            face = foc ? t->sel : k_mix(t->surf, track_hue(l->inst), 30);
        } else if (!slot) {
            xf_label(&l->xf[i - 1], b, sizeof b);
            if (l->xf[i - 1].kind == FK_NONE) ink = t->dim;
        } else snprintf(b, sizeof b, "+ %s", foc ? fl_kind_name(u->add_kind) : "");
        g_rrect(c, x, NODES_Y, w, NODE_H, 3, slot ? t->bg : face);
        if (foc) g_rrect_frame(c, x, NODES_Y, w, NODE_H, 3, t->accent, slot ? t->bg : face);
        g_pix5(c, x + 4, NODES_Y + 3, b, ink, 1);
        if (i < first + NODES_SHOWN - 1 && i < n - 1) g_fill(c, x + w, NODES_Y + NODE_H / 2, 4, 1, t->line);
    }
}

/* the chain as letters: the one playing framed, the piece in hand (STEP) or the cursor (ARRANGE) marked */
static void draw_chain(FlUi *u, double pos, int y, int big)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const int cw = big ? 28 : 14, ch = big ? 20 : 12, per = big ? 8 : 16, x0 = 4;
    const uint32_t hue = track_hue(l->inst);
    const int held = u->proj.hold[u->line] != FL_HOLD_NONE;
    const int e = held ? -1 : playing_entry(u, u->line, pos, NULL, NULL), slots = big && l->nchain < FL_CHAIN ? l->nchain + 1 : l->nchain;
    int i;
    for (i = 0; i < slots; i++) {
        const int x = x0 + (i % per) * cw, yy = y + (i / per) * (ch + 3);
        char b[4] = {0};
        uint32_t face = held ? k_mix(t->bg, t->surf, 50) : t->surf, ink = held ? t->dim : t->text;
        if (i < l->nchain) {
            const int k = l->chain[i] % FL_PIECES;
            b[0] = (char)('A' + k);
            if (!big && k == u->piece[u->line]) { face = hue; ink = t->ink; }
            if (big && fl_piece_empty(l, &l->piece[k])) ink = t->dim;
        } else { b[0] = '+'; face = t->bg; ink = t->dim; }
        if (i == e) g_rrect_frame(c, x, yy - 1, cw, ch + 2, 3, t->text, face);   /* (the one playing; the letter over it) */
        else g_rrect(c, x + 1, yy, cw - 2, ch, 2, face);
        if (big) g_text(c, x + (cw - g_text_w(GF_S, b)) / 2, yy + 3, GF_S, b, ink);
        else g_pix5(c, x + (cw - g_pix5_w(b, 1)) / 2, yy + 3, b, ink, 1);
        if (big && i == u->arr) g_fill(c, x + 2, yy + ch + 1, cw - 4, 2, t->accent);
    }
    if (held) {   /* holding one piece: the chain waits */
        char b[24];
        snprintf(b, sizeof b, "HOLD %c", 'A' + u->proj.hold[u->line] % FL_PIECES);
        g_pix5(c, W - 4 - g_pix5_w(b, 1), y + (big ? 6 : 3), b, t->accent, 1);
    }
}

static void draw_grid(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const FlPiece *P = pc(u);
    const int len = P->len, cw = 14, x0 = (W - 16 * cw) / 2, y = GRID_Y + 11, h = 24, beat = l->kind == FK_BEAT;
    const int lane = u->lane[u->line], bs = beat_steps(len);
    const uint32_t hue = track_hue(l->inst);
    int play = -1, i, held_to = -1, k = -1, step = -1;
    char b[48];
    if (playing_entry(u, u->line, pos, &step, &k) >= 0 && k == u->piece[u->line]) play = step;
    if (beat) snprintf(b, sizeof b, "PIECE %c  LANE %s", 'A' + u->piece[u->line], LANE_NAME[clampi(lane, 0, FL_LANES - 1)]);
    else snprintf(b, sizeof b, "PIECE %c  %s %s%d%s", 'A' + u->piece[u->line], fl_scale_name(l->scale), fl_key_name(l->key), l->oct,
                  u->view == FL_VIEW_KEYS && u->keys_oct ? (u->keys_oct > 0 ? " UP" : " DOWN") : "");
    g_pix5(c, x0, GRID_Y, b, t->mid, 1);
    if (u->view == FL_VIEW_KEYS) g_pix5(c, W - x0 - g_pix5_w(u->rec ? "REC" : "PLAY", 1), GRID_Y, u->rec ? "REC" : "PLAY", u->rec ? t->rec : t->dim, 1);
    else if (l->kind == FK_CHORD) {   /* the step's chord, and where */
        char ch[16] = "-";
        if (P->step[u->cursor].on) chord_show(fl_step_chord(l, &P->step[u->cursor]), ch, sizeof ch, 0);
        snprintf(b, sizeof b, "%s  %d.%d", ch, BEAT_OF(u, u->cursor)); g_pix5(c, W - x0 - g_pix5_w(b, 1), GRID_Y, b, t->accent, 1);
    } else if (!beat) { snprintf(b, sizeof b, "STEP %d.%d", BEAT_OF(u, u->cursor)); g_pix5(c, W - x0 - g_pix5_w(b, 1), GRID_Y, b, t->accent, 1); }
    for (i = 0; i < 16; i++) {
        const int x = x0 + i * cw, inside = i < len;
        const FlStep *s = &P->step[i];
        uint32_t face = inside ? t->surf : k_mix(t->bg, t->surf, 30);
        int on;
        if (beat) on = inside && ((P->lane[lane] >> i) & 1u);
        else on = inside && s->on;
        if (!beat && i <= held_to) face = k_mix(t->surf, hue, 35);   /* held over by an earlier step's @ */
        if (on) face = hue;
        if (!beat && on && (s->chance || s->cond)) face = k_mix(t->surf, hue, 100 - 18 * (s->chance + (s->cond ? 1 : 0)));
        if (i == play) g_rrect_frame(c, x, y - 2, cw, h + 4, 3, t->text, face);   /* (the step playing; its marks over it) */
        else g_rrect(c, x + 1, y, cw - 2, h, 2, face);
        if (beat && inside) {   /* the other lanes, a faint dot */
            int q, dots = 0;
            for (q = 0; q < FL_LANES; q++) if (q != lane && ((P->lane[q] >> i) & 1u)) dots++;
            if (dots) g_fill(c, x + cw / 2 - 1, y + h - 5, 2, 2, on ? t->ink : t->mid);
        }
        if (!beat && on) {
            int r, notes = 0;
            if (l->kind == FK_CHORD) {   /* its root, and the quality's first letters under it */
                char q[8];
                const int ch = fl_step_chord(l, s);
                chord_show(ch, q, sizeof q, 1);
                r = q[1] == '`' || q[1] == '#' ? 2 : 1;
                snprintf(b, sizeof b, "%.*s", r, q);
                memmove(q, q + r, strlen(q + r) + 1);
                g_pix5(c, x + (cw - g_pix5_w(b, 1)) / 2, y + 4, b, t->ink, 1);
                if (q[0]) g_pix5(c, x + (cw - g_pix5_w(q, 1)) / 2, y + 13, q, t->ink, 1);
                if (s->len > 1) held_to = i + s->len - 1;
                goto marks;
            }
            snprintf(b, sizeof b, "%d", s->deg);
            g_pix5(c, x + (cw - g_pix5_w(b, 1)) / 2, y + 4, b, t->ink, 1);
            for (r = 0; r < FL_CHORD; r++) if (s->chord[r] != FL_NO_NOTE) notes++;
            for (r = 0; r < notes; r++)   /* (a chord: a dot a note more, side by side; arpeggiated: a staircase, as it plays) */
                g_fill(c, x + 3 + r * 3, y + 12 + (fl_step_arp(s) == FL_ARP_DOWN ? r * 2 : fl_step_arp(s) ? (notes - 1 - r) * 2 : 0), 2, 2, t->ink);
            if (s->ratchet > 1) for (r = 0; r < s->ratchet; r++) g_fill(c, x + 3 + r * 2, y + h - 6, 1, 3, t->ink);
            if (s->cond) g_fill(c, x + cw - 5, y + 2, 2, 2, t->ink);                     /* (a condition: a dot top right) */
            if (s->len > 1) held_to = i + s->len - 1;
        }
    marks:
        if (inside && fl_step_tagged(s)) g_fill(c, x + cw - 6, y + h - 4, 3, 2, t->accent);   /* (locks) */
        if (i == u->cursor && (!beat || u->shift)) g_fill(c, x + 1, y + h + 2, cw - 2, 2, t->accent);
        if (i % bs == 0 && i < len) g_fill(c, x + 1, y - 3, cw * (i + bs <= len ? bs : len - i) - 2, 1, t->line);   /* (the beats: 3 steps each in a triplet piece) */
    }
}

static void draw_arrange(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    char b[48];
    int k;
    snprintf(b, sizeof b, "LINE %d  CHAIN %d%s", u->line + 1, l->nchain, l->mute ? "  MUTED" : fl_song_active(&u->proj) ? "  SONG: HOLDS WAIT" : "");
    g_pix5(c, 4, CHAIN_Y - 1, b, t->mid, 1);
    draw_chain(u, pos, CHAIN_Y + 10, 1);
    g_pix5(c, 4, CODE_Y - 16, "SCENES", t->mid, 1);
    for (k = 0; k < FL_SCENES; k++) {   /* the scenes: stored filled, the last one framed */
        const int x = 44 + k * 24, y = CODE_Y - 19;
        const FlScene *sc = &u->proj.scene[k];
        snprintf(b, sizeof b, "%d", k + 1);
        const uint32_t fill = sc->used ? k_mix(t->surf, t->theme, 35) : t->bg;
        g_rrect(c, x, y, 20, 11, 2, fill);
        if (k == u->scene) g_rrect_frame(c, x, y, 20, 11, 2, t->accent, fill);
        g_pix5(c, x + 8, y + 3, b, sc->used ? t->text : t->dim, 1);
    }
}

static void draw_song(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlProject *p = &u->proj;
    const int playing = pos >= 0 && fl_song_active(p) ? fl_song_at(p, (long)fl_floor(pos), NULL) : -1;
    const int slots = p->nsong < FL_SONG ? p->nsong + 1 : FL_SONG;
    char b[48];
    int k;
    snprintf(b, sizeof b, "SONG %s  %d ENTRIES  %d BARS", p->song_on ? "ON" : "OFF", p->nsong, fl_song_total(p));
    g_pix5(c, 4, CHAIN_Y - 1, b, p->song_on ? t->theme : t->mid, 1);
    for (k = 0; k < slots; k++) {   /* the entries: the scene big, its bars under it; two rows of eight */
        const int x = 4 + (k % 8) * 29, y = CHAIN_Y + 10 + (k / 8) * 30, cur = k == u->song_cur;
        uint32_t fill = k < p->nsong ? k_mix(t->surf, t->theme, p->scene[p->song[k].scene % FL_SCENES].used ? 35 : 10) : t->bg;
        if (k == playing) fill = t->accent;
        g_rrect(c, x, y, 26, 26, 3, fill);
        if (k < p->nsong) {
            snprintf(b, sizeof b, "%d", p->song[k].scene + 1);
            g_pix5(c, x + (26 - g_pix5_w(b, 2)) / 2, y + 3, b, k == playing ? t->ink : t->text, 2);
            snprintf(b, sizeof b, "x%d", p->song[k].bars);
            g_pix5(c, x + (26 - g_pix5_w(b, 1)) / 2, y + 18, b, k == playing ? t->ink : t->mid, 1);
        } else g_pix5(c, x + 10, y + 9, "+", t->dim, 1);
        if (cur) g_fill(c, x + 2, y + 27, 22, 2, t->text);
    }
    if (!p->nsong) {   /* (where to start) */
        g_pix5(c, 40, CHAIN_Y + 14, "WHITE 1-8: A SCENE INTO THE SONG", t->mid, 1);
        g_pix5(c, 40, CHAIN_Y + 24, "HOLD SHIFT: WHAT THE KEYS DO", t->mid, 1);
    }
}

static void draw_perform(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    int k;
    g_pix5(c, 4, CHAIN_Y, "HOLD; SHIFT+KEY LATCH; +WHITE N: 1 IN N", t->mid, 1);
    for (k = 0; k < FL_PERF_N; k++) {   /* as the keys sit: 3 2 | 3 2 */
        const int x = 4 + (k % 5) * 47, y = CHAIN_Y + 12 + (k / 5) * 24, on = u->proj.perf >> k & 1u, latched = u->perf_latch >> k & 1u;
        g_rrect(c, x, y, 43, 20, 3, on ? t->accent : t->surf);
        if (latched) g_rrect_frame(c, x, y, 43, 20, 3, t->text, on ? t->accent : t->surf);
        char nm[16];
        if (u->proj.perf_every[k] > 1) snprintf(nm, sizeof nm, "%.4s/%d", fl_perf_name(k), u->proj.perf_every[k]);
        else snprintf(nm, sizeof nm, "%s", fl_perf_name(k));
        g_pix5(c, x + (43 - g_pix5_w(nm, 1)) / 2, y + 7, nm, on ? t->ink : t->text, 1);
    }
}

static void draw_keymap(FlUi *u)
{
    static const uint8_t first[4] = {0, 3, 5, 8}, count[4] = {3, 2, 3, 2};
    static const char *const view[5] = {"STEP", "ARRANGE", "PERFORM", "KEYS", "SONG"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const Help *h = help_for(u);
    const int y0 = CHAIN_Y - 3;
    char b[48];
    int g, j, k;
    g_fill(c, 0, y0, W, H - y0, k_mix(t->bg, t->surf, 70));
    snprintf(b, sizeof b, "%s%s KEYS.", view[clampi(u->view, 0, 4)], u->view == FL_VIEW_STEP ? (ln(u)->kind == FK_BEAT ? " BEAT" : ln(u)->kind == FK_CHORD ? " CHORD" : " PAD") : "");
    g_pix5(c, 4, y0 + 3, b, t->text, 1);
    g_pix5(c, 4 + g_pix5_w(b, 1) + 6, y0 + 3, "WITH SHIFT", t->accent, 1);
    for (g = 0; g < 4; g++) {
        const int y = y0 + 15 + g * 21;
        for (k = 0; k < 11; k++) {   /* the black keys as they sit, this group lit */
            const int gk = k < 3 ? 0 : k < 5 ? 1 : k < 8 ? 2 : k < 10 ? 3 : 4, x = 4 + k * 5 + gk * 3;
            g_fill(c, x, y + 1, 4, 7, gk == g ? t->theme : k_mix(t->bg, t->surf, 30));
        }
        for (j = 0; j < count[g]; j++) {
            const int x = 66 + j * 58, i = first[g] + j;
            g_pix5(c, x, y, h->k[i], t->text, 1);
            if (h->s[i][0]) g_pix5(c, x, y + 9, h->s[i], t->accent, 1);
        }
    }
    for (j = 0; j < 4; j++) if (h->foot[j]) g_pix5(c, 4, y0 + 15 + 4 * 21 + 3 + j * 10, h->foot[j], t->mid, 1);
}

static void draw_buttons(FlUi *u)
{
    static const char *const lines[] = {
        "SEQ: STEP > ARRANGE > SONG", "SHIFT+SEQ: PERFORM.   REC: KEYS", "PLAY: START/STOP",
        "SELECT: ALONG THE LINE. ALGO: ITS KIND", "K1-K4: THE FOCUSED NODE'S VALUES", "PRESETS: THE SOUND.  OCT-/+: OCTAVE",
        "HOME+K1: TEMPO.  HOME+ANY KEY: TAP", "SHIFT HELD: THE BLACK KEYS HERE", "SOUND ENV LFO FX EDIT: FUNE'S PAGES",
        "SAVE: SONG SLOTS (SOUNDS + PATTERNS)"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const int y0 = CHAIN_Y - 3;
    int j;
    g_fill(c, 0, y0, W, H - y0, k_mix(t->bg, t->surf, 70));
    g_pix5(c, 4, y0 + 3, "THE BUTTONS", t->text, 1);
    for (j = 0; j < (int)(sizeof lines / sizeof *lines); j++) g_pix5(c, 4, y0 + 16 + j * 11, lines[j], t->mid, 1);
}

static void draw_code(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char code[1024], line[64];
    const int x = 6, wmax = W - 12;
    int at = 0, row;
    const int lh = g_text_h(GF_S) + 1;
    fl_project_line_code(&u->proj, u->line, code, sizeof code, FL_CODE_STRUDEL);
    g_fill(c, 0, CODE_Y - 3, W, CODE_LINES * lh + 5, k_mix(t->bg, t->surf, 50));
    for (row = 0; row < CODE_LINES && code[at]; row++) {   /* the lines, broken where they no longer fit */
        int k = 0;
        while (code[at + k]) {
            memcpy(line, code + at, (size_t)(k + 1)); line[k + 1] = 0;
            if (g_text_w(GF_S, line) > wmax) break;
            k++;
            if (k >= 62) break;
        }
        if (code[at + k] && row < CODE_LINES - 1) {   /* (broken after a space or a comma, when there is one) */
            int j = k;
            while (j > 0 && code[at + j - 1] != ' ' && code[at + j - 1] != ',') j--;
            if (j > 0) k = j;
        }
        memcpy(line, code + at, (size_t)k); line[k] = 0;
        if (row == CODE_LINES - 1 && code[at + k]) {   /* (more than fits: the end shown as ...) */
            while (k > 0 && g_text_w(GF_S, line) + g_text_w(GF_S, "...") > wmax) line[--k] = 0;
            strcat(line, "...");
        }
        g_text(c, x, CODE_Y + row * lh, GF_S, line, t->mid);
        at += k;
        if (!k) break;
    }
}

static void draw_cards(FlUi *u)
{
    static const char *const step_names[4] = {"COND", "RATCHET", "LENGTH", "CHANCE"};
    static const char *const chance[4] = {"100%", "75%", "50%", "25%"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const FlXf *x = focused_xf(u);
    int k, held_beat = -1;
    if (u->view == FL_VIEW_STEP && l->kind == FK_BEAT && u->keys_down > 0)
        for (k = 0; k < 16; k++) if (u->held >> k & 1u) { held_beat = k; break; }
    for (k = 0; k < 4; k++) {
        const int cx = 4 + k * 59, w = 55;
        char name[16] = "", val[24] = "";
        uint32_t face = t->surf;
        if (u->home_held) {
            if (k == 0) { snprintf(name, sizeof name, "TEMPO"); snprintf(val, sizeof val, "%d", u->proj.bpm); }
        } else if (u->view == FL_VIEW_SONG) {   /* the entry at the cursor */
            const FlProject *p = &u->proj;
            const int at = u->song_cur < p->nsong ? u->song_cur : p->nsong - 1;   /* (at the end: the last one) */
            if (at >= 0) {
                if (k == 0) { snprintf(name, sizeof name, "BARS"); snprintf(val, sizeof val, "%d", p->song[at].bars); }
                else if (k == 1) { snprintf(name, sizeof name, "SCENE"); snprintf(val, sizeof val, "%d%s", p->song[at].scene + 1, p->scene[p->song[at].scene % FL_SCENES].used ? "" : " -"); }
                else if (k == 2) { snprintf(name, sizeof name, "STARTS"); snprintf(val, sizeof val, "BAR %d", fl_song_entry_start(p, at) + 1); }
            }
        } else if (u->view == FL_VIEW_STEP && u->keys_down > 0 && u->step_page == 1 && !u->shift) {   /* a step's velocity, nudge */
            const FlStep *s = &pc(u)->step[held_beat >= 0 ? held_beat : u->cursor];
            if (k == 0) { snprintf(name, sizeof name, "VELOCITY"); snprintf(val, sizeof val, "%s", VEL_NAME[fl_step_vel(s)]); }
            else if (k == 1) { snprintf(name, sizeof name, "NUDGE"); if (fl_step_nudge(s)) snprintf(val, sizeof val, "%+d/6", fl_step_nudge(s)); else snprintf(val, sizeof val, "0"); }
            else if (k == 2 && l->kind == FK_PAD) { snprintf(name, sizeof name, "ARP"); snprintf(val, sizeof val, "%s", fl_arp_name(fl_step_arp(s))); }
            if (k < 3 && (k == 0 ? fl_step_vel(s) : k == 1 ? fl_step_nudge(s) : fl_step_arp(s))) face = k_mix(t->surf, t->accent, 30);
        } else if (u->view == FL_VIEW_STEP && (u->shift || held_beat >= 0)) {   /* a step's locks */
            const FlStep *s = &pc(u)->step[held_beat >= 0 ? held_beat : u->cursor];
            snprintf(name, sizeof name, "%s", lock_name(u, k));
            lock_text(u, k, s->lk[k], val, sizeof val);
            if (s->lk[k] != FL_LOCK_NONE) face = k_mix(t->surf, t->accent, 30);
        } else if (u->view == FL_VIEW_STEP && u->keys_down > 0 && l->kind != FK_BEAT) {
            const FlStep *s = &pc(u)->step[u->cursor];
            snprintf(name, sizeof name, "%s", step_names[k]);
            if (k == 0) snprintf(val, sizeof val, "%s", fl_cond_name(s->cond));
            else if (k == 1) snprintf(val, sizeof val, "x%d", s->ratchet);
            else if (k == 2) snprintf(val, sizeof val, "%d", s->len);
            else snprintf(val, sizeof val, "%s", chance[s->chance & 3]);
        } else if (u->node == 0 && k < fl_src_param_count(l)) {
            snprintf(name, sizeof name, "%s", fl_src_param_name(l, k));
            fl_src_param_text(l, pc(u), k, val, sizeof val);
        } else if (x && k < fl_xf_param_count(x)) {
            snprintf(name, sizeof name, "%s", fl_xf_param_name(x, k));
            if (x->kind == FK_MOTION && k == 0) snprintf(val, sizeof val, "%s", x->p[0] >= FL_MOVE_GATE ? "GATE" : lock_name(u, x->p[0]));   /* (the macro's own name) */
            else fl_xf_param_text(x, k, val, sizeof val);
        }
        g_rrect(c, cx, CARD_Y, w, CARD_H, 4, name[0] ? face : k_mix(t->bg, t->surf, 40));
        if (name[0]) {
            g_pix5(c, cx + 4, CARD_Y + 6, name, t->mid, 1);
            text_fit(c, cx + 4, CARD_Y + 24, w - 8, GF_M, val, t->text);
        }
    }
}

int fl_ui_draw(FlUi *u, uint32_t now_ms)
{
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    u->now_ms = now_ms;
    hue_app = u->app;
    if (u->app->bpm >= 40 && u->app->bpm != u->proj.bpm) {   /* (the tempo set on Fune's pages) */
        u->proj.bpm = (uint16_t)u->app->bpm;
        if (u->sched) u->sched->bpm = u->proj.bpm;
    }
    g_clear(u->cv, u->th.bg);
    draw_header(u, pos);
    draw_lines(u, pos);
    draw_nodes(u);
    switch (u->view) {
    case FL_VIEW_ARRANGE: draw_arrange(u, pos); break;
    case FL_VIEW_SONG: draw_song(u, pos); break;
    case FL_VIEW_PERFORM: draw_perform(u); break;
    default: draw_chain(u, pos, CHAIN_Y, 0); draw_grid(u, pos); break;
    }
    draw_code(u);
    draw_cards(u);
    if (help_shown(u)) draw_keymap(u);
    else if (buttons_shown(u)) draw_buttons(u);
    if (u->toast_ms && now_ms - u->toast_ms < TOAST_MS) {   /* over the nodes, in the instrument's colour */
        const uint32_t hue = track_hue(ln(u)->inst);
        g_rrect(u->cv, 4, NODES_Y - 2, W - 8, NODE_H + 4, 3, hue);
        g_pix5(u->cv, 10, NODES_Y + 3, u->toast, u->th.ink, 1);
    } else u->toast_ms = 0;
    return pos >= 0;
}
