/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento: Tessera's portable core on a Daisy Seed (STM32H750, libDaisy), first stage.
 *
 * A unity build: Tessera's core from the tessera/ submodule (platform/core/core_unit.c: the engines, voices, mods,
 * the mixer, the sequencer, the generators and the projects, with the FM-1's UI built in but never run), built with
 * Andamento's options (platform/daisy/Makefile; the host builds read platform/andamento/core_options.txt), and
 * Andamento's panel UI (platform/andamento/and_ui.c, with tracks 5..8, the master bus and the
 * texture engine), and its projects on the SD card (and_files.c, over card.cpp). main.cpp hands this file one block of CTL samples at a time from libDaisy's
 * audio callback, the panel's inputs as they come, and asks for the screens about 30 times a second. Until the first
 * input from the panel, a short figure plays on track 1, so the board makes sound on day one with nothing wired.
 *
 * Built at FS = 48000 (platform/daisy/Makefile: MELODEE_FS for tools/gen_tables.py), the Daisy's codec rate.
 * The FM-1's placements are kept (section, noinline, always_inline): tessera_daisy.lds puts its .audio_text and
 * .dsp_text in ITCM and its .dsp_tables in DTCM, with the rest of the audio path, .noinit in .bss and .pool in
 * the D2 SRAM. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
/* The main loop's guard against the audio callback (an interrupt): PRIMASK off around a change the callback must
 * not see half made, nesting, back to what it was at the outermost ON. */
static uint32_t daisy_irq_depth, daisy_irq_primask;
static inline __attribute__((always_inline)) void daisy_irq_off(void)
{
    uint32_t pm = 0;
#ifdef __arm__                                   /* (not in tests/daisy_core_test.c, on the PC) */
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) :: "memory");
#endif
    if (!daisy_irq_depth++)
        daisy_irq_primask = pm;
}
static inline __attribute__((always_inline)) void daisy_irq_on(void)
{
    if (daisy_irq_depth && !--daisy_irq_depth && !daisy_irq_primask) {
#ifdef __arm__
        __asm__ volatile("cpsie i" ::: "memory");
#endif
    }
}
#define TESS_IRQ_OFF() daisy_irq_off()
#define TESS_IRQ_ON() daisy_irq_on()
#define TESS_ENTROPY() (fm1_ms * 2654435761u)
#ifdef __arm__
#define CORE_KEEP_ATTRIBUTES 1
#define CORE_BIG __attribute__((section(".sdram_bss")))
#endif
#define HOST_HAL_SCREEN 0                         /* (the FM-1's screen: drawn nowhere) */
#define TESS_CORE_UI 0                            /* (Andamento's own UI: platform/andamento/and_ui.c, below) */
#define CORE_OUT_HOOKS 1                          /* (Andamento's CV / gate pairs and DIN MIDI: and_out.c sets them) */
#include "../../tessera/platform/core/core_unit.c"   /* Tessera's core, pinned (the tessera/ submodule) */
#include "../../tessera/firmware/src/mo_font.h"
#include "../andamento/and_fb.c"                  /* the screen: a framebuffer of 16 levels */
#include "../andamento/ssd1322.c"                 /* .. as the SSD1322's bytes (and_spi_cmd / and_spi_data: main.cpp) */
#ifdef __arm__
#define AND_SDRAM __attribute__((section(".sdram_bss")))   /* the texture engine's 2 s capture (and_texture.c) */
#endif
#include "../andamento/and_ui.c"                  /* Andamento's panel: the two screens, encoders, keys (and its parts) */
#ifndef __arm__
#include "../andamento/and_card_ram.c"            /* (tests/daisy_core_test.c on the PC: a card in memory; the board's is
                                                   * card.cpp) */
#endif

#include "../andamento/and_link.c"                /* .. and over USB MIDI, to the page in the browser */

#include "../andamento/and_scan.c"                /* .. and by its own parts: the shift registers' 64 inputs */
#include "../andamento/and_din.c"                 /* MIDI on the jacks, in and out */

#include "tessera_core.h"

_Static_assert(FS == 48000, "platform/daisy: build the tables at MELODEE_FS=48000");

static uint32_t daisy_frame;                     /* samples played since tessera_core_init */
static volatile uint8_t daisy_demo;              /* the figure plays until the panel's first input */

void tessera_core_init(void)
{
    uint32_t i, k;
    track_t *t = &trk[0];
    dsp_tables_init();                           /* the RAM tables (fm1_main on the FM-1) */
    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    for (k = 0; k < NTRK; k++)                   /* (every track's common settings; tracks 5..8: and_out.c's start) */
        for (i = 0; i < P_E0; i++)
            trk[k].p[i] = TP[i].def;
    t->eng_req = t->engine = ENGI_FM6;           /* FM6, its first preset, as tests/hostsim.c */
    for (i = 0; i < 8; i++)
        t->p[P_E0 + i] = ENGINES[ENGI_FM6]->edit[i].def;
    if (ENGINES[ENGI_FM6]->npresets) {
        const preset_t *p = eng_preset(ENGINES[ENGI_FM6], 0);
        for (i = 0; i < 8; i++)
            t->p[P_E0 + i] = p->e[i];
        t->p[P_ATK] = p->env[0];
        t->p[P_DEC] = p->env[1];
        t->p[P_SUS] = p->env[2];
        t->p[P_REL] = p->env[3];
        t->p[P_ED_FLT] = p->fenv;
    }
    fm6_track_loaded(t);
    t->p[P_VOICE] = 1;
    t->p[P_RESERVED34] = 24;                     /* the sends, as melodee_init */
    t->p[P_RESERVED35] = 28;
    t->p[P_RESERVED36] = 36;
    song.master_q12 = 4096;
    and_out_init();                              /* the tracks' outputs, tracks 5..8's start (and_out.c) */
    and_texture_init();                          /* the texture engine (and_texture.c) */
    and_project_new();                           /* the instrument at power-on: every track's sound, scale and sends */
    and_files_boot();                            /* (the card: SETTINGS.AND, and LAST if AUTOSAVE is on, at the first
                                                  * tessera_core_card_poll) */
    daisy_frame = 0;
    daisy_demo = 1;
}

/* one block, as web/andamento/sim.c's web_ms: the mix (every track, its notes out of MIDI and CV too: and_out.c), the
 * master bus, the texture engine */
void tessera_core_block(int32_t *out)
{
    if (daisy_demo) {
        uint32_t f = daisy_frame % (2u * FS), n = 0;  /* tests/hostsim.c's 2 s figure: C4, E4, G4 */
        if (f > FS / 10 && f < FS / 2)
            n |= 1u << 7;
        if (f > FS * 45 / 100 && f < FS * 8 / 10)
            n |= 1u << 11;
        if (f > FS * 9 / 10 && f < FS * 12 / 10)
            n |= 1u << 14;
        fm1_in.notes = n;
    }
    mix_block(out, CTL);
    and_master_block(out, CTL);
    and_texture_block(out, CTL);
    daisy_frame += CTL;
}

void tessera_core_tick_ms(void)
{
    fm1_ms++;
}

/* the SD card's work (and_files.c): a save or load the panel asked for, the autosave, the settings */
void tessera_core_card_poll(void) { and_files_poll(); }
void tessera_core_power_warn(void) { and_files_power_warn(); }

_Static_assert(TESSERA_SCREEN_BYTES == SSD_FRAME, "tessera_core.h: a frame of the SSD1322");

void tessera_core_screen_init(void)
{
    ssd1322_init();
}

/* the panel's inputs: from the main loop, so with the audio interrupt held off around each (and_ui.c changes the
 * song and the tracks, which the callback reads; each call is short). The first one ends the figure */
static void daisy_input(void)
{
    if (daisy_demo) {
        daisy_demo = 0;
        fm1_in.notes = 0;
    }
}
void tessera_core_enc(uint32_t i, int32_t n) { daisy_irq_off(); daisy_input(); and_enc(i, n); daisy_irq_on(); }
void tessera_core_enc_push(uint32_t i) { daisy_irq_off(); daisy_input(); and_enc_push(i); daisy_irq_on(); }
void tessera_core_data(int32_t n) { daisy_irq_off(); daisy_input(); and_data(n); daisy_irq_on(); }
void tessera_core_data_push(uint32_t down) { daisy_irq_off(); daisy_input(); and_data_push(down); daisy_irq_on(); }
void tessera_core_button(uint32_t b, uint32_t down) { daisy_irq_off(); daisy_input(); and_button(b, down); daisy_irq_on(); }
void tessera_core_key(uint32_t k, uint32_t down) { daisy_irq_off(); daisy_input(); and_key(k, down); daisy_irq_on(); }
void tessera_core_volume(uint32_t v)            /* as web/andamento/sim.c's web_volume: 0..1023, a square law */
{
    uint32_t k10 = v > 1023u ? 1023u : v;
    song.master_q12 = (int32_t)((k10 * k10) >> 8);
}

/* the screens: and_draw draws both frames; then each is packed and sent in turn (main.cpp selects the panel) */
void tessera_core_draw(void)
{
    and_draw();
}
void tessera_core_screen(uint8_t *buf, uint32_t screen)
{
    static uint8_t on[AND_NSCR];
    screen = screen < AND_NSCR ? screen : 0u;
    ssd1322_pack(and_fbs[screen], buf);
    ssd1322_frame(buf);
    if (!on[screen])
        ssd1322_on(on[screen] = 1);
}
void tessera_core_testcard(uint8_t *buf)        /* the bring-up card (and_testcard) on the panel selected */
{
    uint8_t (*was)[AND_W] = and_fb;
    and_fb = and_fbs[AND_SCR_PAGE];
    and_testcard();
    and_fb = was;
    ssd1322_pack(and_fbs[AND_SCR_PAGE], buf);
    ssd1322_frame(buf);
    ssd1322_on(1);
}

/* USB: the packets in (and_link_byte takes the page's SysEx, the core's own parser everything else), the page's inputs to
 * the panel's calls above, and its screens and lights out */
_Static_assert(TESSERA_USB_BYTES >= (AL_MSG_MAX + 2u) / 3u * 4u, "tessera_core.h: a message as USB packets");
static void and_link_input(uint32_t kind, int32_t a, int32_t b)
{
    switch (kind) {
    case AL_ENC: tessera_core_enc((uint32_t)a, b); break;
    case AL_PUSH: tessera_core_enc_push((uint32_t)a); break;
    case AL_DATA: tessera_core_data(a); break;
    case AL_DATA_PUSH: tessera_core_data_push((uint32_t)a); break;
    case AL_BUTTON: tessera_core_button((uint32_t)a, (uint32_t)b); break;
    case AL_KEY: tessera_core_key((uint32_t)a, (uint32_t)b); break;
    default: tessera_core_volume((uint32_t)a); break;
    }
}
void tessera_core_usb_in(const uint8_t *p, uint32_t n)
{
    uint32_t i, k;
    for (i = 0; i + 4u <= n; i += 4u, p += 4) {
        uint32_t cin = p[0] & 15u, len = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : cin == 5u || cin == 15u ? 1u : 0u;
        if (len && (cin != 15u || p[1] < 0xF8u))
            for (k = 0; k < len; k++)
                and_link_byte(p[1u + k]);
        else {
            if ((p[1] & 0xF0u) == 0x90u && p[3])
                daisy_input();                   /* (a note played: the start-up figure ends) */
            midi_in_event((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
        }
    }
}
uint32_t tessera_core_usb_next(uint8_t *p)
{
    uint8_t m[AL_MSG_MAX];
    uint32_t n = and_link_next(m);
    return n ? and_link_packets(m, n, p) : 0u;
}
void tessera_core_panel_poll(void) { and_link_poll(); }
void tessera_core_load_set(uint32_t avg, uint32_t peak) { and_link_load(avg, peak); }

/* the panel's own parts, and MIDI on the jacks */
_Static_assert(TESSERA_SCAN_BYTES == AS_CHIPS, "tessera_core.h: the shift registers");
static void and_scan_input(uint32_t kind, uint32_t i, int32_t v)
{
    if (kind == AS_KEY)
        tessera_core_key(i, (uint32_t)v);
    else if (kind == AS_BUTTON)
        tessera_core_button(i, (uint32_t)v);
    else if (kind == AS_ENC_A && i == AS_DATA)
        tessera_core_data(v);
    else if (kind == AS_ENC_A)
        tessera_core_enc(i, v);
    else if (i == AS_DATA)
        tessera_core_data_push((uint32_t)v);
    else if (v)
        tessera_core_enc_push(i);
}
void tessera_core_scan(const uint8_t *raw) { and_scan_bits(raw); }
void tessera_core_scan_poll(void) { and_scan_poll(); }
void tessera_core_din_in(const uint8_t *p, uint32_t n)
{
    daisy_irq_off();                             /* (USB's notes go into the same queue) */
    while (n--) {
        if (*p >= 0x90u && *p < 0xA0u)
            daisy_input();                       /* (a note played: the start-up figure ends) */
        and_din_byte(*p++);
    }
    daisy_irq_on();
}
void tessera_core_din_put(const uint8_t *m) { and_din_put(m); }
uint32_t tessera_core_din_take(uint8_t *p, uint32_t max) { return and_din_take(p, max); }

/* the lights and the tracks' outputs (and_out.c), for main.cpp to send on */
uint32_t tessera_core_led_buttons(void) { return and_led_buttons(); }
const uint8_t *tessera_core_led_keys(void) { return and_led_keys(); }
uint32_t tessera_core_midi_take(uint8_t *out, uint32_t max) { return and_out_midi_take(out, max); }
int32_t tessera_core_cv_mv(uint32_t pair) { return and_out_cv(pair); }
uint32_t tessera_core_gate(uint32_t pair) { return (uint32_t)and_out_gate(pair); }
