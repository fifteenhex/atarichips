# ttvideo.mk - TTVIDEO with the MCU's video counter (rtl/tt_board/tt_video.sv)
# as atarichips_ttvideo.h. SPDX-License-Identifier: GPL-2.0-or-later
MODELS += tt_video
SHIMS  += ttvideo
TESTS  += test_ttvideo
SRC_tt_video := $(RTL)/tt_shifter/tt_shifter.sv $(RTL)/tt_mcu/tt_mcu_video.sv $(RTL)/tt_board/tt_video.sv
TOP_tt_video := tt_video
PAR_tt_video :=
