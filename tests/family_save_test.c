/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's family host: one of Theo's FM-1 firmwares keeping its flash on the SD card (platform/family/fam_core.c, a
 * card in memory: platform/andamento/and_card_ram.c), driven as main.cpp drives it.
 *   cc tests/family_save_test.c platform/family/<name>.c <its src files> -o family_<name>_save
 *   family_<name>_save first FILE     a fresh card: the firmware's own save through the panel (FILE gets the card's
 *                                     FAMILY/<NAME>.SAV then), the host's writes, a card pulled out, a write cut short
 *   family_<name>_save again FILE     a card holding FILE at power-on: read back whole, played, kept as it was
 *   family_<name>_save none           no card at power-on: no flash, nothing written when one goes in
 *   family_<name>_save damaged        a damaged file at power-on: no flash, the file left as it was
 * The second run is a new process, as a power-off is. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../platform/family/fam_core.c"

static int bad;
void and_spi_cmd(uint8_t c) { (void)c; }
void and_spi_data(const uint8_t *p, uint32_t n) { (void)p, (void)n; }
static void ok(int c, const char *what)
{
    printf("%s %s\n", c ? "ok  " : "FAIL", what);
    bad += !c;
}
static void run_ms(uint32_t ms)                 /* as main.cpp: the clock, the audio's blocks, the screens, the card */
{
    static uint32_t frac;
    int32_t q[2 * TESSERA_CORE_BLOCK];
    while (ms--) {
        tessera_core_tick_ms();
        for (frac += 48u; frac >= TESSERA_CORE_BLOCK; frac -= TESSERA_CORE_BLOCK)
            tessera_core_block(q);
        if (fam_ms % 33u == 0u)
            tessera_core_draw();
        tessera_core_card_poll();
    }
}
static void tap(uint32_t b) { tessera_core_button(b, 1), run_ms(80), tessera_core_button(b, 0); }
static char path[AC_PATH_MAX];
static uint8_t got[sizeof fk_file], was[sizeof fk_file];
static int32_t file(uint8_t *p) { return and_card_hw_get(path, p, sizeof fk_file); }
static int says(const char *s) { return fk.say && !strcmp(fk.say, s) && fam_ms - fk.say_ms < FK_SAY_MS; }
static uint32_t first_at(void) { return fam_info.flash[0]; }
static int is(const char *name) { return !strcmp(fam_info.name, name); }
/* the firmware's own save, through Andamento's panel as fam_core.c maps it (DOWN is the FM-1's SAVE, UP its EDIT, MIX its
 * GLO, encoder C its KNOB 3), stopped */
static void own_save(void)
{
    if (is("INSULAR"))                           /* GLO: the city's page; SAVE there: the map, in the first free place */
        tap(AB_MIX), run_ms(300), tap(AB_DOWN);
    else if (is("RINSE")) {                      /* EDIT: SCENES; SAVE + the first white key: scene 1 */
        tap(AB_UP), run_ms(300);
        tessera_core_button(AB_DOWN, 1), run_ms(50);
        tessera_core_key(0, 1), run_ms(80), tessera_core_key(0, 0), run_ms(50);
        tessera_core_button(AB_DOWN, 0);
    } else if (is("REEL") || is("SOFTWAX")) {    /* SAVE tapped: PRESETS; its SAVE knob (3) turned, SURE?, and again */
        tap(AB_DOWN), run_ms(300);
        tessera_core_enc(2, 1), run_ms(500), tessera_core_enc(2, 1);
    } else                                       /* Achuma, Carpincho, Ferric: a tap of SAVE */
        tap(AB_DOWN);
}

int main(int argc, char **argv)
{
    const char *phase = argc > 1 ? argv[1] : "first", *keep = argc > 2 ? argv[2] : 0;
    int32_t n;
    uint32_t w, i;
    uint8_t b[64];
    ac_path(path, FK_DIR, fam_info.name, FK_EXT);
    printf("== %s on Andamento: its flash on the card (%s)\n", fam_info.name, phase);

    if (!strcmp(phase, "none")) {
        acr_insert(0);
        tessera_core_init();
        ok(!fam_flash_ok(), "no card at power-on: no flash");
        ok(fam_flash_read(first_at(), b, 16) < 0 && fam_flash_erase(first_at()) < 0 && fam_flash_prog(first_at(), b, 16) < 0,
           "  reads, erases and programs refused, as on an FM-1 without one");
        run_ms(2000);
        tap(AB_DOWN);                            /* (the FM-1's SAVE) */
        run_ms(3000);
        acr_insert(1);
        run_ms(4000);
        ok(file(got) < 0 && acr.puts == 0, "  a card put in later: nothing written to it");
        return bad != 0;
    }
    if (!strcmp(phase, "damaged")) {
        memset(was, 0x5A, 64);
        memcpy(was, "FAMS", 4);
        (void)and_card_hw_mount();
        (void)and_card_hw_mkdir(FK_DIR);
        (void)and_card_hw_put(path, was, 64);
        tessera_core_init();
        ok(!fam_flash_ok() && fk.got == AC_DAMAGED, "a damaged file at power-on: no flash");
        run_ms(1200);
        ok(says("SAVE DAMAGED"), "  the page screen says SAVE DAMAGED");
        tap(AB_DOWN);
        run_ms(4000);
        ok(file(got) == 64 && !memcmp(got, was, 64), "  the file left as it was (for a computer)");
        return bad != 0;
    }
    if (!strcmp(phase, "again")) {
        FILE *f = keep ? fopen(keep, "rb") : 0;
        n = f ? (int32_t)fread(was, 1, sizeof was, f) : -1;
        if (f)
            fclose(f);
        if (n <= 0) {
            ok(0, "the first run's file");
            return 1;
        }
        (void)and_card_hw_mount();
        (void)and_card_hw_mkdir(FK_DIR);
        (void)and_card_hw_put(path, was, (uint32_t)n);
        acr.puts = 0;
        tessera_core_init();
        ok(fam_flash_ok() && fk.got == AC_OK, "the card's file read at power-on");
        ok(!memcmp(fk_mem, was + FK_HEAD, fk.n), "  the firmware's flash is what was kept");
        run_ms(500);
        tap(AB_PLAY);
        run_ms(2000);
        ok(fam_playing(), "  it plays");
        tap(AB_STOP);
        run_ms(3000);
        n = file(got);
        ok(n > 0 && fk_whole(got, (uint32_t)n) && !memcmp(got + FK_HEAD, was + FK_HEAD, fk.n),
           "  played and stopped: the file still holds what it did");
        w = fk.writes;                           /* its own again: written without asking, so it took the flash as its own */
        own_save();
        run_ms(4000);
        ok(fk.writes == w + 1u, "  its own save again: written at once (the flash is its own, not another firmware's)");
        return bad != 0;
    }

    /* first: a fresh card */
    tessera_core_init();
    ok(fam_flash_ok() && fk.got == AC_MISSING, "a fresh card at power-on: a flash, nothing on it yet");
    ok(fk.n >= FAM_SECTOR && fk.n % FAM_SECTOR == 0u, "  its sectors (fam_info.flash)");
    for (i = 0; i < fk.n && fk_mem[i] == 0xFFu; i++) ;
    ok(i == fk.n, "  erased, as a new FM-1's");
    run_ms(2000);
    ok(acr.puts == 0, "  nothing written at power-on");
    w = fk.writes;
    own_save();
    run_ms(4000);
    n = file(got);
    ok(fk.writes == w + 1u && n > 0 && fk_whole(got, (uint32_t)n) && !memcmp(got + FK_HEAD, fk_mem, fk.n),
       "the firmware's own save: on the card, whole, once");
    for (i = 0; i < fk.n && fk_mem[i] == 0xFFu; i++) ;
    ok(i < fk.n, "  something in its flash");
    if (keep && n > 0) {                         /* for the next power-on: what the firmware itself wrote */
        FILE *f = fopen(keep, "wb");
        ok(f && fwrite(got, 1, (size_t)n, f) == (size_t)n, "  the card's file kept for the next power-on");
        if (f)
            fclose(f);
    }

    /* the host's own writes, at the FM-1's addresses */
    w = fk.writes;
    for (i = 0; i < 16u; i++)
        b[i] = (uint8_t)(0xA0u + i);
    ok(!fam_flash_erase(first_at()) && !fam_flash_prog(first_at() + 3840u, b, 16), "erase and program a sector");
    ok(fam_flash_erase(first_at() + 16u) == -8 && fam_flash_prog(first_at() - 1u, b, 2) == -8 && fam_flash_read(first_at() + fk.n * 4u, b, 1) < 0,
       "  outside the sectors: refused");
    memset(b, 0x0F, 16);
    (void)fam_flash_prog(first_at() + 3840u, b, 16);
    ok(!fam_flash_read(first_at() + 3840u, b, 16) && b[0] == (0xA0u & 0x0Fu) && b[15] == (0xAFu & 0x0Fu), "  programmed as NOR flash: bits only cleared");
    run_ms(100);
    ok(fk.writes == w, "  not written while the writes go on");
    run_ms(FK_REST_MS + 50u);
    ok(fk.writes == w + 1u, "  written once they rest");
    n = file(got);
    ok(n == (int32_t)(FK_HEAD + fk.n + 4u) && fk_whole(got, (uint32_t)n) && got[FK_HEAD + 3840u] == 0x00u, "  the file whole, with them");
    if (fam_info.flash[1]) {                     /* a read and a program across two sectors side by side (Reel's) */
        const uint32_t last = fam_info.flash[1] - 2u;
        const int beside = fam_info.flash[1] == fam_info.flash[0] + FAM_SECTOR;
        ok(!fam_flash_erase(fam_info.flash[1]) && (beside ? !fam_flash_read(last, b, 4) : fam_flash_read(last, b, 4) < 0),
           "  two sectors: a read across them only when they sit side by side");
    }

    acr_insert(0);                               /* the card pulled out: tried again, then written when it is back */
    memset(b, 0x11, 16);
    (void)fam_flash_prog(first_at(), b, 16);
    w = fk.writes;
    run_ms(FK_REST_MS + 50u);
    ok(fk.writes == w && fk.failed && says("NO CARD"), "card out: not written, the page screen says NO CARD");
    run_ms(1000);
    ok(fk.dirty, "  still to be written");
    acr_insert(1);
    run_ms(FK_RETRY_MS + 100u);
    ok(fk.writes == w + 1u && !fk.failed && says("ON CARD"), "  back: written (ON CARD)");
    n = file(got);
    ok(n > 0 && fk_whole(got, (uint32_t)n) && got[FK_HEAD] == 0x11u, "  with what was written while it was out");

    acr.fail_put = 1;                            /* a write cut short (a full card, a power cut): the old file stays */
    memcpy(was, got, (size_t)n);
    memset(b, 0x01, 16);
    (void)fam_flash_prog(first_at(), b, 16);
    run_ms(FK_REST_MS + 50u);
    ok(fk.failed && says("NOT ON CARD") && file(got) == n && !memcmp(got, was, (size_t)n), "a write cut short: NOT ON CARD, the last whole file kept");
    run_ms(FK_RETRY_MS + 100u);
    ok(!fk.failed && file(got) == n && got[FK_HEAD] == 0x01u, "  written at the next try");

    memset(b, 0x00, 16);                         /* the power-down warning: at once */
    (void)fam_flash_prog(first_at(), b, 16);
    w = fk.writes;
    tessera_core_power_warn();
    ok(fk.writes == w + 1u && !fk.dirty, "the power-down warning: written at once");

    return bad != 0;
}
