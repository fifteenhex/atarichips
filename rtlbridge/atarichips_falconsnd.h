/*
 * atarichips_falconsnd.h - the Falcon030's sound chip (sound DMA and the
 * connection matrix, rtl/falcon_sdma), verilated, as a C object an
 * emulator can drive.
 *
 * ONE TICK IS ONE CLOCK of the host's bus at `clock_hz` (given at new());
 * the shim derives the chip's three rate bases (25.175 MHz / 256, 32 MHz
 * / 256, 50.066 kHz) from it. DMA goes through the host's callbacks:
 * playback reads aligned longwords, record writes words; both must answer
 * at once. Every DAC sample is handed to the host's callback.
 *
 * REGISTERS. read() and write() take the full 68030 address ($FF8900-
 * $FF8943, with any image byte) and a size of 1 or 2; an access takes no
 * time. A read of an address the chip does not answer returns
 * ATARICHIPS_FALCONSND_NONE. The register layout is Hatari's reading
 * (doc/falcon_sdma.md: UNVERIFIED).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef ATARICHIPS_FALCONSND_H
#define ATARICHIPS_FALCONSND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AtarichipsFalconSnd AtarichipsFalconSnd;

#define ATARICHIPS_FALCONSND_NONE 0xffffffffu

/* playback: the longword at addr (a multiple of 4), big-endian */
typedef uint32_t (*AtarichipsFalconSndRead)(void *opaque, uint32_t addr);
/* record: the word at addr (even), big-endian */
typedef void (*AtarichipsFalconSndWrite)(void *opaque, uint32_t addr, uint16_t data);
/* a DAC sample, left and right */
typedef void (*AtarichipsFalconSndDac)(void *opaque, int16_t left, int16_t right);

AtarichipsFalconSnd *atarichips_falconsnd_new(double clock_hz, AtarichipsFalconSndRead rd,
                                              AtarichipsFalconSndWrite wr,
                                              AtarichipsFalconSndDac dac, void *opaque);
void atarichips_falconsnd_free(AtarichipsFalconSnd *s);
void atarichips_falconsnd_reset(AtarichipsFalconSnd *s);

void atarichips_falconsnd_tick(AtarichipsFalconSnd *s, uint64_t clocks);

uint32_t atarichips_falconsnd_read(AtarichipsFalconSnd *s, uint32_t addr, int size);
void atarichips_falconsnd_write(AtarichipsFalconSnd *s, uint32_t addr, int size, uint32_t val);

/* the ADC's inputs: the PSG and the microphone, signed 16 bits */
void atarichips_falconsnd_adc_in(AtarichipsFalconSnd *s, int16_t psg_l, int16_t psg_r,
                                 int16_t mic_l, int16_t mic_r);
/* the interrupt lines (1 = idle): SNDINT (MFP GPIP7), SOUNDINT (timer A) */
int atarichips_falconsnd_sndint(const AtarichipsFalconSnd *s);
int atarichips_falconsnd_soundint(const AtarichipsFalconSnd *s);
/* the DSP connector's GPIO: pins in, and the driven value and enables out */
void atarichips_falconsnd_gpio(AtarichipsFalconSnd *s, unsigned in, unsigned *out, unsigned *oe);

#ifdef __cplusplus
}
#endif

#endif
