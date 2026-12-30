/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Carpincho on Andamento: the family host's adapter (fam.h) over Carpincho's own src/ (family/carpincho, the submodule),
 * as Carpincho's browser host (src/web.c) and its FM-1 app (app/app.c) drive it. Carpincho: an instrument you steer, one
 * animal in a pond (across is the chord, near and far the melody), inspired by mouse for norns by cfd90 and through it by
 * Laurie Spiegel's Music Mouse; no code from either. github.com/Rastapopolix/carpincho.
 *
 * Compiled with Carpincho's engine.c synth.c ui.c out.c run.c, each its own unit (as web/build.sh builds them), so their
 * names never meet the board's. The kept sector is the FM-1's (0xF9000), on the SD card by the host (fam_core.c:
 * FAMILY/CARPINCHO.SAV); with no card at power-on it answers "no flash", which Carpincho shows when SAVE is tapped. */
#include "fam.h"
#include "out.h"
#include "ui.h"

_Static_assert((int)FAM_B_COUNT == (int)B_COUNT && (int)FAM_K_COUNT == (int)K_COUNT && (int)FAM_B_PLAY == (int)B_PLAY && (int)FAM_K_1 == (int)K_1,
               "family/carpincho: the FM-1's ids as fam.h has them");

/* Tessera's layout, as Carpincho draws it: the top line and the dials (rows 0..46) and the pages' names (108..119) over
 * the encoders; the pond (47..107) alone on the page screen */
const fam_info_t fam_info = {
    "CARPINCHO",
    {{47, 61, 1}},
    {{0, 47, 0}, {108, 12, 52}},
    {0xF9000u},
};

/* the echo's two lines and the reverb's four (SYN_MEM, 160 KB): on the board in the SDRAM, which main.cpp clears */
#ifdef __arm__
#define FAM_BIG __attribute__((section(".sdram_bss")))
#else
#define FAM_BIG
#endif
static int16_t cp_mem[SYN_MEM / 2u] FAM_BIG;

/* MIDI out: Carpincho's notes and clock come from the audio (out.c, run.c); the main loop sends them on */
#define CP_MQ 128u
static uint32_t cp_mq[CP_MQ];
static volatile uint32_t cp_mw, cp_mr;
static uint32_t cp_ms_q;                        /* the audio's time, in ms << 8, for MIDI clock in */
static float cp_rate = 48000.f;
void host_midi(uint32_t pkt)
{
    if (cp_mw - cp_mr < CP_MQ) {
        cp_mq[cp_mw % CP_MQ] = pkt;
        __asm__ volatile("" ::: "memory");
        cp_mw++;
    }
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && cp_mr != cp_mw) {
        pkt[n++] = cp_mq[cp_mr % CP_MQ];
        __asm__ volatile("" ::: "memory");
        cp_mr++;
    }
    return n;
}

/* the kept sector (src/keep.c), the FM-1's (app/app.c KP_AT), on the card (fam.h): 0 no flash, which Carpincho shows */
#define KP_AT 0xF9000u
int kp_read(uint8_t *b, uint32_t n) { return !fam_flash_read(KP_AT, b, n); }
int kp_write(const uint8_t *b, uint32_t n) { return !fam_flash_erase(KP_AT) && !fam_flash_prog(KP_AT, b, n); }

/* no crow on the USB host yet: Carpincho's CROW, JF and W/ outputs stay quiet (crow_here 0, as on an FM-1 without one) */
void fam_boot(float rate)
{
    cp_rate = rate;
    syn_boot(rate, cp_mem, sizeof cp_mem);
    run_boot(rate);
    eng_boot();
    out_boot();
    crow_here = 0;
    ui_boot();                                  /* (no battery: SETUP's BATT stays "-") */
}
/* each power-on its own coast: the FM-1 stirs with a clock too fast to repeat; here the frames drawn before a hand moves */
static uint32_t cp_frames;
static void cp_stir(void) { ui_stir(cp_frames * 2654435761u + 0x9E3779B9u); }
void fam_key(int k, int down) { cp_stir(); ui_key(k, down); }
void fam_btn(int b, int down) { cp_stir(); ui_btn(b, down); }
void fam_enc(int e, int d) { cp_stir(); ui_enc(e, d); }
int fam_playing(void) { return playing; }
const uint8_t *fam_draw(void) { cp_frames++; ui_draw(); return fb; }
uint32_t fam_rgb(int ink) { return ui_rgb(ink & 7); }
const uint8_t *fam_led_keys(void) { return led_key; }
const uint8_t *fam_led_btns(void) { return led_btn; }

/* the audio: Carpincho's clock and pond, then its voices and its water, as app/app.c */
void fam_block(float *l, float *r, uint32_t n)
{
    run_block(n);
    syn_run(l, r, n, run_step_frames);
    cp_ms_q += (uint32_t)((float)n * 256000.f / cp_rate);
}
void fam_midi_in(uint32_t pkt)                  /* clock, Start, Continue, Stop, and the rest for MONITOR and KEY IN (app/app.c) */
{
    const uint32_t st = pkt >> 8 & 0xFFu;
    if (st == 0xF8u) run_pulse_in(cp_ms_q >> 8);
    else if (st == 0xFAu || st == 0xFBu) run_start_in(st == 0xFAu);
    else if (st == 0xFCu) run_stop_in();
    if (st >= 0x80u && st < 0xFEu && st != 0xF8u) run_heard(st, pkt >> 16 & 0x7Fu, pkt >> 24 & 0x7Fu);
}
