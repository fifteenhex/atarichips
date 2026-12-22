# TTVIDEO, the TT030 video shifter, tested with the MCU's video counter
# as the board wires them (rtl/tt_board/tt_video.sv).
# SPDX-License-Identifier: GPL-2.0-or-later
BLOCKS    += tt_video
LINT_ONLY += tt_shifter tt_mcu_video
SRC_tt_shifter   := rtl/tt_shifter/tt_shifter.sv
SRC_tt_mcu_video := rtl/tt_mcu/tt_mcu_video.sv
SRC_tt_video     := $(SRC_tt_shifter) $(SRC_tt_mcu_video) rtl/tt_board/tt_video.sv
