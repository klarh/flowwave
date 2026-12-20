/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow layer in the SDL program (the FM-1 simulator: --profile fm1 --panel fm1) */
#include <SDL.h>
#include "flow_host.h"
#include "kreisel_audio.h"
#include "../../src/flow/fl_ui.h"

static FlSched sched;
static FlUi ui;
static int on;
static SDL_AudioDeviceID dev;
static KAudio *audio;

static void lock(int l) { if (dev) { if (l) SDL_LockAudioDevice(dev); else SDL_UnlockAudioDevice(dev); } }
static int hook(KApp *a, const KAction *e) { (void)a; return fl_ui_action(&ui, e); }
static void note(void *ctx, int t, int n, int vel, int on_) { k_audio_note((KAudio *)ctx, t, n, vel, on_); }
static void locks(void *ctx, int t, int n, int drum, const uint8_t *lk, const int8_t *mod) { (void)drum; k_audio_flow_locks((KAudio *)ctx, t, n, lk, mod); }

int flow_host_init(KApp *app)
{
    fl_sched_init(&sched, 48000, note, NULL);
    sched.locks = locks;
    if (!fl_ui_init(&ui, app, &sched, NULL, NULL)) return 0;
    k_flow_hook = hook;
    on = 1;
    return 1;
}

void flow_host_audio(SDL_AudioDeviceID d, KAudio *a, uint32_t rate)
{
    if (!on) return;
    sched.rate = rate;
    sched.ctx = a;
    audio = a;
    dev = d;
    ui.lock = lock;
}

int flow_host_active(void) { return on && ui.active; }

void flow_host_pump(void) { if (on) fl_sched_pump(&sched, ui.lock); }

const GCanvas *flow_host_draw(uint32_t now_ms, int *busy)
{
    const int b = fl_ui_draw(&ui, now_ms);
    if (busy) *busy = b;
    return fl_ui_canvas(&ui);
}

const GCanvas *flow_host_canvas(void) { return fl_ui_canvas(&ui); }

typedef struct { float *out; } Slice;
static void render(void *ctx, uint32_t off, uint32_t n) { k_audio_render(audio, ((Slice *)ctx)->out + 2 * off, n); }

void flow_host_render(KAudio *a, float *stereo, size_t frames)
{
    Slice s = {stereo};
    if (!on || !audio) { k_audio_render(a, stereo, frames); return; }
    fl_sched_block(&sched, (uint32_t)frames, render, &s);
}
