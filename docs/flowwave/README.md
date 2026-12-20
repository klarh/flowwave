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

## How timing works

The rules, so nothing in Flow can stall the sound or leave a note hanging:

1. **No pattern work in the audio interrupt.** `fl_sched_pump()` runs in the main loop. It queries the patterns ahead of
   the sound into a list of notes in cycle time. Each note carries its start, its length and its cycle.
2. **The interrupt only sends notes.** Each 256-frame block (5.8 ms at 44117 Hz), `fl_sched_block()` takes the notes
   due in the block, turns their times into frames and sends them between 32-frame slices. 32 frames is Fune's control
   block, so a note can't land any finer anyway. Its work grows with the number of notes due in the block, nothing else.
3. **A note owns its end.** The note-off is queued when the note-on actually sounds, at on + length. An off can never
   come before its on. Fune plays one voice per pitch, so overlapping notes of the same pitch are counted. The off goes
   to Fune only when the last of them ends. Drum hits have no offs and aren't counted.
4. **The look-ahead adapts.** The pump measures the gaps between its own calls. It stays at least `FL_AHEAD_MS`
   (250 ms) ahead, or twice the longest recent gap, up to 2 s. On the FM-1, a pass of the main loop includes a full
   redraw and the LCD transfer.
5. **Late notes are skipped, never bunched.** A note found more than `FL_LATE_MS` (40 ms) late is dropped and counted.
6. **Edits land on the next bar.** An edit is compiled in the main loop and waits as "pending". If the pump has
   already queried past the next bar line, it throws away the not-yet-due notes from that bar on and queries them
   again with the new program. So a long look-ahead never delays an edit by a bar.
7. **Shared state is small and locked.** The lock (on the FM-1, the audio interrupt masked) is held only to move a chunk
   of notes into the list, to read the position, and at start and stop. It is never held for a query or a compile. The
   playhead shown on screen is a single 32-bit value, which is always read whole.

Checks:
- `build/sim/flow_render [OUT.wav] [--loop-ms N]` renders 16 s through Fune's real audio as the FM-1 runs it. That
  includes an edit on track 4 every 400 ms while it plays, and a main loop that takes up to N ms a pass. It writes a WAV
  and fails on stuck notes, bunched retriggers, offs without ons, or dropped notes. ctest runs it at 600 ms.
- On the device, the USB console's `stat` reports:
  - `flow_late`, `flow_dropped` and `flow_gap_max_ms`;
  - Fune's audio figures: `audio_max_us` (the longest block, out of a 5.8 ms budget), `audio_offs` (times the load
    guard cut the sound).

The load guard is Fune's own. When a block runs over 90 % of its time, the guard takes a voice away from each track.
If the block is still over budget at one voice per track, it mutes the sound for 2 s. If the guard is acting
(`audio_offs` > 0, a high `audio_max_us`), the cause is the engines' load, not Flow's timing. Use a lighter sound or
fewer overlapping notes.

## Controls (Flow)

| Control | Does |
| --- | --- |
| SELECT encoder | the focus: along a track's chain, then on to the next track (each chain ends in "+") |
| ALGORITHM encoder | the focused node's kind. On "+" it adds a transform; on a transform, "-" removes it; on the source, PAD or BEAT |
| K1..K4 | the focused node's values. On a PAD with any key held, the selected step's NOTE (ALT NOTE when it alternates), RATCHET, LENGTH, CHANCE |
| PAD: black keys | left to right: step −1, +1, −4, to step 1, +4, alternation on/off, clear the step; then the selected step's number in binary, bits 8 4 2 1 (lit when set, press to flip) |
| PAD: white keys | the selected step's note, as scale degrees 0..15 (lit: its note; half: its alternate). Press its lit note again for a rest |
| BEAT: white keys | the 16 steps: tap to toggle. Lit: on; the playing step flips |
| BEAT: black keys | the lane in hand (the first eight; lit at half) |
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
