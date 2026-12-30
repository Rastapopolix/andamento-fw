// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Theo Dainis
// Andamento's board, the talking to the chips: the pins, the screens' SPI, the panel's shift registers, MIDI on the
// UART, SPI6 to the CV DAC and the gates' 74HCT595, the lights' timer and DMA. No music in it: the firmware (main.cpp)
// and the bench test (platform/bench/bench.cpp) both include it, so what the bench proves on a breadboard is the same
// code the instrument runs. The arithmetic of the outputs is board_out.h's. C++ (libDaisy), one copy per program: include
// it once, after daisy_seed.h. The pins and circuits: the andamento repo, hardware/README.md (rev A, 2026-12-30);
// tessera-notes andamento/BREADBOARD.md for the breadboard.
#pragma once
#include "daisy_seed.h"

using namespace daisy;

// The pins. Kept for what isn't written yet in the firmware: D11 / D12 I2C (ii), D29 / D30 the USB host port. D1..D6
// are the SD card's (card.cpp). D16 the CV input, D19 the clock input, D24 the gate input: only the bench reads them yet
static constexpr Pin PIN_SCR_SCK = seed::D8, PIN_SCR_MOSI = seed::D10;   // SPI1, both screens
static constexpr Pin PIN_SCR_DC = seed::D9, PIN_SCR_RST = seed::D0;      // .. shared too
static constexpr Pin PIN_SCR_CS_PAGE = seed::D7, PIN_SCR_CS_DIAL = seed::D28;
static constexpr Pin PIN_SR_LOAD = seed::D25, PIN_SR_CLK = seed::D26, PIN_SR_DATA = seed::D27;   // the 74HC165s
static constexpr Pin PIN_MIDI_TX = seed::D13, PIN_MIDI_RX = seed::D14;   // USART1
static constexpr Pin PIN_OUT_SCK = seed::D22, PIN_OUT_MOSI = seed::D18;  // SPI6: the CV DAC and the gates' 74HCT595
static constexpr Pin PIN_DAC_CS = seed::D23, PIN_GATE_LATCH = seed::D20, PIN_VCF_CS = seed::D21;
static constexpr Pin PIN_LIGHTS = seed::D17;    // the SK6812 chain: PB1, TIM3 channel 4 (AF2)
static constexpr Pin PIN_VOL = seed::A0, PIN_CV_IN = seed::A1;            // D15, D16: the ADC
static constexpr Pin PIN_CLOCK_IN = seed::D19, PIN_GATE_IN = seed::D24;  // PA6, PA1: inverted (low = high at the jack)

// The screens: the yellow NHD-2.7-12864WDY3 (SSD1322) in 4-wire SPI, mode 0. ssd1322.c packs a frame and needs only
// and_spi_cmd and and_spi_data from the board. One packed frame, in memory the SPI's DMA can read (not cached), serves
// both screens in turn. The clock: SPI1 runs from PLL2 P at 25 MHz, / 4 = 6.25 MHz (the SSD1322 takes 10; breadboard
// wires like less), so a frame takes 10.5 ms and both fit in the 33 ms between draws. The frame goes by DMA and the
// caller carries on; whoever talks to the screens next waits for it (screen_wait).
#define BIO_SCREEN_BYTES 8192            // a frame as the SSD1322 takes it
#define BIO_SCREEN_PAGE 0                // the page screen (title, picture, tabs)
#define BIO_SCREEN_DIAL 1                // the dial screen, over the encoders
static uint8_t DMA_BUFFER_MEM_SECTION screen_buf[BIO_SCREEN_BYTES];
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
    scr_cs[BIO_SCREEN_PAGE].Write(screen != BIO_SCREEN_PAGE);
    scr_cs[BIO_SCREEN_DIAL].Write(screen != BIO_SCREEN_DIAL);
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

static void screens_bus_start(void)      // the bus and the reset both share; then each screen's own set-up (ssd1322_init)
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
    scr_cs[BIO_SCREEN_PAGE].Init(PIN_SCR_CS_PAGE, GPIO::Mode::OUTPUT);
    scr_cs[BIO_SCREEN_DIAL].Init(PIN_SCR_CS_DIAL, GPIO::Mode::OUTPUT);
    scr_cs[BIO_SCREEN_PAGE].Write(true);
    scr_cs[BIO_SCREEN_DIAL].Write(true);
    scr_dc.Init(PIN_SCR_DC, GPIO::Mode::OUTPUT);
    scr_rst.Init(PIN_SCR_RST, GPIO::Mode::OUTPUT);
    scr_spi.Init(c);
    scr_rst.Write(false);                // Newhaven asks for 200 us low and 200 us after
    System::Delay(2);
    scr_rst.Write(true);
    System::Delay(2);
}

// MIDI on the jacks: USART1 at 31,250 baud. libDaisy sets it up; the bytes then go through the chip's own 16-byte FIFOs,
// emptied and filled once a millisecond (3 bytes' time) by the panel's timer. Not libDaisy's DMA (read 2026-12-25, at
// 1289a00): a DmaTransmit while its listener runs is queued behind the listener, which never ends, and the next one
// waits for that queue for good; and one framing error (a cable pulled out) stops its listener.
static UartHandler din;
static bool din_on;

static uint32_t din_read(uint8_t rx[16]) // what came in since the last call; from the timer
{
    uint32_t n = 0, sr;
    if (!din_on)
        return 0;
    while (n < 16u && ((sr = USART1->ISR) & USART_ISR_RXNE_RXFNE)) {
        uint8_t b = (uint8_t)USART1->RDR;
        if (!(sr & (USART_ISR_FE | USART_ISR_NE)))   // (a byte that came in broken is left out)
            rx[n++] = b;
    }
    USART1->ICR = USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF;
    return n;
}

static bool din_room(void) { return din_on && (USART1->ISR & USART_ISR_TXE_TXFNF); }   // a byte fits in the FIFO
static void din_write(uint8_t b) { USART1->TDR = b; }                                  // (after din_room)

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

// SPI6: the CV DAC (DAC8565) and the gates' 74HCT595, written a register at a time (its own short loops, no HAL: the
// firmware calls these from the panel's timer, an interrupt, and the waits are bounded). They want different clock
// phases: the DAC8565 takes a bit on the falling edge (mode 1), the 74HCT595 on the rising (mode 0), so CPHA changes
// between the two while the port is off. The clock rests low in both, so the change makes no edge. The 595 shifts the
// DAC's bits too, but its outputs change only at the latch, by when the last 8 bits in are its own. SPI6 runs from
// PCLK4 (120 MHz) / 16 = 7.5 MHz: 13 bytes in about 20 us.
static GPIO dac_cs, gate_latch, vcf_cs;
static SpiHandle out_spi;
static bool out_on;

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
#define BIO_SCAN_BYTES 8                 // 8 chips
static GPIO sr_load, sr_clk, sr_data;
static TimerHandle panel_tim;

static inline void sr_settle(void)       // a 74HC165 at 3.3 V needs under 100 ns; with these wires, 100 to 200
{
    for (volatile uint32_t i = 0; i < 12u; i++) {}
}

static void panel_read(uint8_t raw[BIO_SCAN_BYTES])   // chip 1 first, each chip's input H its top bit
{
    sr_load.Write(false);
    sr_settle();
    sr_load.Write(true);
    sr_settle();
    for (uint32_t i = 0; i < BIO_SCAN_BYTES; i++) {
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
}

static void panel_start(void (*every_ms)(void *))   // the pins, and TIM5 calling every_ms once a millisecond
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
    panel_tim.SetCallback(every_ms);
    panel_tim.Start();
}

// The lights: 25 SK6812MINI-E in a chain on D17, 800 kHz, a bit a period: high for 0.3 us (a 0) or 0.6 us (a 1), then
// low. TIM3 channel 4 makes the periods as PWM; DMA1 stream 7 (free: libDaisy uses 0..6) writes each period's
// compare value from light_buf on the timer's update. The buffer starts and ends with periods of 0 (the line low), and
// the timer runs on with 0 once it's out, so the line rests low. A frame takes 25 x 24 x 1.25 us = 0.75 ms. light_buf
// is in the D2 SRAM, which DMA1 can read and the cache leaves alone.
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
