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
#include "fl_save.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 12345;
static int rnd(int n) { rng = rng * 1664525u + 1013904223u; return (int)((rng >> 8) % (uint32_t)n); }

/* the steps written out one by one, as a reference */
static void long_text(const FlLine *l, const FlPiece *n, char *b, int len, int *flags)
{
    int i, at = 0;
    const int steps = n->len;
    b[0] = 0;
    *flags = l->kind == FK_BEAT ? FL_MINI_DRUMS : 0;
    if (l->kind == FK_PAD) {
        for (i = 0; i < steps;) {
            const FlStep *s = &n->step[i];
            int w = s->on ? s->len : 1;
            if (w > steps - i) w = steps - i;
            if (s->on) {
                char core[48];
                int c = 0;
                if (s->chord[0] != FL_NO_NOTE) c = snprintf(core, sizeof core, "[%d,%d]", s->deg, s->chord[0]);
                else c = snprintf(core, sizeof core, "%d", s->deg);
                if (s->ratchet > 1) snprintf(core + c, sizeof core - (size_t)c, "*%d", s->ratchet);
                if (s->cond == 1) at += snprintf(b + at, (size_t)(len - at), "%s<%s ~>", i ? " " : "", core);        /* 1:2 */
                else if (s->cond == 15) at += snprintf(b + at, (size_t)(len - at), "%s<%s %s ~ %s>", i ? " " : "", core, core, core);   /* NOT 3:4 */
                else at += snprintf(b + at, (size_t)(len - at), "%s%s", i ? " " : "", core);
                if (w > 1) at += snprintf(b + at, (size_t)(len - at), "@%d", w);
            } else at += snprintf(b + at, (size_t)(len - at), "%s~", i ? " " : "");
            i += w;
        }
    } else {
        int ln, any = 0;
        for (ln = 0; ln < FL_LANES; ln++) {
            if (!(n->lane[ln] & ((1u << steps) - 1u))) continue;
            at += snprintf(b + at, (size_t)(len - at), "%s", any ? ", " : "");
            any = 1;
            for (i = 0; i < steps; i++) at += snprintf(b + at, (size_t)(len - at), "%s%s", i ? " " : "", (n->lane[ln] >> i) & 1u ? fl_mini_drum_name(ln) : "~");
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
        static FlLine line;
        FlPiece n;
        char s1[1024], s2[1024];
        int f1, f2, i;
        fl_line_init(&line, rnd(3) ? FK_PAD : FK_BEAT, 0);
        fl_piece_init(&n);
        n.len = (uint8_t)(rnd(4) ? 16 : 1 + rnd(16));
        if (line.kind == FK_PAD) {
            const int period = 1 + rnd(8), dense = 1 + rnd(4);
            for (i = 0; i < FL_STEPS; i++) {
                FlStep *s = &n.step[i];
                if (i >= period && rnd(3)) { *s = n.step[i % period]; continue; }   /* (repeats, to compress) */
                s->on = rnd(dense) == 0;
                s->deg = (int8_t)(rnd(15) - 3);
                s->ratchet = (uint8_t)(rnd(5) ? 1 : 2 + rnd(3));
                s->len = (uint8_t)(rnd(6) ? 1 : 2 + rnd(3));
                s->cond = (uint8_t)(rnd(8) ? 0 : rnd(2) ? 1 : 15);
                s->chord[0] = (int8_t)(rnd(6) ? FL_NO_NOTE : rnd(7));
                s->chance = 0;   /* (a '?' is seeded by its place in the text: the short and the long forms differ there) */
            }
        } else {
            int ln;
            for (ln = 0; ln < FL_LANES; ln++) {
                const int per = 1 << rnd(5);
                uint16_t bits = (uint16_t)rnd(1 << per);
                for (i = per; i < 16; i++) bits |= (uint16_t)(((bits >> (i % per)) & 1u) << i);
                n.lane[ln] = rnd(3) ? bits : 0;
            }
        }
        fl_piece_mini(&line, &n, s1, sizeof s1, &f1);
        long_text(&line, &n, s2, sizeof s2, &f2);
        CHECK(same_events(s1, s2, f1), "short text differs:\n  %s\n  %s", s1, s2);
        if (fails > 5) return;
    }
}

/* ---- the scheduler ---- */

typedef struct { int n_on[FL_INSTR], n_off[FL_INSTR]; uint64_t first_on[FL_INSTR]; uint64_t *frame; int notes[64], vels[64]; uint64_t at[64]; int nn; } Count;
static FlSched sch;
static void count_note(void *ctx, int t, int note, int vel, int on)
{
    Count *c = ctx;
    const uint64_t now_frame = sch.firing;
    if (on) {
        if (!c->n_on[t]) c->first_on[t] = now_frame;
        c->n_on[t]++;
        if (t == 1 && c->nn < 64) { c->vels[c->nn] = vel; c->at[c->nn] = now_frame; c->notes[c->nn++] = note; }
    }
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
    fl_project_demo(&proj);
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
        for (i = 0; i < 16; i++) proj.line[1].piece[0].step[i].on = 1;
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
    static FlLine l;
    fl_line_init(&l, FK_PAD, 0);
    l.piece[0].step[0].on = 1;
    l.piece[0].step[8].on = 1; l.piece[0].step[8].deg = 4;
    fl_xf_init(&l.xf[0], FK_FAST);
    fl_xf_init(&l.xf[1], FK_EVERY);
    l.nxf = 2;
    fl_line_code(&l, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(!strcmp(b, "n(\"0 ~@7 4 ~@7\").scale(\"C3:major\").fast(2).firstOf(4, x => x.rev())"), "code: %s", b);
    l.piece[1].step[0].on = 1; l.piece[1].step[0].deg = 2;
    l.chain[1] = 0; l.chain[2] = 1; l.nchain = 3;
    l.nxf = 0;
    fl_line_code(&l, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(!strcmp(b, "n(cat(\"0 ~@7 4 ~@7\", \"0 ~@7 4 ~@7\", \"2 ~@15\")).scale(\"C3:major\")"), "chain code: %s", b);
    fl_line_code(&l, b, sizeof b, FL_CODE_TEST);
    CHECK(!strcmp(b, "cat(mini(\"0 ~@7 4 ~@7\"), mini(\"0 ~@7 4 ~@7\"), mini(\"2 ~@15\"))"), "test code: %s", b);
}

/* the newer paths: a perform change at the next 16th, a step's locks at its note, keys played while stopped */
static const uint8_t *seen_lk; static int seen_lk_n, seen_lk_calls;
static int8_t seen_mod[4];
static int seen_mod_n;
static void count_locks(void *ctx, int t, int note, int drum, const uint8_t *lk, const int8_t *mod)
{
    (void)ctx; (void)note; (void)drum;
    if (t == 1) { seen_lk_calls++; if (lk) { seen_lk = lk; seen_lk_n++; } }
    if (mod) { memcpy(seen_mod, mod, sizeof seen_mod); seen_mod_n++; }
}

static void test_sched_more(void)
{
    Count c;
    memset(&c, 0, sizeof c);
    fl_project_demo(&proj);
    fl_sched_init(&sch, 48000, count_note, &c);
    sch.locks = count_locks;
    proj.line[1].piece[0].step[4].lk[2] = 150;   /* (the bass's second note locked) */
    CHECK(fl_sched_publish(&sch, &proj, NULL) == 0, "compile");
    sch.playing = 1;
    run(&sch, 96000 - 500);
    CHECK(seen_lk_calls == 4 && seen_lk_n == 1 && seen_lk && seen_lk[2] == 150, "locks: %d calls, %d locked", seen_lk_calls, seen_lk_n);
    /* a perform change a quarter into cycle 1: heard from the next 16th, not the next bar */
    run(&sch, 500 + 24000);   /* (to a quarter of cycle 1) */
    proj.perf = 1u << FX_FAST2;
    memset(&c, 0, sizeof c);
    fl_sched_publish_q(&sch, &proj, FL_GRID / 16);
    run(&sch, 24000);   /* the second quarter: the bass at twice the speed (two notes, not one) */
    CHECK(c.n_on[1] == 2, "perform: %d bass notes in a quarter, want 2", c.n_on[1]);
    /* a key played while stopped sounds, and its end is sent when let go */
    sch.playing = 0;
    run(&sch, 500);
    memset(&c, 0, sizeof c);
    fl_sched_live(&sch, NULL, 2, 60, 100, 1, 0);
    run(&sch, 500);
    CHECK(c.n_on[2] == 1 && c.n_off[2] == 0, "live: %d on %d off while held", c.n_on[2], c.n_off[2]);
    fl_sched_live(&sch, NULL, 2, 60, 0, 0, 0);
    run(&sch, 500);
    CHECK(c.n_off[2] == 1, "live: %d offs after the key", c.n_off[2]);
    /* a step heard as it is edited (stopped): its locks, its end after the time given */
    memset(&c, 0, sizeof c); seen_lk_n = 0; seen_lk = NULL;
    fl_sched_preview(&sch, NULL, 1, 48, 0, 100, 1, 0 * FL_STEPS + 4 + 1);
    run(&sch, 2400);   /* (50 ms) */
    CHECK(c.n_on[1] == 1 && c.n_off[1] == 0 && seen_lk && seen_lk[2] == 150, "preview: %d on %d off, locks %s", c.n_on[1], c.n_off[1], seen_lk ? "seen" : "not seen");
    run(&sch, 4800);   /* (past 100 ms) */
    CHECK(c.n_off[1] == 1, "preview: %d offs after its time", c.n_off[1]);
}

/* a step's velocity and nudge, a line's motion, a perform transform every n cycles */
static void test_extras(void)
{
    Count c;
    char b[512];
    memset(&c, 0, sizeof c);
    fl_project_demo(&proj);   /* (the bass: steps 0 4 8 12) */
    fl_step_set_vel(&proj.line[1].piece[0].step[4], FL_VEL_ACCENT);
    fl_step_set_nudge(&proj.line[1].piece[0].step[8], 3);
    fl_step_set_vel(&proj.line[1].piece[0].step[12], FL_VEL_SOFT);
    fl_step_set_nudge(&proj.line[1].piece[0].step[12], -2);
    CHECK(fl_step_nudge(&proj.line[1].piece[0].step[12]) == -2 && fl_step_vel(&proj.line[1].piece[0].step[12]) == FL_VEL_SOFT, "ex packs");
    fl_xf_init(&proj.line[1].xf[0], FK_MOTION);   /* K1, a square over 1 cycle, all the way */
    proj.line[1].xf[0].p[1] = 4; proj.line[1].xf[0].p[2] = 2; proj.line[1].xf[0].p[3] = 20;
    proj.line[1].nxf = 1;
    fl_sched_init(&sch, 48000, count_note, &c);
    sch.locks = count_locks;
    seen_mod_n = 0;
    CHECK(fl_sched_publish(&sch, &proj, NULL) == 0, "compile");
    sch.playing = 1;
    run(&sch, 24000);
    CHECK(seen_mod_n > 0 && seen_mod[0] == 100 && seen_mod[1] == FL_MOD_NONE, "motion, first half: %d calls, K1 %d", seen_mod_n, seen_mod[0]);
    run(&sch, 96000 - 500 - 24000);
    CHECK(seen_mod[0] == -100, "motion, second half: K1 %d", seen_mod[0]);
    CHECK(c.nn == 4 && c.vels[0] == 100 && c.vels[1] == 127 && c.vels[2] == 100 && c.vels[3] == 60,
          "velocities %d %d %d %d, want 100 127 100 60", c.vels[0], c.vels[1], c.vels[2], c.vels[3]);
    CHECK(c.nn == 4 && c.at[2] >= 48000 + 3000 && c.at[2] < 48000 + 3000 + 32, "nudged +3/96: at %llu, want 51000", (unsigned long long)c.at[2]);
    CHECK(c.nn == 4 && c.at[3] >= 72000 - 2000 && c.at[3] < 72000 - 2000 + 32, "nudged -2/96: at %llu, want 70000", (unsigned long long)c.at[3]);
    proj.perf = 1u << FX_REV; proj.perf_lines = 0xFF; proj.perf_every[FX_REV] = 4;
    proj.line[1].nxf = 0;
    fl_project_line_code(&proj, 1, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, ".firstOf(4, x => x.rev())") != NULL, "every 4: %s", b);
    fl_xf_init(&proj.line[1].xf[0], FK_ARP); proj.line[1].nxf = 1;
    fl_project_line_code(&proj, 1, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, ".arp(\"{0 1 2}%16\")") != NULL, "arp: %s", b);
}

/* a song: scene 2 mutes the bass; entries 1 x2, 2 x1; started at bar 1 (.late(1)) */
static void test_song(void)
{
    Count c;
    long local;
    char b[512];
    memset(&c, 0, sizeof c);
    fl_project_demo(&proj);
    proj.scene[1].used = 1; proj.scene[1].mute = 1u << 1; memset(proj.scene[1].hold, FL_HOLD_NONE, sizeof proj.scene[1].hold);
    proj.song[0].scene = 0; proj.song[0].bars = 2;
    proj.song[1].scene = 1; proj.song[1].bars = 1;
    proj.nsong = 2; proj.song_on = 1; proj.song_start = 1;
    CHECK(fl_song_at(&proj, 0, &local) == 1 && local == -1, "bar 0: the last entry of the turn before (%d)", fl_song_at(&proj, 0, &local));
    CHECK(fl_song_at(&proj, 2, &local) == 0 && local == 1, "bar 2: entry 1's second bar");
    CHECK(fl_song_at(&proj, 6, &local) == 1 && local == 1, "bar 6: entry 2 on its second turn (local %ld)", local);
    fl_project_line_code(&proj, 1, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, "n(arrange([2, \"") == b && strstr(b, "[1, silence]).late(1))") != NULL, "song code: %s", b);
    fl_sched_init(&sch, 48000, count_note, &c);
    CHECK(fl_sched_publish(&sch, &proj, NULL) == 0, "compile");
    sch.playing = 1;
    run(&sch, 96000 * 3);   /* bars 0 (entry 2: muted), 1, 2 (entry 1) */
    CHECK(c.n_on[1] == 8, "song: %d bass notes in 3 bars, want 8 (none in the muted one)", c.n_on[1]);
    CHECK(c.n_on[0] == 14 * 3, "song: %d drum hits, want 42", c.n_on[0]);
}

/* GATE: how long each note sounds; MOTION on the gate; LENGTH past 4 steps */
static uint64_t g_on[16], g_off[16];
static int g_non, g_noff;
static int g_vel[16];
static void gate_note(void *ctx, int t, int note, int vel, int on)
{
    (void)ctx; (void)note;
    if (t != 1) return;
    if (on) { if (g_non < 16) { g_on[g_non] = sch.firing; g_vel[g_non] = vel; } g_non++; }
    else { if (g_noff < 16) g_off[g_noff] = sch.firing; g_noff++; }
}
static void gate_run(void) { g_non = g_noff = 0; fl_sched_init(&sch, 48000, gate_note, NULL); fl_sched_publish(&sch, &proj, NULL); sch.playing = 1; run(&sch, 96000 - 500); }
static void test_gate(void)
{
    char b[512];
    FlLine *l;
    int i;
    fl_project_demo(&proj);   /* the bass: four notes a step (a 16th: 6000 frames) long, a quarter apart */
    proj.line[0].mute = 1;
    l = &proj.line[1];
    CHECK(fl_line_gate(l, 0) == FL_GATE_DEFAULT, "no GATE: the default");
    gate_run();
    CHECK(g_non == 4 && g_noff == 4 && g_off[0] - g_on[0] >= 5400 - 32 && g_off[0] - g_on[0] <= 5400 + 32, "default 90%%: %llu frames", (unsigned long long)(g_off[0] - g_on[0]));
    fl_xf_init(&l->xf[0], FK_GATE); l->nxf = 1;   /* 50 % */
    gate_run();
    CHECK(g_non == 4 && g_noff == 4 && g_off[1] - g_on[1] >= 3000 - 32 && g_off[1] - g_on[1] <= 3000 + 32, "GATE 50%%: %llu frames", (unsigned long long)(g_off[1] - g_on[1]));
    fl_line_code(l, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, ".clip(0.50)") != NULL, "gate code: %s", b);
    fl_line_code(l, b, sizeof b, FL_CODE_TEST);
    CHECK(strstr(b, "clip") == NULL, "the tests' code: no clip (%s)", b);
    l->xf[0].p[0] = 40;   /* 200 %: twice its step */
    gate_run();
    CHECK(g_non == 4 && g_noff == 4 && g_off[0] - g_on[0] >= 12000 - 32 && g_off[0] - g_on[0] <= 12000 + 32, "GATE 200%%: %d offs, %llu frames", g_noff, (unsigned long long)(g_off[0] - g_on[0]));
    {   /* steps 0 and 1 the same note at 200 %: the first runs under the second, one end sent, after the second's */
        FlStep *s1 = &l->piece[0].step[1];
        s1->on = 1; s1->deg = l->piece[0].step[0].deg;
        gate_run();
        CHECK(g_non == 5 && g_noff == 4 && g_off[0] >= g_on[1] + 12000 - 32, "legato, the same note: %d on %d off, the end at %llu", g_non, g_noff, (unsigned long long)g_off[0]);
        s1->on = 0;
    }
    fl_xf_param_delta(&l->xf[0], 0, 5); CHECK(l->xf[0].p[0] == 40, "GATE tops at 200%%");
    fl_xf_param_delta(&l->xf[0], 0, -50); CHECK(l->xf[0].p[0] == 1, "GATE bottoms at 5%%");
    /* MOTION on the gate: a square over one bar, -100 points from 100 % */
    l->xf[0].p[0] = 20;
    fl_xf_init(&l->xf[1], FK_MOTION); l->nxf = 2;
    fl_xf_param_delta(&l->xf[1], 0, 10); CHECK(l->xf[1].p[0] == FL_MOVE_GATE, "MOVES reaches GATE");
    fl_xf_param_text(&l->xf[1], 0, b, 16); CHECK(!strcmp(b, "GATE"), "MOVES shows GATE: %s", b);
    l->xf[1].p[1] = 4; l->xf[1].p[2] = 2; l->xf[1].p[3] = -18;   /* square; 1 bar; -90 points: 10 % first half, 190 % second */
    {
        int8_t mod[FL_LOCKS];
        CHECK(fl_line_motion(l, 0.1, mod) == 0, "gate motion moves no macro");
    }
    CHECK(fl_line_gate(l, 0.1) == 10 && fl_line_gate(l, 0.6) == 190, "gate motion: %d, %d", fl_line_gate(l, 0.1), fl_line_gate(l, 0.6));
    gate_run();
    CHECK(g_non == 4 && g_off[0] - g_on[0] >= 600 - 32 && g_off[0] - g_on[0] <= 600 + 32, "moved gate, first half: %llu frames", (unsigned long long)(g_off[0] - g_on[0]));
    fl_line_code(l, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, "/* GATE: ") != NULL, "gate motion code: %s", b);
    /* LENGTH: one note held over 12 steps */
    l->nxf = 0;
    for (i = 0; i < FL_STEPS; i++) l->piece[0].step[i].on = 0;
    l->piece[0].step[0].on = 1; l->piece[0].step[0].len = 12;
    fl_line_code(l, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, "\"0@12 ~@4\"") != NULL, "length 12: %s", b);
    gate_run();
    CHECK(g_non == 1 && g_off[0] - g_on[0] >= 64800 - 32 && g_off[0] - g_on[0] <= 64800 + 32, "length 12: %llu frames", (unsigned long long)(g_off[0] - g_on[0]));
}

/* LEVEL: a line's notes' velocity scaled; 0: none; .gain in the code, not in the tests' */
static void test_level(void)
{
    char b[512];
    FlLine *l;
    fl_project_demo(&proj);
    proj.line[0].mute = 1;
    l = &proj.line[1];
    CHECK(l->level == 100, "LEVEL starts at 100");
    gate_run();
    CHECK(g_non == 4 && g_vel[0] == 100, "100%%: velocity %d", g_vel[0]);
    fl_src_param_delta(l, &l->piece[0], 1, -10);   /* 50 % */
    CHECK(l->level == 50, "LEVEL in 5s: %d", l->level);
    fl_src_param_text(l, &l->piece[0], 1, b, 16); CHECK(!strcmp(b, "50%"), "LEVEL text %s", b);
    gate_run();
    CHECK(g_non == 4 && g_vel[0] == 50, "50%%: velocity %d", g_vel[0]);
    l->piece[0].step[0].ex = FL_VEL_ACCENT;   /* an accent at half: 127 * 0.5 */
    gate_run();
    CHECK(g_vel[0] == 63 && g_vel[1] == 50, "50%% of an accent: %d", g_vel[0]);
    fl_line_code(l, b, sizeof b, FL_CODE_STRUDEL); CHECK(strstr(b, ".gain(0.50)") != NULL, "level code: %s", b);
    fl_line_code(l, b, sizeof b, FL_CODE_TEST); CHECK(strstr(b, "gain") == NULL, "the tests' code: no gain (%s)", b);
    fl_src_param_delta(l, &l->piece[0], 1, -30);
    CHECK(l->level == 0, "LEVEL bottoms at 0");
    gate_run();
    CHECK(g_non == 0, "0%%: no notes (%d)", g_non);
    fl_src_param_delta(l, &l->piece[0], 1, 40); CHECK(l->level == 100, "LEVEL tops at 100");
    fl_line_code(l, b, sizeof b, FL_CODE_STRUDEL); CHECK(strstr(b, "gain") == NULL, "100%%: no gain (%s)", b);
    CHECK(fl_src_param_count(&proj.line[0]) == 2 && !strcmp(fl_src_param_name(&proj.line[0], 1), "LEVEL"), "a Beat has LEVEL on K2");
}

/* CHORD lines: the scale's own chords, Strudel's voicing (C below c5: E3 C4 E4 G4 C5), explicit qualities and accidentals,
 * the code; a Pad FOLLOWing them, counting up the voicing */
static void test_chords(void)
{
    char b[512];
    FlLine *c, *f;
    FlStep *s;
    int i, want[5] = {52, 60, 64, 67, 72}, ok = 1, notes[8];
    fl_project_demo(&proj);
    proj.line[0].mute = 1;
    c = &proj.line[1];
    for (i = 0; i < FL_STEPS; i++) c->piece[0].step[i].on = 0;
    c->kind = FK_CHORD;
    c->piece[0].len = 4;
    s = &c->piece[0].step[0]; s->on = 1; s->deg = 0;
    CHECK(fl_step_chord(c, s) == 0 * 32 + fl_chord_find("", 0), "I in C major: C");
    s->deg = 1; fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Dm"), "ii: %s", b);
    s->deg = 6; fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Bo"), "vii: %s", b);
    s->chord[0] = FL_CQ_AUTO7; fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Bh7"), "vii7: %s", b);
    s->deg = 4; fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "G7"), "V7: %s", b);
    s->deg = 6; s->chord[0] = FL_NO_NOTE; s->chord[1] = -1; fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Bb"), "bVII: %s", b);
    s->deg = 0; s->chord[1] = FL_NO_NOTE; s->chord[0] = (int8_t)(FL_CQ_FIRST + fl_chord_find("sus", 3));
    fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Csus"), "SHIFT quality: %s", b);
    c->scale = 1; s->chord[0] = FL_NO_NOTE; s->deg = 0;   /* C minor: Cm, and its III Eb */
    fl_chord_text(fl_step_chord(c, s), b, 16); CHECK(!strcmp(b, "Cm"), "i in minor: %s", b);
    c->scale = 0;
    CHECK(fl_chord_notes(0, FL_VOICE_ANCHOR, FL_VMODE_BELOW, notes) == 5, "C voiced: 5 notes");
    for (i = 0; i < 5; i++) if (notes[i] != want[i]) ok = 0;
    CHECK(ok, "C below c5: %d %d %d %d %d", notes[0], notes[1], notes[2], notes[3], notes[4]);
    gate_run();   /* the line plays it: a chord a cycle, its five notes at once */
    CHECK(g_non == 5 && g_on[0] == g_on[4], "chord line: %d notes", g_non);
    fl_line_code(c, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(!strncmp(b, "chord(\"C ~@3\").voicing()", 25), "chord code: %s", b);
    fl_xf_init(&c->xf[0], FK_VOICE); c->nxf = 1;
    c->xf[0].p[0] = FL_VMODE_ROOT; c->xf[0].p[1] = 48;
    fl_line_code(c, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, ".anchor(48).mode(\"root\").voicing()") != NULL, "voice code: %s", b);
    /* line 3 follows: 0 1 2 counts up the chord's voicing */
    f = &proj.line[2];
    f->inst = 2;
    for (i = 0; i < 3; i++) { f->piece[0].step[i].on = 1; f->piece[0].step[i].deg = (int8_t)i; }
    fl_xf_init(&f->xf[0], FK_VOICE); f->xf[0].p[2] = 2; f->nxf = 1;
    fl_project_line_code(&proj, 2, b, sizeof b, FL_CODE_STRUDEL);
    CHECK(strstr(b, ".set(chord(\"C ~@3\")).voicing()") != NULL && !strstr(b, ".scale("), "follow code: %s", b);
    {
        FlProgram *pg = malloc(sizeof *pg);
        FHap hh[64];
        FArena a = {hh, 0, 64, 0};
        CHECK(pg && fl_compile(&proj, pg) == 0 && pg->out[2].root >= 0, "follow compiles");
        if (pg && pg->out[2].root >= 0) {
            fl_query(&pg->pool, pg->out[2].root, (FSpan){fr_int(0), fr_int(1)}, &a);
            CHECK(a.n == 3 && a.h[0].v.kind == FV_NOTE && a.h[0].v.n == 52 && a.h[1].v.n == 60 && a.h[2].v.n == 64, "follow notes: %d: %d %d %d", a.n, a.h[0].v.n, a.h[1].v.n, a.h[2].v.n);
        }
        free(pg);
    }
}

/* a Pad chord's in-step arp: "[0 2 4]" (UP sorted, DOWN, UP-DOWN and back), the step's span shared out, locks still lined up */
static void test_arp(void)
{
    char b[256];
    FlLine *l;
    FlStep *s;
    int i, flags;
    fl_project_demo(&proj);
    for (i = 0; i < FL_LINES; i++) proj.line[i].mute = 1;
    l = &proj.line[1]; l->mute = 0;
    for (i = 0; i < FL_STEPS; i++) l->piece[0].step[i].on = 0;
    l->piece[0].len = 4;
    s = &l->piece[0].step[0]; s->on = 1; s->deg = 4; s->chord[0] = 0; s->chord[1] = 2; s->len = 1; s->ratchet = 1;
    fl_step_set_arp(s, FL_ARP_UP);
    fl_piece_mini(l, &l->piece[0], b, sizeof b, &flags);
    CHECK(!strcmp(b, "[0 2 4] ~@3"), "arp up: %s", b);
    fl_step_set_arp(s, FL_ARP_DOWN); fl_piece_mini(l, &l->piece[0], b, sizeof b, &flags);
    CHECK(!strcmp(b, "[4 2 0] ~@3"), "arp down: %s", b);
    fl_step_set_arp(s, FL_ARP_UPDOWN); fl_piece_mini(l, &l->piece[0], b, sizeof b, &flags);
    CHECK(!strcmp(b, "[0 2 4 2] ~@3"), "arp up-down: %s", b);
    CHECK(fl_step_vel(s) == FL_VEL_NORMAL && fl_step_nudge(s) == 0, "arp bits apart from velocity, nudge");
    fl_step_set_arp(s, FL_ARP_UP);
    gate_run();   /* three notes in the step's quarter: a twelfth of the cycle apart */
    CHECK(g_non == 3 && g_on[1] - g_on[0] == g_on[2] - g_on[1] && g_on[1] > g_on[0], "arp plays: %d notes", g_non);
    s->lk[0] = 50;   /* a locked step: each arp note an atom of it */
    fl_piece_mini(l, &l->piece[0], b, sizeof b, &flags);
    CHECK(strstr(b, "[0 2 4]") != NULL, "locked arp: %s", b);
}

/* ---- saving ---- */

static uint32_t srng = 7;
static int srnd(int n) { srng = srng * 1664525u + 1013904223u; return (int)((srng >> 8) % (uint32_t)n); }
static uint8_t sbuf[FL_SAVE_MAX + 64], sbuf2[FL_SAVE_MAX + 64];
static FlProject proj2;
typedef struct { uint8_t *b; uint32_t n, cap; } SBuf;
static void sb_put(void *ctx, const uint8_t *b, uint32_t n) { SBuf *s = (SBuf *)ctx; if (s->n + n <= s->cap) memcpy(s->b + s->n, b, n); s->n += n; }
static uint32_t save_to(const FlProject *p, uint8_t *b)
{
    SBuf sb = {b, 0, FL_SAVE_MAX + 64};
    FlSink k = {sb_put, &sb, 0, 0};
    return fl_save(p, &k);
}

/* a project with something everywhere (full: every value that can be kept, set) */
static void random_project(FlProject *p, int full)
{
    int i, j, k, x;
    fl_project_init(p);
    p->bpm = (uint16_t)(40 + srnd(261));
    p->perf_lines = (uint8_t)srnd(256);
    for (i = 0; i < FL_PERF_N; i++) p->perf_every[i] = (uint8_t)srnd(17);
    for (i = 0; i < FL_LINES; i++) p->hold[i] = (uint8_t)(srnd(2) ? FL_HOLD_NONE : srnd(FL_PIECES));
    p->song_on = (uint8_t)srnd(2);
    p->nsong = (uint8_t)(full ? FL_SONG : srnd(FL_SONG + 1));
    for (i = 0; i < p->nsong; i++) { p->song[i].scene = (uint8_t)srnd(FL_SCENES); p->song[i].bars = (uint8_t)(1 + srnd(64)); }
    for (i = 0; i < FL_SCENES; i++) {
        if (!full && srnd(2)) continue;
        p->scene[i].used = 1; p->scene[i].mute = (uint8_t)srnd(256);
        for (k = 0; k < FL_LINES; k++) p->scene[i].hold[k] = (uint8_t)(srnd(2) ? FL_HOLD_NONE : srnd(FL_PIECES));
    }
    for (i = 0; i < FL_LINES; i++) {
        FlLine *l = &p->line[i];
        fl_line_init(l, srnd(3) == 0 ? FK_CHORD : srnd(2) ? FK_PAD : FK_BEAT, srnd(FL_INSTR));
        l->oct = (int8_t)srnd(8); l->scale = (int8_t)srnd(fl_scale_count()); l->key = (int8_t)srnd(12); l->mute = (uint8_t)srnd(2); l->level = (uint8_t)(srnd(2) ? 100 : 5 * srnd(21));
        l->nchain = (uint8_t)(full ? FL_CHAIN : 1 + srnd(FL_CHAIN));
        for (k = 0; k < l->nchain; k++) l->chain[k] = (uint8_t)srnd(FL_PIECES);
        l->nxf = (uint8_t)(full ? FL_XF : srnd(FL_XF + 1));
        for (k = 0; k < l->nxf; k++) {
            fl_xf_init(&l->xf[k], FK_FIRST_XF + srnd(FK_LAST_XF - FK_FIRST_XF + 1));
            for (x = 0; x < fl_xf_param_count(&l->xf[k]); x++) fl_xf_param_delta(&l->xf[k], x, srnd(9) - 4);
        }
        for (k = 0; k < FL_PIECES; k++) {
            FlPiece *pc = &l->piece[k];
            if (!full && srnd(3)) continue;
            pc->len = (uint8_t)(full ? 15 : 1 + srnd(16));
            for (j = 0; j < FL_LANES; j++) pc->lane[j] = (uint16_t)(full ? 0xFFFF : srnd(2) ? 0 : srnd(65536));
            for (j = 0; j < FL_STEPS; j++) {
                FlStep *st = &pc->step[j];
                if (!full && srnd(2)) continue;
                st->on = (uint8_t)(full || srnd(2)); st->deg = (int8_t)(full ? 5 : srnd(73) - 24);
                st->ratchet = (uint8_t)(1 + srnd(4)); st->len = (uint8_t)(1 + srnd(FL_STEPS)); st->chance = (uint8_t)(full ? 1 : srnd(4));
                st->cond = (uint8_t)(full ? 1 : srnd(FL_CONDS));
                st->chord[0] = (int8_t)(full || srnd(2) ? srnd(10) : FL_NO_NOTE); st->chord[1] = (int8_t)(full || srnd(2) ? srnd(10) : FL_NO_NOTE);
                for (x = 0; x < FL_LOCKS; x++) st->lk[x] = (uint8_t)(full || srnd(2) ? srnd(201) : FL_LOCK_NONE);
                if (full || srnd(2)) { fl_step_set_vel(st, 1 + srnd(2)); fl_step_set_nudge(st, srnd(2) ? 3 : -3); }
            }
        }
    }
}

static void test_save(void)
{
    uint32_t n, n2, worst = 0, i;
    int t, rc;
    random_project(&proj, 1);
    n = save_to(&proj, sbuf);
    CHECK(n <= FL_SAVE_MAX, "a full project: %u bytes > FL_SAVE_MAX %u", n, (unsigned)FL_SAVE_MAX);
    printf("save: a full project %u bytes (FL_SAVE_MAX %u)\n", n, (unsigned)FL_SAVE_MAX);
    for (t = 0; t < 400; t++) {   /* a project saved, loaded, saved again: the same bytes, the same project */
        random_project(&proj, t == 0);
        n = save_to(&proj, sbuf);
        if (n > worst) worst = n;
        rc = fl_load_mem(&proj2, sbuf, n);
        n2 = save_to(&proj2, sbuf2);
        CHECK(rc == FL_LOAD_OK && n == n2 && !memcmp(sbuf, sbuf2, n), "round trip %d: rc %d, %u vs %u bytes", t, rc, n, n2);
        CHECK(fl_save_print(&proj) == fl_save_print(&proj2), "round trip %d: print", t);
        CHECK(!memcmp(&proj.line[3].piece[2], &proj2.line[3].piece[2], sizeof proj.line[3].piece[2]) &&
              !memcmp(proj.line[5].chain, proj2.line[5].chain, sizeof proj.line[5].chain) && proj.nsong == proj2.nsong &&
              !memcmp(proj.song, proj2.song, sizeof proj.song) && !memcmp(proj.scene, proj2.scene, sizeof proj.scene),
              "round trip %d: the project's values", t);
        if (t > 0 && t < 4) {   /* a byte changed anywhere: refused, the project as it was */
            memcpy(&proj2, &proj, sizeof proj2);
            sbuf[srnd((int)n)] ^= (uint8_t)(1 + srnd(255));
            rc = fl_load_mem(&proj2, sbuf, n);
            CHECK(rc < 0 && rc != FL_LOAD_ERR_SHORT && !memcmp(&proj2, &proj, sizeof proj), "a damaged file: rc %d", rc);
            CHECK(fl_load_mem(&proj2, sbuf, n / 2) < 0, "a cut file");
        }
    }
    printf("save: the largest of 400 random projects %u bytes; an empty one %u\n", worst, (fl_project_init(&proj), save_to(&proj, sbuf)));
    for (t = 0; t < 300; t++) {   /* garbage with a good header and CRC: loads into something in range, and compiles */
        uint32_t c, len = 12 + (uint32_t)srnd(3000);
        memcpy(sbuf, FL_SAVE_MAGIC, 4); sbuf[4] = FL_SAVE_VERSION; sbuf[5] = FL_LINES; sbuf[6] = sbuf[7] = 0;
        for (i = 8; i < len - 4; i++) sbuf[i] = (uint8_t)srnd(256);
        c = ~fl_crc32_add(0xFFFFFFFFu, sbuf, len - 4);
        sbuf[len - 4] = (uint8_t)c; sbuf[len - 3] = (uint8_t)(c >> 8); sbuf[len - 2] = (uint8_t)(c >> 16); sbuf[len - 1] = (uint8_t)(c >> 24);
        fl_load_mem(&proj2, sbuf, len);
        fl_compile(&proj2, &sch.prog[0]);
    }
}

int main(void)
{
    test_code();
    test_sched_more();
    test_extras();
    test_gate();
    test_level();
    test_chords();
    test_arp();
    test_song();
    test_save();
    test_short_text();
    test_sched();
    printf(fails ? "flow_test: %d failed\n" : "flow_test: ok\n", fails);
    return fails != 0;
}
