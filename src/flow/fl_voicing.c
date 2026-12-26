/* SPDX-License-Identifier: AGPL-3.0-or-later
 * fl_voicing: chord voicing as Strudel's voicing() does it: a port of renderVoicing (packages/tonal/tonleiter.mjs) and the
 * tables of its default 'ireal' dictionary (fl_voicings.h, generated from packages/tonal/ireal.mjs), @strudel/tonal 1.3.0.
 * Strudel is Copyright (C) Felix Roos and the Strudel contributors, AGPL-3.0-or-later (https://codeberg.org/uzu/strudel).
 * This file and fl_voicings.h are under the same licence (LICENSE-AGPL-3.0.txt); the rest of flowwave is MPL-2.0, which lets
 * the two be combined (MPL-2.0 s. 3.3): a program built with this file, the FM-1 firmware and the desktop simulator, is as a
 * whole distributed under the AGPL. See LICENSING.md. */
#include <string.h>
#include "fl_pat.h"

#include "fl_voicings.h"
#define NQUAL ((int)(sizeof QUAL / sizeof *QUAL))
int fl_chord_count(void) { return NQUAL; }
const char *fl_chord_sym(int q) { return q >= 0 && q < NQUAL ? QUAL[q].sym : "?"; }
int fl_chord_find(const char *s, int len)
{
    int q;
    for (q = 0; q < NQUAL; q++) if ((int)strlen(QUAL[q].sym) == len && !strncmp(QUAL[q].sym, s, (size_t)len)) return q;
    return -1;
}
static int vmod(int n, int m) { return ((n % m) + m) % m; }
/* renderVoicing: the voicing whose target (top: below, duck; bottom: above, root) is the fewest semitones from the anchor's
 * pitch class (the first of the nearest; root: always the first), placed so that its target is that far from the anchor */
int fl_chord_notes(int chord, int anchor, int mode, int *out)
{
    const int q = chord & 31, rc = (chord >> 5) % 12, ac = vmod(anchor, 12);
    const int top = mode == FL_VMODE_BELOW || mode == FL_VMODE_DUCK, mult = top ? 1 : -1;
    const uint8_t *v, *best = NULL;
    int i, k, n = 0, min = 99, bd = 0;
    if (q >= NQUAL) return 0;
    v = &VDATA[QUAL[q].at];
    for (i = 0; i < QUAL[q].nv; i++, v += v[0] + 1) {
        const int t = top ? v[v[0]] : v[1], d = vmod((ac - t - rc) * mult, 12);
        if (d < min || (mode == FL_VMODE_ROOT && !i)) { min = d; best = v; bd = d * mult; }
        if (mode == FL_VMODE_ROOT) break;
    }
    if (!best) return 0;
    {
        const int t = top ? best[best[0]] : best[1], base = anchor - bd - t;
        for (k = 1; k <= best[0]; k++) {
            const int m = base + best[k];
            if (mode == FL_VMODE_DUCK && m == anchor) continue;
            out[n++] = m;
        }
    }
    return n;
}
