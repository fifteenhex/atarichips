/*
 * ttvideo_shim.cpp - atarichips_ttvideo.h over the verilated tt_video.
 *
 * Plumbing only; the chips are rtl/tt_shifter and rtl/tt_mcu. One core
 * clock is one dot (dot_en held high); the display fetch is answered in
 * the clock it is asked, from the host's callback. A register access is
 * a core clock of its own with dot_en low, so it takes no dot time.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_ttvideo.h"
#include "Vtt_video.h"
#include "verilated.h"

#include <vector>

struct AtarichipsTTVideo {
    Vtt_video *m;
    AtarichipsTTVideoFetch fetch;
    void *opaque;
    uint64_t ticks;
    // the frame being drawn and the last complete one
    std::vector<std::vector<uint32_t>> cur;
    std::vector<uint32_t> done;
    int dw = 0, dh = 0;
    uint64_t serial = 0;
    int pv = 0, ph = 0, pde = 0;
    bool started = false;           // a VSYNC has been seen: frames are whole
    AtarichipsTTVideoEdge on_h = nullptr, on_v = nullptr, on_de = nullptr;
    void *eopaque = nullptr;
};

static void settle(AtarichipsTTVideo *v) {
    Vtt_video *m = v->m;
    m->eval();
    m->mem_ack = 0;
    if (m->mem_req) {
        uint64_t d = 0;
        v->fetch(v->opaque, (uint32_t)m->mem_addr << 3, &d);
        m->mem_data = d;
        m->mem_ack = 1;
    }
}

static void edge(AtarichipsTTVideo *v) {
    Vtt_video *m = v->m;
    m->clk = 0; m->eval();
    m->clk = 1; m->eval();
}

static void publish(AtarichipsTTVideo *v) {
    size_t w = 0, h = 0;
    for (auto &l : v->cur) if (!l.empty()) { w = std::max(w, l.size()); h++; }
    v->done.assign(w * h, 0);
    size_t y = 0;
    for (auto &l : v->cur) {
        if (l.empty()) continue;
        std::copy(l.begin(), l.end(), v->done.begin() + y * w);
        y++;
    }
    v->dw = (int)w; v->dh = (int)h;
    v->serial++;
    v->cur.clear();
}

extern "C" {

AtarichipsTTVideo *atarichips_ttvideo_new(AtarichipsTTVideoFetch fetch, void *opaque) {
    auto *v = new AtarichipsTTVideo;
    v->m = new Vtt_video;
    v->fetch = fetch;
    v->opaque = opaque;
    v->ticks = 0;
    atarichips_ttvideo_reset(v);
    return v;
}

void atarichips_ttvideo_free(AtarichipsTTVideo *v) {
    v->m->final();
    delete v->m;
    delete v;
}

void atarichips_ttvideo_reset(AtarichipsTTVideo *v) {
    Vtt_video *m = v->m;
    m->rst = 1; m->dot_en = 0; m->cs_shf = 0; m->cs_mcu = 0; m->mem_ack = 0;
    for (int i = 0; i < 4; i++) edge(v);
    m->rst = 0;
    edge(v);
    v->cur.clear();
    v->started = false;
}

void atarichips_ttvideo_tick(AtarichipsTTVideo *v, uint64_t dots) {
    Vtt_video *m = v->m;
    m->dot_en = 1;
    for (uint64_t i = 0; i < dots; i++) {
        settle(v);
        edge(v);
        v->ticks++;
        int hs = m->hsync, vs = m->vsync, de = m->de;
        if (vs && !v->pv) {
            if (v->started) publish(v); else v->cur.clear();
            v->started = true;
            if (v->on_v) v->on_v(v->eopaque, 1);
        }
        else if (!vs && v->pv && v->on_v) v->on_v(v->eopaque, 0);
        if (hs && !v->ph) v->cur.emplace_back();
        if (hs != v->ph && v->on_h) v->on_h(v->eopaque, hs);
        if (de != v->pde && v->on_de) v->on_de(v->eopaque, de);
        v->pv = vs; v->ph = hs; v->pde = de;
        if (!m->blank) {
            if (v->cur.empty()) v->cur.emplace_back();
            v->cur.back().push_back((uint32_t)m->r << 16 | (uint32_t)m->g << 8 | m->b);
        }
    }
    m->dot_en = 0;
}

uint64_t atarichips_ttvideo_ticks(const AtarichipsTTVideo *v) { return v->ticks; }

static int sel_regs(Vtt_video *m, uint32_t addr) {
    uint32_t off = addr & 0xffffff;
    if (off < 0xff8000) return 0;
    off &= 0xffff;
    m->cs_shf = (off >= 0x8240 && off <= 0x8263) || (off >= 0x8400 && off <= 0x85ff);
    m->cs_mcu = off <= 0x8001 || (off >= 0x8200 && off <= 0x820f);
    m->a = (off >> 1) & 0x1ff;
    return m->cs_shf || m->cs_mcu;
}

uint32_t atarichips_ttvideo_read(AtarichipsTTVideo *v, uint32_t addr, int size) {
    Vtt_video *m = v->m;
    if (!sel_regs(m, addr)) return ATARICHIPS_TTVIDEO_NONE;
    m->rw = 1; m->uds = 1; m->lds = 1; m->dot_en = 0;
    m->eval();
    uint32_t r = m->dout_oe ? m->dout : ATARICHIPS_TTVIDEO_NONE;
    m->cs_shf = 0; m->cs_mcu = 0;
    m->eval();
    if (r == ATARICHIPS_TTVIDEO_NONE) return r;
    if (size == 1) return (addr & 1) ? (r & 0xff) : (r >> 8);
    return r;
}

void atarichips_ttvideo_write(AtarichipsTTVideo *v, uint32_t addr, int size, uint32_t val) {
    Vtt_video *m = v->m;
    if (!sel_regs(m, addr)) return;
    m->rw = 0; m->dot_en = 0;
    if (size == 2) { m->uds = 1; m->lds = 1; m->din = val & 0xffff; }
    else { m->uds = !(addr & 1); m->lds = addr & 1; m->din = (val & 0xff) * 0x101; }
    settle(v);
    edge(v);
    m->cs_shf = 0; m->cs_mcu = 0;
    m->eval();
}

void atarichips_ttvideo_pins(const AtarichipsTTVideo *v, AtarichipsTTVideoPins *p) {
    Vtt_video *m = v->m;
    p->hsync = m->hsync; p->vsync = m->vsync; p->de = m->de; p->blank = m->blank;
    p->hires = m->hires; p->r = m->r; p->g = m->g; p->b = m->b;
}

int atarichips_ttvideo_hires(const AtarichipsTTVideo *v) { return v->m->hires; }

const uint32_t *atarichips_ttvideo_frame(const AtarichipsTTVideo *v, int *w, int *h, uint64_t *serial) {
    if (w) *w = v->dw;
    if (h) *h = v->dh;
    if (serial) *serial = v->serial;
    return v->serial ? v->done.data() : nullptr;
}

void atarichips_ttvideo_on_sync(AtarichipsTTVideo *v, AtarichipsTTVideoEdge hsync,
                                AtarichipsTTVideoEdge vsync, AtarichipsTTVideoEdge de,
                                void *opaque) {
    v->on_h = hsync; v->on_v = vsync; v->on_de = de; v->eopaque = opaque;
}

}  // extern "C"
