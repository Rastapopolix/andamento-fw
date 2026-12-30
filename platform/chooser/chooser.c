/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's firmware chooser, the plain C half: which firmware starts at power-on, and the list to pick one from.
 * No hardware here (the board's half is main.cpp), so the PC tests every choice and both screens
 * (tests/chooser_test.c). Draws with Andamento's own screen code (and_fb.c, ssd1322.c) and reads the panel with its
 * scan (and_scan.c), so it looks and reads like the instrument.
 *
 * At power-on: the firmware the card's FIRMWARE.AND names starts at once, or Andamento's own with no card or no file.
 * The list shows instead when FUNC is held at power-on, when the one named isn't in the flash, or when a start didn't
 * arrive. On the list: turn DATA (or any encoder) or UP / DOWN, then YES, PLAY or DATA's push; or a key 1 to 8 starts
 * that one at once. A first draft: Theo to change. */
#include <stdint.h>
#include <string.h>
#include "chooser.h"

#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
enum { AB_GEN, AB_SOUND, AB_MOD, AB_FX, AB_PIECE, AB_MIX, AB_FUNC, AB_NO, AB_YES, AB_UP, AB_DOWN, AB_LEFT, AB_RIGHT,
       AB_REC, AB_PLAY, AB_STOP, AB_COUNT };     /* (and_ui.c's, as the scan numbers them) */

#include "../../tessera/firmware/src/mo_font.h"
#include "../andamento/and_fb.c"
#include "../andamento/ssd1322.c"
#include "../andamento/and_scan.c"

static const char *const CH_ID[CH_N] = {"andamento", "insular", "carpincho", "ferric", "achuma", "rinse", "reel",
                                        "softwax"};
static const char *const CH_NAME[CH_N] = {"ANDAMENTO", "INSULAR", "CARPINCHO", "FERRIC", "ACHUMA", "RINSE", "REEL",
                                          "SOFT WAX"};
enum { CH_WHY_HELD, CH_WHY_MISSING, CH_WHY_LOST };
static struct {
    uint8_t valid[CH_N], func, why, card;
    int8_t sel, missing, pick;
} ch;

const char *chooser_id(int i) { return i >= 0 && i < CH_N ? CH_ID[i] : ""; }

/* the name in the text, letters and digits only, small: "Soft Wax\r\n" and "softwax" are the same */
int chooser_parse(const uint8_t *p, int32_t n)
{
    char w[16];
    uint32_t k = 0;
    int i;
    for (; n > 0 && *p != '\n'; p++, n--) {
        uint8_t c = *p;
        if (c >= 'A' && c <= 'Z')
            c = (uint8_t)(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (k + 1u >= sizeof w)
                return -1;
            w[k++] = (char)c;
        }
    }
    w[k] = 0;
    for (i = 0; i < CH_N; i++)
        if (!strcmp(w, CH_ID[i]))
            return i;
    return -1;
}

uint32_t chooser_format(int i, uint8_t *out)
{
    uint32_t n = 0;
    const char *s = chooser_id(i);
    while (*s && n + 2u < CH_FILE_MAX)
        out[n++] = (uint8_t)*s++;
    out[n++] = '\n';
    return n;
}

static int ch_first(void)
{
    int i;
    for (i = 0; i < CH_N; i++)
        if (ch.valid[i])
            return i;
    return 0;
}

int chooser_power_on(const uint8_t valid[CH_N], int remembered, int card, int func_held, int lost)
{
    int want = remembered >= 0 && remembered < CH_N ? remembered : 0;   /* (no card or no file: Andamento's own) */
    memcpy(ch.valid, valid, CH_N);
    ch.card = (uint8_t)!!card;
    ch.pick = -1;
    ch.missing = -1;
    ch.sel = (int8_t)(ch.valid[want] ? want : ch_first());
    if (lost)
        ch.why = CH_WHY_LOST;
    else if (func_held)
        ch.why = CH_WHY_HELD;
    else if (!ch.valid[want])
        ch.why = CH_WHY_MISSING, ch.missing = (int8_t)want;
    else
        return want;
    return -1;
}

static void ch_move(int d)
{
    int i = ch.sel;
    while (d) {
        int s = d > 0 ? 1 : -1, j = i + s;
        while (j >= 0 && j < CH_N && !ch.valid[j])
            j += s;
        if (j < 0 || j >= CH_N)
            break;
        i = j;
        d -= s;
    }
    ch.sel = (int8_t)i;
}

static void ch_start(int i)
{
    if (i >= 0 && i < CH_N && ch.valid[i] && ch.pick < 0)
        ch.pick = (int8_t)i;
}

static void and_scan_input(uint32_t kind, uint32_t i, int32_t v)
{
    if (kind == AS_ENC_A)
        ch_move(v);
    else if (kind == AS_PUSH && i == AS_DATA && v)
        ch_start(ch.sel);
    else if (kind == AS_BUTTON) {
        if (i == AB_FUNC)
            ch.func = (uint8_t)!!v;
        else if (v && i == AB_UP)
            ch_move(-1);
        else if (v && i == AB_DOWN)
            ch_move(1);
        else if (v && (i == AB_YES || i == AB_PLAY))
            ch_start(ch.sel);
    } else if (kind == AS_KEY && v && i < CH_N)
        ch_start((int)i);
}

void chooser_scan(const uint8_t raw[CH_SCAN_BYTES]) { and_scan_bits(raw); }
int chooser_func_held(void)
{
    and_scan_poll();
    return ch.func;
}
int chooser_poll(void)
{
    int p;
    and_scan_poll();
    p = ch.pick;
    ch.pick = -1;
    return p;
}

/* the page screen: the eight, a row each, the one picked lit; the dial screen: why the list, and what to press */
void chooser_draw(void)
{
    char s[24];
    uint32_t i;
    and_target(AND_SCR_PAGE);
    and_clear();
    and_text_log_reset();
    for (i = 0; i < CH_N; i++) {
        int32_t y = (int32_t)i * 8;
        uint32_t on = (int)i == ch.sel, l = !ch.valid[i] ? 4u : on ? 0u : 15u;
        if (on)
            and_fill(0, y, AND_W, 8, 15);
        s[0] = (char)('1' + i), s[1] = ' ';
        strcpy(s + 2, CH_NAME[i]);
        and_text(3, y + 1, s, l, 12);
        if (!ch.valid[i])
            and_text(AND_W - 3 - 29, y + 1, "EMPTY", l, 5);
    }
    and_target(AND_SCR_DIAL);
    and_clear();
    and_text2(17, 1, "FIRMWARE", 15, 8);
    if (ch.why == CH_WHY_HELD)
        and_text(1, 20, "FUNC WAS HELD", 8, 21);
    else if (ch.why == CH_WHY_LOST)
        and_text(1, 20, "COULD NOT START IT", 8, 21);
    else {
        strcpy(s, ch.missing >= 0 ? CH_NAME[ch.missing] : "IT");
        strcat(s, " IS MISSING");
        and_text(1, 20, s, 8, 21);
    }
    and_text(1, 32, "TURN DATA, THEN YES", 15, 21);
    and_text(1, 42, "OR PRESS A KEY 1-8", 15, 21);
    and_text(1, 56, ch.card ? "KEPT ON THE SD CARD" : "NO SD CARD: NOT KEPT", 8, 21);
}

void chooser_blank(void)
{
    memset(and_fbs, 0, sizeof and_fbs);
}

void chooser_screen_init(void) { ssd1322_init(); }
void chooser_screen(uint8_t *buf, uint32_t screen)
{
    ssd1322_pack(and_fbs[screen == CH_SCREEN_DIAL ? AND_SCR_DIAL : AND_SCR_PAGE], buf);
    ssd1322_frame(buf);
    ssd1322_on(1);
}
