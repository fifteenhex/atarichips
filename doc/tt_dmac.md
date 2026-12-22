# The TT030 SCSI and SCC DMA channel (DMA_C C301223-001A + DCU C300581-001)

`rtl/tt_dmac/tt_dmac.sv`, `tb/tb_tt_dmac.cpp`. Registers:
[tt030.md](tt030.md), "SCSI DMA and SCC DMA". Document keys as there.

Two chips per channel, the bus interface (DMA_C, "strapped externally
for either SCSI or SCC", HRM p.10) and the Data Control Unit that
latches the byte lane (DCU, FSM 2.2.7.1); one model here, instantiated
twice by a board.

## What the model does, and where that is said

| Behaviour                                                                                              | Source                                                                          |
| ------------------------------------------------------------------------------------------------------ | ------------------------------------------------------------------------------- |
| pointer and count as four odd bytes each, residue +10/+12 read only, control at +15                    | HRM p.10, p.25-27                                                               |
| control bz00 00ed; b and z read only, cleared by reading the register                                  | HRM p.25                                                                        |
| two assembly double words; the second written in the same bus transaction if full in time              | HRM p.9, FSM 2.2.7.1                                                            |
| an input not ending on a double word leaves its last bytes in the residue                              | HRM p.10                                                                        |
| the pointer's low bits are "correctly incremented"                                                     | HRM p.10                                                                        |
| the residue's valid bytes are its first (pointer & 3), high bytes, for the double word at pointer & ~3 | Linux atari_scsi.c `atari_scsi_fetch_restbytes`                                 |
| the pointer counts bytes into the assembly words, the count bytes moved                                | Linux atari_scsi.c (the residual "must be calculated from the address pointer") |
| terminal count interrupts and disables the channel                                                     | HRM p.11                                                                        |
| a bus error disables the channel at once and sets b; b reaches an MFP-2 input                          | HRM p.11, p.30                                                                  |
| double-word ports only; physical addresses                                                             | HRM p.9-10                                                                      |

## Unverified facts

* The DACK strobe's length and the idle clock between bytes
  (`STROBE`, 2 here).
* Output: the pointer advances per byte sent, like input. Linux's note
  that after a disconnect "the address register ... may be a few bytes
  farer than it actually read ... 9 bytes" says the real chip counts
  what it prefetched; the model's pointer would not show that.
* Output fetches only the double words the count needs. Linux's
  "a bus error happens when DMA-ing from the last page ... (DMA
  prefetch!)" says the real chip reads ahead past the end; not modelled.
* A transfer starting mid double word on input writes whole double
  words, so the bytes before the start in the first one are whatever the
  assembly word held. The HRM says DMA "can be done to any byte
  boundary" and also that only double-word ports work; how the real chip
  treats the first double word is not described.
* The interrupt is `b or z`, active high here (MFP-2's pins are active
  low, HRM p.30).
* Enabling the channel again discards double words the last transfer
  assembled and has not yet written.
* Setting direction and enable in one write is accepted. The HRM says
  not to; what goes wrong is not said.

## Gaps

* The 68030 bus cycle (SIZ, DSACK, STERM, BR/BG/BGACK arbitration
  against the ACSI/floppy DMA, which has priority, HRM p.31) and the
  DCU's pins: the model has a request/acknowledge master port.
* The SCC strap's differences, if any: none is documented, so the two
  channels are one model.
* No pin table.
