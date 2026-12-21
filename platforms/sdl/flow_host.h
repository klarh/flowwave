/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow layer in the SDL program */
#ifndef FLOW_HOST_H
#define FLOW_HOST_H
#include <SDL.h>
#include <stddef.h>
#include "kreisel.h"
#include "kreisel_audio.h"
#include "gfx.h"

int flow_host_init(KApp *app);                                    /* 1: Flow is on (the FM-1's profile) */
void flow_host_audio(SDL_AudioDeviceID dev, KAudio *a, uint32_t rate);   /* the audio opened (before it is unpaused) */
void flow_host_store(KApp *app, const char *data_dir);             /* SAVE's song slots keep the patterns: <data>/flow (and the song loaded at the start: its) */
int flow_host_active(void);                                       /* Flow has the screen */
void flow_host_pump(void);                                        /* every pass of the main loop: the queries ahead of the sound */
const GCanvas *flow_host_draw(uint32_t now_ms, int *busy);   /* draws the frame */
const GCanvas *flow_host_canvas(void);                            /* the last frame drawn */
void flow_host_render(KAudio *a, float *stereo, size_t frames);   /* the audio callback's render, with the pattern's notes */

#endif
