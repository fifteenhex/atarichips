#!/usr/bin/env bash
# mutants-tt_glue.sh - put GLUE defects back; tb_tt_glue must fail on each.
#
# The defects a TT decode and SCU model is prone to: one image of the
# ST space forgotten, a range one register short or long, the protection
# rules off by a page or ignoring the function code, the bus timer
# counting clocks or one tick out, the SCU's registers at the wrong
# offsets, the state registers latched or writable, the GPRs cleared by
# the pushbutton, levels 5 and 6 through the system mask, the board's
# source not first within its level, sync interrupts re-raised while the
# line stays high, and the VME interrupter not gated by note 3.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=tt_glue
MUT_TB=tb/tb_tt_glue.cpp
MUT_SRC="tt_glue/tt_glue.sv"
MUT_INC="tt_glue"
MUT_TOP_PARAMS="-GBUS_TIMEOUT=32"
G=tt_glue/tt_glue.sv
mut_init

# ---- decode ----
mutate "FF image not decoded" $G '
s = s.replace("wire        img   = a[31:24] == 8\x27h00 || a[31:24] == 8\x27hff;", "wire        img   = a[31:24] == 8\x27h00;")'
mutate "ROM image 16 bytes" $G '
s = s.replace("if (o < 24\x27h000008)              cs_rom = 1\x27b1;", "if (o < 24\x27h000010)              cs_rom = 1\x27b1;")'
mutate "ST RAM to DFFFFF" $G '
s = s.replace("else if (o < 24\x27ha00000)         cs_stram = 1\x27b1;", "else if (o < 24\x27he00000)         cs_stram = 1\x27b1;")'
mutate "TT RAM 16 MB" $G '
s = s.replace("a[31:24] == 8\x27h01 && a[23:22] == 2\x27b00", "a[31:24] == 8\x27h01")'
mutate "VME A16 page is A24" $G '
s = s.replace("if (a[23:16] == 8\x27hff) cs_vme16 = 1\x27b1; else cs_vme24 = 1\x27b1;", "cs_vme24 = 1\x27b1;")'
mutate "shifter window misses the TT shift mode" $G '
s = s.replace("(r >= 15\x27h0240 && r <= 15\x27h0263)", "(r >= 15\x27h0240 && r <= 15\x27h0261)")'
mutate "SCSI DMA range one byte short" $G '
s = s.replace("r <= 15\x27h0715) cs_scsidma", "r <= 15\x27h0714) cs_scsidma")'
mutate "SCC select includes 8C88" $G '
s = s.replace("r <= 15\x27h0c87) cs_scc", "r <= 15\x27h0c8f) cs_scc")'
mutate "IOCS1 and IOCS2 swapped" $G '
s = s.replace("if (r >= 15\x27h2000 && r <= 15\x27h21ff) iocs1 = 1\x27b1;", "if (r >= 15\x27h2000 && r <= 15\x27h21ff) iocs2 = 1\x27b1;")'
mutate "MFP-2 at FA40" $G '
s = s.replace("if (r >= 15\x27h7a80 && r <= 15\x27h7abf) cs_mfp2", "if (r >= 15\x27h7a40 && r <= 15\x27h7abf) cs_mfp2")'
mutate "ACIAs swapped" $G '
s = s.replace("if (r >= 15\x27h7c04 && r <= 15\x27h7c07) cs_acia_midi", "if (r >= 15\x27h7c00 && r <= 15\x27h7c03) cs_acia_midi")'
mutate "FPU at any coprocessor ID" $G '
s = s.replace("cs_fpu = a[19:16] == 4\x27b0010 && a[15:13] == 3\x27b001;", "cs_fpu = a[19:16] == 4\x27b0010;")'
mutate "CPU space decoded as memory" $G '
s = s.replace("wire low8      = img && !cpusp && o < 24\x27h000008;", "wire low8      = img && o < 24\x27h000008;")'

# ---- bus errors ----
mutate "supervisor may write the ROM image" $G '
s = s.replace("(low8 && (!rw || !svisor))", "(low8 && !svisor)")'
mutate "supervisor-only RAM ends at 0003FF" $G '
s = s.replace("wire low2k     = img && !cpusp && o < 24\x27h000800;", "wire low2k     = img && !cpusp && o < 24\x27h000400;")'
mutate "refresh write does not bus-error" $G '
s = s.replace("|| (low2k && !svisor) || refresh_w;", "|| (low2k && !svisor);")'
mutate "bus timer counts clocks" $G '
s = s.replace("else if (tick && bt != BUS_TIMEOUT", "else if (bt != BUS_TIMEOUT")'
mutate "bus timer one tick short" $G '
s = s.replace("        if (rst || !as || done || scu_ack || iack)\n            bt <= \x270;", "        if (rst || !as || done || scu_ack || iack)\n            bt <= 1;")'
mutate "bus timer not restarted by a new cycle" $G '
s = s.replace("if (rst || !as || done || scu_ack || iack)", "if (rst || done || scu_ack || iack)")'

# ---- SCU registers ----
mutate "SCU decoded on even bytes" $G '
s = s.replace("r[14:4] == 11\x27h0e0 && r[0];", "r[14:4] == 11\x27h0e0;")'
mutate "VME mask written at the system mask" $G '
s = s.replace("3\x27d6: vme_mask <= din[7:1];", "3\x27d6: sys_mask <= din[7:1];")'
mutate "system state writable" $G '
s = s.replace("3\x27d2: sys_int  <= din[0];", "3\x27d1: hs_lat <= din[2];\n                    3\x27d2: sys_int  <= din[0];")'
mutate "mask bit 0 stored" $G '
s = s.replace("3\x27d0: dout = {sys_mask, 1\x27b0};", "3\x27d0: dout = {sys_mask, sys_mask[1]};")'
mutate "GPRs cleared by the pushbutton" $G '
s = s.replace("if (por) begin gpr1 <= 8\x27h00; gpr2 <= 8\x27h00; end", "begin gpr1 <= 8\x27h00; gpr2 <= 8\x27h00; end")'
mutate "GPR 2 reads GPR 1" $G '
s = s.replace("3\x27d5: dout = gpr2;", "3\x27d5: dout = gpr1;")'

# ---- interrupts ----
mutate "MFP through the system mask" $G '
s = s.replace("wire [7:1] sys_req = sys_state & sys_mask;", "wire [7:1] sys_req = (sys_state | {1\x27b0, mfp_irq, 5\x27d0}) & sys_mask;")'
mutate "the system mask passes VME sources" $G '
s = s.replace("wire [7:1] vme_req = vme_state & vme_mask;", "wire [7:1] vme_req = vme_state & (vme_mask | sys_mask);")'
mutate "HSYNC on the level, not the edge" $G '
s = s.replace("if (hsync && !hs_d) hs_lat <= 1\x27b1;", "if (hsync) hs_lat <= 1\x27b1;")'
mutate "VSYNC at level 2" $G '
s = s.replace("sys_state[4] = vs_lat;", "sys_state[2] = hs_lat || vs_lat;")'
mutate "acknowledge does not clear HSYNC" $G '
s = s.replace("if (iack && avec && iack_lvl == 3\x27d2) hs_lat <= 1\x27b0;", "")'
mutate "priority: lowest level wins" $G '
s = s.replace("for (int l = 1; l <= 7; l++)\n            if (req[l]) ipl = 3\x27(l);", "for (int l = 7; l >= 1; l--)\n            if (req[l]) ipl = 3\x27(l);")'
mutate "VMEbus before the board at level 5" $G '
s = s.replace("else if (iack_lvl == 3\x27d5 && scc_irq && vme_mask[5])", "else if (iack_lvl == 3\x27d5 && scc_irq && vme_mask[5] && !vme_irq[5])")'
mutate "VMEbus before the system source" $G '
s = s.replace("else if (sys_req[iack_lvl])", "else if (sys_req[iack_lvl] && !vme_irq[iack_lvl])")'
mutate "IACK6 for the SCC" $G '
s = s.replace("iack6 = 1\x27b1;", "iack5 = 1\x27b1;")'
mutate "VME interrupter not gated by note 3" $G '
s = s.replace("assign vme_irq3_out = vme_int && sys_mask[3];", "assign vme_irq3_out = vme_int;")'
mutate "SYSFAIL not seen" $G '
s = s.replace("sys_state[7] = sysfail;", "")'

mut_done
