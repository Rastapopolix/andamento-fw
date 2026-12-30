/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's board outputs, the parts that are only arithmetic: what main.cpp sends to the CV DAC (DAC8565), the gates'
 * shift register (74HCT595) and the chain of lights (SK6812MINI-E), and how it hears the power-fail warning. The pins
 * and the circuits: the andamento repo, hardware/README.md (rev A, 2026-12-30). main.cpp does the talking to the chip;
 * this header has no hardware in it, so tests/board_out_test.c checks it on the PC. C and C++ both (main.cpp is C++).
 *
 *   CV 1..4      the DAC8565's channels A..D, 0..2.5 V from its own reference, then x 4.16 (1 + 31.6k / 10k): 0 V at
 *                code 0, 10.4 V at the top. A word is 24 bits: 0 0 LD1 LD0 0 SEL1 SEL0 PD0, then 16 bits of code.
 *                Channels A, B, C are stored, D's word updates all four at once (LD 10), so a chord's notes move
 *                together. Each output's calibration is two numbers, its code at 0 V and its codes a volt, measured
 *                by the bench test and read from the card's CVCAL.TXT at power-on (bo_cal_parse).
 *   gates        one byte into the 74HCT595 (MSB first, so bit 7 lands on QH): bit 0 = QA = gate 1 .. bit 3 = gate 4,
 *                bit 4 CLOCK OUT, bits 5..7 the VCF board's mode (QF QG QH)
 *   lights       25 in a chain, each 24 bits G R B, MSB first: keys 1..16 (1..8 the bottom row, as the core numbers
 *                them), then GEN SOUND MOD FX PIECE MIX, then REC PLAY STOP. The keys' colours are the core's; the
 *                buttons' are the browser page's (amber, REC red, PLAY green, STOP white). Squared (LEDs are linear,
 *                the eye isn't), scaled by a level, then the whole frame capped so the chain draws under BO_LIGHT_MA
 *   power-fail   PFAIL_N on the panel's chip 7, input G: low = the 5 V is going. It counts once it has held low for
 *                BO_PF_HOLD scans (1 ms each), and again only after it has been high for BO_PF_REARM scans */
#pragma once
#include <stdint.h>

/* ---------------------------------------------------------------- CV --- */
#define BO_CV_PAIRS 4u
#define BO_DAC_REF_ON 0x011000u                  /* the internal reference always on (TI's datasheet: 011000h) */
#define BO_DAC_FULL_MV 10400                     /* 2.5 V x 4.16 at code 65535 */

typedef struct {
    float zero;                                  /* the code at 0 V */
    float per_v;                                 /* codes a volt */
} bo_cal_t;

#define BO_CAL_NOMINAL {0.0f, 65535.0f * 1000.0f / (float)BO_DAC_FULL_MV}   /* about 6301 a volt */

/* a calibration the circuit could have: within 10 % of the nominal scale, its 0 V within 10 % of a volt of code 0
 * (anything further off is a wrong reading or a fault on the board, not a part's tolerance) */
static inline int bo_cal_sane(const bo_cal_t *cal)
{
    const bo_cal_t nom = BO_CAL_NOMINAL;
    return cal->per_v >= nom.per_v * 0.9f && cal->per_v <= nom.per_v * 1.1f && cal->zero >= -0.1f * nom.per_v &&
           cal->zero <= 0.1f * nom.per_v;
}

/* a number as "-0.412" or "6337.905" at t[*i], in millionths; 0 if there's none there (*i moved past it if there is) */
static inline int bo_cal_number(const char *t, uint32_t n, uint32_t *i, int64_t *micro)
{
    int64_t v = 0, scale = 1000000;
    uint32_t k = *i, digits = 0;
    int neg = 0, point = 0;
    if (k < n && (t[k] == '-' || t[k] == '+'))
        neg = t[k++] == '-';
    for (; k < n; k++) {
        if (t[k] == '.' && !point)
            point = 1;
        else if (t[k] >= '0' && t[k] <= '9') {
            if (digits++ > 12u)                  /* (longer than any calibration: not one) */
                return 0;
            if (!point)
                v = v * 10 + (t[k] - '0');
            else if (scale > 1)
                scale /= 10, v = v * 10 + (t[k] - '0');
        } else
            break;
    }
    if (!digits)
        return 0;
    *micro = (neg ? -v : v) * scale;
    *i = k;
    return 1;
}

/* CVCAL.TXT, as the bench test (platform/bench, its w) writes it: a line an output, "CV1 <code at 0 V> <codes a volt>".
 * Each line that reads whole and is sane (bo_cal_sane) replaces that output's calibration; a line with anything after
 * the two numbers (the bench's "(nominal: not measured)") or one that's off the scale leaves it as it was. Returns a
 * bit an output taken (bit 0 = CV 1) */
static inline uint32_t bo_cal_parse(const char *t, uint32_t n, bo_cal_t cal[BO_CV_PAIRS])
{
    uint32_t i = 0, taken = 0;
    while (i < n) {
        uint32_t end = i, ch;
        int64_t a, b;
        bo_cal_t k;
        while (end < n && t[end] != '\n')
            end++;
        while (i < end && (t[i] == ' ' || t[i] == '\t'))
            i++;
        if (end - i >= 3u && (t[i] | 0x20) == 'c' && (t[i + 1] | 0x20) == 'v' && t[i + 2] >= '1' &&
            t[i + 2] < (char)('1' + BO_CV_PAIRS) && (i + 3u == end || t[i + 3] == ' ' || t[i + 3] == '\t')) {
            ch = (uint32_t)(t[i + 2] - '1'), i += 3;
            while (i < end && (t[i] == ' ' || t[i] == '\t'))
                i++;
            if (bo_cal_number(t, end, &i, &a) && i < end && (t[i] == ' ' || t[i] == '\t')) {
                while (i < end && (t[i] == ' ' || t[i] == '\t'))
                    i++;
                if (bo_cal_number(t, end, &i, &b)) {
                    while (i < end && (t[i] == ' ' || t[i] == '\t' || t[i] == '\r'))
                        i++;
                    k.zero = (float)a * 1e-6f, k.per_v = (float)b * 1e-6f;
                    if (i == end && bo_cal_sane(&k))
                        cal[ch] = k, taken |= 1u << ch;
                }
            }
        }
        i = end + 1u;
    }
    return taken;
}

/* the 24-bit word for channel ch (0..3 = A..D): stored only, or (last) stored and all four updated */
static inline uint32_t bo_dac_word(uint32_t ch, uint32_t code, int update_all)
{
    return (update_all ? 2u : 0u) << 20 | (ch & 3u) << 17 | (code & 0xFFFFu);
}

static inline uint32_t bo_cv_code(int32_t mv, const bo_cal_t *cal)
{
    float c = cal->zero + (float)mv * cal->per_v * 0.001f + 0.5f;
    return c <= 0.0f ? 0u : c >= 65535.0f ? 65535u : (uint32_t)c;
}

/* the 4 words for CV 1..4 in mV, as the 12 bytes to send (3 a word, each with its own chip-select) */
static inline void bo_dac_frame(const int32_t mv[BO_CV_PAIRS], const bo_cal_t cal[BO_CV_PAIRS], uint8_t out[12])
{
    uint32_t i;
    for (i = 0; i < BO_CV_PAIRS; i++) {
        uint32_t w = bo_dac_word(i, bo_cv_code(mv[i], &cal[i]), i == BO_CV_PAIRS - 1u);
        out[3u * i] = (uint8_t)(w >> 16), out[3u * i + 1u] = (uint8_t)(w >> 8), out[3u * i + 2u] = (uint8_t)w;
    }
}

/* ------------------------------------------------------------- gates --- */
static inline uint8_t bo_gate_byte(const uint32_t gate[BO_CV_PAIRS], uint32_t clock, uint32_t vcf_mode)
{
    uint32_t b = (clock ? 1u : 0u) << 4 | (vcf_mode & 7u) << 5, i;
    for (i = 0; i < BO_CV_PAIRS; i++)
        b |= (gate[i] ? 1u : 0u) << i;
    return (uint8_t)b;
}

/* ------------------------------------------------------------ lights --- */
#define BO_LIGHTS 25u
#define BO_LIGHT_KEYS 16u
#define BO_LIGHT_MA 500u                         /* the chain's budget (hardware/README.md: Power) */
#define BO_LIGHT_CH_MA 12u                       /* one channel at 255 (SK6812MINI-E: about 12 mA) */
#define BO_LIGHT_LEVEL 128u                      /* 0..255, all of them: to settle with the panel in hand */

/* the buttons after the keys, as and_ui.c's AB_* numbers (GEN 0 .. MIX 5, REC 13, PLAY 14, STOP 15), and their colours */
static const uint8_t BO_LIGHT_BTN[BO_LIGHTS - BO_LIGHT_KEYS] = {0, 1, 2, 3, 4, 5, 13, 14, 15};
static const uint8_t BO_LIGHT_BTN_RGB[BO_LIGHTS - BO_LIGHT_KEYS][3] = {
    {255, 204, 51}, {255, 204, 51}, {255, 204, 51}, {255, 204, 51}, {255, 204, 51}, {255, 204, 51},
    {224, 57, 43}, {61, 220, 106}, {255, 255, 255}};

/* the chain's 75 bytes (G R B a light) from the core's 16 x RGB keys and its bit per button; level 0..255 */
static inline void bo_lights(const uint8_t *keys, uint32_t buttons, uint32_t level, uint8_t grb[3u * BO_LIGHTS])
{
    static const uint8_t DARK[3] = {0, 0, 0};
    uint32_t i, k, sum = 0, cap = BO_LIGHT_MA * 255u / BO_LIGHT_CH_MA;
    for (i = 0; i < BO_LIGHTS; i++) {
        const uint8_t *c = i < BO_LIGHT_KEYS ? (keys ? keys + 3u * i : DARK)
                         : buttons >> BO_LIGHT_BTN[i - BO_LIGHT_KEYS] & 1u ? BO_LIGHT_BTN_RGB[i - BO_LIGHT_KEYS] : DARK;
        for (k = 0; k < 3u; k++) {
            uint32_t v = ((uint32_t)c[k] * c[k] + 254u) / 255u;   /* (squared, and a 1 stays a 1) */
            v = (v * level + 254u) / 255u;
            grb[3u * i + (k == 0u ? 1u : k == 1u ? 0u : 2u)] = (uint8_t)v;
            sum += v;
        }
    }
    if (sum > cap)                               /* (everything dimmer alike, so the colours stay) */
        for (i = 0; i < 3u * BO_LIGHTS; i++)
            grb[i] = (uint8_t)((uint32_t)grb[i] * cap / sum);
}

/* ------------------------------------------------------- power-fail --- */
#define BO_PF_CHIP 6u                            /* chip 7 */
#define BO_PF_BIT 6u                             /* its input G */
#define BO_PF_HOLD 3u                            /* ms low before it counts */
#define BO_PF_REARM 500u                         /* ms high before another counts */

typedef struct {
    uint32_t low, high;                          /* scans in a row the line has been low, high */
    int warned;                                  /* a warning given, not yet re-armed */
} bo_pf_t;

/* one scan (the 8 bytes as main.cpp reads them: chip 1 first, H the top bit); 1 at the scan the warning starts */
static inline int bo_pf_scan(bo_pf_t *pf, const uint8_t *raw, uint32_t n)
{
    uint32_t i, any = 0;
    for (i = 0; i < n; i++)
        any |= raw[i];
    if (n <= BO_PF_CHIP || !any)                 /* (all low: the data line stuck, not a warning) */
        return 0;
    if (raw[BO_PF_CHIP] >> BO_PF_BIT & 1u) {
        pf->low = 0;
        if (pf->high < BO_PF_REARM && ++pf->high == BO_PF_REARM)
            pf->warned = 0;
        return 0;
    }
    pf->high = 0;
    if (pf->warned || ++pf->low < BO_PF_HOLD)
        return 0;
    pf->warned = 1;
    return 1;
}
