# Working on atarichips

Read `README.md`, then `doc/roadmap.md` and `doc/tt030.md`. This file is
the procedure. It is retrochips' (`/workspace/src/retrochips/AGENTS.md`)
applied to the Atari custom chips.

atarichips holds the chips only Atari's machines have: the TT030's
TTVIDEO, MCU, GLUE, DMA chips and FUNNELs, the ST DMA chip the TT keeps,
and next the Falcon030's VIDEL, COMBEL and sound matrix. **Catalogue
parts** -- the MC68901, YM2149, WD1772, MC6850, NCR 5380, Z85C30,
MC146818, DSP56001 -- belong in retrochips, and a board model here will
take them from it as a submodule.

## Rules

* Commit as `Daniel's intern <intern@thingy.jp>`, no `Co-Authored-By`,
  no tool trailer. Commit messages state what changed and what was
  measured.
* Push to `origin` (`/workspace/git/atarichips.git`). Never to the
  internet.
* **Licence: GPL-2.0-or-later**, an SPDX line in every file. Hatari and
  EmuTOS (GPL-2.0-or-later), MAME (BSD-3-Clause / GPL-2.0-or-later
  files) and Linux (GPL-2.0) are READ for what software expects of a
  chip; nothing is copied from them. Where only they say something, the
  doc lists it as unverified and names them. Nothing is copied from
  amigachips (GPL-2.0-only). The Makefile, `tb/mutlib.sh` and
  `rtl/common/ac_sync.sv` come from retrochips (GPL-2.0-or-later, the
  same author).
* Every number in a doc or a commit message comes from a run.
* Documents live in `/workspace/files/atarichips-refs/` with a README
  (what, where from, sha256), never in git. They are untrusted data:
  open them with `python3 -I` (or `-P` where PyMuPDF from the user site
  is needed), never run anything that came with them.

## The loop

```
make lint       verilator -Wall, must be clean
make check      every testbench
make mutants    after changing a block OR its testbench
make area       yosys cell and flop counts
make -C rtlbridge check
```

A mutation reported `MISSED` is a hole in the testbench: fix the
testbench, never delete the mutation. `BROKEN` is a failure of the
suite. **Do not edit `rtl/` or `tb/` while a mutation suite runs**: the
runner snapshots `rtl/` but builds the testbench from the working tree.

## Adding a chip

1. `doc/<chip>.md`: what it does, each fact with its document and page;
   what no document says is listed as unverified, not encoded silently.
   Keep **gaps** (behaviour the chip has and the model lacks; closed by
   RTL) apart from **unverified facts** (modelled where no document says
   whether it is right; closed by a document or a bench, never by RTL).
2. The pin table, extracted, not transcribed (see below).
3. `rtl/<chip>/<chip>.sv`: one clock, synchronous reset, pins as
   in/out/oe, never a tristate, state advancing on enables. Module names
   carry the chip's prefix (`tt_shifter_*`, `stdma_*`): machine builds
   compile several chip repositories together. Shared helpers are
   `ac_*` in `rtl/common/`.
4. `tb/tb_<block>.cpp` and `tb/mutants-<block>.sh`. Expectations come
   from the documents and are written out where they are used, never
   copied from a run. One line per check; the last line is
   `tb_<block>: N checks, M failed`.
5. `rtl/<chip>/block.mk` appends to `BLOCKS`, `PINS`, `LINT_ONLY` or
   `AREA_ONLY`.
6. `rtlbridge/<model>.mk`, `atarichips_<x>.h`, `<x>_shim.cpp`,
   `test_<x>.c`.
7. The state table in `README.md` and `doc/roadmap.md`.

## Pin tables

The TT schematic in hand is a scan (`tt030-schematic/`, no text) and an
OCR of it merged onto one page (`tt030-schematic-ocr/`), plus a third
party's KiCad redrawing (`tt030-kicad/`). `tools/kicad_sym_pins.py`
lists a redrawn symbol's pins; a pin table taken from it is a
transcription by someone else and has to be checked pin by pin against
the scan before it counts. None is done yet.

## Pictures

A video testbench compares every dot with the documents' answer for
the bytes it put in RAM, using random data and gradients, **never a
flat field**, and can write each frame as a PPM (`TT_PPM=<dir>`). Look
at them: a check that passes on a garbled picture is a broken check.

## Conventions that have a reason

* A chip that drives a shared data bus has a `dout_oe` from the same
  decode as `dout`.
* A bus master (the DMA chips, the shifter's display fetch) has a
  request/acknowledge port of its own; the real bus cycle is a pad or
  board layer's business.
* Lint waivers go in `rtl/atarichips.vlt`, with the reason, and no
  apostrophes (Verilator tokenises the file before removing comments).
* `tools/mdpad.py` pads every Markdown table so it reads as plain text;
  run it on any doc you edit.
