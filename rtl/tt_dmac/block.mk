# The TT's SCSI/SCC DMA channel (DMA_C + DCU). SPDX-License-Identifier: GPL-2.0-or-later
BLOCKS += tt_dmac
SRC_tt_dmac := rtl/tt_dmac/tt_dmac.sv
PARAMS_tt_dmac := -GSTROBE=2
