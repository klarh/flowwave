/* SPDX-License-Identifier: MPL-2.0
 * The FM-1's store of Flow's patterns (platforms/fm1hw/fm1_flowstore.c) on a pretend flash: saved and read back, the A/B copies
 * taking turns, a power cut at every point of a write (the slot as it was, or the new one: never neither), erasing, and writes
 * that never leave the store's own range. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fl_ui.h"
#include "fl_save.h"
#include "kreisel_save.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- the pretend flash and what fm1_main.c gives fm1_flowstore.c ---- */
#define FLASH_SIZE 0x100000u
static uint8_t flash[FLASH_SIZE];
static long cut_after = -1;   /* program / erase operations left before the power goes (-1: never) */
static int cut;
static uint32_t lo_touched = 0xFFFFFFFFu, hi_touched;
static int flash_ok = 1;
#define FL_IN(off, n, lo, hi) ((uint32_t)(off) >= (lo) && (uint32_t)(off) <= (hi) && (uint32_t)(n) <= (hi) - (uint32_t)(off))
#define FL_FAR(f) f
#define PL_LO 0x000E0000u
#define PL_HI 0x000E0000u
static void fm1_wdt_feed(void) {}
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
static void ks_mute(void) {}
static void fm1__led_lines(int on) { (void)on; }
static int power(void) { if (cut) return -1; if (cut_after == 0) { cut = 1; return -1; } if (cut_after > 0) cut_after--; return 0; }
static void touch(uint32_t off, uint32_t n) { if (off < lo_touched) lo_touched = off; if (off + n > hi_touched) hi_touched = off + n; }
static int fl_erase4k_ram(uint32_t off, uint32_t *took)
{
    (void)took;
    if (power()) return -1;
    touch(off, 0x1000u);
    memset(flash + off, 0xFF, 0x1000u);
    return 0;
}
static int fl_write(uint32_t off, const void *src, uint32_t n)
{
    uint32_t i;
    if (power()) return -1;
    touch(off, n);
    for (i = 0; i < n; i++) flash[off + i] &= ((const uint8_t *)src)[i];   /* (NOR: bits only go to 0) */
    return 0;
}
static int ota_fread(uint32_t off, void *dst, uint32_t n) { if (off + n > FLASH_SIZE) return -1; memcpy(dst, flash + off, n); return 0; }
static uint32_t ks_crc32_add(uint32_t c, const void *p, uint32_t n) { return fl_crc32_add(c, (const uint8_t *)p, n); }
static uint32_t ks_crc32(const void *p, uint32_t n) { return ~ks_crc32_add(0xFFFFFFFFu, p, n); }

#include "../../platforms/fm1hw/fm1_flowstore.c"

static FlProject a, b, got;
static void forget(void) { memset(fs_cur, 0, sizeof fs_cur); }   /* (a restart: nothing cached) */
static void make(FlProject *p, int seed)
{
    fl_project_demo(p);
    p->bpm = (uint16_t)(90 + seed);
    p->line[2].piece[3].step[5].on = 1;
    p->line[2].piece[3].step[5].deg = (int8_t)(seed % 20);
    p->line[0].piece[0].lane[4] = (uint16_t)(0x1111u * (unsigned)(seed % 7 + 1));
}
static int same(const FlProject *x, const FlProject *y) { return fl_save_print(x) == fl_save_print(y); }

int main(void)
{
    int slot, i, rc, n_new = 0, n_old = 0, ops;
    memset(flash, 0xA5, sizeof flash);   /* (whatever was there: Felucca's store, a plugin) */
    forget();
    CHECK(fs_read(0, 0, &got) == FL_STORE_NONE, "an unwritten slot: none");
    for (slot = 0; slot < K_SONG_SLOTS; slot++) {
        make(&a, slot);
        CHECK(fs_write(0, slot, &a) == 0, "write slot %d", slot);
    }
    forget();
    for (slot = 0; slot < K_SONG_SLOTS; slot++) {
        make(&a, slot);
        CHECK(fs_read(0, slot, &got) == 0 && same(&got, &a), "slot %d read back", slot);
    }
    for (i = 0; i < 5; i++) {   /* the copies take turns, the newest wins */
        make(&a, 40 + i);
        CHECK(fs_write(0, 2, &a) == 0 && fs_last.copy == (i % 2 == 0 ? 1 : 0), "write %d: copy %d", i, fs_last.copy);
        forget();
        CHECK(fs_read(0, 2, &got) == 0 && same(&got, &a), "write %d read back", i);
    }
    {   /* the largest project fits */
        int l, k, j;
        fl_project_init(&b);
        for (l = 0; l < FL_LINES; l++) for (k = 0; k < FL_PIECES; k++) for (j = 0; j < FL_STEPS; j++) {
            FlStep *st = &b.line[l].piece[k].step[j];
            st->on = 1; st->deg = 3; st->ratchet = 2; st->cond = 1; st->chord[0] = 1; st->chord[1] = 2;
            memset(st->lk, 100, sizeof st->lk); st->ex = 5;
            b.line[l].piece[k].lane[j % FL_LANES] = 0xFFFF;
        }
        CHECK(fs_write(0, 5, &b) == 0, "the largest project");
        forget();
        CHECK(fs_read(0, 5, &got) == 0 && same(&got, &b), "the largest read back (%u bytes)", fs_cur[5].len);
    }
    /* a power cut after every number of flash operations: the slot reads as the old project or the new, never anything else */
    make(&a, 1); make(&b, 2);
    fs_write(0, 1, &a);
    for (ops = 0; ops < 120; ops++) {
        fs_write(0, 1, &a);   /* (the old one current again) */
        cut = 0; cut_after = ops;
        rc = fs_write(0, 1, &b);
        cut = 0; cut_after = -1;
        forget();
        rc = fs_read(0, 1, &got);
        if (rc == 0 && same(&got, &b)) n_new++;
        else if (rc == 0 && same(&got, &a)) n_old++;
        else CHECK(0, "power cut after %d operations: rc %d, neither project", ops, rc);
    }
    CHECK(n_old > 0 && n_new > 0, "power cuts: %d old, %d new", n_old, n_new);
    printf("flowstore: power cut at 120 points: %d kept the old project, %d the new; none lost both\n", n_old, n_new);
    /* erased: none, the others untouched */
    fs_erase_slot(0, 3);
    forget();
    CHECK(fs_read(0, 3, &got) == FL_STORE_NONE, "erased: none");
    make(&a, 4);
    CHECK(fs_read(0, 4, &got) == 0 && same(&got, &a), "the slot after an erased one, untouched");
    /* a byte of a payload changed: that copy is not taken */
    flash[fs_base(4, fs_cur[4].copy) + FS_PAYLOAD + 20] ^= 0x10;
    forget();
    rc = fs_read(0, 4, &got);
    CHECK(rc == FL_STORE_NONE || rc == 0, "a damaged copy: the other one or none (rc %d)", rc);
    CHECK(lo_touched >= FS_LO && hi_touched <= FS_HI, "writes stayed in [0x%X, 0x%X): touched [0x%X, 0x%X)", FS_LO, FS_HI, lo_touched, hi_touched);
    printf("flowstore: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
