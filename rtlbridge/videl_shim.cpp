/*
 * videl_shim.cpp - atarichips_videl.h over the verilated videl.
 *
 * Plumbing only; the chip is rtl/videl. One core clock is one master
 * clock (dot_en high); the display fetch is answered in the clock it is
 * asked, from the host's callback. A register access is a core clock of
 * its own with dot_en low, so it takes no master-clock time.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_videl.h"
#include "Vvidel.h"
#include "verilated.h"

#include <algorithm>
#include <vector>

struct AtarichipsVidel {
    Vvidel *m;
    AtarichipsVidelFetch fetch;
    void *opaque;
    uint64_t ticks = 0;
    std::vector<std::vector<uint32_t>> cur;
    std::vector<uint32_t> done;
    int dw = 0, dh = 0, dur = 0;
    uint64_t serial = 0;
    int pv = 0, pde = 0, ur = 0;
    bool started = false;
    AtarichipsVidelPulse on_vbl = nullptr, on_hbl = nullptr;
    void *popaque = nullptr;
};

static void settle(AtarichipsVidel *v) {
    Vvidel *m = v->m;
    m->eval();
    m->vack = 0;
    if (m->vload) {
        uint64_t d = 0;
        v->fetch(v->opaque, (uint32_t)m->vaddr << 3, &d);
        m->vdata = d;
        m->vack = 1;
    }
}
static void edge(AtarichipsVidel *v) {
    Vvidel *m = v->m;
    m->clk = 0; m->eval();
    m->clk = 1; m->eval();
}
static void publish(AtarichipsVidel *v) {
    size_t w = 0, h = 0;
    for (auto &l : v->cur) if (!l.empty()) { w = std::max(w, l.size()); h++; }
    v->done.assign(w * h, 0);
    size_t y = 0;
    for (auto &l : v->cur) {
        if (l.empty()) continue;
        std::copy(l.begin(), l.end(), v->done.begin() + y * w);
        y++;
    }
    v->dw = (int)w; v->dh = (int)h; v->dur = v->ur;
    v->serial++;
    v->cur.clear();
    v->ur = 0;
}

extern "C" {

AtarichipsVidel *atarichips_videl_new(int monitor, AtarichipsVidelFetch fetch, void *opaque) {
    auto *v = new AtarichipsVidel;
    v->m = new Vvidel;
    v->m->mon = monitor & 3;
    v->fetch = fetch;
    v->opaque = opaque;
    atarichips_videl_reset(v);
    return v;
}
void atarichips_videl_free(AtarichipsVidel *v) {
    v->m->final();
    delete v->m;
    delete v;
}
void atarichips_videl_reset(AtarichipsVidel *v) {
    Vvidel *m = v->m;
    m->rst = 1; m->dot_en = 0; m->cs = 0; m->cs_pal = 0; m->vack = 0;
    for (int i = 0; i < 4; i++) edge(v);
    m->rst = 0;
    edge(v);
    v->cur.clear();
    v->started = false;
}
void atarichips_videl_tick(AtarichipsVidel *v, uint64_t clocks) {
    Vvidel *m = v->m;
    m->dot_en = 1;
    for (uint64_t i = 0; i < clocks; i++) {
        settle(v);
        edge(v);
        v->ticks++;
        if (m->vbl && v->on_vbl) v->on_vbl(v->popaque);
        if (m->hbl && v->on_hbl) v->on_hbl(v->popaque);
        int vs = m->vsync, de = m->de;
        if (m->underrun) v->ur = 1;
        if (vs && !v->pv) {
            if (v->started) publish(v); else v->cur.clear();
            v->started = true;
        }
        if (de && !v->pde) v->cur.emplace_back();
        if (de) {
            if (v->cur.empty()) v->cur.emplace_back();
            v->cur.back().push_back((uint32_t)m->r << 16 | (uint32_t)m->g << 8 | m->b);
        }
        v->pv = vs; v->pde = de;
    }
    m->dot_en = 0;
}
uint64_t atarichips_videl_ticks(const AtarichipsVidel *v) { return v->ticks; }

static int sel_regs(Vvidel *m, uint32_t addr) {
    uint32_t off = addr & 0xffffff;
    if (off < 0xff8000) return 0;
    off &= 0xffff;
    m->cs = off >= 0x8200 && off <= 0x82c3;
    m->cs_pal = off >= 0x9800 && off <= 0x9bff;
    m->a = m->cs_pal ? ((off & 0x3ff) >> 1) : ((off & 0xff) >> 1);
    return m->cs || m->cs_pal;
}
uint32_t atarichips_videl_read(AtarichipsVidel *v, uint32_t addr, int size) {
    Vvidel *m = v->m;
    if (!sel_regs(m, addr)) return ATARICHIPS_VIDEL_NONE;
    m->rw = 1; m->uds = 1; m->lds = 1; m->dot_en = 0;
    m->eval();
    uint32_t r = m->dout_oe ? m->dout : ATARICHIPS_VIDEL_NONE;
    m->cs = 0; m->cs_pal = 0;
    m->eval();
    if (r == ATARICHIPS_VIDEL_NONE) return r;
    if (size == 1) return (addr & 1) ? (r & 0xff) : (r >> 8);
    return r;
}
void atarichips_videl_write(AtarichipsVidel *v, uint32_t addr, int size, uint32_t val) {
    Vvidel *m = v->m;
    if (!sel_regs(m, addr)) return;
    m->rw = 0; m->dot_en = 0;
    if (size == 2) { m->uds = 1; m->lds = 1; m->din = val & 0xffff; }
    else { m->uds = !(addr & 1); m->lds = addr & 1; m->din = (val & 0xff) * 0x101; }
    settle(v);
    edge(v);
    m->cs = 0; m->cs_pal = 0;
    m->eval();
}
void atarichips_videl_on_pulse(AtarichipsVidel *v, AtarichipsVidelPulse vbl,
                               AtarichipsVidelPulse hbl, void *opaque) {
    v->on_vbl = vbl; v->on_hbl = hbl; v->popaque = opaque;
}
int atarichips_videl_de(const AtarichipsVidel *v) { return v->m->de; }
const uint32_t *atarichips_videl_frame(const AtarichipsVidel *v, int *w, int *h,
                                       uint64_t *serial, int *underrun) {
    if (w) *w = v->dw;
    if (h) *h = v->dh;
    if (serial) *serial = v->serial;
    if (underrun) *underrun = v->dur;
    return v->serial ? v->done.data() : nullptr;
}

}  // extern "C"
