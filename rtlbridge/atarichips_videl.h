/*
 * atarichips_videl.h - the Falcon030's VIDEL (rtl/videl/videl.sv),
 * verilated, as a C object an emulator can drive.
 *
 * ONE TICK IS ONE MASTER CLOCK (25.175 or 32 MHz on a Falcon, chosen by
 * VCO bit 2; the host decides which rate its ticks stand for). The display
 * data is fetched through the host's read callback, 64 bits at a time,
 * as VIDEL asks for it; the callback must answer at once.
 *
 * REGISTERS. read() and write() take the full 68030 address ($FF8200-
 * $FF82C3 and the palette $FF9800-$FF9BFF, with any image byte: the
 * Falcon decodes 24 bits) and a size of 1 or 2 bytes; an access takes no
 * master-clock time. A read of an address VIDEL does not answer returns
 * ATARICHIPS_VIDEL_NONE. Every register is UNVERIFIED (doc/videl.md: no
 * Atari document gives VIDEL's registers).
 *
 * PICTURES. Each completed frame is kept as XRGB8888, the display-enable
 * window only (the border not included): atarichips_videl_frame().
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef ATARICHIPS_VIDEL_H
#define ATARICHIPS_VIDEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AtarichipsVidel AtarichipsVidel;

#define ATARICHIPS_VIDEL_NONE 0xffffffffu

/* the monitor sense (M1/M0): 0 mono, 1 RGB, 2 VGA, 3 TV */
enum { ATARICHIPS_VIDEL_MONO, ATARICHIPS_VIDEL_RGB, ATARICHIPS_VIDEL_VGA, ATARICHIPS_VIDEL_TV };

/* fetch the 8 bytes at addr (a multiple of 8), big-endian: the byte at
 * addr is bits 63-56 of *data */
typedef void (*AtarichipsVidelFetch)(void *opaque, uint32_t addr, uint64_t *data);
/* VBL and HBL: called from tick() at each pulse */
typedef void (*AtarichipsVidelPulse)(void *opaque);

AtarichipsVidel *atarichips_videl_new(int monitor, AtarichipsVidelFetch fetch, void *opaque);
void atarichips_videl_free(AtarichipsVidel *v);
void atarichips_videl_reset(AtarichipsVidel *v);

void atarichips_videl_tick(AtarichipsVidel *v, uint64_t clocks);
uint64_t atarichips_videl_ticks(const AtarichipsVidel *v);

uint32_t atarichips_videl_read(AtarichipsVidel *v, uint32_t addr, int size);
void atarichips_videl_write(AtarichipsVidel *v, uint32_t addr, int size, uint32_t val);

void atarichips_videl_on_pulse(AtarichipsVidel *v, AtarichipsVidelPulse vbl,
                               AtarichipsVidelPulse hbl, void *opaque);
/* the display enable now (the MFP's timer B input on the Falcon) */
int atarichips_videl_de(const AtarichipsVidel *v);

/* the last complete frame: XRGB8888, *w x *h; *serial counts frames
 * (0: none yet); *underrun says it was drawn with data missing. NULL
 * before the first. */
const uint32_t *atarichips_videl_frame(const AtarichipsVidel *v, int *w, int *h,
                                       uint64_t *serial, int *underrun);

#ifdef __cplusplus
}
#endif

#endif
