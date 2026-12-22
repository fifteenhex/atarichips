# ttdmac.mk - the TT's SCSI/SCC DMA channel (rtl/tt_dmac) as atarichips_ttdmac.h.
# SPDX-License-Identifier: GPL-2.0-or-later
MODELS += tt_dmac
SHIMS  += ttdmac
TESTS  += test_ttdmac
SRC_tt_dmac := $(RTL)/tt_dmac/tt_dmac.sv
TOP_tt_dmac := tt_dmac
PAR_tt_dmac := -GSTROBE=2
