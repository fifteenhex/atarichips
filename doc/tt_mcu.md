# The TT030 MCU (C301225-001A, U206): what is modelled

FSM 2.2.8: clock dividers (16 MHz into 4 MHz, 8 MHz, 500 kHz), video
timing (it takes DE, HSYNC and VSYNC from TTVIDEO to time refresh; a
register selects 50, 60 or 71 Hz monitor operation), bus arbitration,
DRAM RAS/CAS and refresh, loading the shifter, chip selects for the
6850s, the MFP, the DMA chip, the PSG and the ROMs. 144 pins in the
KiCad redrawing (MAD0-9 multiplexed DRAM address, CAS0-3, RASA/B,
LOAD, DE/HSYNC/VSYNC, SNDCS, RTC, ROM1-4, KBCS, FDCS, ...).

Modelled so far: `rtl/tt_mcu/tt_mcu_video.sv` -- the video base and
counter registers and FF8001, tested with TTVIDEO (tt_shifter.md).

## Unverified facts

* Base High/Mid writes clear Base Low (Hatari).
* FF820A: bit 0 stored, bit 1 reads 0 (HRM's "---- --0x"); what it does
  on the TT is not said. FSM's "50, 60, or 71 Hz" register may be it.
* The counter rewinds for the second showing of a line-doubled line.

## Gaps

* FF8001's meaning on the TT (the ST's bank sizes, EHS 2.2, do not
  obviously apply to 2-4 MB of 256K x 4 DRAM on a 64-bit bus).
* Everything else in the list above: DRAM timing and refresh, the
  interleave of CPU and video slots (HRM p.7: 250 ns slices), the
  FUNNELs, the chip selects (the GLUE model carries a decode), the
  clock dividers.
