/*
 * atarichips_ttvideo.h - the TT030's video: TTVIDEO (rtl/tt_shifter) and
 * the MCU's video base and counter (rtl/tt_mcu/tt_mcu_video.sv),
 * verilated, as a C object an emulator can drive.
 *
 * ONE TICK IS ONE DOT. The host says how many dot clocks have passed
 * (CLK32, 32.215905 MHz on the TT, in every mode but TT high, whose dot
 * clock the documents do not give; atarichips_ttvideo_hires() says
 * which the current frame wants). The display data is fetched through
 * the host's read callback, 64 bits at a time from dual-purpose RAM,
 * as the dots need it; the callback must answer at once.
 *
 * REGISTERS. read() and write() take the full 68030 address
 * (FFFF8001, FFFF8201-FFFF820D, FFFF8240-FFFF8263, FFFF8400-FFFF85FF,
 * with or without the FF image byte) and a size of 1 or 2 bytes; an
 * access takes no dot time. A read of an address neither chip answers
 * returns ATARICHIPS_TTVIDEO_NONE so the host can raise a bus error or
 * try something else.
 *
 * PICTURES. Each completed frame is kept as XRGB8888, the visible window
 * only (the border included, the blanking not): atarichips_ttvideo_frame()
 * returns the last complete one. Its size follows the mode: 704 x 412 in
 * the ST modes, 704 x 484 in TT low and medium, 1312 x 964 in TT high
 * (the timing those come from is UNVERIFIED, doc/tt_shifter.md).
 *
 * COST: see test_ttvideo, which prints it; the README's table has the
 * figure measured on the development VM.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef ATARICHIPS_TTVIDEO_H
#define ATARICHIPS_TTVIDEO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AtarichipsTTVideo AtarichipsTTVideo;

#define ATARICHIPS_TTVIDEO_NONE 0xffffffffu

/* fetch the 8 bytes at addr (a multiple of 8) of dual-purpose RAM,
 * big-endian: the byte at addr is bits 63-56 of *data */
typedef void (*AtarichipsTTVideoFetch)(void *opaque, uint32_t addr, uint64_t *data);

typedef struct {
    uint8_t hsync, vsync, de, blank, hires;
    uint8_t r, g, b;
} AtarichipsTTVideoPins;

AtarichipsTTVideo *atarichips_ttvideo_new(AtarichipsTTVideoFetch fetch, void *opaque);
void atarichips_ttvideo_free(AtarichipsTTVideo *v);
void atarichips_ttvideo_reset(AtarichipsTTVideo *v);

void atarichips_ttvideo_tick(AtarichipsTTVideo *v, uint64_t dots);
uint64_t atarichips_ttvideo_ticks(const AtarichipsTTVideo *v);

uint32_t atarichips_ttvideo_read(AtarichipsTTVideo *v, uint32_t addr, int size);
void atarichips_ttvideo_write(AtarichipsTTVideo *v, uint32_t addr, int size, uint32_t val);

void atarichips_ttvideo_pins(const AtarichipsTTVideo *v, AtarichipsTTVideoPins *p);
int atarichips_ttvideo_hires(const AtarichipsTTVideo *v);

/* the last complete frame: XRGB8888, *w x *h, rows *w pixels apart;
 * *serial counts frames (0: none yet). NULL before the first. */
const uint32_t *atarichips_ttvideo_frame(const AtarichipsTTVideo *v, int *w, int *h, uint64_t *serial);

/* VSYNC rises: the host's VBL. Called from tick(). */
typedef void (*AtarichipsTTVideoEdge)(void *opaque, int level);
void atarichips_ttvideo_on_sync(AtarichipsTTVideo *v, AtarichipsTTVideoEdge hsync,
                                AtarichipsTTVideoEdge vsync, AtarichipsTTVideoEdge de,
                                void *opaque);

#ifdef __cplusplus
}
#endif

#endif
