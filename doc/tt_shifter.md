# TTVIDEO, the TT030 video shifter (C398082-001A, U204)

`rtl/tt_shifter/tt_shifter.sv`, tested with the MCU's video counter
(`rtl/tt_mcu/tt_mcu_video.sv`) as the board wires them
(`rtl/tt_board/tt_video.sv`) by `tb/tb_tt_video.cpp`. Register map:
[tt030.md](tt030.md), "Video". Document keys as there.

## What the chip does, and where that is said

| Behaviour                                                                                         | Source                                        |
| ------------------------------------------------------------------------------------------------- | --------------------------------------------- |
| ST palette 0-15 at FF8240, ---- Rrrr Gggg Bbbb, capital = least significant bit                   | HRM p.24                                      |
| TT palette 0-255 at FF8400, ---- rrrR gggG bbbB                                                   | HRM p.25 (p.24-25 in the scan)                |
| the ST palette is the active bank of the TT palette: entry n is TT entry 16*bank+n                | Companion VIDEO, HRM p.16, FSM 2.3.1.1        |
| ST shift mode FF8260 ---- --ss; TT shift mode FF8262 s--h -mmm ---- bbbb                          | HRM p.24, Companion `_EsetShift`              |
| the six modes, their resolution and planes                                                        | HRM p.16, FSM 2.3.1.1                         |
| mode 001 indexes the first four entries (of the bank)                                             | HRM p.16                                      |
| planes are interleaved 16-bit words, plane 0 first and the least significant bit                  | HRM p.17, FSM 2.3.1.2                         |
| the data comes 64 bits at a time (through the FUNNELs)                                            | HRM p.17, FSM 2.3.1.2                         |
| the screen starts on an 8-byte boundary; base and counter in the MCU, counter reloaded each frame | HRM p.17, p.24, FSM 2.3.1.2                   |
| duochrome: entry 254 for 0, 255 for 1, inverted by bit 1 of TT entry 0 (bit 0 of ST entry 0)      | HRM p.16, Companion VIDEO                     |
| hyper mono: the low byte of the entry is an 8-bit grey on all three guns                          | HRM p.16, Companion `_EsetGray`               |
| sample and hold: an index of zero shows the last non-zero colour                                  | Companion `_EsetSmear`                        |
| border in a multi-plane mode: palette 0                                                           | HRM p.16                                      |
| the chip generates DE, HSYNC and VSYNC                                                            | FSM 2.2.8.2 (the MCU takes them from TTVIDEO) |

## The model's interfaces

* `dot_en`: one dot clock. In every mode but TT high it is CLK32; in TT
  high the board must supply the high-resolution dot clock, and the
  model says which with `hires` (which changes at the top of a frame).
* Register bus: one core clock per access, `uds`/`lds` the byte lanes,
  a[9:1] of FF8000 + 2a. Byte writes write their own lane.
* Display fetch: `vload` asks for 64 bits; `vack` with `vdata`
  (first word of the four in [63:48]). A four-entry FIFO; a line's
  fetches start at its first dot. `vframe`, `vline` and `vrepeat` tell
  the MCU's counter when to reload, where a line starts, and when to
  read the last line again.
* Video out: `r`, `g`, `b` 8 bits each, a 4-bit gun as itself in both
  nibbles (the 4-bit DAC level, shown at full scale), hyper mono's grey
  byte as is; `de`, `hsync`, `vsync` (active high), `blank`.
* `underrun`: a 16-pixel group was due and its data had not arrived,
  at any time since the top of the frame.

## Unverified facts (modelled; no document says)

* **The timing.** No document found gives the line or frame totals,
  sync widths or porches. The model uses three classes: ST modes
  1024 x 449 dots, TT low/medium 1024 x 525, TT high 1600 x 1000, with
  HSYNC 96 (112) dots and VSYNC 2 (3) lines. 1024 dots at 32.215905 MHz
  (the crystal value in the KiCad redrawing) is 31.46 kHz, VGA's line
  rate, and 449/525 lines then give 70 and 60 Hz; FSM 2.2.8.2 mentions
  "50, 60, or 71 Hz" monitor operation. These are a choice, held by the
  testbench's "timing table" checks so that a change is deliberate.
* **TT high's dot clock.** The redrawing has one video oscillator,
  U203 at 32.215905 MHz, and no second one; 1280 dots a line therefore
  come from a multiple of CLK32 or from several dots per CLK32, which
  the documents do not say. The model asks the host for a separate dot
  clock (`hires`), which serves either reading.
* **ST low and medium are line-doubled** to 400 lines, each line read
  twice from memory (`vrepeat`). The TT's monitor is 31 kHz, so the 200
  line modes have to be shown twice somehow; a line buffer would look
  the same on the screen and different on the bus.
* The timing class changes at the top of a frame; the planes, bank and
  colours change at once.
* Byte writes to the palettes write their lane. Hatari ignores byte
  writes to the ST palette on a TT.
* Reading FF8260 in a TT mode returns mmm's low two bits.
* The upper nibble of a palette entry reads 0.
* Reserved modes 011 and 101: blank picture, border only.
* Duochrome's border is the '0' colour; TT high's border is white; TT
  high draws a set bit black, as ST high does; it has no inversion.
* Smear holds across the whole line and starts each line at index 0.
* Hyper mono applies in every mode but TT high.
* `hsync`/`vsync` polarity at the pins.

## Gaps (behaviour the chip has and the model lacks)

* The pins: MD0-15 is a 16-bit path from the FUNNELs (64 bits arrive
  as four words), LOAD/ODE/XDDE handshakes, CLK16/CLK4/CLK2 outputs,
  the analogue RED/GRN/BLU and the TT high differential mono output.
  None is modelled; the core takes 64 bits at once. No extracted pin
  table and no pad layer (see "Pins" below).
* The ST sync mode bit (FF820A) is stored only.
* Mid-line register writes take effect on the next dot; the real
  chip's pipeline delay is unknown.

## Pins (looked at, not yet extracted)

The schematic's OCR text layer is too damaged around U204 to extract
from (pin numbers read as "57", "ST", "ffff"), and the rules here forbid
repairing it by inference. What has been done: the KiCad redrawing's
84-pin symbol (`tools/kicad_sym_pins.py`) was compared by eye with the
rendered scan of U204 (`tt030-schematic-ocr`, region x 1050-1650,
y 1750-2400 at 110 dpi), and every numbered pin agrees -- 68 connected
pins and 16 not connected:

| Pins                    | Signal                                                  |
| ----------------------- | ------------------------------------------------------- |
| 32                      | CLK32 in                                                |
| 38, 34, 35, 27          | R/W, /LDS, /UDS, /CS                                    |
| 40, 39, 28, 41          | /RDAT, /WDAT, /LOAD, /RESET                             |
| 60-68                   | A9-A1                                                   |
| 42-52, 55-59            | PD15-PD0, on the 68030's D31-D16 (the bus index column) |
| 26-10                   | MD15-MD0, from the FUNNELs                              |
| 4, 83, 78, 75           | RED, GRN, BLU, VDAC                                     |
| 29, 31, 30              | CLK16, CLK2, CLK4 out                                   |
| 37, 7, 36               | ODE, DE, XDDE                                           |
| 8, 9                    | HSYNC, VSYNC                                            |
| 33, 53, 74 / 11, 54, 73 | VDD / VSS                                               |

The redrawing marks /LDS and /UDS as outputs; the scan draws them as
inputs with inversion bubbles. There is no second dot clock pin and no
monochrome output: how TT high's 1280 dots reach the monitor's
"High Resolution Monochrome Out" (HRM p.17) is not on this symbol.

## Measured

`make check-tt_video`: 108 checks. Every active dot of every mode is
compared with the colour the documents give for the bytes in RAM, with
random data and random palettes and with gradients. `make
mutants-tt_video`: see the README. Pictures: `TT_PPM=<dir>` writes each
frame as a PPM.
