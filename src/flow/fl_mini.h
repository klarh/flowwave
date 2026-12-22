/* SPDX-License-Identifier: MPL-2.0
 * flowwave: mini-notation */
#ifndef FL_MINI_H
#define FL_MINI_H
#include "fl_pat.h"

enum { FL_MINI_DRUMS = 1, FL_MINI_CHORDS = 2 };   /* FL_MINI_CHORDS: atoms are chord symbols (Am7, Eb, F#o), FV_CHORD */   /* drum names (bd sd hh ...) are lanes, before note names (cb is the cowbell, not C flat) */

int fl_mini_ex(FPool *p, const char *s, int flags, const char **err);
int fl_mini_atom(const char *a, int len, int flags, FVal *v);
int fl_mini_drum_count(void);
const char *fl_mini_drum_name(int lane);

#endif
