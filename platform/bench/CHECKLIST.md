# Andamento's first board test: the checklist

2026-12-31, for Theo's Daisy Seed3 on the breadboard, then the rev A boards. Go down the list in order. **Each stage
works without the ones after it**, so a part that hasn't come yet only means skipping its stage. Write what you measure
in the results table at the end, and send it back (a photo of the page is fine): those numbers set the circuit's gains,
the CV calibration and the board's last values before you order PCBs.

The wiring: tessera-notes `andamento/BREADBOARD.md` (stages 1 to 5: the Seed, sound, the shift registers, MIDI, the
screens) and the andamento repo's `hardware/README.md` with the schematics in `hardware/pdf/` (everything else: power,
CV, gates, lights, power-fail). Where the two differ, the schematics are newer: **the gates moved** from D18..D21 to a
74HCT595 on SPI6.

You need: a USB-C cable, a multimeter, a serial terminal on Windows (PuTTY), and a scope for a few steps (marked
**scope**; skip them if you don't have one to hand). The bench test is `andamento_bench.bin` ([README.md](README.md):
how to build, flash and open the console).

**Safety first, every stage:** power off while wiring. Before the first power-on of a new part, check with the meter that
3.3 V and 5 V aren't shorted to ground. Feel each new chip with a fingertip for the first ten seconds: hot means off.

---

## 1. The bare Seed3

Nothing wired but the USB-C cable.

- [ ] **The instrument first.** Flash `tessera_daisy.bin` (BREADBOARD.md stage 1). The LED blinks slowly and a short
      C E G figure plays on pins 18 and 19. Open the browser page, press **Daisy Seed...**, and **write down the load**,
      average and peak, stopped and then with all 8 tracks playing. This is the number everything else waits for.
- [ ] **USB MIDI:** the page shows the screens and its keys play. With the page closed, a DAW sees "Daisy Seed Built In".
- [ ] **Now the bench test.** Flash `andamento_bench.bin`. The LED blinks slowly. Windows' Device Manager shows a new
      "USB Serial Device (COMn)" under Ports. Open it in PuTTY, press Enter: the list appears.
- [ ] `i`: it should say **Daisy Seed3 (TAC5242 codec)** and CPU at 480 MHz. Write the line down.

If no COM port appears: another USB cable (some carry power only), then tap RESET.

## 2. Sound out, and the Seed's levels

Wire BREADBOARD.md stage 2 (10 uF to each jack, AGND to DGND). These two numbers set the audio stage's resistors.

- [ ] `a 1`: a 1 kHz tone on both outputs, -12 dBFS. `a 2` left only, `a 3` right only: each on its own jack.
- [ ] `a 4`: full scale. **Measure the output's size at pin 18** (before the capacitor): with the meter on AC volts it
      reads RMS; on a **scope**, read peak to peak. Write down both if you can. (The board's MODULAR gain of 3.4 assumes
      about 2.9 V peak to peak here.)
- [ ] **The input's full scale:** feed pin 16 (Audio In 1) a sine through 10 uF from a function generator or a VCO through
      an attenuator, ground to AGND. Type `a`: the meter shows the inputs' peaks. Raise the level until it just says
      **CLIP**, and measure that sine at pin 16. That's the input's full scale.
- [ ] `a 5`: the inputs go straight to the outputs. Listen for hum and hiss with nothing playing. `a 0` to stop.

## 3. The first knobs and buttons (74HC165 chip 1, then more)

Wire BREADBOARD.md stage 3, one chip to start.

- [ ] `p`, then press and turn everything. Each input says its name and where it is, e.g. `FUNC down (chip 1 G)`.
      **Each encoder:** one click clockwise should say `+1`, once. If it says `-1`, swap its A and B. If it says nothing
      until you've turned two clicks, or counts two a click, write down the encoder's part: it rests a different way
      from the EC11 the firmware expects.
- [ ] Note any `bounced N` above about 5 and which switch: the firmware ignores bounce under 3 ms, so it's only worth
      knowing.
- [ ] "every input reads pressed" when you type `p`: D27 isn't reaching chip 1's pin 9, or a chip has no power.
- [ ] Add the chips one at a time (8 in all). After each, `p` and press its eight inputs. Unused inputs need their
      pull-up too, or they read as held.
- [ ] Flash the instrument again and play it from the panel: a detent is one step, and nothing is missed when you turn fast.

## 4. MIDI on the jacks

Wire BREADBOARD.md stage 4 (or the main board's MIDI sheet).

- [ ] `m`, then play a keyboard into MIDI IN: `MIDI in: NOTE ON  ch 1 C4 (60) vel 100` and so on. Clock is not shown
      (too many), but start and stop are.
- [ ] `m 1`: a synth on MIDI OUT plays C4 on channel 1, half a second on, half off. If nothing: try the other TRS type
      (A/B swaps tip and ring).
- [ ] `m 2` with a cable from OUT to IN: **all 100 came back, every byte right**.

## 5. The screens

Wire BREADBOARD.md stage 5. The screens' own 3.3 V regulator, switched on with the Seed or before it.

- [ ] At power-on each shows the bring-up card, its name in the middle: **PAGE SCREEN** on the one on D7, **DIAL SCREEN**
      on D28. Photograph both. Check: the border on all four edges, TL TR BL BR the right way round, 16 steps from dark to
      bright. `s` draws the card again.
- [ ] `s 3`: every pixel lit on both. **Measure the screens' supply current** (meter in series with the regulator's
      input) and the regulator's output: still 3.3 V, and the regulator warm, not too hot to touch. `s 0` turns them off.
- [ ] Flash the instrument: both screens show the pages and follow the panel.

## 6. The SD card

A micro SD socket on D1..D6 (README: pins), 3.3 V, 47k pull-ups on DAT0..3 and CMD. A FAT32 card.

- [ ] `d`: mounted, its size, the files listed, then 1 MB written and read back: **every byte right**. Write down the
      write speed and the slowest piece's time. (Wrong bytes: shorten the wires; 25 MHz doesn't like long ones.)
- [ ] Take the card out, `d` again: NO CARD. Put it back, `d`: mounted.
- [ ] Flash the instrument: FUNC + PIECE opens PROJECTS. SAVE a project, power off, power on, LOAD it. Then on a
      computer the card has `PROJECTS/NAME.TSP`.

## 7. Gates and CLOCK OUT (74HCT595)

The main board's Gates sheet: the 595 on 5 V, its data from D18, clock D22, latch D20, then the op-amp at gain 2.

- [ ] Right at power-on, before typing anything, every gate output reads 0 V (the 595 is cleared first thing).
- [ ] `g`: GATE 1, 2, 3, 4, CLOCK OUT in turn, half a second each. On the meter: about 10 V on, 0 V off. An LED with 1k
      on each output does too.
- [ ] `g 1` .. `g 5` one at a time: only that output is high. `g 6` .. `g 8`: the VCF header's mode pins (595 QF QG QH)
      at 5 V. `g 0`: all low.
- [ ] **scope:** D22 (SCK) and D18 together while `g` runs: bursts of 8 clocks at 7.5 MHz.

## 8. CV out (DAC8565) and its calibration

The main board's CV sheet: the DAC on +5VA, its reference out, the OPA4172 at x 4.16, 0.1 % resistors.

- [ ] Before the first command: each CV output at 0 V. The DAC's reference pin (VREFH) at **2.500 V**.
- [ ] `c 1 5`: CV 1 at about 5 V. Then `c 2 5`, `c 3 5`, `c 4 5`. Each alone moves; the others stay.
- [ ] **Calibrate each output, with the meter on DC volts (as many digits as it has):**
      `k 1`, measure CV 1, type `r` and the reading (`r 1.0012`); it goes to about 9 V: measure, `r` again. It prints
      that output's numbers. Then `k 2`, `k 3`, `k 4`. Then `w` saves them on the card as `CVCAL.TXT`, which Andamento's
      firmware reads at every power-on: keep that card in the Seed. **Copy the four `cv_cal[...]` lines into the
      results** too (if the card is ever lost, they can go in by hand). (Measure with a module's input plugged in or not, as you'll play it; the
      1k is inside the feedback loop, so it should make no difference.)
- [ ] Check the calibration: `c 1 1`, `c 1 5`, `c 1 10`: within about 1 mV of 1, 5 and 10 V. Repeat for 2 to 4.
- [ ] `c 1`: CV 1 steps 0, 1, 2 .. 10 V, 2 s each. With an oscillator tracking 1 V an octave on it, it plays C up in
      octaves: listen that the octaves are octaves. `c 0` sets all four to 0 V.
- [ ] If `k` refuses the readings ("more than 10 % off"), check the x 4.16 resistors and the 2.5 V reference.

## 9. The lights (SK6812MINI-E chain)

The panel board's lights: the 74AHCT1G125 lifting D17 to 5 V, then the chain on +5V_LED.

- [ ] `l`: one light at a time, 0.4 s each, each named on the console (`1 KEY 1 red`, ...), red, then green, blue and
      white rounds. **Each light that comes on is the one named**, and the colour is the one named (red and green swapped
      means the chain isn't G R B).
- [ ] `l 4`: all white, dim: every one the same white. **Measure +5V_LED's current**: about 120 mA expected. `l 0` off.
- [ ] **scope:** D17 (before the buffer) while `l` runs: a 0 is about 0.3 us high, a 1 about 0.6 us, 1.25 us a bit.

## 10. VOL, CV IN, CLOCK IN, GATE IN

- [ ] `v`, turn VOL end to end: 0.00 to 3.30 V, smoothly.
- [ ] Still `v`: CV IN with nothing plugged in reads about 0 V at the jack (1.65 V at the pin). Feed -5, 0 and +5 V:
      the jack column follows. Write down the three readings.
- [ ] `t`, patch a clock into CLOCK IN: its edges count, and "every N ms" is its period. Then the same on GATE IN. Try
      a short trigger (1 ms) too: each one counts.

## 11. Power and the power-fail warning (main board)

The main board's Power sheet: USB-C in, the comparator, D2 and the 0.22 F supercap on the Seed's side.

- [ ] Each rail at its test point: +5V, +5V_LED, +12V, -12V, +5VA, 3V3. Write them down.
- [ ] **VIN's lowest working voltage** (a bench supply into SEED_VIN, the rest off): lower it slowly with `p` or `i`
      running, until the console stops or the LED stops blinking. Write down where. The hold-up time depends on it.
- [ ] `f`: it says PFAIL_N is high, and arms the log (`HOLDUP.TXT` open on the card). Pull the USB-C lead. The console
      goes too, of course: wait 5 s, plug it back in, reopen PuTTY, `f 1`: **the time the Seed kept going after the
      warning** (the plan wants about 500 ms).
- [ ] Flash the instrument, AUTOSAVE on (PROJECTS > AUTO), play, pull the lead. On the computer, `LAST.TSP`'s time is when
      the lead came out.

## 12. Measure the Seed3 itself

- [ ] With calipers: the distance between the Seed3's two rows of pins, centre to centre. The board's footprint has
      15.24 mm.

---

## Results

| | Reading |
| --- | --- |
| `i`: board, CPU | |
| Load, stopped / 8 tracks (average, peak) | |
| Audio out at 0 dBFS (`a 4`), pin 18: V RMS, V peak to peak | |
| Audio in full scale (CLIP), pin 16: V peak to peak | |
| Encoders: +1 a click, right way? (part number if not) | |
| Screens all lit (`s 3`): current, regulator's volts | |
| SD (`d`): write KB/s, slowest piece ms, read KB/s | |
| Gates on (`g`): volts | |
| DAC reference (VREFH) | |
| `cv_cal[0]` | |
| `cv_cal[1]` | |
| `cv_cal[2]` | |
| `cv_cal[3]` | |
| Lights all white (`l 4`): current | |
| CV IN at -5 / 0 / +5 V (`v`, the jack column) | |
| Rails: +5V, +5V_LED, +12V, -12V, +5VA, 3V3 | |
| VIN lowest working voltage | |
| Hold-up after the warning (`f 1`) | |
| Seed3's rows, centre to centre | |
| Anything odd | |
