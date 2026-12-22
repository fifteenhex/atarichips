// tb_stdma.cpp - the ST-compatible ACSI/floppy DMA chip, checked against
// the ST Engineering Hardware Specification (EHS), the ACSI/DMA
// Integration Guide (GUIDE, its page numbers) and Jorge Cwik's FIFO
// description (CWIK); doc/stdma.md.
//
//     make check-stdma
//
// The floppy controller and the ACSI device are stand-ins: byte sources
// and sinks with a DRQ, registers the CPU reaches through FF8604.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vstdma.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <vector>

static Vstdma *top;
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

// ---- memory ----------------------------------------------------------------
static std::vector<uint8_t> mem(1 << 20);
static int mem_delay = 1, mem_wait;
struct Acc { uint32_t a; bool we; };
static std::vector<Acc> macc;
static uint64_t clocks;

static void mem_drive() {
    top->m_ack = 0;
    if (!top->m_req) { mem_wait = 0; return; }
    if (mem_wait < mem_delay) { mem_wait++; return; }
    mem_wait = 0;
    uint32_t a = ((uint32_t)top->m_addr << 1) & (mem.size() - 1);
    if (top->m_we) { mem[a] = top->m_wdata >> 8; mem[a + 1] = top->m_wdata; }
    else top->m_rdata = mem[a] << 8 | mem[a + 1];
    macc.push_back({a, (bool)top->m_we});
    top->m_ack = 1;
}

// ---- the devices -------------------------------------------------------------
struct Dev {
    bool on;                     // has data to give / wants data
    std::vector<uint8_t> src;    // bytes it gives
    size_t si;
    std::vector<uint8_t> got;    // bytes it was given by DMA
    uint8_t reg[4];              // CPU-visible registers (FDC: cmd/track/sector/data)
    std::vector<std::pair<int, uint8_t>> cpu_writes;
} fdc, acsi;

static bool prev_fdcs, prev_hack;
static int fdc_dma_rd, acsi_dma_rd;

static void devs() {
    // DRQ: wants to move a byte and is not being served right now
    top->fdrq = fdc.on && (fdc.src.empty() || fdc.si < fdc.src.size()) && !top->fdcs;
    top->hdrq = acsi.on && (acsi.src.empty() || acsi.si < acsi.src.size()) && !top->hack;
    // the data the selected device drives on a read
    if (top->fdcs && top->crw)
        top->cdin = top->ca == 3 && fdc.si < fdc.src.size() ? fdc.src[fdc.si] : fdc.reg[top->ca];
    else if ((top->hdcs || top->hack) && top->crw)
        top->cdin = acsi.si < acsi.src.size() ? acsi.src[acsi.si] : acsi.reg[0];
    else
        top->cdin = 0x5c;
}

static void clk1() {
    devs();
    top->eval();
    devs();
    mem_drive();
    bool fd = top->fdcs, hk = top->hack, crw = top->crw;
    int cav = top->ca;
    uint8_t cd = top->cdout;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    clocks++;
    // the end of a DMA strobe moves the byte
    if (prev_fdcs && !top->fdcs) {}
    (void)cav;
    static bool pfd, phk; static bool pcrw; static uint8_t pcd; static int pca;
    if (pfd && !fd) {
        if (pca == 3) { if (pcrw) { fdc.si++; fdc_dma_rd++; } else fdc.got.push_back(pcd); }
    }
    if (phk && !hk) {
        if (pcrw) { acsi.si++; acsi_dma_rd++; } else acsi.got.push_back(pcd);
    }
    pfd = fd; phk = hk; pcrw = crw; pcd = cd; pca = cav;
}
static void run(int n) { for (int i = 0; i < n; i++) clk1(); }

// ---- registers ------------------------------------------------------------------
static void wrw(unsigned off, unsigned v) {
    top->cs = 1; top->rw = 0; top->a = off >> 1; top->uds = 1; top->lds = 1; top->din = v;
    clk1();
    top->cs = 0;
}
static void wrb(unsigned off, unsigned v) {
    top->cs = 1; top->rw = 0; top->a = off >> 1; top->uds = 0; top->lds = 1; top->din = v;
    clk1();
    top->cs = 0;
}
static unsigned rdw(unsigned off) {
    top->cs = 1; top->rw = 1; top->a = off >> 1; top->uds = 1; top->lds = 1;
    devs(); top->eval(); devs(); top->eval();
    unsigned v = top->dout_oe ? top->dout : 0xdead;
    clk1();
    top->cs = 0;
    return v;
}
enum { DATA = 0x04, CTL = 0x06, AH = 0x09, AM = 0x0b, AL = 0x0d };
enum { M_WR = 0x100, M_FDC_DRQ = 0x80, M_DIS = 0x40, M_SC = 0x10, M_HDC = 0x08 };

static void set_addr(uint32_t a) { wrb(AH, a >> 16); wrb(AM, a >> 8); wrb(AL, a); }
static uint32_t get_addr() { return (rdw(AH - 1) & 0xff) << 16 | (rdw(AM - 1) & 0xff) << 8 | (rdw(AL - 1) & 0xff); }

// the EHS 5.6 sequence: address, toggle write/_read, select, count
static void setup(uint32_t a, bool write, int sectors, unsigned sel) {
    set_addr(a);
    unsigned dir = write ? M_WR : 0;
    wrw(CTL, (dir ^ M_WR) | sel);            // toggle: reset
    wrw(CTL, dir | sel);
    wrw(CTL, dir | sel | M_SC);
    wrw(DATA, sectors);
    wrw(CTL, dir | sel);
}

static void fresh() {
    fdc = Dev{}; acsi = Dev{};
    macc.clear(); fdc_dma_rd = acsi_dma_rd = 0;
}

static void registers() {
    printf("registers (EHS 9, GUIDE p.16-18)\n");
    wrw(CTL, M_FDC_DRQ);
    wrw(CTL, M_FDC_DRQ | M_WR);              // toggle
    unsigned st = rdw(CTL);
    ckv("after a reset: no error (bit 0 = 1), sector count zero (bit 1 = 0)", st & 3, 1);
    wrw(CTL, M_FDC_DRQ | M_WR | M_SC);
    wrw(DATA, 0x1234);
    ckv("sector count written: bit 1 = 1", rdw(CTL) & 2, 2);
    wrw(CTL, M_FDC_DRQ);                     // toggle back: reset
    ckv("toggling write/_read clears the sector count", rdw(CTL) & 2, 0);
    set_addr(0x123456);
    ckv("address counter high/mid/low", get_addr(), 0x123456);
    // the CPU reaches the controllers' registers through FF8604
    wrw(CTL, M_FDC_DRQ | 0x04);              // FDC, CA2 CA1 = 10 (sector register)
    top->cs = 1; top->rw = 0; top->a = DATA >> 1; top->uds = 1; top->lds = 1; top->din = 0x0042;
    top->eval();
    ck("a write to FF8604 selects the floppy controller", top->fdcs && !top->hdcs);
    ckv("... with its register address from mode bits 2-1", top->ca, 2);
    ck("... as a write", !top->crw);
    ckv("... and the data", top->cdout, 0x42);
    top->cs = 0; clk1();
    wrw(CTL, M_HDC | 0x02);                  // ACSI, A1 high
    top->cs = 1; top->rw = 1; top->a = DATA >> 1; top->eval();
    ck("mode bit 3: FF8604 selects the ACSI port", top->hdcs && !top->fdcs);
    ckv("... A1 from mode bit 1", top->ca & 1, 1);
    top->cs = 0; clk1();
    fdc.reg[1] = 0x77;
    wrw(CTL, M_FDC_DRQ | 0x02);
    ckv("a read of FF8604 returns the controller's register", rdw(DATA) & 0xff, 0x77);
    // the mode register is not reset by a system reset (GUIDE p.11)
    wrw(CTL, M_FDC_DRQ | M_SC);
    top->rst = 1; clk1(); top->rst = 0; clk1();
    top->cs = 1; top->rw = 0; top->a = DATA >> 1; top->uds = 1; top->lds = 1; top->din = 5; top->eval();
    ck("system reset keeps the mode: FF8604 is still the sector count", !top->fdcs && !top->hdcs);
    top->cs = 0; clk1();
}

static void floppy_read() {
    printf("floppy read, one sector (EHS 5.6, GUIDE p.18, CWIK)\n");
    fresh();
    for (int i = 0; i < 512; i++) fdc.src.push_back((uint8_t)(i * 7 + (i >> 4)));
    setup(0x10000, false, 1, M_FDC_DRQ);
    fdc.on = true;
    // watch: memory is written only in whole FIFOs
    size_t bytes_at_first_write = 0;
    bool seen = false;
    for (int i = 0; i < 20000; i++) {
        size_t before = macc.size();
        clk1();
        if (!seen && macc.size() > before) { seen = true; bytes_at_first_write = fdc.si; }
    }
    ckv("the first memory write waits for 16 bytes", bytes_at_first_write >= 16, 1);
    bool ok = true;
    for (int i = 0; i < 512; i++) ok &= mem[0x10000 + i] == fdc.src[i];
    ck("512 bytes in memory in order", ok);
    ckv("256 word writes", macc.size(), 256);
    ckv("the DMA read the FDC's data register 512 times", fdc_dma_rd, 512);
    ckv("address counter advanced 512", get_addr(), 0x10200);
    unsigned st = rdw(CTL);
    ckv("status: sector count zero, no error", st & 3, 1);
}

static void partial() {
    printf("a read that is not a multiple of 16 (GUIDE p.18)\n");
    fresh();
    for (int i = 0; i < 0x40; i++) mem[0x20000 + i] = 0xee;
    for (int i = 0; i < 20; i++) acsi.src.push_back((uint8_t)(0x30 + i));
    setup(0x20000, false, 1, 0);
    acsi.on = true;
    run(3000);
    ckv("20 bytes taken from the ACSI port (with _ACK)", acsi_dma_rd, 20);
    bool ok = true;
    for (int i = 0; i < 16; i++) ok &= mem[0x20000 + i] == acsi.src[i];
    ck("the first 16 are in memory", ok);
    ck("the last 4 are not: they wait in the FIFO", mem[0x20010] == 0xee && mem[0x20013] == 0xee);
    ckv("address counter advanced 16", get_addr(), 0x20010);
    // more bytes cross the 16-byte boundary and flush them (GUIDE p.13)
    for (int i = 0; i < 12; i++) acsi.src.push_back((uint8_t)(0x50 + i));
    run(2000);
    ok = true;
    for (int i = 0; i < 32; i++) ok &= mem[0x20000 + i] == acsi.src[i];
    ck("twelve more bytes flush them", ok);
}

static void two_fifos() {
    printf("two FIFOs (GUIDE p.11, CWIK)\n");
    fresh();
    for (int i = 0; i < 64; i++) fdc.src.push_back((uint8_t)(0xa0 + i));
    mem_delay = 1000000;                 // memory never answers
    setup(0x60000, false, 1, M_FDC_DRQ);
    fdc.on = true;
    run(3000);
    ckv("with memory stalled, 32 bytes are taken: two FIFOs of 16", fdc_dma_rd, 32);
    mem_delay = 1;
    run(3000);
    ckv("memory back: the rest", fdc_dma_rd, 64);
    bool ok = true;
    for (int i = 0; i < 64; i++) ok &= mem[0x60000 + i] == fdc.src[i];
    ck("all 64 in order", ok);
}

static void count_zero() {
    printf("a request with the sector count at zero (Hatari, 'verified on STF')\n");
    fresh();
    fdc.src = {1, 2, 3};
    setup(0x30000, false, 0, M_FDC_DRQ);
    fdc.on = true;
    run(200);
    ckv("no byte taken", fdc_dma_rd, 0);
    ckv("status bit 0: error", rdw(CTL) & 1, 0);
    ckv("reading the status does not clear it", rdw(CTL) & 1, 0);
    fdc.on = false;
    wrw(CTL, M_FDC_DRQ | M_WR);
    ckv("toggling write/_read does", rdw(CTL) & 1, 1);
}

static void acsi_write() {
    printf("ACSI write, two sectors (EHS 5.6)\n");
    fresh();
    for (int i = 0; i < 1100; i++) mem[0x40000 + i] = (uint8_t)(i * 13 + 5);
    setup(0x40000, true, 2, 0);
    run(200);
    ck("the FIFOs fill from memory before any request", !macc.empty() && !macc[0].we);
    acsi.on = true;
    run(60000);
    ckv("1024 bytes sent", acsi.got.size(), 1024);
    bool ok = acsi.got.size() == 1024;
    for (size_t i = 0; ok && i < 1024; i++) ok &= acsi.got[i] == mem[0x40000 + i];
    ck("in order", ok);
    ckv("512 word reads, none past the two sectors", macc.size(), 512);
    ckv("sector count zero", rdw(CTL) & 2, 0);
    ckv("no floppy strobes", fdc_dma_rd + fdc.got.size(), 0);
}

static void selects() {
    printf("the DRQ select and the enable (GUIDE p.17, EHS 9)\n");
    fresh();
    for (int i = 0; i < 32; i++) fdc.src.push_back(i);
    setup(0x50000, false, 1, 0);             // DRQ from the ACSI port
    fdc.on = true;
    run(300);
    ckv("mode bit 7 clear: the floppy's DRQ is ignored", fdc_dma_rd, 0);
    ckv("status bit 2 shows the ACSI DRQ (none)", rdw(CTL) & 4, 0);
    wrw(CTL, M_DIS);                         // DMA off, so the request stands
    acsi.on = true; acsi.src = {9};
    run(4);
    ckv("status bit 2 shows the ACSI DRQ", rdw(CTL) & 4, 4);
    wrw(CTL, M_DIS | M_FDC_DRQ);
    fdc.on = false;
    ckv("mode bit 7 set: bit 2 shows the floppy's (none)", rdw(CTL) & 4, 0);
    acsi.on = false;
    fresh();
    for (int i = 0; i < 32; i++) fdc.src.push_back(i);
    setup(0x50000, false, 1, M_FDC_DRQ | M_DIS);
    fdc.on = true;
    run(300);
    ckv("mode bit 6 set: DMA disabled (EHS)", fdc_dma_rd, 0);
    wrw(CTL, M_FDC_DRQ);
    run(600);
    ckv("bit 6 clear: it runs", fdc_dma_rd, 32);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vstdma;
    top->rst = 1; run(3); top->rst = 0; run(2);
    registers();
    floppy_read();
    partial();
    two_fifos();
    count_zero();
    acsi_write();
    selects();
    printf("tb_stdma: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
