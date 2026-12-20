#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""flowwave: take the three SDK files fm1pkg.py needs (uboot.boot, cfg_tool.bin, eq_cfg_hw.bin) back out of a released
Fune / Felucca .fwsc, for when the AC79 SDK cannot be fetched. fm1pkg.py copies them in unchanged (uboot.boot plain in
the flash head, the other two under the SFC cipher with the chip key): this undoes exactly those steps.

Nothing is written unless all three match the SHA-256s get_sdk.sh pins (the bytes Fune was tested with).

    fm1_sdk_from_fwsc.py RELEASE.fwsc OUT_DIR [--key 0x980F]
    AC79_SDK=OUT_DIR platforms/fm1hw/build.sh
"""
import argparse, hashlib, struct, sys
from pathlib import Path

PINNED = {
    "uboot.boot": "4e3b4c220dc96641cb5a723f41e68ce41d5261ae9434bb33fbd7f2c59976ded4",
    "cfg_tool.bin": "276579954f076886a6a7694f65dc71c034a63a2c204b76749065c0ac7b010d1b",
    "cfg/eq_cfg_hw.bin": "41167491bffed4651750719c973d2758adeb9021a5670d02d6a53c85ed80ea7d",
}
BLOCKS = 20          # fm1pkg.ufw: a marker byte after each of the first 20 0x2F-byte blocks
HEAD = 0x4000        # the app area starts here in flash.bin


def enc(buf, off, size, key=0xFFFF):   # fm1pkg.enc: an XOR stream, its own inverse
    for i in range(size):
        buf[off + i] ^= key & 0xFF
        key = ((key << 1) ^ (0x1021 if key & 0x8000 else 0)) & 0xFFFF


def sfc(buf, off, size, base, key):    # fm1pkg.sfc
    for i in range(0, size, 32):
        enc(buf, off + i, min(size - i, 32), key ^ ((off + i - base) >> 2))


def entry(b, o):
    _crc, _dcrc, off, size, flags, _rs, idx, name = struct.unpack_from("<HHIIBBH16s", b, o)
    return off, size, flags, idx, name.split(b"\0")[0].decode("latin-1")


def flash_bin(fwsc):
    logical = bytearray()
    for i in range(BLOCKS):
        logical += fwsc[i * 0x30:i * 0x30 + 0x2F]
    logical += fwsc[BLOCKS * 0x30:]
    hdr = bytearray(logical[:0x40]); enc(hdr, 0, 0x40)
    n = struct.unpack_from("<H", hdr, 8)[0]
    for i in range(n):
        e = bytearray(logical[0x40 + 0x50 * i:0x40 + 0x50 * (i + 1)]); enc(e, 0, 0x50)
        _typ, _i, _crc, _z, off, ln, _al = struct.unpack_from("<HHHHIII", e, 0)
        if e[0x40:0x50].split(b"\0")[0] == b"flash.bin":
            return bytes(logical[off:off + ln])
    raise SystemExit("no flash.bin in this package")


def extract(f, key):
    out = {}
    head = bytearray(f[:HEAD])
    for o in range(32, 32 * 6, 32):    # the JLFS entries after the header, each under ENC 0xFFFF
        e = bytearray(head[o:o + 32]); enc(e, 0, 32)
        off, size, _fl, _ix, name = entry(e, 0)
        if name == "uboot.boot":
            out["uboot.boot"] = bytes(f[off:off + size])
    area = bytearray(f[HEAD:]); sfc(area, 0, len(area), 0, key)
    _a, blk, _fl, _ix, name = entry(area, 0)
    if name != "app_area_head":
        raise SystemExit(f"the app area did not decode (got {name!r}): another --key?")
    o = 32
    while o < 0x120:
        off, size, _fl, _ix, name = entry(area, o)
        if name == "cfg_tool.bin":
            out["cfg_tool.bin"] = bytes(area[off:off + size])
        o += 32
    _o, _s, _fl, _ix, name = entry(area, blk)           # the cfg directory after the block
    off, size, _fl, _ix, name2 = entry(area, blk + 32)
    if name == "cfg" and name2 == "eq_cfg_hw.bin":
        out["cfg/eq_cfg_hw.bin"] = bytes(area[blk + off:blk + off + size])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("fwsc"); ap.add_argument("out")
    ap.add_argument("--key", type=lambda s: int(s, 0), default=0x980F)
    a = ap.parse_args()
    files = extract(flash_bin(Path(a.fwsc).read_bytes()), a.key)
    ok = True
    for rel, want in PINNED.items():
        got = hashlib.sha256(files[rel]).hexdigest() if rel in files else None
        print(f"{'ok  ' if got == want else 'BAD '} {rel:20} {got or 'not found'}")
        ok &= got == want
    if not ok:
        sys.exit("not the pinned files: nothing written")
    for rel, data in files.items():
        p = Path(a.out) / "cpu" / "wl82" / "tools" / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    print(f"written under {a.out}: AC79_SDK={a.out} platforms/fm1hw/build.sh")


if __name__ == "__main__":
    main()
