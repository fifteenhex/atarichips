#!/usr/bin/env bash
# mutants-falcon_sdma.sh - put sound-subsystem defects back; tb_falcon_sdma
# must fail.
#
# The defects a model of this chip is prone to: the prescaler off by one,
# the 25 and 32 MHz clocks swapped, the STE rates' divider wrong, channels
# swapped in a frame, 8-bit samples in the low byte, mono not doubled, the
# monitor track ignored, the track count ignored, an unaligned start read
# from the longword's top, a one-shot frame that repeats or a repeating
# one that stops, the enable bit not cleared at the end, the interrupt
# lines' polarity or their source bits swapped, the matrix's DAC or record
# selection decoding the wrong field, the adder's bits swapped, gain and
# attenuation tables or channels swapped, no saturation, the overflow
# flags not set, the record FIFO's byte order, record not stopping at its
# end, the select bit ignored, the start's low bit kept, the microwire
# stand-in not restoring, the GPIO reading the latch where an input is.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=falcon_sdma
MUT_TB=tb/tb_falcon_sdma.cpp
MUT_SRC="falcon_sdma/falcon_sdma.sv"
MUT_INC="falcon_sdma"
D=falcon_sdma/falcon_sdma.sv
mut_init

mutate "prescaler one short" $D '
s = s.replace("if (c25 >= presc) begin", "if (c25 + 4\x27d1 >= presc) begin")'
mutate "25 and 32 MHz swapped" $D '
s = s.replace("return (csel == 2\x27d0) ? a25 : (csel == 2\x27d2) ? a32 : 1\x27b0;", "return (csel == 2\x27d0) ? a32 : (csel == 2\x27d2) ? a25 : 1\x27b0;")'
mutate "STE rates: divider inverted" $D '
s = s.replace("(3\x27b111 >> ste_rate)", "(3\x27b111 << ste_rate)")'
mutate "external clock ticks" $D '
s = s.replace("(csel == 2\x27d2) ? a32 : 1\x27b0;", "(csel == 2\x27d2) ? a32 : a25;")'
mutate "no mute at prescale 12" $D '
s = s.replace("wire        mute = presc >= 4\x27d12;", "wire        mute = presc >= 4\x27d13;")'
mutate "left and right swapped" $D '
s = s.replace("ml = s_slot(dac_src, {montrack, 1\x27b0}", "ml = s_slot(dac_src, {montrack, 1\x27b1}")'
mutate "8-bit samples in the low byte" $D '
s = s.replace("(m16 ? {pf[5\x27(pf_h + o)], pf[5\x27(pf_h + o + 5\x27d1)]} : {pf[5\x27(pf_h + o)], 8\x27h00})", "(m16 ? {pf[5\x27(pf_h + o)], pf[5\x27(pf_h + o + 5\x27d1)]} : {8\x27h00, pf[5\x27(pf_h + o)]})")'
mutate "mono not doubled" $D '
s = s.replace("pslot[t] <= (t < 2) ? (m16", "pslot[t] <= (t < 1) ? (m16")'
mutate "monitor track ignored" $D '
s = s.replace("ml = s_slot(dac_src, {montrack, 1\x27b0}, pslot_v, adc_l, adc_r);\n            mr = s_slot(dac_src, {montrack, 1\x27b1}", "ml = s_slot(dac_src, 3\x27d0, pslot_v, adc_l, adc_r);\n            mr = s_slot(dac_src, 3\x27d1")'
mutate "track count ignored" $D '
s = s.replace(": (5\x27({3\x27d0, ptracks} + 5\x27d1) << (m16 ? 2 : 1));", ": (5\x27d1 << (m16 ? 2 : 1));")'
mutate "unaligned start not skipped" $D '
s = s.replace("pptr <= {pstart, 1\x27b0}; pskip <= {pstart[1], 1\x27b0};\n                                pf_n", "pptr <= {pstart, 1\x27b0}; pskip <= 2\x27d0;\n                                pf_n")'
mutate "one-shot repeats" $D '
s = s.replace("play_run <= 1\x27b1; p_lrep <= din[1];", "play_run <= 1\x27b1; p_lrep <= 1\x27b1;")'
mutate "repeat ignored" $D '
s = s.replace("play_run <= 1\x27b1; p_lrep <= din[1];", "play_run <= 1\x27b1; p_lrep <= 1\x27b0;")'
mutate "enable bit kept at the end" $D '
s = s.replace("play_run <= 1\x27b0; pe <= 1\x27b0;", "play_run <= 1\x27b0;")'
mutate "SNDINT polarity" $D '
s = s.replace("sndint   <= !((ie[0] && p_act) || (ie[1] && r_act));", "sndint   <= ((ie[0] && p_act) || (ie[1] && r_act));")'
mutate "I7 and timer A sources swapped" $D '
s = s.replace("sndint   <= !((ie[0] && p_act) || (ie[1] && r_act));\n            soundint <= !((ie[2] && p_act) || (ie[3] && r_act));", "sndint   <= !((ie[2] && p_act) || (ie[3] && r_act));\n            soundint <= !((ie[0] && p_act) || (ie[1] && r_act));")'
mutate "no idle pulse at a repeat" $D '
s = s.replace("p_idle <= 4\x27d15;", "p_idle <= 4\x27d0;")'
mutate "the DAC source from the wrong field" $D '
s = s.replace("wire [1:0] dac_src = dstctl[14:13];", "wire [1:0] dac_src = dstctl[10:9];")'
mutate "the record source from the wrong field" $D '
s = s.replace("wire [1:0] rec_src = dstctl[2:1];", "wire [1:0] rec_src = dstctl[6:5];")'
mutate "ADDERIN bits swapped" $D '
s = s.replace("sl = (adderin[0] ? 17\x27(adc_l) : 17\x27sd0) + (adderin[1] ? 17\x27(ml) : 17\x27sd0);", "sl = (adderin[1] ? 17\x27(adc_l) : 17\x27sd0) + (adderin[0] ? 17\x27(ml) : 17\x27sd0);")'
mutate "gain channels swapped" $D '
s = s.replace("gain_q12(gain[7:4])", "gain_q12(gain[3:0])")'
mutate "gain table one step out" $D '
s = s.replace("4\x27d3:  gain_q12 = 16\x27d6876;  4\x27d4:  gain_q12 = 16\x27d8173;", "4\x27d3:  gain_q12 = 16\x27d6876;  4\x27d4:  gain_q12 = 16\x27d9713;")'
mutate "attenuation from the gain table" $D '
s = s.replace("dac_l <= scale(sat16(34\x27(sl)), att_q12(atten[11:8]));", "dac_l <= scale(sat16(34\x27(sl)), gain_q12(atten[11:8]));")'
mutate "attenuation channel field" $D '
s = s.replace("att_q12(atten[7:4])", "att_q12(atten[3:0])")'
mutate "no saturation" $D '
s = s.replace("if (v > 34\x27sd32767) sat16 = 16\x27sd32767;", "if (1\x27b0) sat16 = 16\x27sd32767;")'
mutate "overflow flag not set" $D '
s = s.replace("if (dac_clip_l) codec_st[5] <= 1\x27b1;", "")'
mutate "ADC input bits swapped" $D '
s = s.replace("adc_l <= scale(adcin[1] ? psg_l : mic_l", "adc_l <= scale(adcin[0] ? psg_l : mic_l")'
mutate "record bytes swapped" $D '
s = s.replace("assign r_wdata = {rf[rf_h], rf[5\x27(rf_h + 5\x27d1)]};", "assign r_wdata = {rf[5\x27(rf_h + 5\x27d1)], rf[rf_h]};")'
mutate "record runs past its end" $D '
s = s.replace("rend_hit <= 1\x27b1; rec_run <= 1\x27b0; re <= 1\x27b0;", "rptr <= {rstart, 1\x27b0};")'
mutate "select bit ignored on writes" $D '
s = s.replace("6\x27h01: if (lds) begin if (sel) rstart[23:16]", "6\x27h01: if (lds) begin if (1\x27b0) rstart[23:16]")'
mutate "start low bit kept" $D '
s = s.replace("6\x27h03: dout = {8\x27h00, sel ? {rstart[7:1], 1\x27b0} : {pstart[7:1], 1\x27b0}};", "6\x27h03: dout = {8\x27h00, sel ? {rstart[7:1], 1\x27b1} : {pstart[7:1], 1\x27b1}};")'
mutate "microwire mask not restored" $D '
s = s.replace("if (mw_t == 1) mw_mask <= ~mw_mask;", "")'
mutate "GPIO input reads the latch" $D '
s = s.replace("(gp_dir & gp_dat) | (~gp_dir & gpio_in)", "gp_dat")'
mutate "record writes ahead of its data" $D '
s = s.replace("if (rec_run && !rwr && !rend_hit && rf_n >= 6\x27d2", "if (rec_run && !rwr && !rend_hit && rf_n >= 6\x27d1")'
mutate "a frame the FIFO did not have goes to the receivers" $D '
s = s.replace("tp_d <= tp_take;", "tp_d <= st_play && play_run;")'
mutate "fetch past the frame end" $D '
s = s.replace("last = ({p_lend, 1\x27b0} - {pptr[23:2], 2\x27b00} >= 24\x27d4) ? 3\x27d4", "last = 1\x27b1 ? 3\x27d4")'

mut_done
