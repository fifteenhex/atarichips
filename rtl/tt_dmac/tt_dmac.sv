// tt_dmac.sv - one TT030 SCSI or SCC DMA channel: the bus-side chip
// DMA_C (Atari C301223-001A, U900/UA00, strapped SCSI or SCC by a pin)
// and its byte-lane chip DCU (C300581-001, U901/UA01), as one model.
//
// HRM p.9-11 and p.25-27, FSM 2.2.7.1:
//   * a 32-bit pointer and a 32-bit byte count, each written as four odd
//     bytes (+01..+0F), a data residue register (+10, +12, read only)
//     and a control register at +15: bz00 00ed -- b bus error, z byte
//     count zero (both read only, cleared by reading the register),
//     e enable, d direction (1 = out to the port);
//   * the bytes from the peripheral are assembled into double words "with
//     two independent 'assembly' double words so that when one has been
//     filled and is waiting for access to the processor bus, the second
//     can be filling. If the second assembly word fills before the bus
//     is released ... it will be written in the same bus transaction";
//   * an input that does not end on a double word boundary leaves its
//     last bytes in the residue register, the pointer's low two bits
//     "correctly incremented" so software knows how many are valid;
//   * the count reaching zero interrupts and disables the channel; a bus
//     error stops it at once and sets b; both reach an MFP-2 input.
//
// Where the documents stop, Linux's atari_scsi.c (read, not copied) says
// what software relies on: the residue's valid bytes are its FIRST
// (pointer & 3) bytes, the high-order ones, for the double word at
// pointer & ~3; and the pointer counts bytes moved into the assembly
// words, which is why it is the pointer, not the count, that says what
// reached memory. Both are modelled; doc/tt_dmac.md.
//
// THE PORTS. The peripheral side is a byte handshake: `drq` from the
// 5380 (DRQ) or the SCC (W/REQ in REQ mode); the channel answers each
// request with `dack` and a read (`prd`, input) or write (`pwr`, output)
// strobe held for STROBE clocks, data on `pdin`/`pdout`. The memory side
// is a bus master port: `m_req` with m_addr/m_we/m_wdata, one `m_ack` (or
// `m_berr`) per double word. `m_req` stays high across the two writes of
// one tenure, which is "the same bus transaction".
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module tt_dmac #(
    parameter int STROBE = 2            // clocks a DACK lasts; UNVERIFIED
) (
    input  var logic        clk,
    input  var logic        rst,

    // registers: offset 2*a[4:1] from the channel's base (FF8700/FF8C00)
    input  var logic        cs,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [4:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // the peripheral
    input  var logic        drq,
    output var logic        dack,
    output var logic        prd,
    output var logic        pwr,
    input  var logic [7:0]  pdin,
    output var logic [7:0]  pdout,

    // memory: one double word per acknowledge
    output var logic        m_req,
    output var logic        m_we,
    output var logic [31:2] m_addr,
    output var logic [31:0] m_wdata,
    input  var logic        m_ack,
    input  var logic        m_berr,
    input  var logic [31:0] m_rdata,

    output var logic        irq             // to MFP-2 (the pin is active low)
);
    logic [31:0] ptr, cnt;
    logic        en, dir, bflag, zflag;

    // the two assembly double words
    logic [31:0] asm_d [0:1];
    logic        asm_full [0:1];
    logic [31:2] asm_a [0:1];
    logic        cur;                       // the one filling (input) / emptying (output)
    logic        wsel;                      // the one going to memory next

    // the residue: the double word being filled, high bytes first
    wire [31:0] residue = asm_d[cur];

    // ---------------------------------------------------------------
    // registers

    wire wr = cs && !rw;
    wire rd = cs && rw;

    always_comb begin
        dout = 16'h0000;
        dout_oe = rd;
        case (a)
            4'd0: dout = {8'h00, ptr[31:24]};
            4'd1: dout = {8'h00, ptr[23:16]};
            4'd2: dout = {8'h00, ptr[15:8]};
            4'd3: dout = {8'h00, ptr[7:0]};
            4'd4: dout = {8'h00, cnt[31:24]};
            4'd5: dout = {8'h00, cnt[23:16]};
            4'd6: dout = {8'h00, cnt[15:8]};
            4'd7: dout = {8'h00, cnt[7:0]};
            4'd8: dout = residue[31:16];
            4'd9: dout = residue[15:0];
            4'd10: dout = {8'h00, bflag, zflag, 4'b0000, en, dir};
            default: dout_oe = 1'b0;
        endcase
    end

    // ---------------------------------------------------------------
    // the peripheral handshake

    logic drq_s1, drq_s;                    // DRQ is asynchronous
    logic [$clog2(STROBE+1)-1:0] st;        // strobe clocks left
    logic        gap;                       // one idle clock between bytes
    logic [7:0]  outb;

    wire busy_strobe = st != '0;
    wire in_ok  = en && !dir && cnt != 32'd0 && !asm_full[cur];
    wire [1:0] lane = ptr[1:0];
    // output: the byte at `lane` of the word being emptied
    wire out_ok = en && dir && cnt != 32'd0 && asm_full[cur];
    wire go = drq_s && !busy_strobe && !gap && (in_ok || out_ok);

    always_comb
        case (lane)
            2'd0: outb = asm_d[cur][31:24];
            2'd1: outb = asm_d[cur][23:16];
            2'd2: outb = asm_d[cur][15:8];
            default: outb = asm_d[cur][7:0];
        endcase

    // ---------------------------------------------------------------
    // memory

    // output: the next double word to fetch and where
    logic [31:2] fptr;                      // next fetch address
    logic [31:0] fleft;                     // bytes still to fetch
    wire need_fetch = en && dir && fleft != 32'd0 && !asm_full[wsel];
    wire need_write = asm_full[wsel] && !dir;

    assign m_req   = (need_write || need_fetch) && !bflag;
    assign m_we    = !dir;
    assign m_addr  = dir ? fptr : asm_a[wsel];
    assign m_wdata = asm_d[wsel];

    always_ff @(posedge clk) begin
        drq_s1 <= drq;
        drq_s  <= drq_s1;
        if (rst) begin
            ptr <= 32'd0; cnt <= 32'd0; en <= 1'b0; dir <= 1'b0;
            bflag <= 1'b0; zflag <= 1'b0;
            asm_full[0] <= 1'b0; asm_full[1] <= 1'b0;
            asm_d[0] <= 32'd0; asm_d[1] <= 32'd0;
            cur <= 1'b0; wsel <= 1'b0;
            st <= '0; gap <= 1'b0;
            dack <= 1'b0; prd <= 1'b0; pwr <= 1'b0; pdout <= 8'h00;
            fptr <= 30'd0; fleft <= 32'd0;
        end else begin
            // ---- register writes
            if (wr && lds) begin
                case (a)
                    4'd0: begin ptr[31:24] <= din[7:0]; fptr[31:24] <= din[7:0]; end
                    4'd1: begin ptr[23:16] <= din[7:0]; fptr[23:16] <= din[7:0]; end
                    4'd2: begin ptr[15:8]  <= din[7:0]; fptr[15:8]  <= din[7:0]; end
                    4'd3: begin ptr[7:0]   <= din[7:0]; fptr[7:2]   <= din[7:2]; end
                    4'd4: cnt[31:24] <= din[7:0];
                    4'd5: cnt[23:16] <= din[7:0];
                    4'd6: cnt[15:8]  <= din[7:0];
                    4'd7: cnt[7:0]   <= din[7:0];
                    4'd10: begin
                        dir <= din[0];
                        en  <= din[1];
                        // a new transfer starts with empty assembly words
                        if (din[1] && !en) begin
                            asm_full[0] <= 1'b0; asm_full[1] <= 1'b0;
                            cur <= 1'b0; wsel <= 1'b0;
                            fleft <= cnt + {30'd0, ptr[1:0]};
                            fptr <= ptr[31:2];
                        end
                    end
                    default: ;
                endcase
            end
            // ---- reading the control register clears b and z
            if (rd && lds && a == 4'd10) begin
                bflag <= 1'b0;
                zflag <= 1'b0;
            end

            // ---- a byte to or from the peripheral
            gap <= 1'b0;
            if (busy_strobe) begin
                st <= st - 1'b1;
                if (st == 1) begin
                    dack <= 1'b0; prd <= 1'b0; pwr <= 1'b0;
                    gap <= 1'b1;
                end
            end else if (go) begin
                st <= STROBE[$bits(st)-1:0];
                dack <= 1'b1;
                if (dir) begin
                    pwr <= 1'b1;
                    pdout <= outb;
                    if (lane == 2'd3 || cnt == 32'd1) begin
                        asm_full[cur] <= 1'b0;
                        cur <= ~cur;
                    end
                end else
                    prd <= 1'b1;
            end
            // input: the byte is taken at the end of the strobe
            if (busy_strobe && st == 1 && prd) begin
                case (lane)
                    2'd0: asm_d[cur][31:24] <= pdin;
                    2'd1: asm_d[cur][23:16] <= pdin;
                    2'd2: asm_d[cur][15:8]  <= pdin;
                    default: asm_d[cur][7:0] <= pdin;
                endcase
                ptr <= ptr + 32'd1;
                cnt <= cnt - 32'd1;
                if (lane == 2'd3) begin
                    asm_full[cur] <= 1'b1;
                    asm_a[cur] <= ptr[31:2];
                    cur <= ~cur;
                end
                if (cnt == 32'd1) begin
                    zflag <= 1'b1;
                    en <= 1'b0;
                end
            end
            // output: the byte has gone at the start of the strobe
            if (!busy_strobe && go && dir) begin
                ptr <= ptr + 32'd1;
                cnt <= cnt - 32'd1;
                if (cnt == 32'd1) begin
                    zflag <= 1'b1;
                    en <= 1'b0;
                end
            end

            // ---- memory
            if (m_req && m_berr) begin
                bflag <= 1'b1;
                en <= 1'b0;
                asm_full[0] <= 1'b0; asm_full[1] <= 1'b0;
            end else if (m_req && m_ack) begin
                if (dir) begin
                    asm_d[wsel] <= m_rdata;
                    asm_full[wsel] <= 1'b1;
                    fptr <= fptr + 30'd1;
                    fleft <= (fleft > 32'd4) ? fleft - 32'd4 : 32'd0;
                end else
                    asm_full[wsel] <= 1'b0;
                wsel <= ~wsel;
            end
        end
    end

    assign irq = bflag || zflag;

endmodule

`default_nettype wire
