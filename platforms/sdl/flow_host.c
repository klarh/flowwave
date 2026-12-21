/* SPDX-License-Identifier: MPL-2.0
 * flowwave: the Flow layer in the SDL program (the FM-1 simulator: --profile fm1 --panel fm1) */
#include <SDL.h>
#include <stdio.h>
#include <sys/stat.h>
#include "flow_host.h"
#include "../../src/flow/fl_save.h"
#include "kreisel_audio.h"
#include "../../src/flow/fl_ui.h"

static FlSched sched;
static FlUi ui;
static int on;
static SDL_AudioDeviceID dev;
static KAudio *audio;

static void lock(int l) { if (dev) { if (l) SDL_LockAudioDevice(dev); else SDL_UnlockAudioDevice(dev); } }
static int hook(KApp *a, const KAction *e) { (void)a; return fl_ui_action(&ui, e); }
static void note(void *ctx, int t, int n, int vel, int on_) { k_audio_flow_note((KAudio *)ctx, t, n, vel, on_); }
static void locks(void *ctx, int t, int n, int drum, const uint8_t *lk, const int8_t *mod) { (void)drum; k_audio_flow_locks((KAudio *)ctx, t, n, lk, mod); }

/* SAVE's song slots: the patterns beside them, <data>/flow/song1.flw .. song6.flw (written to a .new, then renamed over) */
static char flow_dir[1100];
static int flw_path(char *out, size_t cap, int slot, const char *ext) { return snprintf(out, cap, "%s/song%d.flw%s", flow_dir, slot + 1, ext) < (int)cap; }
static void file_put(void *ctx, const uint8_t *b, uint32_t n) { if (fwrite(b, 1, n, (FILE *)ctx) != n) { /* (checked at the close) */ } }
static int st_write(void *ctx, int slot, const FlProject *p)
{
    char path[1200], tmp[1200];
    FlSink k = {file_put, NULL, 0, 0};
    FILE *f;
    int bad;
    (void)ctx;
    if (!flw_path(path, sizeof path, slot, "") || !flw_path(tmp, sizeof tmp, slot, ".new")) return -1;
    mkdir(flow_dir, 0755);
    if (!(f = fopen(tmp, "wb"))) return -1;
    k.ctx = f;
    fl_save(p, &k);
    bad = ferror(f);
    if (fclose(f) != 0 || bad || rename(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}
static int file_get(void *ctx, uint32_t off, uint8_t *b, uint32_t n) { FILE *f = (FILE *)ctx; return fseek(f, (long)off, SEEK_SET) || fread(b, 1, n, f) != n; }
static int st_read(void *ctx, int slot, FlProject *p)
{
    char path[1200];
    FlSource src = {file_get, NULL, 0};
    FILE *f;
    long n;
    int rc;
    (void)ctx;
    if (!flw_path(path, sizeof path, slot, "") || !(f = fopen(path, "rb"))) return FL_STORE_NONE;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    src.ctx = f; src.len = n > 0 ? (uint32_t)n : 0;
    rc = fl_load(p, &src);
    fclose(f);
    return rc;
}
static void st_erase(void *ctx, int slot) { char path[1200]; (void)ctx; if (flw_path(path, sizeof path, slot, "")) remove(path); }
static const FlStore STORE = {st_write, st_read, st_erase, NULL};

void flow_host_store(KApp *app, const char *data_dir)
{
    if (!on || !data_dir || !*data_dir) return;
    snprintf(flow_dir, sizeof flow_dir, "%s/flow", data_dir);
    fl_ui_set_store(&ui, &STORE);
    if (app->song_from) fl_ui_load_slot(&ui, app->song_from - 1);   /* (the song loaded at the start: its patterns) */
}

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

void flow_host_pump(void) { if (on) { fl_ui_tick(&ui, SDL_GetTicks()); fl_sched_pump(&sched, ui.lock); } }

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
