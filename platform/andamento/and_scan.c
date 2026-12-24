/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's panel, read: 8 shift registers (74HC165) in a chain give 64 inputs over 3 pins: the 10 encoders (A, B and
 * push each), the 16 buttons, the 16 keys, 2 spare. Every input has a pull-up and its switch goes to ground, so 1 is
 * idle and 0 is pressed.
 *
 * The platform shifts the 64 bits in once a millisecond from a timer (platform/daisy/main.cpp), so a slow screen never
 * costs a detent, and calls and_scan_bits; the main loop calls and_scan_poll, which hands what changed to the panel in
 * the order it happened (FUNC before the key it goes with).
 *
 * A panel can be built a chip at a time. AND_SCAN_MAP has the chips in the order they are worth adding on a breadboard;
 * the last chip's serial input (SER, pin 10) goes to 3.3 V, so the chips that aren't there read as idle, and a data pin
 * with nothing on it (pulled up) reads as a panel nobody touches.
 *
 * Switches bounce: a change counts once it has held AS_HOLD scans. Encoders need no debounce of that kind: the decoder
 * follows A and B through their four steps, so a bounce goes one step on and one back. A detent is counted when both
 * contacts are open again (the resting place of the usual 24-detent, 24-pulse encoder) after at least half the way
 * round. Portable C, tested on the PC (tests/and_scan_test.c). Included after and_ui.c. */

#define AS_CHIPS 8u
#define AS_BITS (8u * AS_CHIPS)
#define AS_HOLD 3u                               /* scans (ms) a switch holds before it counts */
#define AS_ENCS 10u                              /* 0..7 the grid, 8 ENERGY, 9 DATA */
#define AS_DATA 9u
#define AS_RING 64u

enum { AS_NONE, AS_ENC_A = 0x10, AS_ENC_B = 0x20, AS_PUSH = 0x30, AS_BUTTON = 0x40, AS_KEY = 0x60 };   /* + the number */
#define AS_ENC(i) AS_ENC_A + (i), AS_ENC_B + (i), AS_PUSH + (i)
#define AS_K4(k) AS_KEY + (k), AS_KEY + (k) + 1, AS_KEY + (k) + 2, AS_KEY + (k) + 3

/* chip 1 is the one whose output (QH, pin 9) reaches the Seed; inputs A..H (pins 11 12 13 14 3 4 5 6) in order */
static const uint8_t AND_SCAN_MAP[AS_BITS] = {
    /* 1 */ AS_ENC(0), AS_ENC(1), AS_BUTTON + AB_FUNC, AS_BUTTON + AB_PLAY,
    /* 2 */ AS_BUTTON + AB_GEN, AS_BUTTON + AB_SOUND, AS_BUTTON + AB_MOD, AS_BUTTON + AB_FX,
            AS_BUTTON + AB_PIECE, AS_BUTTON + AB_MIX, AS_BUTTON + AB_NO, AS_BUTTON + AB_YES,
    /* 3 */ AS_K4(0), AS_K4(4),
    /* 4 */ AS_ENC(AS_DATA), AS_ENC(8), AS_BUTTON + AB_LEFT, AS_BUTTON + AB_RIGHT,
    /* 5 */ AS_ENC(2), AS_ENC(3), AS_BUTTON + AB_UP, AS_BUTTON + AB_DOWN,
    /* 6 */ AS_ENC(4), AS_ENC(5), AS_BUTTON + AB_REC, AS_BUTTON + AB_STOP,
    /* 7 */ AS_ENC(6), AS_ENC(7), AS_NONE, AS_NONE,
    /* 8 */ AS_K4(8), AS_K4(12),
};

static void and_scan_input(uint32_t kind, uint32_t i, int32_t v);   /* the platform's: AS_ENC_A (v detents), AS_PUSH,
                                                                     * AS_BUTTON, AS_KEY (v 1 down, 0 up) */
static struct {
    uint8_t down[AS_BITS], hold[AS_BITS];        /* what the panel was told; scans the input has differed from it */
    uint8_t ab[AS_ENCS];                         /* the last A and B, 1 = closed: A | B << 1 */
    int8_t step[AS_ENCS];                        /* quarter steps since the rest */
    struct { uint8_t what; int8_t v; } ring[AS_RING];
    volatile uint32_t w, r;                      /* the timer writes, the main loop reads */
} as;

static int as_put(uint32_t what, int32_t v)
{
    if (as.w - as.r >= AS_RING)
        return 0;
    as.ring[as.w % AS_RING].what = (uint8_t)what;
    as.ring[as.w % AS_RING].v = (int8_t)v;
    RING_PUBLISH();
    as.w++;
    return 1;
}

/* the 8 bytes as they come: chip 1 first, each chip's input H first (its highest bit). From the timer */
static void and_scan_bits(const uint8_t raw[AS_CHIPS])
{
    static const int8_t STEP[16] = {0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0};   /* [was << 2 | now] */
    uint8_t ab[AS_ENCS] = {0};
    uint32_t i, all = 0;
    for (i = 0; i < AS_CHIPS; i++)
        all |= raw[i];
    if (!all)                                    /* (everything pressed: the data line is stuck low, not a panel) */
        return;
    for (i = 0; i < AS_BITS; i++) {
        uint32_t closed = !(raw[i / 8u] >> (i % 8u) & 1u), what = AND_SCAN_MAP[i], n = what & 15u;
        if (what == AS_NONE)
            continue;
        if (what < AS_PUSH) {
            ab[n] |= (uint8_t)(closed << (what >= AS_ENC_B));
            continue;
        }
        if (closed == as.down[i])
            as.hold[i] = 0;
        else if (as.hold[i] + 1u < AS_HOLD)
            as.hold[i]++;
        else if (as_put(what, (int32_t)closed))  /* (no room: tried again at the next scan, so nothing sticks) */
            as.down[i] = (uint8_t)closed, as.hold[i] = 0;
    }
    for (i = 0; i < AS_ENCS; i++) {
        as.step[i] = (int8_t)(as.step[i] + STEP[as.ab[i] << 2 | ab[i]]);
        as.ab[i] = ab[i];
        if (!ab[i]) {
            if (as.step[i] >= 2 || as.step[i] <= -2)
                as_put(AS_ENC_A + i, as.step[i] > 0 ? 1 : -1);
            as.step[i] = 0;
        }
    }
}

static void and_scan_poll(void)
{
    while (as.r != as.w) {
        uint32_t what = as.ring[as.r % AS_RING].what;
        int32_t v = as.ring[as.r % AS_RING].v;
        RING_PUBLISH();
        as.r++;
        and_scan_input(what >= AS_KEY ? AS_KEY : what & 0xF0u, what & 15u, v);
    }
}
