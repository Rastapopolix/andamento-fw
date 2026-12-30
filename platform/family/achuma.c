/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Achuma on Andamento: the family host's adapter (fam.h) over Achuma's own src/ (family/achuma, the submodule), as
 * Achuma's FM-1 app (app/app.c) and its browser page (web/try.src.html) drive it. Achuma: phrases you grow, by crossing
 * two cacti and keeping the seedlings you like. github.com/Rastapopolix/achuma.
 *
 * Achuma is one unit (src/achuma.c includes the rest), so it is compiled here, inside this file, as app/app.c does on
 * the FM-1: its EXPORT()s made static, so none of its names meet the board's. The garden's place is the FM-1's sector
 * (0xF9000), kept on the SD card by the host (fam_core.c: FAMILY/ACHUMA.SAV); with no card at power-on it answers
 * "none", and Achuma says CAN'T SAVE HERE when SAVE is tapped. */
#include "fam.h"

/* Achuma's hooks (src/achuma.c, the top), as app/app.c sets them for the FM-1:
 *   AC_POOL its big buffers (the strings, 28 KB; the echo and the reverb, src/achuma.c's ring, are in the AXI SRAM with
 *           the rest), AC_HOT the voices and the mix: in ITCM on the board (.fam_hot, platform/family/Makefile).
 *   AC_LOCK / AC_FREE: nothing, as fam_core.c calls every one of the firmware's panel functions with the audio held off.
 *   AC_BLOCK: the largest block mix() is asked for, the board's 32 */
#define EXPORT(n) static
#ifdef __arm__
#define AC_POOL __attribute__((section(".pool")))
#define AC_HOT __attribute__((noinline, section(".fam_hot")))
#else
#define AC_POOL
#define AC_HOT
#endif
#define AC_LOCK()
#define AC_FREE()
#define AC_BLOCK 32
static void ach_send(int st, int a, int b);
#define AC_SEND(st, a, b) ach_send(st, a, b)
#define AC_BUILD "andamento"
#include "../../family/achuma/src/achuma.c"

_Static_assert((int)FAM_B_COUNT == (int)B_OCTU + 1 && (int)FAM_B_PLAY == (int)B_PLAY && (int)FAM_B_SAVE == (int)B_SAVE && FAM_W == SW,
               "family/achuma: the FM-1's ids as fam.h has them");

/* Tessera's layout, as Achuma draws it: the top line and the dials (rows 0..48) and the pages' names (108..119, under
 * their line at 109) over the encoders; the picture (the dotted line at 50, to 107) alone on the page screen. PLANT's
 * four knobs sit in its picture's corners: LEVEL and TONE come out over the encoders, DECAY and ECHO on the page */
const fam_info_t fam_info = {
    "ACHUMA",
    {{50, 58, 3}},
    {{0, 49, 0}, {108, 12, 52}},
    {0xF9000u},
};

/* MIDI out: Achuma's notes and clock come from the audio (src/midi.c); the main loop sends them on, as USB packets */
#define ACH_MQ 128u
static uint32_t ach_mq[ACH_MQ];
static volatile uint32_t ach_mw, ach_mr;
void host_midi(uint32_t pkt)
{
    if (ach_mw - ach_mr < ACH_MQ) {
        ach_mq[ach_mw % ACH_MQ] = pkt;
        __asm__ volatile("" ::: "memory");
        ach_mw++;
    }
}
static void ach_send(int st, int a, int b)      /* (app/app.c's AC_SEND: the cable's code from the status) */
{
    host_midi(((unsigned)st >= 0xF8u ? 15u : (uint32_t)st >> 4) | (uint32_t)st << 8 | (uint32_t)a << 16 | (uint32_t)b << 24);
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && ach_mr != ach_mw) {
        pkt[n++] = ach_mq[ach_mr % ACH_MQ];
        __asm__ volatile("" ::: "memory");
        ach_mr++;
    }
    return n;
}

/* the audio's time, in frames: the clock in's time stamps, and the panel's (its frames' dt, the knobs' speed) */
static volatile uint32_t ach_t;
static float ach_rate = 48000.f;
static uint32_t ach_ms(void) { return (uint32_t)((float)ach_t * (1000.f / ach_rate)); }

/* the garden's place, the FM-1's (app/app.c AC_SECTOR), on the card (fam.h). Achuma asks for it to be written when it is
 * ready (save_due: stopped, and quiet a moment), as its FM-1 app's main loop and its browser page do; it says SAVED or
 * NOT SAVED once the card has it, or hasn't */
#define ACH_AT 0xF9000u
static uint8_t ach_saving;
void fam_card(void)
{
    if (ach_saving || !save_due())
        return;
    if (fam_flash_erase(ACH_AT) || fam_flash_prog(ACH_AT, save_buf(), SAVE_N)) {
        save_done(0);
        return;
    }
    ach_saving = 1;
    fam_flash_now();
}
void fam_card_done(int ok)
{
    if (ach_saving)
        ach_saving = 0, save_done(ok);
}

void fam_boot(float rate)
{
    ach_rate = rate;
    boot(rate, 0x41434855u);                    /* ("ACHU") the tunes are drawn again at the first touch: ach_stir */
    new_tunes(0x9E3779B9u);
    (void)save_open(fam_flash_ok() && !fam_flash_read(ACH_AT, save_buf(), SAVE_N));   /* (no card: SAVE says so) */
    crow_is(0, 0);                              /* no USB host: crow, JF and W/ stay quiet, as on an FM-1 without one */
    power_is(4);                                /* (on USB power) */
}

/* Each power-on its own tunes: the FM-1 draws them from what its memory woke up with and the time; here, from the time
 * of the first touch, before it is passed on (only the four species' tunes change: nothing has been bred yet) */
static uint8_t ach_stirred;
static void ach_stir(void)
{
    if (ach_stirred) return;
    ach_stirred = 1;
    new_tunes(ach_t * 2654435761u + 0x9E3779B9u);
}
void fam_key(int k, int down) { ach_stir(); key_(k, down); }
void fam_btn(int b, int down) { ach_stir(); btn(b, down); }
/* the knobs: how many steps a click is worth, as the FM-1's device.c (dev_spin): 1, or 3, 5, 8 from the fourth quick read
 * of a turn (by the audio's ms) */
void fam_enc(int e, int d)
{
    static struct { uint32_t t; uint8_t up, run; } s[FAM_K_COUNT];
    uint32_t a = (uint32_t)(d < 0 ? -d : d), now = ach_ms(), dt, up = d > 0;
    if (e < 0 || e >= FAM_K_COUNT || !d) return;
    ach_stir();
    dt = (now - s[e].t) / (a ? a : 1u);
    if (s[e].up != up || dt >= 60u) s[e].run = 1; else if (s[e].run < 9u) s[e].run++;
    s[e].t = now, s[e].up = (uint8_t)up;
    spin(s[e].run < 4u ? 1 : dt < 12u ? 8 : dt < 25u ? 5 : dt < 45u ? 3 : 1);
    enc(e, d);
}
int fam_playing(void) { return run; }

/* the screen: Achuma's bytes are its 128 inks (src/look.c's colours); the host's are 16. Each becomes its brightness, in
 * 16 steps, and fam_core.c sets the OLED's levels from those (the main ink at 15) */
static uint8_t ach_fb[FAM_W * FAM_H], ach_grey[128];
static void ach_greys(void)
{
    static uint32_t rev = ~0u;
    const uint32_t now = colours_rev();
    const u8 *c = colours();
    uint32_t i;
    if (now == rev) return;
    rev = now;
    for (i = 0; i < 128u; i++, c += 3) {
        const uint32_t y = (c[0] * 299u + c[1] * 587u + c[2] * 114u + 500u) / 1000u, l = (y * 15u + 127u) / 255u;
        ach_grey[i] = (uint8_t)(l == 0u && y ? 1u : l);
    }
}
const uint8_t *fam_draw(void)
{
    static uint32_t shown;
    const uint32_t now = ach_ms(), dt = now - shown;
    const u8 *f;
    uint32_t i;
    shown = now;
    load_is(0);                                 /* (ABOUT's load: not measured here yet) */
    f = draw(dt > 100u ? .1f : (float)dt * .001f);
    ach_greys();
    for (i = 0; i < FAM_W * FAM_H; i++) ach_fb[i] = ach_grey[f[i] & 127u];
    return ach_fb;
}
uint32_t fam_rgb(int ink) { const uint32_t g = (uint32_t)(ink & 15) * 17u; return g << 16 | g << 8 | g; }
const uint8_t *fam_led_keys(void) { return lights() + FAM_B_COUNT; }
const uint8_t *fam_led_btns(void) { return lights(); }

/* the audio: Achuma's players, voices, echo and reverb (mix), left then right */
void fam_block(float *l, float *r, uint32_t n)
{
    const float *o;
    uint32_t i;
    if (n > AC_BLOCK) n = AC_BLOCK;
    o = mix((int)n);
    for (i = 0; i < n; i++) l[i] = o[i], r[i] = o[n + i];
    ach_t += n;
}
void fam_midi_in(uint32_t pkt)                  /* clock, Start, Continue, Stop, and the rest for MONITOR and the key (app/app.c) */
{
    const uint32_t st = pkt >> 8 & 0xFFu;
    if (st == 0xF8u) clock_in(ach_t, ach_rate);
    else if (st == 0xFAu || st == 0xFBu) start_in(st == 0xFBu);
    else if (st == 0xFCu) stop_in();
    if (st != 0xF8u && st < 0xFEu && st >= 0x80u) heard((int)st, (int)(pkt >> 16 & 0x7Fu), (int)(pkt >> 24 & 0x7Fu));
}
