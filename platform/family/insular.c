/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Insular on Andamento: the family host's adapter (fam.h) over Insular's own src/ (family/insular, the submodule), as
 * Insular's browser host (src/web.c) and its FM-1 app (app/app.c) drive it. Insular: a map sequencer for the FM-1, after
 * arcologies by Tyler Etters / Northern Information (GPL-3.0), github.com/Rastapopolix/insular.
 *
 * Compiled with Insular's engine.c synth.c ui.c out.c run.c save.c, each its own unit (as web/build.sh builds them), so
 * their names never meet the board's. The maps' sector is the FM-1's (0xF9000), kept on the SD card by the host (fam_core.c:
 * FAMILY/INSULAR.SAV); with no card at power-on it answers "no flash", and Insular says so when SAVE is pressed. */
#include "fam.h"
#include "insular.h"
#include "out.h"
#include "save.h"

void syn_boot(float, int16_t *, uint32_t);
void syn_run(float *, float *, uint32_t, uint32_t, float, float, float);
void ui_key(int, int), ui_btn(int, int), ui_enc(int, int), ui_draw(void), ui_boot(void);
uint32_t ui_rgb(int);
extern uint8_t fb[], led_key[], led_btn[];

_Static_assert((int)FAM_B_COUNT == (int)B_COUNT && (int)FAM_K_COUNT == (int)K_COUNT && (int)FAM_B_PLAY == (int)B_PLAY && (int)FAM_K_1 == (int)K_1,
               "family/insular: the FM-1's ids as fam.h has them");

/* Tessera's layout, as Insular draws it: the top line and the dials (rows 0..46) and the tabs (108..119) over the
 * encoders; the map (the dotted line at 50 and the 16 x 8 cells to 107) alone on the page screen */
const fam_info_t fam_info = {
    "INSULAR",
    {{50, 58, 3}},
    {{0, 47, 0}, {108, 12, 52}},
    {0xF9000u},
};

const char ui_build[] = "ANDAMENTO";

/* the echo's line and the reverb's: Insular takes what it is given (128 KB of it for the echo). On the board in the
 * SDRAM, which main.cpp clears at power-on */
#ifdef __arm__
#define FAM_BIG __attribute__((section(".sdram_bss")))
#else
#define FAM_BIG
#endif
static int16_t ins_mem[65536 + 16384] FAM_BIG;

/* MIDI out: Insular's notes and clock come from the audio (out.c, run.c); the main loop sends them on */
#define INS_MQ 128u
static uint32_t ins_mq[INS_MQ];
static volatile uint32_t ins_mw, ins_mr;
static uint32_t ins_ms_q;                       /* the audio's time, in ms << 8, for MIDI clock in */
static float ins_rate = 48000.f;
void host_midi(uint32_t pkt)
{
    if (ins_mw - ins_mr < INS_MQ) {
        ins_mq[ins_mw % INS_MQ] = pkt;
        __asm__ volatile("" ::: "memory");
        ins_mw++;
    }
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && ins_mr != ins_mw) {
        pkt[n++] = ins_mq[ins_mr % INS_MQ];
        __asm__ volatile("" ::: "memory");
        ins_mr++;
    }
    return n;
}

/* the maps' sector, the FM-1's (app/app.c SV_AT), on the card (fam.h): 0 no flash, which Insular shows */
#define SV_AT 0xF9000u
int sv_host_read(uint8_t *b) { return !fam_flash_read(SV_AT, b, SV_LEN); }
int sv_host_write(const uint8_t *b) { return !fam_flash_erase(SV_AT) && !fam_flash_prog(SV_AT, b, SV_LEN); }

void fam_boot(float rate)
{
    ins_rate = rate;
    syn_boot(rate, ins_mem, sizeof ins_mem);
    run_boot(rate);
    out_boot();
    ui_boot();
}
void fam_key(int k, int down) { ui_key(k, down); }
void fam_btn(int b, int down) { ui_btn(b, down); }
void fam_enc(int e, int d) { ui_enc(e, d); }
int fam_playing(void) { return playing; }
const uint8_t *fam_draw(void) { ui_draw(); return fb; }
uint32_t fam_rgb(int ink) { return ui_rgb(ink & 15); }
const uint8_t *fam_led_keys(void) { return led_key; }
const uint8_t *fam_led_btns(void) { return led_btn; }

/* the audio: Insular's clock and map, then its voices with the echo 3, 2 or 1 sixteenths long, as app/app.c */
void fam_block(float *l, float *r, uint32_t n)
{
    uint32_t per, k = 3u;
    run_block(n);
    per = (uint32_t)run_step_frames;
    while (k > 1u && per * k >= 32768u) k--;
    syn_run(l, r, n, per * k, (float)M.echo * 0.01f, (float)M.verb * 0.01f, (float)map_tail(&M) * 0.01f);
    ins_ms_q += (uint32_t)((float)n * 256000.f / ins_rate);
}
void fam_midi_in(uint32_t pkt)                  /* clock, Start, Continue, Stop, and what MONITOR shows (app/app.c) */
{
    const uint32_t st = pkt >> 8 & 0xFFu;
    if (st == 0xF8u) run_pulse_in(ins_ms_q >> 8);
    else if (st == 0xFAu || st == 0xFBu) run_start_in(st == 0xFAu);
    else if (st == 0xFCu) run_stop_in();
    if (st >= 0x80u && st < 0xFEu && st != 0xF8u) run_heard(st, pkt >> 16 & 0x7Fu, pkt >> 24 & 0x7Fu);
}
