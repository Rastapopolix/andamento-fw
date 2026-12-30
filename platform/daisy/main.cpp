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
#include "usbd_cdc.h"                    // libDaisy's USB class: usbd_mode (serial or MIDI), its state

using namespace daisy;

static DaisySeed hw;
// The Seed's own LED (PC7), set up here and not through hw.SetLed: with a Daisy bootloader older than v6 (the web
// programmer still offers v5.4 first) hw.Init leaves its LED out, and SetLed then writes through a null pointer. On this
// chip that is address 0, ITCM, where the audio code lives.
static GPIO led;
static CpuLoadMeter load;               // the audio callback's share of the time: the first number to measure
// Its peak over the last second, 0..1, where a debugger (SWD) can watch it; also sent to the page in the browser
// once a second (load_report). Above about 0.8, a voice or an effect too many will soon click
volatile float tessera_core_load;

// The pins (the andamento repo's hardware/README.md, rev A; tessera-notes andamento/BREADBOARD.md for the breadboard).
// Kept for what isn't written yet: D11 / D12 I2C (ii), D29 / D30 the USB host port, D16 the CV input, D19 the clock
// input, D24 the gate input. D1..D6 are the SD card's (card.cpp)
static constexpr Pin PIN_SCR_SCK = seed::D8, PIN_SCR_MOSI = seed::D10;   // SPI1, both screens
static constexpr Pin PIN_SCR_DC = seed::D9, PIN_SCR_RST = seed::D0;      // .. shared too
static constexpr Pin PIN_SCR_CS_PAGE = seed::D7, PIN_SCR_CS_DIAL = seed::D28;
static constexpr Pin PIN_SR_LOAD = seed::D25, PIN_SR_CLK = seed::D26, PIN_SR_DATA = seed::D27;   // the 74HC165s
static constexpr Pin PIN_MIDI_TX = seed::D13, PIN_MIDI_RX = seed::D14;   // USART1
static constexpr Pin PIN_OUT_SCK = seed::D22, PIN_OUT_MOSI = seed::D18;  // SPI6: the CV DAC and the gates' 74HCT595
static constexpr Pin PIN_DAC_CS = seed::D23, PIN_GATE_LATCH = seed::D20, PIN_VCF_CS = seed::D21;
static constexpr Pin PIN_LIGHTS = seed::D17;    // the SK6812 chain: PB1, TIM3 channel 4 (AF2)
#ifndef BOARD_VOL
#define BOARD_VOL 0                      // 1: a VOL pot is wired to A0 (make BOARD_VOL=1). An open ADC pin wanders, so
#endif                                   // without one the volume stays the page's

// The screens: the yellow NHD-2.7-12864WDY3 (SSD1322) in 4-wire SPI, mode 0. tessera_core.c draws and packs a frame;
// and_spi_cmd and and_spi_data are all it needs from the board. One packed frame, in memory the SPI's DMA can read (not
// cached), serves both screens in turn. The clock: SPI1 runs from PLL2 P at 25 MHz, / 4 = 6.25 MHz (the SSD1322 takes
// 10; breadboard wires like less), so a frame takes 10.5 ms and both fit in the 33 ms between draws. The frame goes by
// DMA and the main loop carries on; whoever talks to the screens next waits for it (screen_wait).
static uint8_t DMA_BUFFER_MEM_SECTION screen_buf[TESSERA_SCREEN_BYTES];
static SpiHandle scr_spi;
static GPIO scr_dc, scr_rst, scr_cs[2];
static volatile bool scr_busy;           // a frame is on its way

static void screen_sent(void *, SpiHandle::Result) { scr_busy = false; }

static void screen_wait(void)            // never for good: a transfer that doesn't end must not stop the instrument
{
    for (uint32_t t = System::GetNow(); scr_busy && System::GetNow() - t < 50u;) {}
    scr_busy = false;
}

static void screen_select(uint32_t screen)
{
    screen_wait();                       // (the last frame's chip-select stays low until its last bit is out)
    scr_cs[TESSERA_SCREEN_PAGE].Write(screen != TESSERA_SCREEN_PAGE);
    scr_cs[TESSERA_SCREEN_DIAL].Write(screen != TESSERA_SCREEN_DIAL);
}

extern "C" void and_spi_cmd(uint8_t c)
{
    screen_wait();
    scr_dc.Write(false);
    scr_spi.BlockingTransmit(&c, 1, 10);
}

extern "C" void and_spi_data(const uint8_t *p, uint32_t n)
{
    screen_wait();
    scr_dc.Write(true);
    if (p == screen_buf) {               // a frame: by DMA
        scr_busy = true;
        if (scr_spi.DmaTransmit(screen_buf, n, nullptr, screen_sent, nullptr) != SpiHandle::Result::OK)
            scr_busy = false;
    } else
        scr_spi.BlockingTransmit(const_cast<uint8_t *>(p), n, 10);
}

static void screens_start(void)          // the bus, the reset both share, then each screen set up with the bring-up card
{
    SpiHandle::Config c;
    c.periph = SpiHandle::Config::Peripheral::SPI_1;
    c.mode = SpiHandle::Config::Mode::MASTER;
    c.direction = SpiHandle::Config::Direction::TWO_LINES_TX_ONLY;
    c.nss = SpiHandle::Config::NSS::SOFT;
    c.baud_prescaler = SpiHandle::Config::BaudPrescaler::PS_4;
    c.pin_config.sclk = PIN_SCR_SCK;
    c.pin_config.mosi = PIN_SCR_MOSI;
    c.pin_config.miso = Pin();
    c.pin_config.nss = Pin();
    scr_cs[TESSERA_SCREEN_PAGE].Init(PIN_SCR_CS_PAGE, GPIO::Mode::OUTPUT);
    scr_cs[TESSERA_SCREEN_DIAL].Init(PIN_SCR_CS_DIAL, GPIO::Mode::OUTPUT);
    scr_cs[TESSERA_SCREEN_PAGE].Write(true);
    scr_cs[TESSERA_SCREEN_DIAL].Write(true);
    scr_dc.Init(PIN_SCR_DC, GPIO::Mode::OUTPUT);
    scr_rst.Init(PIN_SCR_RST, GPIO::Mode::OUTPUT);
    scr_spi.Init(c);
    scr_rst.Write(false);                // Newhaven asks for 200 us low and 200 us after
    System::Delay(2);
    scr_rst.Write(true);
    System::Delay(2);
    for (uint32_t s = TESSERA_SCREEN_PAGE; s <= TESSERA_SCREEN_DIAL; s++) {
        screen_select(s);
        tessera_core_screen_init();
        tessera_core_testcard(screen_buf);   // for a second: the panel's offset and orientation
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

// MIDI on the jacks: USART1 at 31,250 baud. libDaisy sets it up; the bytes then go through the chip's own 16-byte FIFOs,
// emptied and filled once a millisecond (3 bytes' time) by the panel's timer. Not libDaisy's DMA (read 2026-12-25, at
// 1289a00): a DmaTransmit while its listener runs is queued behind the listener, which never ends, and the next one
// waits for that queue for good; and one framing error (a cable pulled out) stops its listener.
static UartHandler din;
static bool din_on;

static void din_run(void)                // from the timer
{
    uint8_t rx[16];
    uint32_t n = 0, sr;
    if (!din_on)
        return;
    while (n < sizeof rx && ((sr = USART1->ISR) & USART_ISR_RXNE_RXFNE)) {
        uint8_t b = (uint8_t)USART1->RDR;
        if (!(sr & (USART_ISR_FE | USART_ISR_NE)))   // (a byte that came in broken is left out)
            rx[n++] = b;
    }
    USART1->ICR = USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF;
    if (n)
        tessera_core_din_in(rx, n);
    while (USART1->ISR & USART_ISR_TXE_TXFNF) {
        uint8_t b;
        if (!tessera_core_din_take(&b, 1))
            break;
        USART1->TDR = b;
    }
}

static void din_start(void)
{
    UartHandler::Config c;
    c.periph = UartHandler::Config::Peripheral::USART_1;
    c.mode = UartHandler::Config::Mode::TX_RX;
    c.pin_config.tx = PIN_MIDI_TX;
    c.pin_config.rx = PIN_MIDI_RX;
    if (din.Init(c) != UartHandler::Result::OK)      // (31,250 baud, 8N1: the defaults)
        return;
    // the line rests high: held there with nothing wired, or an open pin would hear notes in the noise. libDaisy sets
    // the pin up with no pull; D14 is PB7
    GPIOB->PUPDR = (GPIOB->PUPDR & ~(3u << 14)) | (1u << 14);
    USART1->CR1 &= ~USART_CR1_UE;        // (the FIFOs can only be switched on with the port off)
    USART1->CR1 |= USART_CR1_FIFOEN;
    USART1->CR1 |= USART_CR1_UE;
    din_on = true;
}

// CV 1..4 and gates 1..4, once a millisecond from the panel's timer, so a save to the card (tens of ms in the main loop)
// never makes a note late. Both chips are on SPI6, written here a register at a time (its own short loops, no HAL: this
// is an interrupt, and the waits are bounded). They want different clock phases: the DAC8565 takes a bit on the falling
// edge (mode 1), the 74HCT595 on the rising (mode 0), so CPHA changes between the two while the port is off. The clock
// rests low in both, so the change makes no edge. The 595 shifts the DAC's bits too, but its outputs change only at
// the latch, by when the last 8 bits in are its own. SPI6 runs from PCLK4 (120 MHz) / 16 = 7.5 MHz: 13 bytes in about
// 20 us. The calibration is the nominal circuit's until the board test kit measures each output (two points each).
static GPIO dac_cs, gate_latch, vcf_cs;
static SpiHandle out_spi;
static bool out_on;
static bo_cal_t cv_cal[BO_CV_PAIRS] = {BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL, BO_CAL_NOMINAL};

static bool out_wait(uint32_t flag)      // never for good: about 100 us at most
{
    for (uint32_t i = 0; i < 20000u; i++)
        if (SPI6->SR & flag)
            return true;
    return false;
}

static void out_xfer(const uint8_t *p, uint32_t n, bool falling)
{
    SPI6->CFG2 = falling ? SPI6->CFG2 | SPI_CFG2_CPHA : SPI6->CFG2 & ~SPI_CFG2_CPHA;   // (the port is off here)
    MODIFY_REG(SPI6->CR2, SPI_CR2_TSIZE, n);
    SPI6->CR1 |= SPI_CR1_SPE;
    SPI6->CR1 |= SPI_CR1_CSTART;
    for (uint32_t i = 0; i < n; i++) {
        if (!out_wait(SPI_SR_TXP))
            break;
        *(volatile uint8_t *)&SPI6->TXDR = p[i];
    }
    out_wait(SPI_SR_EOT);
    SPI6->IFCR = SPI_IFCR_EOTC | SPI_IFCR_TXTFC;
    SPI6->CR1 &= ~SPI_CR1_SPE;
}

static inline void out_settle(void)      // about 200 ns: the DAC's SYNC high between words (130 ns), the latch's pulse
{                                        // (20 ns at 5 V); a GPIO write alone can be shorter than either
    for (volatile uint32_t i = 0; i < 24u; i++) {}
}

static void dac_send(const uint8_t *w)   // one 24-bit word, its own SYNC (chip-select) low around it
{
    dac_cs.Write(false);
    out_xfer(w, 3, true);
    dac_cs.Write(true);
    out_settle();
}

static void gates_send(uint8_t b)
{
    out_xfer(&b, 1, false);
    out_settle();
    gate_latch.Write(true);              // (the 595 copies its shift register to its outputs on this rise)
    out_settle();
    gate_latch.Write(false);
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

// First thing at boot, before the audio: the 595 wakes up holding anything, so its gates go low at once; the DAC wakes
// at 0 V (its RSTSEL is tied low) and its reference is switched to always on
static void outputs_start(void)
{
    dac_cs.Init(PIN_DAC_CS, GPIO::Mode::OUTPUT);
    dac_cs.Write(true);
    vcf_cs.Init(PIN_VCF_CS, GPIO::Mode::OUTPUT);   // (the VCF board's own DAC: not on rev A's first build)
    vcf_cs.Write(true);
    gate_latch.Init(PIN_GATE_LATCH, GPIO::Mode::OUTPUT);
    gate_latch.Write(false);
    SpiHandle::Config c;
    c.periph = SpiHandle::Config::Peripheral::SPI_6;
    c.mode = SpiHandle::Config::Mode::MASTER;
    c.direction = SpiHandle::Config::Direction::TWO_LINES_TX_ONLY;
    c.nss = SpiHandle::Config::NSS::SOFT;
    c.baud_prescaler = SpiHandle::Config::BaudPrescaler::PS_16;
    c.clock_polarity = SpiHandle::Config::ClockPolarity::LOW;
    c.clock_phase = SpiHandle::Config::ClockPhase::ONE_EDGE;
    c.datasize = 8;
    c.pin_config.sclk = PIN_OUT_SCK;
    c.pin_config.mosi = PIN_OUT_MOSI;
    c.pin_config.miso = Pin();
    c.pin_config.nss = Pin();
    if (out_spi.Init(c) != SpiHandle::Result::OK)
        return;
    SPI6->CR1 &= ~SPI_CR1_SPE;           // (HAL leaves it off; each transfer turns it on and off)
    gates_send(0);
    static const uint8_t ref_on[3] = {BO_DAC_REF_ON >> 16, (BO_DAC_REF_ON >> 8) & 0xFF, BO_DAC_REF_ON & 0xFF};
    dac_send(ref_on);
    out_on = true;
}

// The panel: 74HC165s in a chain (platform/andamento/and_scan.c has the order), read once a millisecond from TIM5, so
// drawing never costs a detent. The timer has the lowest priority: the audio interrupts it. LOAD low takes all the
// inputs at once; then DATA holds the first bit, and each rise of CLK brings the next. With nothing wired DATA is pulled
// up, which reads as nothing pressed.
static GPIO sr_load, sr_clk, sr_data;
static TimerHandle panel_tim;

static inline void sr_settle(void)       // a 74HC165 at 3.3 V needs under 100 ns; with these wires, 100 to 200
{
    for (volatile uint32_t i = 0; i < 12u; i++) {}
}

// The power-fail warning comes in with the panel (chip 7, input G: board_out.h). The timer only notes it; the main loop
// saves (tessera_core_power_warn), with about half a second of the supercap's charge to do it in
static bo_pf_t pfail;
static volatile bool pfail_now, pfail_warned;

static void panel_scan(void)
{
    uint8_t raw[TESSERA_SCAN_BYTES];
    sr_load.Write(false);
    sr_settle();
    sr_load.Write(true);
    sr_settle();
    for (uint32_t i = 0; i < TESSERA_SCAN_BYTES; i++) {
        uint32_t b = 0;
        for (uint32_t k = 0; k < 8u; k++) {
            b = b << 1 | (sr_data.Read() ? 1u : 0u);
            sr_clk.Write(true);
            sr_settle();
            sr_clk.Write(false);
            sr_settle();
        }
        raw[i] = (uint8_t)b;
    }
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

static void panel_start(void)
{
    sr_load.Init(PIN_SR_LOAD, GPIO::Mode::OUTPUT);
    sr_clk.Init(PIN_SR_CLK, GPIO::Mode::OUTPUT);
    sr_data.Init(PIN_SR_DATA, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);
    sr_load.Write(true);
    sr_clk.Write(false);
    TimerHandle::Config c;
    c.periph = TimerHandle::Config::Peripheral::TIM_5;
    c.enable_irq = true;
    panel_tim.Init(c);
    panel_tim.SetPeriod(panel_tim.GetFreq() / 1000u - 1u);
    panel_tim.SetCallback(timer_1ms);
    panel_tim.Start();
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

// The lights: 25 SK6812MINI-E in a chain on D17, 800 kHz, a bit a period: high for 0.3 us (a 0) or 0.6 us (a 1), then
// low. TIM3 channel 4 makes the periods as PWM; DMA1 stream 7 (free: libDaisy uses 0..6) writes each period's
// compare value from light_buf on the timer's update. The buffer starts and ends with periods of 0 (the line low), and
// the timer runs on with 0 once it's out, so the line rests low. A frame takes 25 x 24 x 1.25 us = 0.75 ms; one goes
// every 20 ms, from the main loop (a frame late during a save is nothing). light_buf is in the D2 SRAM, which DMA1 can
// read and the cache leaves alone.
static constexpr uint32_t LIGHT_LEAD = 2, LIGHT_TAIL = 2, LIGHT_SLOTS = LIGHT_LEAD + 24 * BO_LIGHTS + LIGHT_TAIL;
static uint32_t DMA_BUFFER_MEM_SECTION light_buf[LIGHT_SLOTS];
static uint32_t light_t0, light_t1;      // compare values for a 0 and a 1
static bool lights_on;

static void lights_start(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    GPIO_InitTypeDef g = {};
    g.Pin = GPIO_PIN_1;                  // (PIN_LIGHTS: PB1)
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(GPIOB, &g);
    uint32_t f = System::GetPClk1Freq() * 2u;   // TIM3's clock (APB1 x 2): 240 MHz at 480
    uint32_t period = f / 800000u;
    light_t0 = f / 1000000u * 3u / 10u;          // 0.3 us
    light_t1 = 2u * light_t0;                    // 0.6 us
    TIM3->CR1 = 0;
    TIM3->PSC = 0;
    TIM3->ARR = period - 1u;
    TIM3->CCR4 = 0;
    TIM3->CCMR2 = (TIM3->CCMR2 & ~(TIM_CCMR2_OC4M | TIM_CCMR2_CC4S)) | TIM_CCMR2_OC4M_1 | TIM_CCMR2_OC4M_2
                | TIM_CCMR2_OC4PE;      // PWM mode 1, the compare value taken at each update
    TIM3->CCER |= TIM_CCER_CC4E;
    TIM3->CR1 = TIM_CR1_ARPE;
    TIM3->EGR = TIM_EGR_UG;
    TIM3->CR1 |= TIM_CR1_CEN;
    DMAMUX1_Channel7->CCR = DMA_REQUEST_TIM3_UP;
    DMA1_Stream7->CR = 0;
    DMA1_Stream7->PAR = (uint32_t)&TIM3->CCR4;
    for (uint32_t i = 0; i < LIGHT_SLOTS; i++)
        light_buf[i] = 0;
    lights_on = true;
}

static void lights_send(const uint8_t grb[3 * BO_LIGHTS])
{
    if (!lights_on || (DMA1_Stream7->CR & DMA_SxCR_EN))   // (the last frame still going out)
        return;
    uint32_t *q = light_buf + LIGHT_LEAD;
    for (uint32_t i = 0; i < 3 * BO_LIGHTS; i++)
        for (int k = 7; k >= 0; k--)
            *q++ = grb[i] >> k & 1u ? light_t1 : light_t0;
    TIM3->DIER &= ~TIM_DIER_UDE;
    DMA1->HIFCR = DMA_HIFCR_CTCIF7 | DMA_HIFCR_CHTIF7 | DMA_HIFCR_CTEIF7 | DMA_HIFCR_CDMEIF7 | DMA_HIFCR_CFEIF7;
    DMA1_Stream7->M0AR = (uint32_t)light_buf;
    DMA1_Stream7->NDTR = LIGHT_SLOTS;
    DMA1_Stream7->CR = DMA_SxCR_DIR_0 | DMA_SxCR_MINC | DMA_SxCR_PSIZE_1 | DMA_SxCR_MSIZE_1 | DMA_SxCR_PL_1;
    DMA1_Stream7->CR |= DMA_SxCR_EN;
    TIM3->DIER |= TIM_DIER_UDE;
}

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
    screens_start();
    din_start();
    panel_start();                       // (its timer runs MIDI too)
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
