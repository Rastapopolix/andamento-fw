/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The Daisy Seed's own core (platform/daisy/tessera_core.c, its flags) on the PC, as main.cpp runs it: blocks of 32 and
 * the millisecond tick, everything in and out as USB packets.   (run by tests/and_tests.sh)
 * Checks: the start-up figure sounds and the first input ends it; every track 1..4 has a sound under the page's keys and
 * under MIDI on its channel; PLAY sends tracks 5..8's MIDI out, and those notes coming back in play nothing. */
#include "../platform/daisy/tessera_core.c"
#include <stdio.h>
void and_spi_cmd(uint8_t c) { (void)c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p; (void)n; }

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static uint32_t ran_ms;
static int32_t run(uint32_t n)                   /* n ms; the peak, Q15 */
{
    static int32_t o[2 * CTL];
    static uint32_t due;
    int32_t pk = 0;
    uint32_t i;
    while (n--) {
        for (due += 48u; due >= CTL; due -= CTL) {
            tessera_core_block(o);
            for (i = 0; i < 2u * CTL; i++)
                pk = o[i] > pk ? o[i] : -o[i] > pk ? -o[i] : pk;
        }
        tessera_core_tick_ms();
        tessera_core_panel_poll();
        if (ran_ms++ % 1000u == 0u) {            /* the page's HELLO, once a second */
            static const uint8_t H[] = {4, 0xF0, 0x7D, 0x41, 4, 0x4E, AL_HELLO, 0, 5, 0xF7, 0, 0};
            tessera_core_usb_in(H, sizeof H);
        }
    }
    return pk;
}
static void page_in(uint8_t kind, uint8_t a, uint8_t b)
{
    uint8_t m[8] = {0xF0, 0x7D, 0x41, 0x4E, kind, a, b, 0xF7}, p[16];
    tessera_core_usb_in(p, and_link_packets(m, 8, p));
    run(2);
}
static void midi(uint8_t st, uint8_t d1, uint8_t d2)
{
    uint8_t p[4] = {(uint8_t)(st >> 4), st, d1, d2};
    tessera_core_usb_in(p, 4);
}

int main(void)
{
    uint8_t out[TESSERA_USB_BYTES], m[16 * 3];
    uint32_t t, n, k, sent = 0, own = 0;
    int32_t quiet, key, note;
    tessera_core_init();
    CHECK(run(2000) > 1000, "the start-up figure sounds");
    tessera_core_draw();
    for (n = 0; tessera_core_usb_next(out); n++)
        CHECK(n < 500u, "it comes to an end");
    CHECK(n > 10u, "the panel is sent (%u messages)", n);
    page_in(AL_KEY, 0, 1); page_in(AL_KEY, 0, 0);
    for (t = 0; t < 4u; t++) {
        page_in(AL_BUTTON, AB_FUNC, 1); page_in(AL_KEY, (uint8_t)t, 1); page_in(AL_KEY, (uint8_t)t, 0); page_in(AL_BUTTON, AB_FUNC, 0);
        CHECK(song.sel == t, "FUNC and key %u: its track", t + 1u);
        run(9000); quiet = run(100);
        page_in(AL_KEY, 0, 1); key = run(500); page_in(AL_KEY, 0, 0);
        run(9000);
        midi((uint8_t)(0x90u | t), t == 3u ? 36 : 64, 100); note = run(500); midi((uint8_t)(0x80u | t), t == 3u ? 36 : 64, 0);
        printf("  track %u: quiet %d, a key %d, a MIDI note %d\n", t + 1u, quiet, key, note);
        CHECK(quiet < 300 && key > 1000 && note > 1000, "track %u: silent, then heard", t + 1u);
    }
    run(9000);
    page_in(AL_BUTTON, AB_PLAY, 1); page_in(AL_BUTTON, AB_PLAY, 0);
    for (k = 0, key = 0; k < 8000u; k++) {
        int32_t pk = run(1);
        key = pk > key ? pk : key;
        for (n = tessera_core_midi_take(m, 16), t = 0; t < n; t++) {
            sent++;
            own += (m[3u * t] & 15u) >= 4u && (m[3u * t] & 15u) < 8u;
            midi(m[3u * t], m[3u * t + 1u], m[3u * t + 2u]);   /* a synth that echoes what it gets */
        }
    }
    printf("  playing: %u MIDI messages out in 8 s; tracks 1..4 empty: %d\n", sent, key);
    CHECK(song.playing && sent > 8u && own == sent, "tracks 5..8 play out on channels 5..8 (%u of %u)", own, sent);
    CHECK(key < 300, "and coming back in, they sound nothing (%d)", key);
    printf("daisy_core: %s\n", nfail ? "FAILED" : "ok");
    return nfail != 0;
}
