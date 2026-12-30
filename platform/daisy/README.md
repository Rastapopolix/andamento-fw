# platform/daisy: Tessera's core on a Daisy Seed

Andamento on an Electrosmith Daisy Seed (STM32H750, 480 MHz Cortex-M7): Tessera's engines, voices, mods, mixer,
sequencer and generators with Andamento's panel, built with libDaisy, through the Seed's codec at 48 kHz. A bare Seed
plays: over its own USB plug it is a MIDI device, and the page in the browser (`web/andamento`) is its panel (below).
The panel's parts go on the pins below, a few at a time if you like: the two
screens, the shift registers, MIDI on the jacks, four gates, a VOL pot. **None of those has run on a board yet**
(2026-12-25). Projects save to and load from a microSD card (2026-12-30, below). Still to come: the CV DAC, the
lights' driver. At power-on it
plays a short figure until the first key, button, encoder or MIDI note, so a silent board is a wiring question.

| File | What |
| --- | --- |
| `tessera_core.c` | the unity build of the portable core (the include list of `tests/hostsim.c`), with plain stand-ins for the FM-1's `fm1_*` names |
| `tessera_core.h` | what `main.cpp` calls: init, one 32-frame block, the millisecond tick |
| `card.cpp` | the SD card for `platform/andamento/and_card.h`: libDaisy's SDMMC1 (4 bits, 25 MHz) and FatFs with long names |
| `main.cpp` | libDaisy: the board, the codec at 48 kHz in blocks of 32 frames, the audio callback, the fast memories filled at boot, the LED, USB MIDI, the pins: the screens' SPI, the shift registers, MIDI on USART1, the gates |
| `tessera_daisy.lds` | the memory map: libDaisy's QSPI one, with the audio path in ITCM and DTCM (below) |
| `itcm_pick.py` | at build time, chooses the code that goes to ITCM, as much of the audio path as fits |
| `memcheck.py` | after the link: fails on a section nothing would copy, and prints where the audio path landed |
| `Makefile` | libDaisy's build, plus Tessera's generated headers with the tables at `MELODEE_FS=48000` |

## Build

Needs `arm-none-eabi-gcc` (Ubuntu: `sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi
libstdc++-arm-none-eabi-newlib`), Python 3, and a built libDaisy:

```
git clone --recursive https://github.com/electro-smith/libDaisy ~/src/libDaisy
make -C ~/src/libDaisy
make -C platform/daisy LIBDAISY_DIR=~/src/libDaisy
```

The result is `platform/daisy/build/tessera_daisy.bin`, built to run from the Seed's QSPI flash with the Daisy
bootloader (`APP_TYPE = BOOT_QSPI`). The link prints the memory use, then `memcheck.py` where the audio path went.
`.github/workflows/daisy-build.yml` builds it on every pull request that touches the core.

## Where things live

The STM32H750 has memories of very different speeds, and where the audio path sits decides how many voices fit.
`tessera_daisy.lds` is libDaisy's QSPI memory map with Tessera's hot parts moved into the two fast ones:

| Memory | Size | Speed | What goes there |
| --- | --- | --- | --- |
| ITCM | 64 KiB | the CPU's own, no wait | the code that runs for every sample: the FM-1's own choice (`.audio_text`, `.dsp_text`), then the mixer and the engines' render loops, as many as fit (`itcm_pick.py`) |
| DTCM | 128 KiB | the CPU's own, no wait | the tables those read (`.dsp_tables`, the sine, pitch and FM6 tables), the state they write (tracks, effects, FM6's RAM tables, the mix batch, the first banks of the audio arena), and the stack (32 KiB kept for it, from the top) |
| AXI SRAM | 512 KiB | fast, through the cache | everything else: the main audio arena, patterns, the FM-1's `.pool` and `.noinit` |
| RAM_D2_DMA | 32 KiB | not cached | what DMA reads or writes: libDaisy's audio buffers (16 KiB) and the screen's packed frame (8 KiB) |
| SDRAM | 64 MiB | slow, through the cache | nothing of Tessera's yet: long buffers later (Beads, samples), `DSY_SDRAM_BSS` |
| QSPI flash | 8 MiB | slow on a cache miss | the rest of the code and the constants |

Why: code in QSPI flash runs through a 16 KiB instruction cache, and every miss waits on the flash; ITCM never
misses. The DMA rule is the classic first bug on this chip: the CPU's data cache doesn't see what DMA does, so a
buffer DMA touches must sit where nothing is cached (or be cleaned and invalidated by hand). On 2026-11-13
(libDaisy 1289a00, arm-none-eabi-gcc 13.2): ITCM 58.5 of 64 KiB, DTCM 82.8 KiB plus the stack's 32, AXI SRAM
276 KiB, RAM_D2_DMA 24 of 32 KiB, QSPI 387 KiB. Only `mix_block` and `cord_block` (once a block each) stay in
QSPI for lack of room.

libDaisy's startup copies `.data` and zeroes `.bss`, nothing else, so `main.cpp` fills ITCM and DTCM first thing
(`tessera_memory_init`) and zeroes the SDRAM's `.sdram_bss` once `hw.Init` has started it. A section name the
linker script doesn't know would get a place in RAM and its bytes in flash, and nothing would ever copy them:
`memcheck.py` fails the build if that happens. Moving the FM-1's placements across (rather than dropping them, as
the first build did) also keeps its `noinline` and `always_inline`, which the compiler now honours.

## Flash

In the browser (Chrome or Edge), with https://flash.daisy.audio:

1. Once: put the Daisy bootloader on the Seed (hold BOOT, tap RESET, release BOOT; connect; flash the bootloader).
   Choose version **v6.4**, not v5.4, which the page offers first (2026-12-24): with a bootloader older than v6,
   libDaisy skips part of the board's set-up (the clocks, the LED, the SDRAM).
2. Tap RESET, and press BOOT while the LED pulses: the bootloader now waits. Connect again, choose
   `tessera_daisy.bin` as a file, flash.
3. The LED blinks slowly once it runs; the figure plays on the audio outputs.

Or with `dfu-util`: `make -C platform/daisy LIBDAISY_DIR=... program-boot` for step 1 and `... program-dfu` for step 2.
Rescue: hold BOOT, tap RESET, release BOOT, and start again from step 1.

## USB: the page as the panel, and MIDI

The Seed shows up on the computer as a MIDI device, "Daisy Seed Built In". (It was a serial port that printed the
audio load; it can't be both, and the page shows the load.)

- **The panel:** build the page (`web/andamento/build.sh`), open `build/andamento/index.html` in Chrome or Edge, press
  **Daisy Seed...** and allow MIDI. The page then shows the Seed's two screens and lights and sends it the encoders,
  buttons and keys. The messages are SysEx: `platform/andamento/and_link.c` lists them, `web/andamento/seed.js` is the
  page's end. A page that closes or crashes lets go of its keys within 3 s.
- **MIDI in:** channels 1 to 4 play tracks 1 to 4; clock, start and stop as on Tessera (MIDI IN).
- **MIDI out:** tracks 5 to 8, each on its CHAN (5 to 8 to start with), whether a page is connected or not. Those
  channels are ignored coming in, so a synth that echoes doesn't make a loop.
- On Windows one program at a time usually holds a MIDI port. With the page open, use its **Keyboard in** and
  **MIDI out...** to reach other gear; close it to give the Seed to a DAW.

`tests/and_link_test.c` and `.mjs` test both ends of the link; `tests/daisy_core_test.c` runs `tessera_core.c` itself on
the PC, played over USB packets. The USB driver in `main.cpp` is only tested by a board.

## The sample rate

The FM-1 runs at 44.1 kHz and the Seed's codec at 48 kHz. `tools/gen_tables.py` reads `MELODEE_FS` and every
rate-dependent number in the firmware is derived from `FS`, so this build plays in tune (`tests/fs_test.py`
checks it on the host). Since 2026-11-13 that includes the 808 kit (its fixed filters come from `gen_tables.py`;
its metal oscillators, which were 9 % sharp at 48 kHz, and its short envelopes are rescaled) and PHYS (the modes'
Q scale, Dust's density, the string's dispersion), each identical at 44.1 kHz. `fs_test.py` checks the cowbell's
pitch and the decays of four PHYS sounds. The 808's noise sounds (hats, snare, clap) and PHYS' plucks and bows
were compared by their spectra, octave by octave: what still differs comes from the random noise running a
different course at another rate, not from a number made for 44.1 kHz.

## The pins

| Seed pin | Name | What |
| --- | --- | --- |
| 1 | D0 | screens: RESET, both |
| 2..7 | D1..D6 | the microSD card, SDMMC1: D1 = DAT3, D2 = DAT2, D3 = DAT1, D4 = DAT0, D5 = CMD, D6 = CLK |
| 8 | D7 | page screen: chip-select |
| 9 | D8 | screens: SCLK |
| 10 | D9 | screens: D/C |
| 11 | D10 | screens: SDIN |
| 35 | D28 | dial screen: chip-select |
| 14, 15 | D13, D14 | MIDI out, MIDI in (31,250 baud) |
| 22 | D15 / A0 | VOL pot, only in a build with `make BOARD_VOL=1` |
| 25..28 | D18..D21 | gates, tracks 5..8 (3.3 V: a jack needs a buffer) |
| 32, 33, 34 | D25, D26, D27 | shift registers: LOAD, CLK, DATA |

Kept free: D11 / D12 (I2C, for ii), D16 (CV in), D22 / D23 (the Seed's DACs), D24 (gate in), D29 /
D30 (a second USB).

A part that isn't there reads as idle, so one firmware does for a bare Seed and a full panel. The order the shift
registers are wired in is `AND_SCAN_MAP` in `platform/andamento/and_scan.c`: chip 1 alone is two encoders, FUNC and PLAY.
Wiring, power and parts: tessera-notes `andamento/BREADBOARD.md`.

**Once a millisecond** a timer (TIM5, the lowest priority) reads the shift registers and moves MIDI's bytes, so drawing
a screen never costs a detent or a note. The main loop hands on what changed. MIDI uses the UART's own FIFOs, not
libDaisy's DMA: at 1289a00, sending while its listener runs locks up (main.cpp says why).

## The screens

Two yellow NHD-2.7-12864WDY3: 128 x 64 pixels, 16 levels, an SSD1322 controller each, in 4-wire SPI.
`platform/andamento/and_fb.c` is a screen as memory (a byte a pixel, 0..15) with the drawing calls;
`platform/andamento/ssd1322.c` sets the controller up and turns a frame into its 8,192 bytes. Both are plain C, so
`tests/oled_render.c` checks them on the PC through a model of the controller and makes PNGs in `build/oled/`.

They share one bus at 6.25 MHz, a frame at a time by DMA (10.5 ms each). The first picture, for a second, is the
bring-up card: a border all round, TL TR BL BR in their corners and 16 steps of brightness. A missing edge means the
column offset (`SSD_COL0`) is wrong, mirrored text the remap (`0xA0`).

**Power:** a screen can draw 360 mA at 3.3 V with every pixel lit. Give the screens their own 3.3 V regulator, not the
Seed's 3V3 pin.

## The SD card

A microSD card in a socket on D1..D6 (above; a breakout with 3.3 V and pull-ups on the data lines and CMD, about
47 kOhm, as on Adafruit's and SparkFun's, or the card won't start). FAT32, as a computer formats it. On the card:

| File | What |
| --- | --- |
| `PROJECTS/NAME.TSP` | a project: Tessera's `.tsp`, Andamento's own settings in its XPID part. The name (up to 20 of A-Z, 0-9 and space) is the file's, so a computer can copy, rename and back them up |
| `LAST.TSP` | the autosave, every 1, 2, 5 or 10 minutes when the music changed; loaded at power-on. OFF by default |
| `SETTINGS.AND` | the instrument's own settings (for now AUTOSAVE) |

On the panel: FUNC + PIECE opens PROJECTS (LOAD, SAVE, AUTO; `platform/andamento/and_files.c` has the controls). A save
goes to `NAME.TMP` first and only then replaces `NAME.TSP`, so a power cut or a card pulled out mid-save leaves the old
project (and_card.c). The card is read and written from the main loop: a save holds the audio interrupt off only while
the music is copied, a load while it is swapped in. `card.cpp` passes every byte through a 4 KB buffer in the AXI SRAM,
because the SD's DMA can't reach the stack (DTCM) or the D2 SRAM. **Not yet run on a board** (2026-12-30): the first
things to check are that a card mounts (PROJECTS lists, no NO SD in the header), the time a save takes, and whether
the audio clicks while one is copied. No power-down warning is wired yet, so the autosave runs on its timer only.

## Next

The plan is in the private notes (tessera-notes `andamento/DAISY_PORT.md`): the CV DAC, the lights, the demo projects
on the card. On the board, the first number to read is the processor's load, average and peak, which
the page shows beside its buttons.
