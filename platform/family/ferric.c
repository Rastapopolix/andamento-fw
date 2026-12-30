/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Ferric on Andamento: the family host's adapter (fam.h) over Ferric's own src/ (family/ferric, the submodule), as
 * Ferric's browser host (src/web.c) drives it. Ferric: the FM-1 as the remote, the map and the memory of a W/ in its Tape
 * engine, over a monome crow, github.com/Rastapopolix/ferric. W/ is by Whimsical Raps (Mannequins), crow by monome and
 * Whimsical Raps; none of their code is here.
 *
 * Andamento has no crow on a USB host yet, so it plays Ferric as the browser does: with Ferric's stand-in crow and W/
 * (family/ferric/web/wtape.c, included below) as the tape, here WT_SECS long at the board's rate, in the SDRAM. Ferric
 * sends it the lines it would send a crow, and what you hear is the stand-in's output: the tape, and Ferric's voice
 * through it (its MON), as patched in the browser. Andamento's audio input does not reach it yet (fam.h has no input).
 * USB HOST in the settings plugs the stand-in in and out (on at power-on, unlike the FM-1's: nothing else uses it here).
 *
 * Compiled with Ferric's tape.c wire.c synth.c ui.c, each its own unit (as web/build.sh builds them), so their names
 * never meet the board's. The kept sector is the FM-1's (0xF9000), on the SD card by the host (fam_core.c:
 * FAMILY/FERRIC.SAV); with no card at power-on it answers "no flash", which Ferric shows when SAVE is tapped. */
#include "fam.h"
#include "ferric.h"
#include "ui.h"

_Static_assert((int)FAM_B_COUNT == (int)B_COUNT && (int)FAM_K_COUNT == (int)K_COUNT && (int)FAM_B_PLAY == (int)B_PLAY && (int)FAM_K_1 == (int)K_1,
               "family/ferric: the FM-1's ids as fam.h has them");

/* Tessera's layout, as Ferric draws it: the top line and the dials (rows 0..46) and the pages' names (108..119) over
 * the encoders; the tape (the dotted line at 50, the strip and its words to 107) alone on the page screen */
const fam_info_t fam_info = {
    "FERRIC",
    {{50, 58, 3}},
    {{0, 47, 0}, {108, 12, 52}},
    {0xF9000u},
};

/* the stand-in tape: 5 minutes at 48 kHz, 28.8 MB of int16 (the browser's has 3 at 44.1). On the board in the SDRAM,
 * which main.cpp clears at power-on */
#define WT_SR 48000
#define WT_SECS 300
#ifdef __arm__
#define WT_MEM __attribute__((section(".sdram_bss")))
#endif
#include "../../family/ferric/web/wtape.c"

/* MIDI out: Ferric sends none (its lines go to crow); the queue is the family's, for the host's tests */
#define FE_MQ 32u
static uint32_t fe_mq[FE_MQ];
static volatile uint32_t fe_mw, fe_mr;
static uint32_t fe_ms_q;                        /* the audio's time, in ms << 8, for MIDI clock in */
static float fe_rate = 48000.f;
void host_midi(uint32_t pkt)
{
    if (fe_mw - fe_mr < FE_MQ) {
        fe_mq[fe_mw % FE_MQ] = pkt;
        __asm__ volatile("" ::: "memory");
        fe_mw++;
    }
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && fe_mr != fe_mw) {
        pkt[n++] = fe_mq[fe_mr % FE_MQ];
        __asm__ volatile("" ::: "memory");
        fe_mr++;
    }
    return n;
}

/* the kept sector (src/keep.c), the FM-1's (app/app.c KP_AT), on the card (fam.h): 0 no flash, which Ferric shows */
#define KP_AT 0xF9000u
int kp_read(uint8_t *b, uint32_t n) { return !fam_flash_read(KP_AT, b, n); }
int kp_write(const uint8_t *b, uint32_t n) { return !fam_flash_erase(KP_AT) && !fam_flash_prog(KP_AT, b, n); }

void fam_boot(float rate)
{
    fe_rate = rate;                             /* (the stand-in runs at WT_SR: fam_core boots at the same 48000) */
    tape_boot(rate);
    syn_boot(rate);
    wt_boot();
    ui_boot();
    host_on = host_wants = 1;                   /* the stand-in plugged in */
}
void fam_key(int k, int down) { ui_key(k, down); }
void fam_btn(int b, int down) { ui_btn(b, down); }
void fam_enc(int e, int d) { ui_enc(e, d); host_on = host_wants; }   /* (USB HOST answers at once, as in the browser) */
int fam_playing(void) { return T.rolling; }    /* (the engine's: REC, MIDI Start and a place can start it too) */
void fam_stop(void) { tape_cmd(C_STOP, 0); }     /* (at once: Ferric's PLAY waits for the bar with SNAP on; a recording ends too) */
const uint8_t *fam_draw(void) { ui_draw(); return fb; }
uint32_t fam_rgb(int ink) { return ui_rgb(ink & 7); }
const uint8_t *fam_led_keys(void) { return led_key; }
const uint8_t *fam_led_btns(void) { return led_btn; }

/* the audio, as src/web.c: Ferric's engine and voice, its lines to the stand-in and back, the stand-in's output */
void fam_block(float *l, float *r, uint32_t n)
{
    static float v[32];
    uint8_t b[64];
    uint32_t k, i;
    if (n > 32u) n = 32u;
    W.plugged = host_on;
    crow_here = (uint8_t)W.plugged;
    tape_block(n);
    syn_run(v, n);
    while ((k = wire_take(b, sizeof b))) wt_line(b, k);
    wt_run(v, l, n);
    while ((k = wt_say(b, sizeof b))) wire_in(b, k);
    for (i = 0; i < n; i++) r[i] = l[i];
    fe_ms_q += (uint32_t)((float)n * 256000.f / fe_rate);
}
void fam_midi_in(uint32_t pkt)                  /* clock, Start, Continue, Stop, and the rest for MONITOR (app/app.c) */
{
    extern volatile uint32_t mon_min;
    const uint32_t st = pkt >> 8 & 0xFFu;
    if (st == 0xF8u) tape_pulse_in(fe_ms_q >> 8);
    else if (st == 0xFAu || st == 0xFBu) tape_start_in(st == 0xFAu);
    else if (st == 0xFCu) tape_stop_in();
    if (st >= 0x80u && st < 0xFEu && st != 0xF8u) mon_min = st | (pkt >> 16 & 0x7Fu) << 8 | (pkt >> 24 & 0x7Fu) << 16;
}
