// tb_falcon_sdma.cpp - the Falcon030's sound subsystem chip (falcon_sdma),
// checked against the Falcon030 Developer Documentation (25 Jan 1993):
// its Hardware Reference Guide's "DSP and Audio Subsystem" (HRG, page
// numbers Hardware .NN) and its XBIOS "Sound Documentation" (SND .NN).
// What those say -- the matrix, the clocks and the prescaler's arithmetic,
// the formats, tracks and monitor track, the adder, gain and attenuation
// in 1.5 dB steps, one-shot and repeat, the interrupt sources -- is what
// is checked. WHERE each register lives and which bit is which is only in
// Hatari (falcon/crossbar.c); those checks are marked [H] and are
// UNVERIFIED, as doc/falcon_sdma.md says.
//
//     make check-falcon_sdma
//
// The clock enables are the testbench's: t25 every T25 clocks, t32 every
// T32, tste every TSTE. A sample period is then (prescale + 1) x T25
// clocks on the 25.175 MHz clock, as SND .7 has it (clock / 256 / divisor;
// t25 is already the clock / 256).
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vfalcon_sdma.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <vector>

static Vfalcon_sdma *top;
static int fails, checks;
static uint64_t clocks;

static void ck(const char *w, bool ok) {
    checks++;
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckv(const char *w, long got, long want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %lx want %lx\n", w, got, want); fails++; }
}

// ---- clock enables ------------------------------------------------------------
static const int T25 = 10, T32 = 8, TSTE = 20;

// ---- memory: big-endian bytes, answered after a delay ---------------------------
static std::vector<uint8_t> mem(1 << 16);
static int pwait, rwait;
static int MEMDELAY = 2;
static long preads, rwrites;
static void mem_drive() {
    top->p_ack = 0; top->r_ack = 0;
    if (top->p_req) {
        if (pwait++ >= MEMDELAY) {
            pwait = 0;
            uint32_t a = ((uint32_t)top->p_addr << 2) & (mem.size() - 1);
            top->p_rdata = (uint32_t)mem[a] << 24 | mem[a + 1] << 16 | mem[a + 2] << 8 | mem[a + 3];
            top->p_ack = 1; preads++;
        }
    } else pwait = 0;
    if (top->r_req) {
        if (rwait++ >= MEMDELAY) {
            rwait = 0;
            uint32_t a = ((uint32_t)top->r_addr << 1) & (mem.size() - 1);
            mem[a] = top->r_wdata >> 8; mem[a + 1] = top->r_wdata & 0xff;
            top->r_ack = 1; rwrites++;
        }
    } else rwait = 0;
}

// ---- the DAC's samples ------------------------------------------------------------
struct samp { int16_t l, r; uint64_t at; };
static std::vector<samp> dac;
static bool dac_prev;
static int16_t psg_l, psg_r, psg_step;    // what the ADC sees; psg_step adds per ADC sample
static int sndint_rises, soundint_rises;
static bool snd_prev = true, sound_prev = true;

static void clk1() {
    top->t25 = (clocks % T25) == 0;
    top->t32 = (clocks % T32) == 0;
    top->tste = (clocks % TSTE) == 0;
    top->psg_l = psg_l; top->psg_r = psg_r;
    mem_drive();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    clocks++;
    if (top->dac_tog != dac_prev) {
        dac_prev = top->dac_tog;
        dac.push_back({(int16_t)top->dac_l, (int16_t)top->dac_r, clocks});
    }
    if (top->sndint && !snd_prev) sndint_rises++;
    if (top->soundint && !sound_prev) soundint_rises++;
    snd_prev = top->sndint; sound_prev = top->soundint;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

// ---- registers: $FF8900 + off -------------------------------------------------------
static void wrw(unsigned off, unsigned v) {
    top->cs = 1; top->rw = 0; top->a = off >> 1; top->uds = 1; top->lds = 1; top->din = v;
    clk1();
    top->cs = 0;
}
static void wrb(unsigned off, unsigned v) {
    top->cs = 1; top->rw = 0; top->a = off >> 1;
    top->uds = !(off & 1); top->lds = off & 1; top->din = v * 0x101;
    clk1();
    top->cs = 0;
}
static unsigned rdw(unsigned off) {
    top->cs = 1; top->rw = 1; top->a = off >> 1; top->uds = 1; top->lds = 1;
    top->eval();
    unsigned v = top->dout_oe ? top->dout : 0xdead;
    clk1();
    top->cs = 0;
    return v;
}
static unsigned rdb(unsigned off) { unsigned w = rdw(off & ~1u); return (off & 1) ? (w & 0xff) : (w >> 8); }
static void set_frame(bool rec, uint32_t start, uint32_t end) {
    wrb(0x01, rec ? 0x80 : 0x00);            // select the channel's registers [H]
    wrb(0x03, start >> 16); wrb(0x05, start >> 8); wrb(0x07, start);
    wrb(0x0f, end >> 16);   wrb(0x11, end >> 8);   wrb(0x13, end);
}
// the count of the selected channel; `keep` the enable bits to write back
// with the select bit, so a running channel is not stopped
static uint32_t rd_count(bool rec, unsigned keep = 0) {
    wrb(0x01, (rec ? 0x80 : 0x00) | keep);
    return rdb(0x09) << 16 | rdb(0x0b) << 8 | rdb(0x0d);
}
static void reset() {
    top->rst = 1; run(4); top->rst = 0; run(2);
    dac.clear();
}

// the doc's 1.5 dB steps (SND .2), in the chip's Q12
static long q12(int steps) { return lround(4096.0 * pow(10.0, 1.5 * steps / 20.0)); }
static int16_t scaleq(int16_t v, long q) {
    long p = ((long)v * q) >> 12;     // arithmetic: floor
    if (p > 32767) p = 32767;
    if (p < -32768) p = -32768;
    return (int16_t)p;
}

static uint32_t rnd = 0x12345678;
static uint8_t rb() { rnd = rnd * 1103515245 + 12345; return rnd >> 16; }

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vfalcon_sdma;
    top->gpio_in = 0; top->mic_l = 0; top->mic_r = 0;
    reset();

    printf("registers\n");
    ckv("reset: $8900 control reads 0", rdw(0x00), 0);
    ckv("reset: source controller 0", rdw(0x30), 0);
    wrb(0x00, 0x0f);
    ckv("[H] $8900 holds the four interrupt-source bits", rdb(0x00), 0x0f);
    wrb(0x00, 0x05);
    ckv("[H] $8900 written 5", rdb(0x00), 0x05);
    set_frame(false, 0x123457, 0x23456b);
    set_frame(true, 0x345678, 0x456789);
    wrb(0x01, 0x00);
    ckv("[H] play frame start, low bit dropped", rdb(0x03) << 16 | rdb(0x05) << 8 | rdb(0x07), 0x123456);
    ckv("[H] play frame end, low bit dropped", rdb(0x0f) << 16 | rdb(0x11) << 8 | rdb(0x13), 0x23456a);
    wrb(0x01, 0x80);
    ckv("[H] bit 7 of $8901 selects record's start", rdb(0x03) << 16 | rdb(0x05) << 8 | rdb(0x07), 0x345678);
    ckv("[H] record's end", rdb(0x0f) << 16 | rdb(0x11) << 8 | rdb(0x13), 0x456788);
    ckv("[H] $8901 reads the select bit", rdb(0x01), 0x80);
    wrb(0x20, 0x23);
    wrb(0x21, 0xc2);
    ckv("[H] track control: 4 play tracks (3), monitor track 2", rdb(0x20), 0x23);
    ckv("[H] sound mode: mono, 16-bit, rate 2", rdb(0x21), 0xc2);
    wrw(0x30, 0xa5c3); wrw(0x32, 0x5a3c);
    ckv("[H] source controller", rdw(0x30), 0xa5c3);
    ckv("[H] destination controller", rdw(0x32), 0x5a3c);
    wrw(0x34, 0x7f0b);
    ckv("[H] external divider; internal prescale (4 bits)", rdw(0x34), 0x7f0b);
    wrw(0x36, 0x0203); wrw(0x38, 0x0196); wrw(0x3a, 0x0ab0);
    ckv("[H] record tracks; ADDERIN", rdw(0x36), 0x0203);
    ckv("[H] ADC input; gain LLLLRRRR (SND .2)", rdw(0x38), 0x0196);
    ckv("[H] attenuation XXXXLLLL RRRRXXXX (SND .2)", rdw(0x3a), 0x0ab0);
    // GPIO: direction 1 = output, data written; reads the pins where input (SND .6)
    top->gpio_in = 7;
    wrw(0x40, 5); wrw(0x42, 2);
    ckv("GPIO: outputs drive the data, inputs read the pins", rdw(0x42), 2);
    ckv("GPIO: the pins' drive", top->gpio_out, 2);
    ckv("GPIO: the enables are the direction bits", top->gpio_oe, 5);
    top->gpio_in = 0;
    ckv("GPIO: an input pin low reads 0", rdw(0x42), 0);
    wrw(0x22, 0x1234);
    ckv("[H] microwire data reads 0 on the Falcon", rdw(0x22), 0);
    wrw(0x24, 0x07ff);
    ckv("[H] microwire mask: inverted at first", rdw(0x24), 0xf800);
    run(16);
    ckv("[H] microwire mask: its value again", rdw(0x24), 0x07ff);

    // ---------------------------------------------------------------------------
    printf("playback, 16-bit stereo, 25.175 MHz / 256 / 2, DMA playback -> DAC\n");
    reset();
    for (int i = 0; i < 64; i++) mem[0x1000 + i] = rb();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x40);                 // 16-bit stereo [H]
    wrw(0x34, 0x0001);               // prescale 1: clock / 256 / 2 (SND .7, .10)
    wrw(0x30, 0x0000);               // DMA playback on the 25.175 MHz clock [H]
    wrw(0x32, 0x0000);               // the DAC's source: DMA playback [H]
    wrw(0x36, 0x0002);               // ADDERIN: the matrix only (SND .3)
    wrb(0x00, 0x01);                 // play -> I7 [H]
    wrb(0x01, 0x01);                 // play, once [H]
    run(2);
    ck("SNDINT low while the channel plays [H: polarity]", top->sndint == 0);
    run(T25 * 2 * 20);
    {
        bool ok = dac.size() >= 16;
        for (int i = 0; i < 16 && ok; i++) {
            int16_t l = mem[0x1000 + 4 * i] << 8 | mem[0x1001 + 4 * i];
            int16_t r = mem[0x1002 + 4 * i] << 8 | mem[0x1003 + 4 * i];
            if (dac[i].l != l || dac[i].r != r) { printf("    frame %d: %04x %04x want %04x %04x\n", i, (uint16_t)dac[i].l, (uint16_t)dac[i].r, (uint16_t)l, (uint16_t)r); ok = false; }
        }
        ck("the DAC converts every frame in order, left then right", ok);
        ck("a sample period is (prescale + 1) x the clock / 256", dac.size() >= 3 && dac[2].at - dac[1].at == (uint64_t)(2 * T25));
        ckv("the frame plays once: 16 frames from 64 bytes", dac.size(), 16);
    }
    ckv("[H] the enable bit reads 0 after a frame played once", rdb(0x01) & 1, 0);
    ck("SNDINT high again when the channel stops", top->sndint == 1);
    ckv("the frame count is the end once played", rd_count(false), 0x1040);

    printf("playback from a slow memory\n");
    reset();
    for (int i = 0; i < 16; i++) mem[0x1000 + i] = rb();
    set_frame(false, 0x1000, 0x1010);
    wrb(0x21, 0x40); wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    MEMDELAY = 3 * T25 * 2;                  // a longword takes three frames to come
    wrb(0x01, 0x01);
    run(T25 * 2 * 30);
    MEMDELAY = 2;
    {
        bool ok = dac.size() >= 4;
        for (int i = 0; i < 4 && ok; i++) {
            int16_t l = mem[0x1000 + 4 * i] << 8 | mem[0x1001 + 4 * i];
            if (dac[i].l != l) ok = false;
        }
        ck("an empty FIFO gives the DAC nothing: the first frame converted is the first played", ok);
    }

    printf("playback, repeat\n");
    reset();
    set_frame(false, 0x1000, 0x1010);
    wrb(0x21, 0x40); wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x00, 0x04);                 // play -> timer A [H]
    wrb(0x01, 0x03);                 // play, repeat
    run(2);
    ck("SOUNDINT low while playing (timer A selected)", top->soundint == 0);
    ck("SNDINT stays high (I7 not selected)", top->sndint == 1);
    soundint_rises = 0;
    run(T25 * 2 * 13);
    {
        bool ok = dac.size() >= 12;
        for (int i = 0; i < 12 && ok; i++) {
            int k = i % 4;
            int16_t l = mem[0x1000 + 4 * k] << 8 | mem[0x1001 + 4 * k];
            if (dac[i].l != l) ok = false;
        }
        ck("a repeating frame plays its four frames again and again", ok);
        ck("SOUNDINT pulses idle at every repeat [H]", soundint_rises >= 2);
        ckv("[H] the enable bit stays set", rdb(0x01) & 3, 3);
    }
    {
        uint32_t c = rd_count(false, 0x03);
        ck("the frame count stays within the frame", c >= 0x1000 && c <= 0x1010);
    }
    wrb(0x01, 0x00);
    ck("stopped: SOUNDINT high", (run(2), top->soundint == 1));

    printf("playback, 8-bit stereo and mono, two tracks\n");
    reset();
    set_frame(false, 0x1000, 0x1008);
    wrb(0x21, 0x00); wrw(0x34, 0x0002); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 3 * 6);
    {
        bool ok = dac.size() == 4;
        for (int i = 0; i < 4 && ok; i++)
            if (dac[i].l != (int16_t)(mem[0x1000 + 2 * i] << 8) || dac[i].r != (int16_t)(mem[0x1001 + 2 * i] << 8)) ok = false;
        ck("8-bit stereo: a byte a channel, the DAC's top eight bits", ok);
        ck("prescale 2: a frame every 3 x the clock / 256", dac.size() >= 2 && dac[1].at - dac[0].at == (uint64_t)(3 * T25));
    }
    reset();
    set_frame(false, 0x1000, 0x1006);
    wrb(0x21, 0x80); wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 2 * 9);
    {
        bool ok = dac.size() == 6;
        for (int i = 0; i < 6 && ok; i++)
            if (dac[i].l != (int16_t)(mem[0x1000 + i] << 8) || dac[i].r != dac[i].l) ok = false;
        ck("8-bit mono: each byte to both channels", ok);
    }
    reset();
    set_frame(false, 0x1000, 0x1020);
    wrb(0x21, 0x40); wrb(0x20, 0x11);   // two tracks, monitor track 1 [H]
    wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 2 * 6);
    {
        bool ok = dac.size() == 4;
        for (int i = 0; i < 4 && ok; i++) {
            int16_t l = mem[0x1004 + 8 * i] << 8 | mem[0x1005 + 8 * i];
            int16_t r = mem[0x1006 + 8 * i] << 8 | mem[0x1007 + 8 * i];
            if (dac[i].l != l || dac[i].r != r) ok = false;
        }
        ck("two tracks: a frame is 8 bytes, the DAC monitors track 1", ok);
    }
    reset();
    set_frame(false, 0x1002, 0x100a);  // a start two bytes into a longword
    wrb(0x21, 0x40); wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 2 * 4);
    {
        bool ok = dac.size() == 2;
        if (ok) ok = dac[0].l == (int16_t)(mem[0x1002] << 8 | mem[0x1003]) && dac[1].r == (int16_t)(mem[0x1008] << 8 | mem[0x1009]);
        ck("a frame starting mid-longword plays from its start to its end", ok);
    }

    printf("clocks and the prescaler\n");
    reset();
    for (int i = 0; i < 64; i++) mem[0x1000 + i] = rb();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x40); wrw(0x34, 0x0003); wrw(0x30, 0x0004); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T32 * 4 * 5);
    ck("[H] the 32 MHz clock (source bits 2:1 = 2): a frame every 4 x 32 MHz / 256",
       dac.size() >= 3 && dac[2].at - dac[1].at == (uint64_t)(4 * T32));
    reset();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x40); wrw(0x34, 0x0001); wrw(0x30, 0x0002); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 2 * 8);
    ckv("the external clock, nothing on the DSP connector: no frames", dac.size(), 0);
    reset();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x40); wrw(0x34, 0x000c); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(T25 * 13 * 4);
    ckv("prescale 12: muted (SND .7: greater than 12 mutes; .10: 12 invalid)", dac.size(), 0);
    reset();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x43); wrw(0x34, 0x0000); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(TSTE * 6);
    ck("prescale 0: the STE-compatible rate, 50 kHz (rate 3)", dac.size() >= 3 && dac[2].at - dac[1].at == (uint64_t)TSTE);
    reset();
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x41); wrw(0x34, 0x0000); wrw(0x30, 0); wrw(0x32, 0); wrw(0x36, 2);
    wrb(0x01, 0x01);
    run(TSTE * 4 * 4);
    ck("prescale 0, rate 1: 12.5 kHz, a quarter of 50", dac.size() >= 3 && dac[2].at - dac[1].at == (uint64_t)(4 * TSTE));

    printf("the codec: ADC, gain, adder, attenuation\n");
    reset();
    psg_l = 1000; psg_r = -2000;
    wrw(0x34, 0x0001); wrw(0x30, 0x0000);   // the ADC on the 25.175 MHz clock [H]
    wrw(0x38, 0x0300);                      // ADCINPUT: both from the PSG; gain 0
    wrw(0x36, 0x0001);                      // ADDERIN: the ADC only
    run(T25 * 2 * 4);
    ck("ADC -> adder -> DAC at the ADC's rate", dac.size() >= 2 && dac[1].at - dac[0].at == (uint64_t)(2 * T25));
    ck("gain 0 and attenuation 0: the PSG unchanged", !dac.empty() && dac.back().l == 1000 && dac.back().r == -2000);
    wrw(0x38, 0x0349);                      // gain: left 4 steps, right 9
    dac.clear(); run(T25 * 2 * 4);
    ck("gain: +1.5 dB a step, left and right apart",
       !dac.empty() && dac.back().l == scaleq(1000, q12(4)) && dac.back().r == scaleq(-2000, q12(9)));
    wrw(0x38, 0x0300);
    wrw(0x3a, 0x0350);                      // attenuation: left 3 steps, right 5
    dac.clear(); run(T25 * 2 * 4);
    ck("attenuation: -1.5 dB a step, left and right apart",
       !dac.empty() && dac.back().l == scaleq(1000, q12(-3)) && dac.back().r == scaleq(-2000, q12(-5)));
    wrw(0x3a, 0);
    wrw(0x38, 0x0100);                      // left from the microphone, right the PSG
    top->mic_l = 333;
    dac.clear(); run(T25 * 2 * 4);
    ck("ADCINPUT bit 1 = 0: the left channel is the microphone", !dac.empty() && dac.back().l == 333 && dac.back().r == -2000);
    top->mic_l = 0;
    // the adder: ADC + DMA playback, and the overflow flags
    for (int i = 0; i < 16; i++) { mem[0x1000 + 4 * i] = 0x7f; mem[0x1001 + 4 * i] = 0x00; mem[0x1002 + 4 * i] = 0x10; mem[0x1003 + 4 * i] = 0x00; }
    set_frame(false, 0x1000, 0x1040);
    wrb(0x21, 0x40); wrw(0x32, 0); wrw(0x38, 0x0300); wrw(0x36, 0x0003);
    psg_l = 1000; psg_r = 100;
    wrw(0x3c, 0);
    dac.clear();
    wrb(0x01, 0x01);
    run(T25 * 2 * 6);
    ck("the adder: ADC + matrix, saturated", dac.size() >= 2 && dac[1].l == 32767 && dac[1].r == 0x1000 + 100);
    ckv("[H] codec status: the left channel's overflow flag", rdw(0x3c) & 0x30, 0x20);
    reset();
    wrw(0x34, 0x0001); wrw(0x30, 0x0000); wrw(0x32, 0x2000); wrw(0x36, 0x0002);
    psg_l = 1234;
    run(T25 * 2 * 4);
    ck("the DSP's transmit as the DAC's source: no DSP, silence", dac.size() >= 1 && dac.back().l == 0 && dac.back().r == 0);

    printf("record\n");
    reset();
    for (int i = 0; i < 32; i++) mem[0x2000 + i] = 0xee;
    set_frame(true, 0x2000, 0x2010);
    wrb(0x21, 0x40);                         // 16-bit stereo
    wrw(0x34, 0x0001); wrw(0x30, 0x0000);
    wrw(0x32, 0x0006);                       // DMA record's source: the ADC [H]
    wrw(0x38, 0x0300);
    wrb(0x00, 0x02);                         // record -> I7 [H]
    psg_l = 0x0102; psg_r = 0x0304;
    wrb(0x01, 0x10);                         // record, once
    run(2);
    ck("SNDINT low while recording (record -> I7)", top->sndint == 0);
    {
        // change the PSG after every ADC sample: each frame is different
        int n = 0;
        for (int c = 0; c < T25 * 2 * 8; c++) {
            clk1();
            if (top->t25 && ((clocks / T25) % 2) == 0) { psg_l += 0x1111; psg_r += 0x1111; n++; }
        }
    }
    {
        // the ADC's samples as recorded: sixteen bytes, four frames
        bool ok = true;
        uint16_t l0 = mem[0x2000] << 8 | mem[0x2001];
        for (int i = 0; i < 4; i++) {
            uint16_t l = mem[0x2000 + 4 * i] << 8 | mem[0x2001 + 4 * i];
            uint16_t r = mem[0x2002 + 4 * i] << 8 | mem[0x2003 + 4 * i];
            if ((uint16_t)(r - l) != 0x0202) ok = false;
            if (i && (uint16_t)(l - l0) != (uint16_t)(0x1111 * i)) ok = false;
        }
        ck("16-bit stereo record: the ADC's frames in order, left then right", ok);
        ckv("record stops at the frame's end: nothing past it", mem[0x2010], 0xee);
    }
    ckv("[H] the record enable bit reads 0 after the frame", rdb(0x01) & 0x10, 0);
    ck("SNDINT high again", top->sndint == 1);
    ckv("the record count is the end", rd_count(true), 0x2010);

    printf("record, 8-bit mono\n");
    reset();
    for (int i = 0; i < 8; i++) mem[0x2100 + i] = 0xee;
    set_frame(true, 0x2100, 0x2104);
    wrb(0x21, 0x80);                         // 8-bit mono
    wrw(0x34, 0x0001); wrw(0x30, 0x0000); wrw(0x32, 0x0006); wrw(0x38, 0x0300);
    psg_l = 0x1100; psg_r = 0x7f00;
    wrb(0x01, 0x10);
    for (int c = 0; c < T25 * 2 * 8; c++) {
        clk1();
        if (top->t25 && ((clocks / T25) % 2) == 0) psg_l += 0x1100;
    }
    {
        // a byte a frame, the left channel's top eight bits, consecutive
        bool ok = true;
        for (int i = 1; i < 4; i++) if ((uint8_t)(mem[0x2100 + i] - mem[0x20ff + i]) != 0x11) ok = false;
        ck("8-bit mono record: one byte a frame, in order", ok);
        ckv("8-bit mono record: nothing past the end", mem[0x2104], 0xee);
    }

    printf("DMA playback -> DMA record (the matrix)\n");
    reset();
    for (int i = 0; i < 16; i++) mem[0x1000 + i] = rb();
    for (int i = 0; i < 16; i++) mem[0x3000 + i] = 0;
    set_frame(false, 0x1000, 0x1010);
    set_frame(true, 0x3000, 0x3010);
    wrb(0x21, 0x40); wrw(0x34, 0x0001); wrw(0x30, 0); wrw(0x32, 0x0000); wrw(0x36, 0);
    wrb(0x01, 0x11);
    run(T25 * 2 * 10);
    {
        bool ok = true;
        for (int i = 0; i < 16; i++) if (mem[0x3000 + i] != mem[0x1000 + i]) ok = false;
        ck("record from playback: a copy of the played frame", ok);
    }

    printf("tb_falcon_sdma: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
