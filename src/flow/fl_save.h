/* SPDX-License-Identifier: MPL-2.0
 * flowwave: a project as bytes (a ".flw"): what is kept in flash beside Fune's song slot (its sounds), and what moves to and
 * from a computer. No malloc: written through a sink, read through a source, a few bytes at a time (the FM-1 has no room for a
 * 15 KB buffer).
 *
 * File: "FLWV", u8 version, u8 lines, u16 reserved (0), the body, u32 CRC-32 (zlib's) of everything before it. Little-endian.
 * Body: the project's own values (tempo, holds, perform's every-n, the song, the used scenes), then each line: kind, instrument,
 * octave, scale, key, mute, the chain, the transforms, and only the pieces that differ from an empty one. Of a piece: its length,
 * the lanes that are set, and the steps that differ from an empty step, each with a byte saying which of its values follow.
 * Not kept (the UI's): the view, the line and piece in hand, the cursors, the perform transforms held, where the song started. */
#ifndef FL_SAVE_H
#define FL_SAVE_H
#include <stdint.h>
#include "fl_graph.h"

#define FL_SAVE_VERSION 2   /* 2: each line's LEVEL */
#define FL_SAVE_MAGIC "FLWV"
/* the most fl_save writes: header 8, project 136, a line 55 + its pieces 229 each, the CRC 4 */
#define FL_SAVE_MAX (8u + 136u + FL_LINES * (55u + FL_PIECES * 229u) + 4u)

typedef struct {
    void (*put)(void *ctx, const uint8_t *b, uint32_t n);   /* 0: bytes only counted (and the CRC kept) */
    void *ctx;
    uint32_t n, crc;   /* (fl_save's) */
} FlSink;

typedef struct {
    int (*get)(void *ctx, uint32_t off, uint8_t *b, uint32_t n);   /* 0 read */
    void *ctx;
    uint32_t len;      /* the file's bytes */
} FlSource;

enum { FL_LOAD_OK = 0, FL_LOAD_ERR_READ = -1, FL_LOAD_ERR_MAGIC = -2, FL_LOAD_ERR_VERSION = -3, FL_LOAD_ERR_CRC = -4,
       FL_LOAD_ERR_SHORT = -5 };

uint32_t fl_crc32_add(uint32_t c, const uint8_t *b, uint32_t n);   /* c from 0xFFFFFFFF, the CRC is ~c */
/* the project's bytes into s; returns their count (<= FL_SAVE_MAX) */
uint32_t fl_save(const FlProject *p, FlSink *s);
/* a fingerprint of what fl_save would write (its length and CRC): a change undone is no change */
uint32_t fl_save_print(const FlProject *p);
/* a file read into p. Its header and CRC are checked first: refused (FL_LOAD_ERR_*), p is as it was. Else p is replaced, every
 * value brought into its range (FL_LOAD_ERR_SHORT: the body ended early, p has what came before) */
int fl_load(FlProject *p, const FlSource *src);
/* a file's header and CRC, as fl_load checks them (nothing loaded): FL_LOAD_OK or its refusal */
int fl_check(const FlSource *src);
/* the same from memory */
int fl_load_mem(FlProject *p, const uint8_t *b, uint32_t n);

#endif
