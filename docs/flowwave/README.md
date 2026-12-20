# flowwave

Strudel Flow–style pattern firmware for the M-VAVE FM-1, built on [Fune](https://github.com/hugelton/Fune) (vendored at
`be4f494`, 0.0.3-alpha+13). The plan is [PLAN.md](PLAN.md). flowwave is not Fune and not made or endorsed by Hügelton
Instruments; it is based on Fune (see `TRADEMARK.md`).

## Why Fune and not Felucca

The plan was written for Felucca. The repo is based on Fune instead (decided 2026-12-19), for these reasons:

- **Felucca 1.x is now Legacy.** Its README says it gets bug fixes only. Fune is the same author's active successor, and
  both use the same hardware layer (felucca-bsp), update loader, package format and install path.
- **The UI can be built on the desktop.** Fune's core takes input as platform-neutral `KAction`s and draws to a canvas.
  Its SDL program simulates the FM-1 (`--profile fm1 --panel fm1`) and builds natively on Linux. Felucca only has a
  WebAssembly demo.
- **A small seam.** Flow plugs in through one input hook (`k_flow_hook` in `k_dispatch`), one draw call and one audio
  render wrapper. Fune's sound engines, effects and SOUND/ENV/LFO/FX pages are used as they are.
- **Licence.** Fune is MPL-2.0, which is file-level, so flowwave's own files are under no further obligation. The plan's
  Strudel licensing note still applies: Strudel runs only in the dev-time diff test and never ships.

The cost: Fune is alpha, and on the FM-1 it is "Beta, tested on the earlier flash chip only". Our unit has the newer
UC25HQ80 chip. Fune's firmware does accept that chip's JEDEC ID (`fm1_main.c: FM1_JEDEC_OK`), and Felucca 1.8.2+ has been
used on it. Treat the first hardware flash as the risky step the plan says it is: take a full flash backup with
FM-1 Transporter first.

## Layout

| Where | What |
| --- | --- |
| `src/flow/fl_rat.h` | exact rational time (32-bit, int64 in between) |
| `src/flow/fl_pat.[ch]` | the pattern engine: a node pool, queries into an arena, no malloc |
| `src/flow/fl_mini.[ch]` | the mini-notation subset |
| `src/flow/fl_graph.[ch]` | the project: tracks as chains (PAD/BEAT source + transforms), code text, compilation |
| `src/flow/fl_sched.[ch]` | the scheduler: notes at their frames, edits swapped in at the next cycle |
| `src/flow/fl_ui.[ch]` | the Flow screen and the FM-1's controls |
| `platforms/sdl/flow_host.c` | Flow inside the SDL program |
| `tests/flow/` | `flow_test.c` (host tests); `run.sh` + `corpus*.txt`, the differential test against Strudel |
| `tools/flow/` | `flq` (query a pattern), `drive.py` / `session.sh` (drive the simulator headless, take screenshots) |

## Build, run, test

```
cmake -S . -B build/sim -DKREISEL_APP_TRACKS=4      # four tracks, as on the FM-1
cmake --build build/sim -j16
build/sim/kreisel --profile fm1 --panel fm1          # the simulator (--no-flow: Fune's own screens)
(cd tests/flow && npm install)                       # once: Strudel 1.3.0, for the diff test (dev only)
(cd build/sim && ctest)                              # Fune's tests, flow_test, flow_strudel_diff
```

Headless sessions for UI work (screenshots land in `build/shots/`, also as 3x PNGs):

```
tools/flow/session.sh "knob sel 1" "key 0 down" "knob k1 2" "shot build/shots/a.bmp" "key 0 up" "btn play" "sleep 1" "shot build/shots/b.bmp"
```

Console commands: `btn NAME` (octdn octup fx sel env lfo edit glo home save arp seq play rec), `knob sel|algo|k1..k4|presets
DELTA`, `key ID down|up` (0..15 white, 16..26 black), `home down|up`, `shot FILE` (paths under 128 characters).

## Controls (Flow)

| Control | Does |
| --- | --- |
| SELECT encoder | the focus: along a track's chain, then on to the next track (each chain ends in "+") |
| ALGORITHM encoder | the focused node's kind. On "+" it adds a transform; on a transform, "-" removes it; on the source, PAD or BEAT |
| K1..K4 | the focused node's values. With a white key held, that step's NOTE, RATCHET, LENGTH, CHANCE |
| white keys | the source's 16 steps: tap to toggle, hold and turn a knob to shape the step |
| black keys | on a BEAT, the lane in hand (the first eight). On a PAD with a step held, alternation on/off |
| OCT- / OCT+ | the PAD's octave |
| PLAY | start / stop |
| HOME held + K1 | tempo |
| SOUND, ENV, LFO, FX, EDIT, GLO, ARP | Fune's page for the focused track. HOME or SEQ comes back to Flow |

## Status (2026-12-19)

- Pattern engine: 65/65 corpus patterns give the same events as Strudel 1.3.0's own `queryArc`, including `?` (Strudel's
  legacy RNG and per-`?` seeds) and Euclid rotation.
- In the simulator: four chains, PAD and BEAT sources, nine transforms (fast, slow, rev, palindrome, ply, degradeBy,
  euclid, late, firstOf), per-step note/ratchet/length/chance/alternation, live edits that land on the next cycle,
  the code view, and round trips to Fune's sound pages.
- Not yet: the FM-1 hardware build (needs the JieLi toolchain and AC79 SDK), key LEDs, saving projects, stack and cat
  merges, chord and arp nodes, signals, tap entry, perform-mode transform keys, and flowwave's own identity (name, package
  ID, data folder: still Fune's `kreisel`).
