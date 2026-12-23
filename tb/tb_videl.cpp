// tb_videl.cpp - VIDEL, the Falcon030's video chip.
//
// NO ATARI DOCUMENT GIVES VIDEL'S REGISTERS OR TIMING. What a document
// does say, and is checked as such [D]: the screen memory organisation
// (Falcon030 Developer Documentation, Video .1: the 1, 2, 4 and 8 plane
// modes "arranged as they are in an ST, STE or TT", 16 bits of each plane
// in adjacent words; true colour one word a pixel, RRRRRGGGGGGBBBBB),
// 262144 colours in the palette modes (Intro .3: six bits a gun), and the
// STE palette of the compatible modes (STE addendum: 4 bits a gun).
// Everything else -- where the registers are, the line and frame
// arithmetic, where the display starts in the line -- is Hatari's reading
// (falcon/videl.c) and Linux's (drivers/video/fbdev/atafb.c) and is
// marked [U], UNVERIFIED (doc/videl.md). The modes are built the way atafb
// builds them, and the frame VIDEL draws is compared dot for dot with what
// those rules and the memory's contents say it must be -- random data,
// never a flat field.
//
//     make check-videl            (VIDEL_PPM=<dir> writes each frame)
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vvidel.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static Vvidel *top;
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
    else { printf("  FAIL %s: got %ld want %ld\n", w, got, want); fails++; }
}

// ---- memory ---------------------------------------------------------------------
static std::vector<uint8_t> mem(1 << 20);
static int lat = 3, wait_n;
static void mem_drive() {
    top->vack = 0;
    if (top->vload) {
        if (wait_n++ >= lat) {
            wait_n = 0;
            uint32_t a = ((uint32_t)top->vaddr << 3) & (mem.size() - 1);
            uint64_t d = 0;
            for (int i = 0; i < 8; i++) d = d << 8 | mem[a + i];
            top->vdata = d;
            top->vack = 1;
        }
    } else wait_n = 0;
}

// ---- the picture ------------------------------------------------------------------
struct dot { bool de, hs, vs, bl; uint32_t rgb; };
static std::vector<dot> dots;        // since the last clear
static bool recording, rec_underrun;
static long vbls, hbls, reps, rec_vbl, rec_hbl, rec_acks;
static int dotdiv = 1;
static void clk1() {
    top->dot_en = (clocks % dotdiv) == 0;
    mem_drive();
    if (recording && top->vack && top->vload) rec_acks++;
    bool d = top->dot_en;
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    clocks++;
    if (top->vbl) vbls++;
    if (top->hbl) hbls++;
    if (top->line_rep) reps++;
    if (recording) { rec_vbl += top->vbl; rec_hbl += top->hbl; rec_underrun |= top->underrun; }
    if (d && recording)
        dots.push_back({(bool)top->de, (bool)top->hsync, (bool)top->vsync, (bool)top->blank,
                        (uint32_t)top->r << 16 | (uint32_t)top->g << 8 | top->b});
}
static void run(long n) { for (long i = 0; i < n; i++) clk1(); }

// ---- registers ------------------------------------------------------------------------
static void wrw(uint32_t addr, unsigned v) {           // $FF82xx or $FF98xx
    bool pal = (addr & 0xff00) >= 0x9800;
    top->cs = !pal; top->cs_pal = pal; top->rw = 0;
    top->a = ((addr & (pal ? 0x3ff : 0xff)) >> 1);
    top->uds = 1; top->lds = 1; top->din = v;
    clk1();
    top->cs = 0; top->cs_pal = 0;
}
static void wrb(uint32_t addr, unsigned v) {
    top->cs = 1; top->cs_pal = 0; top->rw = 0; top->a = (addr & 0xff) >> 1;
    top->uds = !(addr & 1); top->lds = addr & 1; top->din = v * 0x101;
    clk1();
    top->cs = 0;
}
static unsigned rdw(uint32_t addr) {
    bool pal = (addr & 0xff00) >= 0x9800;
    top->cs = !pal; top->cs_pal = pal; top->rw = 1;
    top->a = ((addr & (pal ? 0x3ff : 0xff)) >> 1); top->uds = 1; top->lds = 1;
    top->eval();
    unsigned v = top->dout_oe ? top->dout : 0xdead;
    clk1();
    top->cs = 0; top->cs_pal = 0;
    return v;
}
static void reset() { top->rst = 1; run(4); top->rst = 0; run(2); }

// ---- the reference: a mode, and what it must draw -------------------------------------
struct mode {
    int mon;           // 2 VGA, 1 RGB
    int bpp;           // 1 2 4 8 16
    bool st;           // ST-compatible (STE palette)
    int stshift;
    int plen;          // master clocks a pixel: 1, 2, 4
    int xres, yres;
    int lof;           // words
    bool dbl;
    bool shortoffs;
    int bank;
    // computed
    int hp, L, hht, hbb, hbe, hdb, hde, hss;
    int vft, vbb, vbe, vdb, vde, vss;
    int gs;            // where the display starts, master clocks into the line [U]
};
// atafb's rules (falcon_decode_var), unverified
static void build(mode &m, int gs, int margin_r, int lines_top, int lines_bot) {
    int pl_sel = m.plen == 4 ? 0 : m.plen == 2 ? 1 : 2;
    m.hp = m.st ? 16 : pl_sel == 0 ? 4 : pl_sel == 1 ? 2 : (m.mon == 2 ? 2 : 1);
    int base_off = m.shortoffs ? 64 : 128;
    int hdb_off, hde_off;
    if (m.bpp == 16 && !m.st) { hdb_off = base_off + 16 * m.plen + m.hp; hde_off = 0; }
    else {
        hde_off = (128 / m.bpp + 2) * m.plen;
        hdb_off = m.st ? 64 + base_off + (128 / m.bpp + 2) * m.plen + m.hp
                       : base_off + (128 / m.bpp + 18) * m.plen + m.hp;
    }
    // the display can only start where HDB's unit lands
    gs += ((hdb_off - gs) % m.hp + m.hp) % m.hp;
    int width = m.xres * m.plen;                     // master clocks of display
    int hh = (gs + width + margin_r + 2 * m.hp - 1) / (2 * m.hp) + 1;   // a halfline, units
    m.hht = hh - 2;
    m.L = 2 * hh * m.hp;
    m.gs = gs;
    // HDB: gs = (u * hp + hdb_off) mod L, u = hdb or hdb + hh (bit 9)
    m.hdb = -1;
    for (int u = 0; u < 2 * hh && m.hdb < 0; u++)
        if ((u * m.hp + hdb_off) % m.L == gs) m.hdb = u < hh ? u : 0x200 | (u - hh);
    // HDE: ge = ((hde + hh) * hp + hde_off) mod L
    int ge = (gs + width) % m.L;
    m.hde = -1;
    for (int u = 0; u < 512 && m.hde < 0; u++)
        if ((u + hh) * m.hp + hde_off < 3 * m.L && (((u + hh) * m.hp + hde_off) % m.L) == ge) m.hde = u;
    m.hbe = gs / m.hp;                               // border starts at the display
    m.hbb = (gs + width + m.hp - 1) / m.hp - hh;     // blanked after it
    m.hss = hh - 2;                                  // the sync: the line's last two units
    // vertical, halflines (non-interlaced): every Vxx odd (atafb)
    m.vbe = 2 * lines_top + 1;
    m.vdb = m.vbe;
    m.vde = m.vdb + 2 * m.yres * (m.dbl ? 2 : 1);
    m.vbb = m.vde;
    m.vft = m.vbb + 2 * lines_bot - 2;            // VFT + 1 even (atafb)
    m.vss = m.vft - 3;
}
static void program(const mode &m, uint32_t base) {
    if (m.st) {
        wrb(0x8260, m.stshift);
    } else {
        wrw(0x8266, m.bpp == 16 ? 0x100 : m.bpp == 8 ? 0x10 : m.bpp == 1 ? 0x400 : m.bank);
    }
    wrw(0x8282, m.hht); wrw(0x8284, m.hbb); wrw(0x8286, m.hbe); wrw(0x8288, m.hdb);
    wrw(0x828a, m.hde); wrw(0x828c, m.hss);
    wrw(0x82a2, m.vft); wrw(0x82a4, m.vbb); wrw(0x82a6, m.vbe); wrw(0x82a8, m.vdb);
    wrw(0x82aa, m.vde); wrw(0x82ac, m.vss);
    wrw(0x82c0, (m.shortoffs ? 0x100 : 0) | 0x80 | (m.mon == 2 ? 6 : 0));
    int pl_sel = m.plen == 4 ? 0 : m.plen == 2 ? 1 : 2;
    wrw(0x82c2, pl_sel << 2 | (m.dbl ? 1 : 0));
    wrw(0x8210, m.xres * m.bpp / 16);
    wrw(0x820e, m.lof);
    wrb(0x8201, base >> 16); wrb(0x8203, base >> 8); wrb(0x820d, base);
}
static uint32_t falpal[256], stpal[16];
static uint32_t expect_px(const mode &m, uint32_t base, int x, int y) {
    int line = m.dbl ? y / 2 : y;
    uint32_t la = base + (uint32_t)line * (m.xres * m.bpp / 16 + m.lof) * 2;
    if (m.bpp == 16) {
        uint16_t w = mem[la + 2 * x] << 8 | mem[la + 2 * x + 1];
        int r5 = w >> 11, g6 = (w >> 5) & 63, b5 = w & 31;   // [D] RRRRRGGGGGGBBBBB
        return (uint32_t)(r5 << 3 | r5 >> 2) << 16 | (g6 << 2 | g6 >> 4) << 8 | (b5 << 3 | b5 >> 2);
    }
    // [D] 16 pixels' planes in adjacent words, plane 0 the index's bit 0
    uint32_t ga = la + (x / 16) * 2 * m.bpp;
    int idx = 0;
    for (int p = 0; p < m.bpp; p++) {
        uint16_t w = mem[ga + 2 * p] << 8 | mem[ga + 2 * p + 1];
        idx |= ((w >> (15 - x % 16)) & 1) << p;
    }
    if (m.st) return stpal[idx & 15];
    if (m.bpp == 4) idx |= m.bank << 4;             // [U] the colour bank
    return falpal[idx];
}
// the Falcon palette: 6 bits a gun [D: 262144 colours], written as the
// register's RRRRRR00 GGGGGG00 00000000 BBBBBB00 [U: Hatari]
static void load_falpal() {
    for (int i = 0; i < 256; i++) {
        int r = rand() & 63, g = rand() & 63, b = rand() & 63;
        wrw(0x9800 + 4 * i, r << 10 | g << 2);
        wrw(0x9802 + 4 * i, b << 2);
        falpal[i] = (uint32_t)(r << 2 | r >> 4) << 16 | (g << 2 | g >> 4) << 8 | (b << 2 | b >> 4);
    }
}
static void load_stpal() {
    for (int i = 0; i < 16; i++) {
        int v = rand() & 0xfff;
        wrw(0x8240 + 2 * i, v);
        // [D] 4 bits a gun; [U] Hatari's bit order: bit 3 the least significant
        auto ex = [](int n) { int k = ((n & 7) << 1) | (n >> 3); return k << 4 | k; };
        stpal[i] = (uint32_t)ex(v >> 8 & 15) << 16 | ex(v >> 4 & 15) << 8 | ex(v & 15);
    }
}

// one frame, cut at the vertical sync's rising edges
struct frame { int lines_total = 0, de_lines = 0, de_w = -1; bool w_ok = true; long dots = 0;
               long vbl = 0, hbl = 0, first_de = -1, acks = 0; bool underrun = false;
               long hs_period = -1; std::vector<std::vector<uint32_t>> rows; long de_from_hs = -1; };
static frame grab(const mode &m) {
    // wait for a vertical sync, then record to the next one
    while (!top->vsync) clk1();
    while (top->vsync) clk1();
    dots.clear(); recording = true; rec_vbl = rec_hbl = 0; rec_underrun = false; rec_acks = 0;
    while (!top->vsync) clk1();
    while (top->vsync) clk1();
    recording = false;
    frame f;
    f.dots = dots.size();
    f.vbl = rec_vbl; f.hbl = rec_hbl; f.underrun = rec_underrun; f.acks = rec_acks;
    std::vector<uint32_t> row;
    bool pde = false; long last_hs = -1, prev_hs = -1; bool phs = false;
    for (size_t i = 0; i < dots.size(); i++) {
        const dot &d = dots[i];
        if (d.hs && !phs) { prev_hs = last_hs; last_hs = (long)i; if (prev_hs >= 0) f.hs_period = last_hs - prev_hs; }
        phs = d.hs;
        if (d.de) {
            if (f.first_de < 0) f.first_de = (long)i;
            if (!pde && f.de_from_hs < 0 && last_hs >= 0) f.de_from_hs = (long)i - last_hs;
            row.push_back(d.rgb);
        }
        if (!d.de && pde) {
            if (f.de_w < 0) f.de_w = (int)row.size();
            else if ((int)row.size() != f.de_w) f.w_ok = false;
            f.rows.push_back(row); row.clear(); f.de_lines++;
        }
        pde = d.de;
    }
    (void)m;
    return f;
}
static long compare(const mode &m, uint32_t base, const frame &f) {
    long bad = 0;
    for (int y = 0; y < (int)f.rows.size() && y < m.yres * (m.dbl ? 2 : 1); y++)
        for (int x = 0; x < (int)f.rows[y].size() && x < m.xres; x++)
            if ((f.rows[y][x] & 0xffffff) != expect_px(m, base, x, y)) {
                if (bad < 5) printf("    (%d,%d): %06x want %06x\n", x, y, f.rows[y][x], expect_px(m, base, x, y));
                bad++;
            }
    return bad;
}
static void ppm(const char *name, const frame &f) {
    const char *dir = getenv("VIDEL_PPM");
    if (!dir || f.rows.empty()) return;
    std::string p = std::string(dir) + "/" + name + ".ppm";
    FILE *o = fopen(p.c_str(), "wb");
    if (!o) return;
    fprintf(o, "P6 %d %d 255\n", f.de_w, (int)f.rows.size());
    for (auto &r : f.rows) for (uint32_t v : r) { fputc(v >> 16, o); fputc(v >> 8, o); fputc(v, o); }
    fclose(o);
}
static void fill_random(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i++) mem[(a + i) & (mem.size() - 1)] = rand(); }

static void test_mode(const char *name, mode m, uint32_t base, int gs) {
    printf("%s\n", name);
    build(m, gs, 24, 3, 4);
    program(m, base);
    long ur0 = top->underrun;
    (void)ur0;
    frame f = grab(m);   // the first whole frame may straddle the programming
    f = grab(m);
    char w[200];
    snprintf(w, sizeof w, "[U] a line is 2 x (HHT + 2) x %d master clocks: %d", m.hp, m.L);
    ckv(w, f.hs_period, m.L);
    snprintf(w, sizeof w, "[U] a frame is VFT + 1 halflines: %d lines", (m.vft + 1) / 2);
    ckv(w, f.dots, (long)(m.vft + 1) * m.L / 2);
    ckv("[U] DE lines: VDE - VDB halflines (doubled lines twice)", f.de_lines, m.yres * (m.dbl ? 2 : 1));
    ck("[U] every DE line the same width", f.w_ok);
    snprintf(w, sizeof w, "[U] DE width: the display's %d pixels x %d dots", m.xres, m.plen);
    ckv(w, f.de_w, (long)m.xres * m.plen);
    snprintf(w, sizeof w, "[U] the display starts %d dots into the line (atafb's offsets)", m.gs);
    ckv(w, ((f.de_from_hs - (long)((m.hht + 2) - m.hss) * m.hp) % m.L + m.L) % m.L, m.gs);
    ck("[U] HDB and HDE solvable for this mode", m.hdb >= 0 && m.hde >= 0);
    snprintf(w, sizeof w, "[U] the first display line is halfline VDB (%d) of the frame", m.vdb);
    // (the recording starts a dot after vsync falls: + 1)
    ckv(w, f.first_de + 1, (long)m.vdb * m.L / 2 + m.gs);
    // fold the pixel length: one sample per pixel
    frame g = f;
    for (auto &r : g.rows) { std::vector<uint32_t> s; for (size_t i = 0; i < r.size(); i += m.plen) s.push_back(r[i]); r = s; }
    g.de_w = f.de_w / m.plen;
    long bad = compare(m, base, g);
    ckv("[D] every pixel: the memory's planes/words through the palette", bad, 0);
    ck("no underrun", !f.underrun);
    {
        // [U] a line reads its own words: VWRAP from its address, in
        // 64-bit entries, and nothing past them
        long want = 0;
        int wpl = m.xres * m.bpp / 16;
        for (int y = 0; y < m.yres * (m.dbl ? 2 : 1); y++) {
            int line = m.dbl ? y / 2 : y;
            uint32_t la = base + (uint32_t)line * (wpl + m.lof) * 2;
            want += (((la >> 1) & 3) + wpl + 3) >> 2;
        }
        ckv("[U] the fetch reads each line's words and no more (64-bit loads a frame)", f.acks, want);
    }
    ppm(name, g);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vvidel;
    srand(12345);
    top->mon = 2;
    reset();

    printf("registers\n");
    wrb(0x820d, 0x40);
    wrb(0x8201, 0x12);
    ckv("[U] writing the base's high byte clears the low byte (Hatari)", rdw(0x820c) & 0xff, 0);
    wrb(0x8203, 0x34); wrb(0x820d, 0x57);
    ckv("[U] base mid", rdw(0x8202) & 0xff, 0x34);
    ckv("[U] base low: even", rdw(0x820c) & 0xff, 0x56);
    wrw(0x9800 + 4 * 7, 0xffff); wrw(0x9802 + 4 * 7, 0xffff);
    ckv("[U] palette: RRRRRR00 GGGGGG00, the unused bits read 0", rdw(0x9800 + 4 * 7), 0xfcfc);
    ckv("[U] palette: 00000000 BBBBBB00", rdw(0x9802 + 4 * 7), 0x00fc);
    wrw(0x8250, 0xfabc);
    ckv("[D] STE palette: 12 bits", rdw(0x8250), 0x0abc);
    wrw(0x8282, 0x3c6); ckv("[U] HHT: 9 bits", rdw(0x8282), 0x1c6);
    wrw(0x8288, 0xfff); ckv("[U] HDB: 10 bits", rdw(0x8288), 0x3ff);
    wrw(0x82a2, 0xffff); ckv("[U] VFT: 11 bits", rdw(0x82a2), 0x7ff);
    wrw(0x820e, 0xffff); ckv("[U] line offset: 9 bits", rdw(0x820e), 0x1ff);
    wrw(0x8210, 0xffff); ckv("[U] line width: 10 bits", rdw(0x8210), 0x3ff);
    wrb(0x8260, 1);
    ckv("[U] writing the ST shift mode sets the line width (Hatari's table, VGA)", rdw(0x8210), 0x50);
    ckv("[U] ... and the video mode", rdw(0x82c2), 0x9);
    wrw(0x8266, 0x0410);
    ckv("[U] Falcon shift mode reads back", rdw(0x8266), 0x0410);

    reset();
    printf("the power-on mode: EmuTOS's 640x480, 16 colours, VGA [U: not the chip's]\n");
    {
        load_falpal();
        mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 640; m.yres = 480; m.shortoffs = true;
        fill_random(0x10000, 640 * 480 / 2);
        wrb(0x8201, 0x01); wrb(0x8203, 0x00);
        vbls = 0; hbls = 0;
        frame f = grab(m);
        f = grab(m);
        ckv("[U] 800 master clocks a line (VGA: 25.175 MHz / 31.47 kHz)", f.hs_period, 800);
        ckv("[U] 525 lines a frame", f.dots, 525L * 800);
        ckv("[U] 480 lines of display", f.de_lines, 480);
        ckv("[U] 640 dots of display", f.de_w, 640);
        m.hp = 2; m.L = 800; m.dbl = false; m.lof = 0;
        ckv("[D] every pixel", compare(m, 0x10000, f), 0);
        ckv("[U] one VBL a frame", f.vbl, 1);
        ckv("[U] one HBL a line", f.hbl, 525);
        ck("no underrun", !f.underrun);
        ppm("emutos-vga16", f);
    }

    reset(); load_falpal(); load_stpal();
    fill_random(0x20000, 0x40000);
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 96; m.yres = 12; m.shortoffs = true;
      test_mode("16 colours, Falcon palette", m, 0x20000, 40); }
    { mode m{}; m.mon = 2; m.bpp = 8; m.plen = 1; m.xres = 96; m.yres = 12; m.shortoffs = true;
      test_mode("256 colours", m, 0x20100, 46); }
    // (no 4-colour Falcon-palette mode: 2 planes are the ST-compatible
    // mode's alone -- Hatari's note, and atafb sets the ST shifter for them)
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 96; m.yres = 10; m.shortoffs = false;
      test_mode("16 colours, long offsets", m, 0x20208, 60); }
    { mode m{}; m.mon = 2; m.bpp = 1; m.plen = 1; m.xres = 128; m.yres = 10; m.shortoffs = true;
      test_mode("2 colours", m, 0x20300, 42); }
    { mode m{}; m.mon = 2; m.bpp = 16; m.plen = 2; m.xres = 48; m.yres = 10; m.shortoffs = true;
      test_mode("true colour, two master clocks a pixel", m, 0x20400, 52); }
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 64; m.yres = 8; m.shortoffs = true; m.bank = 5;
      test_mode("16 colours from bank 5", m, 0x20500, 40); }
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 64; m.yres = 8; m.shortoffs = true; m.lof = 12;
      test_mode("a line offset of 12 words", m, 0x20600, 40); }
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 64; m.yres = 6; m.shortoffs = true; m.dbl = true;
      reps = 0;
      test_mode("doubled lines", m, 0x20700, 40);
      ck("[U] a doubled line's second showing is announced (line_rep)", reps >= 6); }
    { mode m{}; m.mon = 1; m.bpp = 4; m.plen = 4; m.xres = 32; m.yres = 6; m.shortoffs = false;
      test_mode("RGB, four master clocks a pixel", m, 0x20800, 240); }
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 48; m.yres = 6; m.shortoffs = true;
      m.st = true; m.stshift = 0;
      test_mode("ST-compatible 16 colours: the STE palette", m, 0x20900, 320); }
    { mode m{}; m.mon = 2; m.bpp = 2; m.plen = 1; m.xres = 64; m.yres = 6; m.shortoffs = true;
      m.st = true; m.stshift = 1;
      test_mode("ST-compatible 4 colours", m, 0x20a00, 320); }
    { mode m{}; m.mon = 2; m.bpp = 4; m.plen = 1; m.xres = 64; m.yres = 6; m.shortoffs = true;
      // a base that is not 8-byte aligned
      test_mode("a base two words into a 64-bit word", m, 0x20b04, 40); }

    printf("the counters\n");
    {
        unsigned v1 = rdw(0x82a0); run(2000); unsigned v2 = rdw(0x82a0);
        ck("[U] VFC moves", v1 != v2);
        unsigned h1 = rdw(0x8280); run(3); unsigned h2 = rdw(0x8280);
        ck("[U] HHC moves", h1 != h2);
    }
    printf("a slow memory: the underrun flag\n");
    {
        mode m{}; m.mon = 2; m.bpp = 8; m.plen = 1; m.xres = 64; m.yres = 6; m.shortoffs = true;
        build(m, 46, 24, 3, 4); program(m, 0x20000);
        lat = 40;
        grab(m);
        ck("data later than the pixels need: underrun", grab(m).underrun);
        lat = 3;
        grab(m);
        ck("fast enough again: the flag clears at the next frame", !grab(m).underrun);
    }

    printf("tb_videl: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
