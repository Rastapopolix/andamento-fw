/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* MODS and MATRIX, MOD's last two sub-pages: the project's mods (Tessera's cords, firmware/src/cord.c), as the FM-1's
 * MODS (ui_cords.c) and MATRIX (ui_matrix.c) pages show them, laid out for Andamento's two screens. The mods are the
 * core's, saved in the .tsp as they are on the FM-1: nothing of this page's own is saved.
 *
 *   MODS    the page screen: the mods five at a time, the selected one inverted: its number, the source (on its
 *           track's plate: "1 LFO", its MODE after it as the FM-1's: "+" one way, "^" GATE, "=" HOLD), the
 *           destination ("3 CUTOFF"), and the move, a bar from the middle with a mark where
 *           the mod has it now. The dial screen, the selected mod: SOURCE, MOD (which one, 1..32), DEST, AMOUNT (a
 *           mod with no source: OFFSET, a fixed move), then MODE (+- both ways, + one way, GATE, HOLD), THRESHOLD (a
 *           GATE's), CLOCK (a HOLD's: its bar, or T1..T4's notes), and ADD / SCALE (a mod of mods) or the CC number (a
 *           CC mod). These are the FM-1's KNOB 1..4, with OCT+ and the OCT- holds on encoders of their own.
 *   MATRIX  the page screen: 8 x 8, source track down, destination track across, a cell lit as brightly as its mods
 *           move now (ui_matrix.c mx_level); the picked row and column banded, the cell boxed, its mod spelled out at
 *           the right. The dial screen: FROM, TO, which of the cell's mods, then that mod's AMOUNT, MODE, THRESHOLD,
 *           CLOCK and ADD / SCALE.
 *   YES     MODS: the selected mod in MATRIX (its tracks' cell); MATRIX: the picked mod in MODS.
 *   FUNC    held while SOURCE or DEST turns: a track (a group of destinations, "T3 FEEL") at a time.
 *
 * The lists, their order and their rules are the FM-1's own (ui_cords.c cu_walk, cu_src_at, cu_knob; ui_matrix.c
 * mx_cell): the FM-1's UI files are in every build's unit (core_ui_sources.h), only never run on Andamento, so this
 * file calls their list functions and draws its own screens. The selected mod is theirs too (cord_ui_sel, mx_from ..).
 * Included by and_ui.c after the pictures (and_pics.c); its pids AMX_PID + AMX_* are views (andamento/README.md, Number
 * claims), never saved. */

static const char *const AMX_MODES[] = {"+-", "+", "GATE", "HOLD", 0};
static const char *const AMX_CLKS[] = {"BAR", "T1", "T2", "T3", "T4", 0};
static const char *const AMX_TURNS[] = {"ADD", "SCALE", 0};
static const char *const AMX_TRKS[] = {"T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8", 0};

static uint32_t amx_base(uint32_t x) { return x >= AMX_MAMT ? x - (AMX_MAMT - AMX_AMT) : x; }
/* the mod cell x is about: MODS' the selected one, MATRIX's the cell's picked one; CORD_LIVE none (FROM, TO, PICK,
 * or an empty cell) */
static uint32_t amx_cord(uint32_t x)
{
    uint32_t i;
    if (x < AMX_FROM)
        return cord_ui_sel < CORD_LIVE ? cord_ui_sel : 0u;
    if (x < AMX_MAMT)
        return CORD_LIVE;
    (void)mx_cell(mx_from, mx_to, mx_k, &i);
    return i;
}
static int amx_mamt(const cord_t *c) { return c->dst >= CD_M1_AMT && c->dst <= CD_M16_AMT; }

static const param_desc_t *amx_desc(uint32_t x)
{
    static param_desc_t d;
    uint32_t i = amx_cord(x), b = amx_base(x);
    const cord_t *c = i < CORD_LIVE ? cord_get(i) : 0;
    memset(&d, 0, sizeof d);
    d.fmt = F_INT;
    if (x == AMX_FROM || x == AMX_TO) {
        d.label = x == AMX_FROM ? "FROM" : "TO", d.fmt = F_ENUM, d.max = NTRK - 1, d.names = AMX_TRKS;
        d.def = (int16_t)(x == AMX_FROM ? mx_from : mx_to);   /* (pushed: stays) */
        return &d;
    }
    if (x == AMX_PICK) {
        uint32_t n = mx_cell(mx_from, mx_to, 0, &i);
        d.label = "MOD";
        d.max = (int16_t)(n > 1u ? n - 1u : n);   /* (one mod: still shown, 0..1, turning stays on it) */
        return &d;
    }
    if (!c)
        return &d;                               /* (an empty cell: nothing to set) */
    switch (b) {
    case AMX_SRC: d.label = "SRC", d.max = (int16_t)(CU_NSRC - 1u); break;
    case AMX_MOD: d.label = "MOD", d.max = CORD_LIVE - 1, d.def = (int16_t)i; break;
    case AMX_DST: d.label = "DEST", d.max = (int16_t)(cu_ndst(c) - 1u); break;
    case AMX_AMT: d.label = c->src ? "AMT" : "OFFSET", d.fmt = F_BIPCT, d.min = -100, d.max = 100; break;
    case AMX_MODE:
        if (!c->src)
            break;
        d.label = "MODE", d.fmt = F_ENUM, d.names = AMX_MODES, d.max = CU_HOLD;
        d.min = d.def = (int16_t)(cord_bipolar(c->src, c->src_trk) ? CU_BI : CU_UNI);   /* (a 0..1 source: + already) */
        break;
    case AMX_THR:
        if (!cord_gate(c))
            break;
        d.label = "THRESH", d.fmt = F_BIPCT, d.max = 100;
        d.min = (int16_t)(cord_bipolar(c->src, c->src_trk) ? -100 : 0);
        d.def = (int16_t)(d.min ? 0 : 50);
        break;
    case AMX_CLK:
        if (c->uni != CU_HOLD)
            break;
        d.label = "CLOCK", d.fmt = F_ENUM, d.names = AMX_CLKS, d.max = 4;
        break;
    case AMX_X:
        if (amx_mamt(c))
            d.label = "TURN", d.fmt = F_ENUM, d.names = AMX_TURNS, d.max = 1;
        else if (c->dst == CD_CC)
            d.label = "CC", d.max = 119, d.def = 1;
        break;
    }
    return &d;
}

static int32_t amx_get(uint32_t x)
{
    uint32_t i = amx_cord(x), b = amx_base(x);
    const cord_t *c;
    if (x == AMX_FROM)
        return mx_from;
    if (x == AMX_TO)
        return mx_to;
    if (x == AMX_PICK)
        return mx_k;
    if (i >= CORD_LIVE)
        return 0;
    c = cord_get(i);
    switch (b) {
    case AMX_SRC: return (int32_t)cu_src_of(c);
    case AMX_MOD: return (int32_t)i;
    case AMX_DST: return (int32_t)cu_dst_of(c);
    case AMX_AMT: return cu_pct(c);
    case AMX_MODE: return c->uni == CU_BI && !cord_bipolar(c->src, c->src_trk) ? CU_UNI : c->uni;
    case AMX_THR: return c->offset;
    case AMX_CLK: return (int32_t)cord_hold_clk(i);
    case AMX_X: return amx_mamt(c) ? (int32_t)(cord_vca_mask() >> i & 1u) : (int32_t)cord_cc_num(i);
    }
    return 0;
}

/* a source's name: "T1 LFO" (a track's), "ENERGY" (the project's); "--" none */
static void amx_src_full(char *b, const cord_t *c)
{
    const char *n = c->src ? cord_src_name(c->src) : 0;
    b[0] = 0;
    if (!n) {
        str_cpy(b, "--", 3);
        return;
    }
    if (cu_src_trk(c->src))
        b[0] = 'T', b[1] = (char)('1' + c->src_trk % NTRK), b[2] = ' ', b[3] = 0;
    str_cpy(b + strlen(b), n, 9);
}
/* a destination's: "T3 CUTOFF", "SF1 MIX" (the project's) */
static int amx_dst_trk(const cord_t *c) { return c->dst && !cu_global(c->dst); }
static void amx_dst_full(char *b, const cord_t *c)
{
    b[0] = 0;
    if (!c->dst) {
        str_cpy(b, "--", 3);
        return;
    }
    if (amx_dst_trk(c))
        b[0] = 'T', b[1] = (char)('1' + c->dst_trk % NTRK), b[2] = ' ', b[3] = 0;
    str_cpy(b + strlen(b), cu_dst_name(c), 12);
}

/* a list's entry e's group: SOURCE's, its track (the project's last); DEST's, its track and group ("T3 FEEL") */
static uint32_t amx_grp(uint32_t x, const cord_t *c, uint32_t e)
{
    cu_walk_t w;
    if (!e)
        return 0xFFFFFFFFu;
    if (x == AMX_SRC)
        return e <= NTRK * CU_SPT ? (e - 1u) / CU_SPT : NTRK;
    cu_walk(c, e, &w);
    return w.tr << 8 | w.grp;
}
/* FUNC held: from entry cur to the next group's first (up) or this group's first, or the last one's (down) */
static int32_t amx_jump(uint32_t x, const cord_t *c, int32_t cur, int32_t up, int32_t n)
{
    uint32_t g = amx_grp(x, c, (uint32_t)cur);
    int32_t e = cur;
    if (up) {
        while (e + 1 < n && amx_grp(x, c, (uint32_t)(e + 1)) == g)
            e++;
        return e + 1 < n ? e + 1 : cur;
    }
    if (e > 0 && amx_grp(x, c, (uint32_t)(e - 1)) != g)   /* (at its group's first already: the last group's) */
        g = amx_grp(x, c, (uint32_t)--e);
    while (e > 0 && amx_grp(x, c, (uint32_t)(e - 1)) == g)
        e--;
    return e;
}

static void amx_pct(char *b, const char *pre, int32_t v)
{
    char n[8];
    str_cpy(b, pre, 16);
    fmt_int(n, v < 0 ? -v : v);
    str_cpy(b + strlen(b), v < 0 ? "-" : v > 0 ? "+" : "", 2);
    str_cpy(b + strlen(b), n, 8);
    str_cpy(b + strlen(b), " %", 3);
}

static void amx_set(uint32_t x, int32_t v)
{
    uint32_t i = amx_cord(x), b = amx_base(x);
    const param_desc_t *d = amx_desc(x);
    cord_t c;
    char s[24];
    int32_t cur = amx_get(x);
    if (d->max <= d->min && x != AMX_PICK)
        return;
    if (x == AMX_FROM || x == AMX_TO) {
        if (x == AMX_FROM) mx_from = (uint8_t)clamp(v, 0, NTRK - 1);
        else mx_to = (uint8_t)clamp(v, 0, NTRK - 1);
        mx_k = 0;
        return;
    }
    if (x == AMX_PICK) {
        uint32_t n = mx_cell(mx_from, mx_to, 0, &i);
        if (n)
            mx_k = (uint8_t)(((v % (int32_t)n) + (int32_t)n) % (int32_t)n);   /* (round the cell's mods) */
        return;
    }
    if (i >= CORD_LIVE)
        return;
    if (b == AMX_MOD) {
        cord_ui_sel = (uint8_t)clamp(v, 0, CORD_LIVE - 1);
        return;
    }
    c = *cord_get(i);
    if (b == AMX_SRC || b == AMX_DST) {            /* (FUNC: a track, or a group, at a time) */
        int32_t n = d->max + 1;
        if (and_ui.held[AB_FUNC] && v != cur)
            v = amx_jump(b, &c, cur, v > cur, n);
        v = clamp(v, 0, n - 1);
    } else {
        v = clamp(v, d->min, d->max);
    }
    switch (b) {
    case AMX_SRC:                                 /* (ui_cords.c cu_knob's KNOB 1) */
        c.src = (uint8_t)cu_src_at((uint32_t)v, &c.src_trk);
        if (c.uni >= CU_GATE && !c.src) { c.uni = CU_BI; c.offset = 0; }
        if (c.uni == CU_GATE && c.offset < 0 && !cord_bipolar(c.src, c.src_trk)) c.offset = 0;
        if (c.src && !c.amount && c.uni != CU_GATE) { c.amount = c.offset; c.offset = 0; }
        if (!c.src && c.amount) { c.offset = c.amount; c.amount = 0; }
        amx_src_full(s, &c);
        break;
    case AMX_DST: {                               /* (.. KNOB 3: connected, a move to hear at once) */
        int was = c.dst != CD_OFF;
        if (v) cu_dst_set(&c, (uint32_t)v);
        else c.dst = CD_OFF, c.dst_trk = 0u;
        if (!was && c.dst && !c.amount && !c.offset) {
            if (c.src) c.amount = 50;
            else c.offset = 25;
        }
        amx_dst_full(s, &c);
        break;
    }
    case AMX_AMT:
        if (c.src) c.amount = (int8_t)v;
        else c.offset = (int8_t)v;
        s[0] = 0;
        break;
    case AMX_MODE: {                              /* (.. OCT+, cu_polarity: GATE's threshold from the middle) */
        int bip = cord_bipolar(c.src, c.src_trk);
        c.uni = (uint8_t)v;
        c.offset = c.uni == CU_GATE ? (int8_t)(bip ? 0 : 50) : 0;
        if (c.uni == CU_GATE)
            amx_pct(s, "OVER ", c.offset);
        else
            str_cpy(s, c.uni == CU_HOLD ? "HOLD A BAR" : c.uni == CU_UNI && bip ? "+ ONE WAY" : "+- BOTH WAYS", sizeof s);
        break;
    }
    case AMX_THR:                                 /* (.. OCT- + KNOB 4) */
        c.offset = (int8_t)v;
        amx_pct(s, "OVER ", v);
        break;
    case AMX_CLK:                                 /* (.. OCT- + KNOB 1 on a HOLD) */
        cord_hold_clk_set(i, (uint32_t)v);
        if (v) str_cpy(s, "HOLD T1 NOTES", sizeof s), s[6] = (char)('0' + v);
        else str_cpy(s, "HOLD A BAR", sizeof s);
        and_ui_say(s);
        return;
    case AMX_X:                                   /* (.. OCT- + KNOB 3: a mod of mods, or a CC's number) */
        if (amx_mamt(&c)) {
            cord_vca_load(v ? cord_vca_mask() | 1u << i : cord_vca_mask() & ~(1u << i));
            and_ui_say(v ? "SCALES IT" : "ADDS TO IT");
        } else {
            cord_cc_set(i, (uint32_t)v);
        }
        return;
    }
    (void)cord_set(i, &c);
    if (s[0])
        and_ui_say(s);
}

static const char *amx_name(uint32_t x)
{
    static const char *const N[AMX_NPRM] = {"SOURCE", "MOD", "DESTINATION", "AMOUNT", "MODE", "THRESHOLD", "HOLD CLOCK",
                                           "", "FROM", "TO", "MOD", "AMOUNT", "MODE", "THRESHOLD", "HOLD CLOCK", ""};
    return x < AMX_NPRM ? N[x] : "";
}

/* the dial screen's cell k for view x: the names as short as the FM-1's Mono has them ("1LFO", "3CUT1", "M3%") */
static void amx_cell(uint32_t k, uint32_t x, int hot)
{
    const param_desc_t *d = amx_desc(x);
    uint32_t i = amx_cord(x), b = amx_base(x);
    int32_t v = amx_get(x);
    char t[16], a[8];
    const cord_t *c = i < CORD_LIVE ? cord_get(i) : 0;
    t[0] = 0;
    if (x == AMX_FROM || x == AMX_TO) {
        and_cell(k, d->label, AMX_TRKS[v % NTRK], -1, 1, hot);
        return;
    }
    if (x == AMX_PICK) {
        uint32_t n = mx_cell(mx_from, mx_to, mx_k, &i);
        t[0] = 'M', fmt_int(t + 1, (int32_t)i + 1);
        and_cell(k, d->label, n ? t : "--", -1, 1, hot);
        return;
    }
    if (!c)
        return;
    switch (b) {
    case AMX_SRC:
        if (!c->src) {
            str_cpy(t, "--", 3);
        } else {
            if (cu_src_trk(c->src))
                t[0] = (char)('1' + c->src_trk % NTRK), t[1] = 0;
            and_abbr(a, cord_src_name(c->src));
            str_cpy(t + strlen(t), a, 5);
        }
        and_cell(k, d->label, t, -1, 1, hot);
        return;
    case AMX_MOD:
        fmt_int(t, v + 1);
        and_cell(k, d->label, t, v * 1000 / (CORD_LIVE - 1), 0, hot);
        return;
    case AMX_DST:
        if (!c->dst) {
            str_cpy(t, "--", 3);
        } else {
            if (amx_dst_trk(c))
                t[0] = (char)('1' + c->dst_trk % NTRK), t[1] = 0;
            and_abbr(a, cu_dst_mono(c));
            str_cpy(t + strlen(t), a, 5);
        }
        and_cell(k, d->label, t, -1, 1, hot);
        return;
    case AMX_AMT:
    case AMX_THR:
        fmt_int(t, v < 0 ? -v : v);
        if (v) {
            memmove(t + 1, t, strlen(t) + 1u);
            t[0] = v < 0 ? '-' : '+';
        }
        if (strlen(t) < 5u)
            str_cpy(t + strlen(t), "%", 2);
        and_cell(k, d->label, t, (v - d->min) * 1000 / (d->max - d->min), 0, hot);
        return;
    case AMX_MODE:
    case AMX_CLK:
        and_cell(k, d->label, d->names[v - 0], -1, 1, hot);
        return;
    case AMX_X:
        if (d->names)
            and_cell(k, d->label, d->names[v & 1], -1, 1, hot);
        else
            fmt_int(t, v), and_cell(k, d->label, t, v * 1000 / 119, 0, hot);
        return;
    }
}

/* ------------------------------------------------------------ MODS --- */
#define AMX_ROWS 5                                /* rows of 8 px in the picture's 41 */
static void amx_plate(int32_t x, int32_t y, uint32_t tr, int sel)   /* a track's number on a plate */
{
    char s[2] = {(char)('1' + tr % NTRK), 0};
    and_fill(x - 1, y, 7, 7, sel ? 0u : 3u);
    and_text(x, y, s, 15u, 1);
}
/* a name in n characters: its spaces out when it is longer ("SWARM1") */
static const char *amx_fit(const char *s, uint32_t n)
{
    static char b[16];
    uint32_t i, k = 0;
    if (strlen(s) <= n)
        return s;
    for (i = 0; s[i] && k + 1u < sizeof b; i++)
        if (s[i] != ' ')
            b[k++] = s[i];
    b[k] = 0;
    return b;
}
static void amx_row(int32_t y, uint32_t i)
{
    const cord_t *c = cord_get(i);
    int sel = i == cord_ui_sel, live = c->src || c->dst || c->amount || c->offset;
    uint32_t ink = sel ? 0u : 15u, dim = sel ? 0u : 7u;
    char t[16];
    if (sel)
        and_fill(0, y - 1, AND_W, 9, 15);
    fmt_int(t, (int32_t)i + 1);
    and_text(12 - 6 * (int32_t)strlen(t), y, t, dim, 2);
    if (!live) {
        and_text(15, y, "--", sel ? 0u : 4u, 2);
        return;
    }
    if (!c->src) {
        and_text(15, y, "--", dim, 2);
    } else {                                     /* (its MODE after it as the FM-1's rows: + one way, ^ GATE, = HOLD) */
        int trk = cu_src_trk(c->src);
        uint32_t room = trk ? 6u : 7u;
        const char *n = amx_fit(cord_src_name(c->src), room), *m = cord_fold_on(c) ? "+" : cord_gate(c) ? "^" :
                                                                  c->uni == CU_HOLD ? "=" : "";
        str_cpy(t, n, sizeof t);
        if (m[0] && strlen(t) + 1u > room)
            str_cpy(t, amx_fit(cord_src_name(c->src), room - 1u), sizeof t);
        if (strlen(t) + strlen(m) > room)
            t[room - 1u] = 0;
        str_cpy(t + strlen(t), m, 2);
        if (trk)
            amx_plate(15, y, c->src_trk, sel);
        and_text(trk ? 22 : 15, y, t, ink, room);
    }
    if (!c->dst) {
        and_text(67, y, "--", dim, 2);
    } else if (amx_dst_trk(c)) {
        amx_plate(67, y, c->dst_trk, sel);
        and_text(74, y, cu_dst_name(c), ink, 7);
    } else {
        and_text(67, y, cu_dst_name(c), ink, 8);
    }
    {                                            /* the move: a bar from the middle, the mark where it is now */
        int32_t m = cu_now(c), w = m * 5 / 100, s = c->dst ? cord_share(c) * 5 / 32767 : 0;
        and_fill(122, y, 1, 7, sel ? 8u : 4u);
        if (w > 0)
            and_fill(123, y + 2, w, 3, sel ? 0u : 10u);
        else if (w < 0)
            and_fill(122 + w, y + 2, -w, 3, sel ? 0u : 10u);
        if (c->dst && (c->src || c->offset))
            and_fill(122 + clamp(s, -5, 5), y + 1, 1, 5, sel ? 0u : 15u);
    }
}
static void amx_draw_mods(void)
{
    int32_t first = clamp((int32_t)cord_ui_sel - AMX_ROWS / 2, 0, CORD_LIVE - AMX_ROWS), k;
    for (k = 0; k < AMX_ROWS; k++)
        amx_row(AND_PIC_Y + 1 + k * 8, (uint32_t)(first + k));
}

/* ---------------------------------------------------------- MATRIX --- */
#define AMX_MX_X 2                                /* the grid: 8 columns of 5 px, 6 apart; 8 rows of 4, 5 apart */
#define AMX_MX_Y (AND_PIC_Y + 1)
static void amx_draw_matrix(void)
{
    uint32_t r, k, i, n;
    char t[24];
    and_fill(AMX_MX_X - 1, AMX_MX_Y + (int32_t)mx_from * 5 - 1, 8 * 6 + 1, 6, 2);   /* (the picked row and column) */
    and_fill(AMX_MX_X + (int32_t)mx_to * 6 - 1, AMX_MX_Y - 1, 7, 8 * 5 + 1, 2);
    for (r = 0; r < NTRK; r++)
        for (k = 0; k < NTRK; k++) {
            int32_t x = AMX_MX_X + (int32_t)k * 6, y = AMX_MX_Y + (int32_t)r * 5;
            uint32_t l = mx_level(r, k);
            if (l)
                and_fill(x, y, 5, 4, 5u + l);
            else
                and_px(x + 2, y + 1, r == k ? 6u : 4u);   /* (a track onto itself: a brighter dot) */
        }
    and_rect(AMX_MX_X + (int32_t)mx_to * 6 - 1, AMX_MX_Y + (int32_t)mx_from * 5 - 1, 7, 6, 15);
    t[0] = 'T', t[1] = (char)('1' + mx_from), t[2] = 0;
    str_cpy(t + 2, " TO T", 6);
    t[7] = (char)('1' + mx_to), t[8] = 0;
    and_text(56, AND_PIC_Y + 1, t, 15, 12);
    n = mx_cell(mx_from, mx_to, mx_k, &i);
    if (!n) {
        and_text(56, AND_PIC_Y + 13, "NO MODS", 5, 12);
        return;
    }
    str_cpy(t, "MOD ", 5);
    fmt_int(t + 4, (int32_t)i + 1);
    if (n > 1u) {
        str_cpy(t + strlen(t), " ", 2);
        fmt_int(t + strlen(t), (int32_t)mx_k + 1);
        str_cpy(t + strlen(t), "/", 2);
        fmt_int(t + strlen(t), (int32_t)n);
    }
    and_text(56, AND_PIC_Y + 9, t, 7, 12);
    {
        const cord_t *c = cord_get(i);
        and_text(56, AND_PIC_Y + 19, cord_src_name(c->src), 15, 7);
        and_text(56 + 6 * 8, AND_PIC_Y + 19, AMX_MODES[c->uni == CU_BI && !cord_bipolar(c->src, c->src_trk) ? CU_UNI
                                                                                                            : c->uni % 4u],
                 7, 4);
        and_text(56, AND_PIC_Y + 27, cu_dst_name(c), 15, 12);
        amx_pct(t, "", cu_pct(c));
        and_text(56, AND_PIC_Y + 35, t, 15, 12);
    }
}

/* the picture on MOD's sub-page s, when it is MODS or MATRIX (1: drawn) */
static int amx_pic(uint32_t s)
{
    if (s >= and_nsubs)
        return 0;
    if (!strcmp(and_subs[s].tab, "MODS"))
        return amx_draw_mods(), 1;
    if (!strcmp(and_subs[s].tab, "MTRX"))
        return amx_draw_matrix(), 1;
    return 0;
}

/* YES on MODS: the selected mod's cell in MATRIX; on MATRIX: the picked mod in MODS (1: taken) */
static int amx_yes(void)
{
    uint32_t s = and_ui.sub[AB_MOD], k, n = and_nsub(AB_MOD), i;
    const char *to;
    if (and_ui.page != AB_MOD || s >= n)
        return 0;
    if (!strcmp(and_subs[s].tab, "MODS")) {
        const cord_t *c = cord_get(cord_ui_sel);
        uint32_t m, nm;
        if (!c->src || !cu_src_trk(c->src) || !amx_dst_trk(c)) {
            and_ui_say(c->src || c->dst ? "NOT IN MATRIX" : "NO MOD HERE");
            return 1;
        }
        mx_from = (uint8_t)(c->src_trk % NTRK), mx_to = (uint8_t)(c->dst_trk % NTRK), mx_k = 0;
        nm = mx_cell(mx_from, mx_to, 0, &i);
        for (m = 0; m < nm; m++)                 /* (which of the cell's mods it is) */
            if (mx_cell(mx_from, mx_to, m, &i) && i == cord_ui_sel)
                mx_k = (uint8_t)m;
        to = "MTRX";
    } else if (!strcmp(and_subs[s].tab, "MTRX")) {
        if (!mx_cell(mx_from, mx_to, mx_k, &i)) {
            and_ui_say("NO MOD HERE");
            return 1;
        }
        cord_ui_sel = (uint8_t)i;
        to = "MODS";
    } else {
        return 0;
    }
    for (k = 0; k < n; k++)
        if (!strcmp(and_subs[k].tab, to))
            and_ui.sub[AB_MOD] = (uint8_t)k;
    and_ui.hot = -1;
    and_ui.hot_ms = 0;
    return 1;
}
