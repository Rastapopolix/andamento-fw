// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Theo Dainis
// Andamento: Tessera on a Daisy Seed. libDaisy starts the board and the codec at 48 kHz in blocks of 32 frames,
// Tessera's control block, and each audio callback asks tessera_core.c for one block (the mix, the master bus, the
// texture engine, tracks 5..8). The main loop keeps Tessera's millisecond clock, scans the panel, sends tracks
// 5..8's MIDI and CV / gates, draws the two screens about 30 times a second, and blinks the Seed's LED, so a board that
// runs but stays silent says so. The Seed is a USB MIDI device: notes in, tracks 5..8 out, and the whole panel to and
// from the page in the browser (platform/andamento/and_link.c, web/andamento), so it plays with no parts on it.
//
// The parts on the pins below can be added one at a time: a part that isn't there reads as idle or hears nothing, so
// the same firmware runs on a bare Seed and on the full panel. None of it has run on a board yet (2026-12-25).
// Projects go on the SD card (card.cpp, on D1..D6). The board's rev A (the andamento repo, hardware/README.md,
// 2026-12-30): CV 1..4 on a DAC8565 and gates 1..4 on a 74HCT595, both on SPI6; 25 SK6812MINI-E lights on D17; the
// power-fail warning on the panel's chip 7 (board_out.h has the arithmetic of all four).
// Where things live (tessera_daisy.lds): the audio path's code in ITCM, its tables and state in DTCM, the rest
// of the data in the AXI SRAM, DMA buffers in RAM_D2_DMA, long buffers (later) in the SDRAM.
#include "daisy_seed.h"
#include "tessera_core.h"
#include "board_out.h"
#include "board_io.h"                    // the pins and the chips' drivers, shared with the bench test (platform/bench)
#include "and_card.h"                    // (card.cpp: CVCAL.TXT, the CV outputs' calibration)
#include "usbd_cdc.h"                    // libDaisy's USB class: usbd_mode (serial or MIDI), its state

static DaisySeed hw;
// The Seed's own LED (PC7), set up here and not through hw.SetLed: with a Daisy bootloader older than v6 (the web
// programmer still offers v5.4 first) hw.Init leaves its LED out, and SetLed then writes through a null pointer. On this
// chip that is address 0, ITCM, where the audio code lives.
static GPIO led;
static CpuLoadMeter load;               // the audio callback's share of the time: the first number to measure
// Its peak over the last second, 0..1, where a debugger (SWD) can watch it; also sent to the page in the browser
// once a second (load_report). Above about 0.8, a voice or an effect too many will soon click
volatile float tessera_core_load;

#ifndef BOARD_VOL
#define BOARD_VOL 0                      // 1: a VOL pot is wired to A0 (make BOARD_VOL=1). An open ADC pin wanders, so
#endif                                   // without one the volume stays the page's

// The screens (board_io.h has the bus): each set up and given the bring-up card, for a second: the panel's offset and
// orientation
static_assert(TESSERA_SCREEN_BYTES == BIO_SCREEN_BYTES && TESSERA_SCREEN_PAGE == BIO_SCREEN_PAGE
              && TESSERA_SCREEN_DIAL == BIO_SCREEN_DIAL, "board_io.h: the screens as tessera_core.h has them");

static void screens_start(void)
{
    screens_bus_start();
    for (uint32_t s = TESSERA_SCREEN_PAGE; s <= TESSERA_SCREEN_DIAL; s++) {
        screen_select(s);
        tessera_core_screen_init();
        tessera_core_testcard(screen_buf);
    }
}

// About 30 times a second: both screens drawn, the page's frame sent, and the dials' once that has gone
static void screens_run(uint32_t now)
{
    static uint32_t drawn;
    static bool dial;
    if (scr_busy)
        return;
    if (dial) {
        dial = false;
        screen_select(TESSERA_SCREEN_DIAL);
        tessera_core_screen(screen_buf, TESSERA_SCREEN_DIAL);
    } else if (now - drawn >= 33u) {
        drawn = now;
        tessera_core_draw();
        screen_select(TESSERA_SCREEN_PAGE);
        tessera_core_screen(screen_buf, TESSERA_SCREEN_PAGE);
        dial = true;
    }
}

// The fast memories, filled before anything uses them: libDaisy's startup copies .data and zeroes .bss, and
// nothing else. The symbols come from tessera_daisy.lds.
extern "C" uint32_t _sitcm_text[], _eitcm_text[], _litcm_text[];
extern "C" uint32_t _sdtcm_data[], _edtcm_data[], _ldtcm_data[];
extern "C" uint32_t _sdtcm_bss[], _edtcm_bss[];
extern "C" uint32_t _spool[], _epool[];
extern "C" uint32_t _ssdram_bss[], _esdram_bss[];

static void tessera_memory_init(void)
{
    // volatile: plain word copies, which the compiler can't turn into a memcpy (that one runs from QSPI, fine,
    // but this way the copy needs nothing that isn't there yet)
    volatile uint32_t *d = _sitcm_text;
    for (const uint32_t *s = _litcm_text; d < _eitcm_text;)
        *d++ = *s++;
    d = _sdtcm_data;
    for (const uint32_t *s = _ldtcm_data; d < _edtcm_data;)
        *d++ = *s++;
    for (d = _sdtcm_bss; d < _edtcm_bss;)
        *d++ = 0;
    for (d = _spool; d < _epool;)        // .pool in the D2 SRAM (tessera_daisy.lds): libDaisy zeroes only .bss
        *d++ = 0;
    __DSB();                             // the copies done before the first instruction is fetched from ITCM
    __ISB();
}

// MIDI on the jacks (board_io.h has the UART), from the timer: what came in to the core, what it has to send out
static void din_run(void)
{
    uint8_t rx[16], b;
    uint32_t n = din_read(rx);
    if (n)
        tessera_core_din_in(rx, n);
    while (din_room() && tessera_core_din_take(&b, 1))
        din_write(b);
}

// CV 1..4 and gates 1..4 (board_io.h talks to the DAC8565 and the 74HCT595 on SPI6), once a millisecond from the
// panel's timer, so a save to the card (tens of ms in the main loop) never makes a note late. Each output's
// calibration is the one the bench test (platform/bench) measured and saved on the card as CVCAL.TXT, read once at
// power-on (cv_cal_load); with no card, no file, or a line in it that isn't right, that output keeps the nominal circuit's.
static bo_cal_t cv_cal[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};
// Which outputs the card's file calibrated, a bit each (bit 0 = CV 1), where a debugger (SWD) can see it
volatile uint32_t tessera_cv_cal_found;

// Before the panel's timer starts (it reads cv_cal), so no note goes out half with the old numbers. A card that is put
// in later isn't read for it: the calibration belongs to the board, and the board is calibrated before it is played
static void cv_cal_load(void)
{
    char text[512];                      // (the bench's file is about 180 bytes; card.cpp copies through its own buffer)
    int32_t n = and_card_hw_mount() ? and_card_hw_get("CVCAL.TXT", (uint8_t *)text, sizeof text) : -1;
    if (n > 0)
        tessera_cv_cal_found = bo_cal_parse(text, (uint32_t)n, cv_cal);
}

static void outputs_send(void)           // from the timer
{
    int32_t mv[BO_CV_PAIRS];
    uint32_t gate[BO_CV_PAIRS];
    uint8_t words[12];
    if (!out_on)
        return;
    for (uint32_t p = 0; p < BO_CV_PAIRS; p++) {
        mv[p] = tessera_core_cv_mv(p);
        gate[p] = tessera_core_gate(p);
    }
    bo_dac_frame(mv, cv_cal, words);
    for (uint32_t i = 0; i < BO_CV_PAIRS; i++)
        dac_send(&words[3 * i]);
    gates_send(bo_gate_byte(gate, 0, 0)); // (CLOCK OUT and the VCF's mode: nothing sends them yet)
}

// The panel (board_io.h reads the shift registers), once a millisecond from TIM5 with MIDI and the outputs.
// The power-fail warning comes in with the panel (chip 7, input G: board_out.h). The timer only notes it; the main loop
// saves (tessera_core_power_warn), with about half a second of the supercap's charge to do it in
static bo_pf_t pfail;
static volatile bool pfail_now, pfail_warned;

static_assert(TESSERA_SCAN_BYTES == BIO_SCAN_BYTES, "board_io.h: the panel's chips");

static void panel_scan(void)
{
    uint8_t raw[TESSERA_SCAN_BYTES];
    panel_read(raw);
    tessera_core_scan(raw);
    if (bo_pf_scan(&pfail, raw, TESSERA_SCAN_BYTES))
        pfail_now = true;
    pfail_warned = pfail.warned != 0;
}

static void timer_1ms(void *)
{
    panel_scan();
    din_run();
    outputs_send();
}

#if BOARD_VOL
static void volume_start(void)
{
    AdcChannelConfig c;
    c.InitSingle(seed::A0);
    hw.adc.Init(&c, 1);
    hw.adc.Start();
}
static void volume_read(void)            // 0..1023; a step of 3 or more, so the pot's noise doesn't move it
{
    static int32_t was = -100;
    static float f;
    f += (hw.adc.GetFloat(0) * 1023.0f - f) * 0.05f;
    int32_t v = (int32_t)(f + 0.5f);
    if (v - was >= 3 || was - v >= 3) {
        was = v;
        tessera_core_volume((uint32_t)v);
    }
}
#endif

// USB MIDI, by libDaisy's USB driver directly. Its MidiUsbHandler would do for notes, but it writes a message into the
// buffer the last one may still be leaving from, and before a computer has set the Seed up it writes through a null
// pointer: on this chip that is address 0, ITCM, where the audio code lives. So: only when set up, only when free.
extern "C" USBD_HandleTypeDef hUsbDeviceFS;
static UsbHandle usb;
static uint8_t usb_midi[64][4];          // tracks 5..8's messages for USB, as its packets
static uint32_t usb_midi_w, usb_midi_r;

static void usb_in(uint8_t *p, uint32_t *n) { tessera_core_usb_in(p, *n); }   // (from the USB interrupt)

static void usb_start(void)
{
    usbd_mode = USBD_MODE_MIDI;          // the Seed shows up as a MIDI device, not a serial port
    usb.Init(UsbHandle::FS_INTERNAL);
    System::Delay(10);
    usb.SetReceiveCallback(usb_in, UsbHandle::FS_INTERNAL);
}

static bool usb_free(void)               // a computer there, and the last buffer gone
{
    const USBD_CDC_HandleTypeDef *c = (const USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    return hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED && c && c->TxState == 0;
}

static void usb_midi_put(const uint8_t *m)
{
    if (usb_midi_w - usb_midi_r >= 64)
        return;
    uint8_t *q = usb_midi[usb_midi_w++ % 64];
    q[0] = m[0] >> 4;                    // (the packet's code: for 3-byte messages, the status' high half)
    q[1] = m[0];
    q[2] = m[1];
    q[3] = m[2];
}

// One buffer at a time: the notes first, then what the page is owed. When nothing on the computer reads the port the
// buffer never leaves; the notes waiting behind it are then dropped, so they don't all come out at once later.
static void usb_send(uint32_t now)
{
    static uint8_t buf[TESSERA_USB_BYTES];
    static uint32_t free_at;
    uint32_t n = 0;
    if (!usb_free()) {
        if (now - free_at > 200u)
            usb_midi_r = usb_midi_w;
        return;
    }
    free_at = now;
    while (usb_midi_r != usb_midi_w && n + 4 <= sizeof buf) {
        for (uint32_t k = 0; k < 4; k++)
            buf[n + k] = usb_midi[usb_midi_r % 64][k];
        usb_midi_r++;
        n += 4;
    }
    if (!n)
        n = tessera_core_usb_next(buf);
    if (n)
        usb.TransmitInternal(buf, n);
}

// Tracks 5..8's MIDI, from the main loop: TRS on the UART (din_run) and USB MIDI (usb_send). The ring holds 3-byte
// messages; those for USB wait in usb_midi.
static void midi_send(void)
{
    uint8_t midi[16 * 3];
    uint32_t n = tessera_core_midi_take(midi, 16);
    for (uint32_t i = 0; i < n; i++) {
        usb_midi_put(&midi[3 * i]);
        tessera_core_din_put(&midi[3 * i]);
    }
}

// The lights (board_io.h sends a frame): one every 20 ms, from the main loop (a frame late during a save is nothing)
static void lights_run(uint32_t now, bool dark, bool at_once)
{
    static uint32_t sent;
    uint8_t grb[3 * BO_LIGHTS];
    if (!at_once && now - sent < 20u)
        return;
    sent = now;
    if (dark)
        bo_lights(nullptr, 0, 0, grb);
    else
        bo_lights(tessera_core_led_keys(), tessera_core_led_buttons(), BO_LIGHT_LEVEL, grb);
    lights_send(grb);
}

// Once a second, for the page: the audio callback's load, average and peak, in percent. Starts the peak over for the
// next second.
static void load_report(void)
{
    float avg = load.GetAvgCpuLoad(), peak = load.GetMaxCpuLoad();
    tessera_core_load = peak;
    tessera_core_load_set((uint32_t)(avg * 100.0f + 0.5f), (uint32_t)(peak * 100.0f + 0.5f));
    load.Reset();
}

static void sdram_clear(void)            // after hw.Init, which starts the SDRAM: DSY_SDRAM_BSS starts at zero
{
    for (volatile uint32_t *d = _ssdram_bss; d < _esdram_bss;)
        *d++ = 0;
}

// The audio callback: libDaisy's DMA interrupt, every 32 frames (0.67 ms at 48 kHz). It runs from QSPI itself (it
// is short), and calls into ITCM for the rest. The block is on the stack, in DTCM.
static void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    (void)in;
    load.OnBlockStart();
    int32_t q15[2 * TESSERA_CORE_BLOCK]; // (mix_block clips to Q15 already: the float stays in -1..1)
    for (size_t i = 0; i < size; i += TESSERA_CORE_BLOCK) {
        tessera_core_block(q15);
        for (size_t k = 0; k < TESSERA_CORE_BLOCK && i + k < size; k++) {
            out[0][i + k] = (float)q15[2 * k] * (1.0f / 32768.0f);       // Q15 -> -1..1
            out[1][i + k] = (float)q15[2 * k + 1] * (1.0f / 32768.0f);
        }
    }
    load.OnBlockEnd();
}

int main(void)
{
    tessera_memory_init();               // first: ITCM and DTCM, before any of Tessera's code runs
    hw.Init(true);                       // true: the CPU at its full 480 MHz
    led.Init(Pin(PORTC, 7), GPIO::Mode::OUTPUT);
    sdram_clear();                       // (the texture engine's capture lives there: and_texture.c)
    outputs_start();                     // first of the parts: the gates low, CV at 0 V
    usb_start();
    hw.SetAudioBlockSize(TESSERA_CORE_BLOCK);
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    load.Init(hw.AudioSampleRate(), hw.AudioBlockSize());
    lights_start();
    tessera_core_init();
    cv_cal_load();                       // (the card's first use: LAST.TSP waits for the main loop)
    screens_start();
    din_start();
    panel_start(timer_1ms);              // (its timer runs MIDI and the outputs too)
#if BOARD_VOL
    volume_start();
#endif
    hw.StartAudio(AudioCallback);

    uint32_t last = System::GetNow(), reported = last, start = last;
    for (;;) {
        uint32_t now = System::GetNow();
        while (last != now) {            // Tessera's clock, one tick a millisecond, and what runs with it
            tessera_core_tick_ms();
            tessera_core_panel_poll();   // (the page's knobs and keys)
            tessera_core_scan_poll();    // (its own)
#if BOARD_VOL
            volume_read();
#endif
            midi_send();
            last++;
        }
        if (pfail_now) {                 // the 5 V is going: LAST.TSP now (if AUTOSAVE is on), the lights dark
            pfail_now = false;
            lights_run(now, true, true);
            tessera_core_power_warn();
        }
        lights_run(now, pfail_warned, false);
        if (now - start >= 1000u && !pfail_warned)   // (the bring-up card stays for a second; no frames while the
            screens_run(now);                        // power goes: the screens are on the side that goes dark)
        if (now - reported >= 1000u) {
            reported = now;
            load_report();
        }
        usb_send(now);
        tessera_core_card_poll();        // (a save or load asked for, the autosave: can take tens of ms; the audio, the
                                         // panel's timer and USB go on under it, and the clock above catches up)
        led.Write((now / 500u) & 1u);    // alive: a slow blink
    }
}
