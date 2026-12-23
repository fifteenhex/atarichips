// tt_glue.sv - the TT030 GLUE (Atari C301224-001, U605): the 68030's
// address decode, the System Control Unit (SCU) and the interrupt
// priority logic, the bus-error rules and the bus timer.
//
// That the SCU lives in this chip is read from its pins in the KiCad
// redrawing (SIR*, BIR*, IPL0-2, IACK5/6, AVEC, HSYNC, VSYNC, BERR,
// IOCS1/2, MFP1/2, FPU); doc/tt_glue.md. The registers and rules are the
// HRM's (p.8-9, p.21-23, p.27, p.29).
//
// THE BUS is reduced to one decoded access: `as` is high for the whole
// of a 68030 cycle with a[31:0], fc[2:0] and rw valid. The chip selects
// are combinational from those. `done` is any acknowledge from the
// selected device (DSACKx or STERM); without one the bus timer ends the
// cycle with `berr` after BUS_TIMEOUT ticks of `tick`. The SCU's own
// registers acknowledge themselves (`scu_ack`) in the clock they are
// accessed. The data of an SCU register is one byte, d[7:0] here
// (the GLUE's D0-D7 pins).
//
// INTERRUPTS. Board sources come in as levels: `vsync`/`hsync` from
// TTVIDEO (latched on their leading edge, cleared by the acknowledge of
// their level -- the ST's rule, UNVERIFIED for the TT), `mfp_irq` (level
// 6) and `scc_irq` (level 5), `sysfail` (level 7), the VMEbus's
// `vme_irq[7:1]`. The 68030 gets `ipl` (the level, not the inverted
// pins). An interrupt acknowledge is `iack` with `iack_lvl`; the GLUE
// answers with `avec` (autovector), or passes it to the board's own
// source (`iack5` SCC, `iack6` the MFPs) or to the VMEbus (`vme_iack`).
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module tt_glue #(
    parameter int BUS_TIMEOUT = 32     // ticks of `tick`; UNVERIFIED (doc)
) (
    input  var logic        clk,
    input  var logic        rst,        // reset: pushbutton or power-on
    input  var logic        por,        // power-on only (clears the GPRs too)
    input  var logic        tick,       // the bus timer's time base

    // the 68030's cycle
    input  var logic        as,
    input  var logic [31:0] a,
    input  var logic [2:0]  fc,
    input  var logic        rw,
    input  var logic [7:0]  din,
    output var logic [7:0]  dout,
    output var logic        dout_oe,
    input  var logic        done,
    output var logic        scu_ack,
    output var logic        berr,

    // decode
    output var logic        cs_stram,   // dual-purpose RAM (and its image)
    output var logic        cs_ttram,   // TT fast RAM
    output var logic        cs_rom,     // main ROM, and its first 8 bytes at 0
    output var logic        cs_cart,
    output var logic        cs_vme24,
    output var logic        cs_vme16,
    output var logic        cs_mcu,     // FF8000-8001, FF8200-820F
    output var logic        cs_shifter, // FF8240-8263, FF8400-85FF
    output var logic        cs_stdma,   // FF8600-860F
    output var logic        cs_scsidma, // FF8700-8715
    output var logic        cs_scsi,    // FF8780-878F
    output var logic        cs_psg,     // FF8800-88FF (mirrored)
    output var logic        cs_sound,   // FF8900-893F
    output var logic        cs_rtc,     // FF8960-8963
    output var logic        cs_sccdma,  // FF8C00-8C15
    output var logic        cs_scc,     // FF8C80-8C87
    output var logic        cs_switch,  // FF9200-9201
    output var logic        iocs1,      // FFA000-A1FF
    output var logic        iocs2,      // FFA200-A3FF
    output var logic        cs_mfp1,    // FFFA00-FA3F (MFP ST)
    output var logic        cs_mfp2,    // FFFA80-FABF (MFP-2)
    output var logic        cs_acia_kbd,// FFFC00-FC03
    output var logic        cs_acia_midi,// FFFC04-FC07
    output var logic        cs_fpu,     // CPU space, coprocessor 1
    output var logic        ttram_refresh_wr, // the write to FFD000xx

    // interrupts
    input  var logic        hsync,
    input  var logic        vsync,
    input  var logic        mfp_irq,
    input  var logic        scc_irq,
    input  var logic        sysfail,
    input  var logic [7:1]  vme_irq,
    output var logic [2:0]  ipl,
    input  var logic        iack,       // an acknowledge cycle (FC=7, A19-16=1111)
    input  var logic [2:0]  iack_lvl,
    output var logic        avec,
    output var logic        iack5,
    output var logic        iack6,
    output var logic        vme_iack,
    output var logic        vme_irq3_out // the VME interrupter, to the VMEbus
);
    // ---------------------------------------------------------------
    // decode (HRM p.21-22)

    wire        cpusp = fc == 3'd7;
    wire        img   = a[31:24] == 8'h00 || a[31:24] == 8'hff;
    wire [23:0] o     = a[23:0];
    wire        io    = img && o[23:15] == 9'h1ff;          // FF8000-FFFFFF
    wire [14:0] r     = o[14:0];                            // offset from FF8000

    always_comb begin
        cs_stram = 1'b0; cs_ttram = 1'b0; cs_rom = 1'b0; cs_cart = 1'b0;
        cs_vme24 = 1'b0; cs_vme16 = 1'b0;
        cs_mcu = 1'b0; cs_shifter = 1'b0; cs_stdma = 1'b0; cs_scsidma = 1'b0;
        cs_scsi = 1'b0; cs_psg = 1'b0; cs_sound = 1'b0; cs_rtc = 1'b0;
        cs_sccdma = 1'b0; cs_scc = 1'b0; cs_switch = 1'b0;
        iocs1 = 1'b0; iocs2 = 1'b0; cs_mfp1 = 1'b0; cs_mfp2 = 1'b0;
        cs_acia_kbd = 1'b0; cs_acia_midi = 1'b0; cs_fpu = 1'b0;
        if (cpusp)
            cs_fpu = a[19:16] == 4'b0010 && a[15:13] == 3'b001;
        else if (img) begin
            if (o < 24'h000008)              cs_rom = 1'b1;
            else if (o < 24'ha00000)         cs_stram = 1'b1;
            else if (o >= 24'he00000 && o < 24'hf00000) cs_rom = 1'b1;
            else if (o >= 24'hfa0000 && o < 24'hfc0000) cs_cart = 1'b1;
            else if (io) begin
                if (r <= 15'h0001 || (r >= 15'h0200 && r <= 15'h020f)) cs_mcu = 1'b1;
                if ((r >= 15'h0240 && r <= 15'h0263) || (r >= 15'h0400 && r <= 15'h05ff)) cs_shifter = 1'b1;
                if (r >= 15'h0600 && r <= 15'h060f) cs_stdma = 1'b1;
                if (r >= 15'h0700 && r <= 15'h0715) cs_scsidma = 1'b1;
                if (r >= 15'h0780 && r <= 15'h078f) cs_scsi = 1'b1;
                // the PSG answers through FF88FF, its two registers
                // repeated every four bytes (UNVERIFIED for the TT: the
                // ST's incomplete decode, which Hatari keeps for the TT
                // too, "used by most games" -- a MOVEP.L of a sample to
                // FF8800 writes FF8804 and FF8806 as well)
                if (r >= 15'h0800 && r <= 15'h08ff) cs_psg = 1'b1;
                if (r >= 15'h0900 && r <= 15'h093f) cs_sound = 1'b1;
                if (r >= 15'h0960 && r <= 15'h0963) cs_rtc = 1'b1;
                if (r >= 15'h0c00 && r <= 15'h0c15) cs_sccdma = 1'b1;
                if (r >= 15'h0c80 && r <= 15'h0c87) cs_scc = 1'b1;
                if (r >= 15'h1200 && r <= 15'h1201) cs_switch = 1'b1;
                if (r >= 15'h2000 && r <= 15'h21ff) iocs1 = 1'b1;
                if (r >= 15'h2200 && r <= 15'h23ff) iocs2 = 1'b1;
                if (r >= 15'h7a00 && r <= 15'h7a3f) cs_mfp1 = 1'b1;
                if (r >= 15'h7a80 && r <= 15'h7abf) cs_mfp2 = 1'b1;
                if (r >= 15'h7c00 && r <= 15'h7c03) cs_acia_kbd = 1'b1;
                if (r >= 15'h7c04 && r <= 15'h7c07) cs_acia_midi = 1'b1;
            end
        end else if (a[31:24] == 8'h01 && a[23:22] == 2'b00)
            cs_ttram = 1'b1;                                      // 01000000-013FFFFF
        else if (a[31:24] == 8'hfe)
            if (a[23:16] == 8'hff) cs_vme16 = 1'b1; else cs_vme24 = 1'b1;
    end

    // the SCU: FF8E01..FF8E0F, odd bytes (HRM p.27)
    wire       sel_scu = !cpusp && io && r[14:4] == 11'h0e0 && r[0];
    wire [2:0] sreg    = r[3:1];

    // protection (HRM p.6, p.7, p.21): the first 8 bytes (ROM image) are
    // supervisor read only; RAM 000008-0007FF is supervisor only; a write
    // to FFD000xx sets the fast RAM refresh and bus-errors
    wire svisor     = fc[2];
    wire low8      = img && !cpusp && o < 24'h000008;
    wire low2k     = img && !cpusp && o < 24'h000800;
    wire refresh_w = !cpusp && a[31:8] == 24'hffd000 && !rw;
    wire prot      = (low8 && (!rw || !svisor)) || (low2k && !svisor) || refresh_w;
    assign ttram_refresh_wr = as && refresh_w;

    // ---------------------------------------------------------------
    // SCU registers

    logic [7:1] sys_mask, vme_mask;
    logic       sys_int, vme_int;
    logic [7:0] gpr1, gpr2;
    logic       hs_lat, vs_lat;
    logic       hs_d, vs_d;

    // the lines into the SCU, before the masks (HRM p.8)
    logic [7:1] sys_state, vme_state;
    always_comb begin
        sys_state = 7'd0;
        sys_state[1] = sys_int;
        sys_state[2] = hs_lat;
        sys_state[3] = vme_int;             // the VME interrupter, seen at level 3 (note 3)
        sys_state[4] = vs_lat;
        sys_state[7] = sysfail;
        vme_state = vme_irq;
        vme_state[5] = vme_irq[5] || scc_irq;
        vme_state[6] = vme_irq[6] || mfp_irq;
    end

    wire acc = as && sel_scu;
    assign scu_ack = acc;

    always_ff @(posedge clk) begin
        hs_d <= hsync;
        vs_d <= vsync;
        if (rst) begin
            sys_mask <= 7'd0; vme_mask <= 7'd0;
            sys_int <= 1'b0; vme_int <= 1'b0;
            hs_lat <= 1'b0; vs_lat <= 1'b0;
            if (por) begin gpr1 <= 8'h00; gpr2 <= 8'h00; end
        end else begin
            if (hsync && !hs_d) hs_lat <= 1'b1;
            if (vsync && !vs_d) vs_lat <= 1'b1;
            if (iack && avec && iack_lvl == 3'd2) hs_lat <= 1'b0;
            if (iack && avec && iack_lvl == 3'd4) vs_lat <= 1'b0;
            if (acc && !rw) begin
                case (sreg)
                    3'd0: sys_mask <= din[7:1];
                    3'd2: sys_int  <= din[0];
                    3'd3: vme_int  <= din[0];
                    3'd4: gpr1     <= din;
                    3'd5: gpr2     <= din;
                    3'd6: vme_mask <= din[7:1];
                    default: ;          // the state registers are read only
                endcase
            end
        end
    end

    always_comb begin
        dout_oe = acc && rw;
        case (sreg)
            3'd0: dout = {sys_mask, 1'b0};
            3'd1: dout = {sys_state, 1'b0};
            3'd2: dout = {7'd0, sys_int};
            3'd3: dout = {7'd0, vme_int};
            3'd4: dout = gpr1;
            3'd5: dout = gpr2;
            3'd6: dout = {vme_mask, 1'b0};
            default: dout = {vme_state, 1'b0};
        endcase
    end

    // ---------------------------------------------------------------
    // priority (HRM p.8, p.29). Levels 5 and 6 are masked by the VME mask
    // only, whatever their source; level 3 reaches the VMEbus only with
    // its system mask bit set (note 3).

    wire [7:1] sys_req = sys_state & sys_mask;      // no system source at 5 or 6
    wire [7:1] vme_req = vme_state & vme_mask;
    wire [7:1] req     = sys_req | vme_req;

    always_comb begin
        ipl = 3'd0;
        for (int l = 1; l <= 7; l++)
            if (req[l]) ipl = 3'(l);
    end

    assign vme_irq3_out = vme_int && sys_mask[3];

    // the acknowledge: the system source of a level first, then for 5 and
    // 6 the board's own device, then the VMEbus (HRM p.29 note 1)
    always_comb begin
        avec = 1'b0; iack5 = 1'b0; iack6 = 1'b0; vme_iack = 1'b0;
        if (iack) begin
            if (iack_lvl == 3'd0)
                ;
            else if (sys_req[iack_lvl])
                avec = 1'b1;
            else if (iack_lvl == 3'd5 && scc_irq && vme_mask[5])
                iack5 = 1'b1;
            else if (iack_lvl == 3'd6 && mfp_irq && vme_mask[6])
                iack6 = 1'b1;
            else
                vme_iack = 1'b1;
        end
    end

    // ---------------------------------------------------------------
    // bus error: the rules above at once, the bus timer otherwise

    logic [$clog2(BUS_TIMEOUT+1)-1:0] bt;
    always_ff @(posedge clk) begin
        if (rst || !as || done || scu_ack || iack)
            bt <= '0;
        else if (tick && bt != BUS_TIMEOUT[$bits(bt)-1:0])
            bt <= bt + 1'b1;
    end
    assign berr = as && (prot || (!done && !scu_ack && bt == BUS_TIMEOUT[$bits(bt)-1:0]));
endmodule

`default_nettype wire
