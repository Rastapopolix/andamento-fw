/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's firmware chooser (platform/chooser/chooser.c) on the PC:
 *   FIRMWARE.AND   every id read back from its own text; capitals, spaces and CR LF read the same; nonsense is none
 *   power-on       nothing held: the one the card names, Andamento's own with no card or file; the list when FUNC is
 *                  held, when the one named isn't in the flash, when a start was lost
 *   the list       DATA, any encoder, UP / DOWN skip the empty slots and stop at the ends; YES, PLAY, DATA's push
 *                  start the one lit; keys 1 to 8 start theirs; an empty one never starts
 *   the panel      FUNC and the keys through the real scan (and_scan.c: 3 scans to count)
 *   the screens    the list and its reasons, linted (tests/and_lint.h), kept as dir/ppm/chooser_*.ppm; one sent
 * Run: chooser_test [dir] */
#define AND_LINT 1
#include "../platform/chooser/chooser.c"
#include <stdio.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
#define AL_MARKS_X (AND_W + 2)                   /* (no header: no tracks' marks to keep clear of) */
#include "and_lint.h"

static const char *dir;
static uint32_t spi_cmds, spi_bytes, spi_last;   /* what went to the screen (the board's two calls) */
void and_spi_cmd(uint8_t c) { spi_cmds++, spi_last = c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p, spi_bytes += n; }
static const uint8_t ALL[CH_N] = {1, 1, 1, 1, 1, 1, 1, 1};

static void dump1(const char *name, const uint8_t *fb)
{
    char p[256];
    FILE *f;
    uint32_t i;
    if (!dir)
        return;
    snprintf(p, sizeof p, "%s/ppm/%s.ppm", dir, name);
    if (!(f = fopen(p, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", AND_W, AND_H);
    for (i = 0; i < AND_W * AND_H; i++) {
        uint32_t l = fb[i] & 15u;
        fputc((int)(255u * l / 15u), f);
        fputc((int)(208u * l / 15u), f);
        fputc((int)(32u * l / 15u), f);
    }
    fclose(f);
}
static void shot(const char *name)
{
    char b[96];
    chooser_draw();
    and_lint_text(name);
    CHECK(and_fbs[AND_SCR_PAGE][ch.sel * 8][0] == 15, "%s: the row picked (%d) not lit", name, ch.sel);
    snprintf(b, sizeof b, "chooser_%s_page", name);
    dump1(b, &and_fbs[AND_SCR_PAGE][0][0]);
    snprintf(b, sizeof b, "chooser_%s_dial", name);
    dump1(b, &and_fbs[AND_SCR_DIAL][0][0]);
}

/* the panel through the real scan: raw bits with the named inputs closed, for n scans */
static uint8_t raw[CH_SCAN_BYTES];
static void idle(void) { memset(raw, 0xFF, sizeof raw); }
static void closed(uint32_t what, int on)
{
    uint32_t i;
    for (i = 0; i < AS_BITS; i++)
        if (AND_SCAN_MAP[i] == what) {
            if (on)
                raw[i / 8u] &= (uint8_t)~(1u << (i % 8u));
            else
                raw[i / 8u] |= (uint8_t)(1u << (i % 8u));
            return;
        }
    CHECK(0, "no input 0x%02x in the scan", what);
}
static void scans(uint32_t n)
{
    while (n--)
        chooser_scan(raw);
}
/* a key pressed and let go on the list: what starts */
static int key(uint32_t k)
{
    int p;
    closed(AS_KEY + k, 1);
    scans(4);
    p = chooser_poll();
    closed(AS_KEY + k, 0);
    scans(4);
    return p >= 0 ? p : chooser_poll();
}

int main(int argc, char **argv)
{
    uint8_t t[CH_FILE_MAX], v[CH_N];
    int i;
    dir = argc > 1 ? argv[1] : NULL;

    /* FIRMWARE.AND */
    for (i = 0; i < CH_N; i++) {
        uint32_t n = chooser_format(i, t);
        CHECK(n > 1 && t[n - 1] == '\n', "format %d: no line end", i);
        CHECK(chooser_parse(t, (int32_t)n) == i, "format %d (%s): read back as %d", i, chooser_id(i),
              chooser_parse(t, (int32_t)n));
    }
    CHECK(chooser_parse((const uint8_t *)"Soft Wax\r\n", 10) == 7, "\"Soft Wax\" CR LF");
    CHECK(chooser_parse((const uint8_t *)"REEL", 4) == 6, "REEL, no line end");
    CHECK(chooser_parse((const uint8_t *)"  ferric \nreel\n", 15) == 3, "the first line only");
    CHECK(chooser_parse((const uint8_t *)"", 0) == -1, "empty");
    CHECK(chooser_parse((const uint8_t *)"tessera\n", 8) == -1, "not one of the eight");
    CHECK(chooser_parse((const uint8_t *)"reelreelreelreelreel", 20) == -1, "too long");

    /* power-on */
    CHECK(chooser_power_on(ALL, -1, 0, 0, 0) == 0, "no card: Andamento's own");
    CHECK(chooser_power_on(ALL, -1, 1, 0, 0) == 0, "no file: Andamento's own");
    CHECK(chooser_power_on(ALL, 6, 1, 0, 0) == 6, "the card's: Reel");
    CHECK(chooser_power_on(ALL, 6, 1, 1, 0) == -1 && ch.why == CH_WHY_HELD && ch.sel == 6, "FUNC held: the list, Reel lit");
    shot("held");
    CHECK(chooser_power_on(ALL, 6, 1, 0, 1) == -1 && ch.why == CH_WHY_LOST, "a start lost: the list");
    shot("lost");
    memcpy(v, ALL, CH_N);
    v[2] = v[5] = v[6] = 0;
    CHECK(chooser_power_on(v, 6, 1, 0, 0) == -1 && ch.why == CH_WHY_MISSING && ch.missing == 6 && ch.sel == 0,
          "Reel not flashed: the list, Andamento lit");
    shot("missing");
    v[0] = 0;
    CHECK(chooser_power_on(v, -1, 0, 0, 0) == -1 && ch.sel == 1, "Andamento not flashed, no card: the list, Insular lit");
    shot("nocard");

    /* the list: v = 0 1 2 3 4 5 6 7 with 0, 2, 5, 6 empty: Insular lit */
    and_scan_input(AS_ENC_A, AS_DATA, 1);
    CHECK(ch.sel == 3, "DATA +1 from Insular: Ferric (Carpincho empty), not %d", ch.sel);
    and_scan_input(AS_ENC_A, 2, 1);
    CHECK(ch.sel == 4, "encoder C +1: Achuma, not %d", ch.sel);
    and_scan_input(AS_ENC_A, AS_DATA, 1);
    CHECK(ch.sel == 7, "+1: Soft Wax (Rinse, Reel empty), not %d", ch.sel);
    and_scan_input(AS_ENC_A, AS_DATA, 5);
    CHECK(ch.sel == 7, "past the end: stays, not %d", ch.sel);
    and_scan_input(AS_ENC_A, AS_DATA, -9);
    CHECK(ch.sel == 1, "past the start: the first there, not %d", ch.sel);
    and_scan_input(AS_BUTTON, AB_DOWN, 1);
    CHECK(ch.sel == 3, "DOWN: Ferric, not %d", ch.sel);
    and_scan_input(AS_BUTTON, AB_UP, 1);
    CHECK(ch.sel == 1, "UP: Insular, not %d", ch.sel);
    CHECK(chooser_poll() == -1, "nothing pressed: nothing starts");
    and_scan_input(AS_BUTTON, AB_YES, 1);
    CHECK(chooser_poll() == 1, "YES: Insular starts");
    and_scan_input(AS_BUTTON, AB_PLAY, 1);
    CHECK(chooser_poll() == 1, "PLAY: the same");
    and_scan_input(AS_PUSH, AS_DATA, 1);
    CHECK(chooser_poll() == 1, "DATA's push: the same");
    and_scan_input(AS_PUSH, 0, 1);
    CHECK(chooser_poll() == -1, "encoder A's push: nothing");
    and_scan_input(AS_KEY, 6, 1);
    CHECK(chooser_poll() == -1, "key 7 (Reel, empty): nothing");
    and_scan_input(AS_KEY, 9, 1);
    CHECK(chooser_poll() == -1, "key 10: nothing");

    /* the panel, through the scan */
    chooser_power_on(ALL, -1, 1, 0, 0);
    idle();
    scans(10);
    CHECK(!chooser_func_held(), "a panel nobody touches: FUNC not held");
    closed(AS_BUTTON + AB_FUNC, 1);
    scans(2);
    CHECK(!chooser_func_held(), "FUNC for 2 scans: not yet");
    scans(2);
    CHECK(chooser_func_held(), "FUNC held from power-on: seen in 4 scans");
    closed(AS_BUTTON + AB_FUNC, 0);
    scans(4);
    CHECK(!chooser_func_held(), "FUNC let go");
    CHECK(key(4) == 4, "key 5 through the scan: Achuma starts");
    CHECK(key(7) == 7, "key 8 through the scan: Soft Wax starts");
    memset(raw, 0, sizeof raw);
    scans(10);
    CHECK(chooser_poll() == -1 && !chooser_func_held(), "the data line stuck low: not the whole panel pressed");

    {
        uint8_t buf[CH_SCREEN_BYTES];
        spi_bytes = 0;
        chooser_screen(buf, CH_SCREEN_DIAL);
        CHECK(spi_bytes >= CH_SCREEN_BYTES && spi_bytes < CH_SCREEN_BYTES + 16u && spi_last == 0xAF,
              "a screen sent: a frame (%u B) and the display on", spi_bytes);
        CHECK(buf[56 * AND_W + 6] == (uint8_t)(and_fbs[AND_SCR_DIAL][56][6] * 17u), "the dial screen packed");
    }
    chooser_blank();
    for (i = 0; i < AND_W * AND_H * AND_NSCR; i++)
        if ((&and_fbs[0][0][0])[i])
            break;
    CHECK(i == AND_W * AND_H * AND_NSCR, "blank: both screens dark");

    printf("chooser: %s (%u failures)\n", nfail ? "FAIL" : "ok", nfail);
    return nfail ? 1 : 0;
}
