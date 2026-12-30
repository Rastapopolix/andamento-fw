/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The bench test's parts that are only arithmetic and words (bench.cpp has the board): what each of the panel's 64
 * inputs is called, an encoder's detents, the two-point calibration of a CV output, a level in dBFS, a typed command,
 * a MIDI message in words. No hardware, so tests/bench_test.c checks it on the PC, and checks the names against the
 * firmware's own map (platform/andamento/and_scan.c AND_SCAN_MAP). C and C++ both. */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "board_out.h"

/* ------------------------------------------------------------- the panel --- */
/* the 64 inputs in the order they come in: chip 1 first (the chip whose QH reaches the Seed), each chip's A..H (pins
 * 11 12 13 14 3 4 5 6). ENC 1..8 the grid over the dial screen. Chip 7's G is the main board's power-fail line */
#define BENCH_SCAN_BITS 64u
#define BENCH_ENC(n) n " A", n " B", n " PUSH"
static const char *const BENCH_SCAN_NAME[BENCH_SCAN_BITS] = {
    /* 1 */ BENCH_ENC("ENC 1"), BENCH_ENC("ENC 2"), "FUNC", "PLAY",
    /* 2 */ "GEN", "SOUND", "MOD", "FX", "PIECE", "MIX", "NO", "YES",
    /* 3 */ "KEY 1", "KEY 2", "KEY 3", "KEY 4", "KEY 5", "KEY 6", "KEY 7", "KEY 8",
    /* 4 */ BENCH_ENC("DATA"), BENCH_ENC("ENERGY"), "LEFT", "RIGHT",
    /* 5 */ BENCH_ENC("ENC 3"), BENCH_ENC("ENC 4"), "UP", "DOWN",
    /* 6 */ BENCH_ENC("ENC 5"), BENCH_ENC("ENC 6"), "REC", "STOP",
    /* 7 */ BENCH_ENC("ENC 7"), BENCH_ENC("ENC 8"), "POWER-FAIL", "SPARE",
    /* 8 */ "KEY 9", "KEY 10", "KEY 11", "KEY 12", "KEY 13", "KEY 14", "KEY 15", "KEY 16",
};
#define BENCH_ENCS 10u
/* where each encoder's A is (its B and PUSH follow), in the names' order: ENC 1..8, ENERGY, DATA */
static const uint8_t BENCH_ENC_AT[BENCH_ENCS] = {0, 3, 32, 35, 40, 43, 48, 51, 27, 24};
static const char *const BENCH_ENC_NAME[BENCH_ENCS] = {
    "ENC 1", "ENC 2", "ENC 3", "ENC 4", "ENC 5", "ENC 6", "ENC 7", "ENC 8", "ENERGY", "DATA"};

/* input i of a scan (raw as panel_read gives it: chip 1 first, H its top bit): 1 closed (pressed), 0 open */
static inline uint32_t bench_closed(const uint8_t *raw, uint32_t i) { return !(raw[i / 8u] >> (i % 8u) & 1u); }

/* "chip 3 B" for input i: where to look on the breadboard */
static inline void bench_where(uint32_t i, char *s, uint32_t n)
{
    snprintf(s, n, "chip %u %c", (unsigned)(i / 8u + 1u), (char)('A' + i % 8u));
}

/* An encoder, as the firmware reads one (and_scan.c): the decoder follows A and B through their four steps, so a bounce
 * goes one step on and one back, and a detent counts when both contacts are open again after at least half the way. An
 * encoder that rests with a contact closed (another kind of EC11) never comes to rest that way: bench.cpp says so */
typedef struct {
    uint8_t ab;                                  /* A | B << 1, 1 = closed */
    int8_t step;                                 /* quarter steps since the rest */
    int32_t total;                               /* detents since the start, + clockwise */
    uint32_t bad;                                /* jumps of two steps at once (A and B changed together) */
} bench_enc_t;

static inline int bench_enc_feed(bench_enc_t *e, uint32_t a, uint32_t b)   /* the detent this scan made: -1, 0, 1 */
{
    static const int8_t STEP[16] = {0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0};   /* [was << 2 | now] */
    uint32_t ab = (a ? 1u : 0u) | (b ? 2u : 0u), d = 0;
    if ((e->ab ^ ab) == 3u)
        e->bad++;
    e->step = (int8_t)(e->step + STEP[e->ab << 2 | ab]);
    e->ab = (uint8_t)ab;
    if (ab)
        return 0;
    if (e->step >= 2)
        d = 1;
    else if (e->step <= -2)
        d = (uint32_t)-1;
    e->step = 0;
    e->total += (int32_t)d;
    return (int)(int32_t)d;
}

/* -------------------------------------------------------------- CV out --- */
/* Two points: the codes sent (c1, c2) and the volts the meter read there, in microvolts (u1, u2). The calibration the
 * firmware's bo_cv_code uses: per_v codes a volt, zero the code at 0 V. 0 if the readings can't be right (the same, the
 * wrong way round, or more than 10 % off the circuit's nominal scale: a wiring fault, not a calibration) */
#define BENCH_CAL_LO_MV 1000                     /* the two points: 1 V and 9 V, clear of the op-amp's rails */
#define BENCH_CAL_HI_MV 9000

static inline int bench_cal_fit(uint32_t c1, int32_t u1, uint32_t c2, int32_t u2, bo_cal_t *cal)
{
    bo_cal_t k;
    if (u2 <= u1 || c2 <= c1)
        return 0;
    k.per_v = (float)(c2 - c1) * 1e6f / (float)(u2 - u1);
    k.zero = (float)c1 - (float)u1 * 1e-6f * k.per_v;
    if (!bo_cal_sane(&k))                        /* (the same test the firmware puts CVCAL.TXT's lines to) */
        return 0;
    *cal = k;
    return 1;
}

/* --------------------------------------------------------------- words --- */
/* v in millionths as "1.000123" with d decimals (0..6), rounded, sign kept */
static inline const char *bench_fixed(int64_t v, uint32_t d, char *s, uint32_t n)
{
    static const int64_t P[7] = {1000000, 100000, 10000, 1000, 100, 10, 1};
    int64_t u = v < 0 ? -v : v, q;
    d = d > 6u ? 6u : d;
    q = (u + P[d] / 2) / P[d];                   /* in units of the last decimal */
    if (d == 0u)
        snprintf(s, n, "%s%ld", v < 0 && q ? "-" : "", (long)q);
    else {
        long whole = (long)(q / (1000000 / P[d])), frac = (long)(q % (1000000 / P[d]));
        snprintf(s, n, "%s%ld.%0*ld", v < 0 && q ? "-" : "", whole, (int)d, frac);
    }
    return s;
}

/* CVCAL.TXT's line for output i (0..3): "CV1 -0.412 6337.905", what the firmware reads at power-on (board_out.h,
 * bo_cal_parse). An output not measured is marked so, and the firmware leaves it nominal. The line's length */
static inline int bench_cal_line(uint32_t i, const bo_cal_t *k, int measured, char *s, uint32_t n)
{
    char z[24], p[24];
    bench_fixed((int64_t)(k->zero * 1e6f), 3, z, sizeof z);
    bench_fixed((int64_t)(k->per_v * 1000.0f) * 1000, 3, p, sizeof p);
    return snprintf(s, n, "CV%lu %s %s%s\n", (unsigned long)(i + 1u), z, p, measured ? "" : " (nominal: not measured)");
}

/* a peak 0..1 (and over) as tenths of a dB below full scale: -120.0 for silence */
static inline int32_t bench_db10(float peak)
{
    if (peak < 1e-6f)
        return -1200;
    return (int32_t)lroundf(200.0f * log10f(peak));
}

/* A typed line: a letter, then up to 3 numbers, each kept in millionths ("k 1" is 1000000, "r 1.0021" is 1002100).
 * Returns the letter (lower case), 0 for an empty line, '?' for one that can't be read */
#define BENCH_ARGS 3u
static inline int bench_parse(const char *s, int64_t arg[BENCH_ARGS], uint32_t *nargs)
{
    int c;
    *nargs = 0;
    while (*s == ' ')
        s++;
    if (!*s)
        return 0;
    c = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s;
    if (c < 'a' || c > 'z')
        return '?';
    s++;
    for (;;) {
        int64_t whole = 0, frac = 0, scale = 1000000;
        int neg = 0, digits = 0;
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            return c;
        if (*nargs == BENCH_ARGS)
            return '?';
        if (*s == '-' || *s == '+')
            neg = *s++ == '-';
        for (; *s >= '0' && *s <= '9'; s++, digits++)
            whole = whole * 10 + (*s - '0');
        if (*s == '.')
            for (s++; *s >= '0' && *s <= '9'; s++, digits++)
                if (scale > 1)
                    scale /= 10, frac += (*s - '0') * scale;
        if (!digits || (*s && *s != ' ' && *s != ','))
            return '?';
        if (whole > 100000)
            return '?';
        arg[(*nargs)++] = (neg ? -1 : 1) * (whole * 1000000 + frac);
    }
}

/* MIDI in words, a byte at a time (running status kept). Fills s and returns 1 when a message is complete */
typedef struct {
    uint8_t status, n, need, d[2];
} bench_midi_t;

static inline int bench_midi_byte(bench_midi_t *m, uint8_t b, char *s, uint32_t n)
{
    static const char *const NOTE[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    uint32_t ch, hi;
    if (b >= 0xF8) {                             /* real time: inside anything */
        const char *w = b == 0xF8 ? "CLOCK" : b == 0xFA ? "START" : b == 0xFB ? "CONTINUE" : b == 0xFC ? "STOP"
                      : b == 0xFE ? "ACTIVE SENSING" : b == 0xFF ? "RESET" : "REAL TIME";
        snprintf(s, n, "%s", w);
        return 1;
    }
    if (b & 0x80) {
        m->status = b, m->n = 0;
        hi = b & 0xF0u;
        m->need = hi == 0xC0 || hi == 0xD0 ? 1 : hi < 0xF0 ? 2 : b == 0xF2 ? 2 : b == 0xF1 || b == 0xF3 ? 1 : 0;
        if (b >= 0xF0) {                         /* SysEx and the rest: named, not followed */
            if (b == 0xF0 || b == 0xF7 || m->need == 0) {
                snprintf(s, n, "%s %02X", b == 0xF0 ? "SYSEX START" : b == 0xF7 ? "SYSEX END" : "SYSTEM", b);
                if (b != 0xF0)
                    m->status = 0;
                return 1;
            }
        }
        return 0;
    }
    if (!m->status || m->status == 0xF0)
        return 0;                                /* data with no status, or inside SysEx */
    m->d[m->n++] = b;
    if (m->n < m->need)
        return 0;
    m->n = 0;
    ch = (m->status & 15u) + 1u;
    hi = m->status & 0xF0u;
    if (hi == 0x80 || hi == 0x90)
        snprintf(s, n, "NOTE %s ch %u %s%d (%u) vel %u", hi == 0x90 && m->d[1] ? "ON " : "OFF", (unsigned)ch,
                 NOTE[m->d[0] % 12u], m->d[0] / 12 - 1, (unsigned)m->d[0], (unsigned)m->d[1]);
    else if (hi == 0xB0)
        snprintf(s, n, "CC ch %u #%u = %u", (unsigned)ch, (unsigned)m->d[0], (unsigned)m->d[1]);
    else if (hi == 0xC0)
        snprintf(s, n, "PROGRAM ch %u %u", (unsigned)ch, (unsigned)m->d[0]);
    else if (hi == 0xE0)
        snprintf(s, n, "BEND ch %u %d", (unsigned)ch, (int)(m->d[0] | m->d[1] << 7) - 8192);
    else
        snprintf(s, n, "%02X %02X %02X", m->status, m->d[0], m->need > 1 ? m->d[1] : 0);
    if (m->status >= 0xF0)
        m->status = 0;                           /* (system common has no running status) */
    return 1;
}

/* ------------------------------------------------------------- lights --- */
/* the chain's order (board_out.h): keys 1..16, then the buttons that are lit */
static const char *const BENCH_LIGHT_NAME[BO_LIGHTS] = {
    "KEY 1", "KEY 2", "KEY 3", "KEY 4", "KEY 5", "KEY 6", "KEY 7", "KEY 8",
    "KEY 9", "KEY 10", "KEY 11", "KEY 12", "KEY 13", "KEY 14", "KEY 15", "KEY 16",
    "GEN", "SOUND", "MOD", "FX", "PIECE", "MIX", "REC", "PLAY", "STOP"};
