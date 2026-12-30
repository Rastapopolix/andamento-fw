# The firmware chooser: every firmware on the Seed at once

Andamento's own firmware and the seven family ports (Insular, Carpincho, Ferric, Achuma, Rinse, Reel, Soft Wax) all
live in the Seed's QSPI flash together, and one is picked at power-on. Nothing is shared between them while they
run: only one runs at a time, and each has the whole chip (ITCM, DTCM, SRAM, SDRAM) exactly as when it was the only
firmware on the board. The chooser is a separate small program that only decides which one starts.

## Using it

- **Power on with nothing pressed:** the firmware you used last starts straight away (the card's `FIRMWARE.AND`
  says which). With no card, or no file yet: Andamento's own.
- **Hold FUNC while powering on:** the list. Turn DATA (or any encoder, or UP / DOWN) and press YES, PLAY or DATA's
  push; or press key 1 to 8 to start that one at once. The one you start is written to `FIRMWARE.AND`, so it
  starts by itself next time.
- The list also shows by itself when the firmware named on the card isn't in the flash ("REEL IS MISSING"), and when
  a start didn't arrive ("COULD NOT START IT", see below).
- `FIRMWARE.AND` is a one-line text file on the card's root (`reel`, `soft wax`, `Andamento` all read fine): it can
  be written on a computer too.
- To get back to the list from inside a firmware: power off, hold FUNC, power on.

These controls are a first draft, to change once it's in hand.

## Building and flashing

```
make -C platform/chooser LIBDAISY_DIR=~/src/libDaisy     # all nine programs, and build/andamento_all.bin
make -C platform/chooser program-all                     # write it over USB: Daisy bootloader's DFU window
```

`andamento_all.bin` is every program in its place, one file (6.5 MB on 2026-12-30), written at 0x90040000 like any
Daisy program: `program-all`, `dfu-util` or the Daisy web programmer. It takes longer to write than one firmware.

One firmware alone, after the first full write (the others stay):

```
make -C platform/daisy SLOT=andamento program-dfu        # Andamento's own, into its slot
make -C platform/family NAME=reel SLOT=1 program-dfu     # a port, into its slot
make -C platform/chooser program-dfu                     # the chooser itself
```

Without `SLOT` those Makefiles build as before: the one firmware on the Seed, at 0x90040000. Writing one of those
replaces the chooser (and the others can no longer be started until `andamento_all.bin` goes back on).

## Where everything is

`slots.mk` is the one list (the Makefiles and the chooser all read it):

| QSPI | Size | What | Used (2026-12-30) |
| --- | --- | --- | --- |
| 0x90000000 | 256 KB | the Daisy bootloader's: left alone | |
| 0x90040000 | 256 KB | the chooser, where the bootloader jumps | 97 KB |
| 0x90080000 | 768 KB each | Insular, Carpincho, Ferric, Achuma, Rinse, Reel, Soft Wax, in that order | 164 to 579 KB |
| 0x905C0000 | 2 MB | Andamento's own, last: the one that grows | 716 KB |
| 0x907C0000 | | the end: the bootloader's DFU writes no further | |

A firmware that outgrows its slot stops its own link with a clear error; `pack.py` checks again when it packs.

## How a firmware is started

Each firmware is the same build as before, only linked to start at its slot. The chooser starts it in the state the
Daisy bootloader would: it writes a request (a magic word and the slot's address) at the top of the backup SRAM,
resets the chip through libDaisy's `ResetToBootloader(DAISY_SKIP_TIMEOUT)` (so the bootloader doesn't wait its 2.5 s),
and when the chooser comes back up it finds the request before setting anything up and jumps into the slot: its
vector table, stack and reset handler. Nothing the chooser started (screens, the card, timers) is left running.

The request is used once: a reset from inside a firmware returns to the chooser, which starts the remembered one
again. If the request ever went missing across the reset (a bootloader that clears the backup SRAM; not expected),
the chooser sees a software reset with no request and shows the list instead of resetting again and again.

## What to check first on a board

None of this has run on a board yet (2026-12-30). In order:

1. Write `andamento_all.bin`; power on with no card: Andamento's bring-up card and then its screens.
2. Hold FUNC at power-on: the list on both screens; keys and DATA move and start.
3. Start a port from the list: its own bring-up card shows its name. Then power-cycle: it starts by itself.
4. Without a card, the list says "NO SD CARD: NOT KEPT" and every power-on starts Andamento.
5. If a start ends on "COULD NOT START IT", the bootloader cleared the backup SRAM: tell Claude.

Also worth knowing: the Daisy bootloader flashes the first `.bin` it finds in the SD card's root at power-on. Copying
`andamento_all.bin` there installs everything with no computer; take it off afterwards, or leave it (the bootloader
skips a file that matches what's already in the flash).
