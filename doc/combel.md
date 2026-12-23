# COMBEL, the Falcon030's decode and bus control

`rtl/combel/combel.sv`, `tb/tb_combel.cpp`, `tb/mutants-combel.sh`.
Document keys: [falcon030.md](falcon030.md).

What Atari's documents say COMBEL does: nothing by name -- DEV does not
say which chip decodes, arbitrates or prioritises interrupts. The
community's account (and Hatari's structure) puts the TT GLUE's jobs and
the BLITTER in COMBEL; this model takes the GLUE's: the decode of the
24-bit bus, the bus timer, the interrupt priority, and the few registers
that belong to no other chip. The BLITTER is not modelled (a gap).

## What the model does, and where that is said

| Behaviour                                                                                         | Source                                 |
| ------------------------------------------------------------------------------------------------- | -------------------------------------- |
| A23-A0 decoded, A31-A24 not: every 16 MiB the same                                                | HRG .8 [D]                             |
| the expansion window $F10000-$F9FFFF                                                              | HRG .11 [D]                            |
| EINT1, EINT3: level 1 and level 3 interrupts, active high                                         | HRG .9 [D]                             |
| an expansion device on MFP_INT/MFP_IEI is ahead of the MFP and the DSP at level 6                 | HRG .9 [D]                             |
| CPUCLK is 8 MHz at reset ($FF8007 bit 0 clear)                                                    | HRG .10 [D]                            |
| the monitor sense M1/M0: 00 mono, 01 ST colour, 10 VGA, 11 TV (read by the OS: $FF8006 bits 7:6)  | HRG .15 [D]                            |
| the joystick matrix $FF9200/$FF9202, paddles $FF9211-$FF9217, light gun $FF9220/$FF9222           | JOY .1-.2 [D]                          |
| the I/O table: which addresses answer, which bus-error                                            | H                                      |
| $FF8006's other bits: memory size in 5, 4, 1; ROM and RAM wait states                             | H (EmuTOS reads the size the same way) |
| $FF8007: 6 warm start (a power-on clears it, a reset does not), 5 STE bus, 2 BLITTER clock, 0 CPU | H                                      |
| the switches at $FF9200's high byte ($BF: switch 7 an HD floppy)                                  | H                                      |
| VBL autovectored at 4, HBL at 2, latched until acknowledged                                       | H (the ST's GLUE)                      |
| the SCC at level 5, the MFP chain at level 6, vectored                                            | H                                      |
| no answer: a bus error after BUS_TIMEOUT ticks                                                    | (a choice: 32 us)                      |

## Unverified facts

Everything sourced to H above, and the bus timer's length.

## Gaps

* The BLITTER (its window decodes; nothing answers).
* The memory controller: DRAM, refresh, the video and DMA slots, the
  bus arbitration HRG .8 lists (CPU, expansion, DMA, sound record,
  sound playback, BLITTER).
* The 68030 bus cycle (DSACK sizing, STERM), the expansion bus's
  synthesised UDS/LDS/DTACK and BMODE (HRG .8, .11).
* STE bus emulation ($FF8007 bit 5): Hatari's byte-only windows that do
  not bus-error in that mode.
* The ROM's first 8 bytes' write protection and user-mode protection of
  the I/O page.
* No pin table, no bridge.

## Gates

`make check-combel`: 65 checks. `make mutants-combel`: every mutant
caught (count in the README).
