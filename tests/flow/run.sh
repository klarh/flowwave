#!/bin/sh
# flowwave's differential test: Strudel (pinned in package.json) against flowwave's engine on corpus.txt.
# Needs Node.js and `npm install` here once; skipped without them.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT="${FLOW_OUT:-$ROOT/build/flow}"
CYCLES="${CYCLES:-4}"
command -v node >/dev/null || { echo "flow diff: no node, skipped"; exit 0; }
[ -d "$HERE/node_modules/@strudel/mini" ] || { echo "flow diff: run 'npm install' in tests/flow, skipped"; exit 0; }
mkdir -p "$OUT"
${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -o "$OUT/flq" "$ROOT/tools/flow/flq.c" "$ROOT/src/flow/fl_pat.c" "$ROOT/src/flow/fl_voicing.c" "$ROOT/src/flow/fl_mini.c" -lm
${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -I"$ROOT/src/flow" -o "$OUT/flproj" "$ROOT/tools/flow/flproj.c" "$ROOT/src/flow/fl_graph.c" "$ROOT/src/flow/fl_pat.c" "$ROOT/src/flow/fl_voicing.c" "$ROOT/src/flow/fl_mini.c" -lm
LINES="${LINES:-300}"
"$OUT/flproj" --codes "$LINES" > "$OUT/codes.txt"
(cd "$HERE" && node strudel_code.mjs --cycles 8 < "$OUT/codes.txt" | grep "^{" > "$OUT/lines_ref.jsonl")
"$OUT/flproj" --ours "$LINES" --cycles 8 > "$OUT/lines_ours.jsonl"
echo "random lines (pieces, chains, transforms):"
node "$HERE/compare.mjs" "$OUT/lines_ref.jsonl" "$OUT/lines_ours.jsonl" || fail=1
for c in "$HERE"/corpus*.txt; do
    flags=""
    case "$c" in *drums*) flags="--drums" ;; esac
    (cd "$HERE" && node strudel_ref.mjs --cycles "$CYCLES" $flags < "$c" | grep '^{' > "$OUT/ref.jsonl")
    grep -v '^#' "$c" | grep -v '^$' | "$OUT/flq" --cycles "$CYCLES" $flags > "$OUT/ours.jsonl" || true
    echo "$(basename "$c"):"
    node "$HERE/compare.mjs" "$OUT/ref.jsonl" "$OUT/ours.jsonl" || fail=1
done
exit ${fail:-0}
