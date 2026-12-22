# The ST-compatible ACSI/floppy DMA chip. SPDX-License-Identifier: GPL-2.0-or-later
BLOCKS += stdma
SRC_stdma := rtl/stdma/stdma.sv
PARAMS_stdma := -GSTROBE=2
