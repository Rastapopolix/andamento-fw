/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The panel over USB MIDI (platform/andamento/and_link.c) on the PC, against the virtual prototype's build.
 *   and_link_test [file]   (run by tests/and_tests.sh; with a file, the USB packets sent and then both screens as they
 *                           were, for tests/and_link_test.mjs: the page's end of it)
 * Checks: silent without a HELLO; after one, both screens, the lights and the status arrive whole, then only what
 * changes; every byte is a legal SysEx byte in legal packets; each input does what the panel's own call does; edges only;
 * a page that goes away lets go of what it held; cut, foreign, long and garbage messages change nothing; MIDI notes from
 * outside sound, on the core's own parser. */
#include "../web/andamento/sim.c"
#include "../platform/andamento/and_link.c"
#include <stdio.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
static uint32_t calls;
static void and_link_input(uint32_t kind, int32_t a, int32_t b)
{
    calls++;
    switch (kind) {
    case AL_ENC: web_enc((uint32_t)a, b); break;
    case AL_PUSH: web_push((uint32_t)a); break;
    case AL_DATA: web_data(a); break;
    case AL_DATA_PUSH: web_data_push((uint32_t)a); break;
    case AL_BUTTON: web_button((uint32_t)a, (uint32_t)b); break;
    case AL_KEY: web_key((uint32_t)a, (uint32_t)b); break;
    default: web_volume((uint32_t)a); break;
    }
}
static void to_seed(uint32_t n, const uint8_t *m)
{
    static const uint8_t H[4] = {0xF0, 0x7D, 0x41, 0x4E};
    uint32_t i;
    for (i = 0; i < 4u; i++) and_link_byte(H[i]);
    for (i = 0; i < n; i++) and_link_byte(m[i]);
    and_link_byte(0xF7);
    and_link_poll();
}
#define SEND(...) do { uint8_t m_[] = {__VA_ARGS__}; to_seed(sizeof m_, m_); } while (0)
static void ms(uint32_t n) { while (n--) { web_ms(); and_link_poll(); } }

/* the page, in C: packets back to bytes, the tiles drawn */
static uint8_t got[AND_NSCR][AND_H][AND_W], got_keys[48], got_st[16], got_info[2];
static uint32_t nmsg, nbytes;
static FILE *out;
static void drain(void)                           /* everything the Seed has to say now */
{
    uint8_t m[AL_MSG_MAX], p[AL_MSG_MAX * 2], b[AL_MSG_MAX + 3];
    uint32_t n, i, k, np, nb, guard = 0;
    while ((n = and_link_next(m)) && guard++ < 1000u) {
        CHECK(n <= AL_MSG_MAX, "a message of %u bytes", n);
        np = and_link_packets(m, n, p);
        if (out) fwrite(p, 1, np, out);
        nmsg++; nbytes += np;
        for (i = nb = 0; i < np; i += 4u) {
            uint32_t len = p[i] == 4u || p[i] == 7u ? 3u : p[i] == 6u ? 2u : p[i] == 5u ? 1u : 0u;
            CHECK(len && (p[i] == 4u) == (i + 4u < np), "packet code %u at %u of %u", p[i], i, np);
            for (k = 0; k < len; k++) b[nb++] = p[i + 1u + k];
        }
        CHECK(nb == n && !memcmp(b, m, n), "the packets carry the message");
        CHECK(m[0] == 0xF0 && m[n - 1u] == 0xF7, "framed");
        for (i = 1; i + 1u < n; i++) if (m[i] & 0x80u) { CHECK(0, "byte %u of kind %u is %02X", i, m[4], m[i]); break; }
        if (m[4] == AL_INFO) memcpy(got_info, m + 5, 2);
        else if (m[4] == AL_STATUS) memcpy(got_st, m + 5, 16);
        else if (m[4] == AL_KEYS) memcpy(got_keys, m + 5, 48);
        else if (m[4] == AL_TILES) {
            for (i = 6; i < n - 1u;) {
                uint32_t t = m[i++], px = 0, r;
                while (px < 64u) for (r = (m[i] >> 4) + 1u, k = m[i++] & 15u; r--; px++)
                    got[m[5]][t / 16u * 8u + px / 8u][t % 16u * 8u + px % 8u] = (uint8_t)k;
                CHECK(px == 64u, "tile %u: %u pixels", t, px);
            }
        } else CHECK(0, "kind %u", m[4]);
    }
    CHECK(guard < 1000u, "it comes to an end");
}
static int same(void) { return !memcmp(got, and_fbs, sizeof got); }
static void show(void) { ms(AL_FRAME_MS + 1u); and_draw(); drain(); }

int main(int argc, char **argv)
{
    uint32_t i, was, k;
    if (argc > 1) out = fopen(argv[1], "wb");
    web_boot();
    ms(50); and_draw(); drain();
    CHECK(!nmsg, "nothing is sent before a HELLO");
    SEND(AL_KEY, 3, 1); CHECK(!calls, "nor an input taken");

    memset(got, 0xAA, sizeof got);
    SEND(AL_HELLO, 1); show();
    CHECK(got_info[0] == AL_VERSION && got_info[1] == NTRK, "INFO");
    CHECK(same(), "both screens whole after a HELLO");
    printf("  a whole picture: %u messages, %u bytes over USB\n", nmsg, nbytes);
    nmsg = nbytes = 0; drain(); CHECK(!nmsg, "nothing changed: nothing sent");
    SEND(AL_HELLO, 0); show(); was = nbytes; memset(got, 0, 8); SEND(AL_HELLO, 1); show();
    CHECK(same() && nbytes > was + 2000u, "HELLO full: all of it again");

    /* inputs: the same as the panel's own calls */
    SEND(AL_BUTTON, AB_GEN, 1); SEND(AL_BUTTON, AB_GEN, 0); show();
    CHECK(and_ui.page == AB_GEN && same(), "GEN pressed: its page, on the page's screens");
    CHECK(got_st[1] & 1u << AB_GEN, "and its light");
    calls = 0; SEND(AL_BUTTON, AB_FUNC, 1); SEND(AL_BUTTON, AB_FUNC, 1); CHECK(calls == 1u && and_ui.held[AB_FUNC], "a press twice: once");
    SEND(AL_BUTTON, AB_FUNC, 0); SEND(AL_BUTTON, AB_FUNC, 0); CHECK(calls == 2u && !and_ui.held[AB_FUNC], "a release too");
    SEND(AL_BUTTON, AB_NO, 1); SEND(AL_BUTTON, AB_NO, 0);
    {   uint8_t a[sizeof and_fbs];
        web_enc(8, -7); and_draw(); memcpy(a, and_fbs, sizeof a); web_enc(8, 7);
        SEND(AL_ENC, 8, 64 - 7); and_draw(); CHECK(!memcmp(a, and_fbs, sizeof a), "ENC: ENERGY 7 back, as the panel's own"); SEND(AL_ENC, 8, 64 + 7); }
    SEND(AL_VOLUME, 700 >> 7, 700 & 127); CHECK(song.master_q12 == (700 * 700) >> 8, "VOLUME");
    SEND(AL_BUTTON, AB_PLAY, 1); SEND(AL_BUTTON, AB_PLAY, 0);
    for (i = 0, was = nbytes; i < 90u; i++) { if (i % 20u == 0u) SEND(AL_HELLO, 0); ms(33); and_draw(); drain(); CHECK(same(), "playing: frame %u", i); }
    CHECK(got_st[0], "playing");
    printf("  playing: %u bytes a second over USB, %u voices\n", (nbytes - was) / 3u, got_st[6]);
    CHECK((nbytes - was) / 3u < 200000u, "well under what USB carries");
    {   const uint8_t *rgb = and_led_keys(); show(); rgb = and_led_keys(); for (i = k = 0; i < 48u; i++) k += got_keys[i] == rgb[i] >> 1; CHECK(k >= 40u, "the keys' lights (%u of 48)", k); }
    and_link_load(33, 250); show(); CHECK(got_st[4] == 33u && got_st[5] == 127u, "the load, held to what fits");

    /* gone with a key and FUNC down */
    calls = 0; SEND(AL_KEY, 5, 1); SEND(AL_BUTTON, AB_FUNC, 1); SEND(AL_DATA_PUSH, 1); CHECK(calls == 3u, "held");
    for (i = 0; i < AL_LEASE_MS + 5u; i++) ms(1);
    CHECK(calls == 6u && !and_ui.held[AB_FUNC] && !al.on, "3 s without a HELLO: all let go");
    nmsg = 0; drain(); CHECK(!nmsg, "and silent");
    SEND(AL_HELLO, 0); show(); CHECK(same(), "a HELLO again: the whole picture");
    SEND(AL_KEY, 5, 1); calls = 0; SEND(AL_BYE); CHECK(calls == 1u && !al.on, "BYE: let go at once");
    SEND(AL_HELLO, 1); calls = 0;

    /* what isn't ours, or is broken */
    SEND(AL_KEY, 99, 1); SEND(AL_BUTTON, AB_COUNT, 1); SEND(AL_ENC, 9, 70); SEND(AL_KEY, 3); SEND(0); SEND(77, 1, 1); SEND(AL_ENC, 1, 65, 1, 1, 1, 1, 1, 1, 1, 1, 1);
    and_link_byte(0xF0); and_link_byte(0x7D); and_link_byte(0x41); and_link_byte(0x90); and_link_byte(0xF7); and_link_poll();
    and_link_byte(0xF0); and_link_byte(0x43); for (i = 0; i < 4000u; i++) and_link_byte(i & 127u); and_link_byte(0xF7); and_link_poll();
    CHECK(!calls, "out of range, short, long, cut, another maker's: nothing (%u)", calls);
    {   uint32_t r = 12345u; for (i = 0; i < 300000u; i++) { r = r * 1664525u + 1013904223u; and_link_byte(r >> 24); if (i % 40u == 0u) and_link_poll(); } }
    and_link_byte(0xF7); and_link_byte(0xF0); and_link_byte(0x7D); and_link_byte(0xF8); and_link_byte(0x41); and_link_byte(0x4E); and_link_byte(AL_KEY); and_link_byte(2); and_link_byte(1); and_link_byte(0xF7);
    calls = 0; and_link_poll(); CHECK(calls == 1u, "after garbage, and round a clock byte: a good one is taken"); SEND(AL_KEY, 2, 0);
    for (i = 0; i < 100u; i++) { and_link_byte(0xF0); and_link_byte(0x7D); and_link_byte(0x41); and_link_byte(0x4E); and_link_byte(AL_DATA); and_link_byte(64); and_link_byte(0xF7); }
    and_link_poll(); CHECK(al.rx_w == al.rx_r, "too many at once: the queue holds");

    /* notes from outside (channel 1: track 1) */
    SEND(AL_BUTTON, AB_STOP, 1); SEND(AL_BUTTON, AB_STOP, 0); ms(3000);
    {   uint32_t t = trk_index(midi_track(0)), on = 0, off = 0;   /* (and_out.c keeps each track's note, for its lights) */
        for (i = 60; i < 72u; i++) {              /* (the demo's scale leaves some notes out: midi_map) */
            midi_in_event(0x9u | 0x90u << 8 | i << 16 | 100u << 24); ms(30); k = and_out.gate[t]; on += k;
            midi_in_event(0x8u | 0x80u << 8 | i << 16); ms(30); off += k && !and_out.gate[t];
        }
        printf("  MIDI channel 1 plays track %u: %u of an octave's 12 notes\n", t + 1u, on);
        CHECK(on >= 5u && off == on, "MIDI in: notes on (%u) and off (%u)", on, off); }

    SEND(AL_HELLO, 1); show(); CHECK(same(), "at the end");
    if (out) {                                    /* for the page's test: what it must have ended up with */
        uint32_t end = 0xFFFFFFFFu;
        fwrite(&end, 1, 4, out); fwrite(and_fbs, 1, sizeof and_fbs, out); fwrite(got_keys, 1, 48, out); fwrite(got_st, 1, 16, out);
        fclose(out);
    }
    printf("and_link: %s\n", nfail ? "FAILED" : "ok");
    return nfail != 0;
}
