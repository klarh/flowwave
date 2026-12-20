#!/bin/sh
# Run the FM-1 simulator headless with its console, drive it with tools/flow/drive.py (arguments as drive.py's), stop it.
#   tools/flow/session.sh "knob sel 1" "shot build/shots/a.bmp"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${KREISEL:-$ROOT/build/sim/kreisel}"
PORT="${PORT:-7781}"
mkdir -p "$ROOT/build/shots"
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-dummy}" "$BIN" --profile fm1 --console "$PORT" > "$ROOT/build/shots/sim.log" 2>&1 &
PID=$!
python3 "$ROOT/tools/flow/drive.py" --port "$PORT" --png "$@"
R=$?
kill "$PID" 2>/dev/null; wait "$PID" 2>/dev/null
exit $R
