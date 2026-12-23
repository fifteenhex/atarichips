#!/usr/bin/env bash
# mutants-videl.sh - put VIDEL defects back; tb_videl must fail.
#
# The defects a model of this chip is prone to: a line one unit long or
# short, a halfline counted once, the prescale or the pixel length taken
# from the wrong table entry, the display offsets (atafb's) off by a
# prescale, HDB's bit 9 ignored, HDE taken from the first halfline, the
# vertical window off by a halfline, doubled lines not doubled or not
# repeating their data, the line offset ignored, the planes' order
# reversed, a pixel's bit taken from the wrong end of its word, true
# colour's fields shifted, the Falcon palette's guns swapped, the STE
# palette's nibble order, the colour bank ignored, the base's low byte
# not cleared, a base that is not 8-byte aligned read from its word's
# start, the underrun flag never set, the VBL or HBL not pulsing.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=videl
MUT_TB=tb/tb_videl.cpp
MUT_SRC="videl/videl.sv"
MUT_INC="videl"
D=videl/videl.sv
mut_init

mutate "a halfline one unit short" $D '
s = s.replace("wire [13:0] hh      = 14\x27(hht) + 14\x27d2;", "wire [13:0] hh      = 14\x27(hht) + 14\x27d1;")'
mutate "VGA prescale as RGB" $D '
s = s.replace(": (mon == 2\x27d2) ? 5\x27d2 : 5\x27d1;", ": 5\x27d1;")'
mutate "pixel length table" $D '
s = s.replace("(pl_sel == 2\x27d1) ? 3\x27d2 : 3\x27d1;", "(pl_sel == 2\x27d1) ? 3\x27d1 : 3\x27d2;")'
mutate "display offset without the prescale" $D '
s = s.replace("else    hdb_off = 13\x27(base_off) + 13\x27((int\x27(k128) + 18) * int\x27(plen)) + 13\x27(hp);", "else    hdb_off = 13\x27(base_off) + 13\x27((int\x27(k128) + 18) * int\x27(plen));")'
mutate "short offsets ignored" $D '
s = s.replace("wire [7:0] base_off = vco[8] ? 8\x27d64 : 8\x27d128;", "wire [7:0] base_off = 8\x27d64;")'
mutate "HDB bit 9 ignored" $D '
s = s.replace("wire [18:0] u_gs = hdb[9] ? 19\x27(hdb[8:0]) + 19\x27(hh) : 19\x27(hdb[8:0]);", "wire [18:0] u_gs = 19\x27(hdb[8:0]);")'
mutate "HDE in the first halfline" $D '
s = s.replace("wire [18:0] u_ge = 19\x27(hde) + 19\x27(hh);", "wire [18:0] u_ge = 19\x27(hde);")'
mutate "true colour end offset as the planes" $D '
s = s.replace("            hde_off = 13\x27d0;\n", "            hde_off = 13\x27(plen);\n")'
mutate "vertical window one halfline late" $D '
s = s.replace("vdisp <= (nv >= vdb && nv < vde);", "vdisp <= (nv > vdb && nv <= vde);")'
mutate "frame one halfline long" $D '
s = s.replace("vc <= (vc >= vft && (interlace || !hc_last)) ? 11\x27d0 : vc + 11\x27d1;", "vc <= (vc > vft && (interlace || !hc_last)) ? 11\x27d0 : vc + 11\x27d1;")'
mutate "frame wraps at a line end" $D '
s = s.replace("vc <= (vc >= vft && (interlace || !hc_last)) ? 11\x27d0 : vc + 11\x27d1;", "vc <= (vc >= vft) ? 11\x27d0 : vc + 11\x27d1;")'
mutate "underrun flag never cleared" $D '
s = s.replace("underrun <= 1\x27b0;     // the flag is per frame", "")'
mutate "doubled lines not doubled" $D '
s = s.replace("if (dbl && !dbl_second) dbl_second <= 1\x27b1;", "if (1\x27b0) dbl_second <= 1\x27b1;")'
mutate "no line_rep pulse" $D '
s = s.replace("if (vdisp && dbl && !dbl_second && nv >= vdb && nv < vde) line_rep <= 1\x27b1;", "")'
mutate "line offset ignored" $D '
s = s.replace("line_addr <= line_addr + 23\x27(vwrap) + 23\x27(lof);", "line_addr <= line_addr + 23\x27(vwrap);")'
mutate "planes in reverse order" $D '
s = s.replace("if (5\x27(p) < bpp) pix_idx[p] = gnew ? nxt[p][15] : cur[p][15 - int\x27(px)];", "if (5\x27(p) < bpp) pix_idx[p] = gnew ? nxt[int\x27(bpp) - 1 - p][15] : cur[int\x27(bpp) - 1 - p][15 - int\x27(px)];")'
mutate "pixel bits from the low end" $D '
s = s.replace("pix_idx[p] = gnew ? nxt[p][15] : cur[p][15 - int\x27(px)];", "pix_idx[p] = gnew ? nxt[p][0] : cur[p][int\x27(px)];")'
mutate "true colour green one bit off" $D '
s = s.replace("g <= {pix_tc[10:5], pix_tc[10:9]};", "g <= {pix_tc[11:6], pix_tc[11:10]};")'
mutate "Falcon palette red and blue swapped" $D '
s = s.replace("r <= x6(fpal[pix_idx][17:12]);", "r <= x6(fpal[pix_idx][5:0]);")'
mutate "STE nibble taken plain" $D '
s = s.replace("n = {v[2:0], v[3]};", "n = v;")'
mutate "colour bank ignored" $D '
s = s.replace("if (!st && bpp == 5\x27d4) pix_idx[7:4] = fshift[3:0];", "")'
mutate "base low byte kept" $D '
s = s.replace("7\x27h00: if (lds) begin base[23:16] <= din[7:0]; base[7:1] <= \x270; end", "7\x27h00: if (lds) begin base[23:16] <= din[7:0]; end")'
mutate "unaligned base read from the word start" $D '
s = s.replace("fetching <= 1\x27b1; fq_n <= \x270; fq_h <= \x270; fq_w <= next_la[2:1];", "fetching <= 1\x27b1; fq_n <= \x270; fq_h <= \x270; fq_w <= 2\x27d0;")'
mutate "underrun never flagged" $D '
s = s.replace("if (!nxt_ready) underrun <= 1\x27b1;", "")'
mutate "no VBL" $D '
s = s.replace("                            vbl <= 1\x27b1;\n", "")'
mutate "HBL twice a line" $D '
s = s.replace("if (hc + 18\x27d1 == p_hs) hbl <= 1\x27b1;", "if (hc + 18\x27d1 == p_hs || hc + 18\x27d1 == half) hbl <= 1\x27b1;")'
mutate "ST shift mode does not set the line width" $D '
s = s.replace("2\x27d1: begin vwrap <= 10\x27h050; vmd <= (mon == 2\x27d2) ? 4\x27h9 : 4\x27h4; end", "2\x27d1: begin vmd <= (mon == 2\x27d2) ? 4\x27h9 : 4\x27h4; end")'
mutate "2-colour mode as 4 planes" $D '
s = s.replace("else if (fshift[10]) bpp = 5\x27d1;", "else if (fshift[10]) bpp = 5\x27d4;")'
mutate "palette unused bits read back" $D '
s = s.replace(": {fpal[pidx][17:12], 2\x27b00, fpal[pidx][11:6], 2\x27b00};", ": {fpal[pidx][17:12], 2\x27b11, fpal[pidx][11:6], 2\x27b00};")'
mutate "the fetch reads an entry past the line" $D '
s = s.replace("fents <= 10\x27((11\x27(next_la[2:1]) + 11\x27(vwrap) + 11\x27d3) >> 2);", "fents <= 10\x27((11\x27(next_la[2:1]) + 11\x27(vwrap) + 11\x27d7) >> 2);")'
mutate "a group ready one word early" $D '
s = s.replace("wire         nxt_ready = nk >= gw;", "wire         nxt_ready = nk + 5\x27d1 >= gw;")'

mut_done
