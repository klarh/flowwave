# Strudel Flow–style firmware for the M-VAVE FM-1: plan

Dec 19, 2026 · @Matthew Spellings

Build it as a fork of Felucca, with a small C pattern engine that reimplements Strudel’s time model, a node graph stored on the device, and Strudel Flow’s expressive tools rebuilt as FM-1 controls: step grids, per-step modifiers, transform keys and chord blocks. No computer is involved at any point.

## What the FM-1 gives you

The FM-1 has plenty of CPU for a pattern engine, but RAM and flash are small and undocumented, so the design has to be zero-malloc and budgeted from day one.

| Part | What’s known | Confidence |
| --- | --- | --- |
| Chip | JieLi AC791N (WL82), pi32v2 cores, 2 cores, single-precision FPU | Confirmed by [FM-1-RE](https://github.com/AL-255/FM-1-RE) and [Melodee’s wiki](https://github.com/keremimo/melodee/wiki) |
| Clock | 360 MHz, set by the stock boot loader | Melodee’s wiki |
| Second core | Usable for voice rendering; Felucca, Melodee, ChoralRoot and SLOOP all use it, with a fallback to one core | Felucca 1.6.1 calls it beta |
| RAM | Total internal SRAM isn’t published anywhere I found. Melodee budgets single effects at 2 to 64 KiB, which points to hundreds of KB, not MB | Unknown: measure it first |
| Flash | Single bank, no A/B slot. Stock V16 image is about 718 KB. The newer flash part is a UC25HQ80 (8 Mbit, so likely 1 MB total) | Size inferred, not confirmed |
| Keys | 27 silicone keys, F3 to G5. Firmwares use the 16 white keys as steps and black keys as selectors; key and button LEDs with PWM dimming | Confirmed |
| Knobs and buttons | 4 knobs; buttons labelled HOME, SEQ, GLO, SAVE, LFO, EDIT, FX, SCL, ENV, ARP, REC, PLAY, OCT+ and OCT− in community firmwares | Labels vary by firmware |
| Screen | 240 × 240 colour TFT | [aroum’s notes](https://github.com/aroum/fm1-custom-fw) |
| Audio | 44.1 kHz, class-compliant USB audio in and out | Melodee’s wiki |
| MIDI | USB-C MIDI plus 3.5 mm TRS MIDI in; TRS out not confirmed | Confirmed in part |
| Updates | USB-MIDI SysEx, `.fwsc` packages (app plus loader); app-only updates keep the stock boot loader | Confirmed |

There are two flash-chip variants. Units with the M-VAVE logo on the front have the newer chip, and firmwares written before it existed can fail to save or lock up updates ([Adafruit’s flasher guide](https://learn.adafruit.com/fm-1-firmware-flasher)). Check which one yours is before picking a base.

## What carries over from Strudel Flow

Most of Strudel Flow maps onto the FM-1 if the device runs Strudel’s pattern semantics in C and uses the base firmware’s synth engines as the sound. What can’t come over is the open-ended part: arbitrary JavaScript, Hydra visuals and big sample libraries.

[Strudel Flow](https://github.com/xyflow/strudel-flow) is a React Flow app (AGPL-3.0) that turns a graph of instrument, effect and time nodes into Strudel code, which Strudel then runs in the browser. Strudel’s core idea is small: a pattern is a function you ask for the events inside a time span, and every transform wraps that function ([Strudel’s technical manual](https://strudel.cc/technical-manual/patterns/)). That is what makes a C port practical.

| Strudel Flow feature | On the FM-1 | Verdict |
| --- | --- | --- |
| Pad node (step grid with scales) | White keys as steps, scale from the base firmware’s SCL page | Keep |
| Beat Machine (drum tracks) | Drum grid on a DRUM engine track | Keep |
| Arpeggiator | Pattern node over held keys or a chord node | Keep |
| Chord node | Chord block on the black keys, as ChoralRoot does it | Keep |
| Polyrhythm | Each node gets its own step count and cycle length | Keep |
| Custom node (raw Strudel code) | Phrases built from key gestures and stored as mini-notation (see Expressive tools on the keys) | Simplify |
| Drum sounds, Sample select | Only samples that fit in flash, through the base firmware’s SAMPLE engine | Simplify |
| Time effects: fast, slow, late, rev, palindrome, ply, mask, per-step ! and @ | Pure functions over the query, cheap in C | Keep |
| Audio effects: LPF, distortion, crush, pan, gain, room, phaser | Mapped to the engine’s filter and the firmware’s FX chain; anything missing becomes a parameter on the Out node | Simplify |
| FM node | The FM6 engine itself, so this is native | Keep |
| Jux | A fixed left/right alternation, not Strudel’s full stereo transform | Simplify |
| Hydra visuals and share-by-URL | No room on the device, and no computer in the loop | Cut |
| Free 2D node canvas | A chain view per track on the 240 × 240 screen, with merges folded into one chip | Simplify |

Under the hood, Pad and Custom nodes still store a mini-notation string, so the device can show any node as a read-only Strudel line. You never type it. The subset the key gestures produce is sequences, `[ ]` subdivision, `< >` alternation, `*` and `/`, `~` rests, `!` and `@`, `?`, `,` stacks and Euclidean `(3,8)`.

## Which firmware to start from

Start from Felucca. It is the platform most FM-1 firmwares are built on, its hardware layer, update loader and storage are already separated from the instrument on top, and its toolchain runs natively on Linux.

| Firmware | License | Sequencer today | Dev tooling | Activity | Fit |
| --- | --- | --- | --- | --- | --- |
| [Felucca](https://github.com/hugelton/Felucca) | GPL-3.0-only; 5 engines also MIT in Felucca-Engines | 4 tracks × 64 steps, p-locks, automation, song mode | Linux-native JieLi toolchain, host tests, golden-audio and CPU-budget regression tests, WebAssembly emulator, web installer | v1.8.x, about 435 stars and 80 forks, 7+ contributors | Best base: clean HAL, the family’s mainline |
| [X0X](https://github.com/charlesvestal/fm1-x0x) | GPL-3.0-only | Each part has its own step count and rate, bar-quantized pattern switching | Felucca’s tooling plus `x0x_host`, which drives the app from scripts and outputs audio and screenshots | About 197 commits, beta | Best source to borrow the headless test harness and polymeter clock from |
| [SLOOP](https://github.com/isod89/sloop-fm1) | GPL-3.0 | 3 synth tracks and drums, 64 steps with per-track length and division, 24 p-locks per track | Felucca-based, host tests, WebAssembly DSP preview, SysEx web editor | v2.8.5, about 1k stars, 158 open issues | Fallback base; 2.8.5 is the only one I confirmed saves on the newer flash chip |
| [Melodee](https://github.com/keremimo/melodee) | GPL-3.0-only | 8 tracks, 1,024 timed notes per project | Felucca 1.0 base, good docs on RAM and flash use | Active | Reference for dual-core voice rendering and memory budgets |
| [ChoralRoot](https://github.com/Quixotic7/ChoralRootFM1) | GPL-3.0-only | Chord instrument, not a sequencer | Felucca base, Mac and browser emulator | About 597 commits | Source for the chord-key layout you already know |
| [FM1 Open](https://github.com/m-vave/fm1_open) (official) | App GPL-3.0-only; engine and SDK are closed binaries | V16-style 8 tracks × 64 steps | Windows-only build, official web workbench | Sparse public history | Not recommended: closed engine, Windows build |
| [fm1-polyseq](https://github.com/NOVALENTI/fm1-polyseq) | Not stated | Polyphonic 16 steps | C99, zero-malloc HAL, Docker | 39 commits, 1 star | Too small to build on |

Why Felucca over the others:

- **Separation:** X0X proved the instrument on top can be replaced while keeping Felucca’s HAL, USB, loader, web installer and storage. That is exactly the shape of this project.
- **Testing:** golden-render and CPU-budget tests catch a pattern engine that drifts or gets too slow.
- **Borrowing:** everything in the table except FM1 Open and fm1-polyseq shares Felucca’s code, so X0X’s host runner, SLOOP’s flash-chip fix and Melodee’s FM6 engine can be ported in.
- **Licensing:** GPL-3.0-only on both sides, so ported code from the family is compatible.

One condition: if your FM-1 has the newer flash chip and current Felucca still can’t save on it, either port SLOOP’s 2.8.5 flash fix into the fork first, or start from SLOOP instead.

## Architecture

The FM-1 stores the node graph, evaluates it and edits it itself, so no computer is ever involved. Felucca keeps the hardware, the synth engines and the update path; the new work is the pattern engine, the graph format and the editing tools on top.

*Diagram: Everything is played and edited on the FM-1 itself (firmware architecture · 6 parts on a Felucca base)*

The on-device editor writes the graph; the scheduler feeds Felucca’s existing engines.

### Pattern engine

- **Language and memory:** C99 with no `malloc`. Each scheduler tick queries into a fixed arena that is reset afterwards.
- **Time:** rational numbers (32-bit numerator and denominator, reduced by GCD), like Strudel’s fractions, so triplets and nested subdivisions stay exact. Tempo is cycles per second, mapped to Felucca’s BPM.
- **Events:** Strudel-style “haps” with a whole span, a part span and a value. The value holds a note, a velocity and a few parameter slots (cutoff, pan and so on) as fixed-size fields.
- **Primitives, about 20:** pure, silence, sequence, cat, stack, fast, slow, early, late, rev, palindrome, ply, mask, struct, euclid, degradeBy and sometimes, every, scale, chord voicing, arp, and signals (sine, saw, rand, perlin) with range and segment.
- **Randomness:** Strudel’s random functions are deterministic functions of time, so porting the same hash should give identical results. I’m going by Strudel’s design here, so check it against its source before relying on it.
- **Proof it matches:** a Node script runs Strudel’s own `queryArc` on a corpus of patterns and writes the events as JSON. The host build of the C engine does the same, and CI diffs the two.

### Graph format

- **Nodes:** fixed-size records with a type, up to 4 input ports and up to 8 small parameters, plus an optional mini-notation string of up to 128 bytes. A cap of about 48 nodes per project keeps it inside a flash slot; size the cap once RAM is measured.
- **Node kinds:** sources (Pad, Beat, Chord, Euclid, Signal), transforms (fast, slow, rev and the rest), combiners (stack, cat), Sound nodes (an engine plus parameter patterns) and Out nodes, one per Felucca track.
- **Compiler:** sorts the graph, rejects cycles and type errors, and builds the query tree in a static pool.
- **Storage:** one versioned binary blob with a CRC, saved in a Felucca project slot. A SysEx dump of the slot can serve as a backup, but nothing edits it off the device.

### Editing on the device

- **Main view:** one column per Out track, each a chain of node chips. Knob 1 picks the track, knob 2 the node, and knobs 3 and 4 edit the focused node’s two main parameters. EDIT opens the full parameter page.
- **Merges:** a stack or cat node shows as one chip with a count of its inputs. Opening it shows those inputs as their own chain. These chains take the place of Strudel Flow’s free canvas, which doesn’t fit the screen.
- **Steps:** on a Pad or Beat node, the 16 white keys toggle steps and the LEDs show steps and the playhead. Black keys pick the page or the drum row.
- **Adding and removing:** hold a button and press a black key to pick a node type; hold a node and press OCT− to delete it. The exact button combinations can follow whatever Felucca already uses.
- **Live edits:** the compiler builds the new tree in a second buffer and swaps it at the next cycle boundary, so editing while playing never glitches.
- **Code view:** any node can show its Strudel equivalent as a read-only line, so a pattern can be compared with Strudel or used to learn it.

### Expressive tools on the keys

Strudel’s expressiveness comes from small modifiers and transforms layered on simple patterns. Each one below gets a gesture on the FM-1’s own keys and knobs.

- **Per-step modifiers:** hold a step, then turn a knob. Knob 1 repeats it 2 to 4 times (`!` or ply), knob 2 stretches it over 2 to 4 steps (`@`), knob 3 sets its chance of playing (`?`), and knob 4 splits it into 2 to 4 sub-steps (`[ ]`). These are Strudel Flow’s per-step modifiers.
- **Alternation:** hold a step and press a second key to give that step a different note on alternate cycles (`< >`). The step’s LED blinks to show that it changes.
- **Tap entry:** hold REC and tap a rhythm on any key. It’s quantized to the node’s grid, and fast taps become sub-steps.
- **Polymeter and Euclid:** hold a node and press a white key to set its length, so a 5-step line can run against a 16-step drum part. A Euclid node uses three knobs for pulses, steps and rotation, and the LEDs draw the result.
- **Transform keys:** in perform mode the black keys become fast ×2, slow ÷2, rev, palindrome, ply, degrade and mask. Hold one for a momentary change or double-press to latch it; changes land on the next cycle. Hold a transform key and press white key N to apply it every N cycles.
- **Chords and arps:** a ChoralRoot-style chord block on the black keys feeds a Chord node, and an Arp node’s knob picks up, down, up-down or converge.
- **Scales:** the SCL page sets a scale for a node. In-scale keys light up, and step notes snap to the scale.
- **Motion:** a Signal node (sine, saw, random or smooth noise) with two knobs for its range can drive any sound parameter. Felucca already records knob moves per step, and those recordings can become parameter patterns.

## Build, flash and recover

The flash has a single bank and no debug header, so get a recovery dongle and a full flash backup before the first custom flash.

- **Toolchain:** JieLi’s clang 4.0.1 for pi32v2, Linux x86-64 only. Felucca’s `tools/get_toolchain.sh` installs it to `~/.jieli/toolchain`, which suits your Linux desktop with no Docker ([Felucca BUILDING.md](https://github.com/hugelton/Felucca/blob/main/BUILDING.md)).
- **SDK files:** three files from the JieLi AC79 SDK (Apache-2.0), tag `AC79NN_SDK_V1.2.1_2023-12-13` on Gitee. Set `AC79_SDK` to its path.
- **Build:** `./build.sh` makes the app, the update loader and the installable `.fwsc` package. Give the fork its own package identity and version string so it never gets mistaken for Felucca.
- **Tests:** `tests/run_tests.sh` runs on the host. Add the pattern engine’s differential tests and graph-format round trips here.
- **Install:** Felucca’s web installer in Chrome or Edge, or `tools/fm1_install.py` (needs `mido` and `python-rtmidi`). Community firmwares expect the unit to be on official V15 first.
- **Back to stock:** M-VAVE’s updater, or the installer’s “Return to official V15” option.
- **If it won’t boot:** an interrupted update can leave the FM-1 showing up as `WL80UBOOT` (USB ID 4C4A:8057), the chip’s own boot mode. Rerun the installer first. If that fails, [FM-1 Transporter](https://github.com/kurogedelic/FM-1-transporter) reads and writes the flash through a Seeed XIAO RP2040. Build that and take a full flash backup before anything else.
- **Day-to-day loop:** develop against the host build and the WebAssembly emulator, and flash real hardware only at the end of each milestone. That keeps the risky step rare.

## Milestones

Eight stages, each ending in a gate you can check, with hardware flashing only at the end of a stage.

1. **Pick the tools that matter.** Optionally, spend an hour in plain Strudel on a computer just to see which transforms and modifiers you reach for. Nothing from this ships.
   - Gate: a short list of the node types and tools that matter, which sets the scope for stages 3 and 7.
2. **Fork Felucca and prove the loop.** Build it unchanged, flash it, take a full flash backup, and do one practice recovery with FM-1 Transporter. Port X0X’s host runner and, if your unit needs it, SLOOP’s flash-chip fix.
   - Gate: a self-built image installs, saves and restores, and the host runner plays a scripted session.
3. **Pattern engine on the host.** Rational time, the primitives from the Architecture section, and the mini-notation subset. Build the Strudel-versus-C differential test harness alongside it.
   - Gate: identical event lists for a corpus of a few hundred patterns, including the random functions.
4. **Wire it into the firmware.** The scheduler queries ahead of the clock and feeds Felucca’s engines through an Out node per track, with parameter patterns driving engine parameters. Measure RAM here and set the node and arena caps.
   - Gate: a hard-coded graph plays on hardware within Felucca’s CPU budget tests, with no audio dropouts.
5. **Graph format and storage.** The versioned blob, the compiler, and project-slot save and load.
   - Gate: a graph saved on the device survives a power cycle and a firmware update.
6. **Editing on the device.** Chain view, node add and delete, parameter pages, white-key step grids with the LED playhead, the code view, and the double-buffered swap for live edits.
   - Gate: you can build a 3-track pattern from scratch on the FM-1 and edit it while it plays.
7. **Expressive tools.** Per-step modifiers, alternation, tap entry, polymeter and Euclid, transform keys, chords and arps, scales and motion.
   - Gate: each tool works while a pattern plays, and the code view’s Strudel line for each test pattern passes the differential tests.
8. **Performance features and release.** Cycle-quantized pattern switching, mutes, tempo and MIDI clock sync, then a manual and an installer package.
   - Gate: a full set played live on the FM-1 alone.

## Risks and open questions

- [ ] **Which flash chip is in your FM-1?** An M-VAVE logo on the front means the newer chip. This decides whether stage 2 needs SLOOP’s fix, or whether SLOOP is the better base.
- [ ] **How much RAM is free after Felucca’s engines?** Nobody publishes the SRAM size. Measure it in stage 4 before fixing the node cap and arena size.
- [ ] **Does current Felucca (v1.8.x) save on the newer chip?** The release notes I read don’t say. Check its issues before forking.

* **Second core:** Felucca still calls dual-core rendering beta. Keep the pattern engine and scheduler on core 0 so the second core is only ever a speed-up.
* **Small screen:** 240 × 240 is too small for a free node canvas, which is why the device uses chains with merges folded into one chip. A per-track node cap keeps chains readable.
* **Strudel keeps changing:** pin the Strudel version the differential tests run against, and update on purpose.
* **Bricking:** the single-bank flash means a bad write can stop the unit booting. The dongle and backup in stage 2 are the fix.
* **Licensing:** Strudel is AGPL-3.0 and the firmware would be GPL-3.0-only. Strudel only runs inside the differential tests on your computer and never ships. Write the C engine from Strudel’s documented behaviour rather than translating its source. This isn’t legal advice.

## Sources

All pages below were opened on Dec 19, 2026; several were served from stored copies dated October to December 2026, so recent releases may have moved on.

- [Strudel Flow repository](https://github.com/xyflow/strudel-flow) and [xyflow’s repository list](https://github.com/xyflow)
- [Strudel technical manual: patterns](https://strudel.cc/technical-manual/patterns/)
- [awesome-fm-1](https://github.com/cicloid/awesome-fm-1), the community index of FM-1 firmwares and tools
- [FM-1-RE](https://github.com/AL-255/FM-1-RE), stock firmware analysis
- [aroum/fm1-custom-fw](https://github.com/aroum/fm1-custom-fw), hardware and flashing notes
- [Melodee wiki](https://github.com/keremimo/melodee/wiki), clock, cores and memory budgets
- [Felucca](https://github.com/hugelton/Felucca), [its BUILDING.md](https://github.com/hugelton/Felucca/blob/main/BUILDING.md) and [v1.6.1 release notes](https://newreleases.io/project/github/hugelton/Felucca/release/v1.6.1)
- [X0X](https://github.com/charlesvestal/fm1-x0x), [SLOOP](https://github.com/isod89/sloop-fm1), [ChoralRoot](https://github.com/Quixotic7/ChoralRootFM1), [fm1-polyseq](https://github.com/NOVALENTI/fm1-polyseq)
- [FM1 Open repository](https://github.com/m-vave/fm1_open), [Synthtopia on FM1 Open](https://synthtopia.com/content/2026/10/20/m-vave-officially-opens-fm-1-firmware-to-developers-with-new-workbench-sdk), [Synth Anatomy on FM1 Open](https://synthanatomy.com/2026/10/m-vave-fm-1-open-the-green-light-for-custom-firmware-and-community-hacks.html), [V16 notes on Matrixsynth](https://www.matrixsynth.com/2026/10/m-vave-fm-1-official-v16-firmware.html?m=0)
- [Adafruit FM-1 Firmware Flasher guide](https://learn.adafruit.com/fm-1-firmware-flasher), flash-chip variants and recovery tools
- [Zeli summary of the FM-1 reverse engineering](https://zeli.app/story/49994065)
