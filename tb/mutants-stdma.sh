#!/usr/bin/env bash
# mutants-stdma.sh - put ST DMA defects back; tb_stdma must fail on each.
#
# The defects: a FIFO written to memory before it is full, one FIFO
# instead of two, the byte order in a word reversed, the sector count
# decremented per FIFO instead of per 512 bytes, the reset on the
# write/_read toggle missing or on any write, the error not raised (or
# cleared by reading), the DRQ and CS selects crossed, the enable bit
# ignored, the floppy's data register not addressed by DMA, and the mode
# register cleared by a system reset.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=stdma
MUT_TB=tb/tb_stdma.cpp
MUT_SRC="stdma/stdma.sv"
MUT_INC="stdma"
MUT_TOP_PARAMS="-GSTROBE=2"
D=stdma/stdma.sv
mut_init

mutate "FIFO to memory at 8 bytes" $D '
s = s.replace("wire flush = !towrite && fn[fmem] == 5\x27d16;", "wire flush = !towrite && fn[fmem] >= 5\x27d8;")'
mutate "one FIFO" $D '
s = s.replace("wire rd_room  = fn[fcur] != 5\x27d16;", "wire rd_room  = fn[fcur] != 5\x27d16 && fn[~fcur] == 5\x27d0;")'
mutate "bytes swapped in a word" $D '
s = s.replace("assign m_wdata = {fifo[fmem][{widx, 1\x27b0}], fifo[fmem][{widx, 1\x27b1}]};", "assign m_wdata = {fifo[fmem][{widx, 1\x27b1}], fifo[fmem][{widx, 1\x27b0}]};")'
mutate "sector count per FIFO" $D '
s = s.replace("if (blk == 5\x27d31)", "if (1\x27b1)")'
mutate "no reset on the toggle" $D '
s = s.replace("if (din[8] != mode[8]) begin            // toggled: reset", "if (1\x27b0) begin")'
mutate "reset on every mode write" $D '
s = s.replace("if (din[8] != mode[8]) begin            // toggled: reset", "if (1\x27b1) begin")'
mutate "no error with a zero count" $D '
s = s.replace("err_n <= 1\x27b0;                      // a request with nowhere to go", ";")'
mutate "status bits 0 and 1 swapped" $D '
s = s.replace("3\x27d3: dout = {13\x27d0, drq, scnt != 8\x27d0, err_n};", "3\x27d3: dout = {13\x27d0, drq, err_n, scnt != 8\x27d0};")'
mutate "DRQ select inverted" $D '
s = s.replace("wire drq     = mode[7] ? fdrq : hdrq;", "wire drq     = mode[7] ? hdrq : fdrq;")'
mutate "CS select inverted" $D '
s = s.replace("            fdcs = !mode[3];\n            hdcs = mode[3];", "            fdcs = mode[3];\n            hdcs = !mode[3];")'
mutate "enable bit ignored" $D '
s = s.replace("wire dma_on  = !mode[6];", "wire dma_on  = 1\x27b1;")'
mutate "DMA reads the floppy at the mode address" $D '
s = s.replace("ca   = dfdcs ? 2\x27b11 : mode[2:1];", "ca   = mode[2:1];")'
mutate "ACSI served with CS, not _ACK" $D '
s = s.replace("dhdcs <= 1\x27b0;\n                    dack <= !mode[7];", "dhdcs <= !mode[7];\n                    dack <= 1\x27b0;")'
mutate "write direction sends the FIFO backwards" $D '
s = s.replace("cdout = fifo[fcur][fpos];", "cdout = fifo[fcur][~fpos];")'
mutate "write fills past the sector count" $D '
s = s.replace("wire fill  = towrite && fn[fmem] == 5\x27d0 && scnt != 8\x27d0 && dma_on;", "wire fill  = towrite && fn[fmem] == 5\x27d0 && dma_on;")'
mutate "address steps 1 a word" $D '
s = s.replace("addr <= addr + 24\x27d2;", "addr <= addr + 24\x27d1;")'
mutate "mode cleared by system reset" $D '
s = s.replace("            scnt <= 8\x27d0; err_n <= 1\x27b1;\n            fn[0]", "            mode <= 9\x27d0;\n            scnt <= 8\x27d0; err_n <= 1\x27b1;\n            fn[0]")'

mut_done
