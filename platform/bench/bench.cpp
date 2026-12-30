// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Theo Dainis
// Andamento's bench test: a small firmware for bringing up the board a part at a time, on a breadboard or the rev A
// boards. No instrument in it (no Tessera core): it talks to each part with the firmware's own drivers (platform/daisy/
// board_io.h) and says what it sees in words, over the Seed's USB as a serial port, so a fault is the wiring's or the
// part's, never the music's. Type a letter and Enter in a serial terminal (README.md here: which one, the steps, and
// CHECKLIST.md, what to check). Every part is optional: one that isn't wired reads as idle or hears nothing.
//
//   the screens        the firmware's bring-up card on each, or every pixel lit (the screens' worst current)
//   the panel          each of the 64 inputs by name as it changes, each encoder's detents, bounce
//   audio              a 1 kHz sine at -12 or 0 dBFS, either side; the inputs' peak levels (the Seed's levels: measure)
//   MIDI               what comes in, in words; a note a second out; a loop test (OUT wired to IN)
//   gates, CV          each output on its own; CV in volts; the two-point calibration of each output, saved on the card
//   lights             one at a time, in the chain's order and colours
//   SD card            mounted, listed, 1 MB written, read back and timed
//   VOL, CV in         the ADC in volts; clock in and gate in, their edges and rate
//   power-fail         the warning line, and how long the supercap holds the Seed (a log on the card)
#include "daisy_seed.h"
#include "fatfs.h"
#include "usbd_cdc.h"                    // libDaisy's USB class: its state (is the last buffer gone)
#include <stdarg.h>
#include "board_out.h"
#include "board_io.h"
#include "bench.h"

extern "C" void bench_screen_init(void);
extern "C" void bench_screen_on(uint32_t on);
extern "C" void bench_screen_card(uint8_t *buf, uint32_t dial);
extern "C" void bench_screen_fill(uint8_t *buf, uint32_t level);

static DaisySeed hw;
static GPIO led;                         // PC7, by hand (main.cpp says why)

// ------------------------------------------------------------------------------------------------ the console ---
// The Seed as a USB serial port (CDC). What it says goes into a ring and out in pieces of up to 512 bytes, one at a
// time, from the main loop; with no terminal reading, the ring is dropped after half a second. What is typed comes in
// from the USB interrupt into a ring of its own; the main loop echoes it and acts on each line.
extern "C" USBD_HandleTypeDef hUsbDeviceFS;
static UsbHandle usb;
static char tx_ring[8192];
static uint32_t tx_w, tx_r;
static uint8_t tx_buf[512];
static volatile uint8_t rx_ring[256];
static volatile uint32_t rx_w;
static uint32_t rx_r;

static void usb_rx(uint8_t *p, uint32_t *n)   // (the USB interrupt)
{
    for (uint32_t i = 0; i < *n; i++)
        rx_ring[rx_w++ % sizeof rx_ring] = p[i];
}

static void put(char c)
{
    if (tx_w - tx_r < sizeof tx_ring)
        tx_ring[tx_w++ % sizeof tx_ring] = c;
}

static void say(const char *fmt, ...)   // printf, with \n as the terminal's \r\n
{
    char b[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    for (const char *s = b; *s; s++) {
        if (*s == '\n')
            put('\r');
        put(*s);
    }
}

static void usb_flush(uint32_t now)
{
    static uint32_t free_at;
    const USBD_CDC_HandleTypeDef *c = (const USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;
    if (hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED || !c || c->TxState) {
        if (now - free_at > 500u)
            tx_r = tx_w;
        return;
    }
    free_at = now;
    uint32_t n = 0;
    while (tx_r != tx_w && n < sizeof tx_buf)
        tx_buf[n++] = (uint8_t)tx_ring[tx_r++ % sizeof tx_ring];
    if (n)
        usb.TransmitInternal(tx_buf, n);
}

static void say_wait(void)              // everything said so far, out before a long job (the SD card's)
{
    for (uint32_t t = System::GetNow(); tx_r != tx_w && System::GetNow() - t < 300u;)
        usb_flush(System::GetNow());
}

static const char *fx(int64_t micro, uint32_t d)   // millionths as text, in one of 8 buffers (8 to a line)
{
    static char b[8][24];
    static uint32_t k;
    return bench_fixed(micro, d, b[k++ % 8u], sizeof b[0]);
}

// ---------------------------------------------------------------------------------- the 1 ms timer: the panel ---
// TIM5 (board_io.h panel_start), as in the firmware: the shift registers read, each input followed. A switch counts
// once it has held 3 scans (the firmware's AS_HOLD); the flips before that are its bounce, counted. The encoders by the
// firmware's decoder (bench.h). What changed goes into a ring for the main loop to say. MIDI's bytes move here too.
struct ev_t {
    uint8_t kind, i;                     // EV_*, the input or the encoder
    int8_t v;                            // down 1 / up 0, or a detent's -1 / +1
    uint8_t bounce;                      // flips before a switch settled
};
enum { EV_SWITCH, EV_DETENT, EV_PFAIL };
static ev_t ev_ring[128];
static volatile uint32_t ev_w;
static uint32_t ev_r;
static uint8_t sw_state[BENCH_SCAN_BITS], sw_hold[BENCH_SCAN_BITS], sw_flips[BENCH_SCAN_BITS], sw_raw[BENCH_SCAN_BITS];
static bench_enc_t enc[BENCH_ENCS];
static volatile uint8_t scan_last[BIO_SCAN_BYTES];
static volatile uint32_t scans;
static bo_pf_t pfail;
static bool sw_started;

static uint8_t din_in[256], din_out[256];
static volatile uint32_t din_in_w, din_out_r;
static uint32_t din_in_r, din_out_w;

static void ev_put(uint32_t kind, uint32_t i, int32_t v, uint32_t bounce)
{
    if (ev_w - ev_r >= sizeof ev_ring / sizeof ev_ring[0])
        return;
    ev_t &e = ev_ring[ev_w % (sizeof ev_ring / sizeof ev_ring[0])];
    e.kind = (uint8_t)kind, e.i = (uint8_t)i, e.v = (int8_t)v, e.bounce = (uint8_t)(bounce > 255u ? 255u : bounce);
    __DMB();
    ev_w++;
}

static bool is_enc_contact(uint32_t i)   // an encoder's A or B (followed by the decoder, not as a switch)
{
    for (uint32_t e = 0; e < BENCH_ENCS; e++)
        if (i == BENCH_ENC_AT[e] || i == BENCH_ENC_AT[e] + 1u)
            return true;
    return false;
}

static void timer_1ms(void *)
{
    uint8_t raw[BIO_SCAN_BYTES], rx[16];
    panel_read(raw);
    for (uint32_t i = 0; i < BIO_SCAN_BYTES; i++)
        scan_last[i] = raw[i];
    scans++;
    uint32_t all = 0;
    for (uint32_t i = 0; i < BIO_SCAN_BYTES; i++)
        all |= raw[i];
    if (all) {                           // (all low: the data line stuck, said by the main loop)
        for (uint32_t i = 0; i < BENCH_SCAN_BITS; i++) {
            uint32_t c = bench_closed(raw, i);
            if (!sw_started)
                sw_state[i] = sw_raw[i] = (uint8_t)c;
            if (is_enc_contact(i))
                continue;
            if (c != sw_raw[i])
                sw_flips[i]++, sw_raw[i] = (uint8_t)c;
            if (c == sw_state[i])
                sw_hold[i] = 0;
            else if (++sw_hold[i] >= 3u) {
                sw_state[i] = (uint8_t)c, sw_hold[i] = 0;
                ev_put(EV_SWITCH, i, (int32_t)c, sw_flips[i] ? sw_flips[i] - 1u : 0u);
                sw_flips[i] = 0;
            }
        }
        for (uint32_t e = 0; e < BENCH_ENCS; e++) {
            int d = bench_enc_feed(&enc[e], bench_closed(raw, BENCH_ENC_AT[e]), bench_closed(raw, BENCH_ENC_AT[e] + 1u));
            if (d && sw_started)
                ev_put(EV_DETENT, e, d, 0);
        }
        sw_started = true;
        if (bo_pf_scan(&pfail, raw, BIO_SCAN_BYTES))
            ev_put(EV_PFAIL, 0, 1, 0);
    }
    uint32_t n = din_read(rx);
    for (uint32_t i = 0; i < n; i++)
        if (din_in_w - din_in_r < sizeof din_in)
            din_in[din_in_w++ % sizeof din_in] = rx[i];
    while (din_out_r != din_out_w && din_room())
        din_write(din_out[din_out_r++ % sizeof din_out]);
}

static void din_send(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (din_out_w - din_out_r < sizeof din_out)
            din_out[din_out_w++ % sizeof din_out] = p[i];
}

// ------------------------------------------------------------------- clock in, gate in: their edges (EXTI) ---
// Both inputs are inverted by their transistor: a rising edge at the jack is a falling one at the pin. Counted by the
// pins' interrupts, so a 1 ms trigger isn't missed between two scans.
struct edge_t {
    volatile uint32_t n, at, gap;        // edges, the time of the last (ms), the time between the last two
};
static edge_t clk_in, gate_in;

static void edge(edge_t &e)
{
    uint32_t now = System::GetNow();
    if (e.n)
        e.gap = now - e.at;
    e.at = now;
    e.n++;
}
extern "C" void EXTI9_5_IRQHandler(void)    // PA6: clock in (D19)
{
    if (__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_6)) {
        __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_6);
        edge(clk_in);
    }
}
extern "C" void EXTI1_IRQHandler(void)      // PA1: gate in (D24)
{
    if (__HAL_GPIO_EXTI_GET_IT(GPIO_PIN_1)) {
        __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_1);
        edge(gate_in);
    }
}

static void edges_start(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef g = {};
    g.Pin = GPIO_PIN_6 | GPIO_PIN_1;
    g.Mode = GPIO_MODE_IT_FALLING;
    g.Pull = GPIO_PULLUP;                // (the board has its own pull-up; this one holds a bare pin quiet)
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOA, &g);
    HAL_NVIC_SetPriority(EXTI9_5_IRQn, 15, 0);
    HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
    HAL_NVIC_SetPriority(EXTI1_IRQn, 15, 0);
    HAL_NVIC_EnableIRQ(EXTI1_IRQn);
}

// --------------------------------------------------------------------------------------------------- audio ---
// The codec at 48 kHz, 32 frames a block, as the firmware. The output: silence, or a 1 kHz sine at -12 or 0 dBFS on
// either side or both (to measure the Seed's output level: 0 dBFS is its largest swing), or the inputs passed through.
// The inputs' peaks are kept for the meter in every mode.
enum { AU_OFF, AU_SINE, AU_LEFT, AU_RIGHT, AU_FULL, AU_THRU, AU_MODES };
static volatile uint32_t au_mode;
static volatile float in_peak[2], out_peak[2];
static float au_phase;

static void AudioCallback(AudioHandle::InputBuffer in, AudioHandle::OutputBuffer out, size_t size)
{
    const float step = 2.0f * 3.14159265f * 1000.0f / 48000.0f;
    uint32_t m = au_mode;
    float amp = m == AU_FULL ? 0.999f : 0.2512f;   // 0 dBFS, or -12
    float pi0 = in_peak[0], pi1 = in_peak[1], po0 = out_peak[0], po1 = out_peak[1];
    for (size_t i = 0; i < size; i++) {
        float l = 0.0f, r = 0.0f, s;
        float a = fabsf(in[0][i]), b = fabsf(in[1][i]);
        pi0 = a > pi0 ? a : pi0, pi1 = b > pi1 ? b : pi1;
        if (m == AU_THRU)
            l = in[0][i], r = in[1][i];
        else if (m != AU_OFF) {
            s = amp * sinf(au_phase);
            au_phase += step;
            if (au_phase > 6.28318531f)
                au_phase -= 6.28318531f;
            l = m == AU_RIGHT ? 0.0f : s;
            r = m == AU_LEFT ? 0.0f : s;
        }
        out[0][i] = l, out[1][i] = r;
        po0 = fabsf(l) > po0 ? fabsf(l) : po0, po1 = fabsf(r) > po1 ? fabsf(r) : po1;
    }
    in_peak[0] = pi0, in_peak[1] = pi1, out_peak[0] = po0, out_peak[1] = po1;
}

static void say_db(const char *what, float p)
{
    int32_t d = bench_db10(p);
    if (d <= -1200)
        say("%s  silent", what);
    else
        say("%s %6s dBFS%s", what, fx((int64_t)d * 100000, 1), p >= 0.999f ? " CLIP" : "");
}

// ---------------------------------------------------------------------------------------------- gates, CV ---
// From the main loop here (the firmware writes them from its timer; nothing else in the bench uses SPI6). The CV is
// kept as codes, so the calibration can send a code exactly; volts go through the calibration (nominal until measured).
static uint8_t gate_byte;
static uint32_t cv_code[BO_CV_PAIRS];
static bo_cal_t cal[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};
static bool cal_done[BO_CV_PAIRS];

static void cv_send(void)
{
    for (uint32_t i = 0; i < BO_CV_PAIRS; i++) {
        uint32_t w = bo_dac_word(i, cv_code[i], i == BO_CV_PAIRS - 1u);
        uint8_t b[3] = {(uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w};
        dac_send(b);
    }
}

static void cv_volts(uint32_t ch, int32_t mv)
{
    cv_code[ch] = bo_cv_code(mv, &cal[ch]);
    cv_send();
}

static const char *const GATE_PIN[8] = {"15", "1", "2", "3", "4", "5", "6", "7"};   // the 595's QA..QH
static const char *const GATE_NAME[8] = {"GATE 1", "GATE 2", "GATE 3", "GATE 4", "CLOCK OUT", "VCF MODE QF",
                                         "VCF MODE QG", "VCF MODE QH"};

// ------------------------------------------------------------------------------------------------- lights ---
static void lights_all(uint32_t r, uint32_t g, uint32_t b, int32_t only)   // every light (or only one) in one colour
{
    uint8_t grb[3 * BO_LIGHTS];
    for (uint32_t i = 0; i < BO_LIGHTS; i++) {
        bool on = only < 0 || (uint32_t)only == i;
        grb[3 * i] = on ? (uint8_t)g : 0, grb[3 * i + 1] = on ? (uint8_t)r : 0, grb[3 * i + 2] = on ? (uint8_t)b : 0;
    }
    lights_send(grb);
}

// ------------------------------------------------------------------------------------------------ the card ---
static SdmmcHandler sd;
static FatFSInterface fsi;
static FIL file;
static DIR dir;
static FILINFO info;
static uint8_t sd_buf[4096] __attribute__((aligned(32)));   // (.bss is the AXI SRAM, which the SD's DMA reaches)
static bool sd_started, sd_mounted;

static const char *sd_path(const char *p)
{
    static char b[64];
    snprintf(b, sizeof b, "%s%s", fsi.GetSDPath(), p);
    return b;
}

static bool sd_mount(void)
{
    if (sd_mounted)
        return true;
    if (!sd_started) {
        SdmmcHandler::Config c;
        c.Defaults();
        c.speed = SdmmcHandler::Speed::STANDARD;   // 25 MHz, as the firmware (card.cpp)
        if (sd.Init(c) != SdmmcHandler::Result::OK || fsi.Init(FatFSInterface::Config::MEDIA_SD) != FatFSInterface::OK)
            return false;
        sd_started = true;
    } else
        sd.Reset();
    sd_mounted = f_mount(&fsi.GetSDFileSystem(), fsi.GetSDPath(), 1) == FR_OK;
    return sd_mounted;
}

static void sd_list(const char *path)
{
    if (f_opendir(&dir, sd_path(path)) != FR_OK) {
        say("  %s: none\n", path);
        return;
    }
    say("  %s:\n", path);
    uint32_t n = 0;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        if (n++ < 20u)
            say("    %-24s %s%lu B\n", info.fname, info.fattrib & AM_DIR ? "(folder) " : "", (unsigned long)info.fsize);
    }
    if (n > 20u)
        say("    .. and %lu more\n", (unsigned long)(n - 20u));
    f_closedir(&dir);
}

static void sd_test(void)
{
    say("SD card: mounting (SDMMC1 on D1..D6, 4 bits, 25 MHz)\n");
    say_wait();
    uint32_t t0 = System::GetNow();
    if (!sd_mount()) {
        say("  NO CARD: it didn't answer. Check: 3.3 V at the socket, the pull-ups (about 47k) on DAT0..3 and CMD,\n"
            "  D6 to CLK, a FAT32 card (as a computer formats it). Then d again.\n");
        sd_mounted = false;
        return;
    }
    say("  mounted in %lu ms\n", (unsigned long)(System::GetNow() - t0));
    DWORD clusters;
    FATFS *fs;
    if (f_getfree(fsi.GetSDPath(), &clusters, &fs) == FR_OK) {
        uint64_t total = (uint64_t)(fs->n_fatent - 2u) * fs->csize * 512u, freeb = (uint64_t)clusters * fs->csize * 512u;
        say("  %s, %lu MB, %lu MB free\n", fs->fs_type == FS_FAT32 ? "FAT32" : "FAT",
            (unsigned long)(total >> 20), (unsigned long)(freeb >> 20));
    }
    sd_list("");
    sd_list("PROJECTS");
    say("  writing BENCH.TMP, 1 MB in 4 KB pieces..\n");
    say_wait();
    UINT bw, br;
    uint32_t worst = 0, ok = 1;
    t0 = System::GetNow();
    if (f_open(&file, sd_path("BENCH.TMP"), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        say("  can't make the file (the card locked, or full?)\n");
        sd_mounted = false;
        return;
    }
    for (uint32_t k = 0; ok && k < 256u; k++) {
        for (uint32_t i = 0; i < sizeof sd_buf; i++)
            sd_buf[i] = (uint8_t)(i * 7u + k);
        uint32_t t = System::GetNow();
        ok = f_write(&file, sd_buf, sizeof sd_buf, &bw) == FR_OK && bw == sizeof sd_buf;
        t = System::GetNow() - t;
        worst = t > worst ? t : worst;
    }
    ok = f_close(&file) == FR_OK && ok;
    uint32_t tw = System::GetNow() - t0;
    say("  written in %lu ms (%lu KB/s), the slowest piece %lu ms%s\n", (unsigned long)tw,
        (unsigned long)(tw ? 1024000u / tw : 0u), (unsigned long)worst, ok ? "" : ": FAILED");
    if (!ok) {
        sd_mounted = false;
        return;
    }
    say_wait();
    t0 = System::GetNow();
    uint32_t bad = 0;
    ok = f_open(&file, sd_path("BENCH.TMP"), FA_READ) == FR_OK;
    for (uint32_t k = 0; ok && k < 256u; k++) {
        ok = f_read(&file, sd_buf, sizeof sd_buf, &br) == FR_OK && br == sizeof sd_buf;
        for (uint32_t i = 0; ok && i < sizeof sd_buf; i++)
            bad += sd_buf[i] != (uint8_t)(i * 7u + k);
    }
    f_close(&file);
    uint32_t tr = System::GetNow() - t0;
    say("  read back in %lu ms (%lu KB/s): %s\n", (unsigned long)tr, (unsigned long)(tr ? 1024000u / tr : 0u),
        !ok ? "READ FAILED" : bad ? "BYTES WRONG (wiring: a data line, or too long wires at 25 MHz)" : "every byte right");
    if (bad)
        say("  %lu bytes wrong\n", (unsigned long)bad);
    f_unlink(sd_path("BENCH.TMP"));
    say("  BENCH.TMP removed. A project is about 10 to 60 KB: at these speeds a save takes %lu to %lu ms.\n",
        (unsigned long)(tw * 10u / 1024u), (unsigned long)(tw * 60u / 1024u + 1u));
}

// the calibration on the card: CVCAL.TXT, a line an output ("CV1 <code at 0 V> <codes a volt>"), for the firmware to
// read once it does (until then, its numbers go in by hand: cv_cal in platform/daisy/main.cpp)
static void cal_save(void)
{
    char line[96];
    UINT bw;
    if (!sd_mount()) {
        say("  no card: the numbers are above, to copy by hand\n");
        return;
    }
    if (f_open(&file, sd_path("CVCAL.TXT"), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        say("  can't write CVCAL.TXT\n");
        sd_mounted = false;
        return;
    }
    for (uint32_t i = 0; i < BO_CV_PAIRS; i++) {
        int n = snprintf(line, sizeof line, "CV%lu %s %s%s\n", (unsigned long)(i + 1u),
                         fx((int64_t)(cal[i].zero * 1e6f), 3), fx((int64_t)(cal[i].per_v * 1000.0f) * 1000, 3),
                         cal_done[i] ? "" : " (nominal: not measured)");
        f_write(&file, line, (UINT)n, &bw);
    }
    f_close(&file);
    say("  saved CVCAL.TXT on the card\n");
}

// --------------------------------------------------------------------------- power-fail: the hold-up's log ---
// Armed (f), the card's HOLDUP.TXT is open; at the warning, a line every 10 ms (the time since the warning), each
// pushed to the card at once. When the supercap runs out the last line written is how long the Seed lasted.
static bool hold_armed, hold_running;
static uint32_t hold_t0, hold_next;

static void hold_arm(void)
{
    if (!sd_mount() || f_open(&file, sd_path("HOLDUP.TXT"), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        say("  no card: the hold-up can't be logged (the warning is still watched)\n");
        sd_mounted = false;
        return;
    }
    hold_armed = true;
    say("  armed: HOLDUP.TXT is open. Now pull the USB-C lead (or turn the board off) and wait 5 s;\n"
        "  power up again, then f 1 to read how long the Seed kept going.\n");
}

static void hold_run(uint32_t now)
{
    char line[40];
    UINT bw;
    if (!hold_running || now < hold_next)
        return;
    hold_next = now + 10u;
    int n = snprintf(line, sizeof line, "%lu ms\n", (unsigned long)(now - hold_t0));
    f_write(&file, line, (UINT)n, &bw);
    f_sync(&file);
    if (now - hold_t0 > 5000u) {         // still here: the power came back (or never went)
        hold_running = hold_armed = false;
        f_close(&file);
        say("  5 s after the warning and still running: the 5 V came back, or the warning was false\n");
    }
}

static void hold_read(void)
{
    char last[40] = "", line[40];
    uint32_t lines = 0, n = 0;
    UINT br;
    if (!sd_mount() || f_open(&file, sd_path("HOLDUP.TXT"), FA_READ) != FR_OK) {
        say("  no HOLDUP.TXT on the card (arm it with f first)\n");
        return;
    }
    char c;
    while (f_read(&file, &c, 1, &br) == FR_OK && br == 1) {
        if (c == '\n') {
            line[n] = 0;
            memcpy(last, line, n + 1u);
            n = 0;
            lines++;
        } else if (n + 1u < sizeof line)
            line[n++] = c;
    }
    f_close(&file);
    if (!lines)
        say("  HOLDUP.TXT is empty: no warning came (PFAIL_N never went low), or the Seed stopped at once\n");
    else
        say("  the last line: %s after the warning (%lu lines). The plan wants about 500 ms; autosave needs\n"
            "  the save's time (d measures it) well inside that.\n", last, (unsigned long)lines);
}

// -------------------------------------------------------------------------------------------- the commands ---
enum { W_NONE, W_PANEL, W_MIDI, W_METER, W_ADC, W_EDGES, W_PFAIL };
static uint32_t watch;                   // what is said as it changes, until another command
static uint32_t walk, walk_at, walk_ch;  // a walk (gates, lights, CV octaves): which, the next step, the output
enum { WK_NONE, WK_GATES, WK_LIGHTS, WK_OCTAVES, WK_MIDI_NOTE, WK_LOOP };
static uint32_t walk_i;
static uint32_t cal_ch, cal_stage;       // the calibration: the output, 0 none / 1 at 1 V / 2 at 9 V
static int32_t cal_u1;
static uint32_t cal_c1, cal_c2;
static uint32_t loop_sent, loop_got, loop_bad;
static bench_midi_t midi_words;
static bool adc_on;

static void help(void)
{
    say("\nANDAMENTO BENCH TEST (platform/bench). Type a letter, numbers after it if any, then Enter.\n"
        "  h          this list                         i      the Seed: version, uptime\n"
        "  x          stop: sound, outputs, lights off, nothing watched\n"
        "  s          screens: the bring-up card on both  s 1 / s 2  every pixel lit on the page / dial screen\n"
        "             s 3 both lit (the most current)    s 0    both off\n"
        "  p          panel: each input as it changes, encoders' detents (turn, press, see the names)\n"
        "  a 1        audio: 1 kHz at -12 dBFS, both     a 2 / a 3  left only / right only\n"
        "  a 4        1 kHz at 0 dBFS (full scale)       a 5    inputs to outputs, with the meter\n"
        "  a          the meter: the inputs' peaks       a 0    silence\n"
        "  m          MIDI in, in words                  m 1    a note a second on MIDI OUT (ch 1, C4)\n"
        "  m 2        loop test: wire MIDI OUT to MIDI IN first\n"
        "  g          gates: walk 1, 2, 3, 4, CLOCK OUT  g N    output N on alone (1..4 gates, 5 CLOCK OUT,\n"
        "             g 0  all low                              6..8 the VCF board's mode bits)\n"
        "  c N V      CV out N (1..4) at V volts         c N    output N in octaves, 0 to 10 V, 2 s each\n"
        "  c 0        all four at 0 V\n"
        "  k N        calibrate CV out N, then r <volts> twice (your meter's readings)   w  save CVCAL.TXT\n"
        "  l          lights: one at a time, in order    l 1..4 all red / green / blue / white (dim)   l 0 off\n"
        "  d          SD card: mount, list, 1 MB write and read, timed\n"
        "  v          VOL pot and CV IN, in volts\n"
        "  t          CLOCK IN and GATE IN: edges, the time between\n"
        "  f          power-fail: watch the warning, log the hold-up on the card   f 1  read the log\n\n");
}

static const char *board_name(void)
{
    switch (hw.CheckBoardVersion()) {
    case DaisySeed::BoardVersion::DAISY_SEED: return "Daisy Seed rev 4 (AK4556 codec)";
    case DaisySeed::BoardVersion::DAISY_SEED_1_1: return "Daisy Seed 1.1 (WM8731 codec)";
    case DaisySeed::BoardVersion::DAISY_SEED_2_DFM: return "Daisy Seed 2 DFM (PCM3060 codec)";
    case DaisySeed::BoardVersion::DAISY_SEED_1_2: return "Daisy Seed 1.2 (PCM3060 codec)";
    case DaisySeed::BoardVersion::DAISY_SEED_3: return "Daisy Seed3 (TAC5242 codec)";
    }
    return "unknown";
}

static void stop_all(void)
{
    watch = W_NONE;
    walk = WK_NONE;
    au_mode = AU_OFF;
    gate_byte = 0;
    gates_send(0);
    for (uint32_t i = 0; i < BO_CV_PAIRS; i++)
        cv_code[i] = bo_cv_code(0, &cal[i]);
    cv_send();
    lights_all(0, 0, 0, -1);
    cal_stage = 0;
}

static void screens_do(int32_t n, uint32_t nargs)
{
    for (uint32_t s = 0; s < 2u; s++) {
        screen_select(s);
        if (!nargs)
            bench_screen_card(screen_buf, s), bench_screen_on(1);
        else if (n == 0)
            bench_screen_on(0);
        else if (n == 3 || (uint32_t)n == s + 1u)
            bench_screen_fill(screen_buf, 15), bench_screen_on(1);
        else
            bench_screen_fill(screen_buf, 0), bench_screen_on(1);
        screen_wait();
    }
    if (!nargs)
        say("screens: the bring-up card on both. Look for the border all round (a missing edge: the column\n"
            "offset), TL TR BL BR the right way (mirrored: the remap), 16 steps of brightness, and the name\n"
            "(PAGE or DIAL) on the screen its chip-select reaches (D7 page, D28 dial). Nothing at all: RESET (D0),\n"
            "D/C (D9), the 3.3 V regulator, BS0 / BS1 to ground.\n");
    else if (n == 0)
        say("screens off\n");
    else
        say("screens: every pixel lit on %s. Measure the screens' supply current now (the worst case, about\n"
            "360 mA a screen at 3.3 V): the regulator should stay cool and at 3.3 V.\n",
            n == 3 ? "both" : n == 1 ? "the page screen" : "the dial screen");
}

static void command(const char *line)
{
    int64_t a[BENCH_ARGS];
    uint32_t na;
    int c = bench_parse(line, a, &na);
    int32_t n = na ? (int32_t)(a[0] / 1000000) : -1;
    bool whole = na && a[0] % 1000000 == 0;
    if (c != 'r')
        walk = c == 'x' || c == 'g' || c == 'l' || c == 'c' || c == 'm' ? WK_NONE : walk;
    switch (c) {
    case 0:
    case 'h': help(); break;
    case 'i':
        say("%s, CPU at %lu MHz, up %lu s, bench test built %s\n", board_name(),
            (unsigned long)(System::GetSysClkFreq() / 1000000u), (unsigned long)(System::GetNow() / 1000u), __DATE__);
        say("panel: %lu scans so far (1 a millisecond)\n", (unsigned long)scans);
        break;
    case 'x': stop_all(); say("stopped: silence, gates low, CV 0 V, lights off\n"); break;
    case 's': screens_do(n, na); break;
    case 'p': {
        watch = W_PANEL;
        uint32_t all = 0, closed = 0;
        for (uint32_t i = 0; i < BIO_SCAN_BYTES; i++)
            all |= scan_last[i];
        say("panel: watching. Press each button and key, turn and press each encoder.\n");
        if (!all)
            say("  every input reads pressed: the data line (D27) is stuck low. Check chip 1's QH (pin 9) reaches D27,\n"
                "  and the 74HC165s have 3.3 V on pin 16 and ground on pin 8.\n");
        else {
            for (uint32_t i = 0; i < BENCH_SCAN_BITS; i++)
                if (bench_closed((const uint8_t *)scan_last, i) && !is_enc_contact(i)) {
                    char w[16];
                    bench_where(i, w, sizeof w);
                    if (closed++ < 8u)
                        say("  held now: %s (%s)\n", BENCH_SCAN_NAME[i], w);
                }
            if (closed > 8u)
                say("  .. %lu held in all: an input with no pull-up, or a chip's SH/LD or CLK not wired\n", (unsigned long)closed);
        }
        break;
    }
    case 'a':
        if (!na) {
            watch = W_METER;
            say("meter: the inputs' peaks, 4 a second. Feed a sine, raise it until CLIP: that level at the Seed's\n"
                "pin is its input's full scale.\n");
        } else if (whole && n >= 0 && n < AU_MODES) {
            au_mode = (uint32_t)n;
            static const char *const AU[AU_MODES] = {
                "silence", "1 kHz at -12 dBFS, both sides", "1 kHz at -12 dBFS, left only", "1 kHz at -12 dBFS, right only",
                "1 kHz at 0 dBFS (full scale), both: measure the peak-to-peak volts at the Seed's pins 18 and 19",
                "the inputs to the outputs, with the meter"};
            say("audio: %s\n", AU[n]);
            if (n == AU_THRU)
                watch = W_METER;
        } else
            say("a 0..5\n");
        break;
    case 'm':
        if (!na) {
            watch = W_MIDI;
            say("MIDI in: watching (TRS into the H11L1, then D14). Play something.\n");
        } else if (n == 1) {
            walk = WK_MIDI_NOTE, walk_at = 0, walk_i = 0, watch = W_MIDI;
            say("MIDI out: C4 on channel 1, half a second on, half off (D13). A synth on the jack should play it.\n");
        } else if (n == 2) {
            walk = WK_LOOP, walk_at = 0, walk_i = 0, loop_sent = loop_got = loop_bad = 0;
            din_in_r = din_in_w;
            say("MIDI loop: 100 notes out, each should come back in. Wired OUT to IN?\n");
        } else
            say("m, m 1 or m 2\n");
        break;
    case 'g':
        if (!na) {
            walk = WK_GATES, walk_at = 0, walk_i = 0;
            say("gates: one at a time, half a second each: GATE 1 2 3 4, CLOCK OUT. 0 V off, about 10 V on.\n");
        } else if (whole && n == 0) {
            gate_byte = 0, gates_send(0);
            say("gates: all low\n");
        } else if (whole && n >= 1 && n <= 8) {
            gate_byte = (uint8_t)(1u << (n - 1));
            gates_send(gate_byte);
            say("gates: %s on (the 595's output Q%c, pin %s), the rest low\n", GATE_NAME[n - 1], 'A' + n - 1,
                GATE_PIN[n - 1]);
        } else
            say("g, g 0, g 1..8\n");
        break;
    case 'c':
        if (na == 1 && whole && n == 0) {
            for (uint32_t i = 0; i < BO_CV_PAIRS; i++)
                cv_code[i] = bo_cv_code(0, &cal[i]);
            cv_send();
            say("CV: all four at 0 V\n");
        } else if (na >= 1 && whole && n >= 1 && n <= 4 && na == 1) {
            walk = WK_OCTAVES, walk_at = 0, walk_i = 0, walk_ch = (uint32_t)n - 1u;
            say("CV %ld: 0 V, 1 V .. 10 V, 2 s each (an oscillator on it plays C2 up in octaves)\n", (long)n);
        } else if (na == 2 && whole && n >= 1 && n <= 4 && a[1] >= 0 && a[1] <= 10400000) {
            cv_volts((uint32_t)n - 1u, (int32_t)(a[1] / 1000));
            say("CV %ld: %s V (code %lu, %s calibration)\n", (long)n, fx(a[1], 3), (unsigned long)cv_code[n - 1],
                cal_done[n - 1] ? "measured" : "nominal");
        } else
            say("c N V (N 1..4, V 0..10.4), c N, c 0\n");
        break;
    case 'k':
        if (na == 1 && whole && n >= 1 && n <= 4) {
            const bo_cal_t nom = BO_CAL_NOMINAL;
            cal_ch = (uint32_t)n - 1u, cal_stage = 1;
            cal_c1 = bo_cv_code(BENCH_CAL_LO_MV, &nom), cal_c2 = bo_cv_code(BENCH_CAL_HI_MV, &nom);
            cv_code[cal_ch] = cal_c1, cv_send();
            say("calibrate CV %ld: it is at about 1 V now (code %lu). Measure it at the jack, with a module's input\n"
                "plugged in or not as you'll play it, then type r and the reading in volts, e.g. r 1.0012\n",
                (long)n, (unsigned long)cal_c1);
        } else
            say("k 1..4\n");
        break;
    case 'r':
        if (!cal_stage || na != 1) {
            say("r <volts> follows k N\n");
        } else if (cal_stage == 1) {
            cal_u1 = (int32_t)a[0], cal_stage = 2;
            cv_code[cal_ch] = cal_c2, cv_send();
            say("  1 V point: %s V. Now about 9 V (code %lu): measure, then r <volts>\n", fx(a[0], 4), (unsigned long)cal_c2);
        } else {
            bo_cal_t k;
            cal_stage = 0;
            if (!bench_cal_fit(cal_c1, cal_u1, cal_c2, (int32_t)a[0], &k)) {
                say("  those readings can't be right (more than 10 %% off the circuit's scale, or the wrong way round):\n"
                    "  check the x 4.16 stage's resistors and the DAC's 2.5 V reference (pin VREFH), then k %lu again\n",
                    (unsigned long)(cal_ch + 1u));
                break;
            }
            cal[cal_ch] = k, cal_done[cal_ch] = true;
            const bo_cal_t nom = BO_CAL_NOMINAL;
            say("  CV %lu: %s codes a volt (nominal %s), %s at 0 V. Saved here until power-off; w puts all four\n"
                "  on the card. For the firmware now: cv_cal[%lu] = {%sf, %sf} in platform/daisy/main.cpp\n",
                (unsigned long)(cal_ch + 1u), fx((int64_t)(k.per_v * 1000.0f) * 1000, 2),
                fx((int64_t)(nom.per_v * 1000.0f) * 1000, 2), fx((int64_t)(k.zero * 1e6f), 2), (unsigned long)cal_ch,
                fx((int64_t)(k.zero * 1e6f), 3), fx((int64_t)(k.per_v * 1000.0f) * 1000, 3));
            cv_volts(cal_ch, 1000);
            say("  check: CV %lu is at 1.000 V by the new numbers now; c %lu 5 for 5 V\n", (unsigned long)(cal_ch + 1u),
                (unsigned long)(cal_ch + 1u));
        }
        break;
    case 'w': cal_save(); break;
    case 'l':
        if (!na) {
            walk = WK_LIGHTS, walk_at = 0, walk_i = 0;
            say("lights: one at a time, 0.4 s each, red then green then blue then white rounds. Each one says its name.\n");
        } else if (whole && n >= 0 && n <= 4) {
            static const uint8_t RGB[5][3] = {{0, 0, 0}, {48, 0, 0}, {0, 48, 0}, {0, 0, 48}, {40, 40, 40}};
            lights_all(RGB[n][0], RGB[n][1], RGB[n][2], -1);
            say(n ? "lights: all one colour, dim (about 120 mA for the chain): every one the same colour?\n" : "lights off\n");
        } else
            say("l, l 0..4\n");
        break;
    case 'd': sd_test(); break;
    case 'v':
        watch = W_ADC;
        say("VOL (D15) and CV IN (D16), twice a second. Turn VOL end to end: 0 to 3.3 V. CV IN: -5 V at the jack\n"
            "reads 3.3 V at the pin, +5 V reads 0 (the stage inverts).\n");
        break;
    case 't':
        watch = W_EDGES;
        clk_in.n = gate_in.n = 0;
        say("CLOCK IN (D19) and GATE IN (D24): their rising edges at the jack, twice a second. Patch a clock in.\n");
        break;
    case 'f':
        if (na && n == 1)
            hold_read();
        else {
            watch = W_PFAIL;
            say("power-fail: PFAIL_N is %s (it comes in on chip 7, input G).\n",
                bench_closed((const uint8_t *)scan_last, 6u * 8u + 6u) ? "LOW: the warning, now" : "high: no warning");
            hold_arm();
        }
        break;
    default: say("? (h for the list)\n"); break;
    }
}

// -------------------------------------------------------------------------- what is watched, and the walks ---
static void say_events(void)
{
    char w[16], m[48];
    while (ev_r != ev_w) {
        ev_t e = ev_ring[ev_r % (sizeof ev_ring / sizeof ev_ring[0])];
        ev_r++;
        if (e.kind == EV_PFAIL) {
            if (hold_armed && !hold_running)
                hold_running = true, hold_t0 = hold_next = System::GetNow();
            if (watch == W_PFAIL || watch == W_PANEL)
                say("POWER-FAIL warning (PFAIL_N low for 3 ms)%s\n", hold_running ? ": logging to HOLDUP.TXT" : "");
            continue;
        }
        if (watch != W_PANEL)
            continue;
        if (e.kind == EV_SWITCH) {
            bench_where(e.i, w, sizeof w);
            m[0] = 0;
            if (e.bounce)
                snprintf(m, sizeof m, ", bounced %u", (unsigned)e.bounce);
            say("%-12s %-4s (%s%s)\n", BENCH_SCAN_NAME[e.i], e.v ? "down" : "up", w, m);
        } else {
            bench_where(BENCH_ENC_AT[e.i], w, sizeof w);
            say("%-12s %s1   total %ld%s\n", BENCH_ENC_NAME[e.i], e.v > 0 ? "+" : "-", (long)enc[e.i].total,
                enc[e.i].bad ? "   (A and B jumped together: wiring, or a bad contact)" : "");
            enc[e.i].bad = 0;
        }
    }
}

static void say_midi_in(void)
{
    char s[64];
    while (din_in_r != din_in_w) {
        uint8_t b = din_in[din_in_r++ % sizeof din_in];
        if (walk == WK_LOOP) {           // the loop test: 90 n 64, n = 0..99, in order
            uint32_t k = loop_got % 3u, want = k == 0 ? 0x90u : k == 1 ? loop_got / 3u % 100u : 64u;
            loop_bad += b != want;
            loop_got++;
            continue;
        }
        if (watch == W_MIDI && bench_midi_byte(&midi_words, b, s, sizeof s) && !(b == 0xF8 || b == 0xFE))
            say("MIDI in: %s\n", s);
    }
}

static void walks(uint32_t now)
{
    if (walk == WK_NONE || now < walk_at)
        return;
    switch (walk) {
    case WK_GATES:
        gate_byte = (uint8_t)(1u << (walk_i % 5u));
        gates_send(gate_byte);
        say("  %s\n", GATE_NAME[walk_i % 5u]);
        walk_at = now + 500u;
        break;
    case WK_LIGHTS: {
        static const uint8_t RGB[4][3] = {{64, 0, 0}, {0, 64, 0}, {0, 0, 64}, {48, 48, 48}};
        uint32_t i = walk_i % BO_LIGHTS, k = walk_i / BO_LIGHTS % 4u;
        lights_all(RGB[k][0], RGB[k][1], RGB[k][2], (int32_t)i);
        static const char *const COLOUR[4] = {"red", "green", "blue", "white"};
        say("  %2lu %-6s %s\n", (unsigned long)(i + 1u), BENCH_LIGHT_NAME[i], COLOUR[k]);
        walk_at = now + 400u;
        break;
    }
    case WK_OCTAVES: {
        uint32_t v = walk_i % 11u;
        cv_volts(walk_ch, (int32_t)v * 1000);
        say("  CV %lu: %lu V (code %lu)\n", (unsigned long)(walk_ch + 1u), (unsigned long)v, (unsigned long)cv_code[walk_ch]);
        walk_at = now + 2000u;
        break;
    }
    case WK_MIDI_NOTE: {
        static const uint8_t on[3] = {0x90, 60, 100}, off[3] = {0x80, 60, 0};
        din_send(walk_i & 1u ? off : on, 3);
        walk_at = now + 500u;
        break;
    }
    case WK_LOOP:
        if (loop_sent < 100u) {
            uint8_t msg[3] = {0x90, (uint8_t)loop_sent, 64};
            din_send(msg, 3);
            loop_sent++;
            walk_at = now + 2u;          // (3 bytes take 1 ms at 31,250 baud)
            walk_i--;
        } else if (walk_i > 300u) {      // (half a second after the last)
            walk = WK_NONE;
            if (loop_got == 300u && !loop_bad)
                say("  MIDI loop: all 100 came back, every byte right\n");
            else if (!loop_got)
                say("  MIDI loop: nothing came back. OUT: D13, the 33 and 10 ohm resistors, tip and ring (the A/B\n"
                    "  switch). IN: the H11L1's supply (3.3 V), its output to D14, the diode bridge.\n");
            else
                say("  MIDI loop: %lu of 300 bytes back, %lu wrong: a loose wire, or the optocoupler too slow\n"
                    "  (its pull-up)\n", (unsigned long)loop_got, (unsigned long)loop_bad);
        } else
            walk_at = now + 2u;
        break;
    }
    walk_i++;
}

static void watches(uint32_t now)
{
    static uint32_t next;
    if (now < next)
        return;
    switch (watch) {
    case W_METER: {
        float p0 = in_peak[0], p1 = in_peak[1];
        in_peak[0] = in_peak[1] = 0.0f;
        say_db("in L", p0);
        say_db("   in R", p1);
        say("\n");
        next = now + 250u;
        break;
    }
    case W_ADC: {
        if (!adc_on) {
            AdcChannelConfig c[2];
            c[0].InitSingle(PIN_VOL);
            c[1].InitSingle(PIN_CV_IN);
            hw.adc.Init(c, 2);
            hw.adc.Start();
            adc_on = true;
        }
        int64_t vol = (int64_t)(hw.adc.GetFloat(0) * 3.3e6f), cvp = (int64_t)(hw.adc.GetFloat(1) * 3.3e6f);
        int64_t jack = 5000000 - cvp * 10 / 33 * 10;   // (3.3 V at the pin is -5 V at the jack, 0 V is +5 V)
        say("VOL %s V (%3lu %%)   CV IN pin %s V = %s V at the jack\n", fx(vol, 2), (unsigned long)(vol / 33000),
            fx(cvp, 2), fx(jack, 2));
        next = now + 500u;
        break;
    }
    case W_EDGES:
        say("CLOCK IN %lu edges%s%s ms   GATE IN %lu edges%s%s ms\n", (unsigned long)clk_in.n,
            clk_in.n > 1u ? ", every " : "", clk_in.n > 1u ? fx((int64_t)clk_in.gap * 1000000, 0) : "",
            (unsigned long)gate_in.n, gate_in.n > 1u ? ", every " : "", gate_in.n > 1u ? fx((int64_t)gate_in.gap * 1000000, 0) : "");
        next = now + 500u;
        break;
    default: break;
    }
}

// ------------------------------------------------------------------------------------------------- start ---
int main(void)
{
    hw.Init(true);                       // the CPU at 480 MHz
    led.Init(Pin(PORTC, 7), GPIO::Mode::OUTPUT);
    outputs_start();                     // first: the gates low, CV at 0 V (board_io.h)
    usbd_mode = USBD_MODE_CDC;           // a serial port (the firmware is a MIDI device instead)
    usb.Init(UsbHandle::FS_INTERNAL);
    System::Delay(10);
    usb.SetReceiveCallback(usb_rx, UsbHandle::FS_INTERNAL);
    lights_start();
    lights_all(0, 0, 0, -1);
    screens_bus_start();
    for (uint32_t s = 0; s < 2u; s++) {
        screen_select(s);
        bench_screen_init();
        bench_screen_card(screen_buf, s);
        bench_screen_on(1);
    }
    din_start();
    edges_start();
    panel_start(timer_1ms);
    hw.SetAudioBlockSize(32);
    hw.SetAudioSampleRate(SaiHandle::Config::SampleRate::SAI_48KHZ);
    hw.StartAudio(AudioCallback);

    char line[64];
    uint32_t len = 0, banner = 2000;
    for (;;) {
        uint32_t now = System::GetNow();
        if (banner && now >= banner) {   // (a terminal already open sees it; one opened later gets it with Enter)
            banner = 0;
            say("\nAndamento bench test. %s. Press Enter for the list.\n", board_name());
        }
        while (rx_r != rx_w) {
            char c = (char)rx_ring[rx_r++ % sizeof rx_ring];
            if (c == '\r' || c == '\n') {
                if (c == '\n' && !len && rx_r > 1 && rx_ring[(rx_r - 2u) % sizeof rx_ring] == '\r')
                    continue;            // (\r\n: one Enter)
                say("\n");
                line[len] = 0;
                command(line);
                len = 0;
            } else if ((c == 8 || c == 127) && len) {
                len--;
                say("\b \b");
            } else if (c >= ' ' && len + 1u < sizeof line) {
                line[len++] = c;
                put(c);                  // (the echo: most terminals don't show what is typed)
            }
        }
        say_events();
        say_midi_in();
        walks(now);
        watches(now);
        hold_run(now);
        usb_flush(now);
        led.Write((now / 500u) & 1u);   // alive: a slow blink
    }
}
