// tt_mcu_video.sv - the TT memory controller's video registers and the
// video address counter (part of the MCU, Atari C301225-001A, U206).
//
// HRM p.24: Video Base High/Mid/Low at $FF8201/03/0D (low byte 8-byte
// aligned, "xxxx x000"), the read-only Video Address Counter at
// $FF8205/07/09, ST Sync Mode at $FF820A. FSM 2.3.1.2: the base is in
// the MEMORY CONTROLLER, is loaded into the counter at the beginning of
// each frame, and the counter increments as the planes are read, 64 bits
// at a time through the FUNNEL chips.
//
// $FF8001, the memory configuration byte (HRM p.22 "Memory Controller"),
// is stored and read back; what its bits select on the TT is not in any
// document found (doc/tt_mcu.md).
//
// The counter follows the shifter: `vframe` reloads it from the base,
// every display word read (`vack`) adds 8, `vline` remembers where a new
// line's data starts and `vrepeat` goes back there, which is how a
// line-doubled ST mode reads each line twice (that it is done this way
// rather than with a line buffer in the shifter is UNVERIFIED).
//
// UNVERIFIED and modelled after Hatari: a write to Video Base High or
// Mid clears Video Base Low.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module tt_mcu_video (
    input  var logic        clk,
    input  var logic        rst,

    // register access, one core clock each: $FF8000 + 2*a[9:1]
    input  var logic        cs,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [9:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // from the shifter
    input  var logic        vframe,
    input  var logic        vline,
    input  var logic        vrepeat,
    input  var logic        vack,

    output var logic [23:3] vaddr,      // address of the next display word
    output var logic [7:0]  memcfg,
    output var logic        sync_ext    // $FF820A bit 0
);
    logic [7:0]  base_h, base_m;
    logic [7:3]  base_l;
    logic [23:3] cnt, lstart;

    wire [8:0] w = a[9:1];
    wire wr = cs && !rw;

    always_ff @(posedge clk) begin
        if (rst) begin
            base_h <= 8'h00; base_m <= 8'h00; base_l <= 5'h00;
            memcfg <= 8'h00; sync_ext <= 1'b0;
            cnt <= 21'h0; lstart <= 21'h0;
        end else begin
            if (wr && lds) begin
                case (w)
                    9'h000: memcfg <= din[7:0];
                    9'h100: begin base_h <= din[7:0]; base_l <= 5'h00; end
                    9'h101: begin base_m <= din[7:0]; base_l <= 5'h00; end
                    9'h106: base_l <= din[7:3];
                    default: ;
                endcase
            end
            if (wr && uds && w == 9'h105)
                sync_ext <= din[8];

            if (vframe)
                cnt <= {base_h, base_m, base_l};
            else if (vrepeat)
                cnt <= lstart;
            else if (vack)
                cnt <= cnt + 21'd1;
            if (vline)
                lstart <= cnt;
        end
    end

    assign vaddr = cnt;

    always_comb begin
        dout = 16'h0000;
        dout_oe = cs && rw;
        case (w)
            9'h000: dout = {8'h00, memcfg};
            9'h100: dout = {8'h00, base_h};
            9'h101: dout = {8'h00, base_m};
            9'h102: dout = {8'h00, cnt[23:16]};
            9'h103: dout = {8'h00, cnt[15:8]};
            9'h104: dout = {8'h00, cnt[7:3], 3'b000};
            9'h105: dout = {7'b0, sync_ext, 8'h00};
            9'h106: dout = {8'h00, base_l, 3'b000};
            default: dout_oe = 1'b0;
        endcase
    end
endmodule

`default_nettype wire
