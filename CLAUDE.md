# CLAUDE.md

Andamento firmware: Theo Dainis's generative instrument on a Daisy Seed (GPL-3.0-only). Forked from Tessera
(github.com/Rastapopolix/tessera, the FM-1 firmware) on 2026-11-14 at Tessera `develop` 81aa730f, so Andamento can
grow past the FM-1's limits; since 2026-11-18 it is moving onto Tessera's shared core (below). Build flags and some file names still say `MELODEE_` / `tessera_`; rename them only as
part of a change that needs it.

Plans, decisions and handovers live in the private notes repo `tessera-notes`
(github.com/Rastapopolix/tessera-notes), folder `andamento/`: start with `andamento/README.md` (dated log, newest
first) and `andamento/FORK_PLAN.md`. Hardware design and decisions are in the private repo
github.com/Rastapopolix/andamento. Claim work under tessera-notes `ROADMAP.md` "In progress" with a line starting
**Andamento:** before touching code, and log what you did in `andamento/README.md` at the end. Push both repos.

## Working with Theo

- A modular-synth musician learning C/C++ and circuit design: explain the why in plain language, and git and shell
  steps plainly. Theo works from WSL Ubuntu on Windows (checkouts under `~/src`) and from cloud threads.
- One task per thread. GitHub is the one source of truth: never leave work only in a local folder.

## Branches

`main` is the trunk: feature branches from `main` (`claude/<topic>`), pull requests into `main`. No release
process yet.

## Relationship to Tessera (decided 2026-11-18; the core migration landed 2026-12-24)

**Tessera owns the shared core** (tessera-notes CONTRACTS.md section 5, Theo 2026-11-18). The plan and its steps:
tessera-notes `andamento/CORE_MIGRATION.md`.

- **The core is the `tessera/` submodule:** Tessera (github.com/Rastapopolix/tessera) at a pinned commit. The engines,
  voices, mods, mixer, sequencer, generators, projects and the core API live there, and Tessera's CI keeps
  Andamento's option set building (`platform/daisy`, its 8 tracks, the voice stage, XPID). Clone with
  `git clone --recurse-submodules`, or run `git submodule update --init` after a pull that moved the pin.
- **Andamento's options:** `platform/daisy/Makefile` for the board, `platform/andamento/core_options.txt` for the
  browser prototype and the host tests: keep the two the same.
- **Moving the pin** is a normal PR here: `git -C tessera fetch && git -C tessera checkout <sha>`, commit the
  `tessera` entry, the tests green, the golden renders' changes listed for Theo to hear.
- **A core change goes to Tessera** (a PR there, behind an option if the FM-1 doesn't want it), then the pin moves
  here. Never edit files inside `tessera/` in this repo.
- **This repo keeps what is Andamento's own:** the UI and pages (`platform/andamento/`), the board
  (`platform/daisy/`, the power-on chooser `platform/chooser/`), storage (the SD card: `and_card.h` / `and_card.c`, any firmware's files; `and_files.c`, the
  projects; `platform/daisy/card.cpp`), the SDRAM extras, `web/andamento/`, its tests.
- **One save format:** `.tsp` (`platform/andamento/and_project.c`), with Andamento's own settings in the XPID part
  (TSP 0xC3) as (pid, value) pairs; a new setting needs only its pid. IDs and part numbers are claimed in
  tessera-notes ROADMAP "Number claims".
- Generator, page and parameter names stay Tessera's where the idea is the same (shorten for the screen, don't
  rename the idea). On-screen names avoid other makers' product names (ATLAS, TIDE, SWARM, Beads); credits name the
  originals.

## Build and test

```
make -C platform/daisy LIBDAISY_DIR=/path/to/libDaisy   # the firmware; prints the memory report
make -C platform/chooser LIBDAISY_DIR=/path/to/libDaisy # every firmware in its flash slot + the power-on chooser
web/andamento/build.sh                                  # the browser prototype (needs Emscripten / emcc)
web/andamento/build.sh --headers                        # only the generated headers (the host tests need them)
```

Host tests: `tests/and_tests.sh` (about a minute): Andamento's own jobs (`oled_render and_keys and_home and_out
and_ui and_mods and_pics and_master and_texture and_macro and_project and_files
and_voice and_link and_scan and_din board_out bench daisy_core family chooser`) and the core's tests from `tessera/tests` at 48 kHz, among them the golden renders
against `tests/golden_48k.txt`. No FM-1 package or JieLi SDK. `tests/and_tests.sh --list` names the jobs; name some to run only
those; `GOLDEN_UPDATE=1 tests/and_tests.sh regress` only after an intended change of the sound (review the diff).
Its header lists the core tests not yet ported to 48 kHz.

CI on every pull request and push to `main`: `platform/daisy` builds (`.github/workflows/daisy-build.yml`) and
`tests/and_tests.sh` passes (`.github/workflows/host-tests.yml`, with the screens' PNGs as an artifact).

## Hardware

- Daisy Seed (STM32H750, 480 MHz Cortex-M7, 64 KiB ITCM, 128 KiB DTCM, 512 KiB SRAM, 64 MiB SDRAM, QSPI flash).
  Audio at 48 kHz (`FS`). The layout and its checks: `platform/daisy/` (`tessera_daisy.lds`, `itcm_pick.py`,
  `memcheck.py`).
- Two SSD1322 128×64 OLEDs (16 grey levels), 8 encoders + ENERGY + VOL, 16 RGB keys, MIDI in/out, CV / gate for
  tracks 5 to 8. Details in the andamento repo.

## Rules

- Follow the existing conventions: the unity build (`web/andamento/sim.c`, `platform/daisy/` and the tests
  `#include` the `.c` files), C style, naming, comment density.
- All hardware access stays behind the platform layer, so the core and UI compile for host tests and the browser.
- Every automatic layer (Energy, Entries, Wander, Evolve, Gravity, the piece planner) has an off/zero position with
  no effect. Automation is opt-in.
- Every parameter has a central ID, range and help text. Fixed maximums for cords, sources, scopes, voices.
- Run the tests after every change. Report failures; do not hide them.
- Small commits, one change each, on a feature branch.
- Keep GPL-3.0 headers and the upstream attribution (Tessera, Melodee, Felucca, fm1-base), and a LICENSING.md row
  for each port.
- Do not commit build output, `__pycache__/` or backup files (`*.bak*`, `*.pre*`).
- Much of the tree is still the FM-1's (the JieLi HAL and build, the FM-1 UI, installer, recovery tools, site,
  Tessera's docs and releases). Remove or rewrite it in its own commits as Andamento replaces it; check the Daisy
  build and Andamento's tests still pass after each.
