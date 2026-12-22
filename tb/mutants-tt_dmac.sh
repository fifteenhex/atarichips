#!/usr/bin/env bash
# mutants-tt_dmac.sh - put SCSI/SCC DMA defects back; tb_tt_dmac must fail.
#
# The defects a model of this channel is prone to: the byte lanes
# reversed in an assembly double word, one assembly word instead of two,
# the second word not written in the same tenure, the pointer counting
# double words instead of bytes, the residue's bytes from the wrong end,
# terminal count not disabling or not interrupting, the flags not
# cleared by reading, a bus error that does not stop the channel, output
# from the wrong lane or reading memory past the count, and DRQ honoured
# while disabled.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -uo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
. tb/mutlib.sh

MUT_TOP=tt_dmac
MUT_TB=tb/tb_tt_dmac.cpp
MUT_SRC="tt_dmac/tt_dmac.sv"
MUT_INC="tt_dmac"
MUT_TOP_PARAMS="-GSTROBE=2"
D=tt_dmac/tt_dmac.sv
mut_init

mutate "input lanes reversed" $D '
s = s.replace("2\x27d0: asm_d[cur][31:24] <= pdin;", "2\x27d3: asm_d[cur][31:24] <= pdin;").replace("default: asm_d[cur][7:0] <= pdin;", "2\x27d0: asm_d[cur][7:0] <= pdin;")'
mutate "one assembly word only" $D '
s = s.replace("wire in_ok  = en && !dir && cnt != 32\x27d0 && !asm_full[cur];", "wire in_ok  = en && !dir && cnt != 32\x27d0 && !asm_full[0] && !asm_full[1];")'
mutate "bus released between the two words" $D '
s = s.replace("assign m_req   = (need_write || need_fetch) && !bflag;", "assign m_req   = (need_write || need_fetch) && !bflag && !m_ack_d;\n    logic m_ack_d;\n    always_ff @(posedge clk) m_ack_d <= m_ack;")'
mutate "pointer counts double words" $D '
s = s.replace("""                ptr <= ptr + 32\x27d1;
                cnt <= cnt - 32\x27d1;
                if (lane == 2\x27d3) begin""", """                if (lane == 2\x27d3) ptr <= ptr + 32\x27d1;
                cnt <= cnt - 32\x27d1;
                if (lane == 2\x27d3) begin""")'
mutate "residue from the other assembly word" $D '
s = s.replace("wire [31:0] residue = asm_d[cur];", "wire [31:0] residue = asm_d[~cur];")'
mutate "residue halves swapped" $D '
s = s.replace("4\x27d8: dout = residue[31:16];", "4\x27d8: dout = residue[15:0];")'
mutate "terminal count does not disable" $D '
s = s.replace("""                if (cnt == 32\x27d1) begin
                    zflag <= 1\x27b1;
                    en <= 1\x27b0;
                end
            end
            // output""", """                if (cnt == 32\x27d1) begin
                    zflag <= 1\x27b1;
                end
            end
            // output""")'
mutate "no interrupt on terminal count" $D '
s = s.replace("assign irq = bflag || zflag;", "assign irq = bflag;")'
mutate "reading the control register keeps z" $D '
s = s.replace("                bflag <= 1\x27b0;\n                zflag <= 1\x27b0;", "                bflag <= 1\x27b0;")'
mutate "control bits swapped" $D '
s = s.replace("4\x27d10: dout = {8\x27h00, bflag, zflag, 4\x27b0000, en, dir};", "4\x27d10: dout = {8\x27h00, zflag, bflag, 4\x27b0000, en, dir};")'
mutate "bus error does not stop the channel" $D '
s = s.replace("""                bflag <= 1\x27b1;
                en <= 1\x27b0;""", """                bflag <= 1\x27b1;""")'
mutate "bus error not flagged" $D '
s = s.replace("""                bflag <= 1\x27b1;
                en <= 1\x27b0;""", """                en <= 1\x27b0;""")'
mutate "output from lane 0 always" $D '
s = s.replace("            2\x27d1: outb = asm_d[cur][23:16];", "            2\x27d1: outb = asm_d[cur][31:24];")'
mutate "output fetch ignores the start offset" $D '
s = s.replace("fleft <= cnt + {30\x27d0, ptr[1:0]};", "fleft <= cnt;")'
mutate "DRQ honoured while disabled" $D '
s = s.replace("wire in_ok  = en && !dir", "wire in_ok  = !dir")'
mutate "enable writes direction too" $D '
s = s.replace("                        dir <= din[0];\n", "                        dir <= din[1];\n")'
mutate "assembly not emptied at a new start" $D '
s = s.replace("""                        if (din[1] && !en) begin
                            asm_full[0] <= 1\x27b0; asm_full[1] <= 1\x27b0;""", """                        if (din[1] && !en) begin""")'

mut_done
