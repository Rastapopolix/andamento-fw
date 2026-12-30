/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The bench test's arithmetic and words (platform/bench/bench.h), on the PC.   (run by tests/and_tests.sh)
 * Checks: every one of the 64 inputs has the name of what the firmware's map puts there (and_scan.c AND_SCAN_MAP), and
 * each encoder's A where the map has it; the lights' names in the chain's order (board_out.h); an encoder's detents
 * both ways, a bounce, A and B jumping together; the two-point calibration (exact, offset, refused when it can't be
 * right) and the firmware's code from it; numbers as text; typed commands; MIDI in words; dBFS. */
#include "../platform/daisy/tessera_core.c"
#include "../platform/bench/bench.h"
#include <stdio.h>
void and_spi_cmd(uint8_t c) { (void)c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p; (void)n; }

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static const char *const AB_NAME[AB_COUNT] = {"GEN", "SOUND", "MOD", "FX", "PIECE", "MIX", "FUNC", "NO", "YES", "UP",
                                              "DOWN", "LEFT", "RIGHT", "REC", "PLAY", "STOP"};

static void enc_name(uint32_t e, char *s, uint32_t n)   /* and_scan.c's encoder numbers: 0..7 the grid, 8 ENERGY, 9 DATA */
{
    if (e < 8u)
        snprintf(s, n, "ENC %u", (unsigned)(e + 1u));
    else
        snprintf(s, n, "%s", e == 8u ? "ENERGY" : "DATA");
}

static int turn(bench_enc_t *e, const uint8_t *seq, uint32_t n)   /* the detents a run of A|B<<1 states makes */
{
    int d = 0;
    for (uint32_t i = 0; i < n; i++)
        d += bench_enc_feed(e, seq[i] & 1u, seq[i] >> 1 & 1u);
    return d;
}

int main(void)
{
    char want[32], s[64];
    uint32_t i;

    /* the names against the firmware's map */
    for (i = 0; i < BENCH_SCAN_BITS; i++) {
        uint32_t what = AND_SCAN_MAP[i], k = what & 15u;
        if (what == AS_NONE)
            snprintf(want, sizeof want, "%s", i == BO_PF_CHIP * 8u + BO_PF_BIT ? "POWER-FAIL" : "SPARE");
        else if (what >= AS_KEY)
            snprintf(want, sizeof want, "KEY %u", (unsigned)(what - AS_KEY + 1u));
        else if (what >= AS_BUTTON)
            snprintf(want, sizeof want, "%s", AB_NAME[what - AS_BUTTON]);
        else {
            char e[16];
            enc_name(k, e, sizeof e);
            snprintf(want, sizeof want, "%s %s", e, what < AS_ENC_B ? "A" : what < AS_PUSH ? "B" : "PUSH");
            if (what < AS_ENC_B) {
                CHECK(BENCH_ENC_AT[k] == i, "encoder %u's A at %u, the map has it at %u", (unsigned)k,
                      (unsigned)BENCH_ENC_AT[k], (unsigned)i);
                CHECK(!strcmp(BENCH_ENC_NAME[k], e), "encoder %u is %s, not %s", (unsigned)k, e, BENCH_ENC_NAME[k]);
            }
        }
        CHECK(!strcmp(BENCH_SCAN_NAME[i], want), "input %u (chip %u %c) is %s, the bench says %s", (unsigned)i,
              (unsigned)(i / 8u + 1u), 'A' + (int)(i % 8u), want, BENCH_SCAN_NAME[i]);
    }
    bench_where(19, s, sizeof s);
    CHECK(!strcmp(s, "chip 3 D"), "input 19 is chip 3 D, not %s", s);
    for (i = 0; i < BO_LIGHTS - BO_LIGHT_KEYS; i++)
        CHECK(!strcmp(BENCH_LIGHT_NAME[BO_LIGHT_KEYS + i], AB_NAME[BO_LIGHT_BTN[i]]), "light %u is %s",
              (unsigned)(BO_LIGHT_KEYS + i + 1u), AB_NAME[BO_LIGHT_BTN[i]]);
    {
        uint8_t raw[8];
        memset(raw, 0xFF, sizeof raw);
        raw[2] &= (uint8_t)~(1u << 3);           /* chip 3 D pressed */
        CHECK(bench_closed(raw, 19) && !bench_closed(raw, 18) && !bench_closed(raw, 20), "bench_closed: chip 3 D");
    }

    /* the encoders, as and_scan.c decodes them */
    {
        static const uint8_t CW[] = {1, 3, 2, 0}, CCW[] = {2, 3, 1, 0}, BOUNCE[] = {1, 0, 1, 3, 2, 3, 2, 0},
                             HALF[] = {1, 0}, JUMP[] = {3, 0};
        bench_enc_t e;
        memset(&e, 0, sizeof e);
        CHECK(turn(&e, CW, 4) == 1 && turn(&e, CW, 4) == 1 && e.total == 2, "two detents one way");
        CHECK(turn(&e, CCW, 4) == -1 && e.total == 1, "one back");
        CHECK(turn(&e, BOUNCE, 8) == 1 && e.total == 2 && !e.bad, "a bounce on the way: one detent");
        CHECK(turn(&e, HALF, 2) == 0 && e.total == 2, "a touch and back: nothing");
        CHECK(turn(&e, JUMP, 2) == 0 && e.bad == 2, "A and B together: counted as bad, no detent");
    }

    /* the calibration */
    {
        const bo_cal_t nom = BO_CAL_NOMINAL;
        bo_cal_t k;
        uint32_t c1 = bo_cv_code(1000, &nom), c2 = bo_cv_code(9000, &nom);
        CHECK(bench_cal_fit(c1, 1000000, c2, 9000000, &k) && fabsf(k.per_v - nom.per_v) < 0.2f && fabsf(k.zero) < 0.7f,
              "the nominal circuit measured as nominal: %f %f", k.per_v, k.zero);
        /* a stage 1 % high with a 5 mV offset: the readings that circuit gives, then each volt where it belongs (from
         * 1 V: with the offset up, 0 V is below code 0 and stays at 5 mV) */
        {
#define OUT_UV(c) (int32_t)lroundf(1e6f * (5e-3f + 1.01f * (float)(c) / nom.per_v))
            CHECK(bench_cal_fit(c1, OUT_UV(c1), c2, OUT_UV(c2), &k), "1 %% high and 5 mV up: accepted");
            for (int32_t mv = 1000; mv <= 10000; mv += 1000) {
                float v = (float)OUT_UV(bo_cv_code(mv, &k)) * 1e-6f;
                CHECK(fabsf(v - (float)mv * 1e-3f) < 0.0003f, "%d mV comes out at %f V", (int)mv, v);
            }
        }
        CHECK(!bench_cal_fit(c1, 9000000, c2, 1000000, &k), "the readings the wrong way round: refused");
        CHECK(!bench_cal_fit(c1, 1000000, c2, 1000000, &k), "the same reading twice: refused");
        CHECK(!bench_cal_fit(c1, 2000000, c2, 18000000, &k), "twice the scale (a resistor wrong): refused");
        CHECK(!bench_cal_fit(c1, 1600000, c2, 9600000, &k), "0.6 V off at the bottom: refused");
        /* what w writes, the firmware reads back (board_out.h): the same numbers to the third decimal */
        {
            char file[256];
            int len = 0;
            bo_cal_t m[BO_CV_PAIRS] = {{-0.412f, 6337.905f}, {12.0f, 6290.5f}, BO_CAL_NOMINAL, {-3.25f, 6310.125f}},
                     r[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};
            for (uint32_t i = 0; i < BO_CV_PAIRS; i++)
                len += bench_cal_line(i, &m[i], i != 2u, file + len, (uint32_t)(sizeof file - (uint32_t)len));
            CHECK(!strncmp(file, "CV1 -0.412 6337.905\nCV2 12.000 6290.500\nCV3 0.000 ", 47), "CVCAL.TXT: %s", file);
            CHECK(bo_cal_parse(file, (uint32_t)len, r) == 0xBu, "read back: CV 1, 2, 4 (3 not measured)");
            for (uint32_t i = 0; i < BO_CV_PAIRS; i++)
                CHECK(fabsf(r[i].zero - m[i].zero) < 0.001f && fabsf(r[i].per_v - m[i].per_v) < 0.002f,
                      "CV %u read back: %f %f", i + 1u, r[i].zero, r[i].per_v);
        }
    }

    /* numbers as text, a level in dB */
    CHECK(!strcmp(bench_fixed(1000123, 4, s, sizeof s), "1.0001"), "1.0001: %s", s);
    CHECK(!strcmp(bench_fixed(-123456, 3, s, sizeof s), "-0.123"), "-0.123: %s", s);
    CHECK(!strcmp(bench_fixed(-400, 3, s, sizeof s), "0.000"), "no minus on a zero: %s", s);
    CHECK(!strcmp(bench_fixed(6301471000LL, 2, s, sizeof s), "6301.47"), "6301.47: %s", s);
    CHECK(!strcmp(bench_fixed(9999999, 0, s, sizeof s), "10"), "10: %s", s);
    CHECK(bench_db10(1.0f) == 0 && bench_db10(0.2512f) == -120 && bench_db10(0.5f) == -60 && bench_db10(0.0f) == -1200,
          "dB: %d %d %d", (int)bench_db10(1.0f), (int)bench_db10(0.2512f), (int)bench_db10(0.5f));

    /* typed commands */
    {
        int64_t a[BENCH_ARGS];
        uint32_t n;
        CHECK(bench_parse("", a, &n) == 0 && bench_parse("   ", a, &n) == 0, "an empty line");
        CHECK(bench_parse("h", a, &n) == 'h' && n == 0, "h");
        CHECK(bench_parse("C 2 5.5", a, &n) == 'c' && n == 2 && a[0] == 2000000 && a[1] == 5500000, "C 2 5.5");
        CHECK(bench_parse("r 1.0012", a, &n) == 'r' && n == 1 && a[0] == 1001200, "r 1.0012");
        CHECK(bench_parse("r -0.25", a, &n) == 'r' && a[0] == -250000, "r -0.25");
        CHECK(bench_parse("r .5", a, &n) == 'r' && a[0] == 500000, "r .5");
        CHECK(bench_parse("r 1.23456789", a, &n) == 'r' && a[0] == 1234567, "more decimals than kept");
        CHECK(bench_parse("c 1,2", a, &n) == 'c' && n == 2, "a comma between");
        CHECK(bench_parse("c 1x", a, &n) == '?' && bench_parse("c -", a, &n) == '?' && bench_parse("1", a, &n) == '?',
              "nonsense refused");
        CHECK(bench_parse("c 1 2 3 4", a, &n) == '?', "too many numbers");
    }

    /* MIDI in words */
    {
        static const uint8_t IN[] = {0x90, 60, 100, 62, 0, 0xF8, 0xB1, 7, 127, 0xE0, 0, 64, 0xF0, 1, 2, 0xF7, 0x80, 61, 0};
        static const char *const WANT[] = {"NOTE ON  ch 1 C4 (60) vel 100", "NOTE OFF ch 1 D4 (62) vel 0", "CLOCK",
                                           "CC ch 2 #7 = 127", "BEND ch 1 0", "SYSEX START F0", "SYSEX END F7",
                                           "NOTE OFF ch 1 C#4 (61) vel 0"};
        bench_midi_t m;
        uint32_t got = 0;
        memset(&m, 0, sizeof m);
        for (i = 0; i < sizeof IN; i++)
            if (bench_midi_byte(&m, IN[i], s, sizeof s)) {
                CHECK(got < 8u && !strcmp(s, WANT[got]), "MIDI %u: %s, not %s", (unsigned)got, got < 8u ? WANT[got] : "", s);
                got++;
            }
        CHECK(got == 8u, "8 messages, not %u", (unsigned)got);
    }

    if (nfail) {
        printf("bench: %u FAILED\n", (unsigned)nfail);
        return 1;
    }
    printf("bench: the 64 names against the map, the lights, encoders, calibration, numbers, commands, MIDI: all ok\n");
    return 0;
}
