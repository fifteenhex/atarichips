// tt_shifter.sv - the TT030 video shifter, TTVIDEO (Atari C398082-001A,
// U204 on the TT main board).
//
// What the documents say this chip does (doc/tt_shifter.md has the
// sources line by line):
//
//   * the ST and TT shift mode registers, the 16-entry ST palette and
//     the 256-entry TT palette ($FF8240-$FF8263, $FF8400-$FF85FF);
//   * it takes display data 64 bits at a time from the memory
//     controller and shifts it out as 1, 2, 4 or 8 interleaved
//     bit planes, plane 0 the least significant bit of the index;
//   * it generates DE, HSYNC and VSYNC itself: the MCU takes them FROM
//     TTVIDEO to time refresh (TT030 Field Service Manual 2.2.8.2);
//   * the modes: ST low/medium/high and TT low/medium/high, the ST
//     palette bank, duochrome (entries 254 and 255, inverted by bit 1 of
//     entry 0), hyper mono (the low byte of an entry is a grey level) and
//     sample-and-hold ("smear": an index of zero repeats the last
//     non-zero one).
//
// What no document found says, and is therefore a choice listed as
// UNVERIFIED in the doc: the line and frame totals, the sync widths and
// where the active window sits in the line; that ST low and medium are
// shown with every line twice (400 lines on the TT's 31 kHz monitor);
// the border colour of the mono modes; when smear's held index resets.
//
// TIME. `dot_en` is one period of the dot clock: CLK32 in every mode but
// TT high, where the board must supply the high-resolution dot clock
// instead (`hires` says which). Everything visible advances on dot_en;
// register accesses and display fetches take core clocks between dots.
//
// THE DISPLAY FETCH is a request/acknowledge port: `vload` asks for the
// next 64 bits, the memory controller answers with `vack` and `vdata`
// (first word of the four in vdata[63:48]). The address is the
// controller's business; this chip tells it when a frame starts
// (`vframe`), when a line starts that should be read from where the
// last one started (`vrepeat`, for the line-doubled ST modes), and when
// a new line's data starts (`vline`).
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module tt_shifter (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        dot_en,

    // register access, one core clock each. a[9] = 1: $FF82xx window,
    // a[9] = 0: the TT palette at $FF8400 + 2*a[8:1].
    input  var logic        cs,
    input  var logic        rw,         // 1 = read
    input  var logic        uds,        // upper byte (even address)
    input  var logic        lds,        // lower byte (odd address)
    input  var logic [9:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // display data from the memory controller
    output var logic        vload,
    input  var logic        vack,
    input  var logic [63:0] vdata,
    output var logic        vframe,     // pulse: a frame starts, reload the counter
    output var logic        vline,      // pulse: a new line's data starts here
    output var logic        vrepeat,    // pulse: read the last line again

    // video out, one sample per dot_en
    output var logic        hsync,
    output var logic        vsync,
    output var logic        de,
    output var logic        blank,
    output var logic [7:0]  r,
    output var logic [7:0]  g,
    output var logic [7:0]  b,
    output var logic        hires,
    output var logic        underrun    // a group was due and its data was not there,
                                        // at any time since the top of this frame
);
    // ---------------------------------------------------------------
    // registers

    logic [11:0] pal [0:255];
    logic [2:0]  mode;
    logic [3:0]  bank;
    logic        hyper, smear;

    // ST palette format: ---- Rrrr Gggg Bbbb, the capital letter the
    // least significant bit; TT format: ---- rrrR gggG bbbB (HRM p.24).
    function automatic logic [11:0] st2tt(input logic [11:0] s);
        st2tt = {s[10:8], s[11], s[6:4], s[7], s[2:0], s[3]};
    endfunction
    function automatic logic [11:0] tt2st(input logic [11:0] t);
        tt2st = {t[8], t[11:9], t[4], t[7:5], t[0], t[3:1]};
    endfunction

    wire        sel_tt   = cs && !a[9];
    wire [7:0]  ttidx    = a[8:1];
    wire [7:0]  woff     = {a[8:1]};          // $FF8200 + 2*woff
    wire        sel_stp  = cs && a[9] && woff >= 8'h20 && woff <= 8'h2f;
    wire        sel_stm  = cs && a[9] && woff == 8'h30;
    wire        sel_ttm  = cs && a[9] && woff == 8'h31;
    wire [7:0]  stidx    = {bank, woff[3:0]};
    wire [11:0] stwr     = st2tt(din[11:0]);

    always_ff @(posedge clk) begin
        if (rst) begin
            mode  <= 3'd0;
            bank  <= 4'd0;
            hyper <= 1'b0;
            smear <= 1'b0;
        end else if (cs && !rw) begin
            if (sel_tt) begin
                if (uds) pal[ttidx][11:8] <= din[11:8];
                if (lds) pal[ttidx][7:0]  <= din[7:0];
            end
            if (sel_stp) begin
                if (uds) pal[stidx][11:8] <= stwr[11:8];
                if (lds) pal[stidx][7:0]  <= stwr[7:0];
            end
            if (sel_stm && uds)
                mode <= {1'b0, din[9:8]};
            if (sel_ttm) begin
                if (uds) begin
                    smear <= din[15];
                    hyper <= din[12];
                    mode  <= din[10:8];
                end
                if (lds)
                    bank <= din[3:0];
            end
        end
    end

    always_comb begin
        dout = 16'h0000;
        dout_oe = cs && rw && (sel_tt || sel_stp || sel_stm || sel_ttm);
        if (sel_tt)       dout = {4'h0, pal[ttidx]};
        else if (sel_stp) dout = {4'h0, tt2st(pal[stidx])};
        else if (sel_stm) dout = {6'b0, mode[1:0], 8'h00};
        else if (sel_ttm) dout = {smear, 2'b00, hyper, 1'b0, mode, 4'h0, bank};
    end

    // ---------------------------------------------------------------
    // timing. Three classes; the numbers are UNVERIFIED (doc).
    //   0: 400 lines, ST modes          1024 x 449 dots
    //   1: 480 lines, TT low/medium     1024 x 525 dots
    //   2: TT high, 1280 x 960          1600 x 1000 dots

    logic [1:0] cls;            // latched at the top of each frame
    logic [10:0] h, v;

    function automatic logic [1:0] cls_of(input logic [2:0] m);
        case (m)
            3'd0, 3'd1, 3'd2: cls_of = 2'd0;
            3'd6:             cls_of = 2'd2;
            default:          cls_of = 2'd1;
        endcase
    endfunction

    logic [10:0] HS_END, HB_END, HA_START, HA_END, HB_START, HTOTAL;
    logic [10:0] VS_END, VB_END, VA_START, VA_END, VB_START, VTOTAL;
    always_comb begin
        case (cls)
            2'd2: begin
                HS_END = 11'd112; HB_END = 11'd240; HA_START = 11'd256;
                HA_END = 11'd1536; HB_START = 11'd1552; HTOTAL = 11'd1600;
                VS_END = 11'd3; VB_END = 11'd30; VA_START = 11'd32;
                VA_END = 11'd992; VB_START = 11'd994; VTOTAL = 11'd1000;
            end
            2'd1: begin
                HS_END = 11'd96; HB_END = 11'd144; HA_START = 11'd176;
                HA_END = 11'd816; HB_START = 11'd848; HTOTAL = 11'd1024;
                VS_END = 11'd2; VB_END = 11'd33; VA_START = 11'd35;
                VA_END = 11'd515; VB_START = 11'd517; VTOTAL = 11'd525;
            end
            default: begin
                HS_END = 11'd96; HB_END = 11'd144; HA_START = 11'd176;
                HA_END = 11'd816; HB_START = 11'd848; HTOTAL = 11'd1024;
                VS_END = 11'd2; VB_END = 11'd35; VA_START = 11'd41;
                VA_END = 11'd441; VB_START = 11'd447; VTOTAL = 11'd449;
            end
        endcase
    end

    // mode geometry
    logic [3:0] planes;         // 1, 2, 4 or 8
    logic       dbl;            // a pixel is two dots
    logic       rep;            // every line shown twice
    logic [5:0] lpl;            // 64-bit loads per line
    logic       live;           // a mode that displays anything
    always_comb begin
        planes = 4'd1; dbl = 1'b0; rep = 1'b0; lpl = 6'd0; live = 1'b1;
        case (mode)
            3'd0: begin planes = 4'd4; dbl = 1'b1; rep = 1'b1; lpl = 6'd20; end
            3'd1: begin planes = 4'd2; rep = 1'b1; lpl = 6'd20; end
            3'd2: begin planes = 4'd1; lpl = 6'd10; end
            3'd4: begin planes = 4'd4; lpl = 6'd40; end
            3'd6: begin planes = 4'd1; lpl = 6'd20; end
            3'd7: begin planes = 4'd8; dbl = 1'b1; lpl = 6'd40; end
            default: live = 1'b0;
        endcase
    end

    wire vact  = v >= VA_START && v < VA_END;
    // the second showing of a line in a line-doubled mode: active line
    // numbers 1, 3, 5... (v - VA_START odd)
    wire second = rep && (v[0] ^ VA_START[0]);
    wire hact  = h >= HA_START && h < HA_END;
    wire hvis  = h >= HB_END && h < HB_START;
    wire vvis  = v >= VB_END && v < VB_START;
    wire line_start = dot_en && h == 11'd0;

    // ---------------------------------------------------------------
    // display data FIFO: four 64-bit entries

    logic [63:0] fifo [0:3];
    logic [1:0]  fhead;
    logic [2:0]  fcount;
    logic [5:0]  lleft;          // loads still to fetch this line
    logic [1:0]  wsel;           // word position inside the head entry (1, 2 planes)

    // not while a line-start pulse is on its way to the memory
    // controller: an answer in that clock would be read from the counter
    // the pulse is about to replace
    assign vload = lleft != 6'd0 && fcount != 3'd4 && !line_start &&
                   !vframe && !vline && !vrepeat;

    // a group: 16 pixels, `planes` words
    logic [15:0] pw [0:7];       // the group in progress
    logic [15:0] gw [0:7];       // the group the current dot uses
    logic [3:0]  px;             // pixel inside the group
    logic        sub;            // second dot of a double-width pixel
    logic        first;          // this dot starts a group
    logic        have;           // the FIFO holds what the group needs
    logic        pop1, pop2;

    wire [63:0] e0 = fifo[fhead];
    wire [63:0] e1 = fifo[fhead + 2'd1];

    assign first = hact && vact && live && px == 4'd0 && !sub;
    assign have  = planes == 4'd8 ? fcount >= 3'd2 : fcount >= 3'd1;

    always_comb begin
        for (int i = 0; i < 8; i++) gw[i] = pw[i];
        pop1 = 1'b0; pop2 = 1'b0;
        if (first) begin
            for (int i = 0; i < 8; i++) gw[i] = 16'h0000;
            if (have) begin
                case (planes)
                    4'd8: begin
                        gw[0] = e0[63:48]; gw[1] = e0[47:32]; gw[2] = e0[31:16]; gw[3] = e0[15:0];
                        gw[4] = e1[63:48]; gw[5] = e1[47:32]; gw[6] = e1[31:16]; gw[7] = e1[15:0];
                        pop2 = 1'b1;
                    end
                    4'd4: begin
                        gw[0] = e0[63:48]; gw[1] = e0[47:32]; gw[2] = e0[31:16]; gw[3] = e0[15:0];
                        pop1 = 1'b1;
                    end
                    4'd2: begin
                        gw[0] = wsel[0] ? e0[31:16] : e0[63:48];
                        gw[1] = wsel[0] ? e0[15:0]  : e0[47:32];
                        pop1 = wsel[0];
                    end
                    default: begin
                        case (wsel)
                            2'd0: gw[0] = e0[63:48];
                            2'd1: gw[0] = e0[47:32];
                            2'd2: gw[0] = e0[31:16];
                            default: gw[0] = e0[15:0];
                        endcase
                        pop1 = wsel == 2'd3;
                    end
                endcase
            end
        end
    end

    // the pixel's index
    logic [7:0] idx;
    always_comb begin
        for (int p = 0; p < 8; p++)
            idx[p] = gw[p][4'd15 - px];
    end

    // ---------------------------------------------------------------
    // colour

    logic [7:0] held;            // smear: last non-zero index this line
    logic [7:0] sidx;
    logic       inv;
    assign inv = pal[0][1];

    always_comb begin
        sidx = idx;
        if (smear && idx == 8'd0)
            sidx = held;
    end

    logic [7:0]  ci;             // palette entry of this dot
    logic        mono_px;        // TT high: the dot is set
    logic        is_mono;
    always_comb begin
        is_mono = mode == 3'd6;
        mono_px = 1'b0;
        ci = 8'd0;
        if (hact && vact && live) begin
            case (mode)
                3'd7: ci = sidx;
                3'd2: ci = {7'b1111111, idx[0] ^ inv};
                3'd6: mono_px = idx[0];
                3'd1: ci = {bank, 2'b00, sidx[1:0]};
                default: ci = {bank, sidx[3:0]};
            endcase
        end else begin
            case (mode)
                3'd7: ci = 8'd0;
                3'd2: ci = {7'b1111111, inv};
                default: ci = {bank, 4'h0};
            endcase
        end
    end

    wire [11:0] ent = pal[ci];

    // ---------------------------------------------------------------
    // the raster

    always_ff @(posedge clk) begin
        vframe  <= 1'b0;
        vline   <= 1'b0;
        vrepeat <= 1'b0;
        if (rst) begin
            h <= 11'd0; v <= 11'd0; cls <= 2'd0;
            hsync <= 1'b0; vsync <= 1'b0; de <= 1'b0; blank <= 1'b1;
            r <= 8'h00; g <= 8'h00; b <= 8'h00;
            fhead <= 2'd0; fcount <= 3'd0; lleft <= 6'd0; wsel <= 2'd0;
            px <= 4'd0; sub <= 1'b0; held <= 8'd0; underrun <= 1'b0;
            for (int i = 0; i < 8; i++) pw[i] <= 16'h0000;
        end else begin
            // display data arriving
            if (vack && vload) begin
                fifo[fhead + fcount[1:0]] <= vdata;
                lleft <= lleft - 6'd1;
            end

            if (dot_en) begin
                // outputs for the dot at (h, v)
                hsync <= h < HS_END;
                vsync <= v < VS_END;
                de    <= hact && vact && live;
                blank <= !(hvis && vvis);
                if (hvis && vvis) begin
                    if (is_mono) begin
                        r <= (hact && vact && mono_px) ? 8'h00 : 8'hff;
                        g <= (hact && vact && mono_px) ? 8'h00 : 8'hff;
                        b <= (hact && vact && mono_px) ? 8'h00 : 8'hff;
                    end else if (hyper) begin
                        r <= ent[7:0]; g <= ent[7:0]; b <= ent[7:0];
                    end else begin
                        r <= {ent[11:8], ent[11:8]};
                        g <= {ent[7:4], ent[7:4]};
                        b <= {ent[3:0], ent[3:0]};
                    end
                end else begin
                    r <= 8'h00; g <= 8'h00; b <= 8'h00;
                end

                // the group and the pixel counters
                if (first) begin
                    for (int i = 0; i < 8; i++) pw[i] <= gw[i];
                    if (!have) underrun <= 1'b1;
                end
                if (hact && vact && live) begin
                    if (dbl && !sub)
                        sub <= 1'b1;
                    else begin
                        sub <= 1'b0;
                        px <= px + 4'd1;
                    end
                    if (sidx != 8'd0) held <= sidx;
                end

                // advance the beam
                if (h == HTOTAL - 11'd1) begin
                    h <= 11'd0;
                    if (v == VTOTAL - 11'd1) begin
                        v <= 11'd0;
                        cls <= cls_of(mode);
                    end else
                        v <= v + 11'd1;
                end else
                    h <= h + 11'd1;

                // start of a line: fetch its data
                if (h == 11'd0) begin
                    px <= 4'd0; sub <= 1'b0; held <= 8'd0;
                    fhead <= 2'd0; fcount <= 3'd0; wsel <= 2'd0;
                    if (v == 11'd0) begin
                        vframe <= 1'b1;
                        underrun <= 1'b0;
                    end
                    if (vact && live) begin
                        lleft <= lpl;
                        if (second) vrepeat <= 1'b1;
                        else vline <= 1'b1;
                    end else
                        lleft <= 6'd0;
                end
            end

            // FIFO accounting (pops happen on dots, pushes on acks)
            if (!(dot_en && h == 11'd0)) begin
                if (dot_en && first && have) begin
                    if (planes == 4'd1 || planes == 4'd2)
                        wsel <= (planes == 4'd2) ? {1'b0, ~wsel[0]} : wsel + 2'd1;
                    fhead  <= fhead + (pop2 ? 2'd2 : pop1 ? 2'd1 : 2'd0);
                    fcount <= fcount + ((vack && vload) ? 3'd1 : 3'd0)
                                     - (pop2 ? 3'd2 : pop1 ? 3'd1 : 3'd0);
                end else if (vack && vload)
                    fcount <= fcount + 3'd1;
            end
        end
    end

    assign hires = cls == 2'd2;
endmodule

`default_nettype wire
