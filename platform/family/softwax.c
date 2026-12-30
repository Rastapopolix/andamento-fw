/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Soft Wax on Andamento: the family host's adapter (fam.h) over Soft Wax's instrument (family/softwax, the submodule: its
 * app/wax_ui.c, the engine, the knobs and pages, the keys, the record's screens, the presets, MIDI and the audio block,
 * without the FM-1). Soft Wax plays dub chords into a four-line delay: github.com/Rastapopolix/soft-wax.
 *
 * wax_ui.c is written inside Tessera's FM-1 platform, so it is compiled here, inside this file, with this file playing
 * that platform's part by its names (the list is at the top of wax_ui.c): the time from the audio, the panel's
 * buttons, keys, encoders and lights, a 240 x 120 canvas read back as the family's 120 x 120 inks, the MIDI queues, and
 * the presets' two flash sectors (PR_MORE, PR_MAIN) kept on the SD card by the host (fam_core.c: FAMILY/SOFTWAX.SAV; no card at
 * power-on: PRESETS says there is no flash). No USB host here (crow, devices on a hub), no USB audio, no
 * PANEL link, one core. Soft Wax's look (WAX_B, bside.c), with the record pages as strips (WB_STRIPS: Theo's design A,
 * 2026-12-29): the page, the chord, the tempo and the four dials over the encoders, the bar laid flat on the page screen.
 * The power-on record is left out: it would be cut in two. */
#include <stdint.h>
#include <string.h>
#include "fam.h"

#define WX_SR 48000u                            /* (wax_ui.c's frames a second; dsp/dsp.h's SR and DR) */
#define WX_SRF 48000.0f
#define WX_BPM_F16 (WX_SR * 60u * 256u / 4u)   /* (a 16th's frames, Q8, at 1 BPM) */
#define WX_MS50 2400
#define SR 48000.0f
#define DR 24000.0f
#define WAX_B 1
#define WB_STRIPS 1
#define MELODEE_DUAL_CORE 0
#define MELODEE_USB_HOST 0
#define MELODEE_USB_AUDIO 0
#define SW_BUILD "ANDAMENTO"

#ifdef __arm__
#define SW_HOT __attribute__((noinline, section(".fam_hot")))   /* the voices, the mix, the echoes: ITCM (platform/family/Makefile) */
#define SW_POOL __attribute__((section(".sdram_bss")))          /* the delay lines' and the reverb's pools (main.cpp clears the SDRAM) */
#else
#define SW_HOT
#define SW_POOL
#endif
#define DSP_POOL SW_POOL
#define SW_LOW
#define REC_POOL
#define REC_LOW
#include "../../tessera/firmware/src/mo_font.h"

/* ---- the platform's part: the library's ---- */
static unsigned str_len(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void str_cpy(char *d, const char *s, unsigned max)
{
    unsigned i = 0;
    while (s[i] && i + 1u < max) d[i] = s[i], i++;
    d[i] = 0;
}
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
/* (libc.c's two number writers) */
static void fmt_fix(char *b, int32_t v, int decimals)
{
    char t[12];
    int n = 0, neg = v < 0, i;
    uint32_t u = (uint32_t)(neg ? -v : v);
    do {
        t[n++] = (char)('0' + u % 10u);
        u /= 10u;
        if (n == decimals) t[n++] = '.';
    } while (u || n <= decimals);
    if (neg) t[n++] = '-';
    for (i = 0; i < n; i++) b[i] = t[n - 1 - i];
    b[n] = 0;
}
static void fmt_int(char *b, int32_t v) { fmt_fix(b, v, 0); }

/* ---- time: the audio's frames; fam_core.c calls the panel's functions with the audio held off ---- */
static volatile uint32_t wx_frames;
static uint32_t fm1_ms;                         /* (wax_ui.c reads it as the FM-1's ms) */
static uint32_t irq_save(void) { return 0; }
static void irq_restore(uint32_t f) { (void)f; }
#define FM1_TICKS_PER_US 1u                     /* MIDI times in µs */
#define MIDI_TICKS_PER_MS 1000u
#define MF_TICKS_FRAME (1000000.0f / (float)WX_SR)   /* (the MIDI clock follower: µs a frame) */
#define HALF_FRAMES 512u                        /* (the FM-1's load meter: not measured here) */
static uint32_t wx_us(void) { return (uint32_t)((float)wx_frames * (1000000.f / (float)WX_SR)); }
static void fm1_wdt_feed(void) {}
static uint32_t fm1_ticks(void) { return wx_us(); }    /* (a seed for DICE) */
static uint32_t fm1_aw_ticks(void) { return wx_us(); } /* (the voices' own time, for the load: not measured here, the Seed has room) */

/* ---- the panel, as fm1_input.h has it: the 14 buttons by their raw bits (OCT- 0, OCT+ 1, FX 2 .. REC 13), the 27 keys,
 * the 7 encoders (SELECT 0, ALGORITHM 1, KNOB 1-4 2..5, PRESETS 6); the lights, buttons then keys ---- */
static struct { uint32_t buttons, notes; } fm1_in;
static uint32_t wx_pressed, wx_released, wx_notes_pressed;
static int32_t wx_enc[7];
static uint8_t wx_led[FAM_B_COUNT + FAM_KEYS];
static uint32_t fm1_input_edges(uint32_t *rel)
{
    const uint32_t p = wx_pressed;
    if (rel) *rel = wx_released;
    wx_pressed = wx_released = 0;
    return p;
}
static uint32_t fm1_input_note_edges(void) { const uint32_t p = wx_notes_pressed; wx_notes_pressed = 0; return p; }
static int32_t fm1_enc_take(uint32_t e) { const int32_t v = e < 7u ? wx_enc[e] : 0; if (e < 7u) wx_enc[e] = 0; return v; }
static void fm1_led_key(uint32_t id, int on) { if (id < FAM_B_COUNT + FAM_KEYS) wx_led[id] = (uint8_t)(on ? 2 : 0); }
#define FM1_NCOL 1u                             /* (LIGHTS' glow of the unlit buttons: the FM-1's dim plane, none here) */
static const int8_t FM1_KEYMAP[5][FM1_NCOL] = {{-1}, {-1}, {-1}, {-1}, {-1}};
static uint8_t fm1_led_dim[1][FM1_NCOL], fm1_led_dim_mask[1];

/* ---- PANEL (Tessera's panel link, SIM CONTROL): not on Andamento ---- */
enum { PN_FX = 2, PN_GLO = 7 };
static const uint8_t PN_BTN_DEF[14] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
static struct { struct { int on; uint32_t t, t0; } sim; int on, sim_req; uint16_t master; } pn;
#define pn_take(e, v) (v)
static uint32_t pn_labels(uint32_t b, const uint8_t *d) { (void)b, (void)d; return 0; }
static void pn_service(uint32_t ms, uint32_t l, uint32_t n) { (void)ms, (void)l, (void)n; }
static void pn_sim_start(void) {}
static uint32_t pn_sim_poll(uint32_t l, uint32_t ms) { (void)l, (void)ms; return 0; }

/* ---- the screen: a canvas of 240 x 120 (half the FM-1's), RGB565 with its bytes swapped, as gfx.c's ---- */
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
static struct { uint16_t bg, theme, text, ink; } ux;
#define T_BG ux.bg
#define T_THEME ux.theme
static uint16_t wx_canvas[240 * 120], *cv_px = wx_canvas;
static uint16_t swap16(uint16_t v) { return (uint16_t)(v >> 8 | v << 8); }
static void cv_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    uint32_t i;
    const uint16_t s = swap16(bg);
    (void)w, (void)h;
    for (i = 0; i < 240u * 120u; i++) wx_canvas[i] = s;
}
static void cv_blit(uint32_t x, uint32_t y);
static void *cv_work(void) { return wx_canvas; }       /* (free between two drawings: the presets' images) */
static void gfx_forget(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c) { (void)x, (void)y, (void)w, (void)h, (void)c; }
static const int AF_M = 0;
static void draw_text_box(uint32_t x, uint32_t y, uint32_t w, const int *f, const char *t, uint16_t c, int n) { (void)x, (void)y, (void)w, (void)f, (void)t, (void)c, (void)n; }

/* ---- MIDI: in as the platform's queue (usb.c), read by the audio; out as USB packets ---- */
#define MQ 64u
static uint32_t midi_in_q[MQ], midi_in_time[MQ];
static uint8_t midi_in_source[MQ];
static volatile uint32_t mi_w, mi_r;
static volatile uint8_t midi_in_overflow;
static uint32_t midi_render_time, midi_render_timed = 1u;
#define WX_MQ 128u
static uint32_t wx_mq[WX_MQ];
static volatile uint32_t wx_mw, wx_mr;
void host_midi(uint32_t pkt)
{
    if (wx_mw - wx_mr < WX_MQ) {
        wx_mq[wx_mw % WX_MQ] = pkt;
        RING_PUBLISH();
        wx_mw++;
    }
}
static void midi_out_event(uint32_t pkt) { host_midi(pkt & ~0xF0u); }   /* (the cable's bits, the FM-1 host's devices: 0) */
/* SysEx (the presets' backup): none out, none in */
static uint8_t sw_sx[80];
static volatile uint8_t sw_sx_n;
static uint32_t so_w, so_r;
#define SXQ 0u
static int ota_wire_send(const uint8_t *m, uint32_t n) { (void)m, (void)n; return 0; }

/* ---- one core; no USB host (crow), no USB audio ---- */
static int audio_worker_submit(void (*fn)(void *), void *ctx) { (void)fn, (void)ctx; return 0; }
static int audio_worker_join(void) { return 0; }
static uint8_t uh_crow;

/* ---- the audio arena: the echoes' delay lines, as the PC's (dsp/delay.h POOL_SAMPLES, 300 KiB) in the SDRAM ---- */
static uint8_t wx_arena[153600u * 2u] SW_POOL __attribute__((aligned(16)));
#define _resource_start wx_arena
#define _resource_end (wx_arena + sizeof wx_arena)

/* ---- the flash: the presets' sectors, on the card (fam.h) ---- */
#define PR_MAIN 0xFB000u                        /* (the FM-1's places, as app.c has them: fam_info.flash) */
#define PR_MORE 0xF8000u
static int st_read(uint32_t off, void *d, uint32_t n) { return fam_flash_read(off, d, n); }

#include "../../family/softwax/app/wax_ui.c"

static int sc_erase(uint32_t off) { (void)off; return -8; }
static int pr_erase(uint32_t off) { return fam_flash_erase(off); }  /* (presets.c's, the FM-1's in app.c) */
static int pr_prog(uint32_t off, const void *src, uint32_t n) { return fam_flash_prog(off, src, n); }

_Static_assert(FAM_KEYS == 27, "family/softwax: the FM-1's 27 keys");

/* the panel's layout, Tessera's, as Soft Wax draws it with the strips: the header and the dials (rows 0..47) and the foot
 * (108..119: the button's pages, the knob turning's name) over the encoders; the bar laid flat (the places at 49, the lines
 * to 107) alone on the page screen. ECHO's picture and the lists (TIME, PERFORM, FADERS, PRESETS) land the same way */
const fam_info_t fam_info = {
    "SOFTWAX",
    {{48, 60, 2}},
    {{0, 48, 0}, {108, 12, 52}},
    {0xF8000u, 0xFB000u},
};

/* the canvas read back: a cell is 2 x 2 pixels; each colour becomes its grey, 16 levels by its brightness (the strips' eighths
 * of a line's ink, MOSAIC's four, the dim shades are more than 16 colours, and colour never says anything alone); the ground
 * is black, as the OLED's off */
static uint8_t wx_fb[FAM_W * FAM_H];
static uint8_t wx_grey(uint16_t sw)
{
    static uint16_t last[4];
    static uint8_t lev[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    static uint32_t at;
    const uint32_t c = swap16(sw), r = (c >> 11 & 31u) * 255u / 31u, g = (c >> 5 & 63u) * 255u / 63u, b = (c & 31u) * 255u / 31u;
    uint32_t i, y;
    if (sw == swap16(T_BG)) return 0;                  /* (the ground: the night's is not quite black) */
    for (i = 0; i < 4u; i++) if (last[i] == sw && lev[i] != 0xFFu) return lev[i];
    y = (r * 299u + g * 587u + b * 114u) / 1000u;       /* 0 .. 255 */
    i = at++ & 3u;
    last[i] = sw; lev[i] = (uint8_t)(y && y < 17u ? 1u : (y + 8u) / 17u);
    return lev[i];
}
static void cv_blit(uint32_t x, uint32_t y)
{
    uint32_t r, k;
    (void)x;
    for (r = 0; r < 60u; r++)
        for (k = 0; k < FAM_W; k++)
            wx_fb[(y / 2u + r) * FAM_W + k] = wx_grey(wx_canvas[r * 2u * 240u + k * 2u]);
}
uint32_t fam_rgb(int ink) { const uint32_t g = (uint32_t)(ink & 15) * 17u; return g << 16 | g << 8 | g; }

/* power-on as the FM-1's main.c has it: the look, the flash (the card's, read before this: fam_core.c), the presets
 * (pr_boot and pr2_boot: what the card kept, else the defaults), the engine */
void fam_boot(float rate)
{
    (void)rate;                                 /* (WX_SR: the board's 48 kHz) */
    app_boot_settings();
    flash_ok = (uint8_t)fam_flash_ok();
    pr_boot();
    pr2_boot();
    app_boot_state();
}

/* a frame of Soft Wax's own (the keys, the knobs, the lights, the screen every 33 ms): after each touch, so a press is taken
 * at once, and for each screen the board draws */
static void wx_frame(void)
{
    fm1_ms = wx_frames / (WX_SR / 1000u);
    app_frame(fm1_ms - 15u);                    /* (its wait for 15 ms is the FM-1's main loop: none here) */
}

/* the FM-1's buttons, by fam.h's ids, as their raw bits */
static uint32_t wx_bit(int b) { return b == FAM_B_OCTD ? 0u : b == FAM_B_OCTU ? 1u : (uint32_t)b + 2u; }
void fam_btn(int b, int down)
{
    uint32_t m;
    if (b < 0 || b >= FAM_B_COUNT) return;
    m = 1u << wx_bit(b);
    if (down) { if (!(fm1_in.buttons & m)) wx_pressed |= m; fm1_in.buttons |= m; }
    else { if (fm1_in.buttons & m) wx_released |= m; fm1_in.buttons &= ~m; }
    wx_frame();
}
void fam_key(int k, int down)
{
    uint32_t m;
    if (k < 0 || k >= FAM_KEYS) return;
    m = 1u << k;
    if (down) { if (!(fm1_in.notes & m)) wx_notes_pressed |= m; fm1_in.notes |= m; } else fm1_in.notes &= ~m;
    wx_frame();
}
void fam_enc(int e, int d)
{
    static const uint8_t RAW[FAM_K_COUNT] = {0, 1, 6, 2, 3, 4, 5};
    if (e >= 0 && e < FAM_K_COUNT) wx_enc[RAW[e]] += d;
    wx_frame();
}
int fam_playing(void) { return sw_groove != 0; }

const uint8_t *fam_draw(void)
{
    wx_frame();
    return wx_fb;
}
const uint8_t *fam_led_keys(void) { return wx_led + FAM_B_COUNT; }
const uint8_t *fam_led_btns(void)              /* fam.h's order from the raw bits */
{
    static uint8_t b[FAM_B_COUNT];
    int i;
    for (i = 0; i < FAM_B_COUNT; i++) b[i] = wx_led[wx_bit(i)];
    return b;
}
uint32_t fam_midi_take(uint32_t *pkt, uint32_t max)
{
    uint32_t n = 0;
    while (n < max && wx_mr != wx_mw) {
        pkt[n++] = wx_mq[wx_mr % WX_MQ];
        RING_PUBLISH();
        wx_mr++;
    }
    return n;
}

/* the audio: Soft Wax's block (MIDI in first, the groove, the chord, the drums, the bass, the pad, the echoes, the reverb, the tape) at the
 * board's 32 frames */
void fam_midi_in(uint32_t pkt)
{
    if (mi_w - mi_r >= MQ) { midi_in_overflow = 1; return; }
    midi_in_q[mi_w % MQ] = pkt; midi_in_time[mi_w % MQ] = wx_us(); midi_in_source[mi_w % MQ] = 1;
    RING_PUBLISH();
    mi_w++;
}
void fam_block(float *l, float *r, uint32_t n)
{
    static int32_t o[2 * BLOCK];
    uint32_t i;
    if (n > BLOCK) n = BLOCK;
    midi_render_time = wx_us();
    app_audio_block(o, BLOCK, 0);
    for (i = 0; i < n; i++) l[i] = (float)o[2u * i] * (1.f / 32768.f), r[i] = (float)o[2u * i + 1u] * (1.f / 32768.f);
    wx_frames += n;
}
