/* SPDX-License-Identifier: MPL-2.0
 * flowwave: a project as bytes (fl_save.h) */
#include <string.h>
#include "fl_save.h"

uint32_t fl_crc32_add(uint32_t c, const uint8_t *b, uint32_t n)
{
    uint32_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= b[i];
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return c;
}

/* ---- writing ---- */

static void out(FlSink *s, const uint8_t *b, uint32_t n)
{
    s->crc = fl_crc32_add(s->crc, b, n);
    s->n += n;
    if (s->put) s->put(s->ctx, b, n);
}
static void w8(FlSink *s, int v) { const uint8_t b = (uint8_t)v; out(s, &b, 1); }
static void w16(FlSink *s, unsigned v) { const uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; out(s, b, 2); }

enum { SF_ON = 1, SF_DEG = 2, SF_RLC = 4, SF_COND = 8, SF_CHORD = 16, SF_LOCKS = 32, SF_EX = 64 };

static int step_fields(const FlStep *st)
{
    int f = 0, k;
    if (st->on) f |= SF_ON;
    if (st->deg) f |= SF_DEG;
    if (st->ratchet != 1 || st->len != 1 || st->chance) f |= SF_RLC;
    if (st->cond) f |= SF_COND;
    if (st->chord[0] != FL_NO_NOTE || st->chord[1] != FL_NO_NOTE) f |= SF_CHORD;
    for (k = 0; k < FL_LOCKS; k++) if (st->lk[k] != FL_LOCK_NONE) f |= SF_LOCKS;
    if (st->ex) f |= SF_EX;
    return f;
}

static int piece_kept(const FlPiece *pc)
{
    int i;
    if (pc->len != FL_STEPS) return 1;
    for (i = 0; i < FL_LANES; i++) if (pc->lane[i]) return 1;
    for (i = 0; i < FL_STEPS; i++) if (step_fields(&pc->step[i])) return 1;
    return 0;
}

static void put_piece(FlSink *s, const FlPiece *pc)
{
    unsigned mask = 0;
    int i, k, lanes = 0;
    w8(s, pc->len);
    for (i = 0; i < FL_LANES; i++) if (pc->lane[i]) lanes |= 1 << i;
    w8(s, lanes);
    for (i = 0; i < FL_LANES; i++) if (pc->lane[i]) w16(s, pc->lane[i]);
    for (i = 0; i < FL_STEPS; i++) if (step_fields(&pc->step[i])) mask |= 1u << i;
    w16(s, mask);
    for (i = 0; i < FL_STEPS; i++) {
        const FlStep *st = &pc->step[i];
        const int f = step_fields(st);
        if (!f) continue;
        w8(s, f);
        if (f & SF_DEG) w8(s, st->deg);
        if (f & SF_RLC) w8(s, ((st->ratchet - 1) & 3) | ((st->len - 1) & 3) << 2 | (st->chance & 3) << 4 | ((st->len - 1) >> 2 & 3) << 6);   /* (len's high bits last: 1..4 as before) */
        if (f & SF_COND) w8(s, st->cond);
        if (f & SF_CHORD) { w8(s, st->chord[0]); w8(s, st->chord[1]); }
        if (f & SF_LOCKS) {
            int m = 0;
            for (k = 0; k < FL_LOCKS; k++) if (st->lk[k] != FL_LOCK_NONE) m |= 1 << k;
            w8(s, m);
            for (k = 0; k < FL_LOCKS; k++) if (st->lk[k] != FL_LOCK_NONE) w8(s, st->lk[k]);
        }
        if (f & SF_EX) w8(s, st->ex);
    }
}

uint32_t fl_save(const FlProject *p, FlSink *s)
{
    int i, k, used = 0;
    uint8_t crc[4];
    uint32_t c;
    s->n = 0;
    s->crc = 0xFFFFFFFFu;
    out(s, (const uint8_t *)FL_SAVE_MAGIC, 4);
    w8(s, FL_SAVE_VERSION);
    w8(s, FL_LINES);
    w16(s, 0);
    /* the project */
    w16(s, p->bpm);
    w8(s, p->perf_lines);
    for (i = 0; i < FL_PERF_N; i++) w8(s, p->perf_every[i]);
    for (i = 0; i < FL_LINES; i++) w8(s, p->hold[i]);
    w8(s, p->song_on);
    w8(s, p->nsong);
    for (i = 0; i < p->nsong && i < FL_SONG; i++) { w8(s, p->song[i].scene); w8(s, p->song[i].bars); }
    for (i = 0; i < FL_SCENES; i++) if (p->scene[i].used) used |= 1 << i;
    w8(s, used);
    for (i = 0; i < FL_SCENES; i++) {
        if (!p->scene[i].used) continue;
        w8(s, p->scene[i].mute);
        for (k = 0; k < FL_LINES; k++) w8(s, p->scene[i].hold[k]);
    }
    /* the lines */
    for (i = 0; i < FL_LINES; i++) {
        const FlLine *l = &p->line[i];
        int pieces = 0;
        w8(s, l->kind); w8(s, l->inst); w8(s, l->oct); w8(s, l->scale); w8(s, l->key); w8(s, l->mute); w8(s, l->level);
        w8(s, l->nchain);
        for (k = 0; k < l->nchain && k < FL_CHAIN; k++) w8(s, l->chain[k]);
        w8(s, l->nxf);
        for (k = 0; k < l->nxf && k < FL_XF; k++) {
            int j;
            w8(s, l->xf[k].kind);
            for (j = 0; j < FL_PARAMS; j++) w8(s, l->xf[k].p[j]);
        }
        for (k = 0; k < FL_PIECES; k++) if (piece_kept(&l->piece[k])) pieces |= 1 << k;
        w8(s, pieces);
        for (k = 0; k < FL_PIECES; k++) if (pieces >> k & 1) put_piece(s, &l->piece[k]);
    }
    c = ~s->crc;
    crc[0] = (uint8_t)c; crc[1] = (uint8_t)(c >> 8); crc[2] = (uint8_t)(c >> 16); crc[3] = (uint8_t)(c >> 24);
    s->n += 4;
    if (s->put) s->put(s->ctx, crc, 4);
    return s->n;
}

uint32_t fl_save_print(const FlProject *p)
{
    FlSink s;
    memset(&s, 0, sizeof s);
    fl_save(p, &s);
    return s.crc ^ (s.n << 20);
}

/* ---- reading ---- */

typedef struct {
    const FlSource *src;
    uint32_t at, end;          /* the next byte; the body's end (before the CRC) */
    uint8_t b[64];
    uint32_t b_at, b_n;        /* what b holds */
    int err;
} Rd;

static int r8(Rd *r)
{
    if (r->err) return 0;
    if (r->at >= r->end) { r->err = FL_LOAD_ERR_SHORT; return 0; }
    if (r->at < r->b_at || r->at >= r->b_at + r->b_n) {
        const uint32_t n = r->end - r->at < sizeof r->b ? r->end - r->at : (uint32_t)sizeof r->b;
        if (r->src->get(r->src->ctx, r->at, r->b, n)) { r->err = FL_LOAD_ERR_READ; return 0; }
        r->b_at = r->at; r->b_n = n;
    }
    return r->b[r->at++ - r->b_at];
}
static int rs8(Rd *r) { return (int8_t)(uint8_t)r8(r); }
static unsigned r16(Rd *r) { const unsigned lo = (unsigned)r8(r); return lo | (unsigned)r8(r) << 8; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static uint8_t hold_ok(int v) { return (uint8_t)(v < FL_PIECES ? v : FL_HOLD_NONE); }

static void get_piece(Rd *r, FlPiece *pc)
{
    unsigned mask;
    int i, k, lanes;
    fl_piece_init(pc);
    pc->len = (uint8_t)clampi(r8(r), 1, FL_STEPS);
    lanes = r8(r);
    for (i = 0; i < FL_LANES; i++) if (lanes >> i & 1) pc->lane[i] = (uint16_t)r16(r);
    mask = r16(r);
    for (i = 0; i < FL_STEPS; i++) {
        FlStep *st = &pc->step[i];
        int f;
        if (!(mask >> i & 1u)) continue;
        f = r8(r);
        st->on = (uint8_t)(f & SF_ON ? 1 : 0);
        if (f & SF_DEG) st->deg = (int8_t)clampi(rs8(r), -24, 48);
        if (f & SF_RLC) {
            const int v = r8(r);
            st->ratchet = (uint8_t)((v & 3) + 1); st->len = (uint8_t)(((v >> 2 & 3) | (v >> 6 & 3) << 2) + 1); st->chance = (uint8_t)(v >> 4 & 3);
        }
        if (f & SF_COND) st->cond = (uint8_t)clampi(r8(r), 0, FL_CONDS - 1);
        if (f & SF_CHORD) {
            for (k = 0; k < FL_CHORD; k++) {
                const int c = rs8(r);
                st->chord[k] = (int8_t)(c == FL_NO_NOTE ? FL_NO_NOTE : clampi(c, -24, 48));
            }
        }
        if (f & SF_LOCKS) {
            const int m = r8(r);
            for (k = 0; k < FL_LOCKS; k++) if (m >> k & 1) st->lk[k] = (uint8_t)clampi(r8(r), 0, 200);
        }
        if (f & SF_EX) {
            st->ex = (uint8_t)r8(r);
            fl_step_set_vel(st, clampi(fl_step_vel(st), 0, FL_VELS - 1));
            fl_step_set_nudge(st, clampi(fl_step_nudge(st), -3, 3));
        }
    }
}

int fl_check(const FlSource *src)
{
    uint8_t b[64];
    uint32_t off, n, c = 0xFFFFFFFFu, want;
    if (src->len < 12) return FL_LOAD_ERR_SHORT;
    if (src->get(src->ctx, 0, b, 8)) return FL_LOAD_ERR_READ;
    if (memcmp(b, FL_SAVE_MAGIC, 4)) return FL_LOAD_ERR_MAGIC;
    if (b[4] < 1 || b[4] > FL_SAVE_VERSION || b[5] != FL_LINES) return FL_LOAD_ERR_VERSION;
    for (off = 0; off < src->len - 4; off += n) {
        n = src->len - 4 - off < sizeof b ? src->len - 4 - off : (uint32_t)sizeof b;
        if (src->get(src->ctx, off, b, n)) return FL_LOAD_ERR_READ;
        c = fl_crc32_add(c, b, n);
    }
    if (src->get(src->ctx, src->len - 4, b, 4)) return FL_LOAD_ERR_READ;
    want = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    return ~c == want ? FL_LOAD_OK : FL_LOAD_ERR_CRC;
}

int fl_load(FlProject *p, const FlSource *src)
{
    Rd r;
    int i, k, rc, used;
    uint8_t ver = 1;
    if ((rc = fl_check(src)) != FL_LOAD_OK) return rc;
    if (src->get(src->ctx, 4, &ver, 1)) return FL_LOAD_ERR_READ;
    memset(&r, 0, sizeof r);
    r.src = src; r.at = 8; r.end = src->len - 4;
    fl_project_init(p);
    p->bpm = (uint16_t)clampi((int)r16(&r), 40, 300);
    p->perf_lines = (uint8_t)r8(&r);
    for (i = 0; i < FL_PERF_N; i++) p->perf_every[i] = (uint8_t)clampi(r8(&r), 0, 16);
    for (i = 0; i < FL_LINES; i++) p->hold[i] = hold_ok(r8(&r));
    p->song_on = (uint8_t)(r8(&r) ? 1 : 0);
    p->nsong = (uint8_t)clampi(r8(&r), 0, FL_SONG);
    for (i = 0; i < p->nsong; i++) {
        p->song[i].scene = (uint8_t)clampi(r8(&r), 0, FL_SCENES - 1);
        p->song[i].bars = (uint8_t)clampi(r8(&r), 1, 64);
    }
    used = r8(&r);
    for (i = 0; i < FL_SCENES; i++) {
        if (!(used >> i & 1)) continue;
        p->scene[i].used = 1;
        p->scene[i].mute = (uint8_t)r8(&r);
        for (k = 0; k < FL_LINES; k++) p->scene[i].hold[k] = hold_ok(r8(&r));
    }
    for (i = 0; i < FL_LINES && !r.err; i++) {
        FlLine *l = &p->line[i];
        int kind = r8(&r), pieces;
        fl_line_init(l, kind == FK_BEAT || kind == FK_CHORD ? kind : FK_PAD, clampi(r8(&r), 0, FL_INSTR - 1));
        l->oct = (int8_t)clampi(rs8(&r), 0, 7);
        l->scale = (int8_t)clampi(rs8(&r), 0, fl_scale_count() - 1);
        l->key = (int8_t)clampi(rs8(&r), 0, 11);
        l->mute = (uint8_t)(r8(&r) ? 1 : 0);
        if (ver >= 2) l->level = (uint8_t)clampi(r8(&r), 0, 100);
        l->nchain = (uint8_t)clampi(r8(&r), 1, FL_CHAIN);
        for (k = 0; k < l->nchain; k++) l->chain[k] = (uint8_t)clampi(r8(&r), 0, FL_PIECES - 1);
        l->nxf = (uint8_t)clampi(r8(&r), 0, FL_XF);
        for (k = 0; k < l->nxf; k++) {
            FlXf *x = &l->xf[k];
            const int xk = r8(&r);
            int j;
            fl_xf_init(x, xk >= FK_FIRST_XF && xk <= FK_LAST_XF ? xk : FK_FAST);
            for (j = 0; j < FL_PARAMS; j++) x->p[j] = (int8_t)rs8(&r);
            for (j = 0; j < fl_xf_param_count(x); j++) fl_xf_param_delta(x, j, 0);   /* (into its range) */
        }
        pieces = r8(&r);
        for (k = 0; k < FL_PIECES; k++) if (pieces >> k & 1) get_piece(&r, &l->piece[k]);
    }
    return r.err;
}

typedef struct { const uint8_t *b; uint32_t n; } Mem;
static int mem_get(void *ctx, uint32_t off, uint8_t *b, uint32_t n)
{
    const Mem *m = (const Mem *)ctx;
    if (off > m->n || n > m->n - off) return -1;
    memcpy(b, m->b + off, n);
    return 0;
}
int fl_load_mem(FlProject *p, const uint8_t *b, uint32_t n)
{
    Mem m = {b, n};
    FlSource s = {mem_get, &m, n};
    return fl_load(p, &s);
}
