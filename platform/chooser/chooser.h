/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's firmware chooser: the plain C half (chooser.c), as the board (main.cpp) and the host test
 * (tests/chooser_test.c) call it. README.md in this folder says how it all fits. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define CH_N 8                                   /* the firmwares, in platform/chooser/slots.mk's order */
#define CH_FILE "FIRMWARE.AND"                   /* on the card's root: the id of the one to start, as text */
#define CH_FILE_MAX 32u
enum { CH_SCREEN_PAGE, CH_SCREEN_DIAL };
#define CH_SCREEN_BYTES 8192                     /* a frame of one screen, as the SSD1322 takes it */
#define CH_SCAN_BYTES 8

const char *chooser_id(int i);                   /* "andamento", "insular" .. "softwax": slots.mk's names */
int chooser_parse(const uint8_t *p, int32_t n);  /* FIRMWARE.AND's text: the firmware it names, or -1 */
uint32_t chooser_format(int i, uint8_t *out);    /* FIRMWARE.AND's text for firmware i (CH_FILE_MAX room): its length */

/* at power-on: the firmwares in the flash (valid), the one FIRMWARE.AND names (-1: none, or no card), whether a card is
 * there, FUNC held, and lost: a start asked for didn't arrive (main.cpp). Returns the one to start now, or -1: show
 * the list */
int chooser_power_on(const uint8_t valid[CH_N], int remembered, int card, int func_held, int lost);
void chooser_scan(const uint8_t raw[CH_SCAN_BYTES]);   /* the panel's chain, as main.cpp reads it */
int chooser_func_held(void);                     /* FUNC down, as the scans so far have it */
int chooser_poll(void);                          /* the list: what was pressed or turned since; the one to start, or -1 */
void chooser_draw(void);                         /* both screens drawn (into memory) */
void chooser_blank(void);                        /* both screens dark (into memory) */
void chooser_screen_init(void);                  /* the SSD1322 selected set up (after its reset pulse) */
void chooser_screen(uint8_t *buf, uint32_t screen);   /* one screen packed into buf and sent, display on */

#ifdef __cplusplus
}
#endif
