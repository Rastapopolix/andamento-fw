# SPDX-License-Identifier: GPL-3.0-only
# Andamento's QSPI flash (8 MB, 0x90000000 on) with every firmware in it at once, one picked at power-on
# (platform/chooser/README.md). The one list of where each goes: platform/chooser/Makefile builds and packs them from it,
# and a firmware built with SLOT=<name> (platform/daisy, platform/family) is linked to start at its slot.
#
#   0x90000000  256 KB  the Daisy bootloader's (it leaves it alone; nothing goes there)
#   0x90040000  256 KB  the chooser: where the bootloader jumps at power-on
#   0x90080000  768 KB  each of the seven family ports (platform/family; the largest, Soft Wax, 579 KB on 2026-12-30)
#   0x905C0000    2 MB  Andamento's own firmware (platform/daisy; 716 KB on 2026-12-30), last: the one that grows, and
#                       the combined file (andamento_all.bin) ends with what it holds, not with an empty 1.3 MB
#   0x907C0000          the end: the bootloader's DFU writes no further (its "@Flash" layout, as dfu-util lists it)
# A firmware that outgrows its slot stops its own link (the linker's region overflows): then move the slots after it.
# SLOTS' order is the chooser's list and keys 1 to 8 (not the order in the flash).

CHOOSER_ORIGIN = 0x90040000
CHOOSER_SIZE = 256K
SLOTS = andamento insular carpincho ferric achuma rinse reel softwax

SLOT_ORIGIN_andamento = 0x905C0000
SLOT_SIZE_andamento = 2048K
SLOT_ORIGIN_insular = 0x90080000
SLOT_ORIGIN_carpincho = 0x90140000
SLOT_ORIGIN_ferric = 0x90200000
SLOT_ORIGIN_achuma = 0x902C0000
SLOT_ORIGIN_rinse = 0x90380000
SLOT_ORIGIN_reel = 0x90440000
SLOT_ORIGIN_softwax = 0x90500000
SLOT_SIZE_insular = 768K
SLOT_SIZE_carpincho = 768K
SLOT_SIZE_ferric = 768K
SLOT_SIZE_achuma = 768K
SLOT_SIZE_rinse = 768K
SLOT_SIZE_reel = 768K
SLOT_SIZE_softwax = 768K
