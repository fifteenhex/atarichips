# falconsnd.mk - the Falcon030's sound chip (rtl/falcon_sdma/falcon_sdma.sv)
# as atarichips_falconsnd.h. SPDX-License-Identifier: GPL-2.0-or-later
MODELS += falcon_sdma
SHIMS  += falconsnd
TESTS  += test_falconsnd
SRC_falcon_sdma := $(RTL)/falcon_sdma/falcon_sdma.sv
TOP_falcon_sdma := falcon_sdma
PAR_falcon_sdma :=
