#!/usr/bin/env bash
# mutants-combel.sh - put COMBEL defects back; tb_combel must fail.
#
# The defects: A31-A24 decoded (a 32-bit bus), the ROM's image at 0
# missing, the RAM's top wrong, the expansion window shifted, an I/O
# window one register short or answering where Hatari's table has
# nothing, the bus timer one tick out or never stopping on an
# acknowledge, $FF8006 writable, $FF8007's warm-start bit cleared by a
# plain reset or kept over a power-on, the switches in the wrong byte,
# VBL not cleared by its acknowledge, the priority order, level 5 or 6
# autovectored, the expansion not ahead of the MFP.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=combel
MUT_TB=tb/tb_combel.cpp
MUT_SRC="combel/combel.sv"
MUT_INC="combel"
D=combel/combel.sv
mut_init

mutate "a 32-bit bus" $D '
s = s.replace("wire        io    = o[23:15] == 9\x27h1ff;", "wire        io    = a[31:24] == 8\x27h00 && o[23:15] == 9\x27h1ff;")'
mutate "no ROM image at 0" $D '
s = s.replace("else if (o < 24\x27h000008)                     cs_rom = 1\x27b1;", "")'
mutate "RAM to 9FFFFF" $D '
s = s.replace("else if (o < 24\x27he00000)                     cs_ram = 1\x27b1;", "else if (o < 24\x27ha00000)                     cs_ram = 1\x27b1;")'
mutate "expansion window from F20000" $D '
s = s.replace("else if (o >= 24\x27hf10000 && o < 24\x27hfa0000)  cs_exp = 1\x27b1;", "else if (o >= 24\x27hf20000 && o < 24\x27hfa0000)  cs_exp = 1\x27b1;")'
mutate "VIDEL window short" $D '
s = s.replace("if (r >= 16\x27h8200 && r <= 16\x27h82c3)              cs_videl = 1\x27b1;", "if (r >= 16\x27h8200 && r <= 16\x27h82bf)              cs_videl = 1\x27b1;")'
mutate "sound window short" $D '
s = s.replace("if (r >= 16\x27h8900 && r <= 16\x27h8943)              cs_sdma = 1\x27b1;", "if (r >= 16\x27h8900 && r <= 16\x27h893f)              cs_sdma = 1\x27b1;")'
mutate "a second MFP answers" $D '
s = s.replace("if (r >= 16\x27hfa00 && r <= 16\x27hfa2f)              cs_mfp = 1\x27b1;", "if (r >= 16\x27hfa00 && r <= 16\x27hfabf)              cs_mfp = 1\x27b1;")'
mutate "the TT palette answers" $D '
s = s.replace("if (r >= 16\x27h9800 && r <= 16\x27h9bff)              cs_pal = 1\x27b1;", "if ((r >= 16\x27h9800 && r <= 16\x27h9bff) || (r >= 16\x27h8400 && r <= 16\x27h85ff)) cs_pal = 1\x27b1;")'
mutate "MIDI ACIA at the keyboard's" $D '
s = s.replace("if (r >= 16\x27hfc04 && r <= 16\x27hfc07)              cs_acia_midi = 1\x27b1;", "if (r >= 16\x27hfc00 && r <= 16\x27hfc07)              cs_acia_midi = 1\x27b1;")'
mutate "bus timer one tick short" $D '
s = s.replace("assign berr = as && !done && !own_ack && bt == BUS_TIMEOUT[$bits(bt)-1:0];", "assign berr = as && !done && !own_ack && bt == BUS_TIMEOUT[$bits(bt)-1:0] - 1\x27b1;")'
mutate "COMBEL's own registers time out" $D '
s = s.replace("if (rst || !as || done || own_ack || iack)", "if (rst || !as || done || iack)").replace("assign berr = as && !done && !own_ack && bt", "assign berr = as && !done && bt")'
mutate "FF8006 writable" $D '
s = s.replace("15\x27h4003: dout = {cfg, busctl};", "15\x27h4003: dout = {busctl, busctl};")'
mutate "reset clears the warm-start bit" $D '
s = s.replace("if (por) busctl[6] <= 1\x27b0;", "busctl[6] <= 1\x27b0;")'
mutate "power-on keeps the warm-start bit" $D '
s = s.replace("if (por) busctl[6] <= 1\x27b0;", "")'
mutate "switches in the low byte" $D '
s = s.replace("15\x27h4900: dout = {switches, joy_fire};", "15\x27h4900: dout = {joy_fire, switches};")'
mutate "VBL never cleared" $D '
s = s.replace("if (iack && avec && iack_lvl == 3\x27d4) vbl_lat <= 1\x27b0;", "")'
mutate "HBL above VBL" $D '
s = s.replace("wire [7:1] req = {1\x27b0, mfp_irq || exp_irq6, scc_irq, vbl_lat, eint3, hbl_lat, eint1};", "wire [7:1] req = {1\x27b0, mfp_irq || exp_irq6, scc_irq, hbl_lat, eint3, vbl_lat, eint1};")'
mutate "EINT1 and EINT3 swapped" $D '
s = s.replace("vbl_lat, eint3, hbl_lat, eint1};", "vbl_lat, eint1, hbl_lat, eint3};")'
mutate "level 6 autovectored" $D '
s = s.replace("3\x27d6: if (exp_irq6) iack6_exp = 1\x27b1; else iack6 = 1\x27b1;", "3\x27d6: avec = 1\x27b1;")'
mutate "MFP ahead of the expansion" $D '
s = s.replace("3\x27d6: if (exp_irq6) iack6_exp = 1\x27b1; else iack6 = 1\x27b1;", "3\x27d6: if (mfp_irq) iack6 = 1\x27b1; else iack6_exp = 1\x27b1;")'
mutate "level 5 autovectored" $D '
s = s.replace("3\x27d5: iack5 = 1\x27b1;", "3\x27d5: avec = 1\x27b1;")'
mutate "the joysticks not read" $D '
s = s.replace("15\x27h4901: dout = joy_in;", "15\x27h4901: dout = joy_out;")'
mutate "busctl reset leaves CPUCLK 16 MHz" $D '
s = s.replace("busctl[5:0] <= 6\x27h00; busctl[7] <= 1\x27b0;", "busctl[5:0] <= 6\x27h01; busctl[7] <= 1\x27b0;")'

mut_done
