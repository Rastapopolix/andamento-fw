/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The panel's shift registers (platform/andamento/and_scan.c) in the Seed's own core, on the PC: a model of 8 74HC165s
 * gives the bytes main.cpp's timer would shift in.   (run by tests/and_tests.sh)
 * Checks: the map holds every control once; every button, key and push arrives as itself, once down and once up; bounce;
 * encoders both ways, bouncing and fast; the order kept; chips left out, no panel, a data line stuck low; a full ring. */
#include "../platform/daisy/tessera_core.c"
#include <stdio.h>
void and_spi_cmd(uint8_t c) { (void)c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p; (void)n; }

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static uint8_t closed[AS_CHIPS][8];              /* the switches: chip, input A..H */
static uint32_t chips = AS_CHIPS;                /* how many are on the breadboard; the last one's SER is high */

/* the wires as the Seed sees them: LOAD, then 64 clocks, the first bit chip 1's H */
static void scan(void)
{
    uint8_t reg[AS_CHIPS + 1][8], raw[AS_CHIPS] = {0};
    uint32_t c, k, n;
    for (c = 0; c < chips; c++)
        for (k = 0; k < 8u; k++)
            reg[c][k] = !closed[c][k];
    for (n = 0; n < AS_BITS; n++) {
        raw[n / 8u] = (uint8_t)(raw[n / 8u] << 1 | (chips ? reg[0][7] : 1u));
        for (c = 0; c < chips; c++) {
            for (k = 7; k; k--)
                reg[c][k] = reg[c][k - 1u];
            reg[c][0] = c + 1u < chips ? reg[c + 1u][7] : 1u;
        }
    }
    tessera_core_scan(raw);
}
static void scans(uint32_t n) { while (n--) scan(); }
static uint8_t *sw(uint32_t what)
{
    uint32_t i;
    for (i = 0; i < AS_BITS; i++)
        if (AND_SCAN_MAP[i] == what)
            return &closed[i / 8u][i % 8u];
    CHECK(0, "0x%x is not in the map", what);
    return &closed[0][0];
}
static uint32_t ev(int32_t *v)                   /* the next event, or 0 */
{
    uint32_t w;
    if (as.r == as.w)
        return 0;
    w = as.ring[as.r % AS_RING].what, *v = as.ring[as.r % AS_RING].v;
    as.r++;
    return w;
}
static int32_t turns(uint32_t i)                 /* the detents waiting, all of encoder i's */
{
    int32_t v = 0, t = 0;
    uint32_t w;
    while ((w = ev(&v))) {
        CHECK(w == AS_ENC_A + i, "only encoder %u turned (0x%x)", i, w);
        t += v;
    }
    return t;
}
static void turn(uint32_t i, int32_t dir, uint32_t per, uint32_t bounce)   /* a detent, per scans a step */
{
    static const uint8_t CW[4][2] = {{1, 0}, {1, 1}, {0, 1}, {0, 0}};
    uint8_t *a = sw((dir > 0 ? AS_ENC_A : AS_ENC_B) + i), *b = sw((dir > 0 ? AS_ENC_B : AS_ENC_A) + i);
    uint32_t s, k;
    for (s = 0; s < 4u; s++) {
        uint8_t pa = *a, pb = *b;
        for (k = 0; k < bounce; k++) {
            *a = CW[s][0], *b = CW[s][1]; scan();
            *a = pa, *b = pb; scan();
        }
        *a = CW[s][0], *b = CW[s][1];
        scans(per);
    }
}

int main(void)
{
    uint32_t i, n, seen[128] = {0};
    int32_t v = 0;
    tessera_core_init();
    for (i = n = 0; i < AS_BITS; i++)
        if (AND_SCAN_MAP[i])
            seen[AND_SCAN_MAP[i]]++, n++;
    CHECK(n == 62u, "62 inputs (%u)", n);
    for (i = 0; i < AS_ENCS; i++)
        CHECK(seen[AS_ENC_A + i] == 1u && seen[AS_ENC_B + i] == 1u && seen[AS_PUSH + i] == 1u, "encoder %u once", i);
    for (i = 0; i < AB_COUNT; i++)
        CHECK(seen[AS_BUTTON + i] == 1u, "button %u once", i);
    for (i = 0; i < 16u; i++)
        CHECK(seen[AS_KEY + i] == 1u, "key %u once", i);

    scans(20);
    CHECK(!ev(&v), "nothing touched: nothing happens");
    for (i = 0; i < AS_BITS; i++) {              /* each switch: down once, up once, as itself */
        uint32_t w = AND_SCAN_MAP[i], got;
        if (w < AS_PUSH)
            continue;
        closed[i / 8u][i % 8u] = 1, scans(10);
        got = ev(&v);
        CHECK(got == w && v == 1 && !ev(&v), "chip %u input %c: down (0x%x)", i / 8u + 1u, (int)('A' + i % 8u), got);
        closed[i / 8u][i % 8u] = 0, scans(10);
        got = ev(&v);
        CHECK(got == w && v == 0 && !ev(&v), "chip %u input %c: up", i / 8u + 1u, (int)('A' + i % 8u));
    }
    {
        uint8_t *k = sw(AS_KEY);
        *k = 1, scan(), *k = 0, scans(10);
        CHECK(!ev(&v), "a spike of 1 ms is not a press");
        for (i = 0; i < 6u; i++)
            *k ^= 1, scan();
        *k = 1, scans(10);
        CHECK(ev(&v) && v == 1 && !ev(&v), "a bouncing press is one press");
        *k = 0, scans(10), (void)ev(&v);
    }
    for (i = 0; i < AS_ENCS; i++) {
        for (n = 0; n < 5u; n++) turn(i, 1, 3, 0);
        CHECK((v = turns(i)) == 5, "encoder %u: 5 clockwise (%d)", i, v);
        for (n = 0; n < 5u; n++) turn(i, -1, 3, 0);
        CHECK((v = turns(i)) == -5, "encoder %u: 5 back (%d)", i, v);
        for (n = 0; n < 5u; n++) turn(i, 1, 2, 3);
        CHECK((v = turns(i)) == 5, "encoder %u: 5 with bouncing contacts (%d)", i, v);
        for (n = 0; n < 20u; n++) turn(i, 1, 1, 0);
        CHECK((v = turns(i)) == 20, "encoder %u: 20 as fast as 1 ms a step (%d)", i, v);
    }
    *sw(AS_ENC_A) = 1, scans(5), *sw(AS_ENC_A) = 0, scans(5);
    CHECK(!turns(0), "nudged and let back: no detent");

    *sw(AS_BUTTON + AB_FUNC) = 1, scans(5), *sw(AS_KEY + 2) = 1, scans(5);
    *sw(AS_KEY + 2) = 0, scans(5), *sw(AS_BUTTON + AB_FUNC) = 0, scans(5);
    tessera_core_scan_poll();
    CHECK(song.sel == 2u, "FUNC + key 3, read late: track 3 (%u)", (unsigned)song.sel + 1u);

    chips = 1, scans(20);
    CHECK(!ev(&v), "one chip: the others rest");
    turn(0, 1, 3, 0);
    CHECK(turns(0) == 1, "one chip: its encoder turns");
    chips = 0, scans(20);
    CHECK(!ev(&v), "no panel: nothing happens");
    chips = AS_CHIPS, scans(20);
    {
        static const uint8_t LOW[AS_CHIPS];
        for (i = 0; i < 20u; i++)
            tessera_core_scan(LOW);
        CHECK(!ev(&v), "the data line stuck low: not 64 presses");
    }
    *sw(AS_KEY + 5) = 1, scans(5);               /* a key held while nobody reads and the ring fills */
    for (n = 0; n < 100u; n++) turn(1, 1, 1, 0);
    *sw(AS_KEY + 5) = 0, scans(5);
    for (n = 0, i = 0; ev(&v); n++)
        i += v == 0;
    CHECK(n == AS_RING && !i, "the ring filled (%u)", n);
    scans(5);
    CHECK(ev(&v) == AS_KEY + 5 && !v, "the key's release comes as soon as there is room");
    printf(nfail ? "and_scan: %u FAILED\n" : "and_scan: ok\n", nfail);
    return nfail != 0;
}
