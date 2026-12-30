// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Theo Dainis
// Andamento: the SD card on the Seed, for platform/andamento/and_card.h's seven calls (and_card.c builds the saves, names
// and lists on them; and_files.c, Andamento's projects). libDaisy's SDMMC1 driver, 4 bits wide on the Seed's D1..D6
// (board pins 2 to 7: PC8..PC12 and PD2, kept free for it in main.cpp), and FatFs with long names, so a 20-letter name is
// the file's. The card is mounted the first time it is asked for, and again after a call failed (a card pulled out and
// put back), at most once a second while none answers, so a missing card costs the main loop little.
//
// Memory: the SDMMC's own DMA reaches only the AXI SRAM, not DTCM (where the stack is) nor the D2 SRAM (the core's .pool),
// so every byte goes through bounce, a buffer here in .bss (the AXI SRAM, tessera_daisy.lds), 32-byte aligned for the
// cache upkeep libDaisy's sd_diskio does around each transfer. The callers' buffers can then be anywhere (the projects'
// is in the SDRAM). The FatFs objects are here in .bss for the same reason. None of it has run on a board yet.
#include "daisy_seed.h"
#include "fatfs.h"
#include "and_card.h"

using namespace daisy;

static SdmmcHandler sd;
static FatFSInterface fsi;
static FIL file;
static DIR dir;
static FILINFO info;
static uint8_t bounce[4096] __attribute__((aligned(32)));
static bool started, mounted, lost;
static uint32_t tried_ms;

// "0:/" + path, for FatFs
static const char *card_path(const char *path)
{
    static char b[64];
    const char *v = fsi.GetSDPath();
    uint32_t n = 0;
    for (; *v && n + 1 < sizeof b; v++)
        b[n++] = *v;
    for (; *path && n + 1 < sizeof b; path++)
        b[n++] = *path;
    b[n] = 0;
    return b;
}

extern "C" int and_card_hw_mount(void)
{
    uint32_t now = System::GetNow();
    if (mounted)
        return 1;
    if (started && now - tried_ms < 1000u)
        return 0;
    tried_ms = now;
    if (!started) {
        SdmmcHandler::Config c;
        c.Defaults();                    // 4 bits wide
        c.speed = SdmmcHandler::Speed::STANDARD;   // 25 MHz: as libDaisy's example; breadboard wires like less than 50
        if (sd.Init(c) != SdmmcHandler::Result::OK || fsi.Init(FatFSInterface::Config::MEDIA_SD) != FatFSInterface::OK)
            return 0;
        started = true;
    } else if (lost) {
        f_mount(nullptr, fsi.GetSDPath(), 0);
        sd.Reset();                      // (libDaisy: before mounting a card that was taken out)
    }
    lost = false;
    mounted = f_mount(&fsi.GetSDFileSystem(), fsi.GetSDPath(), 1) == FR_OK;
    if (!mounted)
        lost = true;
    return mounted;
}

extern "C" void and_card_hw_lost(void)
{
    mounted = false;
    lost = true;
}

extern "C" int and_card_hw_put(const char *path, const uint8_t *p, uint32_t n)
{
    UINT bw;
    bool ok;
    if (f_open(&file, card_path(path), FA_CREATE_ALWAYS | FA_WRITE) != FR_OK)
        return -1;
    ok = true;
    for (uint32_t at = 0; ok && at < n;) {
        uint32_t k = n - at < sizeof bounce ? n - at : sizeof bounce;
        memcpy(bounce, p + at, k);
        ok = f_write(&file, bounce, k, &bw) == FR_OK && bw == k;   // (bw short: the card is full)
        at += k;
    }
    ok = f_close(&file) == FR_OK && ok;  // (the close writes what FatFs still held)
    return ok ? 0 : -1;
}

extern "C" int32_t and_card_hw_get(const char *path, uint8_t *p, uint32_t max)
{
    UINT br;
    uint32_t n;
    bool ok = true;
    if (f_open(&file, card_path(path), FA_READ) != FR_OK)
        return -1;
    n = (uint32_t)f_size(&file);
    if (n > max) {
        f_close(&file);
        return -2;
    }
    for (uint32_t at = 0; ok && at < n;) {
        uint32_t k = n - at < sizeof bounce ? n - at : sizeof bounce;
        ok = f_read(&file, bounce, k, &br) == FR_OK && br == k;
        memcpy(p + at, bounce, k);
        at += k;
    }
    f_close(&file);
    return ok ? (int32_t)n : -1;
}

extern "C" int and_card_hw_rename(const char *from, const char *to)
{
    static char f[64];
    strncpy(f, card_path(from), sizeof f - 1);
    return f_rename(f, card_path(to)) == FR_OK ? 0 : -1;
}

extern "C" int and_card_hw_remove(const char *path) { return f_unlink(card_path(path)) == FR_OK ? 0 : -1; }

extern "C" int and_card_hw_mkdir(const char *path)
{
    FRESULT r = f_mkdir(card_path(path));
    return r == FR_OK || r == FR_EXIST ? 0 : -1;
}

extern "C" int32_t and_card_hw_list(const char *path, void (*each)(const char *name, void *ctx), void *ctx)
{
    int32_t n = 0;
    if (f_opendir(&dir, card_path(path)) != FR_OK)
        return -1;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        if (info.fattrib & (AM_DIR | AM_HID | AM_SYS))   // (folders, and what a computer hides: ._NAME.TSP on a Mac)
            continue;
        each(info.fname, ctx);
        n++;
    }
    f_closedir(&dir);
    return n;
}
