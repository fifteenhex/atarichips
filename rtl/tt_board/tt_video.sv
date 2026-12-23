// tt_video.sv - the TT's video path as the main board wires it: TTVIDEO
// (tt_shifter) taking display data from the memory controller's video
// counter (tt_mcu_video), with the DRAM reduced to a request/acknowledge
// port the testbench or an emulator answers. Board glue, not a chip.
//
// `mem_req` asks for the 64 bits at mem_addr (a dual-purpose RAM
// address, 8-byte aligned); answer with mem_ack and mem_data, first
// word in mem_data[63:48], any number of core clocks later.
//
// Register selects: `cs_shf` for $FF8240-$FF8263 and $FF8400-$FF85FF,
// `cs_mcu` for $FF8000-$FF8001 and $FF8200-$FF820D; both take the word
// address bits a[9:1] of $FF8000 + 2*a (the shifter ignores a[10]: its
// TT palette window $FF84xx is a[9] = 0 of the $FF84xx page).
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module tt_video (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        dot_en,

    input  var logic        cs_shf,
    input  var logic        cs_mcu,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [9:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    output var logic        mem_req,
    output var logic [23:3] mem_addr,
    input  var logic        mem_ack,
    input  var logic [63:0] mem_data,

    output var logic        hsync,
    output var logic        vsync,
    output var logic        de,
    output var logic        blank,
    output var logic [7:0]  r,
    output var logic [7:0]  g,
    output var logic [7:0]  b,
    output var logic        hires,
    output var logic        underrun,
    // a pulse at the start of a line that shows the last one's data again
    // (the ST modes' line doubling, vrepeat): for a capture that wants to
    // keep only the lines that differ
    output var logic        line_rep
);
    logic        vframe, vline, vrepeat;
    logic [15:0] sd, md;
    logic        soe, moe;

    tt_shifter shf (
        .clk, .rst, .dot_en,
        .cs(cs_shf), .rw, .uds, .lds, .a, .din, .dout(sd), .dout_oe(soe),
        .vload(mem_req), .vack(mem_ack), .vdata(mem_data),
        .vframe, .vline, .vrepeat,
        .hsync, .vsync, .de, .blank, .r, .g, .b, .hires, .underrun
    );

    tt_mcu_video mcu (
        .clk, .rst,
        .cs(cs_mcu), .rw, .uds, .lds, .a, .din, .dout(md), .dout_oe(moe),
        .vframe, .vline, .vrepeat, .vack(mem_ack && mem_req),
        .vaddr(mem_addr), .memcfg(), .sync_ext()
    );

    assign line_rep = vrepeat;
    assign dout = soe ? sd : md;
    assign dout_oe = soe || moe;
endmodule

`default_nettype wire
