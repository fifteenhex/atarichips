// stdma.sv - the Atari ST-compatible ACSI/floppy DMA chip, as the TT030
// carries it (C398739-001A, U408; the ST's DMA chip, 40 pins).
//
// Sources (doc/stdma.md):
//   EHS   Engineering Hardware Specification of the Atari ST, 7 Jan 1986,
//         2.3 "Direct Memory Access", 5.6 "Disk Drive Interface", 9 "I/O Map"
//   GUIDE Atari ACSI/DMA Integration Guide, 28 Jun 1991, pp.11-18
//   CWIK  Jorge Cwik, "ST DMA chip FIFO buffers" (2025), from the die
//   HRM   TT030 Hardware Reference Manual p.11, p.25 (the TT's registers)
//
// Registers at FF8604 (data / sector count), FF8606 (status read, mode
// write) and FF8609/0B/0D (address counter high/mid/low):
//
//   mode (write only, not reset by system reset -- GUIDE p.11)
//     8  write/_read: 1 = memory to the device. CHANGING it resets the
//        controller: both FIFOs flushed, sector count cleared (GUIDE p.17)
//     7  DRQ from the floppy controller (1) or the ACSI port (0)
//     6  disable/_enable DMA (EHS p.9 I/O map; GUIDE calls it reserved)
//     4  FF8604 is the sector count register
//     3  CS to the ACSI port (1) or the floppy controller (0)
//     2,1  the controller's register address (CA2, CA1)
//   status (read only): 0 _error, 1 _sector count zero, 2 DRQ
//   sector count: write only, 8 bits implemented (GUIDE p.11)
//
// DMA moves 16 bytes at a time: "two 16 byte FIFO buffers" (GUIDE p.11,
// CWIK); on a read from the device "this FIFO is only written to the
// memory ... when it is completely filled" (GUIDE p.18); the sector
// count is in 512-byte blocks. A DRQ is answered with _ACK (ACSI) or a
// read/write of the floppy controller's data register; _ACK lasts 250 ns
// (GUIDE p.13).
//
// THE PORTS. Controller side: `fdcs`/`hdcs` chip selects, `ca` (CA2,
// CA1), `crw` (1 = read), `cdout`/`cdin`, and `hack` (the ACSI _ACK,
// active high here); requests `fdrq`/`hdrq`. Memory: a 16-bit master
// port, one word per `m_ack`, eight words per FIFO.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module stdma #(
    parameter int STROBE = 2            // clocks a DMA byte access lasts (250 ns on the ST)
) (
    input  var logic        clk,
    input  var logic        rst,        // system reset (the mode register keeps its value)

    // registers: FF8600 + 2*a[3:1]
    input  var logic        cs,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [3:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // the controllers
    output var logic        fdcs,
    output var logic        hdcs,
    output var logic        hack,
    output var logic [1:0]  ca,
    output var logic        crw,
    output var logic [7:0]  cdout,
    input  var logic [7:0]  cdin,
    input  var logic        fdrq,
    input  var logic        hdrq,

    // memory, 16 bits a word
    output var logic        m_req,
    output var logic        m_we,
    output var logic [23:1] m_addr,
    output var logic [15:0] m_wdata,
    input  var logic        m_ack,
    input  var logic [15:0] m_rdata
);
    logic [8:0]  mode;
    logic [7:0]  scnt;
    logic        err_n;
    logic [23:0] addr;

    // two FIFOs of 16 bytes
    logic [7:0]  fifo [0:1][0:15];
    logic [4:0]  fn [0:1];                  // bytes held
    logic        fcur;                      // the one filling (read) or emptying (write)
    logic        fmem;                      // the one going to or from memory next
    logic [3:0]  fpos;                      // byte position being emptied (write)
    logic [2:0]  widx;                      // word of the 8 being moved
    logic [4:0]  blk;                       // FIFO loads within the current 512-byte sector

    wire towrite = mode[8];                 // memory -> device
    wire drq     = mode[7] ? fdrq : hdrq;
    wire dma_on  = !mode[6];

    // ---------------------------------------------------------------
    // registers

    wire acc_data = cs && a == 3'd2;
    wire acc_ctl  = cs && a == 3'd3;
    wire wr = cs && !rw;

    // a CPU access to a controller register through FF8604
    wire cpu_ctrl = acc_data && !mode[4];

    always_comb begin
        dout = 16'h0000;
        dout_oe = cs && rw;
        case (a)
            3'd2: dout = mode[4] ? 16'h0000 : {8'h00, cdin};
            3'd3: dout = {13'd0, drq, scnt != 8'd0, err_n};
            3'd4: dout = {8'h00, addr[23:16]};
            3'd5: dout = {8'h00, addr[15:8]};
            3'd6: dout = {8'h00, addr[7:0]};
            default: dout_oe = 1'b0;
        endcase
    end

    // ---------------------------------------------------------------
    // the byte handshake

    logic [$clog2(STROBE+1)-1:0] st;
    logic gap, stin;                        // stin: the strobe is a read from the device
    wire  busy = st != '0;

    wire rd_room  = fn[fcur] != 5'd16;
    wire wr_byte  = fn[fcur] == 5'd16;      // a full FIFO to send from
    wire take = towrite ? wr_byte : rd_room;

    // DMA strobes, or the CPU's access through FF8604
    logic dfdcs, dhdcs, dack;
    always_comb begin
        fdcs = 1'b0; hdcs = 1'b0; hack = 1'b0; ca = mode[2:1]; crw = 1'b1; cdout = din[7:0];
        if (cpu_ctrl) begin
            fdcs = !mode[3];
            hdcs = mode[3];
            crw  = rw;
        end else if (busy) begin
            fdcs = dfdcs; hdcs = dhdcs; hack = dack;
            ca   = dfdcs ? 2'b11 : mode[2:1];        // the FDC's data register
            crw  = stin;
            cdout = fifo[fcur][fpos];
        end
    end

    // ---------------------------------------------------------------
    // memory

    wire flush = !towrite && fn[fmem] == 5'd16;
    wire fill  = towrite && fn[fmem] == 5'd0 && scnt != 8'd0 && dma_on;
    assign m_req   = flush || fill;
    assign m_we    = !towrite;
    assign m_addr  = addr[23:1];
    assign m_wdata = {fifo[fmem][{widx, 1'b0}], fifo[fmem][{widx, 1'b1}]};

    always_ff @(posedge clk) begin
        if (rst) begin
            scnt <= 8'd0; err_n <= 1'b1;
            fn[0] <= 5'd0; fn[1] <= 5'd0; fcur <= 1'b0; fmem <= 1'b0;
            fpos <= 4'd0; widx <= 3'd0; blk <= 5'd0;
            st <= '0; gap <= 1'b0; stin <= 1'b0;
            dfdcs <= 1'b0; dhdcs <= 1'b0; dack <= 1'b0;
        end else begin
            // ---- registers
            if (wr && acc_ctl && uds && lds) begin
                mode <= din[8:0];
                if (din[8] != mode[8]) begin            // toggled: reset
                    fn[0] <= 5'd0; fn[1] <= 5'd0; fcur <= 1'b0; fmem <= 1'b0;
                    fpos <= 4'd0; widx <= 3'd0; blk <= 5'd0;
                    scnt <= 8'd0; err_n <= 1'b1;
                end
            end
            if (wr && acc_data && mode[4] && lds)
                scnt <= din[7:0];
            if (wr && lds) begin
                case (a)
                    3'd4: addr[23:16] <= din[7:0];
                    3'd5: addr[15:8]  <= din[7:0];
                    3'd6: addr[7:0]   <= din[7:0];
                    default: ;
                endcase
            end

            // ---- a byte
            gap <= 1'b0;
            if (busy) begin
                st <= st - 1'b1;
                if (st == 1) begin
                    dfdcs <= 1'b0; dhdcs <= 1'b0; dack <= 1'b0;
                    gap <= 1'b1;
                    if (stin) begin
                        fifo[fcur][fn[fcur][3:0]] <= cdin;
                        fn[fcur] <= fn[fcur] + 5'd1;
                        if (fn[fcur] == 5'd15) fcur <= ~fcur;
                    end else begin
                        fpos <= fpos + 4'd1;
                        if (fpos == 4'd15) begin
                            fn[fcur] <= 5'd0;
                            fcur <= ~fcur;
                        end
                    end
                end
            end else if (dma_on && drq && !gap && !cpu_ctrl) begin
                if (!towrite && scnt == 8'd0)
                    err_n <= 1'b0;                      // a request with nowhere to go
                else if (take) begin
                    st <= STROBE[$bits(st)-1:0];
                    stin <= !towrite;
                    dfdcs <= mode[7];
                    dhdcs <= 1'b0;
                    dack <= !mode[7];
                end
            end

            // ---- memory
            if (m_req && m_ack) begin
                if (towrite) begin
                    fifo[fmem][{widx, 1'b0}] <= m_rdata[15:8];
                    fifo[fmem][{widx, 1'b1}] <= m_rdata[7:0];
                end
                addr <= addr + 24'd2;
                widx <= widx + 3'd1;
                if (widx == 3'd7) begin
                    fn[fmem] <= towrite ? 5'd16 : 5'd0;
                    fmem <= ~fmem;
                    blk <= blk + 5'd1;
                    if (blk == 5'd31)
                        scnt <= scnt - 8'd1;
                end
            end
        end
    end
endmodule

`default_nettype wire
