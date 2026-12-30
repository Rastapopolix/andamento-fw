/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's projects on the SD card (platform/andamento/and_card.c, and_files.c) on a card in memory
 * (and_card_ram.c), through the virtual prototype's own build (web/andamento/sim.c, at 48 kHz) driven as the page
 * drives it.
 *   and_files_test [dir]  (run by tests/and_tests.sh; exit 1 on a failed check; with a dir, the PROJECTS page's
 *                         screens as dir/ppm/files_*.ppm, for tests/oled_render.py)
 * Checks:
 *   names     what a name may be (A-Z, 0-9, space, 1 to 20, no space at an end)
 *   card      a file saved, listed (sorted, a computer's lower case too) and loaded; no card; too big; a save cut
 *             short (a power cut, a full card) leaves the old file; one cut between its remove and its rename is
 *             finished by the next load; the list stops at its 64
 *   page      FUNC + PIECE opens PROJECTS; a name typed, YES saves PROJECTS/NAME.TSP; YES twice over a name that is
 *             there; LOAD: YES then YES brings it back (Andamento's and the core's settings), NO forgets a YES; a
 *             damaged file or no card: refused, the music as it was
 *   autosave  OFF by default: nothing written however long it plays; on: LAST.TSP after its minutes, not again until
 *             the music changes, at once on the power-down warning; SETTINGS.AND keeps it; power-on loads LAST with
 *             its name, only with AUTOSAVE on
 *   screens   every tab drawn, inside the screen, nothing cut or touching (and_lint.h), the dial cells as and_ui's */
#define AND_LINT 1
#include "../web/andamento/sim.c"

#include <stdio.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
#include "and_lint.h"

static const char *dir;
static void run_ms(uint32_t ms) { while (ms--) web_ms(); }
static void btn(uint32_t b) { web_button(b, 1); web_button(b, 0); }
static void func_piece(void) { web_button(AB_FUNC, 1); btn(AB_PIECE); web_button(AB_FUNC, 0); }

static void dump1(const char *name, const uint8_t *fb)
{
    char p[256];
    FILE *f;
    uint32_t i;
    if (!dir)
        return;
    snprintf(p, sizeof p, "%s/ppm/%s.ppm", dir, name);
    if (!(f = fopen(p, "wb")))
        return;
    fprintf(f, "P6\n%d %d\n255\n", AND_W, AND_H);
    for (i = 0; i < AND_W * AND_H; i++) {
        uint32_t l = fb[i] & 15u;
        fputc((int)(255u * l / 15u), f);
        fputc((int)(208u * l / 15u), f);
        fputc((int)(32u * l / 15u), f);
    }
    fclose(f);
}
/* both screens drawn, linted, and kept as files_<name>_page / _dial */
static void shot(const char *name)
{
    char b[96];
    uint32_t i;
    web_screen();
    and_lint_text(name);
    for (i = 0; i < AND_NENC; i++) {
        int32_t c0 = (int32_t)(i % 4u) * 32;
        if (!and_cellv[i].used)
            continue;
        CHECK(!and_cellv[i].cut, "%s: cell %c, \"%s\" cut", name, 'A' + i, and_cellv[i].s);
        CHECK(and_cellv[i].x0 >= c0 && and_cellv[i].x1 <= c0 + 31, "%s: cell %c outside its cell", name, 'A' + i);
    }
    snprintf(b, sizeof b, "files_%s_page", name);
    dump1(b, &and_fbs[AND_SCR_PAGE][0][0]);
    snprintf(b, sizeof b, "files_%s_dial", name);
    dump1(b, &and_fbs[AND_SCR_DIAL][0][0]);
}

/* the name on SAVE typed from scratch: cleared, then each letter by encoder 2, encoder 1 to the next place */
static void type(const char *s)
{
    uint32_t i;
    web_enc(0, -40);
    web_push(0);
    for (i = 0; s[i]; i++) {
        web_enc(1, (int32_t)(strchr(AF_CHARS, s[i]) - AF_CHARS));
        web_enc(0, 1);
    }
}
static int has(const char *path) { return acr_find(path) >= 0; }
static int32_t entry_of(const char *name)
{
    uint32_t i;
    for (i = 0; i < af.n; i++)
        if (!strcmp(af_entry(i), name))
            return (int32_t)i;
    return -1;
}

static uint8_t a[65536], b[65536];

int main(int argc, char **argv)
{
    uint32_t n, i, puts;
    int32_t k;
    ac_name_t names[8];
    dir = argc > 1 ? argv[1] : 0;
    web_boot();
    run_ms(50);

    /* names */
    CHECK(ac_name_ok("A") && ac_name_ok("SONG 2") && ac_name_ok("ABCDEFGHIJKLMNOPQRST"), "names: letters, digits, a space, 20");
    CHECK(!ac_name_ok("") && !ac_name_ok(" A") && !ac_name_ok("A ") && !ac_name_ok("ABCDEFGHIJKLMNOPQRSTU")
          && !ac_name_ok("Song") && !ac_name_ok("A.B") && !ac_name_ok("A/B"), "names: none, a space at an end, 21, lower case, . and /");

    /* card */
    for (i = 0; i < 1000u; i++)
        a[i] = (uint8_t)(i * 7u);
    CHECK(ac_save("T", "ONE", "BIN", a, 1000) == AC_OK && has("T/ONE.BIN") && !has("T/ONE.TMP"), "card: a file saved, no .TMP left");
    CHECK(ac_load("T", "ONE", "BIN", b, sizeof b, &n, 0) == AC_OK && n == 1000 && !memcmp(a, b, n), "card: and loaded");
    CHECK(ac_load("T", "TWO", "BIN", b, sizeof b, &n, 0) == AC_MISSING, "card: one that isn't there");
    CHECK(ac_load("T", "ONE", "BIN", b, 999, &n, 0) == AC_TOO_BIG, "card: one too big for the buffer");
    CHECK(and_card_hw_put("T/zed.bin", a, 10) == 0 && and_card_hw_put("T/BEE.BIN", a, 10) == 0
          && and_card_hw_put("T/bad name.txt", a, 10) == 0 && and_card_hw_put("T/lower.BIN", a, 10) == 0, "(three more)");
    k = ac_list("T", "BIN", names, 8);
    CHECK(k == 4 && !strcmp(names[0], "BEE") && !strcmp(names[1], "LOWER") && !strcmp(names[2], "ONE") && !strcmp(names[3], "ZED"),
          "card: the list sorted, a computer's lower case as upper, another extension left out (%d)", (int)k);
    CHECK(ac_load("T", "ZED", "BIN", b, sizeof b, &n, 0) == AC_OK && n == 10, "card: zed.bin loads as ZED.BIN");
    for (i = 0; i < 1000u; i++)
        b[i] = (uint8_t)~a[i];
    acr.fail_put = 1;                            /* (the save cut half-way: a power cut, a full card) */
    CHECK(ac_save("T", "ONE", "BIN", b, 1000) == AC_FAILED && !has("T/ONE.TMP"), "card: a save cut short fails, its .TMP gone");
    CHECK(ac_load("T", "ONE", "BIN", a + 2000, 1000, &n, 0) == AC_OK && !memcmp(a + 2000, a, 1000), "card: .. the old file as it was");
    acr.fail_rename = 1;                         /* (cut between the remove and the rename) */
    CHECK(ac_save("T", "ONE", "BIN", b, 1000) == AC_FAILED && !has("T/ONE.BIN") && has("T/ONE.TMP"), "card: cut before the rename");
    k = ac_list("T", "BIN", names, 8);
    CHECK(k == 4 && !strcmp(names[2], "ONE"), "card: .. still listed");
    CHECK(ac_load("T", "ONE", "BIN", a + 2000, 1000, &n, 0) == AC_OK && !memcmp(a + 2000, b, 1000) && has("T/ONE.BIN")
          && !has("T/ONE.TMP"), "card: .. the next load finds the new file whole and finishes the rename");
    k = ac_list("T", "BIN", names, 2);
    CHECK(k == 2 && !strcmp(names[0], "BEE") && !strcmp(names[1], "LOWER"), "card: a short list: the first in order");
    acr_insert(0);
    CHECK(ac_save("T", "ONE", "BIN", a, 10) == AC_NO_CARD && ac_list("T", "BIN", names, 8) == -1
          && ac_load("T", "ONE", "BIN", b, sizeof b, &n, 0) == AC_NO_CARD, "card: none in");
    acr_insert(1);
    acr_format();

    /* page */
    CHECK(af.ad[AD_AUTOSAVE] == 0, "autosave: OFF at power-on with no SETTINGS.AND");
    func_piece();
    run_ms(2);
    CHECK(and_ui.page == AND_FILES && af.tab == AF_LOAD && af.card && af.n == 0, "page: FUNC + PIECE opens PROJECTS on LOAD, the card empty");
    CHECK(and_led_buttons() & (1u << AB_PIECE), "page: PIECE lit");
    shot("load_empty");
    func_piece();
    CHECK(af.tab == AF_SAVE && !strcmp(af.edit, "PROJECT 1           "), "page: FUNC + PIECE again: SAVE, PROJECT 1 offered ('%s')", af.edit);
    type("SONG A");
    CHECK(!strcmp(af.edit, "SONG A              ") && af.pos == 6, "page: a name typed ('%s')", af.edit);
    shot("save");
    am_set(AM_MIX, 40);
    pid_set(PID_TESS(TX_MODE), 5, TESS_ENG_EUCLID);
    btn(AB_YES);
    run_ms(2);
    CHECK(af.got == AC_OK && has("PROJECTS/SONG A.TSP") && !strcmp(and_proj_name, "SONG A"), "page: YES saves PROJECTS/SONG A.TSP");
    CHECK(!strcmp(and_ui.say, "SAVED"), "page: .. and says so");
    k = and_card_hw_get("PROJECTS/SONG A.TSP", a, sizeof a);
    CHECK(k > 0 && af_whole(a, (uint32_t)k), "page: .. a .tsp the core takes (%d bytes)", (int)k);
    am_set(AM_MIX, 90);
    pid_set(PID_TESS(TX_MODE), 5, 0);
    type("SONG B");
    btn(AB_YES);
    run_ms(2);
    CHECK(af.got == AC_OK && has("PROJECTS/SONG B.TSP") && af.n == 2, "page: another, SONG B");
    am_set(AM_MIX, 77);                          /* (B changed after its save, then saved over: twice YES) */
    puts = acr.puts;
    btn(AB_YES);
    run_ms(2);
    CHECK(acr.puts == puts && af_armed(), "page: YES over a name that is there: nothing written yet");
    shot("save_replace");
    btn(AB_YES);
    run_ms(2);
    CHECK(acr.puts > puts && af.got == AC_OK, "page: .. YES again saves over it");
    btn(AB_DOWN);
    CHECK(af.tab == AF_AUTO, "page: DOWN, the next tab (AUTO)");
    btn(AB_DOWN);
    CHECK(af.tab == AF_LOAD && af.n == 2, "page: .. round to LOAD, both listed");
    web_data(-5);
    CHECK(af.pick == 0 && !strcmp(af_entry(0), "SONG A"), "page: DATA picks SONG A");
    shot("load");
    btn(AB_YES);
    run_ms(2);
    CHECK(am_get(AM_MIX) == 77 && af_armed(), "page: YES once: nothing loaded yet");
    shot("load_armed");
    btn(AB_NO);
    CHECK(!af_armed() && and_ui.page == AND_FILES, "page: NO forgets the YES, the page stays");
    btn(AB_YES);
    btn(AB_YES);
    run_ms(2);
    CHECK(af.got == AC_OK && am_get(AM_MIX) == 40 && pid_get(PID_TESS(TX_MODE), 5) == TESS_ENG_EUCLID
          && !strcmp(and_proj_name, "SONG A"), "page: YES, YES: SONG A back (MIX %d, track 6 EUCLID, '%s')",
          (int)am_get(AM_MIX), and_proj_name);
    k = and_card_hw_get("PROJECTS/SONG B.TSP", a, sizeof a);
    a[k / 2] ^= 0x10u;
    CHECK(and_card_hw_put("PROJECTS/SONG B.TSP", a, (uint32_t)k) == 0, "(SONG B damaged)");
    web_data(1);
    btn(AB_YES);
    btn(AB_YES);
    run_ms(2);
    CHECK(af.got == AC_DAMAGED && am_get(AM_MIX) == 40 && !strcmp(and_proj_name, "SONG A"), "page: a damaged file refused, the music as it was");
    acr_insert(0);
    btn(AB_DOWN);
    btn(AB_YES);                                 /* (SONG B is still listed: YES twice) */
    btn(AB_YES);
    run_ms(2);
    CHECK(af.got == AC_NO_CARD && am_get(AM_MIX) == 40, "page: no card: the save says so");
    func_piece();
    func_piece();
    run_ms(2);
    CHECK(af.tab == AF_LOAD && !af.card && af.n == 0, "page: no card: nothing listed");
    shot("load_nocard");
    acr_insert(1);
    btn(AB_NO);
    CHECK(and_ui.page == AND_HOME, "page: NO: HOME");
    web_enc(0, 3);                               /* (HOME's encoders are DEPTH again) */
    CHECK(af.ad[AD_AUTOSAVE] == 0, "(the page's encoders left behind)");

    /* autosave */
    puts = acr.puts;
    for (i = 0; i < 12u; i++) {                  /* (12 minutes, as the board's clock: not rendered) */
        fm1_ms += 60000u;
        and_files_poll();
    }
    CHECK(acr.puts == puts && !has("LAST.TSP") && !has("SETTINGS.AND"), "autosave: OFF, 12 minutes: nothing written");
    func_piece();
    func_piece();
    func_piece();
    run_ms(2);
    CHECK(af.tab == AF_AUTO, "(AUTO)");
    web_enc(0, 1);
    CHECK(af.ad[AD_AUTOSAVE] == 1, "autosave: encoder 1, 1 MIN");
    shot("auto");
    run_ms(AF_SETTINGS_MS + 5u);
    CHECK(has("SETTINGS.AND") && !has("LAST.TSP"), "autosave: SETTINGS.AND written once it rests, LAST not yet");
    fm1_ms += 60000u;
    and_files_poll();
    CHECK(has("LAST.TSP"), "autosave: LAST.TSP after a minute");
    puts = acr.puts;
    fm1_ms += 60000u;
    and_files_poll();
    CHECK(acr.puts == puts, "autosave: not again while nothing changed");
    am_set(AM_MIX, 55);
    and_files_power_warn();
    CHECK(acr.puts == puts + 1u, "autosave: the power-down warning writes the change at once");
    fm1_ms += 60000u;
    and_files_poll();
    CHECK(acr.puts == puts + 1u, "(and not again)");

    /* power-on */
    btn(AB_NO);
    and_project_new();
    memset(&af, 0, sizeof af);
    and_files_boot();
    and_files_poll();
    CHECK(af.ad[AD_AUTOSAVE] == 1 && am_get(AM_MIX) == 55 && !strcmp(and_proj_name, "SONG A"),
          "power-on, AUTOSAVE on: LAST plays, with its name (MIX %d, '%s')", (int)am_get(AM_MIX), and_proj_name);
    CHECK(af.last && (k = entry_of("LAST")) == 0, "power-on: LAST first on LOAD");
    func_piece();
    run_ms(2);
    shot("load_last");
    btn(AB_UP);
    CHECK(af.tab == AF_AUTO, "(UP from LOAD: AUTO)");
    web_enc(0, -1);
    run_ms(AF_SETTINGS_MS + 5u);                 /* (back to OFF, written) */
    btn(AB_NO);
    and_project_new();
    memset(&af, 0, sizeof af);
    and_files_boot();
    and_files_poll();
    CHECK(af.ad[AD_AUTOSAVE] == 0 && am_get(AM_MIX) == 0 && !and_proj_name[0], "power-on, AUTOSAVE OFF: LAST left on the card");
    k = and_card_hw_get("SETTINGS.AND", a, sizeof a);
    a[8 + 2] = 99;                               /* (a value past its range, a damaged CRC: ignored whole) */
    and_card_hw_put("SETTINGS.AND", a, (uint32_t)k);
    af_settings_load();
    CHECK(af.ad[AD_AUTOSAVE] == 0, "a damaged SETTINGS.AND: the defaults");

    /* the list's 64 */
    for (i = 0; i < 70u; i++) {
        char p[32];
        snprintf(p, sizeof p, "PROJECTS/N%02u.TSP", (unsigned)i);
        and_card_hw_put(p, a, 1);
    }
    af_list();
    CHECK(af.n == AF_LIST_MAX + af.last && !strcmp(af_entry(af.last), "N00"), "the list: its first 64 (%u)", (unsigned)af.n);

    if (nfail) {
        printf("and_files: %u failed\n", (unsigned)nfail);
        return 1;
    }
    printf("and_files: all checks passed\n");
    return 0;
}
