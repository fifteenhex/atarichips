/*
 * falconsnd_shim.cpp - atarichips_falconsnd.h over the verilated
 * falcon_sdma.
 *
 * Plumbing only; the chip is rtl/falcon_sdma. One call of tick() is
 * clocks host clocks; the rate bases are three accumulators. DMA requests
 * are answered in the clock they are asked, from the host's callbacks.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "atarichips_falconsnd.h"
#include "Vfalcon_sdma.h"
#include "verilated.h"

struct AtarichipsFalconSnd {
    Vfalcon_sdma *m;
    double hz;
    double a25 = 0, a32 = 0, aste = 0;
    AtarichipsFalconSndRead rd;
    AtarichipsFalconSndWrite wr;
    AtarichipsFalconSndDac dac;
    void *opaque;
    int dtog = 0;
};

static void settle(AtarichipsFalconSnd *s) {
    Vfalcon_sdma *m = s->m;
    m->eval();
    m->p_ack = 0; m->r_ack = 0;
    if (m->p_req) { m->p_rdata = s->rd(s->opaque, (uint32_t)m->p_addr << 2); m->p_ack = 1; }
    if (m->r_req) { s->wr(s->opaque, (uint32_t)m->r_addr << 1, (uint16_t)m->r_wdata); m->r_ack = 1; }
}
static void edge(AtarichipsFalconSnd *s) {
    Vfalcon_sdma *m = s->m;
    m->clk = 0; m->eval();
    m->clk = 1; m->eval();
}

extern "C" {

AtarichipsFalconSnd *atarichips_falconsnd_new(double clock_hz, AtarichipsFalconSndRead rd,
                                              AtarichipsFalconSndWrite wr,
                                              AtarichipsFalconSndDac dac, void *opaque) {
    auto *s = new AtarichipsFalconSnd;
    s->m = new Vfalcon_sdma;
    s->hz = clock_hz; s->rd = rd; s->wr = wr; s->dac = dac; s->opaque = opaque;
    s->m->gpio_in = 7;
    atarichips_falconsnd_reset(s);
    return s;
}
void atarichips_falconsnd_free(AtarichipsFalconSnd *s) {
    s->m->final();
    delete s->m;
    delete s;
}
void atarichips_falconsnd_reset(AtarichipsFalconSnd *s) {
    Vfalcon_sdma *m = s->m;
    m->rst = 1; m->cs = 0; m->t25 = 0; m->t32 = 0; m->tste = 0;
    for (int i = 0; i < 4; i++) edge(s);
    m->rst = 0;
    edge(s);
    s->dtog = m->dac_tog;
}
void atarichips_falconsnd_tick(AtarichipsFalconSnd *s, uint64_t clocks) {
    Vfalcon_sdma *m = s->m;
    for (uint64_t i = 0; i < clocks; i++) {
        s->a25 += 25175000.0 / 256; s->a32 += 32000000.0 / 256; s->aste += 50066.0;
        m->t25 = s->a25 >= s->hz; if (m->t25) s->a25 -= s->hz;
        m->t32 = s->a32 >= s->hz; if (m->t32) s->a32 -= s->hz;
        m->tste = s->aste >= s->hz; if (m->tste) s->aste -= s->hz;
        settle(s);
        edge(s);
        if (m->dac_tog != s->dtog) {
            s->dtog = m->dac_tog;
            if (s->dac) s->dac(s->opaque, (int16_t)m->dac_l, (int16_t)m->dac_r);
        }
    }
    m->t25 = 0; m->t32 = 0; m->tste = 0;
}
static int sel(Vfalcon_sdma *m, uint32_t addr) {
    uint32_t off = addr & 0xffffff;
    if (off < 0xff8900 || off > 0xff8943) return 0;
    m->cs = 1;
    m->a = (off & 0x7f) >> 1;
    return 1;
}
uint32_t atarichips_falconsnd_read(AtarichipsFalconSnd *s, uint32_t addr, int size) {
    Vfalcon_sdma *m = s->m;
    if (!sel(m, addr)) return ATARICHIPS_FALCONSND_NONE;
    m->rw = 1; m->uds = 1; m->lds = 1; m->t25 = 0; m->t32 = 0; m->tste = 0;
    m->eval();
    uint32_t r = m->dout_oe ? m->dout : ATARICHIPS_FALCONSND_NONE;
    m->cs = 0;
    m->eval();
    if (r == ATARICHIPS_FALCONSND_NONE) return r;
    if (size == 1) return (addr & 1) ? (r & 0xff) : (r >> 8);
    return r;
}
void atarichips_falconsnd_write(AtarichipsFalconSnd *s, uint32_t addr, int size, uint32_t val) {
    Vfalcon_sdma *m = s->m;
    if (!sel(m, addr)) return;
    m->rw = 0; m->t25 = 0; m->t32 = 0; m->tste = 0;
    if (size == 2) { m->uds = 1; m->lds = 1; m->din = val & 0xffff; }
    else { m->uds = !(addr & 1); m->lds = addr & 1; m->din = (val & 0xff) * 0x101; }
    settle(s);
    edge(s);
    m->cs = 0;
    m->eval();
}
void atarichips_falconsnd_adc_in(AtarichipsFalconSnd *s, int16_t psg_l, int16_t psg_r,
                                 int16_t mic_l, int16_t mic_r) {
    s->m->psg_l = (uint16_t)psg_l; s->m->psg_r = (uint16_t)psg_r;
    s->m->mic_l = (uint16_t)mic_l; s->m->mic_r = (uint16_t)mic_r;
}
int atarichips_falconsnd_sndint(const AtarichipsFalconSnd *s) { return s->m->sndint; }
int atarichips_falconsnd_soundint(const AtarichipsFalconSnd *s) { return s->m->soundint; }
void atarichips_falconsnd_gpio(AtarichipsFalconSnd *s, unsigned in, unsigned *out, unsigned *oe) {
    s->m->gpio_in = in & 7;
    s->m->eval();
    if (out) *out = s->m->gpio_out;
    if (oe) *oe = s->m->gpio_oe;
}

}  // extern "C"
