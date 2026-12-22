/*
 * test_ttdmac.c - checks the LIBRARY: that atarichips_ttdmac.h reaches
 * the verilated channel as the header says (registers by offset, the
 * peripheral callbacks, memory callbacks and a bus error, the interrupt,
 * read versus peek of the control register). The chip is tb/tb_tt_dmac's
 * business. Also measures the cost of a byte.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_ttdmac.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static int fails, checks;
static void ck(const char *w, unsigned got, unsigned want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}

static unsigned char ram[1 << 16];
static unsigned berr_at = 0xffffffff;
static AtarichipsTTDmac *dm;
static unsigned char src[4096], dst[4096];
static unsigned si, sn, di;

static int r32(void *o, uint32_t a, uint32_t *v) {
    (void)o;
    if (a == berr_at) return 1;
    a &= sizeof ram - 4;
    *v = (uint32_t)ram[a] << 24 | ram[a + 1] << 16 | ram[a + 2] << 8 | ram[a + 3];
    return 0;
}
static int w32(void *o, uint32_t a, uint32_t v) {
    (void)o;
    if (a == berr_at) return 1;
    a &= sizeof ram - 4;
    ram[a] = v >> 24; ram[a + 1] = v >> 16; ram[a + 2] = v >> 8; ram[a + 3] = v;
    return 0;
}
/* a 5380 in non-block mode: DRQ while it has a byte, dropped on DACK */
static uint8_t get(void *o) {
    (void)o;
    uint8_t b = src[si++];
    atarichips_ttdmac_set_drq(dm, 0);
    return b;
}
static void put(void *o, uint8_t b) { (void)o; dst[di++] = b; atarichips_ttdmac_set_drq(dm, 0); }

static void wr32(unsigned off, uint32_t v) {
    for (int i = 0; i < 4; i++) atarichips_ttdmac_write(dm, off + 1 + 2 * i, 1, v >> (24 - 8 * i));
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(void) {
    AtarichipsTTDmacOps ops = {r32, w32, get, put};
    dm = atarichips_ttdmac_new(&ops, 0);
    wr32(0x00, 0x12345678);
    ck("pointer upper byte by offset 0x01", atarichips_ttdmac_peek(dm, 0x01, 1), 0x12);
    ck("pointer lower byte by offset 0x07", atarichips_ttdmac_peek(dm, 0x07, 1), 0x78);

    /* input of 4000 bytes */
    for (unsigned i = 0; i < sizeof src; i++) src[i] = (unsigned char)(i * 7 + 1);
    sn = 4000; si = 0;
    atarichips_ttdmac_write(dm, 0x15, 1, 0);
    wr32(0x00, 0x1000);
    wr32(0x08, sn);
    atarichips_ttdmac_write(dm, 0x15, 1, 2);
    double c0 = now();
    for (int i = 0; i < 100000 && si < sn; i++) {
        atarichips_ttdmac_set_drq(dm, si < sn);
        atarichips_ttdmac_tick(dm, 1);
    }
    atarichips_ttdmac_tick(dm, 20);
    double c1 = now();
    ck("all bytes taken through get()", si, sn);
    ck("in memory", memcmp(ram + 0x1000, src, sn), 0);
    ck("terminal count interrupt", atarichips_ttdmac_irq(dm), 1);
    ck("peek leaves z", atarichips_ttdmac_peek(dm, 0x15, 1) & 0x40, 0x40);
    ck("read clears it", atarichips_ttdmac_read(dm, 0x15, 1) & 0x40, 0x40);
    ck("... once", atarichips_ttdmac_read(dm, 0x15, 1) & 0x40, 0);
    printf("  cost: %.0f ns per byte in\n", (c1 - c0) * 1e9 / sn);

    /* output of 100 bytes */
    for (int i = 0; i < 128; i++) ram[0x3000 + i] = (unsigned char)(0x80 + i);
    di = 0;
    atarichips_ttdmac_write(dm, 0x15, 1, 1);
    wr32(0x00, 0x3000);
    wr32(0x08, 100);
    atarichips_ttdmac_write(dm, 0x15, 1, 3);
    for (int i = 0; i < 10000 && di < 100; i++) {
        atarichips_ttdmac_set_drq(dm, 1);
        atarichips_ttdmac_tick(dm, 1);
    }
    ck("100 bytes out through put()", di, 100);
    ck("in order", memcmp(dst, ram + 0x3000, 100), 0);

    /* a bus error from the callback */
    berr_at = 0x4004; si = 0; sn = 16;
    atarichips_ttdmac_write(dm, 0x15, 1, 0);
    wr32(0x00, 0x4000);
    wr32(0x08, 16);
    atarichips_ttdmac_write(dm, 0x15, 1, 2);
    for (int i = 0; i < 2000; i++) { atarichips_ttdmac_set_drq(dm, si < sn); atarichips_ttdmac_tick(dm, 1); }
    ck("a non-zero return is a bus error: b set", atarichips_ttdmac_read(dm, 0x15, 1) & 0x80, 0x80);

    atarichips_ttdmac_free(dm);
    printf("test_ttdmac: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
