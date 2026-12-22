# The TT GLUE: decode, SCU, interrupt priority, bus error.
# SPDX-License-Identifier: GPL-2.0-or-later
BLOCKS += tt_glue
SRC_tt_glue := rtl/tt_glue/tt_glue.sv
PARAMS_tt_glue := -GBUS_TIMEOUT=32
