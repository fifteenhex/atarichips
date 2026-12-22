#!/usr/bin/env bash
# mutants-tt_video.sh - put TTVIDEO and video-counter defects back;
# tb_tt_video must fail on each.
#
# The defects a model of this shifter is prone to: the ST palette's bit
# order taken as the TT's, the palette bank forgotten on one path, the
# planes in the wrong order or the pixels in the wrong bit order, the
# 1- and 2-plane word sequences mixed up, the 8-plane group's two loads
# swapped, double-width pixels or doubled lines missing, the wrong load
# count for a line, duochrome inverted by the wrong bit or with its two
# colours swapped, hyper mono from the wrong byte, smear that does not
# hold, the border from the wrong entry, crossed byte lanes, the ST and
# TT shift mode registers not kept in step, and the video counter
# misaligned, stepping wrongly or reloading at the wrong time.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=tt_video
MUT_TB=tb/tb_tt_video.cpp
MUT_SRC="tt_shifter/tt_shifter.sv tt_mcu/tt_mcu_video.sv tt_board/tt_video.sv"
MUT_INC="tt_shifter tt_mcu tt_board"
S=tt_shifter/tt_shifter.sv
M=tt_mcu/tt_mcu_video.sv
mut_init

# ---- palettes ----
mutate "ST palette written in TT bit order" $S '
s = s.replace("st2tt = {s[10:8], s[11], s[6:4], s[7], s[2:0], s[3]};", "st2tt = s;")'
mutate "ST palette read in TT bit order" $S '
s = s.replace("tt2st = {t[8], t[11:9], t[4], t[7:5], t[0], t[3:1]};", "tt2st = t;")'
mutate "ST palette register ignores the bank" $S '
s = s.replace("wire [7:0]  stidx    = {bank, woff[3:0]};", "wire [7:0]  stidx    = {4\x27h0, woff[3:0]};")'
mutate "display ignores the bank" $S '
s = s.replace("default: ci = {bank, sidx[3:0]};", "default: ci = {4\x27h0, sidx[3:0]};")'
mutate "byte lanes crossed on TT palette writes" $S '
s = s.replace("if (uds) pal[ttidx][11:8] <= din[11:8];", "if (lds) pal[ttidx][11:8] <= din[11:8];")'
mutate "TT palette reads its unused nibble" $S '
s = s.replace("if (sel_tt)       dout = {4\x27h0, pal[ttidx]};", "if (sel_tt)       dout = {4\x27hf, pal[ttidx]};")'

# ---- shift modes ----
mutate "ST shift mode write does not reach the TT mode" $S '
s = s.replace("""            if (sel_stm && uds)
                mode <= {1\x27b0, din[9:8]};""", "")'
mutate "TT shift mode bank from the wrong lane" $S '
s = s.replace("""                if (lds)
                    bank <= din[3:0];""", """                if (uds)
                    bank <= din[3:0];""")'
mutate "hyper mono bit taken from bit 13" $S '
s = s.replace("hyper <= din[12];", "hyper <= din[13];")'

# ---- the bit planes ----
mutate "planes in reverse order" $S '
s = s.replace("idx[p] = gw[p][4\x27d15 - px];", "idx[p] = gw[7 - p][4\x27d15 - px];")'
mutate "leftmost pixel in bit 0" $S '
s = s.replace("idx[p] = gw[p][4\x27d15 - px];", "idx[p] = gw[p][px];")'
mutate "2 planes: the second pair first" $S '
s = s.replace("gw[0] = wsel[0] ? e0[31:16] : e0[63:48];", "gw[0] = wsel[0] ? e0[63:48] : e0[31:16];")'
mutate "1 plane: words two and three swapped" $S '
s = s.replace("""                            2\x27d1: gw[0] = e0[47:32];
                            2\x27d2: gw[0] = e0[31:16];""", """                            2\x27d1: gw[0] = e0[31:16];
                            2\x27d2: gw[0] = e0[47:32];""")'
mutate "8 planes: the two loads swapped" $S '
s = s.replace("gw[0] = e0[63:48]; gw[1] = e0[47:32]; gw[2] = e0[31:16]; gw[3] = e0[15:0];\n                        gw[4] = e1[63:48]", "gw[0] = e1[63:48]; gw[1] = e1[47:32]; gw[2] = e1[31:16]; gw[3] = e1[15:0];\n                        gw[4] = e0[63:48]")'
mutate "TT low pixels one dot wide" $S '
s = s.replace("3\x27d7: begin planes = 4\x27d8; dbl = 1\x27b1;", "3\x27d7: begin planes = 4\x27d8; dbl = 1\x27b0;")'
mutate "ST medium lines not doubled" $S '
s = s.replace("3\x27d1: begin planes = 4\x27d2; rep = 1\x27b1;", "3\x27d1: begin planes = 4\x27d2; rep = 1\x27b0;")'
mutate "TT medium reads one load short a line" $S '
s = s.replace("3\x27d4: begin planes = 4\x27d4; lpl = 6\x27d40;", "3\x27d4: begin planes = 4\x27d4; lpl = 6\x27d39;")'
mutate "ST high reads 20 loads a line" $S '
s = s.replace("3\x27d2: begin planes = 4\x27d1; lpl = 6\x27d10;", "3\x27d2: begin planes = 4\x27d1; lpl = 6\x27d20;")'

# ---- special modes ----
mutate "duochrome inverted by bit 0 of entry 0" $S '
s = s.replace("assign inv = pal[0][1];", "assign inv = pal[0][0];")'
mutate "duochrome colours swapped" $S '
s = s.replace("3\x27d2: ci = {7\x27b1111111, idx[0] ^ inv};", "3\x27d2: ci = {7\x27b1111111, !(idx[0] ^ inv)};")'
mutate "hyper mono grey from the high byte" $S '
s = s.replace("r <= ent[7:0]; g <= ent[7:0]; b <= ent[7:0];", "r <= {ent[11:8], ent[11:8]}; g <= ent[7:0]; b <= ent[7:0];")'
mutate "smear holds nothing" $S '
s = s.replace("if (sidx != 8\x27d0) held <= sidx;", "")'
mutate "smear applied with the bit clear" $S '
s = s.replace("if (smear && idx == 8\x27d0)", "if (idx == 8\x27d0)")'
mutate "TT high polarity inverted" $S '
s = s.replace("r <= (hact && vact && mono_px) ? 8\x27h00 : 8\x27hff;", "r <= (hact && vact && mono_px) ? 8\x27hff : 8\x27h00;")'
mutate "border from entry 0 whatever the bank" $S '
s = s.replace("default: ci = {bank, 4\x27h0};", "default: ci = 8\x27h00;")'
mutate "DE in the border" $S '
s = s.replace("de    <= hact && vact && live;", "de    <= hvis && vact && live;")'
mutate "colour drawn in the blanking" $S '
s = s.replace("""                end else begin
                    r <= 8\x27h00; g <= 8\x27h00; b <= 8\x27h00;
                end""", "                end")'

# ---- timing ----
mutate "TT high on the 480-line timing" $S '
s = s.replace("3\x27d6:             cls_of = 2\x27d2;", "3\x27d6:             cls_of = 2\x27d1;")'
mutate "VSYNC three lines in every class" $S '
s = s.replace("VS_END = 11\x27d2; VB_END = 11\x27d33;", "VS_END = 11\x27d3; VB_END = 11\x27d33;")'
mutate "hires asked for in every mode" $S '
s = s.replace("assign hires = cls == 2\x27d2;", "assign hires = 1\x27b1;")'
mutate "underrun never cleared" $S '
s = s.replace("                        underrun <= 1\x27b0;\n", "")'

# ---- the video counter ----
mutate "base low not 8-byte aligned" $M '
s = s.replace("9\x27h106: base_l <= din[7:3];", "9\x27h106: base_l <= {din[6:3], 1\x27b1};")'
mutate "counter steps 4 bytes a load" $M '
s = s.replace("cnt <= cnt + 21\x27d1;", "cnt <= cnt + {1\x27b0, cnt[23:4]} - cnt[23:4] + 21\x27d0 + (cnt[3] ? 21\x27d1 : 21\x27d0);")'
mutate "line repeat does not go back" $M '
s = s.replace("            else if (vrepeat)\n                cnt <= lstart;\n", "")'
mutate "base copied into the counter at once" $M '
s = s.replace("if (vframe)\n                cnt <= {base_h, base_m, base_l};", "if (1\x27b1)\n                cnt <= {base_h, base_m, base_l};")'
mutate "Base Mid write keeps Base Low" $M '
s = s.replace("9\x27h101: begin base_m <= din[7:0]; base_l <= 5\x27h00; end", "9\x27h101: base_m <= din[7:0];")'
mutate "sync mode bit 1 stored" $M '
s = s.replace("9\x27h105: dout = {7\x27b0, sync_ext, 8\x27h00};", "9\x27h105: dout = {6\x27b0, sync_ext, sync_ext, 8\x27h00};")'

mut_done
