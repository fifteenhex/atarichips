# The TT030 GLUE (C301224-001, U605): decode, SCU, interrupts, bus error

`rtl/tt_glue/tt_glue.sv`, `tb/tb_tt_glue.cpp`. Registers and maps:
[tt030.md](tt030.md). Document keys as there.

That the System Control Unit is in this chip is read from the GLUE's
pins in the KiCad redrawing (SIR0/5/6/7, SYSI, BIR1-7, IPL0-2, IACK5,
IACK6, AVEC, HSYNC, VSYNC, BERR, IOCS1/2, MFP1/2, FPU, D0-D7, A0-A31,
FC0-2): it takes every interrupt line and drives the 68030's IPL, so
the SCU's registers, which are byte wide, are its D0-D7. To be checked
against the scan of the schematic.

## What the model does, and where that is said

| Behaviour                                                                                           | Source                                  |
| --------------------------------------------------------------------------------------------------- | --------------------------------------- |
| the memory map, the ST image at 00000000 and FF000000, the I/O map                                  | HRM p.21-23                             |
| IOCS1 decodes FFA000-FFA1FF, IOCS2 FFA200-FFA3FF                                                    | HRM p.28 note                           |
| the FPU is coprocessor ID 1                                                                         | HRM p.6                                 |
| ROM's first 8 bytes: supervisor, read only; RAM 000008-0007FF supervisor only; else bus error       | HRM p.6-7, p.22                         |
| a write to FFD000xx sets the fast RAM refresh rate and bus-errors                                   | HRM p.21                                |
| the bus timer bus-errors a cycle nothing concludes                                                  | HRM p.9                                 |
| SCU registers at FF8E01-FF8E0F, odd bytes                                                           | HRM p.27                                |
| masks bits 7-1, bit 0 unused; cleared at reset, disabling all interrupts                            | HRM p.8, p.27                           |
| state registers: the lines before the mask, read only                                               | HRM p.8, p.27                           |
| GPRs reset only at power-up                                                                         | HRM p.27                                |
| system interrupter: bit 0 requests level 1, clearing it removes the request; autovectored, MPU only | HRM p.9, p.27                           |
| VME interrupter: bit 0 drives VMEbus IRQ3; needs the level 3 system mask; then interrupts the 68030 | HRM p.20 (VME Interrupter), p.29 note 3 |
| IRQ5 (SCC) and IRQ6 (MFPs) are masked by the VME mask only                                          | HRM p.8                                 |
| HSYNC level 2 and VSYNC level 4 autovectored; SYSFAIL a system level 7                              | HRM p.9, p.29                           |
| within a level the system source first; at 5 and 6 the board's device first                         | HRM p.29 note 1                         |
| only 5 and 6 have IACK pins on the board                                                            | HRM p.9                                 |

## Unverified facts (modelled; no document says)

* **The bus timer's length.** HRM p.9's number is unreadable in the
  scan and garbled ("In") in the transcription. A parameter,
  `BUS_TIMEOUT` ticks of an input `tick`, so the board chooses both.
* **HSYNC and VSYNC are latched on their leading edge and cleared by
  their level's acknowledge**, as on the ST. The HRM's "the physical
  status of the interrupt lines" would make them levels instead; a
  level would interrupt for as long as the sync pulse lasts.
* Hatari clears the pending state whenever a mask register is read or
  written ("accessing sys int mask resets all pending interrupt
  requests"), from its reading of the Profibuch. Not modelled: the HRM
  describes the state as the lines themselves.
* What the system state's bit 3 is: the model shows the VME
  interrupter's own request there, which is what "the 68030 will be
  immediately interrupted" (HRM p.20) needs.
* The system interrupter stays requested through its acknowledge.
* Reserved areas are not bus-errored by decode: they end by the bus
  timer, because nothing answers.
* TT RAM is decoded to 01000000-013FFFFF as the HRM's map has it; the
  same page says 16 MB fit with 4 Mbit parts.
* User-mode access to the I/O page is not bus-errored. The ST's GLUE
  does; no TT document says either way.

## Gaps

* The VMEbus itself: arbitration, the A24/A16 cycles, SYSRESET, the
  VME status-ID cycle (the HRM's "status ID of 0xFF" for the VME
  interrupter is only in Hatari's comment).
* Dynamic bus sizing and DSACK generation for the selected devices:
  the GLUE's DSACK1 pin is not modelled.
* The FFD000xx refresh rate itself (the strobe is an output; what the
  data selects is not documented).
* No pin table yet (84 pins in the redrawing).
