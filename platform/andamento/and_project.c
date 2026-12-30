/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's project: Tessera's .tsp (TSP1, tessera/firmware/src/project_tsp.c), as the FM-1, the browser
 * simulator and the plugin save it, with Andamento's own settings in the part the FM-1 skips and carries through its
 * saves, TSP_XPID (0xC3, the core's CORE_XPID: tessera-notes andamento/CORE_MIGRATION.md step 8). Replaces format 1,
 * the ANDP container (dropped 2026-12-24, Theo's 2026-11-21 decision: only test files were ever written). Included by
 * and_ui.c after the settings' namespaces (and_out.c, and_master.c, and_texture.c).
 *
 * What the .tsp holds is the core's: tracks 1..4 as the FM-1 reads them, tracks 5..8 in XTRK, the song, the patterns,
 * the patches, the cords, motion, the recording, the chord lane. What XPID holds is Andamento's, as (pid, value) pairs:
 *
 *   AM_PID + x             the master bus (and_master.c)
 *   AT_PID + x             the texture engine (and_texture.c)
 *   AV_PID + 16 tr + x     track tr's shared voice stage (vstage.c VS_*: x < 16)
 *   AO_PID + 16 tr + x     track tr's outputs (and_out.c AO_*: x < 16)
 *   AF_NAME_PID + i        the project's name, its i-th character (i < 20; and_files.c): what LAST.TSP, the autosave,
 *                          was called. A file on the card is named by its file name, which wins
 *
 * The per-track pairs hold the track in the pid (tr 0..7: 0xE400..0xE47F, 0xE500..0xE57F), so one setting a track is
 * one pid there, and a new setting needs no new part. Reading: what the part leaves out, or a project without it (an
 * FM-1's), takes Andamento's defaults; a pid this build doesn't know is skipped (a newer firmware wrote it); a value is
 * clamped to its range. The files on the SD card, their names and the page that saves and loads them: and_files.c. */

#define AND_XP_TRACK 16u                         /* a per-track block's pids a track: 16 (x < 16) */
#define AF_NAME_PID 0xE610u                      /* the name's characters (tessera-notes andamento/README.md, Number claims) */
#define AF_NAME_LEN 20u

static char and_proj_name[AF_NAME_LEN + 1u];     /* the project's name ("": none yet), and_files.c's */

_Static_assert(VS_NPRM <= AND_XP_TRACK && AO_NPRM <= AND_XP_TRACK && AND_TRACKS * AND_XP_TRACK <= 0x100u,
               "and_project.c: a track's own pids fit its 16, 8 tracks fit the block's 256");

/* Andamento's own settings at their defaults: the master bus, the texture engine, each track's voice stage and CV
 * pair (tracks 5..8 on pairs 1..4, as and_out_defaults) */
static void and_own_defaults(void)
{
    uint32_t k;
    for (k = 0; k < AM_NPRM; k++)
        am_set(k, AM_DESC[k].def);
    for (k = 0; k < AT_NPRM; k++)
        at_set(k, AT_DESC[k].def);
    for (k = 0; k < AND_TRACKS; k++) {
        vs_defaults(k);
        ao_set(AO_CV, k, k < 4u ? 0 : (int32_t)(k - 3u));
    }
    and_proj_name[0] = 0;
}

/* the save hook (core.h xpid_save_hook): Andamento's settings as pairs, n of them */
static uint32_t and_xpid_save(uint16_t *pid, int16_t *val, uint32_t max)
{
    uint32_t n = 0, k, t;
#define AND_XP_PUT(p, v) do { if (n < max) pid[n] = (uint16_t)(p), val[n] = (int16_t)(v), n++; } while (0)
    for (k = 0; k < AM_NPRM; k++)
        AND_XP_PUT(AM_PID + k, am_get(k));
    for (k = 0; k < AT_NPRM; k++)
        AND_XP_PUT(AT_PID + k, at_get(k));
    for (t = 0; t < AND_TRACKS; t++) {
        for (k = 0; k < VS_NPRM; k++)
            AND_XP_PUT(AV_PID + AND_XP_TRACK * t + k, vs_get(t, k));
        for (k = 0; k < AO_NPRM; k++)
            AND_XP_PUT(AO_PID + AND_XP_TRACK * t + k, ao_get(k, t));
    }
    for (k = 0; k < AF_NAME_LEN && and_proj_name[k]; k++)
        AND_XP_PUT(AF_NAME_PID + k, (uint8_t)and_proj_name[k]);
#undef AND_XP_PUT
    return n;
}

/* one pair onto its setting (the setters clamp); 0: not a pid of this build's */
static int and_xpid_apply(uint32_t pid, int32_t v)
{
    uint32_t t, x;
    if (pid >= AM_PID && pid < AM_PID + AM_NPRM)
        am_set(pid - AM_PID, v);
    else if (pid >= AT_PID && pid < AT_PID + AT_NPRM)
        at_set(pid - AT_PID, v);
    else if (pid >= AV_PID && pid < AV_PID + AND_TRACKS * AND_XP_TRACK) {
        t = (pid - AV_PID) / AND_XP_TRACK, x = (pid - AV_PID) % AND_XP_TRACK;
        if (x >= VS_NPRM)
            return 0;
        vs_set(t, x, v);
    } else if (pid >= AO_PID && pid < AO_PID + AND_TRACKS * AND_XP_TRACK) {
        t = (pid - AO_PID) / AND_XP_TRACK, x = (pid - AO_PID) % AND_XP_TRACK;
        if (x >= AO_NPRM)
            return 0;
        ao_set(x, t, v);
    } else if (pid >= AF_NAME_PID && pid < AF_NAME_PID + AF_NAME_LEN) {
        x = pid - AF_NAME_PID;                   /* (a character the panel can't type ends it: and_files.c checks it) */
        if (x == 0 || and_proj_name[x - 1u]) {
            and_proj_name[x] = (char)(v > 32 && v < 127 ? v : ' ');
            and_proj_name[x + 1u] = 0;
        }
    } else
        return 0;
    return 1;
}

/* the load hook (core.h xpid_load_hook): the defaults, then the project's pairs over them */
static void and_xpid_load(const uint16_t *pid, const int16_t *val, uint32_t n)
{
    uint32_t i;
    and_own_defaults();
    for (i = 0; i < n; i++)
        and_xpid_apply(pid[i], val[i]);
}

/* a new project: the core's (the transport stopped, every pattern empty, the tracks' engines, presets and scales as
 * the device's power-on), tracks 5..8 as Andamento's generator lines (and_out_defaults), Andamento's own settings at
 * their defaults. Power-on and NEW */
static void and_project_new(void)
{
    uint32_t k;
    xpid_save_hook = and_xpid_save;
    xpid_load_hook = and_xpid_load;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    seq_stop();
    transport_req = 0;
    project_new_blank();                         /* the core's NEW (project.c): tracks 1..PROJ_NTRK, the song */
    for (k = PROJ_NTRK; k < NTRK; k++) {         /* (the rest as it does those) */
        track_t *t = &trk[k];
        track_defaults(t);
        set_engine_of(t, TRK_DEF[k][0]);
        apply_preset_to(t, TRK_DEF[k][1]);
        if (TRK_DEF[k][0] != ENGI_DRUM)
            TRK_DEF_SCALE_OF(t);
        track_defaults_steps(t);
    }
    tune_sel = 0;                                /* (TUNING, the project's: tessera_reset leaves it) */
    cord_defaults();
    and_out_defaults();
    and_own_defaults();
    and_select(0);
}

/* the music as a .tsp record into out (max bytes): its length, 0 when it didn't fit */
static uint32_t and_project_save(uint8_t *out, uint32_t max)
{
    xpid_save_hook = and_xpid_save;
    xpid_load_hook = and_xpid_load;
    {   /* (as the core API's tess_core_save, which the browser's and the tests' build doesn't link) */
        project_t *p = &proj_scratch;
        uint32_t len;
        project_capture(p);
        proj_wire_gen++;
        len = tsp_pack(proj_wire_u.raw, p, 1);
        if (!len || len > max)
            return 0;
        memcpy(out, proj_wire_u.raw, len);
        return len;
    }
}

/* a .tsp record (an FM-1's, the simulator's, the plugin's or Andamento's) in place of the music: 0 when loaded; 1
 * refused (a damaged or cut-off record: the music stays as it was) */
static uint32_t and_project_load(const uint8_t *in, uint32_t len)
{
    xpid_save_hook = and_xpid_save;
    xpid_load_hook = and_xpid_load;
    if (len < 16u || len > TSP_MAX)              /* (as tess_core_load) */
        return 1;
    proj_wire_gen++;
    memcpy(proj_wire_u.raw, in, len);
    if (!tsp_valid(proj_wire_u.raw, len))
        return 1;
    if (!project_restore_runtime(&proj_scratch))
        tsp_restore(proj_wire_u.raw);
    and_select(song.sel < AND_TRACKS ? song.sel : 0u);
    return 0;
}
