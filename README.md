# flowwave

Strudel Flow–style pattern firmware for the M-VAVE FM-1.

flowwave turns the FM-1 into a pattern sequencer in the spirit of [Strudel](https://strudel.cc) and
[Strudel Flow](https://github.com/xyflow/strudel-flow): eight lines of music, each a chain of pieces with transforms such
as FAST, REV, PLY, EUCLID, SWING and OFF. Lines can be drum beats, melodic pads or chord progressions. Every line shows the
Strudel code it plays, and pattern timing is checked against Strudel itself by a differential test.

flowwave is based on [Fune](https://github.com/hugelton/Fune) by Hügelton Instruments, which provides the FM-1 hardware
layer, the sound engines, effects and the desktop simulator. **flowwave is not Fune and is not made or endorsed by
Hügelton Instruments** (see [TRADEMARK.md](TRADEMARK.md)).

**Status: in development.** Save files may still change between builds.

## Documentation

- [docs/flowwave/GUIDE.md](docs/flowwave/GUIDE.md): a first session, from a beat to a song.
- [docs/flowwave/README.md](docs/flowwave/README.md): the model, every key and control, building, testing, saving and
  exporting (Strudel code, MIDI).
- [docs/flowwave/PLAN.md](docs/flowwave/PLAN.md): the original plan.
- [docs/](docs/README.md): Fune's own documentation. Fune's screens are still in the firmware (`--no-flow` in the
  simulator). flowwave keeps only the FM-1 (`platforms/fm1hw`) and the desktop simulator (`platforms/sdl`); Fune's other
  ports (web, macOS app, Cardputer Zero, PortMaster) are in [Fune](https://github.com/hugelton/Fune).

## Build and test

```bash
cmake -S . -B build/sim -DKREISEL_APP_TRACKS=4
cmake --build build/sim -j8
build/sim/kreisel --profile fm1 --panel fm1        # the FM-1 simulator
(cd tests/flow && npm install)                     # once: Strudel, for the differential test
(cd build/sim && ctest)
```

Needs CMake, a C11 compiler, SDL2, Python 3 with Pillow and fontTools, and Node.js for the Strudel tests. The FM-1 package
is built with `platforms/fm1hw/build.sh` and the JieLi toolchain; see [docs/flowwave/README.md](docs/flowwave/README.md).

## Before you install on an FM-1

- flowwave runs only with M-VAVE's own (stock) bootloader, as Fune does.
- Take a full flash backup first. Units with the newer flash chip are untested by Fune, and the BSP's rescue tool does not
  support them.
- To go back, install M-VAVE's official firmware with their updater.

## Licence

flowwave keeps Fune's licences ([LICENSING.md](LICENSING.md)): the code is [MPL-2.0](LICENSE), the documentation CC BY
4.0, and third-party parts keep their own. The chord voicing is ported from Strudel and is under the
[AGPL-3.0-or-later](LICENSE-AGPL-3.0.txt), so each flowwave program, as a whole, is distributed under the AGPL. Thanks:
[CREDITS.md](CREDITS.md).

M-VAVE, FM-1 and SMK-37 are trademarks of their respective owners. flowwave is not affiliated with or endorsed by them,
by Hügelton Instruments, or by the Strudel project.

Fune: Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments.
