/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow screen (240 x 240) and its controls */
#include <stdio.h>
#include <string.h>
#include "fl_ui.h"
#include "kreisel_engine.h"

#define W 240
#define H 240
#define HEAD_H 18
#define COL_Y 21
#define CHIP_Y 37
#define CHIP_H 12
#define CHIP_DY 14
#define CHIPS_SHOWN 4
#define GRID_Y 96
#define CODE_Y 139
#define CODE_LINES 3
#define CARD_Y 184
#define CARD_H 54

uint32_t track_hue(int t);   /* (src/ui/draw.c: the track's colour) */
extern const KApp *hue_app;

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int drum_engine(void)
{
    int e;
    for (e = 0; e < k_engine_count(); e++) if (k_engine_at(e)->drum) return e;
    return -1;
}

/* a source and its Out agree: a BEAT plays a drum engine, a PAD a synth */
static void out_follow(FlUi *u, int t)
{
    const int beat = u->proj.track[t].chain[0].kind == FK_BEAT, de = drum_engine();
    const int is_drum = k_engine_at(u->app->sound[t])->drum;
    if (beat && !is_drum && de >= 0) k_track_engine(u->app, t, de);
    else if (!beat && is_drum) k_track_engine(u->app, t, 0);
}

void fl_ui_publish(FlUi *u)
{
    if (!u->sched) return;
    u->compile_failed = fl_sched_publish(u->sched, &u->proj, u->lock) < 0;
}

int fl_ui_init(FlUi *u, KApp *app, FlSched *sched, void (*lock)(int on), GCanvas *canvas)
{
    int t;
    memset(u, 0, sizeof *u);
    u->app = app; u->sched = sched; u->lock = lock;
    u->active = 1;
    u->add_kind = FK_FAST;
    fl_project_init(&u->proj);
    k_theme(&u->th, K_THEME_DARK);
    if (canvas) u->cv = canvas;
    else if (g_init(&u->own_cv, W, H)) u->cv = &u->own_cv;
    else return 0;
    for (t = 0; t < FL_TRACKS && t < K_TRACKS; t++) out_follow(u, t);
    fl_ui_publish(u);
    return 1;
}

const GCanvas *fl_ui_canvas(const FlUi *u) { return u->cv; }

static FlTrack *trk(FlUi *u) { return &u->proj.track[u->track]; }
static FlNode *focused(FlUi *u) { return u->node < trk(u)->n ? &trk(u)->chain[u->node] : NULL; }
static FlNode *source(FlUi *u) { return &trk(u)->chain[0]; }

/* a transform turned to "-" goes when the focus leaves it */
static void tidy(FlUi *u, int t)
{
    FlTrack *tr = &u->proj.track[t];
    int i, o = 1;
    for (i = 1; i < tr->n; i++) if (tr->chain[i].kind != FK_NONE) tr->chain[o++] = tr->chain[i];
    tr->n = (uint8_t)o;
}

static void focus_move(FlUi *u, int d)
{
    while (d) {
        const int t0 = u->track, n0 = u->node;
        if (d > 0) {
            if (u->node < trk(u)->n && trk(u)->n < FL_CHAIN) u->node++;          /* on to "+" */
            else if (u->node < trk(u)->n - 1) u->node++;
            else if (u->track < FL_TRACKS - 1) { u->track++; u->node = 0; }
            d--;
        } else {
            if (u->node > 0) u->node--;
            else if (u->track > 0) { u->track--; u->node = trk(u)->n < FL_CHAIN ? trk(u)->n : trk(u)->n - 1; }
            d++;
        }
        if (t0 != u->track || n0 != u->node) {
            FlNode *n = &u->proj.track[t0].chain[n0];
            if (n0 > 0 && n0 < u->proj.track[t0].n && n->kind == FK_NONE) {
                tidy(u, t0);
                if (t0 == u->track && u->node > n0) u->node--;
                fl_ui_publish(u);
            }
        }
    }
    u->keys_down = 0;
}

static void kind_turn(FlUi *u, int d)
{
    FlTrack *tr = trk(u);
    FlNode *n = focused(u);
    if (!n) {   /* "+": the transform to add; turning adds it at once, so it is heard */
        if (tr->n >= FL_CHAIN) return;
        fl_node_init(&tr->chain[tr->n], u->add_kind);   /* (the last kind added; turning on goes on from it, on the new chip) */
        tr->n++;
    } else if (u->node == 0) {   /* the source: PAD or BEAT */
        const int k = d > 0 ? FK_BEAT : FK_PAD;
        if (k == n->kind) return;
        n->kind = (uint8_t)k;   /* (its steps and lanes kept; the values are the kind's) */
        n->p[1] = (int8_t)(k == FK_PAD ? 3 : 0); n->p[2] = 0; n->p[3] = 0;
        out_follow(u, u->track);
    } else {   /* a transform: its kind, or "-" before the first */
        int k = n->kind == FK_NONE ? FK_FIRST_XF - 1 : n->kind;
        k += d > 0 ? 1 : -1;
        if (k < FK_FIRST_XF) k = FK_NONE;
        if (k > FK_LAST_XF) k = FK_LAST_XF;
        if (k == n->kind) return;
        fl_node_init(n, k);
        if (k != FK_NONE) u->add_kind = k;
    }
    fl_ui_publish(u);
}

static void step_knob(FlUi *u, int k, int d)
{
    FlNode *src = source(u);
    FlStep *s;
    if (src->kind != FK_PAD) return;
    s = &src->u.step[u->cursor];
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

/* the black keys on a PAD, left to right: hotkeys, then the selected step in binary */
enum { BK_PREV, BK_NEXT, BK_BACK4, BK_FIRST, BK_ON4, BK_ALT, BK_CLEAR, BK_BIT8, BK_BIT4, BK_BIT2, BK_BIT1 };

static void cursor_move(FlUi *u, int d, int len)
{
    u->cursor = (int)fl_mod64((u->cursor < len ? u->cursor : 0) + d, len);
}

static void key(FlUi *u, int id, int down)
{
    FlNode *src = source(u);
    const int len = fl_pad_len(src);
    if (src->kind == FK_BEAT) {   /* a Beat: the white keys its 16 steps, the black keys its lanes */
        if (!down) return;
        if (id < 16) { if (id < len) { src->u.lane[clampi(src->p[1], 0, FL_LANES - 1)] ^= (uint16_t)(1u << id); fl_ui_publish(u); } }
        else if (id - 16 < FL_LANES) src->p[1] = (int8_t)(id - 16);
        return;
    }
    /* a Pad: the black keys pick the step, the white keys are its note (scale degrees 0..15); while any is held, the
     * knobs are the step's */
    if (!down) { if (u->keys_down > 0) u->keys_down--; return; }
    u->keys_down++;
    if (id < 16) {
        FlStep *s = &src->u.step[u->cursor];
        if (s->on && s->deg == id) s->on = 0;   /* its note again: a rest */
        else { s->on = 1; s->deg = (int8_t)id; }
        fl_ui_publish(u);
        return;
    }
    switch (id - 16) {
    case BK_PREV: cursor_move(u, -1, len); break;
    case BK_NEXT: cursor_move(u, 1, len); break;
    case BK_BACK4: cursor_move(u, -4, len); break;
    case BK_FIRST: u->cursor = 0; break;
    case BK_ON4: cursor_move(u, 4, len); break;
    case BK_ALT: {   /* alternation: the step's note and another, a cycle each */
        FlStep *s = &src->u.step[u->cursor];
        s->alt_on = !s->alt_on;
        if (s->alt_on) { s->on = 1; s->alt = (int8_t)(s->deg + 2); }
        fl_ui_publish(u);
        break; }
    case BK_CLEAR: {
        FlStep *s = &src->u.step[u->cursor];
        const int8_t deg = s->deg;
        memset(s, 0, sizeof *s);
        s->deg = deg; s->ratchet = 1; s->len = 1;
        fl_ui_publish(u);
        break; }
    default: u->cursor ^= 8 >> (id - 16 - BK_BIT8); break;   /* a bit of the step's number */
    }
}

int fl_ui_action(FlUi *u, const KAction *e)
{
    if (!u->active) {
        if (e->type == K_ACT_HOME_DOWN || (e->type == K_ACT_PAGE_GROUP_DOWN && e->a == K_GROUP_PATTERN)) {
            u->active = 1; u->swallow_home_up = e->type == K_ACT_HOME_DOWN;
            return 1;
        }
        if (e->type == K_ACT_PAGE_GROUP_UP && e->a == K_GROUP_PATTERN) return 1;
        if (e->type == K_ACT_HOME_UP && u->swallow_home_up) { u->swallow_home_up = 0; return 1; }
        return 0;
    }
    switch (e->type) {
    case K_ACT_KEY: key(u, e->a, e->b != 0); return 1;
    case K_ACT_KNOB_TURN: case K_ACT_PARAM_DELTA: {
        const int d = clampi(e->b, -8, 8);   /* (detents, or a delta) */
        FlNode *n = focused(u);
        if (!d) return 1;
        if (u->home_held && e->a == 0) {
            u->proj.bpm = (uint16_t)clampi(u->proj.bpm + d, 40, 300);
            if (u->sched) u->sched->bpm = u->proj.bpm;
            u->app->bpm = u->proj.bpm;
            return 1;
        }
        if (u->keys_down > 0 && source(u)->kind == FK_PAD) { step_knob(u, e->a, d); return 1; }
        if (n) {
            fl_param_delta(n, e->a, d);
            fl_ui_publish(u);
        }
        return 1;
    }
    case K_ACT_SELECT_DELTA: focus_move(u, e->a); return 1;
    case K_ACT_TYPE_DELTA: kind_turn(u, e->a); return 1;
    case K_ACT_PLAY:
        if (u->sched) u->sched->playing = !u->sched->playing;
        return 1;
    case K_ACT_OCTAVE_DELTA:
        if (source(u)->kind == FK_PAD) { fl_param_delta(source(u), 1, e->a); fl_ui_publish(u); }
        return 1;
    case K_ACT_HOME_DOWN: u->home_held = 1; return 1;
    case K_ACT_HOME_UP: u->home_held = 0; return 1;
    case K_ACT_PAGE_GROUP_DOWN:
        if (e->a == K_GROUP_PATTERN) return 1;
        u->active = 0;   /* a sound page: Fune's, for this track */
        u->app->track = u->track < K_TRACKS ? u->track : 0;
        return 0;
    case K_ACT_PAGE_GROUP_UP: return e->a != K_GROUP_PATTERN ? 0 : 1;
    case K_ACT_MASTER_DELTA: return 0;
    case K_ACT_SOUND_DELTA:   /* PRESETS: the track's sound, Fune's */
        u->app->track = u->track < K_TRACKS ? u->track : 0;
        return 0;
    default: return 1;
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

static void chip_label(const FlNode *n, char *b, int len)
{
    char v[16];
    switch (n->kind) {
    case FK_FAST: case FK_SLOW: case FK_PLY: case FK_LATE: case FK_DEGRADE:
        fl_param_text(n, 0, v, sizeof v);
        snprintf(b, (size_t)len, "%s %s", n->kind == FK_DEGRADE ? "DGRD" : fl_kind_name(n->kind), v);
        break;
    case FK_EUCLID: snprintf(b, (size_t)len, "E(%d,%d)", n->p[0], n->p[1]); break;
    case FK_EVERY: snprintf(b, (size_t)len, "EVERY %d", n->p[0]); break;
    case FK_PAD: snprintf(b, (size_t)len, "PAD %d", fl_pad_len(n)); break;
    case FK_BEAT: snprintf(b, (size_t)len, "BEAT %d", fl_pad_len(n)); break;
    default: snprintf(b, (size_t)len, "%s", fl_kind_name(n->kind)); break;
    }
}

static void draw_header(FlUi *u, double pos)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char b[32];
    g_fill(c, 0, 0, W, HEAD_H, t->surf);
    g_text(c, 6, 2, GF_S, "FLOW", t->theme);
    if (pos >= 0) {
        const int beat = (int)fl_floor((pos - fl_floor(pos)) * 4.0);
        int i;
        snprintf(b, sizeof b, "%ld", (long)fl_floor(pos) + 1);
        g_text(c, 52, 2, GF_S, b, t->text);
        for (i = 0; i < 4; i++) g_rrect(c, 84 + i * 9, 6, 6, 6, 3, i == beat ? t->accent : k_mix(t->surf, t->text, 25));
    } else g_text(c, 52, 2, GF_S, "STOP", t->dim);
    snprintf(b, sizeof b, "%d BPM", u->proj.bpm);
    g_text(c, W - 6 - g_text_w(GF_S, b), 2, GF_S, b, u->home_held ? t->accent : t->text);
    if (u->compile_failed) g_text(c, 130, 2, GF_S, "FULL", t->rec);
}

static void draw_columns(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    int tr;
    for (tr = 0; tr < FL_TRACKS; tr++) {
        const FlTrack *T = &u->proj.track[tr];
        const int x = 4 + tr * 59, w = 55, here = tr == u->track;
        const uint32_t hue = track_hue(tr);
        int first = 0, i, slots = T->n < FL_CHAIN ? T->n + 1 : T->n;
        g_rrect(c, x, COL_Y, w, 13, 3, here ? hue : k_mix(t->bg, hue, 45));
        {
            char b[24];
            const char *eng = tr < K_TRACKS ? k_engine_at(u->app->sound[tr])->name : "-";
            snprintf(b, sizeof b, "%d %s", tr + 1, eng);
            g_pix5(c, x + 4, COL_Y + 3, b, here ? t->ink : t->text, 1);
        }
        if (here && u->node >= CHIPS_SHOWN) first = u->node - CHIPS_SHOWN + 1;
        for (i = first; i < slots && i < first + CHIPS_SHOWN; i++) {
            const int y = CHIP_Y + (i - first) * CHIP_DY, foc = here && i == u->node;
            char b[24];
            if (i < T->n) {
                const FlNode *n = &T->chain[i];
                const int src = i == 0;
                chip_label(n, b, sizeof b);
                g_rrect(c, x, y, w, CHIP_H, 3, foc ? t->sel : src ? k_mix(t->surf, hue, 18) : t->surf);
                if (foc) g_rrect_frame(c, x, y, w, CHIP_H, 3, t->accent, t->sel);
                g_pix5(c, x + 4, y + 2, b, n->kind == FK_NONE ? t->dim : t->text, 1);
                if (i < T->n - 1 || i < slots - 1) g_fill(c, x + w / 2, y + CHIP_H, 1, CHIP_DY - CHIP_H, t->line);
            } else {   /* "+" */
                if (foc) g_rrect_frame(c, x, y, w, CHIP_H, 3, t->accent, t->bg);
                g_pix5(c, x + 4, y + 2, foc ? "+ ALGO" : "+", foc ? t->accent : t->dim, 1);
            }
        }
        if (first > 0) g_pix5(c, x + w - 8, CHIP_Y - 8, "-", t->dim, 1);
    }
}

int fl_ui_key_level(FlUi *u, int id)
{
    enum { FULL = 64 };
    const FlNode *src = source(u);
    const int len = fl_pad_len(src);
    if (!u->active) return -1;
    if (src->kind == FK_BEAT) {
        const int lane = clampi(src->p[1], 0, FL_LANES - 1);
        if (id < 16) {   /* a step: lit when on; the step playing turned over */
            const double pos = u->sched ? fl_sched_shown(u->sched) : -1;
            const int on = id < len && ((src->u.lane[lane] >> id) & 1u);
            const int play = pos >= 0 && len > 0 ? (int)fl_floor((pos - fl_floor(pos)) * len) : -1;
            if (id >= len) return 0;
            return id == play ? (on ? 0 : FULL) : on ? FULL : 0;
        }
        return id - 16 == lane ? FULL / 2 : 0;   /* the lane in hand (half: a choice, not a step) */
    }
    {   /* a Pad: the white keys the selected step's note (its alternate at half), the black keys its number in binary */
        const FlStep *s = &src->u.step[u->cursor];
        if (id < 16) return s->on && s->deg == id ? FULL : s->on && s->alt_on && s->alt == id ? FULL / 2 : 0;
        id -= 16;
        if (id >= BK_BIT8) return (u->cursor & (8 >> (id - BK_BIT8))) ? FULL : 0;
        if (id == BK_ALT) return s->on && s->alt_on ? FULL / 2 : 0;
        return 0;
    }
}

static void draw_grid(FlUi *u, double pos)
{
    static const char *const lanes[FL_LANES] = {"BD", "SD", "CH", "OH", "CP", "LT", "HT", "RIM"};
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    const FlNode *src = source(u);
    const int len = fl_pad_len(src), cw = 14, x0 = (W - 16 * cw) / 2, y = GRID_Y + 12, h = 24;
    const uint32_t hue = track_hue(u->track);
    int play = -1, i, held_to = -1;
    char b[32];
    if (pos >= 0 && len > 0) play = (int)fl_floor((pos - fl_floor(pos)) * len);
    if (src->kind == FK_BEAT) snprintf(b, sizeof b, "BEAT  LANE %s", lanes[clampi(src->p[1], 0, FL_LANES - 1)]);
    else snprintf(b, sizeof b, "PAD  %s %s%d", fl_scale_name(src->p[2]), "", src->p[1]);
    g_pix5(c, x0, GRID_Y, b, t->mid, 1);
    if (src->kind == FK_PAD) { snprintf(b, sizeof b, "STEP %d", u->cursor + 1); g_pix5(c, W - x0 - g_pix5_w(b, 1), GRID_Y, b, t->accent, 1); }
    for (i = 0; i < 16; i++) {
        const int x = x0 + i * cw, inside = i < len;
        uint32_t face = inside ? t->surf : k_mix(t->bg, t->surf, 30);
        int on = 0;
        if (src->kind == FK_BEAT) on = inside && ((src->u.lane[clampi(src->p[1], 0, FL_LANES - 1)] >> i) & 1u);
        else on = inside && src->u.step[i].on;
        if (src->kind == FK_PAD && i <= held_to) face = k_mix(t->surf, hue, 35);   /* held over by an earlier step's @ */
        if (on) face = hue;
        if (src->kind == FK_PAD && on && src->u.step[i].chance) face = k_mix(t->surf, hue, 100 - 22 * src->u.step[i].chance);
        g_rrect(c, x + 1, y, cw - 2, h, 2, face);
        if (src->kind == FK_BEAT && inside) {   /* the other lanes, faint dots */
            int l, dots = 0;
            for (l = 0; l < FL_LANES; l++) if (l != src->p[1] && ((src->u.lane[l] >> i) & 1u)) dots++;
            if (dots) g_fill(c, x + cw / 2 - 1, y + h - 5, 2, 2, on ? t->ink : t->mid);
        }
        if (src->kind == FK_PAD && on) {
            const FlStep *s = &src->u.step[i];
            snprintf(b, sizeof b, "%d", s->deg);
            g_pix5(c, x + (cw - g_pix5_w(b, 1)) / 2, y + 4, b, t->ink, 1);
            if (s->ratchet > 1) { int r; for (r = 0; r < s->ratchet; r++) g_fill(c, x + 3 + r * 2, y + h - 6, 1, 3, t->ink); }
            if (s->alt_on) g_pix5(c, x + (cw - 5) / 2, y + 12, "*", t->ink, 1);
            if (s->len > 1) held_to = i + s->len - 1;
        }
        if (i == play) g_rrect_frame(c, x, y - 2, cw, h + 4, 3, t->text, face);
        if (src->kind == FK_PAD && i == u->cursor) g_fill(c, x + 1, y + h + 2, cw - 2, 2, t->accent);   /* (the selected step) */
        if (i % 4 == 0) g_fill(c, x + 1, y - 4, cw * 4 - 2, 1, t->line);   /* (the beats) */
    }
}

static void draw_code(FlUi *u)
{
    GCanvas *c = u->cv;
    const KTheme *t = &u->th;
    char code[256], line[64];
    const int n = fl_track_code(trk(u), code, sizeof code), x = 6, wmax = W - 12;
    int at = 0, row;
    const int lh = g_text_h(GF_S) + 1;
    g_fill(c, 0, CODE_Y - 3, W, CODE_LINES * lh + 5, k_mix(t->bg, t->surf, 50));
    (void)n;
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
    const FlNode *n = focused(u), *src = source(u);
    int k;
    for (k = 0; k < 4; k++) {
        const int x = 4 + k * 59, w = 55;
        char name[16] = "", val[24] = "";
        if (u->home_held) {
            if (k == 0) { snprintf(name, sizeof name, "TEMPO"); snprintf(val, sizeof val, "%d", u->proj.bpm); }
        } else if (u->keys_down > 0 && src->kind == FK_PAD) {
            const FlStep *s = &src->u.step[u->cursor];
            snprintf(name, sizeof name, "%s", k == 0 && s->alt_on ? "ALT NOTE" : step_names[k]);
            if (k == 0) {
                const FlOut o = {0, 0, (uint8_t)src->p[2], (uint8_t)src->p[3], (uint8_t)src->p[1]};
                const FVal v = {s->alt_on ? s->alt : s->deg, FV_DEGREE, 100};
                char nm[8];
                fl_val_str((FVal){(int16_t)fl_out_note(&o, v), FV_NOTE, 100}, nm, sizeof nm);
                snprintf(val, sizeof val, "%d %s", s->alt_on ? s->alt : s->deg, nm);
            } else if (k == 1) snprintf(val, sizeof val, "x%d", s->ratchet);
            else if (k == 2) snprintf(val, sizeof val, "%d", s->len);
            else snprintf(val, sizeof val, "%s", chance[s->chance & 3]);
        } else if (n && k < fl_param_count(n)) {
            snprintf(name, sizeof name, "%s", fl_param_name(n, k));
            fl_param_text(n, k, val, sizeof val);
        }
        g_rrect(c, x, CARD_Y, w, CARD_H, 4, name[0] ? t->surf : k_mix(t->bg, t->surf, 40));
        if (name[0]) {
            g_pix5(c, x + 4, CARD_Y + 6, name, t->mid, 1);
            text_fit(c, x + 4, CARD_Y + 24, w - 8, GF_M, val, t->text);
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
    draw_columns(u);
    draw_grid(u, pos);
    draw_code(u);
    draw_cards(u);
    return pos >= 0;
}
