# VIDEL, the Falcon030's video chip

`rtl/videl/videl.sv`, `tb/tb_videl.cpp`, `tb/mutants-videl.sh`. Document
keys: [falcon030.md](falcon030.md).

## There is no document

Atari never published VIDEL's registers. DEV describes the video system
from software's side only: the modes (Intro .3: 1, 2, 4, 8 planes and
true colour, 262144 colours, overscan), the screen memory (VID .1:
planes "arranged as they are in an ST, STE or TT", 16 bits of each plane
in adjacent words; true colour one word a pixel, RRRRRGGGGGGBBBBB, the X
bit an overlay bit), VsetMode's mode code and VsetRGB's palette format
(VID .2-.5), and the video port's pins, M1/M0 and the overlay timing
(HRG .12-.16). **So every register address, every bit, and the whole
timing model here are UNVERIFIED**: Hatari's reading (H, falcon/videl.c)
and Linux's (L, atafb.c, which states the line arithmetic and the
display offsets the Aura documentation gave its authors), checked
against what EmuTOS 1.4 programs and draws. What a document does settle
is marked [D] in the testbench: the pixel formats.

## The model

| Behaviour                                                                                                                                        | Source                       |
| ------------------------------------------------------------------------------------------------------------------------------------------------ | ---------------------------- |
| 1, 2 (ST-compatible only), 4, 8 interleaved planes, 16-bit true colour RRRRRGGGGGGBBBBB                                                          | VID .1 [D]                   |
| the Falcon palette: 256 entries of 6 bits a gun (262144 colours) as RRRRRR00 GGGGGG00 00000000 BBBBBB00                                          | Intro .3 [D]; H (the layout) |
| the STE palette, 16 x 12 bits, used after a write to the ST shift mode; the Falcon's after a write to $8266                                      | H                            |
| the ST shift mode's write also sets the line width and the video mode (Hatari's table, by monitor)                                               | H                            |
| bits per pixel from $8266 (bit 10: 1, bit 8: 16, bit 4: 8, else 4) or $8260 in the ST modes                                                      | H                            |
| the colour bank ($8266 bits 3:0) for 16-colour Falcon modes                                                                                      | H                            |
| a line is two halflines of HHT+2 units; a unit is `hp` master clocks (4/2/1 on RGB and TV, 4/2/2 on VGA by the pixel length; 16 in the ST modes) | L                            |
| HBE and HDB (bit 9 clear) count from the line's start, HBB, HDE, HSS and HDB (bit 9 set) from its second half                                    | L                            |
| the display starts hdb_off master clocks after HDB and ends hde_off after HDE (atafb's table by mode)                                            | L                            |
| a pixel is 4, 2 or 1 master clocks (VMD bits 3:2)                                                                                                | H, L                         |
| the vertical registers count halflines; VFT+1 a frame; lines VDB..VDE-1 displayed; VSS..VFT the sync                                             | L                            |
| a frame begins in the middle of a line, so lines start at odd halflines (every Vxx odd)                                                          | L                            |
| VMD bit 0 doubles each line, bit 1 interlaces (the counter then counts lines)                                                                    | H, L                         |
| a line's data starts VWRAP + LOF words after the last line's                                                                                     | H                            |
| the base's high and middle bytes clear the low byte                                                                                              | H                            |
| the video counter reads the address being fetched; VFC and HHC read the counters                                                                 | H                            |
| VBL at the vertical sync's start, HBL at the horizontal sync's start                                                                             | (a choice)                   |
| border colour: palette entry 0                                                                                                                   | H (true colour)              |

The display fetch is a request/acknowledge port like TTVIDEO's: 64 bits
at an 8-byte-aligned address, answered any number of clocks later. A
line's fetch starts where the previous line's display ends and reads
exactly that line's VWRAP words (from its first word's 64-bit entry):
four entries ahead at most, a 16-pixel group's words loaded into a
second buffer while the first is shown. With no line offset the
addresses run on from line to line, which is what a board's fetch that
reads ahead wants. A group not loaded in time sets `underrun` (sticky
for the frame).

## Unverified facts

* Everything in the table not marked [D].
* The master clock's rate: one enable, `dot_en`; the chip's 25.175 and
  32 MHz (VCO bit 2) are the board's business. smol68k's machine gives
  it the core clock, so a VGA frame comes at 38 Hz instead of 60.
* The power-on register values: this model starts in the 640x480,
  16-colour VGA mode EmuTOS programs, so that a frame and its VBL run
  before software sets a mode. The chip's are unknown.
* Where in the frame VBL and HBL fire, and the video counter's reload
  (at the vertical sync).
* That a VFT reached at a line's end waits half a line before the frame
  wraps (keeps lines on odd halflines after a mode change).
* When the real VIDEL fetches a line, and that it reads VWRAP words and
  no more.

## Gaps

* Horizontal fine scroll ($8264/$8265) is stored and not applied.
* Overlay mode, genlock, external sync and the external clock.
* Interlace's alternate fields; the mono monitor's no-border rule.
* The STE palette's byte-write quirk (Hatari: a byte written to one half
  is written to both).
* HFS, HEE and the sync polarities (VCO bits 5, 6) are stored only.
* No pin table.

## Gates

`make check-videl`: 159 checks over 13 modes, every pixel of every
frame compared with the memory's contents through the palette (random
data), and every frame's 64-bit loads counted. `make -C rtlbridge
check`: `test_videl`, the C bridge (`atarichips_videl.h`). `make mutants-videl`: every mutant caught (count in the README).
