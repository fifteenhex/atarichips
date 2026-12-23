// videl.sv - the Atari Falcon030's video chip, VIDEL: its registers, the
// timing generator, the display fetch and the pixel pipeline (1, 2, 4 and
// 8 interleaved bit planes, 16-bit true colour), the 256-entry Falcon
// palette and the 16-entry STE palette of the compatible modes.
//
// THERE IS NO ATARI REGISTER MAP FOR VIDEL. The Falcon030 Developer
// Documentation (25 Jan 1993) describes the video system only from the
// software side (Intro .3: the modes, 1/2/4/8 planes and true colour,
// 262144 colours, overscan; Video .1-.6: the screen memory organisation,
// "RRRRRGGGGGGBBBBB" true colour, the VsetMode mode code, VsetRGB's
// "xRGB" palette format; Hardware .12-.16: the video port, M1/M0 monitor
// sense). EVERY REGISTER ADDRESS, EVERY BIT, AND THE WHOLE TIMING MODEL
// BELOW IS UNVERIFIED: it is Hatari's reading (falcon/videl.c) and Linux's
// (drivers/video/fbdev/atafb.c, which states the line/halfline arithmetic
// and the display-start offsets the Aura documentation gave its authors),
// checked here only against what EmuTOS 1.4 programs and expects.
// doc/videl.md lists each fact and where it came from.
//
// THE TIMING MODEL (atafb's, unverified). Everything is counted in master
// clocks (dot_en): 25.175 MHz or 32 MHz on the machine (VCO bit 2), one
// enable here -- the board decides the rate. The horizontal registers
// count in units of `hp` master clocks (the prescale: 4/2/1 on RGB and
// TV, 4/2/2 on VGA, by the pixel length of VMD bits 3:2; 16 in the
// ST-compatible modes) and a line is two halflines of HHT+2 units.
// HBE and HDB (bit 9 clear) are in the first halfline, HBB, HDE, HSS and
// HDB (bit 9 set: the line before's) in the second; the display starts
// hdb_off master clocks after HDB and ends hde_off after HDE, those
// offsets being the pipeline's (atafb's table, by mode). The vertical
// registers count halflines (lines when interlaced); a frame is VFT+1 of
// them; lines VDB..VDE-1 are displayed, VBE..VBB-1 not blanked, VSS..VFT
// is the vertical sync.
//
// THE DISPLAY FETCH is a request/acknowledge port like TTVIDEO's: `vload`
// (a level) with `vaddr`, the 64 bits at that 8-byte-aligned address,
// answered by `vack` with `vdata` (first word in [63:48]). VIDEL keeps the
// video counter itself (the Falcon has no separate MCU for it).
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module videl (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        dot_en,     // a master clock (25.175 or 32 MHz on the machine)
    input  var logic [1:0]  mon,        // the monitor sense M1/M0: 0 mono, 1 RGB, 2 VGA, 3 TV

    // registers: cs for $FF8200-$FF82FF (a[7:1] the word), cs_pal for the
    // palette $FF9800-$FF9BFF (a[9:1] the word)
    input  var logic        cs,
    input  var logic        cs_pal,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [9:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // display data
    output var logic        vload,
    output var logic [23:3] vaddr,
    input  var logic        vack,
    input  var logic [63:0] vdata,

    // video out, one sample per dot_en (outputs change on the clock dot_en
    // is high)
    output var logic        hsync,      // active high (the polarity bits are stored, not applied)
    output var logic        vsync,
    output var logic        de,
    output var logic        blank,
    output var logic [7:0]  r,
    output var logic [7:0]  g,
    output var logic [7:0]  b,
    output var logic        vbl,        // a pulse: vertical sync starts (the VBL interrupt)
    output var logic        hbl,        // a pulse: horizontal sync starts (the HBL interrupt)
    output var logic        line_rep,   // a pulse: this line shows the last one's data again
    output var logic        underrun    // display data was due and missing, this frame
);
    // =====================================================================
    // Registers ($FF8200 + 2*i)
    // =====================================================================
    logic [23:1] base;
    logic [1:0]  syncm;
    logic [8:0]  lof;
    logic [9:0]  vwrap;
    logic [11:0] stpal [16];
    logic [1:0]  stshift;
    logic        st;            // the last shift mode written was $8260
    logic [7:0]  hscr;          // $8264/$8265: stored (a gap)
    logic [10:0] fshift;
    logic [8:0]  hht, hbb, hbe, hde, hss, hfs, hee;
    logic [9:0]  hdb;
    logic [10:0] vft, vbb, vbe, vdb, vde, vss;
    logic [8:0]  vco;
    logic [3:0]  vmd;
    // the Falcon palette: RRRRRR00 GGGGGG00 00000000 BBBBBB00, six bits a gun
    logic [17:0] fpal [256];

    wire [6:0] wi  = a[7:1];
    wire       wr  = cs && !rw;
    wire       pwr = cs_pal && !rw;
    wire [7:0] pidx = a[9:2];

    // =====================================================================
    // The mode
    // =====================================================================
    wire [1:0] pl_sel = vmd[3:2];
    // pixel length in master clocks (Hatari's cycles per pixel)
    wire [2:0] plen   = (pl_sel == 2'd0) ? 3'd4 : (pl_sel == 2'd1) ? 3'd2 : 3'd1;
    // the horizontal registers' unit (atafb's vdl_prescale)
    wire [4:0] hp     = st ? 5'd16
                      : (pl_sel == 2'd0) ? 5'd4 : (pl_sel == 2'd1) ? 5'd2
                      : (mon == 2'd2) ? 5'd2 : 5'd1;
    wire       tc     = !st && fshift[8] && !fshift[10];
    // bits per pixel: 1, 2, 4, 8 (planes) or 16
    logic [4:0] bpp;
    always_comb begin
        if (st) bpp = (stshift == 2'd0) ? 5'd4 : (stshift == 2'd1) ? 5'd2 : 5'd1;
        else if (fshift[10]) bpp = 5'd1;
        else if (fshift[8])  bpp = 5'd16;
        else if (fshift[4])  bpp = 5'd8;
        else bpp = 5'd4;
    end
    // words a 16-pixel group takes
    wire [4:0] gw = bpp;
    // 128 / bpp for the plane modes
    wire [7:0] k128 = (bpp == 5'd1) ? 8'd128 : (bpp == 5'd2) ? 8'd64 : (bpp == 5'd4) ? 8'd32 : 8'd16;
    wire [7:0] base_off = vco[8] ? 8'd64 : 8'd128;
    // display start/end offsets in master clocks (atafb, unverified)
    logic [12:0] hdb_off, hde_off;
    always_comb begin
        if (tc) begin
            hdb_off = 13'(base_off) + 13'(16 * int'(plen)) + 13'(hp);
            hde_off = 13'd0;
        end else begin
            hde_off = 13'((int'(k128) + 2) * int'(plen));
            if (st) hdb_off = 13'd64 + 13'(base_off) + 13'((int'(k128) + 2) * int'(plen)) + 13'(hp);
            else    hdb_off = 13'(base_off) + 13'((int'(k128) + 18) * int'(plen)) + 13'(hp);
        end
    end
    // positions in the line, master clocks
    wire [13:0] hh      = 14'(hht) + 14'd2;              // a halfline, in units
    wire [17:0] llen    = 18'(hh) * 18'(hp) * 18'd2;    // a line
    wire [17:0] half    = 18'(hh) * 18'(hp);
    function automatic logic [17:0] wrapl(input logic [18:0] v, input logic [17:0] l);
        logic [18:0] x;
        x = v;
        if (x >= 19'(l)) x = x - 19'(l);
        if (x >= 19'(l)) x = x - 19'(l);
        wrapl = x[17:0];
    endfunction
    // the registers' positions in units: first-halfline ones as they are,
    // second-halfline ones a halfline on
    wire [18:0] u_gs = hdb[9] ? 19'(hdb[8:0]) + 19'(hh) : 19'(hdb[8:0]);
    wire [18:0] u_ge = 19'(hde) + 19'(hh);
    wire [18:0] u_be = 19'(hbe);
    wire [18:0] u_bb = 19'(hbb) + 19'(hh);
    wire [18:0] u_hs = 19'(hss) + 19'(hh);
    wire [17:0] p_gs = wrapl(u_gs * 19'(hp) + 19'(hdb_off), llen);
    wire [17:0] p_ge = wrapl(u_ge * 19'(hp) + 19'(hde_off), llen);
    wire [17:0] p_be = wrapl(u_be * 19'(hp), llen);
    wire [17:0] p_bb = wrapl(u_bb * 19'(hp), llen);
    wire [17:0] p_hs = wrapl(u_hs * 19'(hp), llen);

    // =====================================================================
    // Counters
    // =====================================================================
    logic [17:0] hc;
    logic [10:0] vc;
    logic        vdisp;              // this line is a display line
    logic        vnb;                // this line is not vertically blanked
    logic        dbl_second;         // a doubled line's second showing
    logic [23:1] line_addr;          // the line being shown's first word
    logic [23:1] vcnt;               // the video counter as read
    wire hc_last = hc + 18'd1 >= llen;
    wire half_edge = (hc + 18'd1 == half) || hc_last;   // a halfline ends here
    wire interlace = vmd[1];
    wire dbl = vmd[0];
    function automatic logic in_win(input logic [17:0] x, input logic [17:0] s, input logic [17:0] e);
        in_win = (s <= e) ? (x >= s && x < e) : (x >= s || x < e);
    endfunction
    wire hde_now = in_win(hc, p_gs, p_ge);
    // the line after this one: displayed? and its first word
    wire [11:0] nvn  = 12'(vc) + ((interlace || hc >= half) ? 12'd1 : 12'd2);
    wire [10:0] nvw  = (nvn > 12'(vft)) ? 11'(nvn - 12'(vft) - 12'd1) : 11'(nvn);
    wire        next_vd = nvw >= vdb && nvw < vde;
    wire [23:1] next_la = !vdisp ? line_addr
                        : (dbl && !dbl_second) ? line_addr
                        : line_addr + 23'(vwrap) + 23'(lof);
    wire hnb_now = in_win(hc, p_be, p_bb);
    wire hs_now  = hc >= p_hs;

    // =====================================================================
    // The fetch: four 64-bit entries, refilled while the line wants data
    // =====================================================================
    logic [63:0] fq [4];
    logic [1:0]  fq_h;
    logic [2:0]  fq_n;           // entries held
    logic [1:0]  fq_w;           // the next word within the head entry
    logic [23:3] fa;             // the next entry to load
    logic        fetching;       // a line's data is wanted
    logic [9:0]  fents;          // its 64-bit entries still to load
    logic        vwait;          // the ack is in: the address moves this clock
    assign vload = fetching && fents != 10'd0 && fq_n < 3'd4 && !vwait && !rst;
    assign vaddr = fa;
    wire fq_has = fq_n != 3'd0;
    wire [15:0] fq_word = fq[fq_h][63 - 16 * int'(fq_w) -: 16];

    // =====================================================================
    // The group buffers: the next 16 pixels' words, loaded a word a clock
    // =====================================================================
    logic [15:0] nxt [16];
    logic [4:0]  nk;             // words loaded into nxt
    logic [15:0] cur [16];
    wire         nxt_ready = nk >= gw;

    // the pixel position in the line
    logic [2:0]  pc;             // master clocks into the pixel
    logic [3:0]  px;             // the pixel within its group
    wire         act  = vdisp && hde_now;          // a displayed dot
    // a group starts at this dot: its words move from nxt to cur, and this
    // dot's pixel is already the new group's
    wire         swap = dot_en && act && pc == 3'd0 && px == 4'd0;
    wire         load_word = fetching && !nxt_ready && fq_has && !swap;
    wire         gnew = pc == 3'd0 && px == 4'd0;

    // =====================================================================
    // The colour of a pixel
    // =====================================================================
    function automatic logic [7:0] x6(input logic [5:0] v); x6 = {v, v[5:4]}; endfunction
    function automatic logic [7:0] x4ste(input logic [3:0] v);
        // STE colour nibble: bit 3 the least significant (Hatari's
        // reading of the STE palette; the STE addendum: 4 bits a gun)
        logic [3:0] n;
        n = {v[2:0], v[3]};
        x4ste = {n, n};
    endfunction
    logic [7:0] pix_idx;
    logic [15:0] pix_tc;
    always_comb begin
        pix_idx = 8'd0;
        for (int p = 0; p < 8; p++)
            if (5'(p) < bpp) pix_idx[p] = gnew ? nxt[p][15] : cur[p][15 - int'(px)];
        // the colour bank for the 16-colour modes (f_shift bits 3:0; Hatari)
        if (!st && bpp == 5'd4) pix_idx[7:4] = fshift[3:0];
        pix_tc = gnew ? nxt[0] : cur[px];
    end

    // =====================================================================
    // Everything clocked
    // =====================================================================
    always_ff @(posedge clk) begin
        vbl <= 1'b0; hbl <= 1'b0; line_rep <= 1'b0; vwait <= 1'b0;
        if (rst) begin
            // NOT the chip's power-on state, which no document gives: the
            // values EmuTOS 1.4 programs for 640x480, 16 colours on VGA,
            // so that a frame and its VBL run before software sets a mode
            base <= '0; syncm <= '0; lof <= '0; vwrap <= 10'd160;
            stshift <= '0; st <= 1'b0; hscr <= '0; fshift <= '0;
            hht <= 9'h0c6; hbb <= 9'h08d; hbe <= 9'h015; hdb <= 10'h2a3; hde <= 9'h07c;
            hss <= 9'h096; hfs <= '0; hee <= '0;
            vft <= 11'h419; vbb <= 11'h3ff; vbe <= 11'h03f; vdb <= 11'h03f; vde <= 11'h3ff; vss <= 11'h415;
            vco <= 9'h186; vmd <= 4'h8;
            // the frame starts in the middle of a line, so lines start at
            // odd halflines and every Vxx is odd (atafb's note)
            hc <= '0; vc <= 11'd1; vdisp <= 1'b0; vnb <= 1'b0; dbl_second <= 1'b0;
            line_addr <= '0; vcnt <= '0;
            fq_h <= '0; fq_n <= '0; fq_w <= '0; fa <= '0; fetching <= 1'b0; fents <= '0;
            nk <= '0; pc <= '0; px <= '0; underrun <= 1'b0;
            hsync <= 1'b0; vsync <= 1'b0; de <= 1'b0; blank <= 1'b1; r <= '0; g <= '0; b <= '0;
            for (int i = 0; i < 16; i++) begin stpal[i] <= '0; cur[i] <= '0; nxt[i] <= '0; end
        end else begin
            // ---------------- register writes ----------------
            if (wr) begin
                unique casez (wi)
                    7'h00: if (lds) begin base[23:16] <= din[7:0]; base[7:1] <= '0; end
                    7'h01: if (lds) begin base[15:8]  <= din[7:0]; base[7:1] <= '0; end
                    7'h02: if (lds) vcnt[23:16] <= din[7:0];
                    7'h03: if (lds) vcnt[15:8]  <= din[7:0];
                    7'h04: if (lds) vcnt[7:1]   <= din[7:1];
                    7'h05: if (uds) syncm <= din[9:8];
                    7'h06: if (lds) base[7:1] <= din[7:1];
                    7'h07: begin if (uds) lof[8] <= din[8]; if (lds) lof[7:0] <= din[7:0]; end
                    7'h08: begin if (uds) vwrap[9:8] <= din[9:8]; if (lds) vwrap[7:0] <= din[7:0]; end
                    7'b010????: begin
                        if (uds) stpal[wi[3:0]][11:8] <= din[11:8];
                        if (lds) stpal[wi[3:0]][7:0]  <= din[7:0];
                    end
                    7'h30: if (uds) begin
                        // the ST shift mode: the STE palette, and the line
                        // width and video mode the hardware sets with it
                        // (Hatari's table; unverified)
                        stshift <= din[9:8]; st <= 1'b1;
                        unique case (din[9:8])
                            2'd0: begin vwrap <= 10'h050; vmd <= (mon == 2'd2) ? 4'h5 : 4'h0; end
                            2'd1: begin vwrap <= 10'h050; vmd <= (mon == 2'd2) ? 4'h9 : 4'h4; end
                            2'd2: begin vwrap <= 10'h028; vmd <= (mon == 2'd0) ? 4'h0 : (mon == 2'd2) ? 4'h8 : 4'h6; end
                            default: begin vwrap <= 10'h050; vmd <= 4'h0; end
                        endcase
                    end
                    7'h32: if (lds) hscr <= din[7:0];
                    7'h33: begin
                        if (uds) fshift[10:8] <= din[10:8];
                        if (lds) fshift[7:0] <= din[7:0];
                        st <= 1'b0;
                    end
                    7'h41: begin if (uds) hht[8] <= din[8]; if (lds) hht[7:0] <= din[7:0]; end
                    7'h42: begin if (uds) hbb[8] <= din[8]; if (lds) hbb[7:0] <= din[7:0]; end
                    7'h43: begin if (uds) hbe[8] <= din[8]; if (lds) hbe[7:0] <= din[7:0]; end
                    7'h44: begin if (uds) hdb[9:8] <= din[9:8]; if (lds) hdb[7:0] <= din[7:0]; end
                    7'h45: begin if (uds) hde[8] <= din[8]; if (lds) hde[7:0] <= din[7:0]; end
                    7'h46: begin if (uds) hss[8] <= din[8]; if (lds) hss[7:0] <= din[7:0]; end
                    7'h47: begin if (uds) hfs[8] <= din[8]; if (lds) hfs[7:0] <= din[7:0]; end
                    7'h48: begin if (uds) hee[8] <= din[8]; if (lds) hee[7:0] <= din[7:0]; end
                    7'h51: begin if (uds) vft[10:8] <= din[10:8]; if (lds) vft[7:0] <= din[7:0]; end
                    7'h52: begin if (uds) vbb[10:8] <= din[10:8]; if (lds) vbb[7:0] <= din[7:0]; end
                    7'h53: begin if (uds) vbe[10:8] <= din[10:8]; if (lds) vbe[7:0] <= din[7:0]; end
                    7'h54: begin if (uds) vdb[10:8] <= din[10:8]; if (lds) vdb[7:0] <= din[7:0]; end
                    7'h55: begin if (uds) vde[10:8] <= din[10:8]; if (lds) vde[7:0] <= din[7:0]; end
                    7'h56: begin if (uds) vss[10:8] <= din[10:8]; if (lds) vss[7:0] <= din[7:0]; end
                    7'h60: begin if (uds) vco[8] <= din[8]; if (lds) vco[7:0] <= din[7:0]; end
                    7'h61: if (lds) vmd <= din[3:0];
                    default: ;
                endcase
            end

            // ---------------- the fetch ----------------
            if (vload && vack) begin
                fq[2'(fq_h + 2'(fq_n))] <= vdata;
                fa <= fa + 21'd1;
                fents <= fents - 10'd1;
                vwait <= 1'b1;
            end
            if (load_word) begin
                nxt[nk[3:0]] <= fq_word;
                nk <= nk + 5'd1;
                fq_w <= fq_w + 2'd1;
                if (fq_w == 2'd3) fq_h <= fq_h + 2'd1;
            end
            fq_n <= fq_n + ((vload && vack) ? 3'd1 : 3'd0) - ((load_word && fq_w == 2'd3) ? 3'd1 : 3'd0);

            // ---------------- the beam ----------------
            if (dot_en) begin
                hc <= hc_last ? 18'd0 : hc + 18'd1;
                if (half_edge) begin
                    if (!interlace || hc_last) begin
                        // the frame ends in the middle of a line (atafb: it
                        // starts in the middle of the first displayed one);
                        // a VFT reached at a line's end waits half a line,
                        // so a new VFT cannot leave lines starting at even
                        // halflines (the counter's phase: unverified)
                        vc <= (vc >= vft && (interlace || !hc_last)) ? 11'd0 : vc + 11'd1;
                        if (vc + 11'd1 == vss || (vc >= vft && vss == 11'd0)) begin
                            vbl <= 1'b1;
                            underrun <= 1'b0;     // the flag is per frame
                        end
                        // the frame: the counter starts again from the base
                        if (vc + 11'd1 == vss) begin line_addr <= base; dbl_second <= 1'b0; end
                    end
                end
                vsync <= vc >= vss;
                if (hc_last) begin
                    // a new line: is it displayed? (vc as it will be)
                    logic [10:0] nv;
                    nv = interlace ? ((vc >= vft) ? 11'd0 : vc + 11'd1)
                                   : ((vc >= vft) ? 11'd0 : vc + 11'd1);
                    // the line counter advances by a whole line from here:
                    // a line starts at an even or odd halfline as VFT's
                    // parity puts it, so the window test takes nv as is
                    if (vdisp) begin
                        // the line just shown: the next starts VWRAP + LOF
                        // words on, or it repeats when lines are doubled
                        if (dbl && !dbl_second) dbl_second <= 1'b1;
                        else begin
                            dbl_second <= 1'b0;
                            line_addr <= line_addr + 23'(vwrap) + 23'(lof);
                        end
                    end
                    vdisp <= (nv >= vdb && nv < vde);
                    vnb   <= (nv >= vbe && nv < vbb);
                    if (vdisp && dbl && !dbl_second && nv >= vdb && nv < vde) line_rep <= 1'b1;
                end
                if (hc + 18'd1 == p_hs) hbl <= 1'b1;
            end
            // THE NEXT LINE'S FETCH STARTS WHERE THIS LINE'S DISPLAY ENDS,
            // and reads exactly its words (VWRAP from the line's address):
            // so the first group is in before the next line's display
            // starts, and with no line offset the addresses run on from
            // line to line, which is what a fetch that reads ahead (the
            // board's) wants. (A choice; when the real VIDEL reads is not
            // known.)
            if (dot_en && hc == p_ge) begin
                if (next_vd) begin
                    fetching <= 1'b1; fq_n <= '0; fq_h <= '0; fq_w <= next_la[2:1];
                    fa <= next_la[23:3]; nk <= '0;
                    fents <= 10'((11'(next_la[2:1]) + 11'(vwrap) + 11'd3) >> 2);
                    vcnt <= next_la;
                end else begin
                    fetching <= 1'b0; fq_n <= '0; nk <= '0; fents <= '0;
                end
            end

            // ---------------- the pixels ----------------
            if (swap) begin
                if (!nxt_ready) underrun <= 1'b1;
                for (int i = 0; i < 16; i++) cur[i] <= nxt[i];
                nk <= '0;
                vcnt <= vcnt + 23'(gw);
            end
            if (dot_en) begin
                if (act) begin
                    // a pixel is plen dots; a group 16 pixels
                    if (pc + 3'd1 >= plen) begin
                        pc <= 3'd0; px <= px + 4'd1;
                    end else pc <= pc + 3'd1;
                end else begin
                    pc <= 3'd0; px <= 4'd0;
                end
                // the outputs describe this dot (registered: they appear
                // the clock after dot_en)
                hsync <= hs_now;
                de    <= act;
                blank <= !(vnb && hnb_now);
            end
        end
    end

    // the colour of this dot, registered with de
    always_ff @(posedge clk)
        if (dot_en) begin
            if (!act) begin
                // border: colour 0 (Hatari: the border colour in true
                // colour mode), black in the blanking
                if (vnb && hnb_now) begin
                    if (st) begin r <= x4ste(stpal[0][11:8]); g <= x4ste(stpal[0][7:4]); b <= x4ste(stpal[0][3:0]); end
                    else    begin r <= x6(fpal[0][17:12]); g <= x6(fpal[0][11:6]); b <= x6(fpal[0][5:0]); end
                end else begin r <= '0; g <= '0; b <= '0; end
            end else if (tc) begin
                r <= {pix_tc[15:11], pix_tc[15:13]};
                g <= {pix_tc[10:5], pix_tc[10:9]};
                b <= {pix_tc[4:0], pix_tc[4:2]};
            end else if (st) begin
                r <= x4ste(stpal[pix_idx[3:0]][11:8]);
                g <= x4ste(stpal[pix_idx[3:0]][7:4]);
                b <= x4ste(stpal[pix_idx[3:0]][3:0]);
            end else begin
                r <= x6(fpal[pix_idx][17:12]);
                g <= x6(fpal[pix_idx][11:6]);
                b <= x6(fpal[pix_idx][5:0]);
            end
        end

    // the Falcon palette's writes (no reset: a RAM)
    always_ff @(posedge clk)
        if (pwr) begin
            if (!a[1]) begin
                if (uds) fpal[pidx][17:12] <= din[15:10];
                if (lds) fpal[pidx][11:6]  <= din[7:2];
            end else if (lds)
                fpal[pidx][5:0] <= din[7:2];
        end

    // =====================================================================
    // Reads
    // =====================================================================
    always_comb begin
        dout = 16'h0000;
        dout_oe = (cs || cs_pal) && rw;
        if (cs_pal) dout = a[1] ? {8'h00, fpal[pidx][5:0], 2'b00}
                                : {fpal[pidx][17:12], 2'b00, fpal[pidx][11:6], 2'b00};
        else unique casez (wi)
            7'h00: dout = {8'h00, base[23:16]};
            7'h01: dout = {8'h00, base[15:8]};
            7'h02: dout = {8'h00, vcnt[23:16]};
            7'h03: dout = {8'h00, vcnt[15:8]};
            7'h04: dout = {8'h00, vcnt[7:1], 1'b0};
            7'h05: dout = {6'd0, syncm, 8'h00};
            7'h06: dout = {8'h00, base[7:1], 1'b0};
            7'h07: dout = {7'd0, lof};
            7'h08: dout = {6'd0, vwrap};
            7'b010????: dout = {4'h0, stpal[wi[3:0]]};
            7'h30: dout = {6'd0, stshift, 8'h00};
            7'h32: dout = {8'h00, hscr};
            7'h33: dout = {5'd0, fshift};
            7'h40: dout = 16'((hp == 5'd16) ? hc >> 4 : (hp == 5'd4) ? hc >> 2 : (hp == 5'd2) ? hc >> 1 : hc);
            7'h41: dout = {7'd0, hht};
            7'h42: dout = {7'd0, hbb};
            7'h43: dout = {7'd0, hbe};
            7'h44: dout = {6'd0, hdb};
            7'h45: dout = {7'd0, hde};
            7'h46: dout = {7'd0, hss};
            7'h47: dout = {7'd0, hfs};
            7'h48: dout = {7'd0, hee};
            7'h50: dout = {5'd0, vc};
            7'h51: dout = {5'd0, vft};
            7'h52: dout = {5'd0, vbb};
            7'h53: dout = {5'd0, vbe};
            7'h54: dout = {5'd0, vdb};
            7'h55: dout = {5'd0, vde};
            7'h56: dout = {5'd0, vss};
            7'h60: dout = {7'd0, vco};
            7'h61: dout = {12'd0, vmd};
            default: dout = 16'h0000;
        endcase
    end

    wire _unused = &{1'b0, hfs, hee, syncm, 1'b0};
endmodule

`default_nettype wire
