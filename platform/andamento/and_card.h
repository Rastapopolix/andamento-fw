/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento: the SD card, as the platform gives it (platform/daisy/card.cpp: libDaisy's SDMMC and FatFs; the host
 * tests and the browser: platform/andamento/and_card_ram.c, a card in memory). Only whole files, so a platform needs
 * no more than these seven calls, and everything above them (platform/andamento/and_card.c: names, a save that a
 * power cut can't half-write, the list of a folder) is plain C that runs the same everywhere and is tested on the PC.
 * C linkage: card.cpp is C++. Paths are "DIR/NAME.EXT" from the card's root, '/' between, no leading '/'.
 * Every call can take a while (an SD write: tens of milliseconds): the main loop only, never the audio callback. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int and_card_hw_mount(void);                     /* 1 a card is there and readable (mounted now if it wasn't) */
void and_card_hw_lost(void);                     /* a call failed: mount it again before the next */
int and_card_hw_put(const char *path, const uint8_t *p, uint32_t n);   /* the whole file, written and closed: 0 */
int32_t and_card_hw_get(const char *path, uint8_t *p, uint32_t max);   /* its length (read into p); -1 none or
                                                  * unreadable, -2 longer than max */
int and_card_hw_rename(const char *from, const char *to);              /* 0; to must not be there */
int and_card_hw_remove(const char *path);        /* 0 removed, -1 wasn't there or couldn't be */
int and_card_hw_mkdir(const char *path);         /* 0 made or already there */
/* each file (not folder) in dir, its name with the extension, to each(name, ctx); how many; -1 no such folder */
int32_t and_card_hw_list(const char *dir, void (*each)(const char *name, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
