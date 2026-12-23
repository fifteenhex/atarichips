# Roadmap

Every custom chip of the TT030 first, then the Falcon030's. Catalogue
parts are retrochips' (its `doc/roadmap.md`; the MFP, YM2149, WD1772,
6850 and 5380 are being added there now).

## TT030

From the KiCad redrawing's symbols, checked against FSM section 2
(doc/tt030.md, "The custom chips").

| Chip        | Part                        | Function                                     | Core                                                    | Test         | Pins | Bridge       |
| ----------- | --------------------------- | -------------------------------------------- | ------------------------------------------------------- | ------------ | ---- | ------------ |
| TTVIDEO     | C398082-001A                | video shifter, palettes, sync generation     | yes: every mode, palettes, duochrome, hyper mono, smear | tb_tt_video  | no   | yes          |
| MCU         | C301225-001A                | memory controller, display fetch, clocks     | video base/counter and FF8001 only                      | with TTVIDEO | no   | with TTVIDEO |
| GLUE        | C301224-001                 | decode, SCU, interrupt priority, bus error   | yes                                                     | tb_tt_glue   | no   | no           |
| DMA (ST)    | C398739-001A                | ACSI/floppy DMA                              | yes                                                     | tb_stdma     | no   | no           |
| DMA_C + DCU | C301223-001A, C300581-001   | SCSI and SCC DMA channels                    | yes (one model, two instances)                          | tb_tt_dmac   | no   | no           |
| SNDSHIFT    | C300579-001                 | STE DMA sound, MICROWIRE                     | no                                                      |              | no   | no           |
| FUNNEL (x2) | C300580-001                 | 64-bit RAM to the 32-bit bus and the shifter | no (the display path takes 64 bits at once)             |              | no   | no           |
| PALs        | C301837, C301838, C398721/2 | glue for the bus and the VME port            | no (the VME GAL equations are on the archive as JED)    |              |      |              |

Next for the TT: the sound shifter (the STE addendum is fetched), the
MCU's DRAM side and the CPU/video slot interleave, pin tables from the
schematic scan, and a board model that wires these to retrochips'
MFPs, SCC, 5380, PSG, ACIAs and RTC.

## Falcon030

| Chip            | Function                                                 | Status                                                                 |
| --------------- | -------------------------------------------------------- | ---------------------------------------------------------------------- |
| VIDEL           | programmable video, ST/STE compatible modes, true colour | core, tb_videl, mutants; every register unverified (no document)       |
| COMBEL          | memory controller, bus glue                              | decode, bus timer, interrupts, own registers; no BLITTER, no DRAM side |
| SDMA / crossbar | sound DMA, the matrix between DMA, DSP, ADC, DAC         | core, tb_falcon_sdma, mutants; registers Hatari's (unverified)         |

The Falcon030 Developer Documentation (25 Jan 1993) is in the refs. Its
Hardware Reference Guide (v2.1, 1 Oct 1992) documents the expansion
port, the video port and genlock, and the DSP and audio matrix -- but
has NO register map for VIDEL: Atari never published one. VIDEL's
registers therefore rest on Hatari's `videl.c`, Linux's atafb and
EmuTOS's behaviour, every one of them an unverified fact (doc/videl.md),
until a document turns up. All three run EmuTOS 1.4 to its desktop in
smol68k's Falcon030 build.

Next for the Falcon: the BLITTER (COMBEL's; EmuTOS uses it when it finds
it), VIDEL's horizontal fine scroll, overlay and interlace fields, the
DSP56001 (retrochips: a catalogue part), IDE, and pin tables -- the
Falcon schematics (Rev A, G, L) are on the archive, not on the VM;
fetching them needs Daniel's permission.
