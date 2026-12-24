/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's project (platform/andamento/and_project.c): Tessera's .tsp with Andamento's own settings in its XPID
 * part, in the virtual prototype's own build (web/andamento/sim.c, at 48 kHz). The .tsp itself (tracks 1..4, XTRK's
 * 5..8, the patterns) is Tessera's to test (tessera/tests: tsp_cross, xtrk_test, xpid_test); here, what is Andamento's.
 *   and_project_test   (run by tests/and_tests.sh; exit 1 on a failed check)
 * Checks:
 *   new        a new project: the master bus, the texture engine, every voice stage and CV pair at their defaults
 *   round trip every one of Andamento's settings moved, a track 6 setting and steps of the core's too: saved, a new
 *              project, loaded: all as they were; saved, loaded and saved again: the same bytes; an XPID part
 *   FM-1       each of Tessera's demos (no XPID part) loads: Andamento's settings at their defaults
 *   pairs      a pid this build doesn't know (another block's, past a track's 16, past 8 tracks) is skipped;
 *              a value out of range clamped
 *   refused    a damaged record (a flipped byte, cut short) refused: the music and the settings as they were */
#include "../web/andamento/sim.c"

#include <stdio.h>

static uint32_t nfail;
#define CHECK(c, ...) do { if (!(c)) { nfail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static uint8_t f1[65536], f2[65536], demo[65536];

/* Andamento's settings as one list, in the save hook's order */
typedef struct { uint32_t n; uint16_t pid[1024]; int16_t val[1024]; } own_t;
static void own(own_t *o) { o->n = and_xpid_save(o->pid, o->val, 1024u); }
static int own_same(const own_t *a, const own_t *b)
{
    return a->n == b->n && !memcmp(a->pid, b->pid, a->n * 2u) && !memcmp(a->val, b->val, a->n * 2u);
}
static int own_at_defaults(void)
{
    own_t a, d;
    own(&a);
    and_own_defaults();
    own(&d);
    return own_same(&a, &d);
}
/* every one of Andamento's settings off its default: max, or min when the default is max (seeded by k) */
static void own_moved(uint32_t k)
{
    uint32_t x, t;
    for (x = 0; x < AM_NPRM; x++)
        am_set(x, (x + k) & 1u ? AM_DESC[x].max : AM_DESC[x].min == AM_DESC[x].def ? AM_DESC[x].max : AM_DESC[x].min);
    for (x = 0; x < AT_NPRM; x++)
        at_set(x, AT_DESC[x].def == AT_DESC[x].max ? AT_DESC[x].min : AT_DESC[x].max);
    for (t = 0; t < AND_TRACKS; t++) {
        for (x = 0; x < VS_NPRM; x++)
            vs_set(t, x, (int32_t)((VS_DESC[x].min + t + x + k) % (VS_DESC[x].max + 1)));
        ao_set(AO_CV, t, (int32_t)((t + k) % (AO_DESC[AO_CV].max + 1)));
    }
}
static int has_part(const uint8_t *r, uint32_t id)
{
    uint32_t pos = 12u, n = r[8] | (uint32_t)r[9] << 8, i;
    for (i = 0; i < n; i++) {
        if (r[pos] == id) return 1;
        pos += 4u + (r[pos + 2u] | (uint32_t)r[pos + 3u] << 8);
    }
    return 0;
}

int main(void)
{
    own_t a, b;
    uint32_t n1, n2, d;
    static const char *const DEMOS[] = {"still-tide", "koto-garden", "undertow", "cedar-rain"};
    web_boot();

    /* new */
    own_moved(1);
    and_project_new();
    CHECK(own_at_defaults(), "a new project: Andamento's settings at their defaults");
    CHECK(ao_get(AO_CV, 4) == 1 && ao_get(AO_CV, 7) == 4 && ao_get(AO_CV, 0) == 0, "tracks 5..8 on CV pairs 1..4");

    /* round trip */
    own_moved(3);
    pid_set(PID_TESS(TX_MODE), 5, TESS_ENG_EUCLID);
    trk[5].p[P_SDIV] = 3;
    own(&a);
    n1 = and_project_save(f1, sizeof f1);
    CHECK(n1 > 0 && has_part(f1, TSP_XPID), "the project saves, with an XPID part (%u bytes)", (unsigned)n1);
    and_project_new();
    CHECK(own_at_defaults(), "(a new project between)");
    CHECK(and_project_load(f1, n1) == 0, "the project loads back");
    own(&b);
    CHECK(own_same(&a, &b), "Andamento's settings come back (%u pairs)", (unsigned)b.n);
    CHECK(pid_get(PID_TESS(TX_MODE), 5) == TESS_ENG_EUCLID && trk[5].p[P_SDIV] == 3, "track 6's core settings come back (XTRK)");
    n1 = and_project_save(f1, sizeof f1);        /* (once loaded, the core's save is stable: a drum track's SCALE,
                                                  * unset at NEW, is filled in by a load) */
    CHECK(and_project_load(f1, n1) == 0, "(loaded again)");
    n2 = and_project_save(f2, sizeof f2);
    CHECK(n2 == n1 && !memcmp(f1, f2, n1), "saved, loaded, saved again: the same bytes (%u, %u)", (unsigned)n1, (unsigned)n2);

    /* FM-1: Tessera's demos, no XPID part */
    for (d = 0; d < sizeof DEMOS / sizeof DEMOS[0]; d++) {
        char path[96];
        FILE *f;
        uint32_t n;
        snprintf(path, sizeof path, "tessera/demos/%s.tsp", DEMOS[d]);
        f = fopen(path, "rb");
        CHECK(f != 0, "%s opens", path);
        if (!f) continue;
        n = (uint32_t)fread(demo, 1, sizeof demo, f);
        fclose(f);
        own_moved(d);
        CHECK(!has_part(demo, TSP_XPID) && and_project_load(demo, n) == 0, "%s loads", DEMOS[d]);
        CHECK(own_at_defaults(), "%s: Andamento's settings at their defaults", DEMOS[d]);
    }

    /* pairs: unknown pids skipped, values clamped */
    {
        static const uint16_t P[] = {0xE0FFu, AV_PID + VS_NPRM, AV_PID + AND_TRACKS * AND_XP_TRACK, AO_PID + 1u,
                                     AV_PID + 2u * AND_XP_TRACK + VS_CUT, AT_PID, AM_PID};
        static const int16_t V[] = {7, 9, 9, 9, 30000, -30000, 32767};
        and_xpid_load(P, V, sizeof P / sizeof P[0]);
        CHECK(vs_get(2, VS_CUT) == VS_DESC[VS_CUT].max, "a value past its range: clamped (CUT %d)", (int)vs_get(2, VS_CUT));
        CHECK(at_get(0) == AT_DESC[0].min && am_get(0) == AM_DESC[0].max, "the song's: clamped too");
        CHECK(vs_get(0, VS_TYPE) == VS_DESC[VS_TYPE].def && ao_get(AO_CV, 0) == 0,
              "pids past a track's settings, past 8 tracks or of no block: skipped, the defaults kept");
    }

    /* refused */
    CHECK(and_project_load(f1, n1) == 0, "(the busy project again)");
    own(&a);
    memcpy(f2, f1, n1);
    f2[n1 / 2u] ^= 0x40u;
    CHECK(and_project_load(f2, n1) != 0, "a flipped byte: refused");
    CHECK(and_project_load(f1, n1 - 7u) != 0, "cut short: refused");
    own(&b);
    CHECK(own_same(&a, &b) && pid_get(PID_TESS(TX_MODE), 5) == TESS_ENG_EUCLID, "refused: everything as it was");

    if (nfail) {
        printf("and_project: %u failed\n", (unsigned)nfail);
        return 1;
    }
    printf("and_project: all checks passed\n");
    return 0;
}
