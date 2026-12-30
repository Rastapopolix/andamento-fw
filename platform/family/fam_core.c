/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's family host: tessera_core.h (what platform/daisy/main.cpp and the tests call) over one of Theo's FM-1
 * firmwares (fam.h, its adapter platform/family/<name>.c). The board, the screens' driver, the panel's shift registers,
 * MIDI on the jacks and the panel in the browser over USB are Andamento's own, the same as Tessera's build uses.
 *
 * The screens: the firmware's 120 x 120 dots, dot for pixel, in bands (fam_info): the dials over the encoders, the
 * picture on the page screen. Inks become the OLED's 16 levels by their brightness (colour never says anything alone in
 * the family, new-firmware.md 4a): the main ink at 15, its dim shade below (fam_inks).
 *
 * The controls, a first draft (tessera-notes andamento/FAMILY_PORTS.md; Theo to change):
 *   encoders A..D   KNOB 1..4          E  SELECT     F  ALGORITHM     G  PRESETS     H, ENERGY  nothing yet
 *   DATA            SELECT, its push SEL
 *   keys 1..16      the FM-1's 16 white keys, low to high; FUNC held: its black keys
 *   GEN SEQ   SOUND ENV   MOD LFO   FX FX   PIECE ARP   MIX GLO
 *   NO HOME   YES SEL   UP EDIT   DOWN SAVE   LEFT OCT-   RIGHT OCT+   REC REC   PLAY PLAY   STOP the firmware's stop (fam_stop), else PLAY while playing
 * Saving: each firmware's FM-1 flash sectors (its presets, scenes, garden, its own settings) as one file on the SD card,
 * FAMILY/<NAME>.SAV (the card's calls: platform/andamento/and_card.h; below, "the flash on the card").
 * Not yet: crow's outputs on the CV / gate jacks, VOL. */
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "fam.h"

#define RING_PUBLISH() __asm__ volatile("" ::: "memory")

/* MIDI in, from USB's interrupt and the jacks' timer, for the audio to hand on (fam_midi_in) before its block */
#define FAM_IN 64u
static uint32_t fam_in_q[FAM_IN];
static volatile uint32_t fam_in_w, fam_in_r;
static void midi_enqueue(uint32_t pkt, uint32_t src)   /* (and_din.c's name for it) */
{
    (void)src;
    if (fam_in_w - fam_in_r < FAM_IN) {
        fam_in_q[fam_in_w % FAM_IN] = pkt;
        RING_PUBLISH();
        fam_in_w++;
    }
}

static uint32_t fam_ms;
#define fm1_ms fam_ms                           /* (the panel files' clock) */

#include "../../tessera/firmware/src/mo_font.h"
#include "../andamento/and_fb.c"
#include "../andamento/ssd1322.c"

/* Andamento's buttons (and_ui.c's AB_*, which the scan and the link number by) */
enum { AB_GEN, AB_SOUND, AB_MOD, AB_FX, AB_PIECE, AB_MIX, AB_FUNC, AB_NO, AB_YES, AB_UP, AB_DOWN, AB_LEFT, AB_RIGHT,
       AB_REC, AB_PLAY, AB_STOP, AB_COUNT };
static const int8_t FAM_BTN[AB_COUNT] = {
    FAM_B_SEQ, FAM_B_ENV, FAM_B_LFO, FAM_B_FX, FAM_B_ARP, FAM_B_GLO, -1, FAM_B_HOME, FAM_B_SEL, FAM_B_EDIT, FAM_B_SAVE,
    FAM_B_OCTD, FAM_B_OCTU, FAM_B_REC, FAM_B_PLAY, -1};
static const int8_t FAM_ENC[8] = {FAM_K_1, FAM_K_2, FAM_K_3, FAM_K_4, FAM_K_SELECT, FAM_K_ALGO, FAM_K_PRESETS, -1};
static const uint8_t FAM_WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const uint8_t FAM_BLACK[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};

static struct {
    uint8_t func, key_down[16];                 /* FUNC held; the FM-1 key each of ours pressed (255: none) */
    uint8_t leds[16 * 3];
} fam;

/* what and_link.c reports to the page from Tessera's core, here from the firmware: playing or not; its voices, not
 * counted (one track, none) */
#define AND_NENC 8
#define NTRK 1
#define NVOICE 1
static struct { struct { uint8_t active; } v[NVOICE]; } trk[NTRK];
static struct { uint8_t playing; } song;

#include "tessera_core.h"

/* the main loop's guard against the audio callback, as tessera_core.c's */
static uint32_t fam_irq_depth, fam_irq_primask;
static inline __attribute__((always_inline)) void fam_irq_off(void)
{
    uint32_t pm = 0;
#ifdef __arm__
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(pm) :: "memory");
#endif
    if (!fam_irq_depth++)
        fam_irq_primask = pm;
}
static inline __attribute__((always_inline)) void fam_irq_on(void)
{
    if (fam_irq_depth && !--fam_irq_depth && !fam_irq_primask) {
#ifdef __arm__
        __asm__ volatile("cpsie i" ::: "memory");
#endif
    }
}

static float fam_vol = 1.f;

/* ---- the flash on the card ----
 * The firmware's flash sectors (fam_info.flash) live here in memory, as the FM-1's flash: the firmware reads, erases and
 * programs them through its adapter (fam.h) as it would the chip, with the audio held off, and nothing it does waits for
 * the card. The card is read once, at power-on, before the firmware boots (as the FM-1's flash is there when it boots),
 * and the sectors are written back as one file from the main loop (tessera_core_card_poll), FK_REST_MS after the
 * firmware's last write (a preset save is an erase and a few programs) or at once when it asks (fam_flash_now), and on
 * the power-down warning. The file, FAMILY/<NAME>.SAV:
 *   0 "FAMS"   4 u32 the sectors' bytes (n)   8 u32 a count of writes   12 u32 0   16 the sectors, in fam_info's order
 *   16 + n  u32 the CRC-32 of everything before it (zlib's)
 * written through and_card.c's ac_save, so a power cut or a card pulled out mid-write leaves the last whole one.
 * No card at power-on: the firmware has no flash (it says so, as an FM-1 with an unknown flash part does), so a save made
 * then can never be written over the card's own later. A card there with a damaged file, or one from a build that keeps
 * more: no flash either, and the file is left as it is for a computer (the page screen says SAVE DAMAGED). A write that
 * fails (the card full or pulled out) is tried again every FK_RETRY_MS, and the page screen says NOT ON CARD until one
 * goes through (then ON CARD). The firmware's own SAVED is said when it writes its flash, before the card has it. */
#include "../andamento/and_card.c"
#ifndef __arm__
static void str_cpy(char *d, const char *s, unsigned max)   /* (Tessera's libc.c, which the family host leaves out) */
{
    unsigned i = 0;
    for (; s[i] && i + 1u < max; i++)
        d[i] = s[i];
    d[i] = 0;
}
#include "../andamento/and_card_ram.c"          /* (the tests on the PC: a card in memory; the board's is card.cpp) */
#endif
#define FK_DIR "FAMILY"
#define FK_EXT "SAV"
#define FK_HEAD 16u
#define FK_MAX (FAM_SECTORS * FAM_SECTOR)
#define FK_REST_MS 250u
#define FK_RETRY_MS 3000u
#define FK_SAY_MS 2500u
static uint8_t fk_mem[FK_MAX], fk_file[FK_HEAD + FK_MAX + 4u];
static struct {
    uint8_t ok, dirty, now, failed;
    uint32_t n, writes, dirty_ms, tried_ms, say_ms;
    const char *say;                            /* what the page screen says over the firmware's, for FK_SAY_MS */
    int32_t got;                                /* the last read's or write's AC_* (the tests read it) */
} fk;

static uint32_t fk_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void fk_wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }
static void fk_tell(const char *s) { fk.say = s, fk.say_ms = fam_ms; }
/* a file this build can take: "FAMS", no more bytes than its sectors, the CRC right (ac_load's check) */
static int fk_whole(const uint8_t *p, uint32_t n)
{
    uint32_t len;
    if (n < FK_HEAD + 4u || p[0] != 'F' || p[1] != 'A' || p[2] != 'M' || p[3] != 'S')
        return 0;
    len = fk_rd32(p + 4);
    return len <= fk.n && n == FK_HEAD + len + 4u && fk_rd32(p + n - 4u) == ac_crc32(p, n - 4u);
}
/* where the FM-1's address at is in fk_mem, and in *room how many bytes from it are in the same sector: its offset, or -1
 * not in the sectors */
static int32_t fk_at(uint32_t at, uint32_t *room)
{
    uint32_t i;
    for (i = 0; i < FAM_SECTORS && fam_info.flash[i]; i++)
        if (at - fam_info.flash[i] < FAM_SECTOR) {
            *room = FAM_SECTOR - (at - fam_info.flash[i]);
            return (int32_t)(i * FAM_SECTOR + (at - fam_info.flash[i]));
        }
    return -1;
}
/* n bytes at at, all in the sectors (one or more, side by side as the FM-1's, as Reel's two)? */
static int fk_in(uint32_t at, uint32_t n)
{
    uint32_t room;
    while (n) {
        if (fk_at(at, &room) < 0)
            return 0;
        room = room < n ? room : n;
        at += room, n -= room;
    }
    return 1;
}
int fam_flash_ok(void) { return fk.ok; }
int fam_flash_read(uint32_t at, void *d, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    uint32_t room;
    if (!fk.ok || !fk_in(at, n))
        return -1;
    while (n) {
        const int32_t o = fk_at(at, &room);
        room = room < n ? room : n;
        memcpy(p, fk_mem + o, room);
        p += room, at += room, n -= room;
    }
    return 0;
}
static void fk_dirty(void) { fk.dirty = 1, fk.dirty_ms = fam_ms; }
int fam_flash_erase(uint32_t at)
{
    uint32_t room;
    const int32_t o = fk_at(at, &room);
    if (!fk.ok || o < 0 || room != FAM_SECTOR)
        return -8;
    memset(fk_mem + o, 0xFF, FAM_SECTOR);
    fk_dirty();
    return 0;
}
int fam_flash_prog(uint32_t at, const void *s, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)s;
    uint32_t room, i;
    if (!fk.ok || !fk_in(at, n))
        return -8;
    while (n) {
        const int32_t o = fk_at(at, &room);
        room = room < n ? room : n;
        for (i = 0; i < room; i++)
            fk_mem[o + (int32_t)i] &= p[i];
        p += room, at += room, n -= room;
    }
    fk_dirty();
    return 0;
}
void fam_flash_now(void) { fk.now = 1; }
__attribute__((weak)) void fam_card(void) {}
__attribute__((weak)) void fam_card_done(int ok) { (void)ok; }

/* power-on, before the firmware boots: the sectors erased, then what the card kept */
static void fk_boot(void)
{
    uint32_t i, len = 0;
    for (i = 0; i < FAM_SECTORS && fam_info.flash[i]; i++) ;
    fk.n = i * FAM_SECTOR;
    memset(fk_mem, 0xFF, sizeof fk_mem);
    if (!fk.n)
        return;
    fk.got = ac_load(FK_DIR, fam_info.name, FK_EXT, fk_file, sizeof fk_file, &len, fk_whole);
    if (fk.got == AC_OK) {
        fk.writes = fk_rd32(fk_file + 8);
        memcpy(fk_mem, fk_file + FK_HEAD, fk_rd32(fk_file + 4));   /* (a build that kept fewer: the rest erased) */
    } else if (fk.got != AC_MISSING) {
        if (fk.got != AC_NO_CARD)
            fk_tell("SAVE DAMAGED");
        return;
    }
    fk.ok = 1;
}
/* the sectors written to the card, now. 1: it has them */
static int fk_write(void)
{
    int r;
    memcpy(fk_file, "FAMS", 4);
    fk_wr32(fk_file + 4, fk.n);
    fk_wr32(fk_file + 8, fk.writes + 1u);
    fk_wr32(fk_file + 12, 0);
    fam_irq_off();                               /* (the firmware writes its flash with the audio held off) */
    memcpy(fk_file + FK_HEAD, fk_mem, fk.n);
    fk.dirty = fk.now = 0;
    fam_irq_on();
    fk_wr32(fk_file + FK_HEAD + fk.n, ac_crc32(fk_file, FK_HEAD + fk.n));
    r = ac_save(FK_DIR, fam_info.name, FK_EXT, fk_file, FK_HEAD + fk.n + 4u);
    fk.got = r;
    fk.tried_ms = fam_ms;
    if (r == AC_OK) {
        fk.writes++;
        if (fk.failed)
            fk_tell("ON CARD");
        fk.failed = 0;
    } else {
        fk.dirty = 1;                            /* (tried again in FK_RETRY_MS) */
        fk.failed = 1;
        fk_tell(r == AC_NO_CARD ? "NO CARD" : "NOT ON CARD");
    }
    fam_irq_off();
    fam_card_done(r == AC_OK);
    fam_irq_on();
    return r == AC_OK;
}

void tessera_core_init(void)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        fam.key_down[i] = 255u;
    fk_boot();
    fam_boot(48000.f);
}

void tessera_core_block(int32_t *out)
{
    static float l[TESSERA_CORE_BLOCK], r[TESSERA_CORE_BLOCK];
    uint32_t i;
    while (fam_in_r != fam_in_w) {
        fam_midi_in(fam_in_q[fam_in_r % FAM_IN]);
        RING_PUBLISH();
        fam_in_r++;
    }
    fam_block(l, r, TESSERA_CORE_BLOCK);
    for (i = 0; i < TESSERA_CORE_BLOCK; i++) {
        float a = l[i] * fam_vol, b = r[i] * fam_vol;
        a = a > 1.f ? 1.f : a < -1.f ? -1.f : a;
        b = b > 1.f ? 1.f : b < -1.f ? -1.f : b;
        out[2u * i] = (int32_t)(a * 32767.f);
        out[2u * i + 1u] = (int32_t)(b * 32767.f);
    }
}

void tessera_core_tick_ms(void) { fam_ms++; }
/* the SD card, from the main loop: the firmware's own call first (fam_card), then the flash written once it rests */
void tessera_core_card_poll(void)
{
    if (!fk.ok)
        return;
    fam_irq_off();
    fam_card();
    fam_irq_on();
    if (!fk.dirty && !fk.now)
        return;
    if (fk.failed ? fam_ms - fk.tried_ms >= FK_RETRY_MS : fk.now || fam_ms - fk.dirty_ms >= FK_REST_MS)
        (void)fk_write();
}
void tessera_core_power_warn(void)              /* (no board warning wired yet) */
{
    if (fk.ok && (fk.dirty || fk.now))
        (void)fk_write();
}

/* ---- the controls ---- */
static void fam_press(int b) { fam_btn(b, 1); fam_btn(b, 0); }
/* STOP: the firmware's own stop if it has one (fam.h), else PLAY pressed while it plays */
__attribute__((weak)) void fam_stop(void) { fam_press(FAM_B_PLAY); }
void tessera_core_enc(uint32_t i, int32_t n)
{
    if (i < 8u && FAM_ENC[i] >= 0) {
        fam_irq_off();
        fam_enc(FAM_ENC[i], (int)n);
        fam_irq_on();
    }
}
void tessera_core_enc_push(uint32_t i)
{
    if (i == 4u) {                               /* (E is SELECT: its push SEL, as DATA's) */
        fam_irq_off();
        fam_press(FAM_B_SEL);
        fam_irq_on();
    }
}
void tessera_core_data(int32_t n) { tessera_core_enc(4u, n); }
void tessera_core_data_push(uint32_t down)
{
    fam_irq_off();
    fam_btn(FAM_B_SEL, down != 0u);
    fam_irq_on();
}
void tessera_core_button(uint32_t b, uint32_t down)
{
    int f;
    if (b >= AB_COUNT)
        return;
    if (b == AB_FUNC) {
        fam.func = down != 0u;
        return;
    }
    f = FAM_BTN[b];
    if (b == AB_STOP) {                          /* STOP: PLAY, only to stop */
        if (!down || !fam_playing())
            return;
        fam_irq_off();
        fam_stop();
        fam_irq_on();
        return;
    }
    if (f < 0)
        return;
    fam_irq_off();
    fam_btn(f, down != 0u);
    fam_irq_on();
}
void tessera_core_key(uint32_t k, uint32_t down)
{
    uint32_t key;
    if (k >= 16u)
        return;
    if (down) {
        if (fam.func && k >= 11u)
            return;                              /* (11 black keys) */
        key = fam.func ? FAM_BLACK[k] : FAM_WHITE[k];
        fam.key_down[k] = (uint8_t)key;
    } else {
        key = fam.key_down[k];                   /* let go the one it pressed, whatever FUNC is now */
        if (key == 255u)
            return;
        fam.key_down[k] = 255u;
    }
    fam_irq_off();
    fam_key((int)key, down != 0u);
    fam_irq_on();
}
void tessera_core_volume(uint32_t v)            /* 0..1023, a square law */
{
    float k = (float)(v > 1023u ? 1023u : v) / 1023.f;
    fam_vol = k * k;
}

/* ---- the screens ---- */
static uint8_t fam_levels[16];
/* each ink's level by its brightness: the frame's main ink (its most used after the ground) at 15, a dim shade below it
 * in proportion, a brighter one at 15 too. By day (a ground brighter than the ink) against the brightest */
static void fam_inks(const uint8_t *fb)
{
    uint32_t y[16], n[16] = {0}, top = 1, i, bg = 0, ink = 16u;
    for (i = 0; i < FAM_W * FAM_H; i++)
        n[fb[i] & 15u]++;
    for (i = 0; i < 16u; i++) {
        uint32_t c = fam_rgb((int)i);
        y[i] = (c >> 16 & 255u) * 299u + (c >> 8 & 255u) * 587u + (c & 255u) * 114u;
        if (n[i] > n[bg])
            bg = i;
    }
    for (i = 0; i < 16u; i++) {
        if (i != bg && n[i] && (ink == 16u || n[i] > n[ink]))
            ink = i;
        if (y[i] > top)
            top = y[i];
    }
    if (ink < 16u && y[ink] > y[bg])
        top = y[ink];
    for (i = 0; i < 16u; i++) {
        uint32_t l = (y[i] * 15u + top / 2u) / top;
        fam_levels[i] = (uint8_t)(l > 15u ? 15u : l == 0u && y[i] ? 1u : l);
    }
}
static void fam_bands(const uint8_t *fb, const fam_band_t *b, uint32_t s)
{
    uint32_t i, y, x;
    memset(and_fbs[s], 0, sizeof and_fbs[s]);
    for (i = 0; i < FAM_BANDS && b[i].n; i++)
        for (y = 0; y < b[i].n && b[i].from + y < FAM_H && b[i].to + y < AND_H; y++) {
            const uint8_t *src = fb + (b[i].from + y) * FAM_W;
            uint8_t *d = and_fbs[s][b[i].to + y] + (AND_W - FAM_W) / 2u;
            for (x = 0; x < FAM_W; x++)
                d[x] = fam_levels[src[x] & 15u];
        }
}
static void fam_lights(void)                    /* the 16 keys: their FM-1 key's light, in the panel's yellow */
{
    const uint8_t *lk = fam_led_keys();
    uint32_t k;
    for (k = 0; k < 16u; k++) {
        uint32_t key = fam.func ? (k < 11u ? FAM_BLACK[k] : 255u) : FAM_WHITE[k], v = key < FAM_KEYS ? lk[key] : 0u;
        uint8_t a = (uint8_t)(v >= 2u ? 255u : v ? 40u : 0u);
        fam.leds[3u * k] = a, fam.leds[3u * k + 1u] = (uint8_t)(a * 3u / 4u), fam.leds[3u * k + 2u] = 0;
    }
}
void tessera_core_draw(void)
{
    const uint8_t *fb;
    fam_irq_off();                               /* (the firmware's UI reads what the audio changes) */
    fb = fam_draw();
    song.playing = (uint8_t)fam_playing();      /* (for the page, and_link.c) */
    fam_irq_on();
    fam_inks(fb);
    fam_bands(fb, fam_info.page, AND_SCR_PAGE);
    fam_bands(fb, fam_info.dial, AND_SCR_DIAL);
    if (fk.say && fam_ms - fk.say_ms < FK_SAY_MS) {   /* (the card's word, over the top of the page screen) */
        uint8_t (*was)[AND_W] = and_fb;
        uint32_t w = (uint32_t)strlen(fk.say) * 6u + 3u;
        and_fb = and_fbs[AND_SCR_PAGE];
        and_fill((int32_t)(AND_W - w), 0, (int32_t)w, 10, 0);
        and_rect((int32_t)(AND_W - w), 0, (int32_t)w, 10, 6);
        and_text((int32_t)(AND_W - w + 2u), 2, fk.say, 15, 20);
        and_fb = was;
    } else
        fk.say = 0;
    fam_lights();
}
_Static_assert(TESSERA_SCREEN_BYTES == SSD_FRAME, "tessera_core.h: a frame of the SSD1322");
void tessera_core_screen_init(void) { ssd1322_init(); }
void tessera_core_screen(uint8_t *buf, uint32_t screen)
{
    static uint8_t on[AND_NSCR];
    screen = screen < AND_NSCR ? screen : 0u;
    ssd1322_pack(and_fbs[screen], buf);
    ssd1322_frame(buf);
    if (!on[screen])
        ssd1322_on(on[screen] = 1);
}
void tessera_core_testcard(uint8_t *buf)
{
    uint8_t (*was)[AND_W] = and_fb;
    and_fb = and_fbs[AND_SCR_PAGE];
    and_testcard();
    and_text(2, 56, fam_info.name, 15, 20);
    and_fb = was;
    ssd1322_pack(and_fbs[AND_SCR_PAGE], buf);
    ssd1322_frame(buf);
    ssd1322_on(1);
}

/* ---- the lights and the outputs ---- */
static uint32_t and_led_buttons(void)
{
    const uint8_t *lb = fam_led_btns();
    uint32_t b, m = 0;
    for (b = 0; b < AB_COUNT; b++)
        if (FAM_BTN[b] >= 0 && lb[FAM_BTN[b]] >= 2u)
            m |= 1u << b;
    if (fam.func)
        m |= 1u << AB_FUNC;
    return m;
}
static const uint8_t *and_led_keys(void) { return fam.leds; }
static int32_t and_out_cv(uint32_t pair) { (void)pair; return 0; }
static int and_out_gate(uint32_t pair) { (void)pair; return 0; }
uint32_t tessera_core_led_buttons(void) { return and_led_buttons(); }
const uint8_t *tessera_core_led_keys(void) { return and_led_keys(); }
uint32_t tessera_core_midi_take(uint8_t *out, uint32_t max)
{
    uint32_t pkt[16], n = 0, got, i;
    while (n < max) {
        got = fam_midi_take(pkt, 1u);
        if (!got)
            break;
        for (i = 0; i < got && n < max; i++, n++) {   /* (USB packet: CIN, status, a, b) */
            out[3u * n] = (uint8_t)(pkt[i] >> 8), out[3u * n + 1u] = (uint8_t)(pkt[i] >> 16), out[3u * n + 2u] = (uint8_t)(pkt[i] >> 24);
        }
    }
    return n;
}
int32_t tessera_core_cv_mv(uint32_t pair) { return and_out_cv(pair); }
uint32_t tessera_core_gate(uint32_t pair) { return (uint32_t)and_out_gate(pair); }

/* ---- the panel in the browser over USB, its own parts, MIDI on the jacks ---- */
#include "../andamento/and_link.c"
#include "../andamento/and_scan.c"
#include "../andamento/and_din.c"

_Static_assert(TESSERA_USB_BYTES >= (AL_MSG_MAX + 2u) / 3u * 4u, "tessera_core.h: a message as USB packets");
static void and_link_input(uint32_t kind, int32_t a, int32_t b)
{
    switch (kind) {
    case AL_ENC: tessera_core_enc((uint32_t)a, b); break;
    case AL_PUSH: tessera_core_enc_push((uint32_t)a); break;
    case AL_DATA: tessera_core_data(a); break;
    case AL_DATA_PUSH: tessera_core_data_push((uint32_t)a); break;
    case AL_BUTTON: tessera_core_button((uint32_t)a, (uint32_t)b); break;
    case AL_KEY: tessera_core_key((uint32_t)a, (uint32_t)b); break;
    default: tessera_core_volume((uint32_t)a); break;
    }
}
void tessera_core_usb_in(const uint8_t *p, uint32_t n)
{
    uint32_t i, k;
    for (i = 0; i + 4u <= n; i += 4u, p += 4) {
        uint32_t cin = p[0] & 15u, len = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : cin == 5u || cin == 15u ? 1u : 0u;
        if (len && (cin != 15u || p[1] < 0xF8u))
            for (k = 0; k < len; k++)
                and_link_byte(p[1u + k]);
        else
            midi_enqueue((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24, 0u);
    }
}
uint32_t tessera_core_usb_next(uint8_t *p)
{
    uint8_t m[AL_MSG_MAX];
    uint32_t n = and_link_next(m);
    return n ? and_link_packets(m, n, p) : 0u;
}
void tessera_core_panel_poll(void) { and_link_poll(); }
void tessera_core_load_set(uint32_t avg, uint32_t peak) { and_link_load(avg, peak); }

_Static_assert(TESSERA_SCAN_BYTES == AS_CHIPS, "tessera_core.h: the shift registers");
static void and_scan_input(uint32_t kind, uint32_t i, int32_t v)
{
    if (kind == AS_KEY)
        tessera_core_key(i, (uint32_t)v);
    else if (kind == AS_BUTTON)
        tessera_core_button(i, (uint32_t)v);
    else if (kind == AS_ENC_A && i == AS_DATA)
        tessera_core_data(v);
    else if (kind == AS_ENC_A)
        tessera_core_enc(i, v);
    else if (i == AS_DATA)
        tessera_core_data_push((uint32_t)v);
    else if (v)
        tessera_core_enc_push(i);
}
void tessera_core_scan(const uint8_t *raw) { and_scan_bits(raw); }
void tessera_core_scan_poll(void) { and_scan_poll(); }
void tessera_core_din_in(const uint8_t *p, uint32_t n)
{
    while (n--)
        and_din_byte(*p++);
}
void tessera_core_din_put(const uint8_t *m) { and_din_put(m); }
uint32_t tessera_core_din_take(uint8_t *p, uint32_t max) { return and_din_take(p, max); }
