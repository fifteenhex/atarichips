# The ST-compatible ACSI/floppy DMA chip (C398739-001A, U408 on the TT)

`rtl/stdma/stdma.sv`, `tb/tb_stdma.cpp`. The ST's DMA chip, kept in the
TT for the ACSI port and the WD1772 (HRM p.11: it reaches dual-purpose
RAM only). An Atari custom chip used across the ST, STE, Mega and TT,
so it lives here and not in retrochips.

| Key   | Document                                                                        |
| ----- | ------------------------------------------------------------------------------- |
| EHS   | Engineering Hardware Specification of the Atari ST, 7 Jan 1986 (2.3, 5.6, 9)    |
| GUIDE | Atari ACSI/DMA Integration Guide, 28 Jun 1991, its own page numbers             |
| CWIK  | Jorge Cwik, "ST DMA chip FIFO buffers" (2025), read from the die                |
| HRM   | TT030 Hardware Reference Manual p.25 (the same registers at the TT's addresses) |

## What the model does, and where that is said

| Behaviour                                                                                                                           | Source               |
| ----------------------------------------------------------------------------------------------------------------------------------- | -------------------- |
| FF8604 data (controller register or sector count), FF8606 status/mode, FF8609/0B/0D address                                         | EHS 9, GUIDE p.16    |
| mode: 8 write/_read, 7 DRQ from floppy (1) or ACSI (0), 4 sector count select, 3 CS to ACSI (1) or floppy (0), 2-1 register address | EHS 9, GUIDE p.17-18 |
| mode bit 6: disable/_enable DMA                                                                                                     | EHS 9                |
| changing bit 8 resets the controller: FIFOs flushed, sector count cleared                                                           | GUIDE p.11, p.17     |
| the mode register is write only and not reset by system reset                                                                       | GUIDE p.11           |
| status: 0 _error, 1 _sector count zero, 2 DRQ                                                                                       | EHS 9, GUIDE p.16    |
| the sector count is 8 bits, in 512-byte blocks                                                                                      | GUIDE p.11, p.17     |
| two 16-byte FIFOs                                                                                                                   | GUIDE p.11, CWIK     |
| on a read, a FIFO goes to memory only when completely filled                                                                        | GUIDE p.18, p.13     |
| a DRQ is answered with _ACK (ACSI) or a read or write of the floppy controller                                                      | GUIDE p.13, EHS 5.6  |

## Unverified facts

* GUIDE p.16 calls mode bits 5 and 6 reserved; EHS calls bit 6
  disable/_enable DMA. The model follows the EHS.
* A DRQ while the sector count is zero clears status bit 0 (error) and
  moves nothing: Hatari's comment, "verified on STF". Reading the status
  does not clear it; the write/_read toggle does.
* The sector count steps when a FIFO's worth that completes a 512-byte
  block has gone to or come from memory (Hatari's rule).
* On a write the FIFOs are filled from memory as soon as the count is
  loaded, before any request.
* The DMA reads the floppy controller's data register with CA2 CA1 = 11
  whatever the mode bits say.
* The upper status bits read 0; Hatari reads the last FF8604 value
  there ("verified on a real STF"). A read of the sector count returns 0.
* The length of a DMA byte strobe (`STROBE`; GUIDE p.13: _ACK 250 ns).

## Gaps

* The address counter's width and wrap, and any alignment it forces.
* Bus arbitration with the CPU (EHS: "first come, first served") and
  the TT's priority list (HRM p.31): the model has a master port.
* CWIK's latch-level shifting order inside a FIFO (not observable
  from the registers).
* No pin table (40 pins in the KiCad redrawing).
