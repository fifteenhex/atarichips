/*
 * test_falconsnd.c - checks the LIBRARY: that atarichips_falconsnd.h's
 * calls reach the verilated sound chip the way the header says (registers
 * by 68030 address and size, the DMA callbacks, the DAC callback, the
 * interrupt lines). The chip's behaviour is tb/tb_falcon_sdma's business.
 * Also measures the cost of a clock.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_falconsnd.h"
#include <stdio.h>
#include <time.h>

static int fails, checks;
static void ck(const char *w, unsigned got, unsigned want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}
static unsigned char ram[1 << 16];
static unsigned reads, writes, dacs;
static int16_t first_l, first_r;
static uint32_t rd(void *o, uint32_t a) {
    (void)o; reads++;
    a &= sizeof ram - 1;
    return (uint32_t)ram[a] << 24 | ram[a + 1] << 16 | ram[a + 2] << 8 | ram[a + 3];
}
static void wr(void *o, uint32_t a, uint16_t d) {
    (void)o; writes++;
    a &= sizeof ram - 1;
    ram[a] = d >> 8; ram[a + 1] = d;
}
static void dac(void *o, int16_t l, int16_t r) {
    (void)o;
    if (!dacs) { first_l = l; first_r = r; }
    dacs++;
}
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}
static void wb(AtarichipsFalconSnd *s, unsigned off, unsigned v) { atarichips_falconsnd_write(s, 0xffff8900 + off, 1, v); }

int main(void) {
    AtarichipsFalconSnd *s = atarichips_falconsnd_new(16e6, rd, wr, dac, 0);
    atarichips_falconsnd_write(s, 0xffff8930, 2, 0xa5c3);
    ck("source controller by word", atarichips_falconsnd_read(s, 0xffff8930, 2), 0xa5c3);
    ck("its 24-bit image", atarichips_falconsnd_read(s, 0x00ff8930, 2), 0xa5c3);
    ck("a byte of it", atarichips_falconsnd_read(s, 0xffff8931, 1), 0xc3);
    ck("not the sound chip", atarichips_falconsnd_read(s, 0xffff8800, 2), ATARICHIPS_FALCONSND_NONE);
    atarichips_falconsnd_write(s, 0xffff8930, 2, 0);
    /* 16 frames of 16-bit stereo at $1000, played once through the DAC,
     * and recorded at $2000 through the matrix */
    for (int i = 0; i < 64; i++) ram[0x1000 + i] = (unsigned char)(i * 7 + 3);
    wb(s, 0x01, 0x00);
    wb(s, 0x03, 0x00); wb(s, 0x05, 0x10); wb(s, 0x07, 0x00);
    wb(s, 0x0f, 0x00); wb(s, 0x11, 0x10); wb(s, 0x13, 0x40);
    wb(s, 0x01, 0x80);
    wb(s, 0x03, 0x00); wb(s, 0x05, 0x20); wb(s, 0x07, 0x00);
    wb(s, 0x0f, 0x00); wb(s, 0x11, 0x20); wb(s, 0x13, 0x40);
    wb(s, 0x21, 0x40); wb(s, 0x35, 0x01); wb(s, 0x37, 0x02);
    atarichips_falconsnd_write(s, 0xffff8932, 2, 0x0000);
    wb(s, 0x00, 0x01);
    wb(s, 0x01, 0x11);
    atarichips_falconsnd_tick(s, 100);
    ck("SNDINT low while playing", atarichips_falconsnd_sndint(s), 0);
    double c0 = now();
    atarichips_falconsnd_tick(s, 16000000 / 49170 * 20);
    double c1 = now();
    ck("16 DAC samples", dacs, 16);
    ck("the first is the first frame", ((uint16_t)first_l << 16 | (uint16_t)first_r), 0x030a1118);
    ck("playback read through the callback", reads >= 16, 1);
    ck("record wrote through the callback", writes, 32);
    ck("the recorded copy", ram[0x2000] << 24 | ram[0x2001] << 16 | ram[0x2002] << 8 | ram[0x2003], 0x030a1118);
    ck("SNDINT idle once stopped", atarichips_falconsnd_sndint(s), 1);
    unsigned out, oe;
    atarichips_falconsnd_write(s, 0xffff8940, 2, 5);
    atarichips_falconsnd_write(s, 0xffff8942, 2, 3);
    atarichips_falconsnd_gpio(s, 0, &out, &oe);
    ck("GPIO out", out, 3);
    ck("GPIO enables", oe, 5);
    double ns = (c1 - c0) * 1e9 / (16000000.0 / 49170 * 20);
    printf("cost: %.0f ns per clock (%.2f cores at 16 MHz)\n", ns, ns * 16e6 / 1e9);
    atarichips_falconsnd_free(s);
    printf("test_falconsnd: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
