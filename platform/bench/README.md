# platform/bench: the bench test

A small firmware for bringing Andamento's board up a part at a time: on the breadboard first, then on the rev A boards.
It has no instrument in it. It talks to each part with the firmware's own drivers (`platform/daisy/board_io.h`, the same
code `main.cpp` runs) and tells you in words what it sees, over the Seed's USB as a serial port. So when something is
wrong, it's the wiring or the part, never the music. **[CHECKLIST.md](CHECKLIST.md) is the order to go in, and what to
write down.**

Every part is optional. One that isn't wired reads as idle or hears nothing, so the bench test runs on a bare Seed and
on the whole board alike.

**Not run on a board yet** (2026-12-31). It builds, and its arithmetic is tested on the PC (`tests/and_tests.sh bench`).

| File | What |
| --- | --- |
| `bench.cpp` | the program: the console, the 1 ms timer (panel, MIDI), audio, each test |
| `bench.h` | the parts with no hardware in them: the 64 inputs' names, the encoder decoder, the CV calibration, the typed commands, MIDI in words. `tests/bench_test.c` checks them, and checks the names against the firmware's own map (`platform/andamento/and_scan.c`) |
| `bench_screens.c` | the screens' pictures, with the firmware's own screen code (`and_fb.c`, `ssd1322.c`): the same bring-up card |
| `CHECKLIST.md` | the bring-up, step by step |

## Build

As `platform/daisy` (its README has the toolchain):

```
make -C platform/bench LIBDAISY_DIR=~/src/libDaisy
```

The result is `platform/bench/build/andamento_bench.bin`, about 145 KB, for the Daisy bootloader. CI builds it on every
pull request and push to `main` (`.github/workflows/daisy-build.yml`) and keeps the `.bin` as the run's artifact
`andamento-bench`, so you can also download it from the Actions page instead of building it.

## Flash

The same way as the firmware, with the Daisy bootloader (v6.4) already on the Seed (tessera-notes
`andamento/BREADBOARD.md`, stage 1):

1. In Chrome or Edge, open https://flash.daisy.audio.
2. Tap RESET on the Seed, then press BOOT while the LED pulses: the bootloader waits.
3. Connect, choose `andamento_bench.bin` as a file, flash. The LED blinks slowly once it runs.

Or `make -C platform/bench LIBDAISY_DIR=... program-dfu` with dfu-util (not installed in WSL yet).

**Going back to the instrument:** flash `platform/daisy/build/tessera_daisy.bin` the same way. With the power-on chooser
on the Seed (`platform/chooser`), the bench test lands in the chooser's slot at 0x90040000, where the bootloader starts.
It's smaller than that 256 KB slot, so the eight firmwares after it stay as they were: flash
`platform/chooser/build/chooser.bin` back afterwards (`make -C platform/chooser program-dfu`, or the web programmer).

**SWD:** the Seed3 comes without its debug header (tessera-notes `andamento/DAISY_PORT.md`, "Seed3 instead of rev 7"):
solder one on to use your programmer. You don't need it for the bench test.

## The console

The Seed shows up as a serial port: on Windows, Device Manager lists it under Ports as "USB Serial Device (COMn)".
Open it with any serial terminal. The speed setting doesn't matter over USB.

- **PuTTY** (putty.org): Connection type *Serial*, the COM number, *Open*.
- Or the **Arduino IDE**'s Serial Monitor, set to send "Carriage return".
- WSL can't see the port without extra set-up (usbipd), so use a Windows program.

Press Enter for the list. Type a letter, any numbers after it, then Enter: `s` shows the screens' card, `c 2 5` puts
CV 2 at 5 V. What is typed is echoed. `x` stops everything (silence, gates low, CV at 0 V, lights off).

| Command | What it does |
| --- | --- |
| `h` | the list. `i`: the Seed's version (from libDaisy: rev 4, 1.1, 2 DFM, 1.2 or Seed3), uptime, scans |
| `s`, `s 1`, `s 2`, `s 3`, `s 0` | the bring-up card on both screens, each named; every pixel lit on the page, the dial, both (the screens' worst current); off |
| `p` | the panel: each of the 64 inputs by name as it changes (`KEY 3 down (chip 3 C)`), with its bounce; each encoder's detents and running total; a warning when A and B jump together |
| `a 1` .. `a 5`, `a 0`, `a` | 1 kHz at -12 dBFS both / left / right, at 0 dBFS (full scale), the inputs to the outputs; silence; the inputs' meter |
| `m`, `m 1`, `m 2` | MIDI in, in words; a C4 a second out on channel 1; the loop test (OUT wired to IN: 100 notes out, all back?) |
| `g`, `g N`, `g 0` | the gates one after another; output N alone (1..4 the gates, 5 CLOCK OUT, 6..8 the VCF board's mode bits); all low |
| `c N V`, `c N`, `c 0` | CV N at V volts; CV N up in octaves, 0 to 10 V; all at 0 V |
| `k N`, `r V`, `w` | calibrate CV N: it goes to about 1 V, you type your meter's reading (`r 1.0012`), then about 9 V and again. `w` saves all four as `CVCAL.TXT` on the card |
| `l`, `l 1..4`, `l 0` | the lights one at a time, each named, in red, green, blue, white rounds; all one colour (dim); off |
| `d` | the SD card: mounted, its size, the root and `PROJECTS/` listed, 1 MB written and read back, timed |
| `v` | VOL and CV IN in volts, twice a second |
| `t` | CLOCK IN and GATE IN: their edges, and the time between |
| `f`, `f 1` | power-fail: the warning line watched, the hold-up logged to `HOLDUP.TXT`; then read the log |

## What the calibration gives the firmware

`w` saves the four outputs' numbers on the card as `CVCAL.TXT`, a line each: `CV1 -0.412 6337.905` (its code at 0 V,
its codes a volt). Andamento's firmware reads that file once at power-on (`platform/daisy/main.cpp`, `cv_cal_load`), so
leave the card in: nothing is typed into the code. An output still marked `(nominal: not measured)`, a line that isn't
right, or no card at power-on leaves that output at the circuit's nominal scale. `k` also prints each output's numbers
in the code's own form (`cv_cal[0] = {-0.412f, 6337.905f}`), for the results table. The two points are 1 V and 9 V, clear of the op-amp's rails. A reading more than 10 %
off the circuit's scale is refused: that's a wrong resistor or reference, not something to calibrate away.

## How it works

- **The console:** libDaisy's USB in serial (CDC) mode. What it says waits in an 8 KB ring and goes out in pieces from
  the main loop. With no terminal open the ring is dropped after half a second, so nothing piles up.
- **The panel:** TIM5 reads the shift registers once a millisecond, as the firmware does. A switch counts once it has held
  3 ms (the firmware's AS_HOLD); the flips before that are its bounce, counted. The encoders use the firmware's decoder
  (four steps, a detent once both contacts are open again).
- **MIDI** moves through the UART's FIFOs from the same timer, as in the firmware.
- **Clock in and gate in** use the pins' own interrupts (falling edges, since the transistor inverts), so a 1 ms trigger
  is never missed between scans.
- **Gates and CV** are written from the main loop. The bench is the only thing on SPI6, so no timer needs them.
- **Audio:** the codec at 48 kHz in blocks of 32, as the firmware. The inputs' peaks are kept in every mode.
- **The card:** libDaisy's SDMMC1 at 25 MHz and FatFs, as `platform/daisy/card.cpp`, through a buffer in the AXI SRAM
  (the SD's DMA can't reach DTCM).
