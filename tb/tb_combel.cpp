// tb_combel.cpp - COMBEL, the Falcon030's decode, bus timer, interrupt
// priority and its own registers. [D] marks a check the Falcon030
// Developer Documentation (25 Jan 1993) settles: the 24-bit bus and the
// expansion window (HRG .8, .11), the interrupt lines and the level 6
// chain (HRG .9), CPUCLK at reset (HRG .10), the monitor sense (HRG
// .14-.15), the joystick registers (Joystick .1-.2). [U] marks Hatari's
// reading (unverified): the I/O table, $FF8006's and $FF8007's bits, the
// switches.
//
//     make check-combel
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vcombel.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>

static Vcombel *top;
static int fails, checks;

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
static void clk1() { top->clk = 0; top->eval(); top->clk = 1; top->eval(); }
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

// the selects as a bit set, in the order of the ports
enum { S_RAM, S_ROM, S_IDE, S_EXP, S_CART, S_VIDEL, S_PAL, S_STDMA, S_PSG, S_SDMA, S_RTC, S_BLIT,
       S_SCC, S_DSP, S_MFP, S_KBD, S_MIDI, S_VOID, S_FPU, S_OWN, S_NONE };
static int sel(uint32_t a, int fc = 5) {
    top->as = 1; top->a = a; top->fc = fc; top->rw = 1; top->uds = 1; top->lds = 1; top->done = 0;
    top->eval();
    int s = S_NONE, n = 0;
    auto t = [&](bool b, int k) { if (b) { s = k; n++; } };
    t(top->cs_ram, S_RAM); t(top->cs_rom, S_ROM); t(top->cs_ide, S_IDE); t(top->cs_exp, S_EXP);
    t(top->cs_cart, S_CART); t(top->cs_videl, S_VIDEL); t(top->cs_pal, S_PAL); t(top->cs_stdma, S_STDMA);
    t(top->cs_psg, S_PSG); t(top->cs_sdma, S_SDMA); t(top->cs_rtc, S_RTC); t(top->cs_blit, S_BLIT);
    t(top->cs_scc, S_SCC); t(top->cs_dsp, S_DSP); t(top->cs_mfp, S_MFP); t(top->cs_acia_kbd, S_KBD);
    t(top->cs_acia_midi, S_MIDI); t(top->cs_void, S_VOID); t(top->cs_fpu, S_FPU); t(top->own_ack, S_OWN);
    top->as = 0; top->eval();
    return n > 1 ? -1 : s;
}
static unsigned rdw(uint32_t a) {
    top->as = 1; top->a = a; top->fc = 5; top->rw = 1; top->uds = 1; top->lds = 1; top->done = 0;
    top->eval();
    unsigned v = top->dout_oe ? top->dout : 0xdead;
    clk1();
    top->as = 0; top->eval();
    return v;
}
static void wrw(uint32_t a, unsigned v, bool u = true, bool l = true) {
    top->as = 1; top->a = a; top->fc = 5; top->rw = 0; top->uds = u; top->lds = l; top->din = v; top->done = 0;
    clk1();
    top->as = 0; top->eval();
}
// a cycle nobody acknowledges: clocks until berr, ticks every `per` clocks
static int berr_after(uint32_t a, int per) {
    top->as = 1; top->a = a; top->fc = 5; top->rw = 1; top->done = 0;
    int t = 0;
    for (int c = 0; c < 2000; c++) {
        top->tick = (c % per) == per - 1;
        top->eval();
        if (top->berr) { top->as = 0; top->tick = 0; clk1(); return t; }
        clk1();
        if (top->tick) t++;
    }
    top->as = 0; top->tick = 0; clk1();
    return -1;
}
static void iack(int lvl) { top->iack = 1; top->iack_lvl = lvl; top->eval(); }
static void iack_end() { clk1(); top->iack = 0; top->eval(); }

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vcombel;
    top->cfg = 0x96; top->switches = 0xbf; top->joy_fire = 0xf5; top->joy_in = 0x9abc;
    top->por = 1; top->rst = 1; run(3); top->rst = 0; top->por = 0; run(1);

    printf("decode\n");
    ckv("[D] the ROM's first 8 bytes at 0", sel(0x000004), S_ROM);
    ckv("[U] ST RAM from 8", sel(0x000008), S_RAM);
    ckv("[U] ST RAM to $DFFFFF (14 MiB)", sel(0xdffffe), S_RAM);
    ckv("[D] the ROM at $E00000 (512 KiB, HRG .3)", sel(0xe00000), S_ROM);
    ckv("[U] IDE at $F00000", sel(0xf00000), S_IDE);
    ckv("[D] the expansion window $F10000-$F9FFFF (HRG .11)", sel(0xf10000), S_EXP);
    ckv("[D] ... to $F9FFFF", sel(0xf9fffe), S_EXP);
    ckv("[U] the cartridge", sel(0xfa0000), S_CART);
    ckv("[U] VIDEL $FF8200", sel(0xff8200), S_VIDEL);
    ckv("[U] VIDEL's last, VMD $FF82C2", sel(0xff82c2), S_VIDEL);
    ckv("[U] the Falcon palette $FF9800", sel(0xff9800), S_PAL);
    ckv("[U] the ST DMA $FF8604", sel(0xff8604), S_STDMA);
    ckv("[U] the PSG $FF8800", sel(0xff8800), S_PSG);
    ckv("[U] the sound chip $FF8900", sel(0xff8900), S_SDMA);
    ckv("[U] ... to $FF8943", sel(0xff8943), S_SDMA);
    ckv("[U] the RTC $FF8961", sel(0xff8961), S_RTC);
    ckv("[U] the BLITTER $FF8A00", sel(0xff8a00), S_BLIT);
    ckv("[U] the SCC $FF8C81", sel(0xff8c81), S_SCC);
    ckv("[U] the DSP host port $FFA200", sel(0xffa200), S_DSP);
    ckv("[U] the MFP $FFFA01", sel(0xfffa01), S_MFP);
    ckv("[U] the keyboard ACIA $FFFC00", sel(0xfffc00), S_KBD);
    ckv("[U] the MIDI ACIA $FFFC04", sel(0xfffc04), S_MIDI);
    ckv("[U] $FF8006 is COMBEL's own", sel(0xff8006), S_OWN);
    ckv("[D] $FF9200 the joystick registers (Joystick .1)", sel(0xff9200), S_OWN);
    ckv("[D] $FF9222 the light gun (Joystick .2)", sel(0xff9222), S_OWN);
    ckv("[U] $FF8400 (the TT palette): nothing", sel(0xff8400), S_NONE);
    ckv("[U] $FF8E09 (the TT's SCU): nothing", sel(0xff8e09), S_NONE);
    ckv("[U] $FFFA81 (a second MFP): nothing", sel(0xfffa81), S_NONE);
    ckv("[U] $FF8701 (the TT's SCSI DMA): nothing", sel(0xff8701), S_NONE);
    ckv("[D] a 24-bit bus: $FFFF8800 is the PSG", sel(0xffff8800), S_PSG);
    ckv("[D] a 24-bit bus: $01FF8800 too", sel(0x01ff8800), S_PSG);
    ckv("[D] a 24-bit bus: $FFE00000 the ROM", sel(0xffe00000), S_ROM);
    ckv("[D] a 24-bit bus: $01000000 is RAM's first bytes' image", sel(0x01000010), S_RAM);
    ckv("CPU space: the coprocessor", sel(0x00022000, 7), S_FPU);
    ckv("CPU space: nothing else", sel(0x0002f000, 7), S_NONE);

    printf("the bus timer\n");
    {
        int t = berr_after(0xff8400, 3);
        ckv("[U] nothing answers: berr after BUS_TIMEOUT ticks", t, 32);
    }
    top->as = 1; top->a = 0xff8800; top->done = 1; top->tick = 1;
    for (int i = 0; i < 40; i++) clk1();
    top->eval();
    ck("an acknowledged cycle never times out", !top->berr);
    top->as = 0; top->done = 0; top->tick = 0; clk1();

    top->as = 1; top->a = 0xff8006; top->done = 0;
    for (int i = 0; i < 40; i++) { top->tick = 1; clk1(); }
    top->eval();
    ck("COMBEL's own register answers itself: no time-out", !top->berr);
    top->as = 0; top->tick = 0; clk1();

    printf("COMBEL's registers\n");
    ckv("[D/U] $FF8006: the straps (monitor in 7:6, HRG .15; the rest Hatari's)", rdw(0xff8006) >> 8, 0x96);
    wrw(0xff8006, 0x0000, true, false);
    ckv("[U] $FF8006 is read only", rdw(0xff8006) >> 8, 0x96);
    ckv("[D] $FF8007 at power-on: CPUCLK 8 MHz (bit 0 clear, HRG .10)", rdw(0xff8006) & 1, 0);
    wrw(0xff8006, 0x0065, false, true);
    ckv("[U] $FF8007 holds what is written", rdw(0xff8006) & 0xff, 0x65);
    top->rst = 1; run(2); top->rst = 0; run(1);
    ckv("[U] a reset keeps the warm-start bit 6, clears the rest", rdw(0xff8006) & 0xff, 0x40);
    ckv("busctl port follows", top->busctl, 0x40);
    top->rst = 1; top->por = 1; run(2); top->rst = 0; top->por = 0; run(1);
    ckv("[U] a power-on clears bit 6 too", rdw(0xff8006) & 0xff, 0x00);
    wrw(0xff8000, 0x000a, false, true);
    ckv("[U] $FF8001, the ST memory configuration byte", rdw(0xff8000) & 0xff, 0x0a);
    ckv("[U] $FF9200: the switches high, [D] the fire buttons low", rdw(0xff9200), 0xbff5);
    ckv("[D] $FF9202: the joysticks", rdw(0xff9202), 0x9abc);
    ckv("[D] $FF9211: a paddle with nothing on it", rdw(0xff9210) & 0xff, 0xff);

    printf("interrupts\n");
    top->vbl = 1; clk1(); top->vbl = 0; clk1();
    ckv("[U] a VBL pulse holds level 4", top->ipl, 4);
    top->hbl = 1; clk1(); top->hbl = 0; clk1();
    ckv("[U] HBL under VBL: still 4", top->ipl, 4);
    iack(4);
    ck("[U] level 4: autovectored", top->avec && !top->iack6 && !top->iack5);
    iack_end();
    ckv("[U] the acknowledge clears VBL, HBL shows", top->ipl, 2);
    iack(2); ck("[U] level 2: autovectored", top->avec); iack_end();
    ckv("all clear", top->ipl, 0);
    top->eint1 = 1; top->eval();
    ckv("[D] EINT1: level 1 (HRG .9)", top->ipl, 1);
    top->eint3 = 1; top->eval();
    ckv("[D] EINT3: level 3", top->ipl, 3);
    iack(3); ck("[U] level 3 autovectored", top->avec); iack_end();
    top->eint1 = 0; top->eint3 = 0;
    top->scc_irq = 1; top->eval();
    ckv("[U] the SCC: level 5", top->ipl, 5);
    iack(5); ck("[U] level 5 goes to the SCC", top->iack5 && !top->avec); iack_end();
    top->mfp_irq = 1; top->eval();
    ckv("[D] the MFP: level 6 over the SCC", top->ipl, 6);
    iack(6); ck("[D] level 6 goes to the MFP", top->iack6 && !top->iack6_exp && !top->avec); iack_end();
    top->exp_irq6 = 1; top->eval();
    iack(6); ck("[D] an expansion device on MFP_INT is ahead of the MFP (HRG .9)", top->iack6_exp && !top->iack6); iack_end();
    top->exp_irq6 = 0; top->mfp_irq = 0; top->scc_irq = 0; top->eval();
    ckv("all clear again", top->ipl, 0);
    iack(4); ck("a level 4 acknowledge with nothing pending: no autovector", !top->avec); iack_end();

    printf("tb_combel: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
