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
custom register, each with the document that settles it.

## State

| Chip                    | Part                       | Core                                                                    | Testbench                            | Pins | Bridge       | Doc                                    |
| ----------------------- | -------------------------- | ----------------------------------------------------------------------- | ------------------------------------ | ---- | ------------ | -------------------------------------- |
| TTVIDEO (TT shifter)    | C398082-001A               | all six modes, both palettes, banks, duochrome, hyper mono, smear, sync | tb_tt_video (with the MCU's counter) | no   | yes          | [doc/tt_shifter.md](doc/tt_shifter.md) |
| MCU (memory controller) | C301225-001A               | video base and counter, FF8001                                          | with TTVIDEO                         | no   | with TTVIDEO | [doc/tt_mcu.md](doc/tt_mcu.md)         |
| GLUE (decode, SCU)      | C301224-001                | decode, SCU, interrupt priority, protection, bus timer                  | tb_tt_glue                           | no   | no           | [doc/tt_glue.md](doc/tt_glue.md)       |
| SCSI/SCC DMA            | C301223-001A + C300581-001 | registers, two assembly words, residue, both directions                 | tb_tt_dmac                           | no   | no           | [doc/tt_dmac.md](doc/tt_dmac.md)       |
| ST DMA (ACSI/floppy)    | C398739-001A               | registers, two 16-byte FIFOs, sector count, both directions             | tb_stdma                             | no   | no           | [doc/stdma.md](doc/stdma.md)           |

Gates as of this commit: `make check` lint clean and **365 checks**
(tb_tt_video 110, tb_tt_glue 154, tb_tt_dmac 59, tb_stdma 42);
`make mutants` **107 of 107 caught** (37, 36, 17, 17); `make -C
rtlbridge check` 27 checks. `make area`: tt_video 19279 cells / 3619
flops (the palette is flops), stdma 2069 / 326, tt_dmac 1687 / 274,
tt_glue 535 / 42.

[doc/roadmap.md](doc/roadmap.md) lists the rest of the TT and the
Falcon. Every figure here is from simulation; nothing has been near a
real TT.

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
