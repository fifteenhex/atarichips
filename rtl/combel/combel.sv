// combel.sv - the Atari Falcon030's COMBEL: the 68030's address decode for
// the Falcon's 24-bit bus, the bus timer, the interrupt priority logic,
// and the registers it keeps itself -- the monitor/memory configuration
// at $FF8006, bus control at $FF8007, the ST memory configuration byte at
// $FF8001, and the enhanced joystick ports with the configuration
// switches at $FF9200-$FF9223.
//
// WHAT A DOCUMENT SAYS (Falcon030 Developer Documentation, 25 Jan 1993;
// doc/combel.md keys each fact): the expansion bus carries A23-A1 only and
// the Falcon synthesises the 68000-style strobes (HRG .8); the expansion
// port's memory window $F10000-$F9FFFF (HRG .11); EINT1 and EINT3 are
// level 1 and level 3 interrupts "decoded and prioritized by custom
// logic", MFP_IEI/MFP_INT put an expansion device AHEAD of the MFP and
// the DSP in the level 6 chain, IACK with LDS takes its vector (HRG .9);
// CPUCLK is 8 MHz at reset, 16 MHz once TOS sets it (HRG .10); the
// monitor sense pins M1/M0 "are read by the operating system to determine
// the type of monitor" (HRG .14-.15: 00 mono, 01 ST colour, 10 VGA, 11
// TV); the joystick/keypad matrix and the paddle and light gun registers
// at $FF9200-$FF9222 (Joystick .1-.2); the bus masters' priority CPU,
// expansion, DMA, sound record, sound playback, BLITTER (HRG .8).
//
// WHAT ONLY HATARI SAYS, so UNVERIFIED: that COMBEL is where the decode
// lives at all (Atari never said which chip does what); $FF8006's bit
// layout (memory size in bits 5, 4 and 1, the monitor in bits 7-6) --
// though EmuTOS's own memory sizing reads it the same way; $FF8007's bits
// (6 the warm-start flag that only a power-on clears, 5 STE bus emulation,
// 2 the BLITTER's clock, 0 the CPU's); the switches' value $BF at
// $FF9200's high byte; which I/O addresses answer and which bus-error
// (Hatari's I/O table); that VBL and HBL are autovectored at 4 and 2 as
// on the ST; the bus timer's length.
//
// THE BUS is reduced to one decoded access, as atarichips' TT GLUE has
// it: `as` high for the whole cycle with a, fc and rw valid; the chip
// selects are combinational; `done` is any acknowledge from the selected
// device; without one the bus timer ends the cycle with `berr`. A31-A24
// are not decoded: the Falcon's bus is 24 bits (HRG .8), so every 16 MiB
// of the 68030's space is the same.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module combel #(
    parameter int BUS_TIMEOUT = 32     // ticks of `tick`; UNVERIFIED
) (
    input  var logic        clk,
    input  var logic        rst,        // reset: the RESET line
    input  var logic        por,        // power-on only (clears $FF8007's warm-start bit)
    input  var logic        tick,       // the bus timer's time base

    // straps: $FF8006 (the monitor sense and the memory/bus configuration)
    input  var logic [7:0]  cfg,
    // the switches ($FF9200's high byte) and the joystick ports' inputs
    input  var logic [7:0]  switches,
    input  var logic [7:0]  joy_fire,   // $FF9200's low byte (active low)
    input  var logic [15:0] joy_in,     // $FF9202 (active low)

    // the 68030's cycle
    input  var logic        as,
    input  var logic [31:0] a,
    input  var logic [2:0]  fc,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,
    input  var logic        done,
    output var logic        own_ack,    // one of COMBEL's own registers answered
    output var logic        berr,

    // decode
    output var logic        cs_ram,     // ST RAM $000008-$DFFFFF
    output var logic        cs_rom,     // the ROM $E00000-$EFFFFF, and its first 8 bytes at 0
    output var logic        cs_ide,     // $F00000-$F0003F
    output var logic        cs_exp,     // the expansion window $F10000-$F9FFFF
    output var logic        cs_cart,    // $FA0000-$FBFFFF
    output var logic        cs_videl,   // $FF8200-$FF82C3
    output var logic        cs_pal,     // $FF9800-$FF9BFF
    output var logic        cs_stdma,   // $FF8604-$FF860F
    output var logic        cs_psg,     // $FF8800-$FF8803
    output var logic        cs_sdma,    // $FF8900-$FF8943
    output var logic        cs_rtc,     // $FF8960-$FF8963
    output var logic        cs_blit,    // $FF8A00-$FF8A3F
    output var logic        cs_scc,     // $FF8C80-$FF8C87
    output var logic        cs_dsp,     // $FFA200-$FFA207
    output var logic        cs_mfp,     // $FFFA00-$FFFA2F
    output var logic        cs_acia_kbd,// $FFFC00-$FFFC03
    output var logic        cs_acia_midi,// $FFFC04-$FFFC07
    output var logic        cs_void,    // answers, reads $FF, drops writes (Hatari's "no bus error here")
    output var logic        cs_fpu,     // CPU space, coprocessor 1

    // $FF8007
    output var logic [7:0]  busctl,

    // interrupts
    input  var logic        hbl,        // a pulse (VIDEL)
    input  var logic        vbl,        // a pulse (VIDEL)
    input  var logic        eint1,      // expansion, active high (HRG .9)
    input  var logic        eint3,
    input  var logic        scc_irq,
    input  var logic        mfp_irq,    // the MFP and the DSP (level 6)
    input  var logic        exp_irq6,   // the expansion's MFP_INT
    output var logic [2:0]  ipl,
    input  var logic        iack,
    input  var logic [2:0]  iack_lvl,
    output var logic        avec,
    output var logic        iack5,      // the SCC
    output var logic        iack6,      // the MFP chain
    output var logic        iack6_exp   // the expansion, ahead of the MFP (HRG .9)
);
    // ---------------------------------------------------------------
    // decode

    wire        cpusp = fc == 3'd7;
    wire [23:0] o     = a[23:0];
    wire        io    = o[23:15] == 9'h1ff;          // $FF8000-$FFFFFF
    wire [15:0] r     = o[15:0];                     // $FFxxxx

    logic own;   // COMBEL's registers
    always_comb begin
        cs_ram = 1'b0; cs_rom = 1'b0; cs_ide = 1'b0; cs_exp = 1'b0; cs_cart = 1'b0;
        cs_videl = 1'b0; cs_pal = 1'b0; cs_stdma = 1'b0; cs_psg = 1'b0; cs_sdma = 1'b0;
        cs_rtc = 1'b0; cs_blit = 1'b0; cs_scc = 1'b0; cs_dsp = 1'b0; cs_mfp = 1'b0;
        cs_acia_kbd = 1'b0; cs_acia_midi = 1'b0; cs_void = 1'b0; cs_fpu = 1'b0; own = 1'b0;
        if (cpusp)
            cs_fpu = a[19:16] == 4'b0010 && a[15:13] == 3'b001;
        else if (o < 24'h000008)                     cs_rom = 1'b1;
        else if (o < 24'he00000)                     cs_ram = 1'b1;
        else if (o < 24'hf00000)                     cs_rom = 1'b1;
        else if (o < 24'hf00040)                     cs_ide = 1'b1;
        else if (o >= 24'hf10000 && o < 24'hfa0000)  cs_exp = 1'b1;
        else if (o >= 24'hfa0000 && o < 24'hfc0000)  cs_cart = 1'b1;
        else if (io) begin
            // Hatari's Falcon I/O table: who answers where (unverified)
            if (r == 16'h8000 || r == 16'h8001)              own = 1'b1;
            if (r == 16'h8006 || r == 16'h8007)              own = 1'b1;
            if (r == 16'h800c || r == 16'h800d)              cs_void = 1'b1;
            if (r >= 16'h8200 && r <= 16'h82c3)              cs_videl = 1'b1;
            if (r >= 16'h8604 && r <= 16'h860f)              cs_stdma = 1'b1;
            if (r >= 16'h8800 && r <= 16'h8803)              cs_psg = 1'b1;
            if (r >= 16'h8900 && r <= 16'h8943)              cs_sdma = 1'b1;
            if (r >= 16'h8960 && r <= 16'h8963)              cs_rtc = 1'b1;
            if (r >= 16'h8a00 && r <= 16'h8a3f)              cs_blit = 1'b1;
            if (r >= 16'h8c80 && r <= 16'h8c87)              cs_scc = 1'b1;
            if (r >= 16'h9200 && r <= 16'h9203)              own = 1'b1;
            if (r >= 16'h9210 && r <= 16'h9217)              own = 1'b1;
            if (r >= 16'h9220 && r <= 16'h9223)              own = 1'b1;
            if (r >= 16'h9800 && r <= 16'h9bff)              cs_pal = 1'b1;
            if (r >= 16'ha200 && r <= 16'ha207)              cs_dsp = 1'b1;
            if (r >= 16'hfa00 && r <= 16'hfa2f)              cs_mfp = 1'b1;
            if (r >= 16'hfc00 && r <= 16'hfc03)              cs_acia_kbd = 1'b1;
            if (r >= 16'hfc04 && r <= 16'hfc07)              cs_acia_midi = 1'b1;
            if (r == 16'hff82 || r == 16'hff83)              cs_void = 1'b1;
        end
    end

    // ---------------------------------------------------------------
    // COMBEL's own registers

    logic [7:0]  mmucfg;         // $FF8001
    logic [15:0] joy_out;        // $FF9202 written (the matrix's select lines)
    logic [7:0]  pad [4];        // $FF9211/13/15/17: the paddles (no paddles: $FF... read)
    logic [15:0] pen [2];        // $FF9220/22: the light gun
    wire  acc = as && own;
    assign own_ack = acc;

    always_ff @(posedge clk) begin
        if (rst) begin
            mmucfg <= 8'h00; joy_out <= 16'hffff;
            // CPUCLK is 8 MHz at reset (HRG .10): bit 0 clear; bit 6, the
            // warm-start flag, only a power-on clears (Hatari)
            busctl[5:0] <= 6'h00; busctl[7] <= 1'b0;
            if (por) busctl[6] <= 1'b0;
            for (int i = 0; i < 4; i++) pad[i] <= 8'hff;
            pen[0] <= 16'h0000; pen[1] <= 16'h0000;
        end else if (acc && !rw) begin
            if (r[15:1] == 15'h4000 && lds) mmucfg <= din[7:0];          // $8001
            if (r[15:1] == 15'h4003 && lds) busctl <= din[7:0];          // $8007
            if (r[15:1] == 15'h4901) begin                               // $9202
                if (uds) joy_out[15:8] <= din[15:8];
                if (lds) joy_out[7:0]  <= din[7:0];
            end
        end
    end

    always_comb begin
        dout_oe = acc && rw;
        dout = 16'h0000;
        unique case (r[15:1])
            15'h4000: dout = {8'h00, mmucfg};                // $8000/$8001
            15'h4003: dout = {cfg, busctl};                  // $8006/$8007
            15'h4900: dout = {switches, joy_fire};           // $9200: the switches, the fire buttons
            15'h4901: dout = joy_in;                         // $9202: the joysticks
            15'h4908: dout = {8'h00, pad[0]};                // $9211
            15'h4909: dout = {8'h00, pad[1]};                // $9213
            15'h490a: dout = {8'h00, pad[2]};                // $9215
            15'h490b: dout = {8'h00, pad[3]};                // $9217
            15'h4910: dout = pen[0];                         // $9220
            15'h4911: dout = pen[1];                         // $9222
            default:  dout = 16'h0000;
        endcase
    end

    // ---------------------------------------------------------------
    // interrupts: HBL at 2 and VBL at 4 latched on their pulse and cleared
    // by their acknowledge (the ST's rule; unverified for the Falcon),
    // EINT1 and EINT3 levels (HRG .9), the SCC at 5, the level 6 chain

    logic hbl_lat, vbl_lat;
    always_ff @(posedge clk)
        if (rst) begin hbl_lat <= 1'b0; vbl_lat <= 1'b0; end
        else begin
            if (hbl) hbl_lat <= 1'b1;
            if (vbl) vbl_lat <= 1'b1;
            if (iack && avec && iack_lvl == 3'd2) hbl_lat <= 1'b0;
            if (iack && avec && iack_lvl == 3'd4) vbl_lat <= 1'b0;
        end

    wire [7:1] req = {1'b0, mfp_irq || exp_irq6, scc_irq, vbl_lat, eint3, hbl_lat, eint1};
    always_comb begin
        ipl = 3'd0;
        for (int l = 1; l <= 7; l++)
            if (req[l]) ipl = 3'(l);
    end

    always_comb begin
        avec = 1'b0; iack5 = 1'b0; iack6 = 1'b0; iack6_exp = 1'b0;
        if (iack) begin
            unique case (iack_lvl)
                3'd1, 3'd2, 3'd3, 3'd4: avec = req[iack_lvl];
                3'd5: iack5 = 1'b1;
                3'd6: if (exp_irq6) iack6_exp = 1'b1; else iack6 = 1'b1;
                default: ;
            endcase
        end
    end

    // ---------------------------------------------------------------
    // bus error: the bus timer

    logic [$clog2(BUS_TIMEOUT+1)-1:0] bt;
    always_ff @(posedge clk) begin
        if (rst || !as || done || own_ack || iack)
            bt <= '0;
        else if (tick && bt != BUS_TIMEOUT[$bits(bt)-1:0])
            bt <= bt + 1'b1;
    end
    assign berr = as && !done && !own_ack && bt == BUS_TIMEOUT[$bits(bt)-1:0];

    wire _unused = &{1'b0, joy_out, a[31:24], 1'b0};
endmodule

`default_nettype wire
