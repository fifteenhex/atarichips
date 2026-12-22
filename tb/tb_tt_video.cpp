// tb_tt_video.cpp - TTVIDEO and the MCU's video counter, checked against
// the TT030 Hardware Reference Manual (HRM, June 1990, the page numbers
// of the scan in /workspace/files/atarichips-refs/tt030-hrm/), the TT030
// Field Service Manual (FSM) and the TT030 Companion (doc/tt_shifter.md).
//
//     make check-tt_video
//
// Every pixel expectation is computed here from the documents'
// description of the display -- 1, 2, 4 or 8 planes of interleaved
// 16-bit words, plane 0 first in RAM and the least significant bit of
// the index (HRM p.12), the leftmost pixel in bit 15 -- applied to the
// bytes this testbench put in RAM, and compared with every dot the core
// drew. None was obtained by running the core.
//
// The line and frame timing is not in any document found; the checks of
// it (marked "timing table") hold the core to the table in
// doc/tt_shifter.md, which is a choice and listed there as unverified.
//
// Pictures: set TT_PPM=<dir> to have each captured frame written as a
// PPM, to look at.
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include "Vtt_video.h"
#include "verilated.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static Vtt_video *top;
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

// ---- the board: ST RAM and its answer to the display fetch -------------

static std::vector<uint8_t> ram(4u << 20);
static int mem_lat = 3;          // core clocks from request to answer
static int mem_wait;

static void mem_drive() {
    top->mem_ack = 0;
    if (top->mem_req) {
        if (mem_wait < mem_lat) { mem_wait++; return; }
        uint32_t a = ((uint32_t)top->mem_addr << 3) & (ram.size() - 1);
        uint64_t d = 0;
        for (int i = 0; i < 8; i++) d = (d << 8) | ram[a + i];
        top->mem_data = d;
        top->mem_ack = 1;
        mem_wait = 0;
    } else
        mem_wait = 0;
}

static const int DIV = 2;        // core clocks per dot
static int phase;
static uint64_t clocks;

// one core clock. The memory answer is decided on the request as it
// stood before the edge, like a synchronous memory controller.
static void clk1() {
    top->dot_en = phase == 0;
    mem_drive();
    top->clk = 0; top->eval();
    top->clk = 1; top->eval();
    phase = (phase + 1) % DIV;
    clocks++;
}

// ---- register access ----------------------------------------------------

// `addr` is the full $FF8xxx address; byte accesses pick the lane.
static void bus(uint32_t addr, bool rd, int size, unsigned data) {
    top->rw = rd;
    top->a = (addr >> 1) & 0x1ff;
    unsigned off = addr & 0xffff;
    bool shf = (off >= 0x8240 && off <= 0x8263) || (off >= 0x8400 && off <= 0x85ff);
    bool mcu = off <= 0x8001 || (off >= 0x8200 && off <= 0x820f);
    top->cs_shf = shf;
    top->cs_mcu = mcu;
    if (size == 2) { top->uds = 1; top->lds = 1; top->din = data; }
    else if (addr & 1) { top->uds = 0; top->lds = 1; top->din = (data & 0xff) * 0x101; }
    else { top->uds = 1; top->lds = 0; top->din = (data & 0xff) * 0x101; }
}
static void wr16(uint32_t addr, unsigned d) {
    // an access is a core clock between two dots
    while (phase == 0) clk1();
    bus(addr, false, 2, d);
    top->dot_en = 0; mem_drive();
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    phase = (phase + 1) % DIV; clocks++;
    top->cs_shf = 0; top->cs_mcu = 0;
}
static void wr8(uint32_t addr, unsigned d) {
    while (phase == 0) clk1();
    bus(addr, false, 1, d);
    top->dot_en = 0; mem_drive();
    top->clk = 0; top->eval(); top->clk = 1; top->eval();
    phase = (phase + 1) % DIV; clocks++;
    top->cs_shf = 0; top->cs_mcu = 0;
}
static unsigned rd16(uint32_t addr) {
    bus(addr, true, 2, 0);
    top->eval();
    unsigned v = top->dout_oe ? top->dout : 0xdead0000;
    top->cs_shf = 0; top->cs_mcu = 0;
    top->eval();
    return v;
}
static unsigned rd8(uint32_t addr) {
    unsigned v = rd16(addr & ~1u);
    if (v >> 16) return v;
    return (addr & 1) ? (v & 0xff) : (v >> 8);
}
static unsigned oe_at(uint32_t addr) {
    bus(addr, true, 2, 0);
    top->eval();
    unsigned v = top->dout_oe;
    top->cs_shf = 0; top->cs_mcu = 0;
    top->eval();
    return v;
}

// ---- capture ------------------------------------------------------------

struct Dot { uint8_t r, g, b, de, blank, hs, vs; };
struct Frame {
    std::vector<std::vector<Dot>> lines;   // split at each HSYNC rise
    int hires_dots = 0;
};

static int last_vs = 0, last_hs = 0;

// run to the next VSYNC rise
static void to_vsync() {
    for (long n = 0; n < 20000000; n++) {
        int pv = top->vsync;
        clk1();
        if (top->dot_en == 0 && phase == 1) {}   // sampled below
        if (!pv && top->vsync) return;
    }
    ck("VSYNC arrives", false);
}

// capture one frame: from this VSYNC rise to the next
static Frame capture() {
    Frame f;
    to_vsync();
    f.lines.emplace_back();
    for (long n = 0; n < 20000000; n++) {
        int pv = top->vsync, ph = top->hsync;
        bool dot = phase == 0;
        clk1();
        if (!dot) continue;
        if (!pv && top->vsync) break;
        if (!ph && top->hsync) f.lines.emplace_back();
        Dot d{top->r, top->g, top->b, top->de, top->blank, top->hsync, top->vsync};
        f.lines.back().push_back(d);
        if (top->hires) f.hires_dots++;
    }
    return f;
}

struct RGB { uint8_t r, g, b; bool operator==(const RGB &o) const { return r == o.r && g == o.g && b == o.b; } };

// the active picture: DE dots, line by line
static std::vector<std::vector<RGB>> active(const Frame &f) {
    std::vector<std::vector<RGB>> img;
    for (auto &l : f.lines) {
        std::vector<RGB> row;
        for (auto &d : l) if (d.de) row.push_back({d.r, d.g, d.b});
        if (!row.empty()) img.push_back(row);
    }
    return img;
}

static void ppm(const Frame &f, const char *name) {
    const char *dir = getenv("TT_PPM");
    if (!dir) return;
    // the visible window: non-blank dots, line by line
    std::vector<std::vector<RGB>> img;
    size_t w = 0;
    for (auto &l : f.lines) {
        std::vector<RGB> row;
        for (auto &d : l) if (!d.blank) row.push_back({d.r, d.g, d.b});
        if (!row.empty()) { w = std::max(w, row.size()); img.push_back(row); }
    }
    std::string p = std::string(dir) + "/" + name + ".ppm";
    FILE *o = fopen(p.c_str(), "wb");
    if (!o) return;
    fprintf(o, "P6\n%zu %zu\n255\n", w, img.size());
    for (auto &row : img)
        for (size_t x = 0; x < w; x++) {
            RGB c = x < row.size() ? row[x] : RGB{0, 0, 0};
            fputc(c.r, o); fputc(c.g, o); fputc(c.b, o);
        }
    fclose(o);
    printf("  (wrote %s)\n", p.c_str());
}

// ---- the documents' model of the display --------------------------------

struct Mode { int code, w, h, planes, dotsx, linesy; const char *name; };
// HRM p.11: TT shift mode mmm, resolution and planes. dotsx / linesy:
// how many dots and display lines one pixel takes, which is the
// line-doubling choice in doc/tt_shifter.md (UNVERIFIED).
static const Mode modes[] = {
    {0, 320, 200, 4, 2, 2, "ST low"},
    {1, 640, 200, 2, 1, 2, "ST medium"},
    {2, 640, 400, 1, 1, 1, "ST high (duochrome)"},
    {4, 640, 480, 4, 1, 1, "TT medium"},
    {6, 1280, 960, 1, 1, 1, "TT high"},
    {7, 320, 480, 8, 2, 1, "TT low"},
};

static uint16_t ttpal[256];      // what this testbench wrote

// HRM p.12: plane 0 appears first in RAM and is the least significant
// bit; the planes are interleaved 16-bit words; bit 15 is the left pixel.
static unsigned pixel_index(uint32_t base, const Mode &m, int x, int y) {
    unsigned lb = m.w * m.planes / 8;
    uint32_t a = base + y * lb + (x / 16) * m.planes * 2;
    unsigned idx = 0;
    for (int p = 0; p < m.planes; p++) {
        unsigned wd = ram[a + 2 * p] << 8 | ram[a + 2 * p + 1];
        idx |= ((wd >> (15 - x % 16)) & 1) << p;
    }
    return idx;
}

static RGB of_entry(uint16_t e, bool hyper) {
    if (hyper) { uint8_t gy = e & 0xff; return {gy, gy, gy}; }   // HRM p.11 / Companion _EsetGray
    uint8_t r = (e >> 8) & 15, g = (e >> 4) & 15, b = e & 15;
    return {uint8_t(r * 17), uint8_t(g * 17), uint8_t(b * 17)};
}

// the colour of an index in mode m with ST palette bank `bank`
static RGB expect_colour(const Mode &m, unsigned idx, int bank, bool hyper) {
    switch (m.code) {
    case 7: return of_entry(ttpal[idx], hyper);                     // all 256 directly
    case 2: {                                                       // duochrome: 254 '0', 255 '1'
        unsigned inv = (ttpal[0] >> 1) & 1;                         // bit 1 of entry 0 (Companion)
        return of_entry(ttpal[254 + (idx ^ inv)], hyper);
    }
    case 6: return idx ? RGB{0, 0, 0} : RGB{255, 255, 255};         // monochrome
    default: return of_entry(ttpal[bank * 16 + idx], hyper);        // the ST palette bank (HRM p.11)
    }
}

// compare every DE dot of a frame with the documents' picture
static void check_picture(const char *what, const Frame &f, const Mode &m, uint32_t base,
                          int bank, bool hyper) {
    auto img = active(f);
    char msg[160];
    snprintf(msg, sizeof msg, "%s: %d active lines (%d lines x %d)", what, m.h * m.linesy, m.h, m.linesy);
    ckv(msg, img.size(), m.h * m.linesy);
    int badw = 0, bad = 0, first_bad_x = -1, first_bad_y = -1;
    for (size_t y = 0; y < img.size(); y++) {
        if ((int)img[y].size() != m.w * m.dotsx) { badw++; continue; }
        for (int x = 0; x < m.w * m.dotsx; x++) {
            int px = x / m.dotsx, py = y / m.linesy;
            RGB want = expect_colour(m, pixel_index(base, m, px, py), bank, hyper);
            if (!(img[y][x] == want)) {
                if (bad++ == 0) { first_bad_x = x; first_bad_y = y; }
            }
        }
    }
    snprintf(msg, sizeof msg, "%s: every active line %d dots", what, m.w * m.dotsx);
    ckv(msg, badw, 0);
    snprintf(msg, sizeof msg, "%s: every dot the documents' colour", what);
    ck(msg, bad == 0);
    if (bad) {
        int px = first_bad_x / m.dotsx, py = first_bad_y / m.linesy;
        RGB want = expect_colour(m, pixel_index(base, m, px, py), bank, hyper);
        RGB got = img[first_bad_y][first_bad_x];
        printf("       %d wrong; first at dot %d line %d: got %02x%02x%02x want %02x%02x%02x (index %u)\n",
               bad, first_bad_x, first_bad_y, got.r, got.g, got.b, want.r, want.g, want.b,
               pixel_index(base, m, px, py));
    }
}

// ---- helpers --------------------------------------------------------------

static void set_tt(int i, uint16_t c) { ttpal[i] = c & 0xfff; wr16(0xff8400 + 2 * i, c); }
static void set_base(uint32_t a) {
    wr8(0xff8201, a >> 16); wr8(0xff8203, a >> 8); wr8(0xff820d, a);
}
static void set_mode(int m, int bank, bool hyper = false, bool smear = false) {
    wr16(0xff8262, (smear << 15) | (hyper << 12) | (m << 8) | bank);
}
static uint32_t rng = 12345;
static uint32_t rnd() { rng = rng * 1103515245 + 12345; return rng >> 8; }

// fill a picture so that index(x,y) = f(x,y): the planar encoding done the
// documents' way (pixel_index() reads it back)
template <class F>
static void paint(uint32_t base, const Mode &m, F fn) {
    unsigned lb = m.w * m.planes / 8;
    for (int y = 0; y < m.h; y++)
        for (int x = 0; x < m.w; x++) {
            unsigned idx = fn(x, y);
            uint32_t a = base + y * lb + (x / 16) * m.planes * 2;
            for (int p = 0; p < m.planes; p++) {
                unsigned bit = 15 - x % 16;
                unsigned wd = ram[a + 2 * p] << 8 | ram[a + 2 * p + 1];
                wd = (wd & ~(1u << bit)) | (((idx >> p) & 1) << bit);
                ram[a + 2 * p] = wd >> 8; ram[a + 2 * p + 1] = wd;
            }
        }
}

// The timing class changes at the top of a frame, and capture() starts
// at one, so nothing is needed between a mode write and a capture; this
// is where a delay would go if the chip needed one.
static void settle_mode() {}

// ---- the checks -----------------------------------------------------------

static void registers() {
    printf("registers (HRM p.24, Companion VIDEO)\n");
    set_mode(0, 0);
    // TT palette: 12 bits, ---- rrrR gggG bbbB
    wr16(0xff8400 + 2 * 37, 0xfabc);
    ckv("TT palette 37 reads back its 12 bits", rd16(0xff8400 + 2 * 37), 0x0abc);
    wr16(0xff8400 + 2 * 255, 0x0123);
    ckv("TT palette 255 is the last entry", rd16(0xff85fe), 0x0123);
    ckv("TT palette 37 untouched by 255", rd16(0xff8400 + 2 * 37), 0x0abc);
    // ST palette: ---- Rrrr Gggg Bbbb, capital = least significant bit
    set_mode(0, 3);
    wr16(0xff8240 + 2 * 5, 0x0987);   // R=1001 -> value 0011 ; G=1000 -> 0001 ; B=0111 -> 1110
    ckv("ST palette 5 in bank 3 is TT entry 53, bits reordered",
        rd16(0xff8400 + 2 * 53), (0x3 << 8) | (0x1 << 4) | 0xe);
    ckv("ST palette 5 reads back in ST order", rd16(0xff824a), 0x0987);
    wr16(0xff8400 + 2 * 54, 0x0f1e);  // r=1111 g=0001 b=1110
    ckv("TT entry 54 seen through ST palette 6 of bank 3",
        rd16(0xff824c), (0xf << 8) | (0x8 << 4) | 0x7);
    set_mode(0, 4);
    ckv("bank 4: ST palette 6 is now TT entry 70", rd16(0xff824c),
        ((rd16(0xff8400 + 2 * 70) & 0x111) << 3 | (rd16(0xff8400 + 2 * 70) & 0xeee) >> 1));
    // byte writes go to their own lane
    wr16(0xff8400, 0x0000);
    wr8(0xff8400, 0x0c);
    ckv("byte write to the even address sets only red", rd16(0xff8400), 0x0c00);
    wr8(0xff8401, 0x5a);
    ckv("byte write to the odd address sets only green and blue", rd16(0xff8400), 0x0c5a);
    // shift mode registers
    set_mode(7, 9, true, true);
    ckv("TT shift mode reads back s--h -mmm ---- bbbb", rd16(0xff8262), 0x9709);
    set_mode(4, 2);
    ckv("TT shift mode: TT medium, bank 2", rd16(0xff8262), 0x0402);
    wr8(0xff8260, 0x01);
    ckv("ST shift mode write: medium", rd8(0xff8260), 0x01);
    ckv("... and the TT shift mode follows it (mode 001, bank kept)", rd16(0xff8262), 0x0102);
    set_mode(2, 2);
    ckv("TT shift mode 010 seen as ST high", rd8(0xff8260), 0x02);
    wr8(0xff8263, 0x0b);
    ckv("byte write to FF8263 sets the bank alone", rd16(0xff8262), 0x020b);
    wr8(0xff8262, 0x04);
    ckv("byte write to FF8262 sets the mode and keeps the bank", rd16(0xff8262), 0x040b);
    ckv("$FF8264 is not the shifter", oe_at(0xff8264), 0);
    ckv("$FF823E is not the shifter", oe_at(0xff823e), 0);
    // the MCU's video registers
    set_base(0x123458);
    ckv("Video Base High", rd8(0xff8201), 0x12);
    ckv("Video Base Mid", rd8(0xff8203), 0x34);
    ckv("Video Base Low keeps only bits 7-3 (xxxx x000)", rd8(0xff820d), 0x58);
    wr8(0xff820d, 0x5f);
    ckv("Video Base Low: 8-byte aligned", rd8(0xff820d), 0x58);
    wr8(0xff8203, 0x35);
    ckv("Base Mid write clears Base Low (Hatari; UNVERIFIED)", rd8(0xff820d), 0x00);
    wr8(0xff8201, 0x77);
    ckv("Base High written", rd8(0xff8201), 0x77);
    wr8(0xff8001, 0x0a);
    ckv("memory configuration byte stores", rd8(0xff8001), 0x0a);
    wr8(0xff820a, 0x03);
    ckv("ST Sync Mode: bit 0 stores, bit 1 reads 0 (---- --0x)", rd8(0xff820a), 0x01);
}

static void picture(const Mode &m, const char *tag, bool random_data, int bank) {
    const uint32_t base = 0x100000 + 0x38;
    if (random_data) {
        for (uint32_t i = 0; i < 160000u; i++) ram[base + i] = rnd();
    } else {
        // gradients: index rises along the line and down the screen
        int n = 1 << m.planes;
        paint(base, m, [&](int x, int y) {
            if (m.planes == 1) return unsigned(((x / 8) ^ (y / 8)) & 1);      // a checkerboard
            return unsigned((x * n / m.w + y * n / m.h / 2) & (n - 1));
        });
    }
    set_base(base);
    set_mode(m.code, bank);
    settle_mode();
    Frame f = capture();
    char what[96];
    snprintf(what, sizeof what, "%s %s", m.name, tag);
    check_picture(what, f, m, base, bank, false);
    char name[64];
    snprintf(name, sizeof name, "%s-%s", m.code == 7 ? "ttlow" : m.code == 4 ? "ttmed" :
             m.code == 6 ? "tthigh" : m.code == 0 ? "stlow" : m.code == 1 ? "stmed" : "sthigh", tag);
    ppm(f, name);
    if (m.code == 6) ck("TT high asks for the high-resolution dot clock", f.hires_dots > 0);
    else ckv("not TT high: no high-resolution dot clock", f.hires_dots, 0);

}

static void counter() {
    printf("video address counter (HRM p.24, FSM 2.3.1.2)\n");
    const Mode &m = modes[0];
    const uint32_t base = 0x080000;
    set_base(base);
    set_mode(0, 0);
    settle_mode();
    // at the top of the frame, before any display line: the base
    to_vsync();
    for (int i = 0; i < 8 * DIV; i++) clk1();
    uint32_t c = rd8(0xff8205) << 16 | rd8(0xff8207) << 8 | rd8(0xff8209);
    ckv("counter = base at the top of the frame", c, base);
    // after the last DE of the frame: base + 200 lines of 160 bytes
    int lines = 0, pde = 0;
    for (long n = 0; n < 4000000 && lines < m.h * m.linesy; n++) {
        clk1();
        if (pde && !top->de) lines++;
        pde = top->de;
    }
    for (int i = 0; i < 64; i++) clk1();
    c = rd8(0xff8205) << 16 | rd8(0xff8207) << 8 | rd8(0xff8209);
    ckv("counter = base + 200 x 160 after the last line (each line read twice)", c, base + 200 * 160);
    ckv("counter low byte reads xxxx x000", rd8(0xff8209) & 7, 0);
    wr8(0xff8205, 0x99); wr8(0xff8207, 0x99); wr8(0xff8209, 0x99);
    c = rd8(0xff8205) << 16 | rd8(0xff8207) << 8 | rd8(0xff8209);
    ckv("the counter is read only", c, base + 200 * 160);
    // the base changes apply at the next frame, not at once
    set_base(0x200000);
    c = rd8(0xff8205) << 16 | rd8(0xff8207) << 8 | rd8(0xff8209);
    ckv("writing the base does not move the counter", c, base + 200 * 160);
    to_vsync();
    for (int i = 0; i < 8 * DIV; i++) clk1();
    c = rd8(0xff8205) << 16 | rd8(0xff8207) << 8 | rd8(0xff8209);
    ckv("next frame starts at the new base", c, 0x200000);
}

static void palette_pictures() {
    printf("pictures with a palette gradient\n");
    // a palette of ramps: red rises with the low nibble of the index, blue
    // falls with it, green rises with the high nibble -- so a bank of 16 is
    // a red-to-blue ramp, and TT low shows both nibbles
    for (int i = 0; i < 256; i++) set_tt(i, ((i & 15) << 8) | ((i >> 4) << 4) | (15 - (i & 15)));
    for (auto &m : modes) picture(m, "gradient", false, m.code == 4 ? 3 : 1);
    for (int i = 0; i < 256; i++) set_tt(i, rnd() & 0xfff);
    for (auto &m : modes) picture(m, "random", true, (m.code * 5) & 15);
}

static void special() {
    printf("duochrome, hyper mono, smear, border (HRM p.11, Companion VIDEO, _EsetGray, _EsetSmear)\n");
    const uint32_t base = 0x140000;
    for (int i = 0; i < 256; i++) set_tt(i, (i * 37 + 5) & 0xfff);
    set_tt(254, 0x0f00); set_tt(255, 0x00f0);
    // duochrome, then inverted by bit 1 of entry 0; bit 0 must not invert
    const Mode &hi = modes[2];
    paint(base, hi, [](int x, int y) { return unsigned(((x / 4) + (y / 4)) & 1); });
    set_base(base);
    set_tt(0, 0x0001);
    set_mode(2, 0);
    settle_mode();
    Frame f = capture();
    check_picture("duochrome, entry 0 bit 0 set (not the invert bit)", f, hi, base, 0, false);
    auto img = active(f);
    ck("duochrome: a 0 pixel is entry 254 (red)", img.size() && img[0][0] == (RGB{255, 0, 0}));
    set_tt(0, 0x0002);
    f = capture();
    check_picture("duochrome inverted by entry 0 bit 1", f, hi, base, 0, false);
    img = active(f);
    ck("inverted: a 0 pixel is entry 255 (green)", img.size() && img[0][0] == (RGB{0, 255, 0}));
    ppm(f, "duochrome-inverted");

    // hyper mono in TT low: the low byte is the grey level
    const Mode &lo = modes[5];
    for (int i = 0; i < 256; i++) set_tt(i, ((i * 13) & 0xf00) | i);
    paint(base, lo, [](int x, int y) { return unsigned((x + y) & 255); });
    set_mode(7, 0, true);
    settle_mode();
    f = capture();
    check_picture("hyper mono TT low", f, lo, base, 0, true);
    ppm(f, "ttlow-hypermono");

    // smear: an index of zero repeats the last non-zero index of the line
    paint(base, lo, [](int x, int y) {
        return unsigned((x % 40) < 10 ? (1 + (x / 40 + y) % 255) : 0); });
    set_mode(7, 0, false, true);
    settle_mode();
    f = capture();
    img = active(f);
    int bad = 0;
    for (size_t y = 0; y < img.size(); y++) {
        unsigned held = 0;
        for (int x = 0; x < 320; x++) {
            unsigned idx = pixel_index(base, lo, x, y);
            if (idx) held = idx;
            RGB want = of_entry(ttpal[idx ? idx : held], false);
            if (!(img[y][2 * x] == want) || !(img[y][2 * x + 1] == want)) bad++;
        }
    }
    ck("smear: every zero index shows the last non-zero one", img.size() == 480 && bad == 0);
    ppm(f, "ttlow-smear");
    set_mode(7, 0);

    // the border: palette entry 0 of the bank in a multi-plane mode
    set_tt(0x50, 0x0a5c);
    set_mode(0, 5);
    settle_mode();
    f = capture();
    int border = 0, wrong = 0;
    for (auto &l : f.lines)
        for (auto &d : l)
            if (!d.blank && !d.de) {
                border++;
                if (!(d.r == 0xaa && d.g == 0x55 && d.b == 0xcc)) wrong++;
            }
    ck("there is a border in ST low", border > 0);
    ckv("the border is entry 0 of the bank (bank 5: entry 80)", wrong, 0);
    int blank_lit = 0;
    for (auto &l : f.lines)
        for (auto &d : l)
            if (d.blank && (d.r || d.g || d.b)) blank_lit++;
    ckv("nothing is drawn while blanked", blank_lit, 0);
}

static void timing() {
    printf("timing table (doc/tt_shifter.md; UNVERIFIED as a fact about the chip)\n");
    struct T { int mode, total_lines, dots, vs_lines, hs_dots; };
    const T t[] = {{0, 449, 1024, 2, 96}, {4, 525, 1024, 2, 96}, {6, 1000, 1600, 3, 112}};
    for (auto &x : t) {
        set_mode(x.mode, 0);
        settle_mode();
        Frame f = capture();
        char msg[96];
        snprintf(msg, sizeof msg, "mode %d: %d lines a frame", x.mode, x.total_lines);
        ckv(msg, f.lines.size(), x.total_lines);
        int badlen = 0, vs = 0;
        for (size_t i = 1; i + 1 < f.lines.size(); i++) if ((int)f.lines[i].size() != x.dots) badlen++;
        for (auto &l : f.lines) if (l.size() && l[0].vs) vs++;
        snprintf(msg, sizeof msg, "mode %d: every line %d dots", x.mode, x.dots);
        ckv(msg, badlen, 0);
        snprintf(msg, sizeof msg, "mode %d: VSYNC %d lines", x.mode, x.vs_lines);
        ckv(msg, vs, x.vs_lines);
        int hs = 0;
        for (auto &d : f.lines[5]) hs += d.hs;
        snprintf(msg, sizeof msg, "mode %d: HSYNC %d dots", x.mode, x.hs_dots);
        ckv(msg, hs, x.hs_dots);
    }
}

// run from the top of a frame to just after its last active line
static void through_picture(int lines) {
    to_vsync();
    int n = 0, pde = 0;
    for (long i = 0; i < 8000000 && n < lines; i++) {
        clk1();
        if (pde && !top->de) n++;
        pde = top->de;
    }
}

static void slow_memory() {
    printf("display fetch\n");
    set_mode(7, 0);
    settle_mode();
    through_picture(480);
    ck("no underrun in a frame with memory answering in 3 clocks", !top->underrun);
    mem_lat = 40;           // TT low needs 64 bits every 16 dots = 32 clocks
    through_picture(480);
    ck("underrun flagged when memory is slower than the display", top->underrun);
    mem_lat = 3;
    through_picture(480);
    ck("the flag is for this frame: clear again once memory keeps up", !top->underrun);
}

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    top = new Vtt_video;
    top->rst = 1;
    for (int i = 0; i < 8; i++) clk1();
    top->rst = 0;
    for (int i = 0; i < 8; i++) clk1();

    registers();
    counter();
    palette_pictures();
    special();
    timing();
    slow_memory();

    printf("tb_tt_video: %d checks, %d failed\n", checks, fails);
    delete top;
    return fails ? 1 : 0;
}
