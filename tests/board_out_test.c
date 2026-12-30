/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The board's outputs (platform/daisy/board_out.h), on the PC.   (run by tests/and_tests.sh)
 * Checks: the DAC8565's words (channel, store or update all, the reference command), CV to code at the nominal
 * scale (0 V, 1 V, 10 V, clamped below 0 and above the top) and with a calibration; CVCAL.TXT read (the bench's own
 * file, by-hand variations, lines that aren't right left alone); the 595's byte (each gate on its
 * own output, CLOCK OUT, the VCF's mode); the lights (G R B order, each key and button in its place, nothing lit when
 * nothing is, the power cap with everything white, the colours' ratio kept); the power-fail warning (held 3 ms,
 * once, re-armed after half a second high, never from a stuck data line or a short chain). */
#include "../platform/daisy/board_out.h"
#include <stdio.h>
#include <string.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static int pf_run(bo_pf_t *pf, uint32_t ms, int low)   /* ms scans with the line low or high; how many warnings */
{
    uint8_t raw[8];
    int n = 0;
    memset(raw, 0xFF, sizeof raw);
    if (low)
        raw[BO_PF_CHIP] &= (uint8_t)~(1u << BO_PF_BIT);
    while (ms--)
        n += bo_pf_scan(pf, raw, 8);
    return n;
}

int main(void)
{
    const bo_cal_t nom = BO_CAL_NOMINAL;
    bo_cal_t cal[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};
    int32_t mv[BO_CV_PAIRS] = {0, 1000, 5000, 10000};
    uint8_t w[12], grb[3 * BO_LIGHTS], keys[3 * BO_LIGHT_KEYS];
    uint32_t i, sum;

    /* ---- the DAC ---- */
    CHECK(bo_dac_word(0, 0x1234, 0) == 0x001234u, "channel A stored: %06x", bo_dac_word(0, 0x1234, 0));
    CHECK(bo_dac_word(1, 0xFFFF, 0) == 0x02FFFFu, "channel B stored: %06x", bo_dac_word(1, 0xFFFF, 0));
    CHECK(bo_dac_word(2, 0, 0) == 0x040000u, "channel C stored: %06x", bo_dac_word(2, 0, 0));
    CHECK(bo_dac_word(3, 1, 1) == 0x260001u, "channel D, all updated: %06x", bo_dac_word(3, 1, 1));
    CHECK(BO_DAC_REF_ON == 0x011000u, "the reference always on");
    CHECK(bo_cv_code(0, &nom) == 0u, "0 V: %u", bo_cv_code(0, &nom));
    CHECK(bo_cv_code(1000, &nom) == 6301u || bo_cv_code(1000, &nom) == 6302u, "1 V: %u", bo_cv_code(1000, &nom));
    CHECK(bo_cv_code(10000, &nom) == 63014u, "10 V: %u", bo_cv_code(10000, &nom));
    CHECK(bo_cv_code(BO_DAC_FULL_MV, &nom) == 65535u, "the top");
    CHECK(bo_cv_code(-500, &nom) == 0u, "below 0 V: clamped");
    CHECK(bo_cv_code(20000, &nom) == 65535u, "above the top: clamped");
    for (i = 1; i < 120; i++) {                  /* an octave is the same number of codes all the way up */
        uint32_t a = bo_cv_code((int32_t)(i * 1000 / 12), &nom), b = bo_cv_code((int32_t)((i - 1) * 1000 / 12), &nom);
        CHECK(a > b, "semitone %u rises", i);
    }
    cal[2].zero = 40.0f, cal[2].per_v = 6250.0f;
    CHECK(bo_cv_code(2000, &cal[2]) == 12540u, "calibrated: %u", bo_cv_code(2000, &cal[2]));
    bo_dac_frame(mv, cal, w);
    CHECK(w[0] == 0x00 && w[1] == 0 && w[2] == 0, "frame: A at 0 V");
    CHECK(w[3] == 0x02, "frame: B's control byte %02x", w[3]);
    CHECK(w[6] == 0x04 && (w[7] << 8 | w[8]) == (int)bo_cv_code(5000, &cal[2]), "frame: C calibrated");
    CHECK(w[9] == 0x26 && (w[10] << 8 | w[11]) == 63014, "frame: D last, updating all four");

    /* ---- CVCAL.TXT (the bench test's w) ---- */
    {
        static const char bench[] = "CV1 -0.412 6337.905\nCV2 12.000 6290.500\n"
                                    "CV3 0.000 6301.442 (nominal: not measured)\nCV4 -3.250 6310.125\n";
        static const char odd[] = "# by hand\r\n  cv2\t5.5   6400.25 \r\nCV1 0 9000\nCV3 1 2 3\nCV4 4\nCV9 0 6300\nCV1x 0 6300";
        bo_cal_t c[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};
        uint32_t got = bo_cal_parse(bench, (uint32_t)strlen(bench), c);
        CHECK(got == 0xBu, "the bench's file: CV 1, 2, 4 taken, CV 3 (nominal) left: %x", got);
        CHECK(c[0].zero > -0.4121f && c[0].zero < -0.4119f && c[0].per_v > 6337.90f && c[0].per_v < 6337.91f,
              "CV 1's numbers: %f %f", c[0].zero, c[0].per_v);
        CHECK(c[1].zero == 12.0f && c[1].per_v == 6290.5f, "CV 2's numbers");
        CHECK(c[2].zero == nom.zero && c[2].per_v == nom.per_v, "CV 3 still nominal");
        CHECK(c[3].zero == -3.25f && c[3].per_v == 6310.125f, "CV 4's numbers");
        CHECK(bo_cv_code(1000, &c[0]) == 6337u,
              "CV 1 at 1 V by its numbers: %u", bo_cv_code(1000, &c[0]));
        got = bo_cal_parse(odd, (uint32_t)strlen(odd), c);
        CHECK(got == 0x2u, "Windows line ends, lower case, tabs: CV 2 only: %x", got);
        CHECK(c[1].zero == 5.5f && c[1].per_v == 6400.25f, "CV 2 by hand");
        CHECK(c[0].per_v > 6337.0f && c[0].per_v < 6338.0f, "9000 codes a volt: off the scale, CV 1 kept");
        CHECK(c[2].per_v == nom.per_v && c[3].zero == -3.25f, "a third number, a missing one: kept");
        CHECK(bo_cal_parse("", 0, c) == 0u && bo_cal_parse("CV1 -9999 6300\n", 15, c) == 0u, "empty; 0 V far off");
        CHECK(bo_cal_parse("CV1 -0.5 6300", 13, c) == 1u, "no line end at the end");
    }

    /* ---- the gates ---- */
    {
        uint32_t g[4] = {0, 0, 0, 0};
        CHECK(bo_gate_byte(g, 0, 0) == 0, "all low");
        for (i = 0; i < 4; i++) {
            memset(g, 0, sizeof g);
            g[i] = 7;
            CHECK(bo_gate_byte(g, 0, 0) == 1u << i, "gate %u alone: %02x", i + 1, bo_gate_byte(g, 0, 0));
        }
        memset(g, 0, sizeof g);
        CHECK(bo_gate_byte(g, 1, 0) == 0x10, "CLOCK OUT on QE");
        CHECK(bo_gate_byte(g, 0, 5) == 0xA0, "VCF mode on QF..QH");
        CHECK(bo_gate_byte(g, 0, 15) == 0xE0, "VCF mode: 3 bits");
    }

    /* ---- the lights ---- */
    memset(keys, 0, sizeof keys);
    bo_lights(keys, 0, 255, grb);
    for (sum = 0, i = 0; i < sizeof grb; i++)
        sum += grb[i];
    CHECK(sum == 0, "nothing lit: dark");
    bo_lights(0, 0, 255, grb);
    for (sum = 0, i = 0; i < sizeof grb; i++)
        sum += grb[i];
    CHECK(sum == 0, "no keys given: dark");
    keys[3 * 5] = 255, keys[3 * 5 + 1] = 0, keys[3 * 5 + 2] = 0;   /* key 6 red */
    keys[3 * 15 + 2] = 255;                                         /* key 16 blue */
    keys[3 * 0 + 1] = 1;                                            /* key 1, the faintest green */
    bo_lights(keys, 1u << 4 | 1u << 14, 255, grb);                  /* PIECE, PLAY */
    CHECK(grb[3 * 5 + 1] == 255 && grb[3 * 5] == 0 && grb[3 * 5 + 2] == 0, "key 6 red, in G R B");
    CHECK(grb[3 * 15 + 2] == 255 && grb[3 * 15] == 0, "key 16 blue");
    CHECK(grb[0] == 1, "a 1 stays lit: %u", grb[0]);
    CHECK(grb[3 * (16 + 4) + 1] == 255 && grb[3 * (16 + 4)] > 100, "PIECE amber");
    CHECK(grb[3 * (16 + 3) + 1] == 0, "FX dark");
    CHECK(grb[3 * 23] > 150 && grb[3 * 23 + 1] < 60, "PLAY green");
    CHECK(grb[3 * 22 + 1] == 0 && grb[3 * 24] == 0, "REC and STOP dark");
    bo_lights(keys, 1u << 6 | 1u << 9, 255, grb);                    /* FUNC, UP: no lights of their own */
    for (sum = 0, i = 3 * 16; i < sizeof grb; i++)
        sum += grb[i];
    CHECK(sum == 0, "FUNC and the arrows light nothing");
    bo_lights(keys, 0, 128, grb);
    CHECK(grb[3 * 5 + 1] == 128, "level: half %u", grb[3 * 5 + 1]);
    memset(keys, 255, sizeof keys);              /* everything white */
    bo_lights(keys, 0xFFFFu, 255, grb);
    for (sum = 0, i = 0; i < sizeof grb; i++)
        sum += grb[i];
    CHECK(sum * BO_LIGHT_CH_MA / 255u <= BO_LIGHT_MA, "all white: %u mA, under %u", sum * BO_LIGHT_CH_MA / 255u,
          BO_LIGHT_MA);
    CHECK(sum * BO_LIGHT_CH_MA / 255u > BO_LIGHT_MA * 9u / 10u, "all white: the cap, not darker");
    CHECK(grb[0] == grb[1] && grb[1] == grb[2] && grb[0] > 0, "all white: still white");

    /* ---- power-fail ---- */
    {
        bo_pf_t pf = {0, 0, 0};
        uint8_t stuck[8] = {0}, shortc[6];
        CHECK(pf_run(&pf, 1000, 0) == 0, "high: no warning");
        CHECK(pf_run(&pf, 2, 1) == 0, "low for 2 ms: not yet");
        CHECK(pf_run(&pf, 1, 1) == 1, "low for 3 ms: the warning");
        CHECK(pf_run(&pf, 1000, 1) == 0, "low on: once");
        CHECK(pf_run(&pf, 100, 0) == 0 && pf_run(&pf, 5, 1) == 0, "a blip back: still once");
        CHECK(pf_run(&pf, 600, 0) == 0 && pf_run(&pf, 5, 1) == 1, "high half a second: armed again");
        memset(&pf, 0, sizeof pf);
        for (i = 0; i < 10; i++)
            CHECK(!bo_pf_scan(&pf, stuck, 8), "the data line stuck low: no warning");
        memset(shortc, 0, sizeof shortc);
        shortc[0] = 1;
        for (i = 0; i < 10; i++)
            CHECK(!bo_pf_scan(&pf, shortc, 6), "a chain shorter than chip 7: no warning");
        CHECK(pf_run(&pf, 1, 1) == 0 && pf_run(&pf, 2, 1) == 1, "a warning at power-on too");
    }

    printf("board_out: %s (%u failed)\n", nfail ? "FAILED" : "ok", nfail);
    return nfail != 0;
}
