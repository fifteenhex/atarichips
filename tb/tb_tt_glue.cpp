// tb_tt_glue.cpp - the TT GLUE: address decode, the SCU, interrupt
// priority and bus errors, checked against the TT030 Hardware Reference
// Manual (HRM, page numbers of the scan; doc/tt_glue.md).
//
//     make check-tt_glue
//
// Every expectation is the HRM's, written out where it is used. The bus
// timer's length is not in the HRM (the scan's digits are unreadable);
// the check of it holds the core to its BUS_TIMEOUT parameter (32 here).
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vtt_glue.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <string_view>

static Vtt_glue *top;
static int fails, checks;

static void ck(const char *w, bool ok) {
    checks++;
    if (ok) printf("  ok   %s\n", w);
    else { printf("  FAIL %s\n", w); fails++; }
}
static void ckv(const char *w, unsigned got, unsigned want) {
    checks++;
    if (got == want) printf("  ok   %s\n", w);
    else { printf("  FAIL %s: got %x want %x\n", w, got, want); fails++; }
}

static void clk1() {
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
}
static void idle() {
    top->as = 0; top->iack = 0; top->done = 0; top->tick = 0;
    clk1();
}

enum { FC_UD = 1, FC_UP = 2, FC_SD = 5, FC_SP = 6, FC_CPU = 7 };

// decode only: put an address on the bus and look
static void at(uint32_t a, int fc = FC_SD, bool rw = true) {
    top->as = 1; top->a = a; top->fc = fc; top->rw = rw;
    top->eval();
}

struct Sel { const char *name; uint8_t (*get)(); };
#define S(x) {#x, [] { return (uint8_t)top->x; }}
static const Sel sels[] = {
    S(cs_stram), S(cs_ttram), S(cs_rom), S(cs_cart), S(cs_vme24), S(cs_vme16),
    S(cs_mcu), S(cs_shifter), S(cs_stdma), S(cs_scsidma), S(cs_scsi), S(cs_psg),
    S(cs_sound), S(cs_rtc), S(cs_sccdma), S(cs_scc), S(cs_switch), S(iocs1),
    S(iocs2), S(cs_mfp1), S(cs_mfp2), S(cs_acia_kbd), S(cs_acia_midi), S(cs_fpu),
};

// exactly `want` selected (nullptr: none)
static void decode(uint32_t a, const char *want, int fc = FC_SD) {
    at(a, fc);
    const char *got = nullptr;
    int n = 0;
    for (auto &s : sels) if (s.get()) { got = s.name; n++; }
    char msg[96];
    snprintf(msg, sizeof msg, "%08x selects %s", a, want ? want : "nothing");
    bool ok = want ? (n == 1 && got && std::string_view(got) == want) : n == 0;
    if (!ok) printf("       (got %s, %d selected)\n", got ? got : "nothing", n);
    ck(msg, ok);
    top->as = 0; top->eval();
}

// an SCU register access: one clock, acknowledged by the GLUE itself
static unsigned scu_rd(unsigned off) {
    at(0xffff8e00 + off, FC_SD, true);
    unsigned v = top->dout_oe ? top->dout : 0x100;
    bool ack = top->scu_ack;
    clk1();
    top->as = 0; top->eval();
    if (!ack) return 0x200;
    return v;
}
static void scu_wr(unsigned off, unsigned v) {
    at(0xffff8e00 + off, FC_SD, false);
    top->din = v;
    clk1();
    top->as = 0; clk1();
}

static unsigned iack_cycle(int lvl, unsigned *how) {
    top->iack = 1; top->iack_lvl = lvl;
    top->eval();
    *how = top->avec << 3 | top->iack5 << 2 | top->iack6 << 1 | top->vme_iack;
    clk1();
    top->iack = 0; clk1();
    return *how;
}
enum { AV = 8, I5 = 4, I6 = 2, VI = 1 };

static void decoding() {
    printf("decode (HRM p.21-23)\n");
    decode(0x00000000, "cs_rom");                // first 8 bytes of ROM
    decode(0x00000007, "cs_rom");
    decode(0x00000008, "cs_stram");
    decode(0x009ffffe, "cs_stram");
    decode(0x00a00000, nullptr);                 // reserved
    decode(0x00e00000, "cs_rom");
    decode(0x00effffe, "cs_rom");
    decode(0x00f00000, nullptr);
    decode(0x00fa0000, "cs_cart");
    decode(0x00fbfffe, "cs_cart");
    decode(0x00fc0000, nullptr);
    decode(0xff000004, "cs_rom");                // the ST image
    decode(0xff100000, "cs_stram");
    decode(0xffe00000, "cs_rom");
    decode(0x01000000, "cs_ttram");
    decode(0x013ffffc, "cs_ttram");
    decode(0x01400000, nullptr);
    decode(0xfe000000, "cs_vme24");
    decode(0xfefefffe, "cs_vme24");
    decode(0xfeff0000, "cs_vme16");
    decode(0xfefffffe, "cs_vme16");
    decode(0x02000000, nullptr);
    // the I/O page, both images
    decode(0xffff8001, "cs_mcu");
    decode(0x00ff8001, "cs_mcu");
    decode(0xffff8201, "cs_mcu");
    decode(0xffff820d, "cs_mcu");
    decode(0xffff8240, "cs_shifter");
    decode(0xffff8262, "cs_shifter");
    decode(0xffff8264, nullptr);
    decode(0xffff8400, "cs_shifter");
    decode(0xffff85fe, "cs_shifter");
    decode(0xffff8604, "cs_stdma");
    decode(0xffff860d, "cs_stdma");
    decode(0xffff8701, "cs_scsidma");
    decode(0xffff8715, "cs_scsidma");
    decode(0xffff8716, nullptr);
    decode(0xffff8781, "cs_scsi");
    decode(0xffff878f, "cs_scsi");
    decode(0xffff8790, nullptr);
    decode(0xffff8800, "cs_psg");
    decode(0xffff8802, "cs_psg");
    decode(0xffff8804, "cs_psg");      // the mirrors (UNVERIFIED for the TT; Hatari)
    decode(0xffff88fe, "cs_psg");
    decode(0xffff8901, "cs_sound");
    decode(0xffff8924, "cs_sound");
    decode(0xffff8961, "cs_rtc");
    decode(0xffff8963, "cs_rtc");
    decode(0xffff8964, nullptr);
    decode(0xffff8c01, "cs_sccdma");
    decode(0xffff8c15, "cs_sccdma");
    decode(0xffff8c81, "cs_scc");
    decode(0xffff8c87, "cs_scc");
    decode(0xffff8c88, nullptr);
    decode(0xffff8e01, nullptr);                 // the SCU is the GLUE's own
    decode(0xffff9200, "cs_switch");
    decode(0xffffa000, "iocs1");                 // HRM p.28 note
    decode(0xffffa1ff, "iocs1");
    decode(0xffffa200, "iocs2");
    decode(0xffffa3ff, "iocs2");
    decode(0xffffa400, nullptr);
    decode(0xfffffa01, "cs_mfp1");
    decode(0xfffffa2f, "cs_mfp1");
    decode(0xfffffa40, nullptr);
    decode(0xfffffa81, "cs_mfp2");
    decode(0xfffffaaf, "cs_mfp2");
    decode(0xfffffc00, "cs_acia_kbd");
    decode(0xfffffc02, "cs_acia_kbd");
    decode(0xfffffc04, "cs_acia_midi");
    decode(0xfffffc06, "cs_acia_midi");
    decode(0xfffffc08, nullptr);
    // CPU space: the FPU is coprocessor ID 1 (HRM p.6)
    decode(0x00022000, "cs_fpu", FC_CPU);
    decode(0x00024000, nullptr, FC_CPU);         // coprocessor 2
    decode(0x00022000, "cs_stram", FC_SD);       // the same address as data
}

static void protection() {
    printf("bus errors (HRM p.6-7, p.21)\n");
    struct P { uint32_t a; int fc; bool rw; bool berr; const char *what; };
    const P t[] = {
        {0x00000004, FC_SD, true, false, "supervisor read of the ROM's first 8 bytes"},
        {0x00000004, FC_UD, true, true, "user read of the ROM's first 8 bytes"},
        {0x00000004, FC_SD, false, true, "supervisor write to the ROM's first 8 bytes"},
        {0xff000004, FC_UD, true, true, "user read of the same in the FF image"},
        {0x00000400, FC_UD, true, true, "user read of RAM 000008-0007FF"},
        {0x000007fe, FC_UD, false, true, "user write to RAM 0007FE"},
        {0x000007fe, FC_SD, false, false, "supervisor write to RAM 0007FE"},
        {0x00000800, FC_UD, true, false, "user read of RAM 000800"},
        {0xffd00010, FC_SD, false, true, "write to FFD000xx"},
        {0x00000004, FC_CPU, true, false, "CPU space at the same address"},
        {0x00000004, FC_CPU, false, false, "a CPU space write there (not memory, no ROM rule)"},
    };
    for (auto &x : t) {
        at(x.a, x.fc, x.rw);
        ckv(x.what, top->berr, x.berr);
        top->as = 0; top->eval();
    }
    at(0xffd00010, FC_SD, false);
    ckv("write to FFD000xx strobes the fast RAM refresh", top->ttram_refresh_wr, 1);
    top->as = 0; top->eval();
    at(0xffd00010, FC_SD, true);
    ckv("a read there does not", top->ttram_refresh_wr, 0);
    top->as = 0; top->eval();
}

static void bus_timer() {
    printf("bus timer (HRM p.9; the length is BUS_TIMEOUT, 32 ticks here)\n");
    at(0x00a00000, FC_SD, true);
    int n = 0;
    while (!top->berr && n < 200) { top->tick = 1; clk1(); n++; }
    top->tick = 0;
    ckv("nothing answers: bus error after 32 ticks", n, 32);
    idle();
    at(0x00100000, FC_SD, true);
    top->tick = 1; clk1(); top->tick = 0;
    ck("the next cycle starts its own count", !top->berr);
    for (int i = 0; i < 31; i++) { top->tick = 1; clk1(); }
    top->done = 1; top->eval();
    ck("answered in tick 31: no bus error", !top->berr);
    for (int i = 0; i < 5; i++) { top->tick = 1; clk1(); }
    ck("... and none while it is answered", !top->berr);
    idle();
    at(0x00100000, FC_SD, true);
    for (int i = 0; i < 31; i++) { top->tick = 1; clk1(); }
    ck("the timer restarts with each cycle", !top->berr);
    idle();
    at(0x00100000, FC_SD, true);
    for (int i = 0; i < 100; i++) { top->tick = 0; clk1(); }
    ck("it counts ticks, not clocks", !top->berr);
    idle();
    at(0xffff8e09, FC_SD, true);
    for (int i = 0; i < 40; i++) { top->tick = 1; clk1(); }
    ck("an SCU register answers for itself", top->scu_ack && !top->berr);
    idle();
}

static void scu_registers() {
    printf("SCU registers (HRM p.8, p.27)\n");
    for (unsigned off = 1; off <= 0xf; off += 2) {
        char msg[64];
        snprintf(msg, sizeof msg, "FF8E%02X is zero after power-on reset", off);
        ckv(msg, scu_rd(off), 0);
    }
    scu_wr(0x01, 0xff);
    ckv("system mask: bits 7-1 store, bit 0 unused", scu_rd(0x01), 0xfe);
    scu_wr(0x0d, 0xa5);
    ckv("VME mask: bits 7-1 store, bit 0 unused", scu_rd(0x0d), 0xa4);
    scu_wr(0x09, 0x5a);
    scu_wr(0x0b, 0xc3);
    ckv("GPR 1", scu_rd(0x09), 0x5a);
    ckv("GPR 2", scu_rd(0x0b), 0xc3);
    scu_wr(0x03, 0xff);
    ckv("system state is read only", scu_rd(0x03), 0);
    scu_wr(0x0f, 0xff);
    ckv("VME state is read only", scu_rd(0x0f), 0);
    scu_wr(0x05, 0x03);
    ckv("system interrupter: only bit 0", scu_rd(0x05), 1);
    scu_wr(0x05, 0x00);
    ckv("FF8E11 is not a register", scu_rd(0x11), 0x200);
    ckv("FF8E00 (even) is not a register", scu_rd(0x00), 0x200);
    // the pushbutton reset clears all but the GPRs (p.27: "reset only at power-up")
    top->rst = 1; top->por = 0; clk1(); top->rst = 0; clk1();
    ckv("pushbutton reset clears the system mask", scu_rd(0x01), 0);
    ckv("pushbutton reset clears the VME mask", scu_rd(0x0d), 0);
    ckv("pushbutton reset keeps GPR 1", scu_rd(0x09), 0x5a);
    ckv("pushbutton reset keeps GPR 2", scu_rd(0x0b), 0xc3);
    top->rst = 1; top->por = 1; clk1(); top->rst = 0; top->por = 0; clk1();
    ckv("power-on reset clears GPR 1", scu_rd(0x09), 0);
    ckv("power-on reset clears GPR 2", scu_rd(0x0b), 0);
}

static void interrupts() {
    printf("interrupts (HRM p.8-9, p.29)\n");
    unsigned how;
    ckv("masks clear at reset: no interrupt", top->ipl, 0);
    // HSYNC: level 2, autovectored, through the system mask
    top->hsync = 1; clk1(); top->hsync = 0; clk1();
    ckv("HSYNC seen in the system state before the mask", scu_rd(0x03), 0x04);
    ckv("... but masked off: IPL 0", top->ipl, 0);
    scu_wr(0x01, 0x04);
    ckv("system mask bit 2: IPL 2", top->ipl, 2);
    scu_wr(0x0d, 0x04);
    scu_wr(0x01, 0x00);
    ckv("the VME mask does not pass a system source", top->ipl, 0);
    scu_wr(0x0d, 0x00);
    scu_wr(0x01, 0x14);
    iack_cycle(2, &how);
    ckv("HSYNC acknowledged with an autovector", how, AV);
    ckv("... and cleared by it", scu_rd(0x03), 0);
    ckv("IPL back to 0", top->ipl, 0);
    // VSYNC: level 4, above HSYNC
    top->hsync = 1; top->vsync = 1; clk1(); top->hsync = 0; top->vsync = 0; clk1();
    ckv("VSYNC and HSYNC together: IPL 4", top->ipl, 4);
    iack_cycle(4, &how);
    ckv("VSYNC acknowledged with an autovector", how, AV);
    ckv("then HSYNC's level 2", top->ipl, 2);
    iack_cycle(2, &how);
    ckv("IPL 0", top->ipl, 0);
    // a held sync line is one interrupt, not one per clock
    top->hsync = 1; clk1(); clk1();
    iack_cycle(2, &how);
    clk1(); clk1();
    ckv("HSYNC held high after its acknowledge: no second request", top->ipl, 0);
    top->hsync = 0; clk1();
    // MFP: level 6, the VME mask (p.8: "can not be masked independently
    // with the SCU motherboard interrupt mask")
    top->mfp_irq = 1; top->eval();
    ckv("MFP request seen in the VME state", scu_rd(0x0f), 0x40);
    scu_wr(0x01, 0x40);
    ckv("system mask bit 6 does not pass the MFP", top->ipl, 0);
    scu_wr(0x01, 0x14);
    scu_wr(0x0d, 0x60);
    ckv("VME mask bit 6 does: IPL 6", top->ipl, 6);
    iack_cycle(6, &how);
    ckv("MFP acknowledge goes to the board's IACK6", how, I6);
    top->mfp_irq = 0;
    top->scc_irq = 1; top->eval();
    ckv("SCC: IPL 5", top->ipl, 5);
    iack_cycle(5, &how);
    ckv("SCC acknowledge goes to the board's IACK5", how, I5);
    top->vme_irq = 1 << (5 - 1); top->eval();
    iack_cycle(5, &how);
    ckv("level 5 from board and VMEbus: the board first", how, I5);
    top->scc_irq = 0; top->eval();
    iack_cycle(5, &how);
    ckv("then the VMEbus's", how, VI);
    top->vme_irq = 0;
    // system source over the VME source at the same level (note 1)
    scu_wr(0x0d, 0x64);
    top->vme_irq = 1 << (2 - 1);
    top->hsync = 1; clk1(); top->hsync = 0; clk1();
    iack_cycle(2, &how);
    ckv("level 2 from HSYNC and VMEbus: HSYNC's autovector first", how, AV);
    iack_cycle(2, &how);
    ckv("then the VMEbus's (vectored by its status byte)", how, VI);
    top->vme_irq = 0;
    scu_wr(0x0d, 0x60);
    // VMEbus interrupts by their own mask
    top->vme_irq = 1 << (4 - 1); top->eval();
    ckv("VMEbus IRQ4 masked by the VME mask", top->ipl, 0);
    scu_wr(0x0d, 0x70);
    ckv("VME mask bit 4: IPL 4", top->ipl, 4);
    top->vme_irq = 0; top->eval();
    // SYSFAIL: a system level 7
    top->sysfail = 1; top->eval();
    ckv("SYSFAIL in the system state", scu_rd(0x03), 0x80);
    ckv("masked: IPL 0", top->ipl, 0);
    scu_wr(0x01, 0x94);
    ckv("system mask bit 7: IPL 7", top->ipl, 7);
    iack_cycle(7, &how);
    ckv("SYSFAIL autovectored", how, AV);
    top->sysfail = 0; top->eval();
    // the system interrupter: level 1, autovectored, removed by clearing it
    scu_wr(0x01, 0x16);
    scu_wr(0x05, 0x01);
    ckv("system interrupter: IPL 1", top->ipl, 1);
    iack_cycle(1, &how);
    ckv("autovectored", how, AV);
    ckv("an acknowledge does not take the request away", top->ipl, 1);
    scu_wr(0x05, 0x00);
    ckv("clearing bit 0 does", top->ipl, 0);
    // the VME interrupter: VMEbus IRQ3 only with the level 3 system mask
    // set (note 3), and then the 68030 sees it at level 3
    scu_wr(0x07, 0x01);
    ckv("VME interrupter with system mask bit 3 clear: no VME IRQ3", top->vme_irq3_out, 0);
    ckv("... and no IPL", top->ipl, 0);
    scu_wr(0x01, 0x1e);
    ckv("system mask bit 3: VME IRQ3 driven", top->vme_irq3_out, 1);
    ckv("... and the 68030 interrupted at once at level 3", top->ipl, 3);
    ckv("VME interrupter reads back bit 0", scu_rd(0x07), 1);
    scu_wr(0x07, 0x00);
    ckv("cleared: VME IRQ3 removed", top->vme_irq3_out, 0);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vtt_glue;
    top->rst = 1; top->por = 1;
    clk1(); clk1();
    top->rst = 0; top->por = 0;
    idle();

    decoding();
    protection();
    bus_timer();
    scu_registers();
    interrupts();

    printf("tb_tt_glue: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
