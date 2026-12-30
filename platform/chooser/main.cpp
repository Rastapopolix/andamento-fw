// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Theo Dainis
// Andamento's firmware chooser on the Daisy Seed: the small program at 0x90040000, where the Daisy bootloader jumps at
// power-on, that starts one of the eight firmwares in the flash (platform/chooser/slots.mk). README.md has the whole
// story; chooser.c decides and draws.
//
// How a firmware is started. Each one is built to run from its own slot as if the bootloader had started it, so the
// chooser hands it the chip just as the bootloader would: it asks for the start in the backup SRAM (a few words that
// a reset leaves alone), resets the chip with libDaisy's "skip the bootloader's wait", and on the way back up, before
// anything is set up, finds the request here and jumps (the slot's vector table, stack and reset handler). Nothing the
// chooser started (clocks, screens, the card, timers) is left running underneath the firmware.
//
// If the request doesn't survive the reset (a bootloader that clears the backup SRAM: not expected, not yet seen on a
// board), the chooser sees a software reset with no request and shows the list ("COULD NOT START IT") rather than
// starting the firmware again and again.
#include "daisy_seed.h"
#include "chooser.h"
#include "and_card.h"

using namespace daisy;

static DaisySeed hw;

// ---- the start: the request in the backup SRAM, the reset, the jump ----
// The top of the backup SRAM, away from libDaisy's boot_info (the bootloader's, at its start). Not cached (libDaisy's MPU)
static volatile uint32_t *const CH_REQ = (volatile uint32_t *)0x38800FF0;
static constexpr uint32_t CH_MAGIC = 0x43485345u;   // "CHSE"

#define CH_SLOT(name) {SLOT_ORIGIN_##name, SLOT_SIZE_##name}
static const struct { uint32_t base, size; } SLOT[CH_N] = {
    CH_SLOT(andamento), CH_SLOT(insular), CH_SLOT(carpincho), CH_SLOT(ferric),
    CH_SLOT(achuma), CH_SLOT(rinse), CH_SLOT(reel), CH_SLOT(softwax)};   // (from slots.mk, by the Makefile)

// a firmware there: its first two words a stack in RAM and a reset handler inside the slot (erased flash reads 0xFFFFFFFF)
static bool slot_valid(uint32_t i)
{
    const volatile uint32_t *v = (const volatile uint32_t *)SLOT[i].base;
    uint32_t sp = v[0], pc = v[1] & ~1u;
    bool ram = (sp > 0x20000000u && sp <= 0x20020000u) || (sp > 0x24000000u && sp <= 0x24080000u);
    return ram && (v[1] & 1u) && pc >= SLOT[i].base && pc < SLOT[i].base + SLOT[i].size;
}

static void backup_on(void)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_BKPRAMEN;
    PWR->CR1 |= PWR_CR1_DBP;
    while (!(PWR->CR1 & PWR_CR1_DBP)) {}
}

[[noreturn]] static void jump(uint32_t base)
{
    uint32_t sp = ((const volatile uint32_t *)base)[0], pc = ((const volatile uint32_t *)base)[1];
    SCB->VTOR = base;
    __DSB();
    __ISB();
    __asm volatile("msr msp, %0\n\tbx %1" ::"r"(sp), "r"(pc) : "memory");
    for (;;) {}
}

// First thing at power-on and after each reset, before hw.Init: a start asked for is made now. Returns whether a start
// was asked for and lost (a software reset, and no request)
static bool start_if_asked(void)
{
    bool soft = RCC->RSR & RCC_RSR_SFTRSTF;
    RCC->RSR |= RCC_RSR_RMVF;            // (the flags kept until cleared: this reset's alone next time)
    backup_on();
    if (CH_REQ[0] == CH_MAGIC && CH_REQ[2] == ~CH_REQ[1]) {
        uint32_t base = CH_REQ[1];
        CH_REQ[0] = 0;                   // once: a reset from inside the firmware comes back to the chooser
        for (uint32_t i = 0; i < CH_N; i++)
            if (SLOT[i].base == base && slot_valid(i))
                jump(base);
    }
    CH_REQ[0] = 0;
    return soft;
}

[[noreturn]] static void start(uint32_t i)
{
    CH_REQ[1] = SLOT[i].base;
    CH_REQ[2] = ~SLOT[i].base;
    CH_REQ[0] = CH_MAGIC;
    __DSB();
    System::ResetToBootloader(System::BootloaderMode::DAISY_SKIP_TIMEOUT);
    for (;;) {}                          // (only reached from internal flash, where nothing is bootloaded)
}

// ---- the screens: as main.cpp, by blocking SPI (the chooser has nothing else to do) ----
static constexpr Pin PIN_SCR_SCK = seed::D8, PIN_SCR_MOSI = seed::D10, PIN_SCR_DC = seed::D9, PIN_SCR_RST = seed::D0;
static constexpr Pin PIN_SCR_CS[2] = {seed::D7, seed::D28};   // the page screen, the dial screen
static constexpr Pin PIN_SR_LOAD = seed::D25, PIN_SR_CLK = seed::D26, PIN_SR_DATA = seed::D27;
static uint8_t screen_buf[CH_SCREEN_BYTES];
static SpiHandle scr_spi;
static GPIO scr_dc, scr_rst, scr_cs[2];

extern "C" void and_spi_cmd(uint8_t c)
{
    scr_dc.Write(false);
    scr_spi.BlockingTransmit(&c, 1, 10);
}

extern "C" void and_spi_data(const uint8_t *p, uint32_t n)
{
    scr_dc.Write(true);
    while (n) {                          // (the HAL's count is 16 bits)
        uint32_t k = n < 4096u ? n : 4096u;
        scr_spi.BlockingTransmit(const_cast<uint8_t *>(p), k, 50);
        p += k, n -= k;
    }
}

static void screens_start(void)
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
    for (uint32_t s = 0; s < 2; s++) {
        scr_cs[s].Init(PIN_SCR_CS[s], GPIO::Mode::OUTPUT);
        scr_cs[s].Write(true);
    }
    scr_dc.Init(PIN_SCR_DC, GPIO::Mode::OUTPUT);
    scr_rst.Init(PIN_SCR_RST, GPIO::Mode::OUTPUT);
    scr_spi.Init(c);
    scr_rst.Write(false);
    System::Delay(2);
    scr_rst.Write(true);
    System::Delay(2);
    for (uint32_t s = 0; s < 2; s++) {
        scr_cs[s].Write(false);
        chooser_screen_init();
        scr_cs[s].Write(true);
    }
}

static void screens_draw(void)
{
    chooser_draw();
    for (uint32_t s = 0; s < 2; s++) {
        scr_cs[s].Write(false);
        chooser_screen(screen_buf, s);
        scr_cs[s].Write(true);
    }
}

// ---- the panel: the 74HC165 chain, as main.cpp reads it, here from the loop once a millisecond ----
static GPIO sr_load, sr_clk, sr_data;
static inline void sr_settle(void)
{
    for (volatile uint32_t i = 0; i < 12u; i++) {}
}

static void panel_scan(void)
{
    uint8_t raw[CH_SCAN_BYTES];
    sr_load.Write(false);
    sr_settle();
    sr_load.Write(true);
    sr_settle();
    for (uint32_t i = 0; i < CH_SCAN_BYTES; i++) {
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
    chooser_scan(raw);
}

int main(void)
{
    bool lost = start_if_asked();        // first: before anything is set up
    hw.Init(true);
    sr_load.Init(PIN_SR_LOAD, GPIO::Mode::OUTPUT);
    sr_clk.Init(PIN_SR_CLK, GPIO::Mode::OUTPUT);
    sr_data.Init(PIN_SR_DATA, GPIO::Mode::INPUT, GPIO::Pull::PULLUP);
    sr_load.Write(true);
    sr_clk.Write(false);

    uint8_t valid[CH_N], text[CH_FILE_MAX], now_text[CH_FILE_MAX];
    for (uint32_t i = 0; i < CH_N; i++)
        valid[i] = slot_valid(i);
    for (uint32_t ms = 0; ms < 20u; ms++) {   // FUNC held? (a switch counts after 3 scans)
        panel_scan();
        System::Delay(1);
    }
    int card = and_card_hw_mount();
    int32_t n = card ? and_card_hw_get(CH_FILE, text, sizeof text) : -1;
    int remembered = n > 0 ? chooser_parse(text, n) : -1;
    int pick = chooser_power_on(valid, remembered, card, chooser_func_held(), lost);
    if (pick < 0) {                      // the list
        screens_start();
        screens_draw();
        while ((pick = chooser_poll()) < 0) {
            uint32_t t = System::GetNow();
            panel_scan();
            if (t % 33u == 0u)
                screens_draw();          // (about 30 times a second; a frame each takes 10 ms)
            while (System::GetNow() == t) {}
        }
        chooser_blank();                 // both screens dark, for the firmware's own bring-up card
        for (uint32_t s = 0; s < 2; s++) {
            scr_cs[s].Write(false);
            chooser_screen(screen_buf, s);
            scr_cs[s].Write(true);
        }
    }
    // kept on the card only when it changed (and there is a card): a power-on with nothing pressed starts it again
    uint32_t k = chooser_format(pick, now_text);
    if (and_card_hw_mount() && !(n == (int32_t)k && !memcmp(text, now_text, k)))
        and_card_hw_put(CH_FILE, now_text, k);
    start((uint32_t)pick);
}
