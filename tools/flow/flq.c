/* SPDX-License-Identifier: MPL-2.0
 * flq: query a mini-notation pattern with flowwave's engine and print its events as JSON lines, one pattern a line of stdin
 * (or the arguments). The output matches tests/flow/strudel_ref.mjs's, so the two can be diffed.
 *   flq [--cycles N] [--drums] ["pattern" ...]  */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/flow/fl_pat.h"
#include "../../src/flow/fl_mini.h"

static FPool pool;
static FHap haps[4096];

static void rat(FRat r) { printf("\"%d/%d\"", r.n, r.d); }

static int run(const char *pat, int cycles, int flags)
{
    FArena a = {haps, 0, 4096, 0};
    const char *err;
    int root, i;
    fl_pool_reset(&pool);
    root = fl_mini_ex(&pool, pat, flags, &err);
    printf("{\"pattern\":\"%s\",", pat);
    if (root < 0) { printf("\"error\":%d}\n", (int)(err - pat)); return 1; }
    if (fl_query(&pool, root, (FSpan){fr_int(0), fr_int(cycles)}, &a) < 0) { printf("\"error\":\"overflow\"}\n"); return 1; }
    printf("\"haps\":[");
    for (i = 0; i < a.n; i++) {
        const FHap *h = &haps[i];
        printf(i ? ",[" : "[");
        if (h->has_whole) { rat(h->whole.b); printf(","); rat(h->whole.e); } else printf("null,null");
        printf(","); rat(h->part.b); printf(","); rat(h->part.e);
        if (h->v.kind == FV_LANE) printf(",\"%s\"]", fl_mini_drum_name(h->v.n));
        else printf(",%d]", h->v.n);
    }
    printf("]}\n");
    return 0;
}

int main(int argc, char **argv)
{
    int cycles = 4, flags = 0, i, any = 0, bad = 0;
    char line[1024];
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--cycles") && i + 1 < argc) cycles = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--drums")) flags |= FL_MINI_DRUMS;
        else { bad |= run(argv[i], cycles, flags); any = 1; }
    }
    if (!any)
        while (fgets(line, sizeof line, stdin)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0] && line[0] != '#') bad |= run(line, cycles, flags);
        }
    return bad;
}
