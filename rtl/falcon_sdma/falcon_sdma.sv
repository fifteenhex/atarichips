// falcon_sdma.sv - the Atari Falcon030's sound subsystem chip: the two
// sound DMA channels (playback and record, a 32-byte FIFO each) and the
// connection matrix between the four sources (DMA playback, DSP transmit,
// external input, the codec's ADC) and the four receivers (DMA record, DSP
// receive, external output, the codec's DAC), with the codec's adder,
// gain and attenuation, the sample-rate prescaler and the three general
// purpose bits of the DSP connector.
//
// WHAT A DOCUMENT SAYS (Falcon030 Developer Documentation, 25 Jan 1993:
// its Hardware Reference Guide v2.1 "DSP and Audio Subsystem", Hardware
// .17-.33 = HRG, and its XBIOS "Sound Documentation", Sound .1-.10 = SND;
// doc/falcon_sdma.md keys every fact):
//   * four sources, four receivers, a 4x4 matrix: each receiver takes ONE
//     source, a source may feed several receivers (HRG .20, the drawing);
//     the DAC is fed through an adder of the ADC and the matrix (HRG .20;
//     SND .3 ADDERIN: bit 0 the ADC, bit 1 the matrix);
//   * every source selects a master clock: 25.175 MHz, 32 MHz or the
//     external clock (HRG .20-.21); the sample rate is the clock / 256 /
//     (prescale + 1), prescale 1..11; 0 selects the STE-compatible rates
//     of the sound mode register; 12 and up mute (SND .7, .10);
//   * eight 16-bit slots a sample period (HRG .21): up to four stereo
//     tracks; DMA playback plays 1-4 tracks, record records 1-4, the DAC
//     monitors one (SND .4-.5);
//   * 8-bit stereo, 16-bit stereo, 8-bit mono (SND .4);
//   * each DMA channel has a 32-byte FIFO; record writes memory when it is
//     half full (HRG .23-.24); the buffers play or record once or repeat
//     (SND .5 buffoper);
//   * the frame-end interrupt can come from timer A or the MFP's I7, from
//     play, record or both (SND .5 setinterrupt);
//   * ADC input per channel: microphone or the PSG (SND .3 ADCINPUT); gain
//     in +1.5 dB steps, attenuation in -1.5 dB steps, four bits a channel
//     (SND .2);
//   * the GPIO: three bits, direction and data (SND .6, HRG .27).
// WHAT ONLY HATARI SAYS, so UNVERIFIED (falcon/crossbar.c, ioMemTabFalcon.c):
// the REGISTER ADDRESSES AND BIT POSITIONS -- Atari documented the XBIOS
// calls, not the chip -- the SNDINT/SOUNDINT polarity (low while a channel
// runs, a short high at a repeating frame's end), the loop bit latched at
// start, the microwire stand-in at $FF8922/$FF8924, and the codec status
// register's reset value. doc/falcon_sdma.md has the list.
//
// GAPS: no DSP (its transmit source is silent and its receive is a sink),
// nothing on the external port (its clock never ticks: a source on it is
// silent), handshake mode is accepted and behaves as continuous mode, and
// the codec is ideal (no filter, no converter noise).
//
// The register window is $FF8900-$FF8943, word addressed: a[6:1] is the
// word index, uds/lds the bytes, one strobe (cs) a piece, as the other
// atarichips chips. Clock enables come from outside: t25 and t32 are the
// 25.175 MHz and 32 MHz masters divided by 256 (98.34 kHz, 125 kHz), tste
// the STE-compatible 50 kHz rate.
//
// SPDX-License-Identifier: GPL-2.0-or-later

`default_nettype none

module falcon_sdma #(
    parameter int MW_CLOCKS = 8          // the microwire mask's restore delay (Hatari: 8 cycles)
) (
    input  var logic        clk,
    input  var logic        rst,
    input  var logic        t25,         // 25.175 MHz / 256
    input  var logic        t32,         // 32 MHz / 256
    input  var logic        tste,        // 50.066 kHz (the STE rates' base)

    // ---- registers $FF8900-$FF8943 ----
    input  var logic        cs,
    input  var logic        rw,
    input  var logic        uds,
    input  var logic        lds,
    input  var logic [6:1]  a,
    input  var logic [15:0] din,
    output var logic [15:0] dout,
    output var logic        dout_oe,

    // ---- the codec's analogue side ----
    input  var logic signed [15:0] psg_l,     // the PSG, as the ADC sees it
    input  var logic signed [15:0] psg_r,
    input  var logic signed [15:0] mic_l,     // the microphone jack
    input  var logic signed [15:0] mic_r,
    output var logic signed [15:0] dac_l,     // what the DAC converts
    output var logic signed [15:0] dac_r,
    output var logic        dac_tog,          // toggles at every DAC sample

    // ---- interrupt lines (high = idle) ----
    output var logic        sndint,           // MFP GPIP7
    output var logic        soundint,         // MFP timer A input

    // ---- the DSP connector's general purpose bits ----
    input  var logic [2:0]  gpio_in,
    output var logic [2:0]  gpio_out,
    output var logic [2:0]  gpio_oe,

    // ---- the playback channel's reads: aligned longwords ----
    output var logic        p_req,
    output var logic [23:2] p_addr,
    input  var logic        p_ack,
    input  var logic [31:0] p_rdata,

    // ---- the record channel's writes: words ----
    output var logic        r_req,
    output var logic [23:1] r_addr,
    output var logic [15:0] r_wdata,
    input  var logic        r_ack,

    // ---- for a testbench or a host ----
    output var logic        play_run,
    output var logic        rec_run
);
    // =====================================================================
    // Registers
    // =====================================================================
    logic [3:0]  ie;              // $8900: 0 play->I7, 1 rec->I7, 2 play->TA, 3 rec->TA
    logic        pe, pr, re, rr, sel;   // $8901: play/rec enable/repeat, register select
    logic [23:1] pstart, pend, rstart, rend;
    logic [23:0] pcnt_w, rcnt_w;  // the count registers as written (Hatari: stored)
    logic [1:0]  ptracks, montrack, rtracks;
    logic [1:0]  ste_rate;
    logic        m16, mono;
    logic [15:0] srcctl, dstctl;
    logic [7:0]  extdiv;
    logic [3:0]  presc;
    logic [1:0]  adderin, adcin;
    logic [7:0]  gain;
    logic [15:0] atten;
    logic [15:0] codec_st;
    logic [2:0]  gp_dir, gp_dat;
    logic [15:0] mw_mask;
    logic [$clog2(MW_CLOCKS + 1)-1:0] mw_t;

    wire wr = cs && !rw;
    wire [5:0] w = a[6:1];
    // the latched frame start/end of the running channels
    logic [23:1] p_lstart, p_lend, r_lstart, r_lend;
    logic        p_lrep, r_lrep;
    logic [23:0] pptr, rptr;      // the fetch / write pointers

    // =====================================================================
    // Sample clocks
    // =====================================================================
    // the prescaled 25.175 and 32 MHz rates and the STE-compatible one
    logic [3:0] c25, c32;
    logic [2:0] cste;
    logic       s25, s32, sste;
    wire        mute = presc >= 4'd12;
    always_ff @(posedge clk) begin
        s25 <= 1'b0; s32 <= 1'b0; sste <= 1'b0;
        if (rst) begin
            c25 <= '0; c32 <= '0; cste <= '0;
        end else begin
            if (t25) begin
                if (c25 >= presc) begin c25 <= '0; s25 <= !mute; end
                else c25 <= c25 + 4'd1;
            end
            if (t32) begin
                if (c32 >= presc) begin c32 <= '0; s32 <= !mute; end
                else c32 <= c32 + 4'd1;
            end
            // STE: 50 kHz, 25, 12.5, 6.25 for ste_rate 3, 2, 1, 0
            if (tste) begin
                cste <= cste + 3'd1;
                sste <= (3'(cste + 3'd1) & (3'b111 >> ste_rate)) == 3'd0;
            end
        end
    end
    // a source's strobe: its clock select is bits [4s+2:4s+1] of the source
    // controller; 0 the 25.175 MHz clock, 1 the external clock (nothing
    // there), 2 the 32 MHz clock. Prescale 0 is the STE mode: every source
    // at the STE rate (the 25.175 MHz clock's, HRG .21).
    function automatic logic src_tick(input logic [1:0] csel, input logic p0,
                                      input logic a25, input logic a32, input logic aste);
        src_tick = p0 ? aste : (csel == 2'd0) ? a25 : (csel == 2'd2) ? a32 : 1'b0;
    endfunction
    wire p0 = presc == 4'd0;
    wire st_play = src_tick(srcctl[2:1],   p0, s25, s32, sste);
    wire st_dsp  = src_tick(srcctl[6:5],   p0, s25, s32, sste);
    wire st_ext  = src_tick(srcctl[10:9],  p0, s25, s32, sste);
    wire st_adc  = src_tick(srcctl[14:13], p0, s25, s32, sste);

    // =====================================================================
    // The playback channel: FIFO, fetch, and the frame it plays
    // =====================================================================
    logic [7:0]  pf [32];
    logic [4:0]  pf_h;           // head
    logic [5:0]  pf_n;           // bytes held
    logic        pfetch;         // a read is out
    logic [1:0]  pskip;          // bytes of the next longword before the start
    logic        pend_hit;       // the fetch reached the frame's end
    logic [3:0]  p_idle;         // the short idle pulse at a repeat
    // bytes a frame takes from the FIFO: tracks x 2 channels x (1 or 2)
    wire  [4:0]  pf_need = mono ? (m16 ? 5'd2 : 5'd1)
                                : (5'({3'd0, ptracks} + 5'd1) << (m16 ? 2 : 1));
    // the frame being played: eight 16-bit slots (four stereo tracks)
    logic signed [15:0] pslot [8];
    // a playback frame is taken at the source's strobe when the FIFO holds
    // it (an underrun plays the last frame again: unverified)
    wire  tp_take = st_play && play_run && pf_n >= 6'(pf_need);

    wire p_fetch_ok = play_run && !pend_hit && !pfetch && pf_n <= 6'd28;
    assign p_req  = pfetch;
    always_comb p_addr = pptr[23:2];

    // =====================================================================
    // The ADC
    // =====================================================================
    // gain: +1.5 dB a step (SND .2); g = 10^(1.5 s / 20) in Q12, s = 0..15
    function automatic logic [15:0] gain_q12(input logic [3:0] s);
        unique case (s)
            4'd0:  gain_q12 = 16'd4096;  4'd1:  gain_q12 = 16'd4868;  4'd2:  gain_q12 = 16'd5786;
            4'd3:  gain_q12 = 16'd6876;  4'd4:  gain_q12 = 16'd8173;  4'd5:  gain_q12 = 16'd9713;
            4'd6:  gain_q12 = 16'd11544; 4'd7:  gain_q12 = 16'd13720; 4'd8:  gain_q12 = 16'd16306;
            4'd9:  gain_q12 = 16'd19380; 4'd10: gain_q12 = 16'd23034; 4'd11: gain_q12 = 16'd27375;
            4'd12: gain_q12 = 16'd32536; 4'd13: gain_q12 = 16'd38669; 4'd14: gain_q12 = 16'd45958;
            default: gain_q12 = 16'd54621;
        endcase
    endfunction
    // attenuation: -1.5 dB a step; 10^(-1.5 s / 20) in Q12
    function automatic logic [15:0] att_q12(input logic [3:0] s);
        unique case (s)
            4'd0:  att_q12 = 16'd4096; 4'd1:  att_q12 = 16'd3446; 4'd2:  att_q12 = 16'd2900;
            4'd3:  att_q12 = 16'd2440; 4'd4:  att_q12 = 16'd2053; 4'd5:  att_q12 = 16'd1727;
            4'd6:  att_q12 = 16'd1453; 4'd7:  att_q12 = 16'd1223; 4'd8:  att_q12 = 16'd1029;
            4'd9:  att_q12 = 16'd866;  4'd10: att_q12 = 16'd728;  4'd11: att_q12 = 16'd613;
            4'd12: att_q12 = 16'd516;  4'd13: att_q12 = 16'd434;  4'd14: att_q12 = 16'd365;
            default: att_q12 = 16'd307;
        endcase
    endfunction
    function automatic logic signed [15:0] sat16(input logic signed [33:0] v);
        if (v > 34'sd32767) sat16 = 16'sd32767;
        else if (v < -34'sd32768) sat16 = -16'sd32768;
        else sat16 = v[15:0];
    endfunction
    function automatic logic signed [15:0] scale(input logic signed [15:0] v, input logic [15:0] q12);
        logic signed [33:0] p;
        p = (34'(v) * $signed({2'b00, q12})) >>> 12;
        scale = sat16(p);
    endfunction
    logic signed [15:0] adc_l, adc_r;
    always_ff @(posedge clk)
        if (rst) begin adc_l <= '0; adc_r <= '0; end
        else if (st_adc) begin
            // ADCINPUT bit 1 the left channel, bit 0 the right: 1 the PSG
            adc_l <= scale(adcin[1] ? psg_l : mic_l, gain_q12(gain[7:4]));
            adc_r <= scale(adcin[0] ? psg_r : mic_r, gain_q12(gain[3:0]));
        end

    // =====================================================================
    // The matrix: a receiver's source is a 2-bit field of the destination
    // controller -- 0 DMA playback, 1 DSP transmit, 2 external input, 3 the
    // ADC (Hatari's encoding; SND .7 numbers the sources the same way)
    // =====================================================================
    function automatic logic s_tick(input logic [1:0] s, input logic tp, input logic td,
                                    input logic te, input logic ta);
        unique case (s)
            2'd0: s_tick = tp; 2'd1: s_tick = td; 2'd2: s_tick = te; default: s_tick = ta;
        endcase
    endfunction
    // a source's track t: DMA playback's frame, the ADC's pair, silence
    function automatic logic signed [15:0] s_slot(input logic [1:0] s, input logic [2:0] k,
                                                  input logic [127:0] ps,
                                                  input logic signed [15:0] al,
                                                  input logic signed [15:0] ar);
        unique case (s)
            2'd0: s_slot = ps[16 * k +: 16];
            2'd3: s_slot = (k == 3'd0) ? al : (k == 3'd1) ? ar : 16'sd0;
            default: s_slot = 16'sd0;
        endcase
    endfunction
    // the playback frame's slots as one vector (slot k in [16k+15:16k])
    wire [127:0] pslot_v = {pslot[7], pslot[6], pslot[5], pslot[4], pslot[3], pslot[2], pslot[1], pslot[0]};
    wire [1:0] dac_src = dstctl[14:13];
    wire [1:0] rec_src = dstctl[2:1];
    // a source's frame is ready the clock after its strobe (pslot and the
    // ADC registers are written on the strobe)
    logic tp_d, td_d, te_d, ta_d;
    // (DMA playback has a frame only when its FIFO held one: an underrun
    // gives the receivers nothing rather than a stale or empty frame)
    always_ff @(posedge clk) begin tp_d <= tp_take; td_d <= st_dsp; te_d <= st_ext; ta_d <= st_adc; end

    // ---- the DAC ----
    logic dac_clip_l, dac_clip_r;
    wire  dac_go = (adderin[1] && s_tick(dac_src, tp_d, td_d, te_d, ta_d)) ||
                   (!adderin[1] && adderin[0] && ta_d);
    always_ff @(posedge clk) begin
        dac_clip_l <= 1'b0; dac_clip_r <= 1'b0;
        if (rst) begin
            dac_l <= '0; dac_r <= '0; dac_tog <= 1'b0;
        end else if (dac_go) begin
            logic signed [16:0] sl, sr;
            logic signed [15:0] ml, mr;
            ml = s_slot(dac_src, {montrack, 1'b0}, pslot_v, adc_l, adc_r);
            mr = s_slot(dac_src, {montrack, 1'b1}, pslot_v, adc_l, adc_r);
            sl = (adderin[0] ? 17'(adc_l) : 17'sd0) + (adderin[1] ? 17'(ml) : 17'sd0);
            sr = (adderin[0] ? 17'(adc_r) : 17'sd0) + (adderin[1] ? 17'(mr) : 17'sd0);
            dac_clip_l <= sl > 17'sd32767 || sl < -17'sd32768;
            dac_clip_r <= sr > 17'sd32767 || sr < -17'sd32768;
            dac_l <= scale(sat16(34'(sl)), att_q12(atten[11:8]));
            dac_r <= scale(sat16(34'(sr)), att_q12(atten[7:4]));
            dac_tog <= !dac_tog;
        end
    end

    // =====================================================================
    // The record channel: FIFO and writes
    // =====================================================================
    logic [7:0]  rf [32];
    logic [4:0]  rf_h;
    logic [5:0]  rf_n;
    logic        rwr;            // a write is out
    logic        rend_hit;
    logic [3:0]  r_idle;
    logic        r_over;         // a frame found the FIFO without room (dropped)
    wire  r_go = rec_run && !rend_hit && s_tick(rec_src, tp_d, td_d, te_d, ta_d);
    // bytes a record frame puts in: tracks x 2 x (1 or 2), mono one channel
    wire  [4:0]  rf_put = mono ? (m16 ? 5'd2 : 5'd1)
                               : (5'({3'd0, rtracks} + 5'd1) << (m16 ? 2 : 1));
    assign r_req   = rwr;
    always_comb r_addr = rptr[23:1];
    assign r_wdata = {rf[rf_h], rf[5'(rf_h + 5'd1)]};

    // =====================================================================
    // Everything that changes state
    // =====================================================================
    always_ff @(posedge clk) begin
        if (rst) begin
            ie <= '0; pe <= 1'b0; pr <= 1'b0; re <= 1'b0; rr <= 1'b0; sel <= 1'b0;
            pstart <= '0; pend <= '0; rstart <= '0; rend <= '0; pcnt_w <= '0; rcnt_w <= '0;
            ptracks <= '0; montrack <= '0; rtracks <= '0; ste_rate <= '0; m16 <= 1'b0; mono <= 1'b0;
            srcctl <= '0; dstctl <= '0; extdiv <= '0; presc <= '0;
            adderin <= '0; adcin <= '0; gain <= '0; atten <= '0;
            codec_st <= 16'h0000; gp_dir <= '0; gp_dat <= '0;
            mw_mask <= '0; mw_t <= '0;
            play_run <= 1'b0; rec_run <= 1'b0; p_lrep <= 1'b0; r_lrep <= 1'b0;
            pptr <= '0; rptr <= '0; pf_h <= '0; pf_n <= '0; pfetch <= 1'b0; pskip <= '0;
            pend_hit <= 1'b0; p_idle <= '0; rf_h <= '0; rf_n <= '0; rwr <= 1'b0;
            rend_hit <= 1'b0; r_idle <= '0; r_over <= 1'b0;
            p_lstart <= '0; p_lend <= '0; r_lstart <= '0; r_lend <= '0;
            for (int i = 0; i < 8; i++) pslot[i] <= '0;
        end else begin
            if (p_idle != 4'd0) p_idle <= p_idle - 4'd1;
            if (r_idle != 4'd0) r_idle <= r_idle - 4'd1;
            if (mw_t != '0) begin
                mw_t <= mw_t - 1'b1;
                if (mw_t == 1) mw_mask <= ~mw_mask;
            end
            if (dac_clip_l) codec_st[5] <= 1'b1;
            if (dac_clip_r) codec_st[4] <= 1'b1;

            // ---------------- register writes ----------------
            if (wr) begin
                unique case (w)
                    6'h00: begin
                        if (uds) ie <= din[11:8];
                        if (lds) begin
                            sel <= din[7];
                            pe <= din[0]; re <= din[4];
                            // the repeat bits are latched when a channel
                            // starts (Hatari, measured; unverified)
                            pr <= din[1]; rr <= din[5];
                            if (din[0] && !play_run) begin
                                play_run <= 1'b1; p_lrep <= din[1];
                                p_lstart <= pstart; p_lend <= pend;
                                pptr <= {pstart, 1'b0}; pskip <= {pstart[1], 1'b0};
                                pf_n <= '0; pfetch <= 1'b0; pend_hit <= 1'b0;
                            end else if (!din[0] && play_run) begin
                                play_run <= 1'b0; pfetch <= 1'b0;
                            end
                            if (din[4] && !rec_run) begin
                                rec_run <= 1'b1; r_lrep <= din[5];
                                r_lstart <= rstart; r_lend <= rend;
                                rptr <= {rstart, 1'b0}; rf_n <= '0; rwr <= 1'b0;
                                rend_hit <= 1'b0; r_over <= 1'b0;
                            end else if (!din[4] && rec_run) begin
                                // stopping flushes the FIFO (SND .5)
                                rec_run <= 1'b0; rwr <= 1'b0; rf_n <= '0;
                            end
                        end
                    end
                    // frame start, count, end: the low byte of each word,
                    // the selected channel's (bit 7 of $8901)
                    6'h01: if (lds) begin if (sel) rstart[23:16] <= din[7:0]; else pstart[23:16] <= din[7:0]; end
                    6'h02: if (lds) begin if (sel) rstart[15:8]  <= din[7:0]; else pstart[15:8]  <= din[7:0]; end
                    6'h03: if (lds) begin if (sel) rstart[7:1]   <= din[7:1]; else pstart[7:1]   <= din[7:1]; end
                    6'h04: if (lds) begin if (sel) rcnt_w[23:16] <= din[7:0]; else pcnt_w[23:16] <= din[7:0]; end
                    6'h05: if (lds) begin if (sel) rcnt_w[15:8]  <= din[7:0]; else pcnt_w[15:8]  <= din[7:0]; end
                    6'h06: if (lds) begin if (sel) rcnt_w[7:0]   <= din[7:0]; else pcnt_w[7:0]   <= din[7:0]; end
                    6'h07: if (lds) begin if (sel) rend[23:16]   <= din[7:0]; else pend[23:16]   <= din[7:0]; end
                    6'h08: if (lds) begin if (sel) rend[15:8]    <= din[7:0]; else pend[15:8]    <= din[7:0]; end
                    6'h09: if (lds) begin if (sel) rend[7:1]     <= din[7:1]; else pend[7:1]     <= din[7:1]; end
                    6'h10: begin
                        if (uds) begin ptracks <= din[9:8]; montrack <= din[13:12]; end
                        if (lds) begin ste_rate <= din[1:0]; m16 <= din[6]; mono <= din[7]; end
                    end
                    6'h12: begin
                        // the microwire stand-in: the mask reads inverted,
                        // then its value again (Hatari; unverified)
                        if (uds) mw_mask[15:8] <= ~din[15:8];
                        if (lds) mw_mask[7:0]  <= ~din[7:0];
                        mw_t <= ($bits(mw_t))'(MW_CLOCKS);
                    end
                    6'h18: begin if (uds) srcctl[15:8] <= din[15:8]; if (lds) srcctl[7:0] <= din[7:0]; end
                    6'h19: begin if (uds) dstctl[15:8] <= din[15:8]; if (lds) dstctl[7:0] <= din[7:0]; end
                    6'h1A: begin if (uds) extdiv <= din[15:8]; if (lds) presc <= din[3:0]; end
                    6'h1B: begin if (uds) rtracks <= din[9:8]; if (lds) adderin <= din[1:0]; end
                    6'h1C: begin if (uds) adcin <= din[9:8]; if (lds) gain <= din[7:0]; end
                    6'h1D: begin if (uds) atten[15:8] <= din[15:8]; if (lds) atten[7:0] <= din[7:0]; end
                    6'h1E: begin if (uds) codec_st[15:8] <= din[15:8]; if (lds) codec_st[7:0] <= din[7:0]; end
                    6'h20: if (lds) gp_dir <= din[2:0];
                    6'h21: if (lds) gp_dat <= din[2:0];
                    default: ;
                endcase
            end

            // ---------------- playback: the fetch ----------------
            if (p_fetch_ok) pfetch <= 1'b1;
            if (pfetch && p_ack && play_run) begin
                // push the longword's bytes from pskip, up to the end
                logic [5:0] n;
                logic [2:0] first, last;
                first = 3'(pskip);
                // bytes up to the frame end (exclusive), within this longword
                last = ({p_lend, 1'b0} - {pptr[23:2], 2'b00} >= 24'd4) ? 3'd4
                     : 3'({p_lend, 1'b0} - {pptr[23:2], 2'b00});
                n = 6'(last) - 6'(first);
                for (int k = 0; k < 4; k++)
                    if (k >= first && k < last)
                        pf[5'(pf_h + 5'(pf_n) + 5'(k - first))] <= p_rdata[31 - 8 * k -: 8];
                pf_n <= pf_n + n - ((tp_take) ? 6'(pf_need) : 6'd0);
                pskip <= '0;
                pfetch <= 1'b0;
                pptr <= {pptr[23:2] + 22'd1, 2'b00};
                if ({pptr[23:2] + 22'd1, 2'b00} >= {p_lend, 1'b0}) begin
                    pptr <= {p_lend, 1'b0};
                    if (p_lrep) begin
                        // the frame starts again; the FIFO plays on
                        pptr <= {pstart, 1'b0}; pskip <= {pstart[1], 1'b0};
                        p_lstart <= pstart; p_lend <= pend;
                        p_idle <= 4'd15;
                    end else
                        pend_hit <= 1'b1;
                end
            end else if (tp_take)
                pf_n <= pf_n - 6'(pf_need);
            // a played frame: the slots from the FIFO's head
            if (tp_take) begin
                for (int t = 0; t < 8; t++) begin
                    logic [4:0] o;
                    if (mono) begin
                        // one sample, both channels of track 0
                        o = 5'd0;
                        pslot[t] <= (t < 2) ? (m16 ? {pf[pf_h], pf[5'(pf_h + 5'd1)]} : {pf[pf_h], 8'h00}) : 16'sd0;
                    end else begin
                        o = m16 ? 5'(2 * t) : 5'(t);
                        pslot[t] <= (t < 2 * (int'(ptracks) + 1))
                                  ? (m16 ? {pf[5'(pf_h + o)], pf[5'(pf_h + o + 5'd1)]} : {pf[5'(pf_h + o)], 8'h00})
                                  : 16'sd0;
                    end
                end
                pf_h <= pf_h + pf_need;
            end
            // the frame end reached and the FIFO played out: stop, and the
            // enable bit reads 0 (Hatari; the XBIOS's buffoper reads it)
            if (play_run && pend_hit && !pfetch && pf_n < 6'(pf_need) && !tp_take) begin
                play_run <= 1'b0; pe <= 1'b0;
            end

            // ---------------- record ----------------
            if (r_go) begin
                if (rf_n + 6'(rf_put) <= 6'd32) begin
                    for (int t = 0; t < 8; t++) begin
                        logic signed [15:0] v;
                        v = s_slot(rec_src, 3'(mono ? 0 : t), pslot_v, adc_l, adc_r);
                        if (m16) begin
                            if (5'(2 * t) < rf_put) begin
                                rf[5'(rf_h + 5'(rf_n) + 5'(2 * t))]     <= v[15:8];
                                rf[5'(rf_h + 5'(rf_n) + 5'(2 * t + 1))] <= v[7:0];
                            end
                        end else if (5'(t) < rf_put)
                            rf[5'(rf_h + 5'(rf_n) + 5'(t))] <= v[15:8];
                    end
                end else
                    r_over <= 1'b1;
            end
            // a word written: two bytes out of the FIFO
            if (rwr && r_ack) begin
                rwr <= 1'b0;
                rf_h <= rf_h + 5'd2;
                rptr <= rptr + 24'd2;
                if (rptr + 24'd2 >= {r_lend, 1'b0}) begin
                    if (r_lrep) begin
                        rptr <= {rstart, 1'b0}; r_lstart <= rstart; r_lend <= rend;
                        r_idle <= 4'd15;
                    end else begin
                        rend_hit <= 1'b1; rec_run <= 1'b0; re <= 1'b0;
                    end
                end
            end
            rf_n <= rf_n + ((r_go && rf_n + 6'(rf_put) <= 6'd32) ? 6'(rf_put) : 6'd0)
                         - ((rwr && r_ack) ? 6'd2 : 6'd0);
            // a word out as soon as the FIFO holds one. HRG .23 has the
            // channel write when the FIFO is half full; the bytes and the
            // addresses are the same, only the moment differs.
            if (rec_run && !rwr && !rend_hit && rf_n >= 6'd2 && !(rwr && r_ack))
                rwr <= 1'b1;
        end
    end

    // the interrupt lines: low while a channel that feeds them runs
    wire p_act = play_run && p_idle == 4'd0;
    wire r_act = rec_run  && r_idle == 4'd0;
    always_ff @(posedge clk)
        if (rst) begin sndint <= 1'b1; soundint <= 1'b1; end
        else begin
            sndint   <= !((ie[0] && p_act) || (ie[1] && r_act));
            soundint <= !((ie[2] && p_act) || (ie[3] && r_act));
        end

    assign gpio_out = gp_dat;
    assign gpio_oe  = gp_dir;

    // =====================================================================
    // Reads
    // =====================================================================
    wire [23:0] cur_cnt = sel ? rptr : pptr;
    always_comb begin
        dout = 16'h0000;
        dout_oe = cs && rw;
        unique case (w)
            6'h00: dout = {4'h0, ie, sel, 1'b0, rr, re, 2'b00, pr, pe};
            6'h01: dout = {8'h00, sel ? rstart[23:16] : pstart[23:16]};
            6'h02: dout = {8'h00, sel ? rstart[15:8]  : pstart[15:8]};
            6'h03: dout = {8'h00, sel ? {rstart[7:1], 1'b0} : {pstart[7:1], 1'b0}};
            6'h04: dout = {8'h00, cur_cnt[23:16]};
            6'h05: dout = {8'h00, cur_cnt[15:8]};
            6'h06: dout = {8'h00, cur_cnt[7:0]};
            6'h07: dout = {8'h00, sel ? rend[23:16] : pend[23:16]};
            6'h08: dout = {8'h00, sel ? rend[15:8]  : pend[15:8]};
            6'h09: dout = {8'h00, sel ? {rend[7:1], 1'b0} : {pend[7:1], 1'b0}};
            6'h10: dout = {2'b00, montrack, 2'b00, ptracks, mono, m16, 4'b0000, ste_rate};
            6'h11: dout = 16'h0000;                 // microwire data reads 0
            6'h12: dout = mw_mask;
            6'h18: dout = srcctl;
            6'h19: dout = dstctl;
            6'h1A: dout = {extdiv, 4'h0, presc};
            6'h1B: dout = {6'd0, rtracks, 6'd0, adderin};
            6'h1C: dout = {6'd0, adcin, gain};
            6'h1D: dout = atten;
            6'h1E: dout = codec_st;
            6'h20: dout = {13'd0, gp_dir};
            6'h21: dout = {13'd0, (gp_dir & gp_dat) | (~gp_dir & gpio_in)};
            default: dout = 16'h0000;
        endcase
    end

    wire _unused = &{1'b0, pcnt_w, rcnt_w, p_lstart, r_lstart, pr, rr, r_over, dstctl[15], dstctl[12:3],
                     dstctl[0], srcctl[15], srcctl[12:7], srcctl[4:3], srcctl[0], 1'b0};
endmodule

`default_nettype wire
