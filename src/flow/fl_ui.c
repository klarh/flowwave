/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen (240 x 240) and its controls (fl_ui.h: the map) */
#include <stdio.h>
#include <string.h>
#include "fl_ui.h"
#include "kreisel_engine.h"

#define W 240
#define H 240
#define HEAD_H 18
#define LINES_Y 21          /* the lines: two rows of four */
#define LINE_H 13
#define NODES_Y 52          /* the focused line: its source and transforms */
#define NODE_H 13
#define NODES_SHOWN 4
#define CHAIN_Y 69          /* its chain of pieces */
#define GRID_Y 87           /* the piece's steps (STEP) / the chain at large (ARRANGE) */
#define CODE_Y 131
#define CODE_LINES 3
#define CARD_Y 184
#define CARD_H 54

uint32_t track_hue(int t);   /* (src/ui/draw.c: the track's colour) */
extern const KApp *hue_app;

/* the black keys, left to right in their groups (3-2-3-2-1) */
enum { BK_T1A, BK_T1B, BK_T1C, BK_P1A, BK_P1B, BK_T2A, BK_T2B, BK_T2C, BK_P2A, BK_P2B, BK_ONE };

static const char *const LANE_NAME[FL_LANES] = {"BD", "SD", "CH", "OH", "CP", "LT", "HT", "RIM"};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static FlLine *ln(FlUi *u) { return &u->proj.line[u->line]; }
static FlPiece *pc(FlUi *u) { return &ln(u)->piece[u->piece[u->line]]; }
static int nslots(const FlLine *l) { return 1 + l->nxf + (l->nxf < FL_XF); }   /* source, transforms, "+" */
static FlXf *focused_xf(FlUi *u) { return u->node >= 1 && u->node <= ln(u)->nxf ? &ln(u)->xf[u->node - 1] : NULL; }

static int engine_drum(const FlUi *u, int inst)
{
    return inst < K_TRACKS && k_engine_at(u->app->sound[inst])->drum;
}

static int drum_engine(void)
{
    int e;
    for (e = 0; e < k_engine_count(); e++) if (k_engine_at(e)->drum) return e;
    return -1;
}

/* a line's kind follows its instrument (a drum kit plays a Beat); 1 if any changed */
static int kinds_follow(FlUi *u)
{
    int i, changed = 0;
    for (i = 0; i < FL_LINES; i++) {
        FlLine *l = &u->proj.line[i];
        const int k = engine_drum(u, l->inst) ? FK_BEAT : FK_PAD;
        if (l->kind != k) { l->kind = (uint8_t)k; changed = 1; }
    }
    return changed;
}

void fl_ui_publish(FlUi *u)
{
    if (!u->sched) return;
    u->compile_failed = fl_sched_publish(u->sched, &u->proj, NULL) < 0;
}

int fl_ui_init(FlUi *u, KApp *app, FlSched *sched, void (*lock)(int on), GCanvas *canvas)
{
    int i;
    memset(u, 0, sizeof *u);
    u->app = app; u->sched = sched; u->lock = lock;
    u->active = 1;
    u->add_kind = FK_FAST;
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
    kinds_follow(u);
    fl_ui_publish(u);
    return 1;
}

const GCanvas *fl_ui_canvas(const FlUi *u) { return u->cv; }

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
            else if (u->line < FL_LINES - 1) { u->line++; u->node = 0; }
            d--;
        } else {
            if (u->node > 0) u->node--;
            else if (u->line > 0) { u->line--; u->node = nslots(ln(u)) - 1; }
            d++;
        }
        if (l0 != u->line) { tidy(u, l0); u->arr = 0; }
    }
    if (u->node > nslots(ln(u)) - 1) u->node = nslots(ln(u)) - 1;
    u->keys_down = 0;
}

static void line_select(FlUi *u, int li)
{
    if (li == u->line) return;
    tidy(u, u->line);
    u->line = li; u->node = 0; u->arr = 0; u->keys_down = 0;
}

static void kind_turn(FlUi *u, int d)
{
    FlLine *l = ln(u);
    FlXf *x = focused_xf(u);
    if (u->node == 0) {   /* the source: the instrument it plays */
        const int i = clampi(l->inst + (d > 0 ? 1 : -1), 0, FL_INSTR - 1);
        if (i == l->inst) return;
        l->inst = (uint8_t)i;
        kinds_follow(u);
    } else if (!x) {   /* "+": a transform added at once, so it is heard */
        if (l->nxf >= FL_XF) return;
        fl_xf_init(&l->xf[l->nxf++], u->add_kind);
    } else {   /* a transform: its kind, or "-" before the first */
        int k = x->kind == FK_NONE ? FK_FIRST_XF - 1 : x->kind;
        k += d > 0 ? 1 : -1;
        if (k < FK_FIRST_XF) k = FK_NONE;
        if (k > FK_LAST_XF) k = FK_LAST_XF;
        if (k == x->kind) return;
        fl_xf_init(x, k);
        if (k != FK_NONE) u->add_kind = k;
    }
    fl_ui_publish(u);
}

static void step_knob(FlUi *u, int k, int d)
{
    FlStep *s = &pc(u)->step[u->cursor];
    s->on = 1;
    switch (k) {
    case 0:   /* the note: the alternate one when it alternates (the main one is the white keys') */
        if (s->alt_on) s->alt = (int8_t)clampi(s->alt + d, -24, 48);
        else s->deg = (int8_t)clampi(s->deg + d, -24, 48);
        break;
    case 1: s->ratchet = (uint8_t)clampi(s->ratchet + d, 1, 4); break;
    case 2: s->len = (uint8_t)clampi(s->len + d, 1, 4); break;
    case 3: s->chance = (uint8_t)clampi(s->chance + d, 0, 3); break;
    }
    fl_ui_publish(u);
}

static void cursor_move(FlUi *u, int d)
{
    const int len = pc(u)->len;
    u->cursor = (int)fl_mod64((u->cursor < len ? u->cursor : 0) + d, len);
}

/* trio 1 in STEP, for both kinds: piece <, piece >, the piece copied into the next (and that one in hand) */
static void piece_keys(FlUi *u, int b)
{
    FlLine *l = ln(u);
    int *p = &u->piece[u->line];
    if (b == BK_T1A) *p = (*p + FL_PIECES - 1) % FL_PIECES;
    else if (b == BK_T1B) *p = (*p + 1) % FL_PIECES;
    else if (*p < FL_PIECES - 1) { l->piece[*p + 1] = l->piece[*p]; (*p)++; fl_ui_publish(u); }
}

static void key_step(FlUi *u, int id, int down)
{
    FlLine *l = ln(u);
    FlPiece *P = pc(u);
    if (l->kind == FK_BEAT) {
        int *lane = &u->lane[u->line];
        if (!down) return;
        if (id < 16) { if (id < P->len) { P->lane[*lane] ^= (uint16_t)(1u << id); fl_ui_publish(u); } return; }
        id -= 16;
        if (id <= BK_T1C) piece_keys(u, id);
        else *lane = id - BK_P1A;   /* the other eight: the lanes */
        return;
    }
    if (!down) { if (u->keys_down > 0) u->keys_down--; return; }
    u->keys_down++;
    if (id < 16) {   /* the selected step's note */
        FlStep *s = &P->step[u->cursor];
        if (s->on && s->deg == id) s->on = 0;
        else { s->on = 1; s->deg = (int8_t)id; }
        fl_ui_publish(u);
        return;
    }
    switch (id - 16) {
    case BK_T1A: case BK_T1B: case BK_T1C: piece_keys(u, id - 16); break;
    case BK_P1A: u->cursor ^= 8; break;   /* the beat: 2 */
    case BK_P1B: u->cursor ^= 4; break;   /*           1 */
    case BK_T2A: cursor_move(u, -1); break;
    case BK_T2B: cursor_move(u, 1); break;
    case BK_T2C: {
        FlStep *s = &P->step[u->cursor];
        const int8_t deg = s->deg;
        memset(s, 0, sizeof *s);
        s->deg = deg; s->ratchet = 1; s->len = 1;
        fl_ui_publish(u);
        break; }
    case BK_P2A: u->cursor ^= 2; break;   /* the sixteenth: 2 */
    case BK_P2B: u->cursor ^= 1; break;   /*                1 */
    case BK_ONE: {   /* alternation: the step's note and another, a cycle each */
        FlStep *s = &P->step[u->cursor];
        s->alt_on = !s->alt_on;
        if (s->alt_on) { s->on = 1; s->alt = (int8_t)(s->deg + 2); }
        fl_ui_publish(u);
        break; }
    }
}

static void key_arrange(FlUi *u, int id, int down)
{
    FlLine *l = ln(u);
    int i;
    if (!down) return;
    if (id < 8) {   /* a piece, at the cursor (the end: appended); the cursor moves on */
        if (u->arr >= l->nchain && l->nchain < FL_CHAIN) l->nchain++;
        if (u->arr < l->nchain) l->chain[u->arr] = (uint8_t)id;
        u->piece[u->line] = id;
        if (u->arr < FL_CHAIN - 1) u->arr++;
        fl_ui_publish(u);
        return;
    }
    if (id < 16) { line_select(u, id - 8); return; }
    switch (id - 16) {
    case BK_T1A: if (u->arr > 0) u->arr--; break;
    case BK_T1B: if (u->arr < l->nchain && u->arr < FL_CHAIN - 1) u->arr++; break;
    case BK_T1C:   /* the entry at the cursor out (one always stays) */
        if (u->arr < l->nchain && l->nchain > 1) {
            for (i = u->arr; i < l->nchain - 1; i++) l->chain[i] = l->chain[i + 1];
            l->nchain--;
            fl_ui_publish(u);
        }
        break;
    case BK_P1A:   /* the entry at the cursor repeated after it */
        if (u->arr < l->nchain && l->nchain < FL_CHAIN) {
            for (i = l->nchain; i > u->arr; i--) l->chain[i] = l->chain[i - 1];
            l->nchain++; u->arr++;
            fl_ui_publish(u);
        }
        break;
    case BK_P1B: l->chain[0] = (uint8_t)u->piece[u->line]; l->nchain = 1; u->arr = 1; fl_ui_publish(u); break;
    case BK_T2A: l->mute = !l->mute; fl_ui_publish(u); break;
    case BK_T2B: case BK_T2C: {
        const int i2 = clampi(l->inst + (id - 16 == BK_T2B ? -1 : 1), 0, FL_INSTR - 1);
        if (i2 != l->inst) { l->inst = (uint8_t)i2; kinds_follow(u); fl_ui_publish(u); }
        break; }
    default: break;
    }
}

int fl_ui_action(FlUi *u, const KAction *e)
{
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
    case K_ACT_KEY:
        if (u->view == FL_VIEW_ARRANGE) key_arrange(u, e->a, e->b != 0); else key_step(u, e->a, e->b != 0);
        return 1;
    case K_ACT_KNOB_TURN: case K_ACT_PARAM_DELTA: {
        const int d = clampi(e->b, -8, 8);   /* (detents, or a delta) */
        FlXf *x = focused_xf(u);
        if (!d) return 1;
        if (u->home_held && e->a == 0) {
            u->proj.bpm = (uint16_t)clampi(u->proj.bpm + d, 40, 300);
            if (u->sched) u->sched->bpm = u->proj.bpm;
            u->app->bpm = u->proj.bpm;
            return 1;
        }
        if (u->keys_down > 0 && ln(u)->kind == FK_PAD && u->view == FL_VIEW_STEP) { step_knob(u, e->a, d); return 1; }
        if (u->node == 0) { fl_src_param_delta(ln(u), pc(u), e->a, d); fl_ui_publish(u); }
        else if (x) { fl_xf_param_delta(x, e->a, d); fl_ui_publish(u); }
        return 1;
    }
    case K_ACT_SELECT_DELTA: focus_move(u, e->a); return 1;
    case K_ACT_TYPE_DELTA: kind_turn(u, e->a); return 1;
    case K_ACT_PLAY:
        if (u->sched) u->sched->playing = !u->sched->playing;
        return 1;
    case K_ACT_OCTAVE_DELTA:
        if (ln(u)->kind == FK_PAD) { fl_src_param_delta(ln(u), pc(u), 1, e->a); fl_ui_publish(u); }
        return 1;
    case K_ACT_HOME_DOWN: u->home_held = 1; return 1;
    case K_ACT_HOME_UP: u->home_held = 0; return 1;
    case K_ACT_PAGE_GROUP_DOWN:
        if (e->a == K_GROUP_PATTERN) { u->view = !u->view; u->keys_down = 0; return 1; }   /* SEQ: STEP <-> ARRANGE */
        u->active = 0;   /* a sound page: Fune's, for the line's instrument */
        u->app->track = ln(u)->inst < K_TRACKS ? ln(u)->inst : 0;
        return 0;
    case K_ACT_PAGE_GROUP_UP: return e->a != K_GROUP_PATTERN ? 0 : 1;
    case K_ACT_MASTER_DELTA: return 0;
    case K_ACT_SOUND_DELTA:   /* PRESETS: the instrument's sound, Fune's */
        u->app->track = ln(u)->inst < K_TRACKS ? ln(u)->inst : 0;
        return 0;
    default: return 1;
    }
}

/* ---- where the sound is ---- */

/* the chain entry playing on line l, and the step within its piece; -1 when stopped */
static int playing_entry(const FlUi *u, const FlLine *l, double pos, int *step)
{
    long c;
    int e;
    if (pos < 0 || !l->nchain) return -1;
    c = (long)fl_floor(pos);
    e = (int)(c % l->nchain);
    if (step) {
        const int len = l->piece[l->chain[e] % FL_PIECES].len;
        *step = (int)fl_floor((pos - fl_floor(pos)) * len);
    }
    return e;
}

int fl_ui_key_level(FlUi *u, int id)
{
    enum { FULL = 64 };
    const FlLine *l = ln(u);
    const FlPiece *P = pc(u);
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    if (!u->active) return -1;
    if (u->view == FL_VIEW_ARRANGE) {
        if (id < 8) {   /* the pieces: the one at the cursor full, the others with notes a quarter */
            const int at = u->arr < l->nchain ? l->chain[u->arr] : -1;
            return id == at ? FULL : !fl_piece_empty(l, &l->piece[id]) ? FULL / 4 : 0;
        }
        if (id < 16) return id - 8 == u->line ? FULL : 0;   /* the line in hand */
        return id - 16 == BK_T2A && l->mute ? FULL / 2 : 0;
    }
    if (l->kind == FK_BEAT) {
        const int lane = u->lane[u->line];
        if (id < 16) {   /* a step: lit when on; the step playing turned over (when this piece plays) */
            const int on = id < P->len && ((P->lane[lane] >> id) & 1u);
            int step = -1;
            const int e = playing_entry(u, l, pos, &step);
            const int here = e >= 0 && l->chain[e] % FL_PIECES == u->piece[u->line];
            if (id >= P->len) return 0;
            return here && id == step ? (on ? 0 : FULL) : on ? FULL : 0;
        }
        return id - 16 >= BK_P1A && id - 16 - BK_P1A == lane ? FULL / 2 : 0;
    }
    {   /* a Pad: the white keys the selected step's note (its alternate at half), the black keys its place in binary */
        const FlStep *s = &P->step[u->cursor];
        if (id < 16) return s->on && s->deg == id ? FULL : s->on && s->alt_on && s->alt == id ? FULL / 2 : 0;
        switch (id - 16) {
        case BK_P1A: return u->cursor & 8 ? FULL : 0;
        case BK_P1B: return u->cursor & 4 ? FULL : 0;
        case BK_P2A: return u->cursor & 2 ? FULL : 0;
        case BK_P2B: return u->cursor & 1 ? FULL : 0;
        case BK_ONE: return s->on && s->alt_on ? FULL / 2 : 0;
        default: return 0;
        }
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
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_LATE: case FK_DEGRADE:
        fl_xf_param_text(x, 0, v, sizeof v);
        snprintf(b, (size_t)len, "%s %s", x->kind == FK_DEGRADE ? "DGRD" : fl_kind_name(x->kind), v);
        break;
    case FK_EUCLID: snprintf(b, (size_t)len, "E(%d,%d)", x->p[0], x->p[1]); break;
    case FK_EVERY: snprintf(b, (size_t)len, "EVERY %d", x->p[0]); break;
    default: snprintf(b, (size_t)len, "%s", fl_kind_name(x->kind)); break;
    }
}

static void draw_header(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char b[32];
    g_fill(c, 0, 0, W, HEAD_H, t->surf);
    g_text(c, 6, 2, GF_S, u->view == FL_VIEW_ARRANGE ? "ARRANGE" : "FLOW", t->theme);
    if (pos >= 0) {
        const int beat = (int)fl_floor((pos - fl_floor(pos)) * 4.0);
        int i;
        snprintf(b, sizeof b, "%ld", (long)fl_floor(pos) + 1);
        g_text(c, 88, 2, GF_S, b, t->text);
        for (i = 0; i < 4; i++) g_rrect(c, 120 + i * 9, 6, 6, 6, 3, i == beat ? t->accent : k_mix(t->surf, t->text, 25));
    } else g_text(c, 88, 2, GF_S, "STOP", t->dim);
    snprintf(b, sizeof b, "%d BPM", u->proj.bpm);
    g_text(c, W - 6 - g_text_w(GF_S, b), 2, GF_S, b, u->home_held ? t->accent : t->text);
    if (u->compile_failed) g_text(c, 160, 2, GF_S, "FULL", t->rec);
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
        int empty = 1, k, e;
        char b[24];
        for (k = 0; k < l->nchain; k++) if (!fl_piece_empty(l, &l->piece[l->chain[k] % FL_PIECES])) empty = 0;
        g_rrect(c, x, y, w, LINE_H, 3, here ? hue : l->mute ? k_mix(t->bg, t->surf, 60) : k_mix(t->bg, hue, empty ? 18 : 45));
        e = playing_entry(u, l, pos, NULL);
        if (e >= 0 && !empty && !l->mute) snprintf(b, sizeof b, "%d %s %c", i + 1, l->kind == FK_BEAT ? "BEAT" : "PAD", 'A' + l->chain[e] % FL_PIECES);
        else snprintf(b, sizeof b, "%d %s%s", i + 1, l->kind == FK_BEAT ? "BEAT" : "PAD", l->mute ? " M" : "");
        g_pix5(c, x + 4, y + 3, b, here ? t->ink : empty ? t->dim : t->text, 1);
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
        const int x = 4 + (i - first) * 59, w = 55, foc = i == u->node;
        char b[24];
        uint32_t face = foc ? t->sel : t->surf, ink = t->text;
        if (i == 0) {
            const char *eng = l->inst < K_TRACKS ? k_engine_at(u->app->sound[l->inst])->name : "-";
            snprintf(b, sizeof b, "%d %s", l->inst + 1, eng);
            face = foc ? t->sel : k_mix(t->surf, track_hue(l->inst), 30);
        } else if (i <= l->nxf) {
            xf_label(&l->xf[i - 1], b, sizeof b);
            if (l->xf[i - 1].kind == FK_NONE) ink = t->dim;
        } else snprintf(b, sizeof b, "+ %s", foc ? fl_kind_name(u->add_kind) : "");
        g_rrect(c, x, NODES_Y, w, NODE_H, 3, i > l->nxf && i > 0 ? t->bg : face);
        if (foc) g_rrect_frame(c, x, NODES_Y, w, NODE_H, 3, t->accent, i > l->nxf && i > 0 ? t->bg : face);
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
    const int e = playing_entry(u, l, pos, NULL), slots = big && l->nchain < FL_CHAIN ? l->nchain + 1 : l->nchain;
    int i;
    for (i = 0; i < slots; i++) {
        const int x = x0 + (i % per) * cw, yy = y + (i / per) * (ch + 3);
        char b[4] = {0};
        uint32_t face = t->surf, ink = t->text;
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
}

static void draw_grid(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const FlPiece *P = pc(u);
    const int len = P->len, cw = 14, x0 = (W - 16 * cw) / 2, y = GRID_Y + 11, h = 22, beat = l->kind == FK_BEAT;
    const int lane = u->lane[u->line];
    const uint32_t hue = track_hue(l->inst);
    int play = -1, i, held_to = -1;
    char b[40];
    {
        int step;
        const int e = playing_entry(u, l, pos, &step);
        if (e >= 0 && l->chain[e] % FL_PIECES == u->piece[u->line]) play = step;
    }
    if (beat) snprintf(b, sizeof b, "PIECE %c  LANE %s", 'A' + u->piece[u->line], LANE_NAME[clampi(lane, 0, FL_LANES - 1)]);
    else snprintf(b, sizeof b, "PIECE %c  %s %s%d", 'A' + u->piece[u->line], fl_scale_name(l->scale), fl_key_name(l->key), l->oct);
    g_pix5(c, x0, GRID_Y, b, t->mid, 1);
    if (!beat) { snprintf(b, sizeof b, "STEP %d.%d", u->cursor / 4 + 1, u->cursor % 4 + 1); g_pix5(c, W - x0 - g_pix5_w(b, 1), GRID_Y, b, t->accent, 1); }
    for (i = 0; i < 16; i++) {
        const int x = x0 + i * cw, inside = i < len;
        uint32_t face = inside ? t->surf : k_mix(t->bg, t->surf, 30);
        int on;
        if (beat) on = inside && ((P->lane[lane] >> i) & 1u);
        else on = inside && P->step[i].on;
        if (!beat && i <= held_to) face = k_mix(t->surf, hue, 35);   /* held over by an earlier step's @ */
        if (on) face = hue;
        if (!beat && on && P->step[i].chance) face = k_mix(t->surf, hue, 100 - 22 * P->step[i].chance);
        if (i == play) g_rrect_frame(c, x, y - 2, cw, h + 4, 3, t->text, face);   /* (the step playing; its marks over it) */
        else g_rrect(c, x + 1, y, cw - 2, h, 2, face);
        if (beat && inside) {   /* the other lanes, a faint dot */
            int k, dots = 0;
            for (k = 0; k < FL_LANES; k++) if (k != lane && ((P->lane[k] >> i) & 1u)) dots++;
            if (dots) g_fill(c, x + cw / 2 - 1, y + h - 5, 2, 2, on ? t->ink : t->mid);
        }
        if (!beat && on) {
            const FlStep *s = &P->step[i];
            snprintf(b, sizeof b, "%d", s->deg);
            g_pix5(c, x + (cw - g_pix5_w(b, 1)) / 2, y + 4, b, t->ink, 1);
            if (s->ratchet > 1) { int r; for (r = 0; r < s->ratchet; r++) g_fill(c, x + 3 + r * 2, y + h - 6, 1, 3, t->ink); }
            if (s->alt_on) g_pix5(c, x + (cw - 5) / 2, y + 11, "*", t->ink, 1);
            if (s->len > 1) held_to = i + s->len - 1;
        }
        if (!beat && i == u->cursor) g_fill(c, x + 1, y + h + 2, cw - 2, 2, t->accent);   /* (the selected step) */
        if (i % 4 == 0) g_fill(c, x + 1, y - 3, cw * 4 - 2, 1, t->line);   /* (the beats) */
    }
}

static void draw_arrange(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    char b[48];
    snprintf(b, sizeof b, "LINE %d  CHAIN %d%s", u->line + 1, l->nchain, l->mute ? "  MUTED" : "");
    g_pix5(c, 4, CHAIN_Y - 1, b, t->mid, 1);
    draw_chain(u, pos, CHAIN_Y + 10, 1);
}

static void draw_code(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char code[512], line[64];
    const int x = 6, wmax = W - 12;
    int at = 0, row;
    const int lh = g_text_h(GF_S) + 1;
    fl_line_code(ln(u), code, sizeof code, FL_CODE_STRUDEL);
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
    static const char *const step_names[4] = {"NOTE", "RATCHET", "LENGTH", "CHANCE"};
    static const char *const chance[4] = {"100%", "75%", "50%", "25%"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlLine *l = ln(u);
    const FlXf *x = focused_xf(u);
    int k;
    for (k = 0; k < 4; k++) {
        const int cx = 4 + k * 59, w = 55;
        char name[16] = "", val[24] = "";
        if (u->home_held) {
            if (k == 0) { snprintf(name, sizeof name, "TEMPO"); snprintf(val, sizeof val, "%d", u->proj.bpm); }
        } else if (u->keys_down > 0 && l->kind == FK_PAD && u->view == FL_VIEW_STEP) {
            const FlStep *s = &pc(u)->step[u->cursor];
            snprintf(name, sizeof name, "%s", k == 0 && s->alt_on ? "ALT NOTE" : step_names[k]);
            if (k == 0) {
                const FlOut o = {0, 0, 0, (uint8_t)l->scale, (uint8_t)l->key, (uint8_t)l->oct};
                const FVal v = {s->alt_on ? s->alt : s->deg, FV_DEGREE, 100};
                char nm[8];
                fl_val_str((FVal){(int16_t)fl_out_note(&o, v), FV_NOTE, 100}, nm, sizeof nm);
                snprintf(val, sizeof val, "%d %s", v.n, nm);
            } else if (k == 1) snprintf(val, sizeof val, "x%d", s->ratchet);
            else if (k == 2) snprintf(val, sizeof val, "%d", s->len);
            else snprintf(val, sizeof val, "%s", chance[s->chance & 3]);
        } else if (u->node == 0 && k < fl_src_param_count(l)) {
            snprintf(name, sizeof name, "%s", fl_src_param_name(l, k));
            fl_src_param_text(l, pc(u), k, val, sizeof val);
        } else if (x && k < fl_xf_param_count(x)) {
            snprintf(name, sizeof name, "%s", fl_xf_param_name(x, k));
            fl_xf_param_text(x, k, val, sizeof val);
        }
        g_rrect(c, cx, CARD_Y, w, CARD_H, 4, name[0] ? t->surf : k_mix(t->bg, t->surf, 40));
        if (name[0]) {
            g_pix5(c, cx + 4, CARD_Y + 6, name, t->mid, 1);
            text_fit(c, cx + 4, CARD_Y + 24, w - 8, GF_M, val, t->text);
        }
    }
}

int fl_ui_draw(FlUi *u, uint32_t now_ms)
{
    const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
    (void)now_ms;
    hue_app = u->app;
    if (u->app->bpm >= 40 && u->app->bpm != u->proj.bpm) {   /* (the tempo set on Fune's pages) */
        u->proj.bpm = (uint16_t)u->app->bpm;
        if (u->sched) u->sched->bpm = u->proj.bpm;
    }
    g_clear(u->cv, u->th.bg);
    draw_header(u, pos);
    draw_lines(u, pos);
    draw_nodes(u);
    if (u->view == FL_VIEW_ARRANGE) draw_arrange(u, pos);
    else { draw_chain(u, pos, CHAIN_Y, 0); draw_grid(u, pos); }
    draw_code(u);
    draw_cards(u);
    return pos >= 0;
}
