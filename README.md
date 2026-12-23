# atarichips

SystemVerilog recreations of the **Atari TT030's and Falcon030's custom
chips** -- the parts only Atari's machines have -- usable as FPGA blocks
and, through `rtlbridge/`, as C models an emulator can link.

It follows retrochips' method (`/workspace/src/retrochips`): for every
chip a tested synchronous core, a testbench whose every expectation
comes from a document, a mutation suite that proves the testbench can
fail, a C model, and a doc that keeps **gaps** (behaviour the chip has
and the model lacks) apart from **unverified facts** (behaviour the model
has where no document says whether it is right). Catalogue parts (the
MFPs, YM2149, WD1772, ACIAs, NCR 5380, Z85C30, MC146818, DSP56001)
belong in retrochips; a board model here will take them from it.

Start with [doc/tt030.md](doc/tt030.md): the TT's memory map and every
custom register, each with the document that settles it; for the
Falcon, [doc/falcon030.md](doc/falcon030.md) -- whose chips have NO
register documentation from Atari, so every Falcon register address here
is Hatari's reading and marked unverified.

## State

| Chip                    | Part                       | Core                                                                    | Testbench                            | Pins | Bridge       | Doc                                      |
| ----------------------- | -------------------------- | ----------------------------------------------------------------------- | ------------------------------------ | ---- | ------------ | ---------------------------------------- |
| TTVIDEO (TT shifter)    | C398082-001A               | all six modes, both palettes, banks, duochrome, hyper mono, smear, sync | tb_tt_video (with the MCU's counter) | no   | yes          | [doc/tt_shifter.md](doc/tt_shifter.md)   |
| MCU (memory controller) | C301225-001A               | video base and counter, FF8001                                          | with TTVIDEO                         | no   | with TTVIDEO | [doc/tt_mcu.md](doc/tt_mcu.md)           |
| GLUE (decode, SCU)      | C301224-001                | decode, SCU, interrupt priority, protection, bus timer                  | tb_tt_glue                           | no   | no           | [doc/tt_glue.md](doc/tt_glue.md)         |
| SCSI/SCC DMA            | C301223-001A + C300581-001 | registers, two assembly words, residue, both directions                 | tb_tt_dmac                           | no   | yes          | [doc/tt_dmac.md](doc/tt_dmac.md)         |
| ST DMA (ACSI/floppy)    | C398739-001A               | registers, two 16-byte FIFOs, sector count, both directions             | tb_stdma                             | no   | no           | [doc/stdma.md](doc/stdma.md)             |
| VIDEL (Falcon video)    | -                          | 1/2/4/8 planes, true colour, both palettes, atafb's timing model        | tb_videl (13 modes, every pixel)     | no   | yes          | [doc/videl.md](doc/videl.md)             |
| COMBEL (Falcon decode)  | -                          | 24-bit decode, bus timer, interrupt priority, FF8006/7, joystick ports  | tb_combel                            | no   | no           | [doc/combel.md](doc/combel.md)           |
| Falcon sound (SDMA)     | -                          | play/record DMA, 4x4 matrix, codec adder/gain/attenuation, prescaler    | tb_falcon_sdma                       | no   | yes          | [doc/falcon_sdma.md](doc/falcon_sdma.md) |

Gates as of this commit: `make check` lint clean and **655 checks**
(tb_tt_video 110, tb_tt_glue 154, tb_tt_dmac 59, tb_stdma 42, tb_videl
159, tb_combel 65, tb_falcon_sdma 66); `make mutants` **197 of 197
caught** (the TT's 107: 37, 36, 17, 17; the Falcon's 90: videl 31,
combel 23, falcon_sdma 36); `make -C rtlbridge check` 53 checks (the Falcon's two bridges 26 of them). `make
area`: tt_video 19279 cells / 3619 flops (the palette is flops), stdma
2069 / 326, tt_dmac 1687 / 274, tt_glue 535 / 42, videl 21428 / 5140
(its palette too), falcon_sdma 23876 / 1149, combel 460 / 24. `JOBS=n`
(make) and `MUT_JOBS=n` (the mutation suites) cap Verilator's parallel
jobs on a shared machine.

[doc/roadmap.md](doc/roadmap.md) lists the rest of the TT and the
Falcon. Every figure here is from simulation; nothing has been near a
real TT or Falcon. smol68k's Falcon030 build (`docs/falcon030.md` there,
branch `intern-falcon030-20261222`) runs VIDEL, COMBEL and the sound chip
with EmuTOS 1.4 to its GEM desktop.

## Building and testing

Needs `verilator` (5.x) and `yosys`.

```
make check      lint, then every testbench
make mutants    put known defects back; every one must fail its testbench
make area       yosys cell and flop counts
make -C rtlbridge check    the C library and its smoke tests
```

`TT_PPM=<dir> ./obj/tt_video/Vtt_video` (a kept build of the video
testbench) writes every frame it checks as a PPM to look at.

## Licence

**GPL-2.0-or-later**; see `LICENSE` (GPLv2) and the SPDX line in every
file. Hatari, EmuTOS, MAME and Linux are read as references for what
software expects; nothing is copied from them.
