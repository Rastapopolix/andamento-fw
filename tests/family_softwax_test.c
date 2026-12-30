/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Soft Wax on Andamento, at the board's 48 kHz: its own tempo, a MIDI clock's, and the pitch, on time (a 16th as long as the
 * tempo says, the needle a bar a turn) and in tune. Built with platform/family/softwax.c by and_tests' family job:
 *   cc tests/family_softwax_test.c platform/family/softwax.c (the includes of softwax.mk) -lm */
#include <stdio.h>
#include <math.h>
#include "../platform/family/fam.h"
#include "../platform/family/softwax.c"
/* (the host's flash, fam_core.c, not built here: as with no card, nothing kept; tests/family_save_test.c checks saving) */
int fam_flash_ok(void) { return 0; }
int fam_flash_read(uint32_t at, void *d, uint32_t n) { (void)at, (void)d, (void)n; return -1; }
int fam_flash_erase(uint32_t at) { (void)at; return -8; }
int fam_flash_prog(uint32_t at, const void *s, uint32_t n) { (void)at, (void)s, (void)n; return -8; }
void fam_flash_now(void) {}

static int bad;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "ok  " : "FAIL", what); bad += !c; }
static float L[32], R[32], tone[48000];
static uint32_t nt;
static void run(uint32_t frames)                /* the audio, the screen every 33 ms as the board's loop */
{
    static uint32_t draw;
    while (frames) {
        fam_block(L, R, 32);
        if (nt < 48000u) for (uint32_t i = 0; i < 32u && nt < 48000u; i++) tone[nt++] = L[i];
        frames = frames > 32u ? frames - 32u : 0u;
        if ((draw += 32u) >= 1600u) { draw = 0; (void)fam_draw(); }
    }
}
static float steps_a_second(uint32_t secs)      /* the groove's 16ths, counted at the audio's pace */
{
    uint32_t n = 0, was = sw_step_now(), f;
    for (f = 0; f < secs * 48000u; f += 32u) { run(32); if (sw_step_now() != was) { n++; was = sw_step_now(); } }
    return (float)n / (float)secs;
}
static uint32_t clk_due;                        /* the next clock's frame */
static void run_clocked(uint32_t frames, uint32_t every)   /* a MIDI clock, a pulse every `every` frames, from outside */
{
    uint32_t f;
    for (f = 0; f < frames; f += 32u) {
        while (wx_frames >= clk_due) { fam_midi_in(0x0Fu | 0xF8u << 8); clk_due += every; }
        run(32);
    }
}
int main(void)
{
    float s;
    char t[16];
    printf("== Soft Wax at 48 kHz: tempo, MIDI clock, pitch\n");
    ok(SR == 48000.0f && DR == 24000.0f && WX_SR == 48000u, "the engine at the board's rate");
    fam_boot(48000.f);
    run(48000);
    ok(sw_f16 == WX_BPM_F16 / 110u, "110 BPM at power-on: a 16th's frames");
    fam_btn(FAM_B_PLAY, 1), fam_btn(FAM_B_PLAY, 0);
    run(4800);
    s = steps_a_second(6);
    snprintf(t, sizeof t, "%.2f", (double)s);
    ok(fabsf(s - 110.f * 4.f / 60.f) < 0.2f, "PLAY at 110 BPM: 7.33 16ths a second");
    printf("     (%s a second, the screen says %s)\n", t, REC.tempo);
    ok(!strcmp(REC.tempo, "110"), "  the screen says 110");
    {                                           /* the needle: a bar a turn */
        uint32_t p0 = REC.pos, p1;
        run(48000 * 60 / 110 * 4 / 4);          /* (a beat) */
        p1 = REC.pos;
        ok((((p1 - p0) & 0xFFFFu) > 15000u) && (((p1 - p0) & 0xFFFFu) < 17800u), "the needle: a quarter turn a beat");
    }
    fam_btn(FAM_B_PLAY, 1), fam_btn(FAM_B_PLAY, 0);
    run(9600);

    /* a MIDI clock at 125 BPM (24 a beat: 20 ms, 960 frames), with Start: followed */
    clk_due = wx_frames;
    fam_midi_in(0x0Fu | 0xFAu << 8);
    run_clocked(48000 * 3, 960);
    ok(sw_sync != 0, "a MIDI clock: followed");
    snprintf(t, sizeof t, "%.2f", (double)((float)WX_BPM_F16 / (float)sw_f16));
    printf("     (the follower: %s BPM, the screen %s)\n", t, REC.tempo);
    ok(fabsf((float)WX_BPM_F16 / (float)sw_f16 - 125.f) < 0.5f, "  at its tempo, 125 BPM");
    {
        uint32_t n = 0, was = sw_step_now(), f;
        for (f = 0; f < 6u * 48000u; f += 32u) { run_clocked(32, 960); if (sw_step_now() != was) { n++; was = sw_step_now(); } }
        s = (float)n / 6.f;
        ok(fabsf(s - 125.f * 4.f / 60.f) < 0.25f, "  8.33 16ths a second");
    }
    fam_midi_in(0x0Fu | 0xFCu << 8);
    run(48000);

    /* pitch: the bass alone, A2 (110 Hz), its period from where it crosses zero */
    knob[K_BS_LEVEL] = 20;
    run(4800);
    nt = 0;
    sw_bass_note(45, 1.0f, (int)(1.0f * SR));
    run(48000);
    {
        int up = -1, last = -1, n = 0, i;
        for (i = 4800; i < 40000; i++) if (tone[i - 1] < 0.f && tone[i] >= 0.f) { if (up < 0) up = i; last = i; n++; }
        s = n > 1 ? 48000.f * (float)(n - 1) / (float)(last - up) : 0.f;
        snprintf(t, sizeof t, "%.2f", (double)s);
        printf("     (the bass: %s Hz)\n", t);
        ok(fabsf(s - 110.f) < 1.f, "the bass's A2 at 110 Hz");
    }
    puts(bad ? "FAILED" : "all passed");
    return bad != 0;
}
