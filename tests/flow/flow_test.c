/* SPDX-License-Identifier: MPL-2.0
 * flowwave's host tests: the short code text plays the same events as the steps written out; the scheduler's notes land
 * where the pattern says; an edit lands at the next cycle, not before. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fl_pat.h"
#include "fl_mini.h"
#include "fl_graph.h"
#include "fl_sched.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 12345;
static int rnd(int n) { rng = rng * 1664525u + 1013904223u; return (int)((rng >> 8) % (uint32_t)n); }

/* the steps written out one by one, as a reference */
static void long_text(const FlNode *n, char *b, int len, int *flags)
{
    int i, at = 0;
    const int steps = fl_pad_len(n);
    b[0] = 0;
    *flags = n->kind == FK_BEAT ? FL_MINI_DRUMS : 0;
    if (n->kind == FK_PAD) {
        for (i = 0; i < steps;) {
            const FlStep *s = &n->u.step[i];
            int w = s->on ? s->len : 1;
            if (w > steps - i) w = steps - i;
            if (s->on) {
                if (s->alt_on) at += snprintf(b + at, (size_t)(len - at), "%s<%d %d>", i ? " " : "", s->deg, s->alt);
                else at += snprintf(b + at, (size_t)(len - at), "%s%d", i ? " " : "", s->deg);
                if (s->ratchet > 1) at += snprintf(b + at, (size_t)(len - at), "*%d", s->ratchet);
                if (w > 1) at += snprintf(b + at, (size_t)(len - at), "@%d", w);
            } else at += snprintf(b + at, (size_t)(len - at), "%s~", i ? " " : "");
            i += w;
        }
    } else {
        int l, any = 0;
        for (l = 0; l < FL_LANES; l++) {
            if (!(n->u.lane[l] & ((1u << steps) - 1u))) continue;
            at += snprintf(b + at, (size_t)(len - at), "%s", any ? ", " : "");
            any = 1;
            for (i = 0; i < steps; i++) at += snprintf(b + at, (size_t)(len - at), "%s%s", i ? " " : "", (n->u.lane[l] >> i) & 1u ? fl_mini_drum_name(l) : "~");
        }
        if (!any) snprintf(b, (size_t)len, "~");
    }
}

static FPool pa, pb;
static FHap ha[2048], hb[2048];

static int hap_cmp(const void *x, const void *y)
{
    const FHap *a = x, *b = y;
    int c = fr_cmp(a->part.b, b->part.b);
    if (c) return c;
    if ((c = fr_cmp(a->part.e, b->part.e))) return c;
    if ((c = fr_cmp(a->whole.b, b->whole.b))) return c;
    if ((c = fr_cmp(a->whole.e, b->whole.e))) return c;
    return a->v.n - b->v.n;
}

static int same_events(const char *s1, const char *s2, int flags)
{
    FArena a = {ha, 0, 2048, 0}, b = {hb, 0, 2048, 0};
    const FSpan sp = {fr_int(0), fr_int(4)};
    const char *err;
    int r1, r2, i;
    fl_pool_reset(&pa); fl_pool_reset(&pb);
    r1 = fl_mini_ex(&pa, s1, flags, &err);
    r2 = fl_mini_ex(&pb, s2, flags, &err);
    if (r1 < 0 || r2 < 0) { printf("  parse: %s | %s\n", s1, s2); return 0; }
    fl_query(&pa, r1, sp, &a); fl_query(&pb, r2, sp, &b);
    if (a.n != b.n) return 0;
    qsort(ha, (size_t)a.n, sizeof *ha, hap_cmp); qsort(hb, (size_t)b.n, sizeof *hb, hap_cmp);
    for (i = 0; i < a.n; i++)
        if (hap_cmp(&ha[i], &hb[i]) || ha[i].v.kind != hb[i].v.kind) return 0;
    return 1;
}

static void test_short_text(void)
{
    int k;
    for (k = 0; k < 2000; k++) {
        FlNode n;
        char s1[1024], s2[1024];
        int f1, f2, i;
        fl_node_init(&n, rnd(3) ? FK_PAD : FK_BEAT);
        n.p[0] = (int8_t)(rnd(4) ? 16 : 1 + rnd(16));
        if (n.kind == FK_PAD) {
            const int period = 1 + rnd(8), dense = 1 + rnd(4);
            for (i = 0; i < FL_STEPS; i++) {
                FlStep *s = &n.u.step[i];
                if (i >= period && rnd(3)) { *s = n.u.step[i % period]; continue; }   /* (repeats, to compress) */
                s->on = rnd(dense) == 0;
                s->deg = (int8_t)(rnd(15) - 3);
                s->ratchet = (uint8_t)(rnd(5) ? 1 : 2 + rnd(3));
                s->len = (uint8_t)(rnd(6) ? 1 : 2 + rnd(3));
                s->alt_on = (uint8_t)(rnd(8) == 0);
                s->alt = (int8_t)rnd(7);
                s->chance = 0;   /* (a '?' is seeded by its place in the text: the short and the long forms differ there) */
            }
        } else {
            int l;
            for (l = 0; l < FL_LANES; l++) {
                const int per = 1 << rnd(5);
                uint16_t bits = (uint16_t)rnd(1 << per);
                for (i = per; i < 16; i++) bits |= (uint16_t)(((bits >> (i % per)) & 1u) << i);
                n.u.lane[l] = rnd(3) ? bits : 0;
            }
        }
        fl_source_mini(&n, s1, sizeof s1, &f1);
        long_text(&n, s2, sizeof s2, &f2);
        CHECK(same_events(s1, s2, f1), "short text differs:\n  %s\n  %s", s1, s2);
        if (fails > 5) return;
    }
}

/* ---- the scheduler ---- */

typedef struct { int n_on[FL_TRACKS], n_off[FL_TRACKS]; uint64_t first_on[FL_TRACKS]; uint64_t *frame; int notes[64]; int nn; } Count;
static FlSched sch;
static void count_note(void *ctx, int t, int note, int vel, int on)
{
    Count *c = ctx;
    const uint64_t now_frame = sch.firing;
    (void)vel;
    if (on) { if (!c->n_on[t]) c->first_on[t] = now_frame; c->n_on[t]++; if (t == 1 && c->nn < 64) c->notes[c->nn++] = note; }
    else c->n_off[t]++;
}
static void render(void *ctx, uint32_t off, uint32_t n) { (void)ctx; (void)off; (void)n; }

static FlProject proj;

static void run(FlSched *s, uint32_t frames)   /* in blocks of 500 frames (96000 a cycle at 120 BPM and 48 kHz: 192 of them) */
{
    uint32_t done = 0;
    while (done < frames) { fl_sched_pump(s, NULL); fl_sched_block(s, 500, render, NULL); done += 500; }
}

static void test_sched(void)
{
    Count c;
    memset(&c, 0, sizeof c);
    fl_project_init(&proj);
    fl_sched_init(&sch, 48000, count_note, &c);
    CHECK(fl_sched_publish(&sch, &proj, NULL) == 0, "compile");
    sch.playing = 1;
    run(&sch, 96000 - 500);   /* 120 BPM: a cycle is 2 s, 96000 frames: everything of cycle 0 */
    CHECK(c.n_on[0] == 14, "drums: %d hits, want 4 + 2 + 8", c.n_on[0]);
    CHECK(c.n_on[1] == 4, "bass: %d notes, want 4", c.n_on[1]);
    CHECK(c.n_off[1] == 4, "bass: %d offs", c.n_off[1]);
    CHECK(c.nn == 4 && c.notes[0] == 36 && c.notes[1] == 40 && c.notes[2] == 43 && c.notes[3] == 41,
          "bass notes %d %d %d %d, want C2 E2 G2 F2 (36 40 43 41)", c.notes[0], c.notes[1], c.notes[2], c.notes[3]);
    CHECK(c.n_on[2] == 0 && c.n_on[3] == 0, "empty tracks played");
    /* an edit mid-cycle: the bass goes to every step; it is heard from the next cycle, not now */
    {
        int i;
        for (i = 0; i < 16; i++) proj.track[1].chain[0].u.step[i].on = 1;
        run(&sch, 500);   /* (to 96000: the end of cycle 0) */
        memset(&c, 0, sizeof c);
        CHECK(fl_sched_publish(&sch, &proj, NULL) == 0, "compile 2");
        CHECK(sch.pending >= 0, "the edit waits for the cycle");
        run(&sch, 48000);   /* half of cycle 1 */
        CHECK(c.n_on[1] == 8, "after the edit, half a cycle: %d bass notes, want 8", c.n_on[1]);
    }
    /* timing: the first hit of a cycle on its frame (within a slice of 32) */
    {
        Count d;
        memset(&d, 0, sizeof d);
        fl_sched_init(&sch, 48000, count_note, &d);
        fl_sched_publish(&sch, &proj, NULL);
        sch.playing = 1;
        run(&sch, 96000 * 2);
        CHECK(d.n_on[0] == 28, "two cycles: %d hits", d.n_on[0]);
        CHECK(d.first_on[0] < 32, "the first hit at frame %llu", (unsigned long long)d.first_on[0]);
        sch.playing = 0;
        run(&sch, 500);
        CHECK(d.n_off[1] == d.n_on[1], "stopped: %d offs for %d ons", d.n_off[1], d.n_on[1]);
    }
}

static void test_code(void)
{
    char b[256];
    FlTrack t;
    memset(&t, 0, sizeof t);
    fl_node_init(&t.chain[0], FK_PAD);
    t.chain[0].u.step[0].on = 1;
    t.chain[0].u.step[8].on = 1; t.chain[0].u.step[8].deg = 4;
    fl_node_init(&t.chain[1], FK_FAST);
    fl_node_init(&t.chain[2], FK_EVERY);
    t.n = 3;
    fl_track_code(&t, b, sizeof b);
    CHECK(!strcmp(b, "n(\"0 ~@7 4 ~@7\").scale(\"C3:major\").fast(2).firstOf(4, x => x.rev())"), "code: %s", b);
}

int main(void)
{
    test_code();
    test_short_text();
    test_sched();
    printf(fails ? "flow_test: %d failed\n" : "flow_test: ok\n", fails);
    return fails != 0;
}
