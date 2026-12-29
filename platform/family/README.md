# The family host: Theo's FM-1 firmwares on Andamento

Insular, Carpincho, Ferric, Achuma, Rinse, Reel and Soft Wax were written for the M-Vave FM-1. Their own C
(each repo's `src/`) knows nothing of the FM-1, so it can run on Andamento's board too. This folder is the host that
does it, one firmware a build. Plan and order: tessera-notes `andamento/FAMILY_PORTS.md`.

| File | What |
| --- | --- |
| `fam.h` | What a firmware gives the host: the FM-1's buttons, knobs and 27 keys by its own ids, a 120 x 120 frame of inks, audio, MIDI |
| `fam_core.c` | `tessera_core.h` over `fam.h`, so `platform/daisy/main.cpp`, the screens' driver, the shift registers, the jacks and the panel in the browser are the same as Tessera's build |
| `<name>.c`, `<name>.mk` | A firmware's adapter (as its browser host, `src/web.c`) and its source list; the firmware itself is the submodule `family/<name>` |
| `Makefile` | `make NAME=insular LIBDAISY_DIR=~/src/libDaisy`, then `make NAME=insular program-dfu` (or `NAME=carpincho`, `NAME=ferric`, `NAME=achuma`, `NAME=rinse`, `NAME=reel`, `NAME=softwax`) |

On board now: **Insular** (`insular.c`), **Carpincho** (`carpincho.c`), **Ferric** (`ferric.c`), **Achuma** (`achuma.c`),
**Rinse** (`rinse.c`), **Reel** (`reel.c`) and **Soft Wax** (`softwax.c`).
Achuma is one unit (`src/achuma.c` includes the rest), so its adapter includes it, as its FM-1 app does; its voices and
mix are in the section `.fam_hot`, which the Makefile puts in ITCM.

Tests: `tests/and_tests.sh family` (`tests/family_test.c`, the screens in `build/oled/family_*`; a firmware's own checks
in `tests/family_<name>_test.c`, run after it: Soft Wax's tempo, MIDI clock and pitch at 48 kHz). CI builds every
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

## Rinse's screens

Rinse draws on the FM-1's 240 x 240 screen in 2 x 2 cells, so its adapter gives it a canvas half that size and reads the
cells back as the family's 120 x 120 inks, a colour an ink. Rinse is one unit too: its adapter includes
`app/rinse_ui.c`, its instrument without the FM-1, and plays the FM-1 platform's part by the names listed at the top of
that file. CHOP and BSTEP are rings on the FM-1; here they are strips (`RN_STRIPS`, Theo's design A, 2026-12-29): the
four knobs as dials over the encoders like any page, and on the page screen CHOP's 16 slices left to right (a column
for each of their six bars of loudness, the bass over them, the break and the chop under them) or BSTEP's bar as a roll
(the break's hits at the top, the notes, the 16ths at the foot). The power-on's turning logo is left out (a ring too).
The help cards (OCT+ held) are a full FM-1 screen, through the same bands: their top and foot on the dial screen,
the middle on the page screen. The load in CHOP's header reads 0 % (not measured here yet).

## Reel's screens

Reel is built as Rinse is: its adapter includes `app/reel_ui.c` (the instrument without the FM-1) and plays the FM-1
platform's part by its names, on a 240 x 120 canvas read back as 120 x 120 dots. Reel has more colours than 16 inks
(six reels, their dim shades, ACCENT), so each colour becomes its grey by its brightness. Its knob pages are already
Tessera's layout (the header and four dials, the tape under them, the tabs at the foot) and go through the bands as
they are. The deck, six rings on the FM-1, is six strips here (`RL_STRIPS`, Theo's design A, 2026-12-29): the page's
four dials over the encoders, and on the page screen a strip a reel, each its whole loop across the screen under one
head, so a longer loop runs past slower (the notes sounding full height, the chosen reel's thicker, worn tape with gaps,
a frozen reel boxed). ABOUT's maker's mark (a picture) and the help cards go through the bands cut in two; the
power-on's rings are left out. No PANEL link, USB host (crow, devices on a hub) or USB audio; one core.
PRESETS has no flash yet, so it saves nothing.

## Soft Wax's screens

Soft Wax is built as Reel is: its adapter includes `app/wax_ui.c` (the instrument without the FM-1) and plays the FM-1
platform's part by its names, with Soft Wax's look (`WAX_B`, bside.c). Its record pages (DUB, MIXER, CHORD and most of
the rest: the record with a knob in each corner on the FM-1) are strips here (`WB_STRIPS`, Theo's design A, 2026-12-29):
on the dial screen the page, the chord and the tempo, the row of four and the button's pages; on the page screen the bar
laid flat, its 16 places across, a groove a line A-D with louder echoes taller and brighter, and the needle sweeping it.
The drum pages show the kit's hits and BASS the bass's notes in B-D's place, LOOP the roots where they change, STEPS and
BSTEP the place boxed. ECHO's picture and the lists (TIME, PERFORM, FADERS, PRESETS) are Tessera's layout already and go
through the bands as they are. The power-on record and the maker's mark on the label are left out; the help cards go
through the bands cut in two. No PANEL link, USB host (crow, devices on a hub) or USB audio; one core. PRESETS saves
nothing yet. At 48 kHz the echoes' memory is 6.4 s (7 s on the FM-1), and the reverb's rooms, the spring's fall, the
limiter's and a few filters' times are per sample, about 8 % shorter: reported, not changed.

## Not yet

- Saving: the first build writes nothing (the firmware says so when asked to save). Next, a QSPI sector per firmware.
- crow's outputs on Andamento's CV / gate jacks (tracks 5-8's), and the USB host (crow, MIDI devices).
- A browser build of a family firmware on Andamento's page (today the page plays the board itself, over USB).
- Untested on a board: the Seed3 has not run it yet.
