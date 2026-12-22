/*
 * test_ttvideo.c - checks the LIBRARY: that atarichips_ttvideo.h's calls
 * reach the verilated TTVIDEO and video counter the way the header says
 * (register access by 68030 address and size, the fetch callback, the
 * frame buffer, the sync callbacks). The chip's behaviour is
 * tb/tb_tt_video's business. Also measures the cost of a dot.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_ttvideo.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int fails, checks;
static void ck(const char *w, unsigned got, unsigned want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}

static unsigned char ram[1 << 20];
static unsigned fetches;
static void fetch(void *opaque, uint32_t addr, uint64_t *d) {
    (void)opaque;
    uint64_t x = 0;
    for (int i = 0; i < 8; i++) x = x << 8 | ram[(addr + i) & (sizeof ram - 1)];
    *d = x;
    fetches++;
}
static unsigned vbl;
static void on_v(void *o, int level) { (void)o; if (level) vbl++; }

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(void) {
    AtarichipsTTVideo *v = atarichips_ttvideo_new(fetch, 0);
    atarichips_ttvideo_on_sync(v, 0, on_v, 0, 0);

    atarichips_ttvideo_write(v, 0xffff8400 + 2 * 5, 2, 0x0123);
    ck("TT palette word through its address", atarichips_ttvideo_read(v, 0xffff840a, 2), 0x0123);
    ck("the 24-bit image of the same", atarichips_ttvideo_read(v, 0x00ff840a, 2), 0x0123);
    ck("byte read of the odd half", atarichips_ttvideo_read(v, 0xffff840b, 1), 0x23);
    atarichips_ttvideo_write(v, 0xffff8201, 1, 0x01);
    atarichips_ttvideo_write(v, 0xffff8203, 1, 0x00);
    ck("video base high by byte", atarichips_ttvideo_read(v, 0xffff8201, 1), 0x01);
    ck("an address neither chip answers", atarichips_ttvideo_read(v, 0xffff8264, 2), ATARICHIPS_TTVIDEO_NONE);
    ck("not the I/O page at all", atarichips_ttvideo_read(v, 0x00001000, 2), ATARICHIPS_TTVIDEO_NONE);
    uint64_t t0 = atarichips_ttvideo_ticks(v);
    atarichips_ttvideo_write(v, 0xffff8262, 2, 0x0700);       /* TT low */
    ck("an access takes no dot time", (unsigned)(atarichips_ttvideo_ticks(v) - t0), 0);

    /* TT low: index = column, palette entry i = grey i>>4 */
    for (int i = 0; i < 256; i++)
        atarichips_ttvideo_write(v, 0xffff8400 + 2 * i, 2, (i >> 4) * 0x111);
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 320; x++)
            for (int p = 0; p < 8; p++) {
                unsigned a = 0x10000 + y * 320 + (x / 16) * 16 + 2 * p;
                unsigned bit = 15 - x % 16;
                unsigned w = ram[a] << 8 | ram[a + 1];
                w = (w & ~(1u << bit)) | ((((unsigned)x >> p) & 1) << bit);
                ram[a] = w >> 8; ram[a + 1] = w;
            }

    double c0 = now();
    atarichips_ttvideo_tick(v, 1024 * 525 * 3);
    double c1 = now();
    int w, h;
    uint64_t serial;
    const uint32_t *fb = atarichips_ttvideo_frame(v, &w, &h, &serial);
    ck("frames published", serial >= 1, 1);
    ck("VSYNC callback per frame", vbl >= 2, 1);
    ck("frame width 704", w, 704);
    ck("frame height 484", h, 484);
    ck("fetches went through the callback", fetches > 0, 1);
    if (fb) {
        /* visible window starts 32 dots and 2 lines before the picture */
        ck("dot (32,2) is index 0: black", fb[2 * w + 32], 0x000000);
        ck("dot (32+2*17,2) is index 17: entry grey 1", fb[2 * w + 32 + 34], 0x111111);
        ck("dot (32+2*319,481) is index 319&255=63: grey 3", fb[481 * w + 32 + 638], 0x333333);
        ck("the border (0,0) is entry 0", fb[0], 0x000000);
    }
    printf("  cost: %.0f ns per dot (TT low, %d dots)\n", (c1 - c0) * 1e9 / (1024.0 * 525 * 3), 1024 * 525 * 3);
    atarichips_ttvideo_free(v);
    printf("test_ttvideo: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
