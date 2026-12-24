/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's MIDI on the jacks (TRS or DIN, 31,250 baud), as bytes: in to the sequencer, tracks 5..8 out. The platform
 * moves the bytes (platform/daisy/main.cpp: USART1). Portable C, tested on the PC (tests/and_din_test.c).
 *
 * In: channel messages (with running status), Song Position, and clock, start, continue and stop, which may come in the
 * middle of another message. SysEx and the rest are passed over. They go in as source 2, as the FM-1's TRS jack does.
 *
 * Out: a message takes 1 ms on the wire, so they wait in a queue. When it fills, new notes are dropped first and the
 * last quarter is kept for everything else: a note left out is better than one that never ends. */

#define AD_OUT 256u                              /* bytes waiting to go out */

static struct {
    uint8_t st, need, got, d0;                   /* the message coming in: its status, data bytes wanted and had */
    uint8_t out[AD_OUT];
    volatile uint32_t w, r;                      /* the main loop writes, the timer reads */
    uint32_t dropped;
} ad;

static void and_din_byte(uint32_t b)             /* a byte in (from the timer, USB's interrupt held off) */
{
    uint32_t pkt;
    if (b >= 0xF8u) {
        if (b == 0xF8u || b == 0xFAu || b == 0xFBu || b == 0xFCu)
            midi_enqueue(0xFu | b << 8, 2u);
        return;                                  /* (running status goes on) */
    }
    if (b & 0x80u) {
        ad.st = b < 0xF0u || b == 0xF2u ? (uint8_t)b : 0u;   /* (SysEx, tune ..: their data bytes find no status) */
        ad.need = (b & 0xE0u) == 0xC0u ? 1u : 2u;
        ad.got = 0;
        return;
    }
    if (!ad.st)
        return;
    if (ad.got + 1u < ad.need) {
        ad.d0 = (uint8_t)b, ad.got = 1;
        return;
    }
    ad.got = 0;
    pkt = (ad.st == 0xF2u ? 3u : (uint32_t)ad.st >> 4) | (uint32_t)ad.st << 8;
    pkt |= ad.need == 2u ? (uint32_t)ad.d0 << 16 | b << 24 : b << 16;
    if (ad.st == 0xF2u)
        ad.st = 0;
    midi_enqueue(pkt, 2u);
}

static void and_din_put(const uint8_t m[3])      /* a 3-byte message to go out; main loop */
{
    uint32_t note = (m[0] & 0xF0u) == 0x90u && m[2], room = AD_OUT - (ad.w - ad.r), k;
    if (room < 3u || (note && room < AD_OUT / 4u + 3u)) {
        ad.dropped++;
        return;
    }
    for (k = 0; k < 3u; k++)
        ad.out[(ad.w + k) % AD_OUT] = m[k];
    RING_PUBLISH();
    ad.w += 3u;                                  /* (whole messages only) */
}

static uint32_t and_din_take(uint8_t *p, uint32_t max)   /* up to max bytes for the wire; the timer */
{
    uint32_t n = 0;
    while (n < max && ad.r != ad.w) {
        p[n++] = ad.out[ad.r % AD_OUT];
        RING_PUBLISH();
        ad.r++;
    }
    return n;
}
