/*
 * ttdmac_shim.cpp - atarichips_ttdmac.h over the verilated tt_dmac.
 *
 * Plumbing only. The peripheral's byte is fetched with get() when DACK
 * rises on a read strobe and held on pdin until the strobe ends, when
 * the chip takes it; put() is called with pdout when DACK rises on a
 * write strobe. Memory is answered in the clock it is asked.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_ttdmac.h"
#include "Vtt_dmac.h"
#include "verilated.h"

struct AtarichipsTTDmac {
    Vtt_dmac *m;
    AtarichipsTTDmacOps ops;
    void *opaque;
    int drq;
    int pdack;
};

static void settle(AtarichipsTTDmac *d) {
    Vtt_dmac *m = d->m;
    m->drq = d->drq;
    m->eval();
    m->m_ack = 0; m->m_berr = 0;
    if (m->m_req) {
        uint32_t a = (uint32_t)m->m_addr << 2;
        int err;
        if (m->m_we) err = d->ops.write32(d->opaque, a, m->m_wdata);
        else { uint32_t v = 0; err = d->ops.read32(d->opaque, a, &v); m->m_rdata = v; }
        if (err) m->m_berr = 1; else m->m_ack = 1;
    }
}

static void edge(AtarichipsTTDmac *d) {
    Vtt_dmac *m = d->m;
    m->clk = 0; m->eval();
    m->clk = 1; m->eval();
    if (m->dack && !d->pdack) {
        if (m->prd) m->pdin = d->ops.get(d->opaque);
        if (m->pwr) d->ops.put(d->opaque, m->pdout);
    }
    d->pdack = m->dack;
}

extern "C" {

AtarichipsTTDmac *atarichips_ttdmac_new(const AtarichipsTTDmacOps *ops, void *opaque) {
    auto *d = new AtarichipsTTDmac;
    d->m = new Vtt_dmac;
    d->ops = *ops;
    d->opaque = opaque;
    d->drq = 0;
    d->pdack = 0;
    atarichips_ttdmac_reset(d);
    return d;
}

void atarichips_ttdmac_free(AtarichipsTTDmac *d) {
    d->m->final();
    delete d->m;
    delete d;
}

void atarichips_ttdmac_reset(AtarichipsTTDmac *d) {
    Vtt_dmac *m = d->m;
    m->rst = 1; m->cs = 0;
    for (int i = 0; i < 3; i++) edge(d);
    m->rst = 0;
    edge(d);
}

void atarichips_ttdmac_tick(AtarichipsTTDmac *d, uint64_t n) {
    for (uint64_t i = 0; i < n; i++) { settle(d); edge(d); }
}

void atarichips_ttdmac_set_drq(AtarichipsTTDmac *d, int level) { d->drq = level != 0; }
int atarichips_ttdmac_irq(const AtarichipsTTDmac *d) { return d->m->irq; }

static uint32_t rd(AtarichipsTTDmac *d, unsigned off, int size, bool effects) {
    Vtt_dmac *m = d->m;
    m->cs = 1; m->rw = 1; m->a = (off >> 1) & 0xf; m->uds = 1; m->lds = 1;
    m->eval();
    uint32_t v = m->dout_oe ? m->dout : 0xffffffffu;
    if (effects) { settle(d); m->cs = 1; edge(d); }
    m->cs = 0; m->eval();
    if (v == 0xffffffffu) return v;
    if (size == 1) return (off & 1) ? (v & 0xff) : (v >> 8);
    return v;
}

uint32_t atarichips_ttdmac_read(AtarichipsTTDmac *d, unsigned off, int size) { return rd(d, off, size, true); }
uint32_t atarichips_ttdmac_peek(AtarichipsTTDmac *d, unsigned off, int size) { return rd(d, off, size, false); }

void atarichips_ttdmac_write(AtarichipsTTDmac *d, unsigned off, int size, uint32_t val) {
    Vtt_dmac *m = d->m;
    settle(d);
    m->cs = 1; m->rw = 0; m->a = (off >> 1) & 0xf;
    if (size == 2) { m->uds = 1; m->lds = 1; m->din = val; }
    else { m->uds = !(off & 1); m->lds = off & 1; m->din = (val & 0xff) * 0x101; }
    edge(d);
    m->cs = 0; m->eval();
}

}  // extern "C"
