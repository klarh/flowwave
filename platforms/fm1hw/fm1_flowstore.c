/* SPDX-License-Identifier: MPL-2.0
 * flowwave: Flow's patterns beside each of SAVE's song slots (fl_ui.h's FlStore), on the FM-1's SPI NOR.
 * Included by fm1_main.c after fm1_store.c (it uses the flash driver, ota_fread, ks_mute, ks_crc32, flash_ok, fl_ui).
 *
 * FLASH: [0x097000, 0x0D3000) of what was the outside plugins' region (fm1_plugins.c, emptied for flowwave: 2026-12-20, the
 * user's choice). The update never writes it, and its loader's search for update records skips it (ldr_core.c LDR_DATA_*), so a
 * payload may cross sector ends. Each song slot is an A/B pair of FS_COPY bytes; a copy is a 32-byte commit record (magic "FLWS",
 * the slot and copy, a sequence, the length, the CRC-32 of the payload, the CRC-32 of the record) and the payload, a .flw file
 * (fl_save.h), from 0x100. A write erases the copy that is not the current one, streams the file into it a page at a time,
 * programs the commit record last and reads the copy back: a power cut anywhere leaves the slot as it was. Erasing a slot erases
 * the older copy's record first, then the current one's. */
#include "../../src/flow/fl_save.h"

#define FS_LO 0x00097000u
#define FS_COPY 0x5000u                         /* 5 sectors: the payload's room is FS_COPY - 0x100 */
#define FS_PAYLOAD 0x100u
#define FS_HI (FS_LO + 2u * K_SONG_SLOTS * FS_COPY)
#define FS_MAGIC 0x53574C46u                    /* "FLWS" */
#define FS_OK(off, n) FL_IN(off, n, FS_LO, FS_HI)
_Static_assert(FS_PAYLOAD + FL_SAVE_MAX <= FS_COPY, "the largest project fits a copy");
_Static_assert(FS_HI <= 0xE0000u && FS_LO >= 0x97000u, "inside the old plugins' region: never the app, the staging, the MAC or SAVE");
_Static_assert(PL_HI <= FS_LO || PL_LO >= FS_HI, "the plugins' region (emptied) and Flow's do not meet");

typedef struct { uint32_t magic, slot, seq, len, crc, rsv[2], hcrc; } fs_hdr_t;
_Static_assert(sizeof(fs_hdr_t) == 32u, "commit record layout");
static struct { int8_t known, copy; uint32_t seq, len; } fs_cur[K_SONG_SLOTS];
static struct { int op, rc, slot, copy; uint32_t len; } fs_last;   /* (the console's `flowstat`) op: 1 write 2 read 3 erase */

static uint32_t fs_base(int slot, int copy) { return FS_LO + (uint32_t)(slot * 2 + copy) * FS_COPY; }

static int fs_erase(uint32_t off)
{
    uint32_t took = 0, f;
    int rc;
    if (!FS_OK(off, 0x1000u) || (off & 0xFFFu))
        return -8;
    fm1_wdt_feed();
    f = irq_save();
    ks_mute();
    fm1__led_lines(0);
    rc = FL_FAR(fl_erase4k_ram)(off, &took);
    irq_restore(f);
    fm1_wdt_feed();
    return rc;
}
static int fs_prog(uint32_t off, const void *src, uint32_t n)
{
    if (!FS_OK(off, n))
        return -8;
    fm1_wdt_feed();
    return fl_write(off, src, n);
}

/* a copy's record when it is valid (its payload's CRC streamed), else 0 */
static int fs_valid(int slot, int copy, fs_hdr_t *h)
{
    uint8_t b[256];
    fs_hdr_t t;
    uint32_t c = 0xFFFFFFFFu, off, n, base = fs_base(slot, copy);
    if (ota_fread(base, (uint8_t *)&t, sizeof t) || t.magic != FS_MAGIC || t.slot != (uint32_t)(slot << 1 | copy) || !t.len ||
        t.len > FL_SAVE_MAX || t.hcrc != ks_crc32(&t, sizeof t - 4u))
        return 0;
    for (off = 0; off < t.len; off += n) {
        n = t.len - off > sizeof b ? (uint32_t)sizeof b : t.len - off;
        if (ota_fread(base + FS_PAYLOAD + off, b, n))
            return 0;
        c = ks_crc32_add(c, b, n);
    }
    if (~c != t.crc)
        return 0;
    if (h) *h = t;
    return 1;
}
static int fs_current(int slot)
{
    if (!fs_cur[slot].known) {
        fs_hdr_t a, b;
        const int va = fs_valid(slot, 0, &a), vb = fs_valid(slot, 1, &b);
        int c = -1;
        if (vb && (!va || (b.seq != a.seq && b.seq - a.seq < 0x80000000u))) c = 1, a = b;
        else if (va) c = 0;
        fs_cur[slot].copy = (int8_t)c;
        fs_cur[slot].seq = c >= 0 ? a.seq : 0u;
        fs_cur[slot].len = c >= 0 ? a.len : 0u;
        fs_cur[slot].known = 1;
    }
    return fs_cur[slot].copy;
}

/* the file streamed into the copy a page at a time (erased bytes left as they are) */
typedef struct { uint32_t at, n, crc; int rc; uint8_t b[256] __attribute__((aligned(4))); } fs_sink_t;
static void fs_flush(fs_sink_t *k)
{
    uint32_t i, blank = 1;
    for (i = 0; i < k->n && blank; i++) blank = k->b[i] == 0xFFu;
    if (!k->rc && k->n && !blank) k->rc = fs_prog(k->at, k->b, k->n);
    k->crc = ks_crc32_add(k->crc, k->b, k->n);
    k->at += k->n;
    k->n = 0;
}
static void fs_put(void *ctx, const uint8_t *b, uint32_t n)
{
    fs_sink_t *k = (fs_sink_t *)ctx;
    while (n) {
        uint32_t m = (uint32_t)sizeof k->b - k->n;
        if (m > n) m = n;
        memcpy(k->b + k->n, b, m);
        k->n += m; b += m; n -= m;
        if (k->n == sizeof k->b) fs_flush(k);
    }
}

static fs_sink_t fs_sink;   /* (static: 270 bytes off the stack) */
static struct { int slot, to; uint32_t seq; } fs_w;

/* a write begun: the copy that is not the current one erased, the sink at its payload */
static int fs_begin(int slot)
{
    uint32_t i, base;
    int cur, rc;
    fs_last.op = 1; fs_last.slot = slot;
    if (!flash_ok) return fs_last.rc = -1;
    if (slot < 0 || slot >= K_SONG_SLOTS) return fs_last.rc = -2;
    cur = fs_current(slot);
    fs_w.slot = slot;
    fs_w.seq = cur >= 0 ? fs_cur[slot].seq : 0u;
    fs_w.to = cur == 0 ? 1 : 0;
    base = fs_base(slot, fs_w.to);
    fs_cur[slot].known = 0;
    for (i = 0; i < FS_COPY; i += 0x1000u)
        if ((rc = fs_erase(base + i)) != 0) return fs_last.rc = rc;
    memset(&fs_sink, 0, sizeof fs_sink);
    fs_sink.at = base + FS_PAYLOAD;
    fs_sink.crc = 0xFFFFFFFFu;
    return fs_last.rc = 0;
}
/* the write ended: the last page, then the commit record, then read back */
static int fs_commit(void)
{
    fs_hdr_t h, chk;
    const uint32_t base = fs_base(fs_w.slot, fs_w.to), len = fs_sink.at + fs_sink.n - (base + FS_PAYLOAD);
    int rc;
    fs_flush(&fs_sink);
    if (fs_sink.rc) return fs_last.rc = fs_sink.rc;
    if (!len || len > FL_SAVE_MAX) return fs_last.rc = -2;
    memset(&h, 0xFF, sizeof h);
    h.magic = FS_MAGIC;
    h.slot = (uint32_t)(fs_w.slot << 1 | fs_w.to);
    h.seq = fs_w.seq + 1u;
    h.len = len;
    h.crc = ~fs_sink.crc;
    h.hcrc = ks_crc32(&h, sizeof h - 4u);
    if ((rc = fs_prog(base, &h, sizeof h)) != 0) return fs_last.rc = rc;   /* the commit record, last */
    if (!fs_valid(fs_w.slot, fs_w.to, &chk) || memcmp(&chk, &h, sizeof h)) return fs_last.rc = -7;
    fs_last.copy = fs_w.to; fs_last.len = len;
    return fs_last.rc = 0;
}

static int fs_write(void *ctx, int slot, const FlProject *p)
{
    FlSink s;
    int rc;
    (void)ctx;
    if ((rc = fs_begin(slot)) != 0) return rc;
    s.put = fs_put; s.ctx = &fs_sink;
    fl_save(p, &s);
    return fs_commit();
}

static uint32_t fs_src_base;
static int fs_get(void *ctx, uint32_t off, uint8_t *b, uint32_t n) { (void)ctx; return ota_fread(fs_src_base + FS_PAYLOAD + off, b, n) ? -1 : 0; }
static int fs_read(void *ctx, int slot, FlProject *p)
{
    FlSource src;
    int cur;
    (void)ctx;
    fs_last.op = 2; fs_last.slot = slot;
    if (!flash_ok || slot < 0 || slot >= K_SONG_SLOTS) return fs_last.rc = -1;
    if ((cur = fs_current(slot)) < 0) return fs_last.rc = FL_STORE_NONE;
    fs_src_base = fs_base(slot, cur);
    src.get = fs_get; src.ctx = 0; src.len = fs_cur[slot].len;
    fs_last.copy = cur; fs_last.len = src.len;
    return fs_last.rc = fl_load(p, &src);
}

static void fs_erase_slot(void *ctx, int slot)
{
    int cur;
    (void)ctx;
    fs_last.op = 3; fs_last.slot = slot;
    if (!flash_ok || slot < 0 || slot >= K_SONG_SLOTS) return;
    cur = fs_current(slot);
    fs_cur[slot].known = 0;
    if (cur >= 0) fs_last.rc = fs_erase(fs_base(slot, cur ? 0 : 1));   /* the older first: cut between, the slot is still there */
    fs_last.rc |= fs_erase(fs_base(slot, cur >= 0 ? cur : 0));
}

static const FlStore FS_STORE = {fs_write, fs_read, fs_erase_slot, 0};
