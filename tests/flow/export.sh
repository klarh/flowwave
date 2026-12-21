#!/bin/sh
# flexport against Strudel: random projects (songs among them) exported as Strudel programs, evaluated by Strudel itself, each
# line's onsets counted and compared with what flowwave's scheduler plays; and their MIDI files' structure checked.
#   FLEXPORT=build/sim/flexport sh tests/flow/export.sh [N]
HERE="$(cd "$(dirname "$0")" && pwd)"
N="${1:-60}"
OUT="${FLOW_OUT:-/tmp}/export"
mkdir -p "$OUT"
[ -d "$HERE/node_modules/@strudel/core" ] || { echo "export: no node_modules (npm install in tests/flow): skipped"; exit 0; }
bad=0
i=1
while [ "$i" -le "$N" ]; do
    f="$OUT/r$i.flw"
    "$FLEXPORT" random "$i" "$f" || { echo "random $i failed"; exit 1; }
    "$FLEXPORT" strudel "$f" > "$OUT/r$i.js"
    bars=6
    node "$HERE/strudel_export.mjs" "$bars" < "$OUT/r$i.js" 2>/dev/null | grep -v '^$' | grep -E '^[0-9]' > "$OUT/theirs.txt"
    "$FLEXPORT" count "$f" "$bars" > "$OUT/ours.txt"
    if ! cmp -s "$OUT/theirs.txt" "$OUT/ours.txt"; then
        echo "project $i: Strudel and flowwave differ"; paste "$OUT/theirs.txt" "$OUT/ours.txt"; bad=$((bad + 1))
    fi
    "$FLEXPORT" midi "$f" "$OUT/r$i.mid" 2>/dev/null || { echo "midi $i failed"; bad=$((bad + 1)); }
    python3 - "$OUT/r$i.mid" <<'PY' || bad=$((bad + 1))
import sys
d = open(sys.argv[1], "rb").read()
assert d[:4] == b"MThd" and int.from_bytes(d[8:10], "big") == 1, "header"
ntr, pos = int.from_bytes(d[10:12], "big"), 14
for t in range(ntr):
    assert d[pos:pos + 4] == b"MTrk", f"track {t}"
    n = int.from_bytes(d[pos + 4:pos + 8], "big"); e = pos + 8 + n; p = pos + 8; held = {}; run = 0
    while p < e:
        v = 0
        while True:
            b = d[p]; p += 1; v = v << 7 | (b & 127)
            if not b & 128: break
        st = d[p]; p += 1
        if st == 0xFF:
            ty, ln = d[p], d[p + 1]; p += 2 + ln
            if ty == 0x2F: break
            continue
        k = (st & 15, d[p]); vel = d[p + 1]; p += 2
        if st & 0xF0 == 0x90 and vel: held[k] = held.get(k, 0) + 1
        else: held[k] = held.get(k, 0) - 1
    assert p == e, f"track {t}: its length"
    assert all(v == 0 for v in held.values()), f"track {t}: a note left held"
    pos = e
assert pos == len(d), "trailing bytes"
PY
    i=$((i + 1))
done
echo "export: $N projects: $((N - bad)) match Strudel and give sound MIDI files"
[ "$bad" -eq 0 ]
