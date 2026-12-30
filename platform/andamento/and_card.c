/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento: files on the SD card, over the platform's seven calls (and_card.h). Plain C with nothing of Andamento's
 * own in it, so any firmware on the board can keep its files with it: Andamento's projects (and_files.c), and later
 * the family ports' saves (platform/family). Included by and_files.c (a unity build), or on its own after and_card.h.
 *
 *   ac_name_ok   a name as the panel types it: 1 to 20 of A-Z, 0-9 and space, no space first or last (the FM-1's
 *                rule, Theo 2026-11-16); the file is the name, so a project copied on a computer keeps it
 *   ac_save      a file written so that a power cut, a card pulled out or a full card never leaves half of it: the
 *                bytes go to NAME.TMP, and only once all of them are on the card is NAME.EXT removed and the .TMP
 *                renamed to it. Cut before the rename, the old file is still there; cut between the remove and the
 *                rename, ac_load finds the whole .TMP and finishes the rename
 *   ac_load      a file read whole, checked by the caller's own test (its CRC, its format) before it is used
 *   ac_list      a folder's names (those with the extension, and the .TMP of an unfinished save), sorted, A first
 *
 * FAT doesn't tell upper from lower case: "song.tsp" copied from a computer is listed as SONG and loads as SONG.TSP. */
#include "and_card.h"

#define AC_NAME_MAX 20u                          /* a name's characters at most */
#define AC_PATH_MAX 48u                          /* "PROJECTS/" + 20 + ".TMP" + 0, with room */

enum { AC_OK, AC_NO_CARD, AC_MISSING, AC_FAILED, AC_TOO_BIG, AC_DAMAGED };
static const char *const AC_SAY[] = {"DONE", "NO CARD", "NOT THERE", "CARD ERROR", "TOO BIG", "DAMAGED"};

typedef char ac_name_t[AC_NAME_MAX + 1u];

static int ac_name_ok(const char *s)
{
    uint32_t n;
    for (n = 0; s[n]; n++)
        if (n >= AC_NAME_MAX || !((s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') || s[n] == ' '))
            return 0;
    return n && s[0] != ' ' && s[n - 1u] != ' ';
}

static char ac_upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c; }

/* dir/name.ext into b (AC_PATH_MAX); dir "" is the card's root */
static void ac_path(char *b, const char *dir, const char *name, const char *ext)
{
    uint32_t n = 0;
    const char *s;
    for (s = dir; *s && n + 1u < AC_PATH_MAX; s++)
        b[n++] = *s;
    if (dir[0] && n + 1u < AC_PATH_MAX)
        b[n++] = '/';
    for (s = name; *s && n + 1u < AC_PATH_MAX; s++)
        b[n++] = *s;
    if (n + 1u < AC_PATH_MAX)
        b[n++] = '.';
    for (s = ext; *s && n + 1u < AC_PATH_MAX; s++)
        b[n++] = *s;
    b[n] = 0;
}

/* zlib's CRC-32 (the same as the .tsp's own), 4 bits a step: for a caller's own small files */
static uint32_t ac_crc32(const uint8_t *p, uint32_t n)
{
    static const uint32_t T[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
                                   0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
                                   0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ T[c & 15u];
        c = (c >> 4) ^ T[c & 15u];
    }
    return ~c;
}

/* n bytes at p as dir/name.ext, whole or not at all (above). AC_OK, AC_NO_CARD or AC_FAILED (the old file, if there
 * was one, is still there; a full card is one of these) */
static int ac_save(const char *dir, const char *name, const char *ext, const uint8_t *p, uint32_t n)
{
    char tmp[AC_PATH_MAX], to[AC_PATH_MAX];
    if (!and_card_hw_mount())
        return AC_NO_CARD;
    if (dir[0] && and_card_hw_mkdir(dir))
        return and_card_hw_lost(), AC_FAILED;
    ac_path(tmp, dir, name, "TMP");
    ac_path(to, dir, name, ext);
    (void)and_card_hw_remove(tmp);               /* (an older cut-off save's) */
    if (and_card_hw_put(tmp, p, n)) {
        (void)and_card_hw_remove(tmp);
        and_card_hw_lost();
        return AC_FAILED;
    }
    (void)and_card_hw_remove(to);
    if (and_card_hw_rename(tmp, to))             /* (the .TMP is whole: the next ac_load finishes this) */
        return and_card_hw_lost(), AC_FAILED;
    return AC_OK;
}

/* dir/name.ext read into p (max bytes), its length in *len, checked by whole(p, len) (0: not whole; none: any bytes
 * do). A save cut off between its remove and its rename left only the .TMP: when that is whole it is the file (and
 * renamed to it). AC_OK, AC_NO_CARD, AC_MISSING, AC_TOO_BIG, AC_DAMAGED (the file is there but fails whole) */
static int ac_load(const char *dir, const char *name, const char *ext, uint8_t *p, uint32_t max, uint32_t *len,
                   int (*whole)(const uint8_t *, uint32_t))
{
    char tmp[AC_PATH_MAX], path[AC_PATH_MAX];
    int32_t n;
    int r;
    *len = 0;
    if (!and_card_hw_mount())
        return AC_NO_CARD;
    ac_path(path, dir, name, ext);
    n = and_card_hw_get(path, p, max);
    if (n >= 0 && (!whole || whole(p, (uint32_t)n))) {
        *len = (uint32_t)n;
        return AC_OK;
    }
    r = n == -2 ? AC_TOO_BIG : n >= 0 ? AC_DAMAGED : AC_MISSING;
    ac_path(tmp, dir, name, "TMP");              /* (the save that was cut off) */
    n = and_card_hw_get(tmp, p, max);
    if (n < 0 || (whole && !whole(p, (uint32_t)n)))
        return r;
    if (r == AC_MISSING)                         /* (its rename, finished now; a damaged file is left for a computer) */
        (void)and_card_hw_rename(tmp, path);
    *len = (uint32_t)n;
    return AC_OK;
}

/* the list being made: names in order, at most max (past it, the last in order fall off) */
typedef struct {
    ac_name_t *names;
    uint32_t n, max;
    const char *ext;
    uint8_t tmp_too;
} ac_list_t;

static int ac_cmp(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

static void ac_list_add(const char *name, void *ctx)
{
    ac_list_t *l = (ac_list_t *)ctx;
    ac_name_t s;
    uint32_t i, k, dot = 0;
    for (i = 0; name[i]; i++)
        if (name[i] == '.')
            dot = i;
    if (!dot || dot > AC_NAME_MAX)
        return;
    for (k = 0; name[dot + 1u + k] && ac_upper(name[dot + 1u + k]) == l->ext[k]; k++) ;
    if (name[dot + 1u + k] || l->ext[k]) {       /* (not .EXT: a .TMP counts, when asked) */
        static const char T[] = "TMP";
        for (k = 0; name[dot + 1u + k] && ac_upper(name[dot + 1u + k]) == T[k]; k++) ;
        if (!l->tmp_too || name[dot + 1u + k] || T[k])
            return;
    }
    for (i = 0; i < dot; i++)
        s[i] = ac_upper(name[i]);
    s[dot] = 0;
    if (!ac_name_ok(s))
        return;
    for (i = 0; i < l->n && ac_cmp(l->names[i], s) < 0; i++) ;
    if (i < l->n && !ac_cmp(l->names[i], s))     /* (NAME.EXT and NAME.TMP: one name) */
        return;
    if (i >= l->max)
        return;
    for (k = l->n < l->max ? l->n : l->max - 1u; k > i; k--)
        memcpy(l->names[k], l->names[k - 1u], sizeof(ac_name_t));
    memcpy(l->names[i], s, sizeof(ac_name_t));
    if (l->n < l->max)
        l->n++;
}

/* dir's names with .ext (and those only a cut-off save's .TMP holds), sorted, into names (max): how many; -1 no card.
 * A folder that isn't there yet is empty */
static int32_t ac_list(const char *dir, const char *ext, ac_name_t *names, uint32_t max)
{
    ac_list_t l = {names, 0, max, ext, 1};
    if (!max || !and_card_hw_mount())
        return -1;
    if (and_card_hw_list(dir, ac_list_add, &l) < 0)
        return 0;
    return (int32_t)l.n;
}
