/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Theo Dainis */
/* The bench test's pictures, in C: the firmware's own screen code (the 5 x 7 face, platform/andamento/and_fb.c and
 * ssd1322.c), so the bring-up card and the controller's set-up are byte for byte the instrument's. bench.cpp has the bus
 * (board_io.h: and_spi_cmd, and_spi_data) and selects the screen. */
#include <stdint.h>
#include <string.h>
#include "../../tessera/firmware/src/mo_font.h"
#include "../andamento/and_fb.c"
#include "../andamento/ssd1322.c"

void bench_screen_init(void) { ssd1322_init(); }
void bench_screen_on(uint32_t on) { ssd1322_on(on); }

/* the firmware's bring-up card, with the screen's name in place of the controller's (which one a cable reaches) */
void bench_screen_card(uint8_t *buf, uint32_t dial)
{
    and_target(AND_SCR_PAGE);
    and_testcard();
    and_fill(2, 44, AND_W - 4, 9, 0);
    and_text(AND_W / 2 - 32, 45, dial ? "DIAL SCREEN" : "PAGE SCREEN", 15, 11);
    ssd1322_pack(and_fbs[AND_SCR_PAGE], buf);
    ssd1322_frame(buf);
}

/* every pixel at one level, 0..15: 15 is the most current a screen draws (about 360 mA at 3.3 V, Newhaven) */
void bench_screen_fill(uint8_t *buf, uint32_t level)
{
    and_target(AND_SCR_PAGE);
    memset(and_fbs[AND_SCR_PAGE], (int)(level & 15u), sizeof and_fbs[AND_SCR_PAGE]);
    ssd1322_pack(and_fbs[AND_SCR_PAGE], buf);
    ssd1322_frame(buf);
}
