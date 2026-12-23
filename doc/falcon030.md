# The Falcon030's custom chips

The Atari Falcon030 (1992): a 68030 at 16 MHz on a 16-bit, 24-bit
address bus, a DSP56001, and three custom chips this repository models:

| Chip        | Here                                       | Doc                              |
| ----------- | ------------------------------------------ | -------------------------------- |
| VIDEL       | `rtl/videl/videl.sv`                       | [videl.md](videl.md)             |
| COMBEL      | `rtl/combel/combel.sv`                     | [combel.md](combel.md)           |
| sound chip  | `rtl/falcon_sdma/falcon_sdma.sv`           | [falcon_sdma.md](falcon_sdma.md) |
| ST DMA chip | `rtl/stdma/stdma.sv` (the TT's, unchanged) | [stdma.md](stdma.md)             |

Catalogue parts (retrochips): the MC68901 MFP, two MC6850 ACIAs, the
YM2149, the MC146818A, the Z85C30, the WD1772 (the Falcon's is the
"AJAX" FDC, Hardware .4), the NCR 5380. The DSP56001 is not modelled (a
gap; smol68k's Falcon build has a host-port stub).

## Documents (`/workspace/files/atarichips-refs/`)

| Key | Document                                                                                      |
| --- | --------------------------------------------------------------------------------------------- |
| HRG | Atari Falcon030 Hardware Reference Guide v2.1 (1 Oct 1992), pages Hardware .1-.35, inside DEV |
| SND | the XBIOS "Sound Documentation" (Sound .1-.10), inside DEV                                    |
| VID | the "Video Documentation" (Video .1-.6), inside DEV                                           |
| JOY | "Joystick/Keypad Matrix" (Joystick .1-.2), inside DEV                                         |
| DEV | Atari Falcon030 Developer Documentation, 25 Jan 1993 (120-page scan, no text layer)           |
| H   | Hatari (GPL): falcon/videl.c, falcon/crossbar.c, ioMemTabFalcon.c, stMemory.c, ncr5380.c      |
| L   | Linux drivers/video/fbdev/atafb.c (GPL): VIDEL's line arithmetic, from the Aura documents     |

The scan has no text layer: its pages were rendered and read. DEV has
**no register map for any chip**: Atari documented the XBIOS calls, the
expansion and video ports and the audio subsystem's structure, not the
chips' registers. Every register address and bit position here is
therefore Hatari's, and listed as unverified in each chip's doc; the
behaviour behind them is the document's wherever DEV describes it.

## The map

The bus is 24 bits (HRG .8: A23-A1 on the expansion port); every 16 MiB
of the 68030's space is the same. TOS reaches I/O through $FFFF8000.

| Range           | What                                  | Source                                   |
| --------------- | ------------------------------------- | ---------------------------------------- |
| $000000-$000007 | the ROM's first 8 bytes               | (the ST's)                               |
| $000008-$DFFFFF | ST RAM, up to 14 MiB                  | HRG .3 (16 MiB board, 14 used: Intro .1) |
| $E00000-$EFFFFF | ROM, 512 KiB                          | HRG .3                                   |
| $F00000-$F0003F | IDE                                   | H                                        |
| $F10000-$F9FFFF | the expansion port's window           | HRG .11                                  |
| $FA0000-$FBFFFF | cartridge                             | (the ST's)                               |
| $FF8000-$FF8001 | ST memory configuration               | H                                        |
| $FF8006-$FF8007 | monitor/memory configuration, bus ctl | HRG .15 (monitor bits), H                |
| $FF8200-$FF82C3 | VIDEL                                 | H                                        |
| $FF8604-$FF860F | ST DMA (floppy, SCSI through HDC)     | GUIDE, H                                 |
| $FF8800-$FF8803 | YM2149                                | EHS                                      |
| $FF8900-$FF8943 | the sound chip                        | H                                        |
| $FF8960-$FF8963 | MC146818A                             | H                                        |
| $FF8A00-$FF8A3F | BLITTER                               | H                                        |
| $FF8C80-$FF8C87 | Z85C30                                | HRG .35 (the SCC), H (the address)       |
| $FF9200-$FF9223 | joysticks, paddles, light gun         | JOY .1-.2                                |
| $FF9800-$FF9BFF | VIDEL's 256-entry palette             | H                                        |
| $FFA200-$FFA207 | DSP56001 host port                    | HRG .26 ("eight byte locations"), H      |
| $FFFA00-$FFFA2F | MC68901                               | (the ST's)                               |
| $FFFC00-$FFFC07 | the two MC6850s                       | (the ST's)                               |

## Interrupts

COMBEL's priority (combel.md): VIDEL's HBL at 2 and VBL at 4 (H; the
ST's), the expansion's EINT1/EINT3 at 1 and 3 (HRG .9), the SCC at 5,
the MFP at 6 with an expansion device ahead of it on MFP_IEI (HRG .9).
The MFP's inputs (H, and HRG .34-.35 for GPIP1 and GPIP6): GPIP4 the
ACIAs, GPIP5 the FDC and the 5380 together, GPIP7 the sound chip's
SNDINT, timer A's input its SOUNDINT (SND .5: "Interrupts can come from
TimerA or the MFP i7"), timer B's input VIDEL's display enable.
