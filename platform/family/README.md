# The family host: Theo's FM-1 firmwares on Andamento

Insular, Carpincho, Ferric, Achuma (and later Rinse, Reel, Soft Wax) were written for the M-Vave FM-1. Their own C
(each repo's `src/`) knows nothing of the FM-1, so it can run on Andamento's board too. This folder is the host that
does it, one firmware a build. Plan and order: tessera-notes `andamento/FAMILY_PORTS.md`.

| File | What |
| --- | --- |
| `fam.h` | What a firmware gives the host: the FM-1's buttons, knobs and 27 keys by its own ids, a 120 x 120 frame of inks, audio, MIDI |
| `fam_core.c` | `tessera_core.h` over `fam.h`, so `platform/daisy/main.cpp`, the screens' driver, the shift registers, the jacks and the panel in the browser are the same as Tessera's build |
| `<name>.c`, `<name>.mk` | A firmware's adapter (as its browser host, `src/web.c`) and its source list; the firmware itself is the submodule `family/<name>` |
| `Makefile` | `make NAME=insular LIBDAISY_DIR=~/src/libDaisy`, then `make NAME=insular program-dfu` (or `NAME=carpincho`, `NAME=ferric`, `NAME=achuma`) |

On board now: **Insular** (`insular.c`), **Carpincho** (`carpincho.c`), **Ferric** (`ferric.c`) and **Achuma** (`achuma.c`).
Achuma is one unit (`src/achuma.c` includes the rest), so its adapter includes it, as its FM-1 app does; its voices and
mix are in the section `.fam_hot`, which the Makefile puts in ITCM.

Tests: `tests/and_tests.sh family` (`tests/family_test.c`, the screens in `build/oled/family_*`). CI builds every
firmware here for the Seed.

## The screens

The firmware's 120 x 120 dots, dot for pixel, in bands (`fam_info` in the adapter): the top line, the dials and the tabs
on the dial screen over the encoders, the picture alone on the page screen. Inks become the OLED's 16 levels by their
brightness: the main ink at 15, its dim shade below. (Achuma has 128 inks: its adapter turns each into its brightness, in
16 steps, first.)

## The controls (first draft, Theo to change)

| Andamento | FM-1 |
| --- | --- |
| encoders A, B, C, D | KNOB 1, 2, 3, 4 |
| encoder E, DATA | SELECT (their push: SEL) |
| encoders F, G | ALGORITHM, PRESETS |
| keys 1-16 | the 16 white keys, low to high |
| FUNC + keys 1-11 | the 11 black keys |
| GEN, SOUND, MOD, FX, PIECE, MIX | SEQ, ENV, LFO, FX, ARP, GLO |
| NO, YES, UP, DOWN | HOME, SEL, EDIT, SAVE |
| LEFT, RIGHT | OCT-, OCT+ |
| REC, PLAY | REC, PLAY |
| STOP | PLAY, only to stop (or the firmware's own stop, at once: Ferric's) |
| VOL | the output level |

Words on the screen still name the FM-1's buttons.

## Ferric's tape

Ferric is a remote for a W/ over a crow, and Andamento has no crow on a USB host yet. So its build plays Ferric as
Ferric's browser does: with Ferric's stand-in crow and W/ (`family/ferric/web/wtape.c`) as the tape, 5 minutes at
48 kHz in the SDRAM (28 MB). What you hear is the stand-in's output: the tape, and Ferric's voice (the white keys)
through it. USB HOST in Ferric's settings plugs the stand-in in and out; it is on at power-on. Andamento's audio input
does not reach the tape yet.

## Achuma's screens

Achuma's pages put the dials at the top and the picture below the dotted line, as the others; HOME is the other way up
(the players' plants at the top, LEVEL TONE DECAY ECHO at the foot), so on HOME the four knobs are on the page screen.
PLANT's four knobs sit in its picture's corners: two on each screen. A first draft, for Theo to change.

## Not yet

- Saving: the first build writes nothing (the firmware says so when asked to save). Next, a QSPI sector per firmware.
- crow's outputs on Andamento's CV / gate jacks (tracks 5-8's), and the USB host (crow, MIDI devices).
- A browser build of a family firmware on Andamento's page (today the page plays the board itself, over USB).
- Untested on a board: the Seed3 has not run it yet.
