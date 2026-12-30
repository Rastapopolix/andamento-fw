/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento: an SD card in memory, for the host tests and the browser prototype (web/andamento/sim.c), behaving as
 * FatFs does where it matters: upper and lower case are the same name, a file can only go in a folder that exists,
 * a rename onto a file that is there fails. The tests can take the card out (acr.present), and cut a write short as a
 * power cut or a full card would (acr.fail_put: the n-th write from now stops half-way and fails; acr.fail_rename).
 * Files live in the C heap. Gone when the page or the test ends. */
#include <stdlib.h>
#include "and_card.h"

#define ACR_FILES 128u
#define ACR_PATH 48u

static struct {
    char path[ACR_FILES][ACR_PATH];              /* "" a free entry; a folder's path ends in '/' */
    uint8_t *p[ACR_FILES];
    uint32_t n[ACR_FILES];
    uint8_t present, mounted, inited;
    uint32_t fail_put, fail_rename;              /* the n-th call from now fails (0: none) */
    uint32_t puts, mounts;                       /* writes and mounts so far (the tests count them) */
} acr;

static void acr_init(void)
{
    if (!acr.inited)
        acr.inited = 1, acr.present = 1;
}

static int acr_same(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != (*b >= 'a' && *b <= 'z' ? *b - 32 : *b))
            return 0;
    return !*a && !*b;
}

static int32_t acr_find(const char *path)
{
    uint32_t i;
    for (i = 0; i < ACR_FILES; i++)
        if (acr.path[i][0] && acr_same(acr.path[i], path))
            return (int32_t)i;
    return -1;
}

/* the folder path is in ("" the root): there? */
static int acr_dir_of(const char *path)
{
    char d[ACR_PATH];
    uint32_t i, slash = 0;
    for (i = 0; path[i] && i + 1u < ACR_PATH; i++)
        if ((d[i] = path[i]) == '/')
            slash = i + 1u;
    if (!slash)
        return 1;
    d[slash] = 0;
    return acr_find(d) >= 0;
}

int and_card_hw_mount(void)
{
    acr_init();
    if (acr.present && !acr.mounted)
        acr.mounted = 1, acr.mounts++;
    return acr.present;
}

void and_card_hw_lost(void) { acr.mounted = 0; }

/* the card taken out or put back (the tests) */
static void acr_insert(int on)
{
    acr_init();
    acr.present = (uint8_t)(on != 0);
    if (!on)
        acr.mounted = 0;
}

/* everything on it gone (a new card) */
static void acr_format(void)
{
    uint32_t i;
    for (i = 0; i < ACR_FILES; i++) {
        free(acr.p[i]);
        acr.p[i] = 0, acr.n[i] = 0, acr.path[i][0] = 0;
    }
}

int and_card_hw_put(const char *path, const uint8_t *p, uint32_t n)
{
    int32_t f;
    uint8_t *b;
    int cut;
    if (!acr.present || !acr_dir_of(path) || strlen(path) + 1u > ACR_PATH)
        return -1;
    acr.puts++;
    cut = acr.fail_put && !--acr.fail_put;
    if ((f = acr_find(path)) < 0) {
        uint32_t i;
        for (i = 0; i < ACR_FILES && acr.path[i][0]; i++) ;
        if (i == ACR_FILES)
            return -1;                           /* (the card full) */
        f = (int32_t)i;
        str_cpy(acr.path[f], path, ACR_PATH);
    }
    if (!(b = (uint8_t *)malloc(n ? n : 1u)))
        return -1;
    memcpy(b, p, cut ? n / 2u : n);              /* (cut short: half of it on the card, as a power cut leaves it) */
    free(acr.p[f]);
    acr.p[f] = b, acr.n[f] = cut ? n / 2u : n;
    return cut ? -1 : 0;
}

int32_t and_card_hw_get(const char *path, uint8_t *p, uint32_t max)
{
    int32_t f;
    if (!acr.present || (f = acr_find(path)) < 0 || acr.path[f][strlen(acr.path[f]) - 1u] == '/')
        return -1;
    if (acr.n[f] > max)
        return -2;
    memcpy(p, acr.p[f], acr.n[f]);
    return (int32_t)acr.n[f];
}

int and_card_hw_rename(const char *from, const char *to)
{
    int32_t f;
    if (!acr.present || (f = acr_find(from)) < 0 || acr_find(to) >= 0 || !acr_dir_of(to))
        return -1;
    if (acr.fail_rename && !--acr.fail_rename)
        return -1;
    str_cpy(acr.path[f], to, ACR_PATH);
    return 0;
}

int and_card_hw_remove(const char *path)
{
    int32_t f;
    if (!acr.present || (f = acr_find(path)) < 0)
        return -1;
    free(acr.p[f]);
    acr.p[f] = 0, acr.n[f] = 0, acr.path[f][0] = 0;
    return 0;
}

int and_card_hw_mkdir(const char *path)
{
    char d[ACR_PATH];
    uint32_t i;
    if (!acr.present || strlen(path) + 2u > ACR_PATH)
        return -1;
    str_cpy(d, path, ACR_PATH);
    strcat(d, "/");
    if (acr_find(d) >= 0)
        return 0;
    for (i = 0; i < ACR_FILES && acr.path[i][0]; i++) ;
    if (i == ACR_FILES)
        return -1;
    str_cpy(acr.path[i], d, ACR_PATH);
    return 0;
}

int32_t and_card_hw_list(const char *dir, void (*each)(const char *name, void *ctx), void *ctx)
{
    char d[ACR_PATH];
    uint32_t i, n = (uint32_t)strlen(dir), k = 0;
    if (!acr.present)
        return -1;
    str_cpy(d, dir, ACR_PATH);
    if (n) {
        strcat(d, "/");
        if (acr_find(d) < 0)
            return -1;
        n++;
    }
    for (i = 0; i < ACR_FILES; i++) {
        const char *p = acr.path[i];
        if (!p[0] || (n && !(strlen(p) > n && !strncmp(p, d, n))) || strchr(p + n, '/'))
            continue;                            /* (not in it, or a folder) */
        each(p + n, ctx);
        k++;
    }
    return (int32_t)k;
}
