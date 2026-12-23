/*
 * test_videl.c - checks the LIBRARY: that atarichips_videl.h's calls reach
 * the verilated VIDEL the way the header says (registers by 68030 address
 * and size, the palette, the fetch callback, the frame buffer, VBL). The
 * chip's behaviour is tb/tb_videl's business. Also measures the cost of a
 * master clock.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_videl.h"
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
static unsigned fetches, vbls;
static void fetch(void *o, uint32_t addr, uint64_t *d) {
    (void)o;
    uint64_t x = 0;
    for (int i = 0; i < 8; i++) x = x << 8 | ram[(addr + i) & (sizeof ram - 1)];
    *d = x;
    fetches++;
}
static void on_vbl(void *o) { (void)o; vbls++; }
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(void) {
    AtarichipsVidel *v = atarichips_videl_new(ATARICHIPS_VIDEL_VGA, fetch, 0);
    atarichips_videl_on_pulse(v, on_vbl, 0, 0);
    atarichips_videl_write(v, 0xffff9800 + 4 * 3, 2, 0xfcfc);
    ck("a palette word through its address", atarichips_videl_read(v, 0xffff980c, 2), 0xfcfc);
    ck("the same through the 24-bit image", atarichips_videl_read(v, 0x00ff980c, 2), 0xfcfc);
    atarichips_videl_write(v, 0xffff8201, 1, 0x01);
    atarichips_videl_write(v, 0xffff8203, 1, 0x00);
    ck("the base's high byte, by byte", atarichips_videl_read(v, 0xffff8201, 1), 0x01);
    ck("an address VIDEL does not answer", atarichips_videl_read(v, 0xffff8400, 2), ATARICHIPS_VIDEL_NONE);
    uint64_t t0 = atarichips_videl_ticks(v);
    atarichips_videl_write(v, 0xffff8266, 2, 0x0000);   /* 16 colours, the power-on 640x480 */
    ck("an access takes no master-clock time", (unsigned)(atarichips_videl_ticks(v) - t0), 0);
    /* palette entry i: grey; the planes: index = column / 40 */
    for (int i = 0; i < 16; i++) {
        atarichips_videl_write(v, 0xffff9800 + 4 * i, 2, (i * 4) << 10 | (i * 4) << 2);
        atarichips_videl_write(v, 0xffff9802 + 4 * i, 2, (i * 4) << 2);
    }
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 640; x++)
            for (int p = 0; p < 4; p++) {
                unsigned a = 0x10000 + y * 320 + (x / 16) * 8 + 2 * p;
                unsigned bit = 15 - x % 16, idx = x / 40;
                unsigned w = ram[a] << 8 | ram[a + 1];
                w = (w & ~(1u << bit)) | (((idx >> p) & 1) << bit);
                ram[a] = w >> 8; ram[a + 1] = w;
            }
    double c0 = now();
    atarichips_videl_tick(v, 800 * 525 * 3);
    double c1 = now();
    int w, h, ur;
    uint64_t serial;
    const uint32_t *fb = atarichips_videl_frame(v, &w, &h, &serial, &ur);
    ck("frames published", serial >= 1, 1);
    ck("a VBL a frame", vbls >= 2 && vbls <= 3, 1);
    ck("frame width 640", w, 640);
    ck("frame height 480", h, 480);
    ck("fetches went through the callback", fetches > 0, 1);
    ck("no underrun", ur, 0);
    if (fb) {
        ck("pixel (0,0): entry 0", fb[0], 0x000000);
        unsigned g = (15 * 4) << 2 | (15 * 4) >> 4;
        ck("pixel (639,479): entry 15", fb[479 * w + 639], g << 16 | g << 8 | g);
    }
    double ns = (c1 - c0) * 1e9 / (800.0 * 525 * 3);
    printf("cost: %.0f ns per master clock (%.2f cores at 25.175 MHz)\n", ns, ns * 25.175e6 / 1e9);
    atarichips_videl_free(v);
    printf("test_videl: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
