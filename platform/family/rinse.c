/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Rinse on Andamento: the family host's adapter (fam.h) over Rinse's instrument (family/rinse, the submodule: its
 * app/rinse_ui.c, the engine, knobs, keys, screen, scenes, MIDI and the audio block, without the FM-1). Rinse chops and
 * layers drum breaks: github.com/Rastapopolix/rinse.
 *
 * rinse_ui.c is written inside Tessera's FM-1 platform, so it is compiled here, inside this file, with this file playing
 * that platform's part by its names (the list is at the top of rinse_ui.c): the time from the audio, the panel's
 * buttons, keys, encoders and lights, a 240 x 120 canvas read back as the family's 120 x 120 inks, the MIDI queues, and
 * the scenes' flash sector (0xF9000) kept on the SD card by the host (fam_core.c: FAMILY/RINSE.SAV; no card at
 * power-on: the scenes say NO FLASH). CHOP and BSTEP are strips here, not rings
 * (RN_STRIPS: Theo's design A, 2026-12-29): their knobs as dials over the encoders, the picture on the page screen.
 * The power-on's turning logo is left out: it is a ring too, and would be cut in two. */
#include <stdint.h>
#include <string.h>
#include "fam.h"

#define RN_SR 48000                             /* (dsp/rinse.h; dsp/dsp.h's pad and delay too) */
#define SR 48000.0f
#define DR 24000.0f
#define RN_STRIPS 1
#define RN_EVENTS 1
#define MELODEE_USB_HOST 0
#define MELODEE_USB_AUDIO 0
#define SW_BUILD "ANDAMENTO"
#ifdef __arm__
#define RN_HOT __attribute__((noinline, section(".fam_hot")))   /* the voices and the mix: ITCM (platform/family/Makefile) */
#define RN_ARENA __attribute__((section(".sdram_bss")))         /* (main.cpp clears the SDRAM at power-on) */
#else
#define RN_HOT
#define RN_ARENA
#endif
#define SW_HOT RN_HOT
#include "../../tessera/firmware/src/mo_font.h"

/* ---- the platform's part: the library's two ---- */
static unsigned str_len(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void str_cpy(char *d, const char *s, unsigned max)
{
    unsigned i = 0;
    while (s[i] && i + 1u < max) d[i] = s[i], i++;
    d[i] = 0;
}

/* ---- time: the audio's frames; fam_core.c calls the panel's functions with the audio held off ---- */
static volatile uint32_t rn_frames;
static uint32_t fm1_ms;                         /* (rinse_ui.c reads it as the FM-1's ms) */
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
#define FM1_TICKS_PER_US 1u                     /* MIDI times in µs */
static uint32_t rn_us(void) { return (uint32_t)((float)rn_frames * (1000000.f / (float)RN_SR)); }

/* ---- the breaks' arena: the three, 8-bit or 4-bit unpacked ---- */
#include "../../family/rinse/dsp/rinse.h"
static uint8_t rn_arena[BREAKS * BRK_N] RN_ARENA;
#define _resource_start rn_arena
#define _resource_end (rn_arena + sizeof rn_arena)

/* ---- the panel, as fm1_input.h has it: the 14 buttons by their raw bits (OCT- 0, OCT+ 1, FX 2 .. REC 13), the 27 keys,
 * the 7 encoders (SELECT 0, ALGORITHM 1, KNOB 1-4 2..5, PRESETS 6); the lights, buttons then keys ---- */
static struct { uint32_t buttons, notes; } fm1_in;
static uint32_t rn_pressed, rn_notes_pressed;
static int32_t rn_enc[7];
static uint8_t rn_led[FAM_B_COUNT + FAM_KEYS];
static uint32_t fm1_input_edges(int x) { const uint32_t p = rn_pressed; (void)x; rn_pressed = 0; return p; }
static uint32_t fm1_input_note_edges(void) { const uint32_t p = rn_notes_pressed; rn_notes_pressed = 0; return p; }
static int32_t fm1_enc_take(uint32_t e) { const int32_t v = e < 7u ? rn_enc[e] : 0; if (e < 7u) rn_enc[e] = 0; return v; }
#define pn_take(e, v) (v)
static void fm1_led_key(uint32_t id, int on) { if (id < FAM_B_COUNT + FAM_KEYS) rn_led[id] = (uint8_t)(on ? 2 : 0); }
static void lights_glow(uint32_t on) { (void)on; }

/* ---- the screen: a canvas of 240 x 120 (half the FM-1's), RGB565 with its bytes swapped, as gfx.c's ---- */
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
static struct { uint16_t bg, theme, text, ink; } ux;
static uint16_t rn_canvas[240 * 120], *cv_px = rn_canvas;
static uint32_t cv_w = 240u;
static uint16_t swap16(uint16_t v) { return (uint16_t)(v >> 8 | v << 8); }
static void cv_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    uint32_t i;
    const uint16_t s = swap16(bg);
    (void)w, (void)h;
    for (i = 0; i < 240u * 120u; i++) rn_canvas[i] = s;
}
static void cv_blit(uint32_t x, uint32_t y);
static void gfx_frame(int on) { (void)on; }

/* ---- MIDI: in as the platform's queue (usb.c), read by the audio; out as USB packets ---- */
#define MQ 64u
static uint32_t midi_in_q[MQ], midi_in_time[MQ];
static uint8_t midi_in_source[MQ];
static volatile uint32_t mi_w, mi_r;
static volatile uint8_t midi_in_overflow;
static uint32_t midi_render_time, midi_render_timed = 1u;
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#define RN_MQ 128u
static uint32_t rn_mq[RN_MQ];
static volatile uint32_t rn_mw, rn_mr;
void host_midi(uint32_t pkt)
{
    if (rn_mw - rn_mr < RN_MQ) {
        rn_mq[rn_mw % RN_MQ] = pkt;
        RING_PUBLISH();
        rn_mw++;
    }
}
static void midi_out_event(uint32_t pkt) { host_midi(pkt & ~0xF0u); }   /* (the cable's bits, the FM-1 host's devices: 0) */

/* ---- the flash: the scenes' sector, on the card (fam.h) ---- */
static int st_read(uint32_t off, void *d, uint32_t n) { return fam_flash_read(off, d, n); }
static void fm1_wdt_feed(void) {}

#include "../../family/rinse/app/rinse_ui.c"

static int sc_erase(uint32_t off) { return off == SC_AT ? fam_flash_erase(off) : -8; }
static int sc_prog(uint32_t off, const void *src, uint32_t n) { return fam_flash_prog(off, src, n); }

_Static_assert(FAM_W == C_N && FAM_KEYS == 27, "family/rinse: the FM-1's 120 cells and 27 keys");

/* Tessera's layout, as Rinse draws its pages: the header and the dials (rows 0..48) and the tabs (108..119, under their
 * line at 109) over the encoders; the picture (the dotted line at 50, to 107) alone on the page screen */
const fam_info_t fam_info = {
    "RINSE",
    {{50, 58, 3}},
    {{0, 49, 0}, {108, 12, 52}},
    {0xF9000u},
};

/* the canvas read back: a cell is 2 x 2 pixels; each colour an ink, in the order they turn up (the ground first) */
static uint8_t rn_fb[FAM_W * FAM_H];
static uint16_t rn_ink[16];
static uint32_t rn_inks;
static uint8_t rn_ink_of(uint16_t c)
{
    uint32_t i;
    for (i = 0; i < rn_inks; i++) if (rn_ink[i] == c) return (uint8_t)i;
    if (rn_inks == 16u) rn_inks = 1u;           /* (full: a look changed; the ground stays, the rest are found again) */
    rn_ink[rn_inks] = c;
    return (uint8_t)rn_inks++;
}
static void cv_blit(uint32_t x, uint32_t y)
{
    uint32_t r, k;
    (void)x;
    if (!rn_inks || rn_ink[0] != rn_canvas[0]) rn_inks = 0;
    for (r = 0; r < 60u; r++)
        for (k = 0; k < FAM_W; k++)
            rn_fb[(y / 2u + r) * FAM_W + k] = rn_ink_of(rn_canvas[r * 2u * 240u + k * 2u]);
}
uint32_t fam_rgb(int ink)
{
    const uint32_t c = swap16(rn_ink[(uint32_t)ink & 15u]);
    return (c >> 11 & 31u) * 255u / 31u << 16 | (c >> 5 & 63u) * 255u / 63u << 8 | (c & 31u) * 255u / 31u;
}

void fam_boot(float rate)
{
    (void)rate;                                 /* (RN_SR: the board's 48 kHz) */
    ux.bg = RGB(0, 0, 0);
    ux.theme = ux.text = ux.ink = RGB(0xFF, 0xD0, 0x20);
    flash_ok = (uint8_t)fam_flash_ok();         /* (before the scenes are read: app_boot_state's sc_boot) */
    app_boot_state();
    boot_done = 1;                              /* (the power-on's logo is a ring: left out) */
}

/* a frame of Rinse's own (the keys, the knobs, the lights; one half of the screen in turn, every 50 ms): after each touch,
 * so a press is taken at once, and for each screen the board draws */
static void rn_frame(void)
{
    fm1_ms = rn_frames / (uint32_t)(RN_SR / 1000);
    app_frame(fm1_ms - 15u);                    /* (its wait for 15 ms is the FM-1's main loop: none here) */
}

/* the FM-1's buttons, by fam.h's ids, as their raw bits */
static uint32_t rn_bit(int b) { return b == FAM_B_OCTD ? 0u : b == FAM_B_OCTU ? 1u : (uint32_t)b + 2u; }
void fam_btn(int b, int down)
{
    const uint32_t m = 1u << rn_bit(b);
    if (b < 0 || b >= FAM_B_COUNT) return;
    if (down) { if (!(fm1_in.buttons & m)) rn_pressed |= m; fm1_in.buttons |= m; } else fm1_in.buttons &= ~m;
    rn_frame();
}
void fam_key(int k, int down)
{
    const uint32_t m = 1u << k;
    if (k < 0 || k >= FAM_KEYS) return;
    if (down) { if (!(fm1_in.notes & m)) rn_notes_pressed |= m; fm1_in.notes |= m; } else fm1_in.notes &= ~m;
    rn_frame();
}
void fam_enc(int e, int d)
{
    static const uint8_t RAW[FAM_K_COUNT] = {0, 1, 6, 2, 3, 4, 5};
    if (e >= 0 && e < FAM_K_COUNT) rn_enc[RAW[e]] += d;
    rn_frame();
}
int fam_playing(void) { return RN.play; }

const uint8_t *fam_draw(void)
{
    rn_frame();
    return rn_fb;
}
const uint8_t *fam_led_keys(void) { return rn_led + FAM_B_COUNT; }
const uint8_t *fam_led_btns(void)              /* fam.h's order from the raw bits */
{
    static uint8_t b[FAM_B_COUNT];
    int i;
    for (i = 0; i < FAM_B_COUNT; i++) b[i] = rn_led[rn_bit(i)];
    return b;
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && rn_mr != rn_mw) {
        pkt[n++] = rn_mq[rn_mr % RN_MQ];
        RING_PUBLISH();
        rn_mr++;
    }
    return n;
}

/* the audio: Rinse's block (MIDI in first, the break, drums, bass, pad, echo) at the board's 32 frames */
void fam_midi_in(uint32_t pkt)
{
    if (mi_w - mi_r >= MQ) { midi_in_overflow = 1; return; }
    midi_in_q[mi_w % MQ] = pkt; midi_in_time[mi_w % MQ] = rn_us(); midi_in_source[mi_w % MQ] = 1;
    RING_PUBLISH();
    mi_w++;
}
void fam_block(float *l, float *r, uint32_t n)
{
    static int32_t o[2 * RN_BLOCK];
    uint32_t i;
    if (n > RN_BLOCK) n = RN_BLOCK;
    midi_render_time = rn_us();
    app_audio_block(o, RN_BLOCK, 0);
    for (i = 0; i < n; i++) l[i] = (float)o[2u * i] * (1.f / 32768.f), r[i] = (float)o[2u * i + 1u] * (1.f / 32768.f);
    rn_frames += n;
}
