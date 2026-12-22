# flowwave: a first session

This walks from an empty project to a short song. The [README](README.md) has the full key tables; this is the order
to learn them in.

Save with **SAVE** (section 9). The FM-1 loads the song saved last when it powers on.

## The keys, and asking the FM-1 for help

The 11 black keys sit in groups. This guide calls them by group, left to right:

```
 trio 1      pair 1    trio 2      pair 2    one
 [F#][G#][A#] [C#][D#] [F#][G#][A#] [C#][D#] [F#]
                                             SHIFT
```

The 16 white keys are numbered 1–16 from the left.

Three things tell you what the keys do, wherever you are:

- **Hold SHIFT** for half a second: the screen shows what each black key does in this view (white), and with SHIFT
  (orange), plus a few lines on the white keys and the gestures. Let go and it's gone. A quick SHIFT + key never shows it.
- **Hold HOME** for half a second: the same for the buttons and knobs.
- **Every key says what it did** for a moment over the line row: `LANE SD`, `PIECE A COPIED`, `LINE 2 MUTED`.

The top left of the screen names what the keys are doing now: `BEAT` or `PAD` (the STEP view, on that kind of line),
`ARRANGE`, `SONG`, `PERFORM` or `KEYS`.

## 1. A beat

The project starts with 8 empty lines. Line 1 is a BEAT on the drum kit (instrument 1), and it's selected.

1. Press **PLAY**.
2. The first key of **pair 1** picks the kick lane (`LANE BD`). Press white keys **1, 5, 9, 13**: four on the floor.
   Each lit white key is a step that plays; the step being played flashes.
3. The second key of **pair 1** picks the snare (`LANE SD`). Press **5** and **13**.
4. The first key of **trio 2** picks the closed hat (`LANE CH`). Press every other key, or press **SHIFT + pair 2's
   first key** to have one made up for you. Press it again for another.

The lanes are BD SD | CH OH CP | LT HT, and SHIFT + the last key of pair 2 gives RIM.

To shape one hit: **hold its white key and turn K1–K4**. This locks the kit's TUNE, DCAY, CRSH and HUMN for that step
only. While still holding it, turn **SELECT** to get the second page: K1 sets the VELOCITY (ACC louder, SOFT quieter)
and K2 the NUDGE (a little early or late).

## 2. A bassline

1. Turn **SELECT** until line `2 PAD` lights up. SELECT moves along a line's nodes and then on to the next line.
2. The cards along the bottom show the line's STEPS, LEVEL, SCALE and KEY. Press **OCT-** once for octave 2 (the grid's
   header says `MAJOR C2`).
3. A Pad piece is 16 steps, and the white keys are notes (scale degrees 0–15), not steps. So first pick a step, then
   give it a note:
   - **Pair 1** moves the step left and right. The header reads `STEP 1.1` (beat 1, sixteenth 1).
   - Or hold **GO TO** (trio 2's first key): while it's held the white keys are the 16 steps, lit where there are
     notes, as on a BEAT line. Tap one to go there.
   - Press a white key: that step now plays that note, and you hear it.
4. Put notes on steps 1, 5, 9 and 13 (`STEP 1.1`, `2.1`, `3.1`, `4.1`).

Quicker, for a whole line: turn on **ADVANCE** (trio 2's second key). Each note you play then moves the cursor on, and
**pair 2** fills in the gaps: **REST** leaves a step empty and **TIE** holds the note before over it. So white 1,
white 3, REST, white 5, TIE, TIE is a bar's start in six presses. Hold a note key and turn K3 before letting go, and
the cursor jumps past its whole length.

To vary a piece, especially a copy (section 5): **SHIFT + pair 1** moves all its notes a scale degree down or up, and
**SHIFT + trio 2**'s first two keys rotate it a step earlier or later.

To remove a note, tap its own (lit) white key again: the step becomes a rest (with ADVANCE on, use REST). To change a
step's details, **hold its lit note key** and turn the knobs, and it stays a note:

- K1 COND: play only on some of the piece's turns (`2:4` = the second of every four)
- K2 RATCHET: repeat it 2–4 times within the step
- K3 LENGTH: hold it over the following steps (1–16)
- K4 CHANCE: play only sometimes

Hold SHIFT too and the knobs set the step's locks (the synth's four macros, e.g. CUT RES). **SHIFT + another white
key** adds or removes that note as a chord tone on the step.

## 3. Sounds

A new project starts with a kit and three synths: instrument 1 the **Classic** kit, 2 **Fat Bass**, 3 **E.Piano** and
4 **Saw Lead**. **PRESETS** steps through the instrument's sounds, and the line's card shows the preset's name. A kit
steps through the kits only, and a synth through the synths' sounds, so the drum line stays a drum line. SOUND, ENV, LFO and FX
open Fune's own pages for the line's instrument. **HOME** comes back to the sequencer.

For chiptune: on a synth line, the **Lofi** engine (SOUND, then the engine) is a game console's voice: try its Chip Lead,
Bass Line and Arp Run presets, and lock DUTY per step (hold a note key, add SHIFT, turn K1). On the drum line, PRESETS
reaches the **Chip** kit: 8-bit drums whose hats are the old consoles' metallic noise.

Lines share the 4 instruments, so line 5 also plays the drum kit and line 6 the same synth as line 2. Two lines on one
synth also share its sound. Mix them with each line's **LEVEL** (K2 on its source): e.g. ghost hats on line 5 at 40 %. To move a line to another instrument, put the focus on its source and turn **ALGORITHM**.

## 4. Transforms

Turn **SELECT** past the source to the `+` after it, then turn **ALGORITHM** to add a transform: FAST, REV, PLY, EUCLID,
SWING, ARP, MOTION and more. K1–K4 set its values. The code view shows the Strudel code the line now plays.
Turning ALGORITHM back to `-` removes the transform.

Some transforms aren't about rearranging notes:

- **ARP** plays a chord's notes one at a time.
- To arpeggiate a single chord inside its own step, hold the step's key, turn **SELECT** to the step's second page and
  turn **K3 (ARP)**: UP, DOWN or UP-DOWN. The chord `[0,2,4]` becomes `[0 2 4]`, its notes splitting the step between
  them. The step's dots in the grid then climb (UP) or fall (DOWN) instead of sitting side by side. Give the step more
  LENGTH for a slower arp, or RATCHET to play it twice.
- **MOTION** slowly moves one of the instrument's knobs, e.g. a filter sweep over 4 bars. Turn its K1 (MOVES) all the
  way up to move the GATE instead.
- **GATE** sets how long notes sound: low for short, plucked notes, 100 % and over for notes that run into each other.
  It's the line's notes all at once. For one long note, use the step's LENGTH.

Triplets don't need a transform: a piece's steps always fill one bar, so **STEPS 12** (K1 on the source) makes 8th-note
triplets, 6 quarter-note triplets, and 12 with FAST 2 16th-note triplets. The grid then marks the beats every 3 steps.

## 4½. Chords

A synth line can be a **CHORD** line instead of a PAD: put the focus on its source and turn **ALGORITHM**. It steps
through 1 BEAT, 2 PAD, 2 CHORD, 3 PAD, 3 CHORD and so on, so each synth comes up twice. A new CHORD line's empty pieces
are 4 steps long, so each step is a beat.

On a CHORD line each step is a chord, voiced the way Strudel voices it (`chord("C Am F G").voicing()`):

1. White keys 1–7 put the scale's own chord on degree I–VII (in C major: C Dm Em F G Am Bo). White 9–15 put its seventh
   (CM7 Dm7 Em7 FM7 G7 Am7 Bh7).
2. White 8 flattens the root and white 16 sharpens it, e.g. VII then white 8 gives Bb.
3. **SHIFT** + a white key picks the chord's kind instead of the scale's, in Strudel Flow's order: MAJ MIN 7 MIN7 MAJ7
   9 MIN9 MAJ9 6 MIN6 DIM DIM7 AUG SUS2 SUS4 ADD9. Press it again to go back to the scale's kind.
4. The black keys work as on a PAD (STEP, GO TO, ADVANCE, REST, TIE). Use a step's LENGTH to hold a chord for longer.
   SHIFT + pair 2's first key makes up a progression.

The screen writes chords the jazz way, since its font has only capitals: D− is D minor, D−7 Dm7, CΔ7 C major 7, Bø7
half-diminished, B♭ a flat root, and S2/S4/A9 in the grid's cells are SUS2/SUS4/ADD9. The code view uses Strudel's own
names (Dm7, CM7, Bh7, Bb).

The **VOICE** transform sets how the chords are voiced. K1 MODE (BELOW, ABOVE, DUCK, ROOT) is Strudel's `mode`; K2
ANCHOR is the note they gather round (default C5).

A PAD line can **follow** a CHORD line. Add VOICE to the PAD and turn K3 (FOLLOW) to the CHORD line's number. The PAD's
degrees then count up the chord's notes instead of the scale: 0 1 2 3 walks up whatever chord is playing. That's
Strudel's `n("0 1 2 3").set(chord(..)).voicing()`. Mute the CHORD line to hear only the follower. Its notes still lead.

Each instrument has 6 voices. Strudel voices most chords with 4–5 notes, so one chord line uses most of a synth.

## 5. More pieces, and a chain

A line has 8 pieces, A–H. **Trio 1**: the first two keys pick the piece, and the third copies this piece into the next
one and goes there. Change the copy a little, so A is the groove and B is a variation.

Press **SEQ** to get **ARRANGE**. Here each line plays a chain, one piece per bar:

1. White **9–16** pick the line.
2. White **1–8** write pieces A–H at the cursor, which then moves on. For example `A A A B`.
3. **Trio 1** moves the cursor and deletes an entry. **Pair 1** repeats an entry, or resets the chain to just the
   piece in hand.

Also in ARRANGE:

- **Trio 2**'s first key mutes the line.
- **Pair 2**'s first key makes the line **hold** its current piece (loop it) instead of its chain, and the second puts
  every line back on its chain.
- Hold a line's white key and press another line's: the line is copied there.

## 6. Scenes

A scene remembers which lines are muted and which are holding a piece. Set up a mix in ARRANGE, then press
**SHIFT + white 9–16** to store it as scene 1–8, and **SHIFT + white 1–8** to bring one back at the next bar.
For example:

- scene 1: drums only
- scene 2: drums and bass
- scene 3: everything

## 7. A song

Press **SEQ** again to get **SONG**. A song is a list of scenes, each played for some bars:

1. Press white **1**, then **9–16** to set how long it plays (1 2 3 4 6 8 12 16 bars, or any length with K1).
2. Press white **2**, **3** and so on to add more scenes. A new entry starts as long as the one before.
3. The first key of **trio 2** turns the song on. It starts from the top at the next bar.

The header shows where the song is, e.g. `S2 3/8` (entry 2, its 3rd bar of 8), and the playing entry is lit.
**Trio 1** moves the cursor, and the second key of **trio 2** jumps the song to the entry under the cursor at the next
bar. Turning the song off goes back to the chains and your own holds.

## 8. Playing live

- **SHIFT + SEQ** opens **PERFORM**. Each of the first ten black keys applies an effect to the music while held:
  FAST HALF REV | PLY2 PLY4 | THIN ECHO NUDGE | ITER SWING. SHIFT + the key keeps it on.
- In PERFORM, white **1–8** pick which lines the effects act on, and white **9–16** mute lines.
- **REC** opens **KEYS**, where the white keys play the line's sound. Arm recording with trio 1's third key, and while
  playing, what you play is written into the piece.
- **Tempo:** hold **HOME** and turn K1, or hold HOME and tap any key in time.

## 9. Saving, and taking it to a computer

1. Stop playing. A save made while playing waits for the stop.
2. Press **SAVE**: Fune's SAVE screen opens over flowwave. Turn **ALGORITHM** to pick one of the 6 slots.
3. Press **SAVE** again for the menu, and **SAVE** once more to save. flowwave says `SAVED: SONG 1`.

A slot keeps the instruments' sounds and all of flowwave's patterns. To load one, open SAVE, pick the slot and press
**PLAY**. If you've changed anything since the last save, it asks first. **HOME** closes the SAVE screen.

With the FM-1 on USB, from the repo:

```
.venv/bin/python platforms/fm1hw/fm1_slots.py pull flow 1 mysong.flw
build/sim/flexport strudel mysong.flw mysong.js    # paste into strudel.cc
build/sim/flexport midi mysong.flw mysong.mid      # into a DAW
```
