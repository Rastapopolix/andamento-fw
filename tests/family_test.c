/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's family host (platform/family/fam_core.c) with one of Theo's FM-1 firmwares, on the PC: what the board
 * calls (tessera_core.h), driven as main.cpp drives it.
 *   cc tests/family_test.c platform/family/<name>.c <its src files> -o family_<name>; family_<name> [dir]
 * Checks: it boots and sounds at 48 kHz (PLAY, then a key) within -1..1, PLAY starts it, the bands land on both screens and nothing is
 * drawn outside the 120 dots, the inks are the panel's levels, Andamento's keys and buttons reach the FM-1's, the lights
 * come back, MIDI goes out as 3-byte messages. Writes dir/ppm/family_<name>_*.ppm (tests/oled_render.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../platform/family/fam_core.c"
void host_midi(uint32_t pkt);                   /* (the adapter's: what the firmware sends) */

static int bad;
static uint32_t spi_bytes;                      /* the board's SPI (main.cpp): counted */
void and_spi_cmd(uint8_t c) { (void)c; spi_bytes++; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p; spi_bytes += n; }
static const char *dir;
static void ok(int c, const char *what)
{
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
    bad += !c;
}
static void dump1(const char *name, const uint8_t *fb)
{
    char p[256];
    FILE *f;
    uint32_t i;
    if (!dir)
        return;
    snprintf(p, sizeof p, "%s/ppm/family_%s.ppm", dir, name);
    if (!(f = fopen(p, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", AND_W, AND_H);
    for (i = 0; i < AND_W * AND_H; i++) {
        uint32_t l = fb[i] & 15u;
        fputc((int)(255u * l / 15u), f), fputc((int)(208u * l / 15u), f), fputc((int)(32u * l / 15u), f);
    }
    fclose(f);
}
static void dump(const char *what)
{
    char b[96];
    snprintf(b, sizeof b, "%s_%s_page", fam_info.name, what);
    for (char *c = b; *c; c++) *c = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
    dump1(b, &and_fbs[AND_SCR_PAGE][0][0]);
    b[strlen(b) - 4] = 0, strcat(b, "dial");
    dump1(b, &and_fbs[AND_SCR_DIAL][0][0]);
}
static float peak;
static uint32_t heard;
static void run_ms(uint32_t ms)                 /* 48 frames a ms: 3 blocks of 32 every 2 ms */
{
    static uint32_t frac;
    int32_t q[2 * TESSERA_CORE_BLOCK];
    uint32_t i;
    while (ms--) {
        tessera_core_tick_ms();
        frac += 48u;
        while (frac >= TESSERA_CORE_BLOCK) {
            frac -= TESSERA_CORE_BLOCK;
            tessera_core_block(q);
            for (i = 0; i < 2u * TESSERA_CORE_BLOCK; i++) {
                float a = (float)abs(q[i]) / 32767.f;
                if (a > peak) peak = a;
                heard += q[i] != 0;
            }
        }
    }
}
static uint32_t lit(uint32_t s, int32_t x0, int32_t x1)   /* pixels on in columns x0..x1 of a panel */
{
    uint32_t n = 0;
    for (int32_t y = 0; y < AND_H; y++)
        for (int32_t x = x0; x <= x1; x++)
            n += and_fbs[s][y][x] != 0;
    return n;
}

/* the adapter's firmware, seen from here: what an FM-1 key and button did */
static int pressed_key = -1, pressed_btn = -1;

int main(int argc, char **argv)
{
    uint8_t m[3 * 16];
    uint32_t i, n, levels[16] = {0};
    dir = argc > 1 ? argv[1] : 0;
    printf("== %s on Andamento\n", fam_info.name);
    tessera_core_init();
    run_ms(500);
    tessera_core_draw();
    dump("boot");
    ok(lit(AND_SCR_PAGE, 4, 123) > 50 && lit(AND_SCR_DIAL, 4, 123) > 50, "both screens drawn");
    ok(lit(AND_SCR_PAGE, 0, 3) + lit(AND_SCR_PAGE, 124, 127) + lit(AND_SCR_DIAL, 0, 3) + lit(AND_SCR_DIAL, 124, 127) == 0,
       "nothing outside the 120 dots, centred");
    for (int y = 0; y < AND_H; y++)
        for (int x = 0; x < AND_W; x++)
            levels[and_fbs[AND_SCR_DIAL][y][x] & 15u]++;
    ok(levels[15] > 0, "the ink at full (15)");
    for (i = 0, n = 0; i < 16u; i++) n += fam_levels[i] > 15u;
    ok(n == 0, "every ink a level 0..15");

    tessera_core_button(AB_PLAY, 1), tessera_core_button(AB_PLAY, 0);
    run_ms(3000);
    tessera_core_key(7, 1), run_ms(500), tessera_core_key(7, 0);   /* (and a key: Ferric's tape is empty, its voice sounds) */
    run_ms(500);
    ok(fam_playing(), "PLAY: playing");
    ok(heard > 1000u, "it sounds (PLAY, then a key)");
    ok(peak <= 1.f, "inside -1..1");
    tessera_core_draw();
    dump("play");
    tessera_core_button(AB_STOP, 1), tessera_core_button(AB_STOP, 0);
    run_ms(20);                                 /* (the firmware takes PLAY in its next block) */
    ok(!fam_playing(), "STOP: stopped");
    run_ms(200);
    {                                           /* started by the firmware itself (here MIDI Start): STOP still stops it */
        const uint8_t start[4] = {0x0F, 0xFA, 0, 0};
        tessera_core_usb_in(start, 4);
        run_ms(20);
        ok(fam_playing(), "MIDI Start: playing, PLAY not pressed");
        tessera_core_button(AB_STOP, 1), tessera_core_button(AB_STOP, 0);
        run_ms(20);
        ok(!fam_playing(), "  STOP stops it");
        run_ms(200);
    }

    for (i = 0; i < 8u; i++)                    /* every encoder turned and back: nothing breaks */
        tessera_core_enc(i, 1), tessera_core_enc(i, -1);
    tessera_core_data(1), tessera_core_data(-1);
    tessera_core_enc(0, 2);
    tessera_core_draw();
    dump("knob1");
    tessera_core_enc(0, -2);

    tessera_core_key(3, 1);
    ok(fam.key_down[3] == 6, "key 4: the FM-1's 4th white key (B)");
    tessera_core_button(AB_FUNC, 1);
    tessera_core_key(3, 0);                     /* let go under FUNC: still the white one */
    ok(fam.key_down[3] == 255, "  let go as pressed, FUNC or not");
    tessera_core_key(0, 1);
    ok(fam.key_down[0] == 1, "FUNC + key 1: the 1st black key");
    tessera_core_key(0, 0);
    tessera_core_key(12, 1);
    ok(fam.key_down[12] == 255, "FUNC + key 13: nothing (11 black keys)");
    tessera_core_key(12, 0);
    ok(tessera_core_led_buttons() >> AB_FUNC & 1u, "FUNC lit while held");
    tessera_core_button(AB_FUNC, 0);
    tessera_core_draw();
    for (i = 0, n = 0; i < 16u * 3u; i++) n += tessera_core_led_keys()[i] > 255u;
    ok(n == 0, "the keys' lights");

    for (i = 0; i < 1000u; i++) {               /* random hands: nothing breaks, the audio stays in range */
        uint32_t r = (uint32_t)rand();
        switch (r % 4u) {
        case 0: tessera_core_enc(r / 4u % 8u, (int32_t)(r / 32u % 5u) - 2); break;
        case 1: tessera_core_key(r / 4u % 16u, r / 64u & 1u); break;
        case 2: if (r / 4u % AB_COUNT != AB_DOWN && r / 4u % AB_COUNT != AB_PLAY) tessera_core_button(r / 4u % AB_COUNT, r / 64u & 1u); break;
        default: run_ms(r / 4u % 40u); break;
        }
        if (i % 50u == 0) tessera_core_draw();
    }
    for (i = 0; i < 16u; i++) tessera_core_key(i, 0);
    for (i = 0; i < AB_COUNT; i++) tessera_core_button(i, 0);
    ok(peak <= 1.f, "1000 random moves, still inside -1..1");

    /* MIDI out: as 3-byte messages; a clock in moves nothing out of range */
    while (tessera_core_midi_take(m, 16)) {}
    host_midi(0x09u | 0x90u << 8 | 60u << 16 | 100u << 24);
    n = tessera_core_midi_take(m, 16);
    ok(n == 1 && m[0] == 0x90 && m[1] == 60 && m[2] == 100, "MIDI out: a note as its 3 bytes");
    {
        const uint8_t clk[4] = {0x0F, 0xF8, 0, 0};
        for (i = 0; i < 48u; i++) tessera_core_usb_in(clk, 4), run_ms(20);
    }
    ok(peak <= 1.f, "MIDI clock in");
    {
        static uint8_t buf[TESSERA_SCREEN_BYTES];
        tessera_core_screen_init();
        spi_bytes = 0;
        tessera_core_screen(buf, TESSERA_SCREEN_PAGE);
        ok(spi_bytes >= TESSERA_SCREEN_BYTES, "a screen packed and sent to the SSD1322");
        tessera_core_testcard(buf);
    }
    (void)pressed_key, (void)pressed_btn;
    puts(bad ? "FAILED" : "all passed");
    return bad != 0;
}
