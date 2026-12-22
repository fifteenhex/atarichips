/*
 * atarichips_ttdmac.h - one TT030 SCSI or SCC DMA channel (DMA_C + DCU,
 * rtl/tt_dmac/tt_dmac.sv), verilated, as a C object. A TT has two: SCSI
 * at FFFF8700, SCC at FFFF8C00.
 *
 * ONE TICK IS ONE CORE CLOCK of the model. A byte to or from the
 * peripheral takes four (a two-clock DACK and its gap) and a double word
 * to or from memory one, so a host that ticks the channel at 8 MHz moves
 * at most 2 Mbyte/s; tick it faster to go faster -- the SCSI bus has no
 * real-time content.
 *
 * THE PERIPHERAL. The host sets the DRQ level (the 5380's DRQ, or the
 * SCC's W/REQ) and supplies two callbacks: get() is called when the
 * channel reads a byte from the peripheral (input), put() when it
 * writes one (output). A 5380 model drops DRQ in its get/put, as the
 * real one drops it on DACK.
 *
 * MEMORY. Double words, big-endian, through read32/write32; a non-zero
 * return is a bus error, which stops the channel and sets status b.
 *
 * REGISTERS. read()/write() take the offset from the channel's base
 * (0x01-0x0F the odd pointer and count bytes, 0x10/0x12 the residue
 * words, 0x15 the control byte) and a size of 1 or 2. A read of the
 * control register clears b and z, as the chip's does; peek() does not.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef ATARICHIPS_TTDMAC_H
#define ATARICHIPS_TTDMAC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AtarichipsTTDmac AtarichipsTTDmac;

typedef struct {
    int (*read32)(void *opaque, uint32_t addr, uint32_t *data);
    int (*write32)(void *opaque, uint32_t addr, uint32_t data);
    uint8_t (*get)(void *opaque);
    void (*put)(void *opaque, uint8_t byte);
} AtarichipsTTDmacOps;

AtarichipsTTDmac *atarichips_ttdmac_new(const AtarichipsTTDmacOps *ops, void *opaque);
void atarichips_ttdmac_free(AtarichipsTTDmac *d);
void atarichips_ttdmac_reset(AtarichipsTTDmac *d);

void atarichips_ttdmac_tick(AtarichipsTTDmac *d, uint64_t n);
void atarichips_ttdmac_set_drq(AtarichipsTTDmac *d, int level);
int atarichips_ttdmac_irq(const AtarichipsTTDmac *d);    /* 1: b or z set (MFP-2 pin low) */

uint32_t atarichips_ttdmac_read(AtarichipsTTDmac *d, unsigned off, int size);
uint32_t atarichips_ttdmac_peek(AtarichipsTTDmac *d, unsigned off, int size);
void atarichips_ttdmac_write(AtarichipsTTDmac *d, unsigned off, int size, uint32_t val);

#ifdef __cplusplus
}
#endif

#endif
