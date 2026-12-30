/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's family host: what one of Theo's FM-1 firmwares (Insular, Carpincho, Ferric, Achuma, ...) gives it, so the
 * same C that plays on the FM-1 plays on Andamento. Each firmware's adapter (platform/family/<name>.c) implements these
 * over the firmware's own portable src/, as its browser host (src/web.c) does; fam_core.c turns them into tessera_core.h,
 * which the board (platform/daisy/main.cpp) and the tests already call. Plan: tessera-notes andamento/FAMILY_PORTS.md.
 *
 * The ids are the FM-1's, as the family's firmwares number them (their B_ and K_ enums, their 27 keys from the lowest F),
 * so an adapter passes them straight on. One firmware a build (Theo's coordinator, 2026-12-29); a chooser at power-on may
 * come later, so nothing here is global to one firmware but the adapter's functions. */
#pragma once
#include <stdint.h>

#define FAM_W 120                               /* the family's screen: 120 x 120 dots, a byte each, an ink 0..15 */
#define FAM_H 120
#define FAM_KEYS 27                             /* the FM-1's keys, F to G; white 0 2 4 6 7 9 11 12 .., black 1 3 5 8 .. */
enum { FAM_B_FX, FAM_B_SEL, FAM_B_ENV, FAM_B_LFO, FAM_B_EDIT, FAM_B_GLO, FAM_B_HOME, FAM_B_SAVE, FAM_B_ARP, FAM_B_SEQ,
       FAM_B_PLAY, FAM_B_REC, FAM_B_OCTD, FAM_B_OCTU, FAM_B_COUNT };
enum { FAM_K_SELECT, FAM_K_ALGO, FAM_K_PRESETS, FAM_K_1, FAM_K_2, FAM_K_3, FAM_K_4, FAM_K_COUNT };

/* a band of the firmware's screen drawn on one of Andamento's: rows from .. from + n - 1 at row to, 4 dots in from the
 * left (120 of the panel's 128). Up to FAM_BANDS a panel; n 0 ends the list */
#define FAM_BANDS 3
typedef struct { uint8_t from, n, to; } fam_band_t;
/* the FM-1 flash sectors a firmware keeps its saves in (its presets, scenes, garden, settings), each FAM_SECTOR bytes at
 * the address the FM-1 has it; up to FAM_SECTORS, 0 ends the list */
#define FAM_SECTOR 4096u
#define FAM_SECTORS 2
typedef struct {
    const char *name;                           /* for the bring-up card, the tests and the save's file (A-Z, 0-9) */
    fam_band_t page[FAM_BANDS], dial[FAM_BANDS];
    uint32_t flash[FAM_SECTORS];
} fam_info_t;

extern const fam_info_t fam_info;

/* the main loop's */
void fam_boot(float rate);                      /* the sample rate first: before any other call, and before the audio */
void fam_key(int k, int down);                  /* FAM_KEYS */
void fam_btn(int b, int down);                  /* FAM_B_* */
void fam_enc(int e, int detents);               /* FAM_K_*, + clockwise */
int fam_playing(void);                          /* the firmware's own PLAY: it can start or stop itself (REC, a wake, MIDI Start) */
void fam_stop(void);                            /* optional: Andamento's STOP, at once (a firmware whose PLAY waits for the bar,
                                                 * as Ferric's with SNAP); without it, STOP presses PLAY while it plays */
const uint8_t *fam_draw(void);                  /* the screen drawn: FAM_W x FAM_H inks */
uint32_t fam_rgb(int ink);                      /* an ink's colour, 0xRRGGBB, as the firmware shows it now */
const uint8_t *fam_led_keys(void);              /* FAM_KEYS lights: 0 off, 1 dim, 2 lit */
const uint8_t *fam_led_btns(void);              /* FAM_B_COUNT lights, the same */
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max);   /* USB MIDI packets (cable 0) to send, how many */

/* the firmware's flash, on the SD card (fam_core.c): its sectors (fam_info.flash) kept in memory as the FM-1's flash, read
 * from FAMILY/<NAME>.SAV at power-on and written back from the main loop a moment after the firmware last wrote them. An
 * adapter gives these to the firmware for its own flash calls (st_read, the erase, the program, or a whole image), with
 * the FM-1's addresses. The firmware's own calls, so they run with the audio held off: nothing here touches the card */
int fam_flash_ok(void);                         /* 1: a card was there at power-on and its save (if any) read whole: the
                                                 * firmware has a flash. 0: as an FM-1 without one (NO FLASH, NOT SAVED) */
int fam_flash_read(uint32_t at, void *d, uint32_t n);       /* 0; -1 no flash, or not in the sectors (as st_read) */
int fam_flash_erase(uint32_t at);                           /* the sector at at, all 0xFF: 0; -8 not one of them */
int fam_flash_prog(uint32_t at, const void *s, uint32_t n); /* as NOR flash, bits only cleared: 0; -8 not in them */
void fam_flash_now(void);                       /* written at the next card poll, without waiting for the writes to rest */
void fam_card(void);                            /* optional: the main loop's, before the host writes (a firmware that asks
                                                 * its host to write when it is ready, as Achuma's save_due) */
void fam_card_done(int ok);                     /* optional: after each write to the card, 1 it is there whole */

/* the audio's */
void fam_block(float *l, float *r, uint32_t n); /* n <= 32 frames, -1 .. 1 */
void fam_midi_in(uint32_t pkt);                 /* a USB MIDI packet from outside (USB or the jacks): clock, notes */
