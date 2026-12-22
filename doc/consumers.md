# How a machine build uses atarichips

As a git submodule (`/workspace/git/atarichips.git`), compiling the
files in place. Each `rtl/<chip>/block.mk` is the authoritative file
list (`make srclist B=<block>`). Add `rtl/atarichips.vlt` to a Verilator
lint of these files.

The C models: `rtlbridge/` builds `libatarichips.a` with a header per
model (`atarichips_<x>.h`). An emulator should link one Verilator
runtime: a machine that already has a bridge library builds this RTL
into it with its own shims instead of linking both.

No consumer yet. The intended ones: a TT030 machine in QEMU, and an
FPGA TT on fpgaslop's cards next to smol68k.
