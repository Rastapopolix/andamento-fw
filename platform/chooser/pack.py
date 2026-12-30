#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Theo Dainis
"""Andamento: the chooser and every firmware in one file, as they lie in the QSPI flash (slots.mk).

    pack.py OUT BASE SIZE FILE [BASE SIZE FILE ...]

The first BASE is where OUT is written (the chooser's, 0x90040000); each FILE goes at its BASE, the gaps erased flash
(0xFF), so one write of OUT puts every firmware in its slot. Fails if a file is missing, larger than its slot, or slots
overlap. Prints each slot's use."""
import sys


def size(s):
    return int(s[:-1]) * 1024 if s.endswith('K') else int(s, 0)


def main():
    out, args = sys.argv[1], sys.argv[2:]
    if not args or len(args) % 3:
        sys.exit(__doc__)
    slots = [(int(args[i], 0), size(args[i + 1]), args[i + 2]) for i in range(0, len(args), 3)]
    start = slots[0][0]
    image = bytearray()
    end = start
    for base, room, path in sorted(slots):
        if base < end:
            sys.exit('pack.py: %s at 0x%08X overlaps the slot before it (to 0x%08X)' % (path, base, end))
        try:
            data = open(path, 'rb').read()
        except OSError as e:
            sys.exit('pack.py: %s' % e)
        if len(data) > room:
            sys.exit('pack.py: %s is %d B, its slot %d B' % (path, len(data), room))
        image += b'\xff' * (base - start - len(image)) + data
        end = base + room
        print('  0x%08X %7d B of %7d B (%3d %%)  %s' % (base, len(data), room, 100 * len(data) // room, path))
    open(out, 'wb').write(image)
    print('%s: %d B, written at 0x%08X' % (out, len(image), start))


main()
