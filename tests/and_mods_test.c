/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* MOD's MODS and MATRIX (platform/andamento/and_mods.c) through the virtual prototype's own build (web/andamento/sim.c,
 * at 48 kHz) driven as the page drives it.
 *   and_mods_test [dir]  (run by tests/and_tests.sh; exit 1 on a failed check; with a dir, the two pages' screens as
 *                        dir/ppm/mods_*.ppm, for tests/oled_render.py)
 * Checks:
 *   map       MOD's last two tabs are MODS and MTRX, whatever the engine
 *   MODS      an empty mod made by the encoders as on the FM-1: SOURCE the selected track's LFO, DEST its PITCH (a move
 *             of 50 % at once), AMOUNT; FUNC held: a track of sources, a group of destinations ("T1 ENV") at a time;
 *             the header says what it became; MODE +- + GATE HOLD, THRESHOLD only on a GATE, CLOCK only on a HOLD; no
 *             source: its move an OFFSET; pushed: back to none; a mod of mods' ADD / SCALE, a CC mod's number; the list
 *             stays in the picture while a setting turns
 *   MATRIX    a mod from T1 to T3 lights its cell; YES on MODS goes to it, YES on MATRIX back to the mod; FROM, TO, which
 *             of a cell's two mods; its AMOUNT turned there; an empty cell: nothing to set
 *   screens   both pages drawn, inside the screen, nothing cut or touching (and_lint.h), the dial cells inside theirs */
#define AND_LINT 1
#include "../web/andamento/sim.c"

#include <stdio.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
#include "and_lint.h"

static const char *dir;
static void run_ms(uint32_t ms) { while (ms--) web_ms(); }
static void btn(uint32_t b) { web_button(b, 1); web_button(b, 0); }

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
/* both screens drawn, linted, and kept as mods_<name>_page / _dial */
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
    snprintf(b, sizeof b, "mods_%s_page", name);
    dump1(b, &and_fbs[AND_SCR_PAGE][0][0]);
    snprintf(b, sizeof b, "mods_%s_dial", name);
    dump1(b, &and_fbs[AND_SCR_DIAL][0][0]);
}
static uint32_t find_sub(uint32_t p, const char *tab)
{
    uint32_t k, n = and_nsub(p);
    for (k = 0; k < n; k++)
        if (!strcmp(and_subs[k].tab, tab))
            return k;
    return 99u;
}
static void go(const char *tab)                  /* MOD's sub-page by its tab */
{
    btn(AB_MOD);
    and_ui.sub[AB_MOD] = (uint8_t)find_sub(AB_MOD, tab);
    and_ui.hot_ms = and_ui.say_ms = 0;
    web_screen();
}
static int said(const char *s) { return and_ui.say && and_recent(and_ui.say_ms) && !strcmp(and_ui.say, s); }
static int shown(uint32_t x)                     /* view x on the dial screen now */
{
    uint32_t i;
    and_cells();
    for (i = 0; i < AND_NENC; i++)
        if (and_ui.cell[i] == AMX_PID + x)
            return 1;
    return 0;
}
static uint32_t peak(uint32_t s, int32_t x, int32_t y, int32_t w, int32_t h)
{
    uint32_t m = 0;
    int32_t i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (and_fbs[s][j][i] > m)
                m = and_fbs[s][j][i];
    return m;
}

int main(int argc, char **argv)
{
    uint32_t i, e, empty = CORD_LIVE, n;
    const cord_t *c;
    dir = argc > 1 ? argv[1] : 0;
    web_boot();
    run_ms(50);
    and_select(0);

    /* map: MODS and MTRX last on MOD, on every engine */
    an_engines();
    for (e = 0; e < an_neng; e++) {
        set_engine_of(&trk[0], an_eng_id[e]);
        n = and_nsub(AB_MOD);
        CHECK(n >= 4u && !strcmp(and_subs[n - 2u].tab, "MODS") && !strcmp(and_subs[n - 1u].tab, "MTRX"),
              "%s: MOD ends with MODS, MTRX", N_ENGNAME[an_eng_id[e]]);
    }
    go("MODS");
    shot("list");
    CHECK(shown(AMX_SRC) && shown(AMX_MOD) && shown(AMX_DST) && shown(AMX_AMT), "MODS: SRC MOD DEST AMT on row A");

    /* MODS: the first empty mod, picked by MOD's encoder */
    for (i = 0; i < CORD_LIVE && empty == CORD_LIVE; i++)
        if (!cord_get(i)->src && !cord_get(i)->dst && !cord_get(i)->amount && !cord_get(i)->offset)
            empty = i;
    CHECK(empty < CORD_LIVE, "an empty mod in the default patch");
    web_enc(1, -40);
    web_enc(1, (int32_t)empty);
    CHECK(cord_ui_sel == empty, "MOD's encoder: mod %u picked (%u)", empty + 1u, cord_ui_sel + 1u);
    c = cord_get(empty);
    CHECK(!shown(AMX_MODE) && !shown(AMX_THR) && !shown(AMX_CLK) && !shown(AMX_X), "an empty mod: no MODE, THR, CLK");
    web_enc(0, 1);
    CHECK(c->src == CS_LFO && c->src_trk == 0, "SRC +1: T1 LFO (%u on T%u)", c->src, c->src_trk + 1u);
    CHECK(said("T1 LFO"), "the header says T1 LFO");
    CHECK(shown(AMX_MODE), "a source: MODE");
    web_enc(2, 1);
    CHECK(c->dst == CD_PITCH && c->dst_trk == 0 && c->amount == 50, "DEST +1: T1 PITCH, 50 %% at once (%u, %d)", c->dst,
          c->amount);
    CHECK(said("T1 PITCH"), "the header says T1 PITCH");
    web_enc(3, -20);
    CHECK(c->amount == 30, "AMT -20: 30 %% (%d)", c->amount);
    web_screen();
    CHECK(peak(AND_SCR_PAGE, 0, AND_PIC_Y, 12, 40) > 0 && and_ui.hot == 3, "a setting turned: the list stays, AMT hot");
    shot("made");
    web_button(AB_FUNC, 1);
    web_enc(2, 1);
    CHECK(c->dst == CD_ATTACK && c->dst_trk == 0, "FUNC + DEST: the next group's first, T1 ATTACK (%u)", c->dst);
    web_enc(2, -1);
    CHECK(c->dst == CD_PITCH, "FUNC + DEST back: T1 PITCH (%u)", c->dst);
    web_enc(0, 1);
    CHECK(c->src == CS_LFO && c->src_trk == 1, "FUNC + SRC: T2 LFO (%u on T%u)", c->src, c->src_trk + 1u);
    web_enc(0, -1);
    web_button(AB_FUNC, 0);
    CHECK(c->src == CS_LFO && c->src_trk == 0, "FUNC + SRC back: T1 LFO");

    /* MODE: +- + GATE HOLD */
    web_enc(4, 1);
    CHECK(c->uni == CU_UNI && said("+ ONE WAY"), "MODE +1: + one way");
    web_enc(4, 1);
    CHECK(c->uni == CU_GATE && c->offset == 0 && shown(AMX_THR) && !shown(AMX_CLK), "MODE GATE: THRESH shown, from 0");
    web_enc(5, 10);
    CHECK(c->offset == 10 && said("OVER +10 %"), "THRESH +10 (%d)", c->offset);
    shot("gate");
    web_enc(4, 1);
    CHECK(c->uni == CU_HOLD && c->offset == 0 && shown(AMX_CLK) && !shown(AMX_THR), "MODE HOLD: CLOCK shown, no THRESH");
    web_enc(6, 2);
    CHECK(cord_hold_clk(empty) == 2 && said("HOLD T2 NOTES"), "CLOCK: T2's notes");
    shot("hold");
    web_push(4);
    CHECK(c->uni == CU_BI, "MODE pushed: +- again");

    /* no source: an OFFSET; pushed back */
    web_push(0);
    CHECK(!c->src && c->offset == 30 && !c->amount && !shown(AMX_MODE), "SRC pushed: none, its 30 %% an OFFSET");
    web_push(2);
    CHECK(!c->dst, "DEST pushed: none");

    /* a mod of mods: ADD / SCALE; a CC mod: its number */
    {
        cord_t m = *c;
        m.src = CS_LFO, m.dst = CD_M1_AMT, m.dst_trk = 0, m.amount = 40;
        cord_set(empty, &m);
        CHECK(shown(AMX_X), "onto M1 AMT: TURN shown");
        web_enc(7, 1);
        CHECK(cord_vca_mask() >> empty & 1u, "TURN: SCALE");
        shot("mamt");
        web_enc(7, -1);
        CHECK(!(cord_vca_mask() >> empty & 1u), "TURN: ADD");
        m.dst = CD_CC;
        cord_set(empty, &m);
        web_enc(7, 73);
        CHECK(cord_cc_num(empty) == 74, "a CC mod: CC 74 (%u)", cord_cc_num(empty));
        shot("cc");
    }

    /* MATRIX: two mods from T1 to T3 */
    {
        cord_t m = {0};
        uint32_t other;
        cord_clear();
        m.src = CS_LFO, m.src_trk = 0, m.dst = CD_CUTOFF, m.dst_trk = 2, m.amount = 60;
        cord_set(4, &m);
        m.src = CS_ENV, m.dst = CD_PAN, m.amount = -20;
        cord_set(9, &m);
        go("MODS");
        web_enc(1, -40);
        web_enc(1, 4);
        btn(AB_YES);
        CHECK(!strcmp(and_subs[and_ui.sub[AB_MOD]].tab, "MTRX") && mx_from == 0 && mx_to == 2,
              "YES on MODS: MATRIX, T1 to T3 (T%u to T%u)", mx_from + 1u, mx_to + 1u);
        CHECK(mx_cell(0, 2, mx_k, &other) == 2u && other == 4u, "the picked mod is mod 5 (%u)", other + 1u);
        run_ms(300);                             /* (the mods moving: the cell's light) */
        web_screen();
        CHECK(peak(AND_SCR_PAGE, 2 + 2 * 6, AND_PIC_Y + 1, 5, 4) >= 6u, "MATRIX: T1 to T3's cell lit");
        CHECK(peak(AND_SCR_PAGE, 2 + 4 * 6, AND_PIC_Y + 1 + 5 * 5, 5, 4) <= 4u, "MATRIX: T6 to T5's dark");
        shot("matrix");
        web_enc(2, 1);
        CHECK(mx_k == 1 && mx_cell(0, 2, 1, &other) && other == 9u, "MOD +1: the cell's second, mod 10");
        web_enc(3, -10);
        CHECK(cord_get(9)->amount == -30, "AMT there: mod 10's -30 %% (%d)", cord_get(9)->amount);
        shot("matrix2");
        btn(AB_YES);
        CHECK(!strcmp(and_subs[and_ui.sub[AB_MOD]].tab, "MODS") && cord_ui_sel == 9u, "YES on MATRIX: mod 10 in MODS");
        go("MTRX");
        web_enc(1, 1);
        CHECK(mx_to == 3 && mx_k == 0, "TO +1: T4");
        CHECK(!shown(AMX_MAMT) && !shown(AMX_MMODE), "an empty cell: nothing to set");
        btn(AB_YES);
        CHECK(said("NO MOD HERE") && !strcmp(and_subs[and_ui.sub[AB_MOD]].tab, "MTRX"), "YES on an empty cell: NO MOD HERE");
        shot("empty");
    }

    if (nfail) {
        printf("and_mods: %u failed\n", (unsigned)nfail);
        return 1;
    }
    printf("and_mods: all checks passed\n");
    return 0;
}
