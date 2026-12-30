/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's projects on the SD card, and the PROJECTS page that saves and loads them (FUNC + PIECE). Theo's choices
 * of 2026-11-16 (tessera-notes andamento/PROJECT_FORMAT.md; the file is a .tsp since the core migration,
 * CORE_MIGRATION.md step 8):
 *
 *   PROJECTS/NAME.TSP   one file a project, the name its file's: up to 20 of A-Z, 0-9 and space. What and_project.c
 *                       writes (the core's .tsp, Andamento's own settings in its XPID part), so a computer can copy,
 *                       rename and back them up, and the FM-1, the simulator and the plugin read tracks 1..4
 *   LAST.TSP            the autosave, at the card's root: written every 1, 2, 5 or 10 minutes when the music has
 *                       changed, and at once on the power-down warning (and_files_power_warn). OFF by default: with
 *                       it OFF nothing is ever written without a YES. With it on, LAST is loaded at power-on
 *   SETTINGS.AND        the instrument's own settings, not the music's (so a friend's project never changes them):
 *                       for now only AUTOSAVE. "ANDS", u16 format 1, u16 n, n x (u16 pid, i16 value), u32 CRC-32 of
 *                       what is before it. A pid this build doesn't know is skipped, a value clamped (as XPID)
 *
 * The card is slow (a write takes tens of milliseconds), so the page only asks: and_files_poll, from the platform's
 * main loop (platform/daisy: tessera_core_card_poll; the browser and the tests: after each input), does the work. A
 * save takes the music (and_project_save) with the audio interrupt held off, as the panel's own changes are, then
 * writes with it on; a load reads and checks the whole file first, then swaps it in with the interrupt off, so a
 * damaged file or a card pulled out never leaves half a project playing.
 *
 * The page (and_ui.c sends it FUNC + PIECE, UP / DOWN, YES, NO, the encoders and DATA while it shows):
 *   LOAD   the card's projects (LAST first, when there is one); encoder 1 or DATA picks, YES then YES again loads
 *   SAVE   the name: encoder 1 the place, encoder 2 or DATA the letter there (pushed: the rest cleared); YES saves
 *          (YES twice over another project of that name)
 *   AUTO   encoder 1: AUTOSAVE OFF, 1, 2, 5 or 10 MIN
 *   FUNC + PIECE again or UP / DOWN: the next tab; NO: a YES asked for forgotten, then HOME. */
#include "and_card.c"

#define AF_DIR "PROJECTS"
#define AF_EXT "TSP"
#define AF_LAST "LAST"                           /* LAST.TSP, at the card's root */
#define AF_LIST_MAX 64u                          /* the names the page lists (past them, the last in order aren't) */
#define AF_ARM_MS 4000u                          /* a first YES waits this long for the second */
#define AF_SETTINGS_MS 1500u                     /* SETTINGS.AND written once AUTOSAVE rests this long */

/* the instrument's own settings (SETTINGS.AND): AD_PID + AD_* (tessera-notes andamento/README.md, Number claims) */
#define AD_PID 0xE600u
enum { AD_AUTOSAVE, AD_NPRM };
static const char *const AD_AUTO_NAMES[] = {"OFF", "1 MIN", "2 MIN", "5 MIN", "10 MIN"};
static const uint8_t AD_AUTO_MIN[] = {0, 1, 2, 5, 10};
static const param_desc_t AD_DESC[AD_NPRM] = {
    [AD_AUTOSAVE] = {"AUTOSAVE", F_ENUM, 0, 4, 0, AD_AUTO_NAMES, 0},   /* 0: OFF, nothing written (the default) */
};

enum { AF_LOAD, AF_SAVE, AF_AUTO, AF_NTAB };
static const char *const AF_TAB[AF_NTAB] = {"LOAD", "SAVE", "AUTO"};
enum { AF_IDLE, AF_BOOT, AF_LIST, AF_DO_SAVE, AF_DO_LOAD };
static const char AF_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";   /* encoder 2's letters, in turn */

static uint8_t af_buf[TSP_MAX] AND_SDRAM;        /* a project on its way to or from the card */

static struct {
    uint8_t job, tab, card, listed, edited, armed, last;
    uint8_t ad[AD_NPRM];                         /* the instrument's settings (SETTINGS.AND) */
    uint16_t pick, n;                            /* LOAD: the one picked, of n (LAST, then the list) */
    uint8_t pos;                                 /* SAVE: the place in the name */
    char edit[AC_NAME_MAX + 1u];                 /* SAVE: the name as typed, AC_NAME_MAX places, spaces for none */
    ac_name_t want;                              /* the name of the save or load asked for */
    ac_name_t list[AF_LIST_MAX];
    uint32_t armed_ms, set_ms, auto_ms, auto_crc;
    int32_t got;                                 /* the last job's AC_* (the tests read it) */
} af;

/* -------------------------------------------------------------- the card --- */
/* a .tsp the core takes (the length, every part's bounds, the CRC): ac_load's check */
static int af_whole(const uint8_t *p, uint32_t n) { return n >= 16u && n <= TSP_MAX && tsp_valid(p, n); }

static void af_say(int r) { and_ui_say(AC_SAY[r < (int)(sizeof AC_SAY / sizeof AC_SAY[0]) ? r : AC_FAILED]); }

/* the name as typed: its spaces at the ends left off, into s */
static void af_trim(char *s, const char *e)
{
    uint32_t a = 0, b = (uint32_t)strlen(e);
    while (e[a] == ' ')
        a++;
    while (b > a && e[b - 1u] == ' ')
        b--;
    memcpy(s, e + a, b - a);
    s[b - a] = 0;
}

static void af_edit_set(const char *name)
{
    uint32_t i;
    for (i = 0; i < AC_NAME_MAX; i++)
        af.edit[i] = ' ';
    af.edit[AC_NAME_MAX] = 0;
    for (i = 0; name[i] && i < AC_NAME_MAX; i++)
        af.edit[i] = name[i];
}

/* the card's projects, and LAST */
static void af_list(void)
{
    int32_t n = ac_list(AF_DIR, AF_EXT, af.list, AF_LIST_MAX);
    af.card = (uint8_t)(n >= 0);
    af.n = (uint16_t)(n > 0 ? n : 0);
    af.last = 0;
    if (af.card && and_card_hw_get(AF_LAST "." AF_EXT, af_buf, TSP_MAX) > 0)
        af.last = 1;
    af.n = (uint16_t)(af.n + af.last);
    if (af.pick >= af.n)
        af.pick = (uint16_t)(af.n ? af.n - 1u : 0u);
    af.listed = 1;
    if (!af.edited && !and_proj_name[0] && af.card) {   /* (a new project: the first PROJECT N not on the card) */
        uint32_t k, i;
        ac_name_t s;
        for (k = 1; k < 1000u; k++) {
            char *q = s + 8;
            uint32_t d;
            str_cpy(s, "PROJECT ", sizeof s);
            for (d = k >= 100u ? 100u : k >= 10u ? 10u : 1u; d; d /= 10u)
                *q++ = (char)('0' + k / d % 10u);
            *q = 0;
            for (i = 0; i < af.n - af.last && strcmp(af.list[i], s); i++) ;
            if (i == af.n - af.last)
                break;
        }
        af_edit_set(s);
    }
}
/* the LOAD list's entry i: LAST first, when it is there */
static const char *af_entry(uint32_t i)
{
    return af.last && i == 0 ? AF_LAST : i - af.last < AF_LIST_MAX ? af.list[i - af.last] : "";
}

/* the music into af_buf (its name with it, in XPID): its length, 0 when it didn't fit */
static uint32_t af_pack(const char *name)
{
    char was[AC_NAME_MAX + 1u];
    uint32_t n;
    str_cpy(was, and_proj_name, sizeof was);
    str_cpy(and_proj_name, name, sizeof and_proj_name);
    TESS_IRQ_OFF();
    n = and_project_save(af_buf, TSP_MAX);
    TESS_IRQ_ON();
    if (!n)
        str_cpy(and_proj_name, was, sizeof and_proj_name);
    return n;
}

static int af_save(const char *name)
{
    uint32_t n = af_pack(name);
    int r = n ? ac_save(AF_DIR, name, AF_EXT, af_buf, n) : AC_TOO_BIG;
    if (r == AC_OK)
        af.edited = 0, af_list();
    return r;
}

/* PROJECTS/name.TSP (LAST: the autosave) in place of the music */
static int af_load(const char *name)
{
    uint32_t len;
    int last = !strcmp(name, AF_LAST) && af.last, r;
    r = last ? ac_load("", AF_LAST, AF_EXT, af_buf, TSP_MAX, &len, af_whole)
             : ac_load(AF_DIR, name, AF_EXT, af_buf, TSP_MAX, &len, af_whole);
    if (r != AC_OK)
        return r;
    TESS_IRQ_OFF();
    r = and_project_load(af_buf, len) ? AC_DAMAGED : AC_OK;
    TESS_IRQ_ON();
    if (r != AC_OK)
        return r;
    if (!last)                                   /* (the file's name is the project's; LAST keeps the one inside) */
        str_cpy(and_proj_name, name, sizeof and_proj_name);
    else if (!ac_name_ok(and_proj_name))
        and_proj_name[0] = 0;
    af_edit_set(and_proj_name);
    af.edited = 0;
    af.auto_crc = last ? ac_crc32(af_buf, len) : 0u;   /* (LAST holds it: no autosave until it changes; another
                                                         * project loaded: the next autosave writes it to LAST) */
    return AC_OK;
}

/* SETTINGS.AND */
static void af_settings_save(void)
{
    uint8_t b[8 + 4 * AD_NPRM + 4];
    uint32_t n = 0, k, c;
    memcpy(b, "ANDS", 4);
    b[4] = 1, b[5] = 0, b[6] = AD_NPRM, b[7] = 0;
    for (n = 8, k = 0; k < AD_NPRM; k++, n += 4) {
        b[n] = (uint8_t)((AD_PID + k) & 255u), b[n + 1] = (uint8_t)((AD_PID + k) >> 8);
        b[n + 2] = af.ad[k], b[n + 3] = 0;
    }
    c = ac_crc32(b, n);
    b[n] = (uint8_t)c, b[n + 1] = (uint8_t)(c >> 8), b[n + 2] = (uint8_t)(c >> 16), b[n + 3] = (uint8_t)(c >> 24);
    if (ac_save("", "SETTINGS", "AND", b, n + 4u) != AC_OK)
        af_say(AC_FAILED);
}
static int af_settings_whole(const uint8_t *b, uint32_t n)
{
    uint32_t k;
    if (n < 12u || memcmp(b, "ANDS", 4) || b[4] != 1 || b[5] || (k = b[6] | (uint32_t)b[7] << 8, 8u + 4u * k + 4u != n))
        return 0;
    return ac_crc32(b, n - 4u) == (b[n - 4] | (uint32_t)b[n - 3] << 8 | (uint32_t)b[n - 2] << 16 | (uint32_t)b[n - 1] << 24);
}
static void af_settings_load(void)
{
    static uint8_t b[256];
    uint32_t n, i;
    memset(af.ad, 0, sizeof af.ad);              /* (the defaults; no file, a damaged one: them) */
    if (ac_load("", "SETTINGS", "AND", b, sizeof b, &n, af_settings_whole) != AC_OK)
        return;
    for (i = 8; i + 8u <= n; i += 4) {
        uint32_t pid = b[i] | (uint32_t)b[i + 1] << 8;
        int32_t v = (int16_t)(b[i + 2] | (uint32_t)b[i + 3] << 8);
        if (pid >= AD_PID && pid < AD_PID + AD_NPRM)
            af.ad[pid - AD_PID] = (uint8_t)clamp(v, AD_DESC[pid - AD_PID].min, AD_DESC[pid - AD_PID].max);
    }
}

/* the autosave, if on and due (or now: the power-down warning), when the music changed since LAST was written */
static void af_autosave(int now)
{
    uint32_t n, c;
    if (!af.ad[AD_AUTOSAVE] || (!now && fm1_ms - af.auto_ms < 60000u * AD_AUTO_MIN[af.ad[AD_AUTOSAVE]]))
        return;
    af.auto_ms = fm1_ms;
    if (!(n = af_pack(and_proj_name)) || (c = ac_crc32(af_buf, n)) == af.auto_crc)
        return;
    if (ac_save("", AF_LAST, AF_EXT, af_buf, n) == AC_OK)
        af.auto_crc = c, af.last = 1;
}

/* the platform's main loop, often (it returns at once with nothing to do) */
static void and_files_poll(void)
{
    uint32_t job = af.job;
    af.job = AF_IDLE;
    if (job == AF_BOOT) {                        /* (power-on: the settings, then LAST if AUTOSAVE is on) */
        af_settings_load();
        af.auto_ms = fm1_ms;
        af_list();
        if (af.ad[AD_AUTOSAVE] && af.last && af_load(AF_LAST) == AC_OK)
            af_list();
    } else if (job == AF_LIST) {
        af_list();
        if (!af.card)
            af_say(AC_NO_CARD);
    } else if (job == AF_DO_SAVE) {
        af.got = af_save(af.want);
        and_ui_say(af.got == AC_OK ? "SAVED" : AC_SAY[af.got]);
    } else if (job == AF_DO_LOAD) {
        af.got = af_load(af.want);
        and_ui_say(af.got == AC_OK ? "LOADED" : AC_SAY[af.got]);
        if (af.got != AC_OK)
            af_list();
    }
    if (af.set_ms && fm1_ms - af.set_ms >= AF_SETTINGS_MS) {
        af.set_ms = 0;
        af_settings_save();
    }
    af_autosave(0);
}

/* the power is about to go (the platform's warning: on the Seed, platform/daisy/main.cpp): LAST written now, if AUTOSAVE is on */
static void and_files_power_warn(void) { af_autosave(1); }

/* power-on: the card read at the first and_files_poll */
static void and_files_boot(void) { af.job = AF_BOOT; }

/* ------------------------------------------------------------- the page --- */
static void af_open(void)
{
    if (and_ui.page == AND_FILES)
        af.tab = (uint8_t)((af.tab + 1u) % AF_NTAB);
    else if (!af.edited)
        af_edit_set(and_proj_name);
    and_ui.page = AND_FILES;
    and_ui.hot = -1;
    af.armed = 0;
    af.job = af.job ? af.job : AF_LIST;          /* (the card may have changed: read it again) */
}
static void af_tab(int32_t d)
{
    af.tab = (uint8_t)((af.tab + AF_NTAB + (uint32_t)d) % AF_NTAB);
    af.armed = 0;
}

static int af_armed(void) { return af.armed && fm1_ms - af.armed_ms < AF_ARM_MS; }
static void af_arm(void) { af.armed = 1, af.armed_ms = fm1_ms; }

/* NO: a YES asked for, forgotten (1), else nothing (0: and_ui.c goes HOME) */
static int af_no(void)
{
    if (!af_armed())
        return 0;
    af.armed = 0;
    return 1;
}

static void af_yes(void)
{
    ac_name_t s;
    uint32_t i;
    if (af.tab == AF_LOAD) {
        if (!af.n) {
            af_say(af.card ? AC_MISSING : AC_NO_CARD);
            return;
        }
        if (!af_armed()) {
            af_arm();
            return;
        }
        af.armed = 0;
        str_cpy(af.want, af_entry(af.pick), sizeof af.want);
        af.job = AF_DO_LOAD;
    } else if (af.tab == AF_SAVE) {
        af_trim(s, af.edit);
        if (!ac_name_ok(s)) {
            and_ui_say("NAME?");
            return;
        }
        for (i = af.last; i < af.n && strcmp(af_entry(i), s); i++) ;
        if (i < af.n && !af_armed()) {           /* (one of that name on the card: YES again replaces it) */
            af_arm();
            return;
        }
        af.armed = 0;
        str_cpy(af.want, s, sizeof af.want);
        af.job = AF_DO_SAVE;
    }
}

/* encoder i (0..7) or DATA (i 8) turned n detents */
static void af_enc(uint32_t i, int32_t n)
{
    af.armed = 0;
    if (af.tab == AF_LOAD && (i == 0 || i == AND_NENC) && af.n) {
        int32_t p = (int32_t)af.pick + n;
        af.pick = (uint16_t)(p < 0 ? 0 : p >= af.n ? af.n - 1 : p);
    } else if (af.tab == AF_SAVE && i == 0) {
        int32_t p = (int32_t)af.pos + n;
        af.pos = (uint8_t)(p < 0 ? 0 : p >= (int32_t)AC_NAME_MAX ? AC_NAME_MAX - 1u : (uint32_t)p);
    } else if (af.tab == AF_SAVE && (i == 1 || i == AND_NENC)) {
        int32_t k = (int32_t)(strchr(AF_CHARS, af.edit[af.pos]) ? strchr(AF_CHARS, af.edit[af.pos]) - AF_CHARS : 0);
        int32_t m = (int32_t)sizeof AF_CHARS - 1;
        af.edit[af.pos] = AF_CHARS[((k + n) % m + m) % m];
        af.edited = 1;
    } else if (af.tab == AF_AUTO && i == 0) {
        af.ad[AD_AUTOSAVE] = (uint8_t)clamp((int32_t)af.ad[AD_AUTOSAVE] + n, AD_DESC[AD_AUTOSAVE].min,
                                            AD_DESC[AD_AUTOSAVE].max);
        af.set_ms = fm1_ms | 1u;
        af.auto_ms = fm1_ms;                     /* (the first autosave a whole interval from now) */
    }
}
static void af_push(uint32_t i)
{
    uint32_t k;
    af.armed = 0;
    if (af.tab == AF_SAVE && i == 0) {           /* (encoder 1 pushed: the name cleared from the place on) */
        for (k = af.pos; k < AC_NAME_MAX; k++)
            af.edit[k] = ' ';
        af.edited = 1;
    }
}

/* the page screen's picture and the dial screen */
static void af_row(int32_t y, const char *s, int sel, int mark)
{
    if (sel) {
        and_fill(0, y - 1, AND_W, 9, 15);
        and_text(2, y, s, 0, AC_NAME_MAX);
    } else {
        and_text(2, y, s, 12, AC_NAME_MAX);
    }
    if (mark)                                    /* (the one playing: a mark at the right) */
        and_fill(AND_W - 5, y + 2, 3, 3, sel ? 0 : 12);
}

static void af_draw_page(void)
{
    char t[24];
    int32_t y = AND_PIC_Y + 1;
    uint32_t i;
    if (and_recent(and_ui.say_ms))
        t[0] = '!', str_cpy(t + 1, and_ui.say, sizeof t - 1);
    else
        str_cpy(t, af.tab == AF_LOAD ? "LOAD" : af.tab == AF_SAVE ? "SAVE AS" : "AUTOSAVE", sizeof t);
    and_head(t, 0, af.card ? "" : "NO SD");
    if (af.tab == AF_LOAD) {
        uint32_t first = af.pick < 2u ? 0u : af.pick - 2u;
        if (af_armed()) {                        /* (the second YES: what goes, what comes) */
            and_text(2, y, "LOAD", 7, 4);
            and_text(32, y, af_entry(af.pick), 15, AC_NAME_MAX - 4u);
            and_text(2, y + 12, "IN PLACE OF", 7, 11);
            and_text(2, y + 21, and_proj_name[0] ? and_proj_name : "THIS PROJECT", 12, AC_NAME_MAX);
            and_text(2, y + 32, "YES AGAIN TO LOAD", 15, 17);
            return;
        }
        if (!af.n) {
            and_text(2, y + 12, af.card ? "NO PROJECTS YET" : "NO SD CARD", 12, 16);
            and_text(2, y + 24, af.card ? "SAVE ONE ON SAVE" : "PUT ONE IN", 7, 16);
            return;
        }
        if (first + 5u > af.n)
            first = af.n > 5u ? af.n - 5u : 0u;
        for (i = first; i < af.n && i < first + 5u; i++, y += 8) {
            const char *s = af_entry(i);
            af_row(y, af.last && i == 0 ? "LAST (AUTOSAVE)" : s, i == af.pick,
                   !(af.last && i == 0) && !strcmp(s, and_proj_name));
        }
    } else if (af.tab == AF_SAVE) {
        ac_name_t s;
        uint32_t k;
        and_text(2, y, "NAME", 7, 4);
        for (k = 0; k < AC_NAME_MAX; k++) {      /* (a place each, 6 px; the place being typed underlined) */
            char c[2] = {af.edit[k], 0};
            if (c[0] != ' ')
                and_text(4 + 6 * (int32_t)k, y + 11, c, k == af.pos ? 15 : 12, 1);
            and_fill(4 + 6 * (int32_t)k, y + 19, 5, 1, k == af.pos ? 15 : 3);
        }
        af_trim(s, af.edit);
        for (k = af.last; k < af.n && strcmp(af_entry(k), s); k++) ;
        and_text(2, y + 32, af_armed() ? "YES AGAIN TO REPLACE" : k < af.n ? "YES SAVES OVER IT" : "YES TO SAVE",
                 af_armed() ? 15 : 7, 20);
    } else {
        and_text(2, y, "AUTOSAVE TO LAST", 7, 16);
        and_text2(2, y + 11, AD_AUTO_NAMES[af.ad[AD_AUTOSAVE]], 15, 6);
        and_text(2, y + 32, af.ad[AD_AUTOSAVE] ? "LAST LOADS AT START" : "OFF: NOTHING WRITTEN", 7, 20);
    }
}

static void af_draw_dials(void)
{
    char v[8];
    uint32_t i, used = 0;
    and_target(AND_SCR_DIAL);
    and_clear();
    memset(and_cellv, 0, sizeof and_cellv);
    if (af.tab == AF_LOAD && af.n) {
        uint32_t k = af.pick + 1u;
        v[0] = (char)('0' + k / 10u % 10u), v[1] = (char)('0' + k % 10u), v[2] = 0;
        and_cell(0, "PICK", k < 10u ? v + 1 : v, (int32_t)(af.n > 1u ? af.pick * 1000u / (af.n - 1u) : 0u), 0, 0);
        used = 1;
    } else if (af.tab == AF_SAVE) {
        char c[2] = {af.edit[af.pos] == ' ' ? '-' : af.edit[af.pos], 0};
        uint32_t k = af.pos + 1u;
        v[0] = (char)('0' + k / 10u), v[1] = (char)('0' + k % 10u), v[2] = 0;
        and_cell(0, "PLACE", k < 10u ? v + 1 : v, (int32_t)(af.pos * 1000u / (AC_NAME_MAX - 1u)), 0, 0);
        and_cell(1, "CHAR", c, -1, 1, 0);
        used = 2;
    } else if (af.tab == AF_AUTO) {
        and_cell(0, "AUTO", AD_AUTO_NAMES[af.ad[AD_AUTOSAVE]], -1, 1, 0);
        used = 1;
    }
    for (i = used; i < AND_NENC; i++)
        and_text((int32_t)(i % 4u) * 32 + 14, (int32_t)(i / 4u) * 32 + 13, "-", 3, 1);
}

static void af_draw(void)
{
    and_text_log_reset();
    af_draw_dials();
    and_target(AND_SCR_PAGE);
    and_clear();
    af_draw_page();
    and_tabs(AF_TAB, AF_NTAB, af.tab);
}
