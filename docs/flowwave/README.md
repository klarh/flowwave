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

## The model

- **Instruments:** Fune's 4 tracks, each with an engine, its voices and its effects.
- **Lines:** 8 of them, each playing one instrument. Several lines can share an instrument, for example a kick line and
  a hat line on the drum kit, or a bass and a counter-line on one synth. A line's kind follows its instrument: a drum
  kit plays a BEAT (drum lanes), a synth a PAD (scale degrees) or a CHORD line (a chord a step, Strudel's `chord().voicing()`;
  ALGORITHM on the source picks it).
- **Chip sounds:** the Lofi engine is a game console's voice (pulses of four widths, a stepped triangle, the short and long
  noise, sweeps and arps a frame at a time; its locks are DUTY CRSH ATK REL), and Trio a three-voice home computer's.
  The drum kit's eight 8B pieces (8B BD SD CH OH CP TOM CY BL) are chip drums: a 16-step triangle, pulses and the shift
  register's noise (the hats on its short, metallic loop), the pitch moving once a frame and the level in 16 steps. TONE
  moves their noise's clock or how far the pitch falls. The kit preset **Chip** puts them on all eight lanes.
- **Pieces:** each line has 8 pieces, A–H. A piece is up to 16 steps squeezed into one cycle.
- **Steps (PAD):** a scale degree plus up to two more (a chord), ratchet, length (held over 1–16 steps), chance, a condition, four locks, a
  velocity (NORM, ACC 127, SOFT 60), a nudge (±3/6 of a 16th) and an arp (OFF UP DOWN UP-DOWN: a chord's notes one after
  another inside the step, Strudel Flow's `[0 2 4]` instead of `[0,2,4]`; the grid's dots then climb or fall). BEAT steps have the locks, velocity and nudge.
- **Chain:** each line has a chain of up to 16 entries, the order its pieces play in, one per cycle. A line can instead
  hold one piece, looping it.
- **Transforms:** up to 6 per line, applied to the whole chain: FAST SLOW REV PALIN PLY DEGRADE EUCLID LATE EVERY SWING
  OFF ITER CHUNK SOMETIMES ARP GATE VOICE, and MOTION. VOICE: a CHORD line's voicing (MODE, ANCHOR); on a PAD, FOLLOW n
  makes its degrees count up line n's chords (`n(..).set(chord(..)).voicing()`).
- **GATE** sets how long each note sounds, as a share of its step (or of the steps it is held over): 5 % (clipped short)
  to 200 % (each note running into the next). Without a GATE, notes sound for 90 %. It is Strudel's `.clip(0.50)`. Beat
  lines' hits are one-shots, so it changes nothing there (a kit's DCAY does).
- **ARP** is Strudel's `arp`: notes that start and end together (a chord, or drums struck together) play one at a time,
  in the ORDER given (UP DOWN UP-DN CONV), at a RATE of 4 to 32 a cycle: `.arp("{0 1 2}%16")`.
- **MOTION** moves one of the instrument's four macros (MOVES: shown by its name, e.g. CUT) around its own value, or the
  step's lock: SHAPE (SINE TRI SAW RAMP SQUARE RANDOM), BARS (1/4 to 16 cycles a turn) and DEPTH (±100 % of the range).
  It is sent every 5 ms under a held synth note, and at each hit on a kit. It has no Strudel of its own (the macros are
  Fune's), so the code view shows it as a comment.
  MOVES' last choice is GATE: the line's gate (its GATE, or 90 %) moved by DEPTH percentage points, as each note starts.
  A slow SINE on GATE goes from clipped to legato and back.
- **Scenes:** 8 snapshots of which lines are muted and which hold a piece. Recalled at the next bar.
- **Song:** up to 16 entries, each a scene for 1–64 bars, played in order and round again. While it is on, each line
  plays in each entry what that scene gives it (muted: nothing; holding a piece: that piece; otherwise its own chain), and
  the holds made by hand wait. A scene never stored lets every line play its chain. It is Strudel's `arrange`:
  `n(arrange([8, cat("..", "..")], [4, silence]))`, with `.late(n)` when it was started or jumped to mid-play.
- **Perform:** transforms held on the black keys over the lines picked. Each lands at the next 16th. One can be latched
  to play on the first of every n cycles (`.firstOf(n, x => x.rev())`).

A line compiles to Strudel code, and the code view shows it as it plays, including holds and perform transforms. For
example: `n(cat("<~ [0,2,4]*2 ~ ~> ~@3 2", "7 ~ 4")).scale("C2:major").swingBy(1/3, 8)`.
`tests/flow/run.sh` checks random lines (300 by default) against Strudel 1.3.0, covering chains, chords, conditions,
chances, ratchets, locked pieces and every transform.

**Conditions** pick which of a piece's turns a step plays on. `2:4` plays on the second of every four (`<~ x ~ ~>`), and
`NOT 2:4` on the other three. A turn is counted per chain entry, as in Strudel's `cat`.

**Locks** are per-step values for the instrument's four macros (for example CUT RES DTN DRV on an analog synth; a kit's
TUNE DCAY CRSH HUMN for the lane struck). They take hold when the step's note starts and last until the next note on
that instrument. Locks are read live, so a change is heard at the next note. A locked piece is written out step by step in
the code (no `[...]*4` shortening), so each event can be traced to its step. Velocity and nudge are read the same way
(not in the code: like locks, they are flowwave's own).

## Controls (Flow)

New to it? [GUIDE.md](GUIDE.md) walks through a first session. On the FM-1 itself: hold **SHIFT** half a second for
what the black keys do in the view you're in (orange: with SHIFT), hold **HOME** for the buttons and knobs, and every key
briefly says what it did. The header's left word is what the keys are doing now: BEAT or PAD (STEP, on that kind of
line), ARRANGE, SONG, PERFORM, KEYS.

The black keys are grouped 3-2-3-2-1 from the left: trio 1 (F# G# A#), pair 1 (C# D#), trio 2, pair 2, and one.
**The one is SHIFT** in every view (hold it).

| Control | Does |
| --- | --- |
| SELECT encoder | the focus along the line: its source, its transforms, "+". Then on to the next line |
| ALGORITHM encoder | on the source: the instrument the line plays. On "+": adds a transform. On a transform: its kind ("-" removes it) |
| K1..K4 | the focused node's values (the source's: STEPS of the piece in hand, LEVEL, SCALE, KEY; a BEAT's: STEPS, LEVEL). LEVEL is the line's volume, 0–100 %, so lines sharing an instrument can be mixed (`.gain` in the code). STEPS 12 makes triplets: the steps always fill the bar |
| SEQ | STEP, ARRANGE, SONG in turn. SHIFT + SEQ: PERFORM. From PERFORM or KEYS: back to STEP |
| REC | KEYS (again: back to STEP) |
| OCT- / OCT+ | a PAD's octave (shown in the grid's header, e.g. `MAJOR C3`) |
| PLAY | start / stop |
| HOME held + K1 | tempo |
| HOME held + any key | tap tempo (from the second tap; a 2 s pause starts again) |
| PRESETS | the line's instrument's sound: a kit steps through the kits, a synth through the synths' presets (and the user's). A new project starts on Classic, Fat Bass, E.Piano and Saw Lead |
| SOUND, ENV, LFO, FX, EDIT, GLO, ARP | Fune's page for the line's instrument. HOME or SEQ comes back to Flow |
| SAVE | Fune's SAVE screen: 6 song slots, each keeping the sounds and Flow's patterns. Closing it comes back to Flow |

**STEP, on a PAD line:**

| Keys | Do | With SHIFT |
| --- | --- | --- |
| trio 1 | piece <, piece >, copy the piece into the next one | copy, paste, clear the piece |
| pair 1 | step <, step > | the piece's notes a scale degree down, up |
| trio 2 | GO TO (held: the white keys are the steps; tap one to go there), ADVANCE on/off, clear the step | rotate the piece a step earlier, later; (third key) clear the step's locks |
| pair 2 | REST: the step empty, and on to the next. TIE: the note before held on over this step, and on | (first key) a made-up piece |
| white | the step's note, as scale degrees 0–15 (lit). Its own note tapped makes a rest (not with ADVANCE on); held, it edits the step. ADVANCE on: when let go, the cursor moves past the note (by its LENGTH) | a chord note in or out (lit at half) |
| K1..K4, a key held | COND, RATCHET, LENGTH, CHANCE of the selected step (hold its own note's key: nothing else changes) | (SHIFT held) the step's four locks |
| SELECT, a key held | the step's other page: VELOCITY, NUDGE, ARP on K1, K2, K3 (again: back) | |
| SHIFT + pair 2's first | | a piece made up: each press another variation (the steps' locks stay) |

**STEP, on a CHORD line:** the black keys work as on a PAD (SHIFT + pair 1 moves the roots by a degree). White 1–7: the
scale's chord on I–VII; 9–15: its seventh; 8 and 16: the root flat, sharp (again: off). SHIFT + white 1–16: the chord's
kind, as Strudel Flow lists them (MAJ MIN 7 MIN7 MAJ7 9 MIN9 MAJ9 6 MIN6 DIM DIM7 AUG SUS2 SUS4 ADD9; again: the
scale's). The grid shows each chord's root and its kind under it, and the header the whole name, in jazz shorthand (D− D−7 CΔ7
Bø7 B♭: the pix5 font has capitals only, and three glyphs were added for it). The voicing is a port
of @strudel/tonal 1.3.0's (its `ireal` dictionary, generated by tools/flow/gen_voicings.mjs) and is checked against
Strudel by the differential test. In KEYS, a CHORD line's white keys play chords.

**STEP, on a BEAT line:** trio 1 works as on a PAD. Pair 1, trio 2 and pair 2 pick the lane (BD SD CH OH CP LT HT);
SHIFT + the last of them picks RIM, and SHIFT + the third of trio 2 clears the lane. The white keys are the 16 steps:
lit when on, and the playing step flips. Hold a step and turn K1..K4 to lock it; turn SELECT for its VELOCITY and NUDGE.
SHIFT + pair 2's first key makes up a rhythm for the lane in hand (a Euclidean one, sized for the drum).

**ARRANGE:**

| Keys | Do | With SHIFT |
| --- | --- | --- |
| white 1–8 | pieces A–H: written at the chain's cursor, which then moves on | recall scene 1–8 (at the next bar) |
| white 9–16 | lines 1–8. Hold one and press another: the held line copied onto it | store scene 1–8 |
| trio 1 | cursor <, cursor >, delete the entry | |
| pair 1 | repeat the entry after itself, clear the chain (to the piece in hand) | |
| trio 2 | mute, instrument <, instrument > | |
| pair 2 | hold the piece in hand (the line loops it), every line back to its chain | |

**SONG:**

| Keys | Do | With SHIFT |
| --- | --- | --- |
| white 1–8 | scene 1–8 at the cursor (at the end: a new entry, as long as the one before); the cursor moves on | recall scene 1–8 |
| white 9–16 | the entry's bars: 1 2 3 4 6 8 12 16 (K1: 1–64). At the end: the last entry's | store scene 1–8 |
| trio 1 | cursor <, cursor >, delete the entry | |
| pair 1 | repeat the entry after itself, clear the song | |
| trio 2 | song on/off (on: from its top, at the next bar while playing), go to the entry at the cursor at the next bar | |

Entries show the scene big and its bars under it; the one playing is lit, and the header reads e.g. `S2 3/8` (entry 2,
its third bar of eight).

**PERFORM:** each of the first ten black keys turns on a transform while it's held: FAST HALF REV | PLY2 PLY4 | THIN
ECHO NUDGE | ITER SWING. SHIFT + the key latches it on until it's pressed again with SHIFT. White 1–8 pick the lines the
transforms act on (all at first), and white 9–16 mute lines 1–8. Changes land at the next 16th. Holding a transform's key
and pressing white n latches it on the first of every n cycles (white 1: every cycle); the key then reads e.g. REV/4.
Leaving PERFORM turns every transform off.

**KEYS:** the white keys play the line's instrument live: scale degrees 0–15 on a PAD, the lanes on a BEAT. Pair 1 moves
the keys down or up an octave of the scale. The third key of trio 1 arms recording. Recording only happens while
playing: each key is written into the piece playing at the nearest step, keys struck together become a chord, and a key
held longer gives the step its length. Trio 1's first two keys pick the piece; SHIFT + the third key of trio 2 clears it.

## Saving and exporting

**On the device.** SAVE opens Fune's SAVE screen over Flow:
- SAVE again opens the slot's menu, and a third SAVE does it.
- PLAY on a used slot loads it. If the project changed since it was saved or loaded (the sounds or the patterns), it asks
  first.
- Each of the 6 song slots keeps two things:
  - Fune's song file: the instruments' sounds, the tempo and the name.
  - A flowwave project beside it: the lines, pieces, chains, transforms, scenes, song, holds and every-n. It is a `.flw`
    file, `src/flow/fl_save.h`.
- Not kept: the view, the cursors, the line and piece in hand, the perform transforms held.
- While a pattern plays, a save waits for the stop (`SAVES WHEN PLAY STOPS`), because a flash erase silences the audio.
  Loading is refused while playing.
- At power-on the slot saved last is loaded, its patterns too (HOME held at power-on skips it, as in Fune).

**Where it's kept.**
- On the FM-1: `platforms/fm1hw/fm1_flowstore.c`.
  - Flash `[0x097000, 0x0D3000)`, which was Fune's outside-plugin region. flowwave builds without outside plugins.
  - Each slot is an A/B pair of 20 KB copies. A write erases the older copy, programs the file, writes the commit record
    last and reads the copy back, so a power cut leaves the old project or the new one.
  - `tests/flow/flowstore_test.c` cuts the power at 120 points of a write on a pretend flash.
  - The first save erases whatever that flash held before (Felucca's store, a plugin image).
- In the simulator: `<data>/flow/song1.flw .. song6.flw` beside Fune's `<data>/songs`.
- Sizes: an empty project is 116 bytes; every step of every piece filled and locked is 14.1 KB; the most the format can
  write is `FL_SAVE_MAX`, 15.2 KB.

**To and from a computer** (USB console; `fm1_slots.py`):

```
.venv/bin/python platforms/fm1hw/fm1_slots.py list                  # the song slots, and the patterns beside them
.venv/bin/python platforms/fm1hw/fm1_slots.py pull flow 1 song1.flw # slot 1's patterns (flow 0: the project now, unsaved)
.venv/bin/python platforms/fm1hw/fm1_slots.py pull song 1 song1.fune  # its sounds
.venv/bin/python platforms/fm1hw/fm1_slots.py push song1.flw 1      # back (stopped), then LOAD the slot on the device
```

**Exports** (`build/sim/flexport`, from a `.flw`):

```
build/sim/flexport strudel song1.flw song1.js        # one Strudel program: setcpm, then stack() of the lines
build/sim/flexport midi song1.flw song1.mid [--bars N]   # a track a line; default: the song once, else the longest chain
```

- **Strudel:**
  - Each line is its code as the code view shows it (song included), with a stand-in sound per instrument (`.s("sawtooth")`
    ..., Strudel's default drum samples for a BEAT).
  - Muted lines are commented out.
  - Velocities, nudges, locks and MOTION are flowwave's own and not in the code.
  - `tests/flow/export.sh` evaluates the exported programs of 60 random projects (songs among them) with Strudel 1.3.0's
    core and mini-notation. Every line's notes over 6 bars match flowwave's own count.
  - Not checked there: `.scale()` (Strudel's tonal package isn't installed), and the REPL's own reading of the program
    (`setcpm`, the double-quoted strings).
- **MIDI:**
  - The scheduler's own output, run offline, one line at a time: velocities, nudges, conditions, chances, the song.
  - PAD lines are on channels 1–4 (their instrument). BEAT lines are on channel 10 as General MIDI drums (BD 36, SD 38,
    CH 42, OH 46, CP 39, LT 45, HT 50, RIM 37).
  - The tempo is in the file.

## Status (2026-12-20)

- The FM-1 package builds (`platforms/fm1hw/build.sh`).
- Strudel parity: the corpus, the drums and 2000 random lines (chains, songs, every transform) match Strudel 1.3.0.
- Saving: done (above). Not yet: MIDI clock sync. The shown name is flowwave (window, MIDI port, About); the package ID
  and data folder are still Fune's `kreisel`.
- Licensing: the chord voicing (`src/flow/fl_voicing.c`, `fl_voicings.h`) is ported from Strudel and is AGPL-3.0-or-later;
  see `LICENSING.md`.
