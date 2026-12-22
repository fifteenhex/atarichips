// tb_tt_dmac.cpp - a TT SCSI/SCC DMA channel (DMA_C + DCU), checked
// against the TT030 Hardware Reference Manual (HRM, page numbers of the
// scan) and FSM 2.2.7.1, with what Linux's atari_scsi.c relies on where
// the manual stops (the residue's byte order; doc/tt_dmac.md).
//
//     make check-tt_dmac
//
// The peripheral is a 5380 in non-block DMA mode as the HRM requires
// (p.11): it raises DRQ for a byte and drops it when DACK arrives. Memory
// is big-endian double words, answered after a programmable delay.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vtt_dmac.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <vector>

static Vtt_dmac *top;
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

// ---- memory -----------------------------------------------------------------
static std::vector<uint8_t> mem(1 << 16);
static int mem_delay = 2, mem_wait;
static bool mem_berr_at_all;
static uint32_t berr_addr = 0xffffffff;
struct Xfer { uint32_t addr; bool we; uint32_t data; uint64_t clock; int tenure; };
static std::vector<Xfer> log_;
static int tenure;
static bool prev_req;
static uint64_t clocks;

static void mem_drive() {
    top->m_ack = 0; top->m_berr = 0;
    bool req = top->m_req;
    if (req && !prev_req) tenure++;
    prev_req = req;
    if (!req) { mem_wait = 0; return; }
    if (mem_wait < mem_delay) { mem_wait++; return; }
    mem_wait = 0;
    uint32_t a = ((uint32_t)top->m_addr << 2) & (mem.size() - 1);
    if (((uint32_t)top->m_addr << 2) == berr_addr || mem_berr_at_all) { top->m_berr = 1; return; }
    if (top->m_we) {
        uint32_t d = top->m_wdata;
        for (int i = 0; i < 4; i++) mem[a + i] = d >> (24 - 8 * i);
        log_.push_back({a, true, d, clocks, tenure});
    } else {
        uint32_t d = 0;
        for (int i = 0; i < 4; i++) d = d << 8 | mem[a + i];
        top->m_rdata = d;
        log_.push_back({a, false, d, clocks, tenure});
    }
    top->m_ack = 1;
}

// ---- the 5380's side --------------------------------------------------------
static std::vector<uint8_t> src;     // bytes the peripheral gives (input)
static size_t src_i;
static std::vector<uint8_t> sink;    // bytes it took (output)
static bool periph_on;               // it wants to move bytes
static int prd_seen, pwr_seen;
static bool prev_dack;

static bool prev_prd, prev_pwr;

// DRQ while it has (input) or wants (output) a byte and no DACK is up; the
// byte on pdin is the next one; a read strobe's end consumes it, a write
// strobe's start delivers pdout
static void periph() {
    bool more = src.empty() || src_i < src.size();
    top->drq = periph_on && more && !top->dack;
    top->pdin = src_i < src.size() ? src[src_i] : 0xee;
}

static void clk1() {
    periph();
    mem_drive();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    clocks++;
    if (top->dack && !prev_dack) {
        if (top->prd) prd_seen++;
        if (top->pwr) { pwr_seen++; sink.push_back(top->pdout); }
    }
    if (!top->dack && prev_dack && prev_prd) src_i++;
    prev_dack = top->dack; prev_prd = top->prd; prev_pwr = top->pwr;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

// ---- registers --------------------------------------------------------------
static void wrb(unsigned off, unsigned v) {     // a byte at an odd offset
    top->cs = 1; top->rw = 0; top->a = off >> 1;
    top->uds = 0; top->lds = 1; top->din = v * 0x101;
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
static unsigned rdb(unsigned off) { return rdw(off & ~1u) & 0xff; }
static void wr32(unsigned off, uint32_t v) {     // MOVEP-style: four odd bytes
    for (int i = 0; i < 4; i++) wrb(off + 1 + 2 * i, v >> (24 - 8 * i));
}
static uint32_t rd32(unsigned off) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = v << 8 | rdb(off + 1 + 2 * i);
    return v;
}
static uint32_t peek32(unsigned off) {           // without side effects (not the control)
    return rd32(off);
}
enum { PTR = 0x00, CNT = 0x08, RES = 0x10, CTL = 0x15 };
enum { DIR_OUT = 1, EN = 2, Z = 0x40, B = 0x80 };

// the HRM's procedure (p.10): direction, address, (peripheral), enable --
// "the direction and enable bits should not be set in the same operation"
static void start(uint32_t addr, uint32_t count, bool out) {
    wrb(CTL, out ? DIR_OUT : 0);
    wr32(PTR, addr);
    wr32(CNT, count);
    wrb(CTL, (out ? DIR_OUT : 0) | EN);
}

static void reset() {
    top->rst = 1; run(3); top->rst = 0; run(2);
    log_.clear(); src.clear(); src_i = 0; sink.clear(); periph_on = false;
    prd_seen = pwr_seen = 0; mem_delay = 2; mem_berr_at_all = false; berr_addr = 0xffffffff;
}

static void fill_src(int n, uint8_t seed) {
    src.resize(n);
    for (int i = 0; i < n; i++) src[i] = (uint8_t)(seed + i * 37 + (i >> 3));
    src_i = 0;
}

static void registers() {
    printf("registers (HRM p.10, p.25)\n");
    reset();
    wr32(PTR, 0x12345678);
    ckv("pointer, four odd bytes", rd32(PTR), 0x12345678);
    wr32(CNT, 0x89abcdef);
    ckv("byte count, four odd bytes", rd32(CNT), 0x89abcdef);
    ckv("pointer upper byte alone at +01", rdb(0x01), 0x12);
    ckv("count lower byte alone at +0F", rdb(0x0f), 0xef);
    wrb(CTL, 0x01);
    ckv("control: direction", rdb(CTL), 0x01);
    wrb(CTL, 0xfc);
    ckv("control: only e and d are written (bz00 00ed)", rdb(CTL) & 0x3f, 0x00);
    top->cs = 1; top->rw = 1; top->a = 0x16 >> 1; top->eval();
    ckv("+16 is not a register", top->dout_oe, 0);
    top->cs = 0;
}

static void input_aligned() {
    printf("input, double-word aligned, 64 bytes (HRM p.9-11)\n");
    reset();
    fill_src(64, 0x11);
    start(0x1000, 64, false);
    periph_on = true;
    run(3000);
    bool ok = true;
    for (int i = 0; i < 64; i++) ok &= mem[0x1000 + i] == src[i];
    ck("every byte in RAM in order", ok);
    ckv("16 double-word writes", log_.size(), 16);
    ck("no write strobes to the peripheral", pwr_seen == 0 && prd_seen == 64);
    ckv("pointer advanced by 64", rd32(PTR), 0x1040);
    ckv("count is zero", rd32(CNT), 0);
    ck("interrupt on terminal count", top->irq);
    unsigned c = rdb(CTL);
    ckv("control: z set, the channel disabled", c, Z);
    ckv("reading the control register cleared z", rdb(CTL), 0);
    ck("... and the interrupt", !top->irq);
    ckv("RAM past the end untouched", mem[0x1040], 0);
}

static void input_odd() {
    printf("input ending mid double word: the residue (HRM p.10, atari_scsi.c)\n");
    reset();
    for (int i = 0; i < 16; i++) mem[0x2000 + i] = 0xa5;
    fill_src(11, 0x40);
    start(0x2000, 11, false);
    periph_on = true;
    run(2000);
    bool ok = true;
    for (int i = 0; i < 8; i++) ok &= mem[0x2000 + i] == src[i];
    ck("the two whole double words are in RAM", ok);
    ck("the last three bytes are NOT written", mem[0x2008] == 0xa5 && mem[0x2009] == 0xa5 && mem[0x200a] == 0xa5);
    uint32_t p = rd32(PTR);
    ckv("the pointer counts every byte: low bits 3", p, 0x200b);
    uint32_t res = rdw(RES) << 16 | rdw(RES + 2);
    ckv("residue byte 0 (high) is the first left over", res >> 24, src[8]);
    ckv("residue byte 1", (res >> 16) & 0xff, src[9]);
    ckv("residue byte 2", (res >> 8) & 0xff, src[10]);
    // software merges (p & 3) bytes at p & ~3, as atari_scsi.c does
    for (unsigned i = 0; i < (p & 3); i++) mem[(p & ~3u) + i] = res >> (24 - 8 * i);
    ok = true;
    for (int i = 0; i < 11; i++) ok &= mem[0x2000 + i] == src[i];
    ck("after the merge, all 11 bytes are in RAM", ok);
    top->cs = 1; top->rw = 0; top->a = RES >> 1; top->uds = 1; top->lds = 1; top->din = 0x1234; clk1(); top->cs = 0;
    ckv("the residue is read only", rdw(RES), res >> 16);
}

static void two_assembly_words() {
    printf("two assembly double words, one bus tenure (HRM p.9, FSM 2.2.7.1)\n");
    reset();
    fill_src(8, 0x70);
    mem_delay = 60;           // the bus is slow to come: the second word fills meanwhile
    start(0x3000, 8, false);
    periph_on = true;
    run(400);
    ckv("two writes", log_.size(), 2);
    if (log_.size() == 2) {
        ckv("in one tenure (the request held between them)", log_[0].tenure == log_[1].tenure, 1);
        ckv("first at 3000", log_[0].addr, 0x3000);
        ckv("second at 3004", log_[1].addr, 0x3004);
    }
    ckv("all 8 bytes taken from the peripheral", prd_seen, 8);
    bool ok = true;
    for (int i = 0; i < 8; i++) ok &= mem[0x3000 + i] == src[i];
    ck("in order in RAM", ok);

    // a bus that never comes: the channel takes two double words and stops
    reset();
    fill_src(40, 0x20);
    mem_delay = 1000000;
    start(0x3100, 40, false);
    periph_on = true;
    run(800);
    ckv("no bus: exactly 8 bytes taken, then it waits", prd_seen, 8);
    ck("DRQ left standing", top->drq);
    ckv("pointer at +8", rd32(PTR), 0x3108);
    mem_delay = 2;
    run(3000);
    ckv("bus given: the rest moves", prd_seen, 40);
    bool ok2 = true;
    for (int i = 0; i < 40; i++) ok2 &= mem[0x3100 + i] == src[i];
    ck("all 40 bytes in RAM in order", ok2);
}

// UNVERIFIED (doc/tt_dmac.md): enabling a channel again discards double
// words assembled by the last transfer and not yet written
static void restart() {
    printf("a new transfer while double words wait for the bus (the model's rule)\n");
    reset();
    for (int i = 0; i < 16; i++) { mem[0x7000 + i] = 0x11; mem[0x7100 + i] = 0x22; }
    fill_src(8, 0x90);
    mem_delay = 1000000;
    start(0x7000, 8, false);
    periph_on = true;
    run(400);
    ckv("8 bytes assembled, nothing written", log_.size(), 0);
    periph_on = false;
    wrb(CTL, 0);
    fill_src(4, 0xc0);
    start(0x7100, 4, false);
    periph_on = true;
    mem_delay = 2;
    run(1000);
    ck("the old double words are not written", mem[0x7000] == 0x11 && mem[0x7004] == 0x11);
    ck("the new one is", mem[0x7100] == src[0] && mem[0x7103] == src[3]);
}

static void bus_error() {
    printf("bus error (HRM p.11)\n");
    reset();
    fill_src(32, 0x55);
    berr_addr = 0x4008;
    start(0x4000, 32, false);
    periph_on = true;
    run(2000);
    ck("interrupt on the bus error", top->irq);
    unsigned c = rdb(CTL);
    ckv("control: b set, channel disabled", c & (B | EN), B);
    ck("no more bytes after the bus error", prd_seen <= 16);
    ckv("reading the control register clears b", rdb(CTL) & B, 0);
    ck("... and the interrupt", !top->irq);
    ckv("nothing written at the faulting address", mem[0x4008], 0);
}

static void output() {
    printf("output, memory to the port (HRM p.10)\n");
    reset();
    for (int i = 0; i < 64; i++) mem[0x5000 + i] = (uint8_t)(i * 29 + 3);
    start(0x5000, 50, true);
    periph_on = true;
    run(4000);
    ckv("50 bytes out", sink.size(), 50);
    bool ok = sink.size() == 50;
    for (size_t i = 0; ok && i < 50; i++) ok &= sink[i] == mem[0x5000 + i];
    ck("in order from RAM", ok);
    ck("only reads of memory", [] { for (auto &x : log_) if (x.we) return false; return true; }());
    ckv("13 double words read (50 bytes)", log_.size(), 13);
    ck("no read strobes to the peripheral", prd_seen == 0);
    ckv("count zero", rd32(CNT), 0);
    ckv("control: z, disabled, direction kept", rdb(CTL), Z | DIR_OUT);

    printf("output from an odd address\n");
    reset();
    for (int i = 0; i < 64; i++) mem[0x5000 + i] = (uint8_t)(i * 29 + 3);
    start(0x5003, 9, true);
    periph_on = true;
    run(3000);
    ok = sink.size() == 9;
    for (size_t i = 0; ok && i < 9; i++) ok &= sink[i] == mem[0x5003 + i];
    ck("9 bytes from 5003 in order", ok);
    ckv("three double words read (5000, 5004, 5008)", log_.size(), 3);

    reset();
    for (int i = 0; i < 64; i++) mem[0x5000 + i] = (uint8_t)(i * 29 + 3);
    start(0x5003, 10, true);
    periph_on = true;
    run(3000);
    ok = sink.size() == 10;
    for (size_t i = 0; ok && i < 10; i++) ok &= sink[i] == mem[0x5003 + i];
    ck("10 bytes from 5003: the last one is in a fourth double word", ok);
    ckv("four double words read (5000 to 500C)", log_.size(), 4);
}

static void idle_rules() {
    printf("an idle channel\n");
    reset();
    fill_src(8, 1);
    wrb(CTL, 0);
    wr32(PTR, 0x6000);
    wr32(CNT, 8);
    periph_on = true;
    run(300);
    ckv("not enabled: DRQ ignored", prd_seen, 0);
    ck("no bus request", log_.empty());
    reset();
    fill_src(8, 1);
    start(0x6000, 0, false);
    periph_on = true;
    run(300);
    ckv("enabled with a zero count: nothing moves", prd_seen, 0);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vtt_dmac;
    registers();
    input_aligned();
    input_odd();
    two_assembly_words();
    restart();
    bus_error();
    output();
    idle_rules();
    printf("tb_tt_dmac: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
