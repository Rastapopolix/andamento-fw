/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* Andamento's panel over USB MIDI: a Daisy Seed with no parts on it, played from the browser page (web/andamento, its
 * DAISY SEED button; seed.js is the other end of this file). The page sends the encoders, buttons and keys; the Seed
 * sends back its two screens, its lights, tracks 5..8's CV and gates and the audio load. All of it is SysEx, so the same
 * USB port carries plain MIDI beside it: notes in, and the tracks' MIDI out.
 *
 * A message is F0 7D 41 4E, its kind, its bytes (7 bits each), F7 (7D: the maker's ID for private use).
 *   to the Seed     1 HELLO full        once a second while the page listens (full 1: send every tile again)
 *                   2 ENC i n           n detents + 64          3 PUSH i
 *                   4 DATA n            n detents + 64          5 DATA PUSH down
 *                   6 BUTTON b down     7 KEY k down            8 VOLUME high low   (0..1023)
 *                   9 BYE
 *   from the Seed  65 INFO              the protocol's version, the number of tracks: each HELLO's answer
 *                  66 TILES screen ..   the parts of a screen that changed: a tile's number (8 x 8 pixels, 16 a row),
 *                                       then its 64 pixels as runs, a byte each: (length - 1) << 4 | level
 *                  67 STATUS            playing; the buttons' lights, 3 x 7 bits; the load in %, average, peak; voices
 *                                       sounding; gates; 4 x CV in mV, high low
 *                  68 KEYS              16 x R G B, halved
 * Nothing is sent until a HELLO, and nothing 3 s after the last one: then every key and button the page still held is let
 * go, so a page closed with a key down leaves no note hanging.
 *
 * Portable C, tested on the PC (tests/and_link_test.c). The platform moves the bytes (platform/daisy/main.cpp) and
 * gives and_link_input, which hands an input to the panel (and_ui.c). Included after and_ui.c. */

enum { AL_HELLO = 1, AL_ENC, AL_PUSH, AL_DATA, AL_DATA_PUSH, AL_BUTTON, AL_KEY, AL_VOLUME, AL_BYE,
       AL_INFO = 65, AL_TILES, AL_STATUS, AL_KEYS };
#define AL_VERSION 1u
#define AL_LEASE_MS 3000u                        /* how long a HELLO lasts */
#define AL_FRAME_MS 33u                          /* the status and the lights: at most this often */
#define AL_MSG_MAX 240u                          /* the longest message sent, whole */
#define AL_HEAD 5u                               /* F0 7D 41 4E kind */
#define AL_TILES_N (AND_W * AND_H / 64)
#define AL_RX_N 32u                              /* messages waiting for the main loop */
#define AL_RX_LEN 8u

static void and_link_input(uint32_t kind, int32_t a, int32_t b);   /* the platform's: AL_ENC .. AL_VOLUME */

static struct {
    uint8_t rx[AL_RX_N][AL_RX_LEN];              /* the receiver (an interrupt) writes, the main loop reads */
    uint8_t rx_n[AL_RX_N];
    volatile uint32_t rx_w, rx_r;
    uint8_t in[AL_RX_LEN + 4u], in_n, in_on;     /* the message coming in, after its F0 (in_n sticks at too long) */
    uint8_t on, info, status[17], keys[48];      /* listening; INFO owed; the last STATUS and KEYS sent */
    uint32_t hello_ms, frame_ms;
    uint8_t dirty[AND_NSCR][AL_TILES_N];         /* 1: send it whatever it holds */
    uint32_t tile;                               /* where the last message stopped, round both screens */
    uint8_t shown[AND_NSCR][AND_H][AND_W];       /* what the page has */
    uint32_t held_b, held_k;
    uint8_t held_d, avg, peak;
} al;

/* ---- receiving: SysEx bytes as they come (from the USB interrupt) ---- */
static void and_link_byte(uint32_t b)
{
    static const uint8_t ID[3] = {0x7D, 0x41, 0x4E};
    if (b == 0xF0u) {
        al.in_on = 1, al.in_n = 0;
        return;
    }
    if (!al.in_on || b >= 0xF8u)                 /* (a clock may come in the middle) */
        return;
    if (b == 0xF7u) {
        uint32_t n = al.in_n, at = al.rx_w % AL_RX_N;
        al.in_on = 0;
        if (n < 4u || n > 3u + AL_RX_LEN || memcmp(al.in, ID, 3) || al.rx_w - al.rx_r >= AL_RX_N)
            return;
        memset(al.rx[at], 0, AL_RX_LEN);
        memcpy(al.rx[at], al.in + 3, n - 3u);
        al.rx_n[at] = (uint8_t)(n - 3u);
        RING_PUBLISH();
        al.rx_w++;
        return;
    }
    if (b & 0x80u)
        al.in_on = 0;                            /* (another message: this one was cut) */
    else if (al.in_n < sizeof al.in)
        al.in[al.in_n++] = (uint8_t)b;
}

static void al_release(void)                     /* everything the page holds, let go */
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        if (al.held_k >> i & 1u)
            and_link_input(AL_KEY, (int32_t)i, 0);
    for (i = 0; i < AB_COUNT; i++)
        if (al.held_b >> i & 1u)
            and_link_input(AL_BUTTON, (int32_t)i, 0);
    if (al.held_d)
        and_link_input(AL_DATA_PUSH, 0, 0);
    al.held_k = al.held_b = al.held_d = 0;
}

static void al_take(const uint8_t *m, uint32_t n)
{
    static const uint8_t LEN[] = {0, 1, 3, 2, 2, 2, 3, 3, 3, 1};   /* each kind's bytes, its own included */
    uint32_t k = m[0], a = m[1], b = m[2], down;
    if (!k || k > AL_BYE || n < LEN[k])
        return;
    if (k == AL_HELLO) {
        if (!al.on || a)
            memset(al.dirty, 1, sizeof al.dirty), al.status[0] = al.keys[0] = 0xFF;
        al.on = al.info = 1;                     /* (INFO: each HELLO's answer, so the page knows the Seed is there) */
        al.hello_ms = fm1_ms;
        return;
    }
    if (!al.on)
        return;                                  /* (an input without a HELLO: nobody would let it go) */
    switch (k) {
    case AL_BYE:
        al_release();
        al.on = 0;
        return;
    case AL_ENC:
        if (a <= AND_NENC)                       /* (the grid's, then ENERGY) */
            and_link_input(k, (int32_t)a, (int32_t)b - 64);
        return;
    case AL_PUSH:
        if (a <= AND_NENC)
            and_link_input(k, (int32_t)a, 0);
        return;
    case AL_DATA:
        and_link_input(k, (int32_t)a - 64, 0);
        return;
    case AL_VOLUME:
        and_link_input(k, (int32_t)(((a & 7u) << 7) | b), 0);
        return;
    case AL_DATA_PUSH:
        down = a != 0;
        if (down != al.held_d)
            and_link_input(k, (int32_t)down, 0);
        al.held_d = (uint8_t)down;
        return;
    default: {                                   /* BUTTON, KEY: an edge only */
        uint32_t *held = k == AL_KEY ? &al.held_k : &al.held_b;
        down = b != 0;
        if (a >= (k == AL_KEY ? 16u : (uint32_t)AB_COUNT) || (*held >> a & 1u) == down)
            return;
        *held ^= 1u << a;
        and_link_input(k, (int32_t)a, (int32_t)down);
    }
    }
}

/* the main loop, once a millisecond: the inputs that came in, and the end of a page that has gone */
static void and_link_poll(void)
{
    while (al.rx_r != al.rx_w) {
        uint8_t m[AL_RX_LEN];
        uint32_t at = al.rx_r % AL_RX_N, n = al.rx_n[at];
        memcpy(m, al.rx[at], AL_RX_LEN);
        RING_PUBLISH();
        al.rx_r++;
        al_take(m, n);
    }
    if (al.on && fm1_ms - al.hello_ms > AL_LEASE_MS) {
        al_release();
        al.on = 0;
    }
}
static void and_link_load(uint32_t avg, uint32_t peak)   /* the audio's load, in %, for STATUS */
{
    al.avg = (uint8_t)(avg > 127u ? 127u : avg);
    al.peak = (uint8_t)(peak > 127u ? 127u : peak);
}

/* ---- sending: one message at a time, when the USB is free ---- */
static uint32_t al_head(uint8_t *o, uint32_t kind)
{
    o[0] = 0xF0; o[1] = 0x7D; o[2] = 0x41; o[3] = 0x4E; o[4] = (uint8_t)kind;
    return AL_HEAD;
}
/* tile t of screen s as runs; how many bytes (8 for a plain one, 64 at worst) */
static uint32_t al_tile(uint8_t *o, uint32_t s, uint32_t t)
{
    uint32_t x0 = t % (AND_W / 8) * 8u, y0 = t / (AND_W / 8) * 8u, i, n = 0, run = 0, lev = 0;
    for (i = 0; i < 64u; i++) {
        uint32_t l = and_fbs[s][y0 + i / 8u][x0 + i % 8u] & 15u;
        if (run && l == lev && run < 8u)
            run++;
        else {
            if (run)
                o[n++] = (uint8_t)((run - 1u) << 4 | lev);
            lev = l, run = 1;
        }
    }
    o[n++] = (uint8_t)((run - 1u) << 4 | lev);
    return n;
}
static uint32_t al_tile_new(uint32_t s, uint32_t t)      /* does the page need it? */
{
    uint32_t x0 = t % (AND_W / 8) * 8u, y0 = t / (AND_W / 8) * 8u, y;
    if (al.dirty[s][t])
        return 1;
    for (y = y0; y < y0 + 8u; y++)
        if (memcmp(&al.shown[s][y][x0], &and_fbs[s][y][x0], 8))
            return 1;
    return 0;
}
static uint32_t al_tiles(uint8_t *o)
{
    uint32_t n = 0, s = 0, i;
    for (i = 0; i < AND_NSCR * AL_TILES_N; i++) {
        uint32_t at = al.tile % (AND_NSCR * AL_TILES_N), t = at % AL_TILES_N, y;
        uint32_t x0 = t % (AND_W / 8) * 8u, y0 = t / (AND_W / 8) * 8u;
        if (al_tile_new(at / AL_TILES_N, t)) {
            if (n && (s != at / AL_TILES_N || n + 1u + 64u + 1u > AL_MSG_MAX))
                break;                           /* (the next message starts with this one) */
            if (!n) {
                s = at / AL_TILES_N;
                n = al_head(o, AL_TILES);
                o[n++] = (uint8_t)s;
            }
            o[n++] = (uint8_t)t;
            n += al_tile(o + n, s, t);
            al.dirty[s][t] = 0;
            for (y = y0; y < y0 + 8u; y++)
                memcpy(&al.shown[s][y][x0], &and_fbs[s][y][x0], 8);
        }
        al.tile = at + 1u;
    }
    if (n)
        o[n++] = 0xF7;
    return n;
}
/* the next message for the page into o (AL_MSG_MAX bytes), or 0: nothing to say, or nobody there. It counts as sent */
static uint32_t and_link_next(uint8_t *o)
{
    uint32_t n, i, k;
    if (!al.on)
        return 0;
    if (al.info) {
        al.info = 0;
        n = al_head(o, AL_INFO);
        o[n++] = AL_VERSION;
        o[n++] = NTRK;
        o[n++] = 0xF7;
        return n;
    }
    if (fm1_ms - al.frame_ms >= AL_FRAME_MS) {
        uint8_t st[sizeof al.status], kk[sizeof al.keys];
        const uint8_t *rgb = and_led_keys();
        uint32_t b = and_led_buttons(), v = 0, g = 0;
        for (i = 0; i < NTRK; i++)
            for (k = 0; k < NVOICE; k++)
                v += trk[i].v[k].active != 0;
        for (i = 0; i < 4u; i++)
            g |= (uint32_t)(and_out_gate(i) != 0) << i;
        st[0] = song.playing != 0;
        st[1] = b & 127u; st[2] = b >> 7 & 127u; st[3] = b >> 14 & 127u;
        st[4] = al.avg; st[5] = al.peak;
        st[6] = (uint8_t)(v > 127u ? 127u : v); st[7] = (uint8_t)g;
        for (i = 0; i < 4u; i++) {
            uint32_t mv = (uint32_t)and_out_cv(i);
            st[8u + 2u * i] = mv >> 7 & 127u; st[9u + 2u * i] = mv & 127u;
        }
        st[16] = 0;
        if (memcmp(st, al.status, sizeof st)) {
            memcpy(al.status, st, sizeof st);
            n = al_head(o, AL_STATUS);
            memcpy(o + n, st, 16);
            o[n + 16u] = 0xF7;
            return n + 17u;
        }
        for (i = 0; i < sizeof kk; i++)
            kk[i] = rgb[i] >> 1;
        al.frame_ms = fm1_ms;
        if (memcmp(kk, al.keys, sizeof kk)) {
            memcpy(al.keys, kk, sizeof kk);
            n = al_head(o, AL_KEYS);
            memcpy(o + n, kk, sizeof kk);
            o[n + sizeof kk] = 0xF7;
            return n + sizeof kk + 1u;
        }
    }
    return al_tiles(o);
}

/* a SysEx message as USB-MIDI's 4-byte packets into p; how many bytes (4 for every 3) */
static uint32_t and_link_packets(const uint8_t *m, uint32_t n, uint8_t *p)
{
    uint32_t i, k, at = 0;
    for (i = 0; i < n; i += 3u) {
        uint32_t left = n - i > 3u ? 3u : n - i, last = i + 3u >= n;
        p[at++] = (uint8_t)(last ? 4u + left : 4u);      /* the code: 4 goes on, 5 6 7 end with 1, 2, 3 bytes */
        for (k = 0; k < 3u; k++)
            p[at++] = k < left ? m[i + k] : 0;
    }
    return at;
}
