/* SPDX-License-Identifier: MPL-2.0
 * flproj: random lines (pieces, chains, transforms) for flowwave's differential test. For each: its code (FL_CODE_TEST,
 * which tests/flow/strudel_code.mjs evaluates with Strudel itself) and the events flowwave's compiled program plays.
 *   flproj --codes N [--seed S]    the codes, a line each
 *   flproj --ours N [--seed S] [--cycles C]   JSON lines, as tools/flow/flq.c prints them */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fl_graph.h"
#include "fl_mini.h"

static uint32_t rng = 1;
static int rnd(int n) { rng = rng * 1664525u + 1013904223u; return (int)((rng >> 8) % (uint32_t)n); }
static FlProject proj;
static FlProgram prog;
static FHap haps[8192];

/* kind -1: a Pad, a Beat or a Chord line */
static void random_line(FlLine *l, int kind)
{
    int p, i, ln;
    fl_line_init(l, kind >= 0 ? kind : rnd(3) ? (rnd(4) ? FK_PAD : FK_CHORD) : FK_BEAT, 0);
    l->key = (int8_t)rnd(12); l->scale = (int8_t)rnd(fl_scale_count());
    for (p = 0; p < FL_PIECES; p++) {
        FlPiece *pc = &l->piece[p];
        pc->len = (uint8_t)(rnd(3) ? 16 : 1 + rnd(16));
        for (i = 0; i < FL_STEPS; i++) {
            FlStep *s = &pc->step[i];
            s->on = rnd(3) == 0;
            s->deg = (int8_t)(rnd(15) - 3);
            s->ratchet = (uint8_t)(rnd(5) ? 1 : 2 + rnd(3));
            s->len = (uint8_t)(rnd(6) ? 1 : 2 + rnd(3));
            s->cond = (uint8_t)(rnd(6) ? 0 : 1 + rnd(FL_CONDS - 1));
            s->chord[0] = (int8_t)(rnd(5) ? FL_NO_NOTE : rnd(9) - 2);
            s->chord[1] = (int8_t)(rnd(3) || s->chord[0] == FL_NO_NOTE ? FL_NO_NOTE : rnd(9) - 2);
            if (!rnd(10)) s->lk[rnd(FL_LOCKS)] = (uint8_t)rnd(201);   /* (a locked piece: written out step by step) */
            s->chance = (uint8_t)(rnd(6) ? 0 : 1 + rnd(3));
            if (!rnd(8)) s->ex = (uint8_t)rnd(32);   /* (a velocity, a nudge: written out step by step too) */
            if (!rnd(4)) fl_step_set_arp(s, rnd(FL_ARPS));   /* (a chord arpeggiated in its step) */
            if (l->kind == FK_CHORD) {   /* a root, the scale's chord or one of Strudel's, sometimes a semitone off */
                s->deg = (int8_t)rnd(10);
                s->chord[0] = (int8_t)(rnd(3) ? rnd(FL_CQ_FIRST + fl_chord_count()) : FL_NO_NOTE);
                s->chord[1] = (int8_t)(rnd(5) ? FL_NO_NOTE : rnd(2) ? 1 : -1);
            }
        }
        for (ln = 0; ln < FL_LANES; ln++) pc->lane[ln] = rnd(3) ? 0 : (uint16_t)rnd(65536);
    }
    l->nchain = (uint8_t)(1 + (rnd(2) ? 0 : rnd(6)));
    for (i = 0; i < l->nchain; i++) l->chain[i] = (uint8_t)rnd(3);   /* (few pieces: repeats) */
    l->nxf = (uint8_t)rnd(3);
    for (i = 0; i < l->nxf; i++) {
        FlXf *x = &l->xf[i];
        int k;
        fl_xf_init(x, FK_FIRST_XF + rnd(FK_LAST_XF - FK_FIRST_XF + 1));
        for (k = 0; k < fl_xf_param_count(x); k++) fl_xf_param_delta(x, k, rnd(9) - 4);
    }
}

static void rat(FRat r) { printf("\"%d/%d\"", r.n, r.d); }

int main(int argc, char **argv)
{
    int n = 100, cycles = 8, codes = 0, i, k;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--codes") && i + 1 < argc) { codes = 1; n = atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--ours") && i + 1 < argc) n = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) rng = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--cycles") && i + 1 < argc) cycles = atoi(argv[++i]);
    }
    for (k = 0; k < n; k++) {
        char code[4096];
        FlLine *l = &proj.line[0];
        int j;
        fl_project_init(&proj);
        for (j = 1; j < FL_LINES; j++) proj.line[j].mute = 1;
        random_line(l, -1);
        if (!rnd(4)) {   /* a Pad following line 2's chords (muted: its chords still lead) */
            random_line(&proj.line[1], FK_CHORD);
            proj.line[1].mute = 1;
            random_line(l, FK_PAD);
            if (l->nxf >= FL_XF) l->nxf = FL_XF - 1;
            fl_xf_init(&l->xf[l->nxf], FK_VOICE);
            l->xf[l->nxf].p[0] = (int8_t)rnd(FL_VMODES);
            l->xf[l->nxf].p[1] = (int8_t)(rnd(2) ? FL_VOICE_ANCHOR : 36 + rnd(48));
            l->xf[l->nxf++].p[2] = 2;
        }
        if (!rnd(4)) {   /* a song: scenes (line 1 muted, holding a piece, or its chain) in order */
            int e;
            for (e = 0; e < 4; e++) {
                FlScene *sc = &proj.scene[e];
                sc->used = (uint8_t)(rnd(4) != 0);
                sc->mute = (uint8_t)(rnd(5) == 0);
                memset(sc->hold, FL_HOLD_NONE, sizeof sc->hold);
                if (rnd(2)) sc->hold[0] = (uint8_t)rnd(3);
            }
            proj.nsong = (uint8_t)(1 + rnd(4));
            for (e = 0; e < proj.nsong; e++) { proj.song[e].scene = (uint8_t)rnd(4); proj.song[e].bars = (uint8_t)(1 + rnd(4)); }
            proj.song_on = 1;
            proj.song_start = (uint32_t)(rnd(3) ? 0 : rnd(6));
        }
        fl_project_line_code(&proj, 0, code, sizeof code, FL_CODE_TEST);
        if (codes) { printf("%s\n", code); continue; }
        printf("{\"pattern\":\"");
        for (j = 0; code[j]; j++) { if (code[j] == '"' || code[j] == '\\') putchar('\\'); putchar(code[j]); }
        printf("\",");
        if (fl_compile(&proj, &prog) < 0 || prog.out[0].root < 0) {
            if (prog.out[0].root < 0 && !prog.pool.full) printf("\"haps\":[]}\n"); else printf("\"error\":\"compile\"}\n");
            continue;
        }
        {
            FArena a = {haps, 0, (int)(sizeof haps / sizeof *haps), 0};
            if (fl_query(&prog.pool, prog.out[0].root, (FSpan){fr_int(0), fr_int(cycles)}, &a) < 0) { printf("\"error\":\"overflow\"}\n"); continue; }
            printf("\"haps\":[");
            for (j = 0; j < a.n; j++) {
                const FHap *h = &a.h[j];
                printf(j ? ",[" : "[");
                if (h->has_whole) { rat(h->whole.b); printf(","); rat(h->whole.e); } else printf("null,null");
                printf(","); rat(h->part.b); printf(","); rat(h->part.e);
                if (h->v.kind == FV_LANE) printf(",\"%s\"]", fl_mini_drum_name(h->v.n));
                else printf(",%d]", h->v.n);
            }
            printf("]}\n");
        }
    }
    return 0;
}
