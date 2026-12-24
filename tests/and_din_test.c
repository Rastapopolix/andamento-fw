/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* MIDI on the jacks (platform/andamento/and_din.c) in the Seed's own core, on the PC.   (run by tests/and_tests.sh)
 * Checks: messages in, one byte at a time and with running status; a clock in the middle of one; SysEx passed over;
 * Song Position; starting in the middle; a note heard on track 1; out in order; a full queue keeps the note-offs. */
#include "../platform/daisy/tessera_core.c"
#include <stdio.h>
void and_spi_cmd(uint8_t c) { (void)c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p; (void)n; }

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* the bytes in, one at a time; the packets they make */
static uint32_t in(const uint8_t *b, uint32_t n, uint32_t *pkt)
{
    uint32_t at = mi_w, k = 0;
    while (n--)
        tessera_core_din_in(b++, 1);
    for (; at != mi_w; at++)
        pkt[k++] = midi_in_q[at % MQ];
    mi_r = mi_w;
    return k;
}
#define IN(...) (n = in((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}), p))
#define P(c, a, b, d) ((uint32_t)(c) | (uint32_t)(a) << 8 | (uint32_t)(b) << 16 | (uint32_t)(d) << 24)

int main(void)
{
    uint32_t p[32], n, i, on = 0, off = 0;
    uint8_t w[AD_OUT];
    int32_t o[2 * CTL], pk = 0;
    tessera_core_init();
    IN(0x40, 0x12, 0x90, 60, 100);
    CHECK(n == 1u && p[0] == P(9, 0x90, 60, 100), "starting in the middle of a message: the next one whole");
    IN(62, 90, 62, 0);
    CHECK(n == 2u && p[0] == P(9, 0x90, 62, 90) && p[1] == P(9, 0x90, 62, 0), "running status");
    IN(0xB1, 0xF8, 1, 0xF8, 64);
    CHECK(n == 3u && p[0] == P(15, 0xF8, 0, 0) && p[2] == P(11, 0xB1, 1, 64), "a clock inside a message");
    IN(0xC2, 5, 6);
    CHECK(n == 2u && p[0] == P(12, 0xC2, 5, 0) && p[1] == P(12, 0xC2, 6, 0), "two data bytes, two program changes");
    IN(0xF0, 0x7D, 1, 2, 3, 0xF7, 60, 100);
    CHECK(!n, "SysEx passed over, and no running status after it");
    IN(0xF2, 1, 2, 3, 4);
    CHECK(n == 1u && p[0] == P(3, 0xF2, 1, 2), "Song Position");
    IN(0xFA, 0xFE, 0xFC);
    CHECK(n == 2u && p[0] == P(15, 0xFA, 0, 0) && p[1] == P(15, 0xFC, 0, 0), "start, stop; active sensing passed over");

    CHECK(daisy_demo == 0, "a note ends the start-up figure");
    for (i = 0; i < 12000u; i++)
        tessera_core_block(o);
    tessera_core_din_in((const uint8_t[]){0x90, 64, 110}, 3);
    for (i = 0; i < 750u; i++) {
        uint32_t k;
        tessera_core_block(o);
        for (k = 0; k < 2u * CTL; k++)
            pk = o[k] > pk ? o[k] : pk;
    }
    CHECK(pk > 1000, "a note in on channel 1 sounds (%d)", pk);
    tessera_core_din_in((const uint8_t[]){0x80, 64, 0}, 3);

    CHECK(!tessera_core_din_take(w, 4), "nothing to send");
    tessera_core_din_put((const uint8_t[]){0x94, 48, 100});
    tessera_core_din_put((const uint8_t[]){0x84, 48, 0});
    CHECK(tessera_core_din_take(w, 4) == 4u && w[0] == 0x94 && w[2] == 100 && w[3] == 0x84, "out in order, any number at a time");
    CHECK(tessera_core_din_take(w, 9) == 2u && w[0] == 48 && w[1] == 0, ".. the rest");
    for (i = 0; i < 80u; i++)                    /* far more notes than the wire takes, then each one's end */
        tessera_core_din_put((const uint8_t[]){0x95, (uint8_t)(i & 127u), 100});
    for (i = 0; i < 20u; i++)
        tessera_core_din_put((const uint8_t[]){0x85, (uint8_t)i, 0});
    while (tessera_core_din_take(w, 3) == 3u)
        on += w[0] == 0x95, off += w[0] == 0x85;
    printf("  a full queue: %u notes sent, %u ends\n", on, off);
    CHECK(on >= 60u && on < 80u && off == 20u, "a full queue drops new notes, never the ends");
    printf(nfail ? "and_din: %u FAILED\n" : "and_din: ok\n", nfail);
    return nfail != 0;
}
