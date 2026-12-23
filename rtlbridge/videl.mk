# videl.mk - VIDEL (rtl/videl/videl.sv) as atarichips_videl.h.
# SPDX-License-Identifier: GPL-2.0-or-later
MODELS += videl
SHIMS  += videl
TESTS  += test_videl
SRC_videl := $(RTL)/videl/videl.sv
TOP_videl := videl
PAR_videl :=
