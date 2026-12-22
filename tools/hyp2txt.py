#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# hyp2txt.py FILE.hyp - dump the text nodes of an ST-Guide hypertext.
# Node data is LH5 (-lh5-) compressed; ST-Guide escapes (ESC + code) are
# stripped to plain text, link text kept.
import sys, struct

class Bits:
    def __init__(s, d): s.d, s.p, s.bb, s.n = d, 0, 0, 0
    def get(s, k):
        while s.n < k:
            s.bb = (s.bb << 8) | (s.d[s.p] if s.p < len(s.d) else 0); s.p += 1; s.n += 8
        s.n -= k
        return (s.bb >> s.n) & ((1 << k) - 1)
    def peek(s, k):
        while s.n < k:
            s.bb = (s.bb << 8) | (s.d[s.p] if s.p < len(s.d) else 0); s.p += 1; s.n += 8
        return (s.bb >> (s.n - k)) & ((1 << k) - 1)

def mktable(lens):
    # canonical: returns dict (len, code) -> symbol via list per length
    tab = {}
    code = 0
    maxl = max(lens) if lens else 0
    for l in range(1, maxl + 1):
        for sym, ln in enumerate(lens):
            if ln == l:
                tab[(l, code)] = sym; code += 1
        code <<= 1
    return tab, maxl

def dec(b, tab):
    t, maxl = tab
    if len(t) == 0: return None
    code = 0
    for l in range(1, maxl + 1):
        code = (code << 1) | b.get(1)
        if (l, code) in t: return t[(l, code)]
    raise ValueError("bad code")

def lh5(data, outlen, dicbit=13, npbits=4, NP=14):
    NC, NT, TBIT, CBIT = 510, 19, 5, 9
    b = Bits(data)
    out = bytearray()
    def read_pt(nn, nbit, ispecial):
        n = b.get(nbit)
        if n == 0:
            c = b.get(nbit); return ('const', c)
        lens = [0] * nn
        i = 0
        while i < n:
            c = b.get(3)
            if c == 7:
                while b.get(1): c += 1
            lens[i] = c; i += 1
            if i == ispecial:
                z = b.get(2)
                for _ in range(z): lens[i] = 0; i += 1
        return mktable(lens)
    def read_c(pt):
        n = b.get(CBIT)
        if n == 0:
            return ('const', b.get(CBIT))
        lens = [0] * NC
        i = 0
        while i < n:
            c = pt[1] if isinstance(pt[0], str) else dec(b, pt)
            if c <= 2:
                if c == 0: c = 1
                elif c == 1: c = b.get(4) + 3
                else: c = b.get(CBIT) + 20
                for _ in range(c): lens[i] = 0; i += 1
            else:
                lens[i] = c - 2; i += 1
        return mktable(lens)
    def sym(t):
        return t[1] if isinstance(t[0], str) else dec(b, t)
    while len(out) < outlen:
        bs = b.get(16)
        pt = read_pt(NT, TBIT, 3)
        ct = read_c(pt)
        ptp = read_pt(NP, npbits, -1)
        for _ in range(bs):
            if len(out) >= outlen: break
            c = sym(ct)
            if c < 256: out.append(c)
            else:
                ln = c - 256 + 3
                p = sym(ptp)
                if p != 0: p = (1 << (p - 1)) + b.get(p - 1)
                st = len(out) - p - 1
                for k in range(ln): out.append(out[st + k])
    return bytes(out[:outlen])

def main():
    d = open(sys.argv[1], 'rb').read()
    assert d[:4] == b'HDOC'
    isize, inum = struct.unpack('>IH', d[4:10])
    p = 12
    ents = []
    for i in range(inum):
        ln, ty = d[p], d[p + 1]
        off, diff, nxt, prv, dr = struct.unpack('>IHHHH', d[p + 2:p + 14])
        name = d[p + 14:p + ln].split(b'\0')[0].decode('latin-1')
        ents.append((ty, off, diff, name)); p += ln
    names = [e[3] for e in ents]
    for i, (ty, off, diff, name) in enumerate(ents):
        if ty not in (0, 1): continue
        end = ents[i + 1][1] if i + 1 < len(ents) else len(d)
        comp = d[off:end]
        try:
            raw = lh5(comp, len(comp) + diff) if diff else comp
        except Exception as e:
            print(f"##### node {i} {name}: decode failed {e}"); continue
        txt = bytearray(); k = 0
        while k < len(raw):
            c = raw[k]
            if c == 0x1b:
                code = raw[k + 1]
                if code == 0x1b: txt.append(0x1b); k += 2; continue
                if 0x24 <= code <= 0x27:            # links
                    q = k + 2
                    if code in (0x25, 0x27): q += 2
                    idx = raw[q] - 1 + (raw[q + 1] - 1) * 255; q += 2
                    l = raw[q] - 32; q += 1
                    if l > 0: txt += raw[q:q + l]; q += l
                    else: txt += names[idx].encode('latin-1') if idx < len(names) else b'?'
                    k = q; continue
                if code == 0x23:                    # window title
                    e = raw.index(0, k); k = e + 1; continue
                if code == 0x32: k += 9; continue    # picture
                if code in (0x33, 0x34, 0x35): k += 8; continue
                if code >= 0x64: k += 2; continue    # attributes
                l = raw[k + 2]; k += max(l, 3); continue
            txt.append(c); k += 1
        print(f"##### node {i} [{ty}] {name}")
        print(txt.decode('latin-1').replace('\0', '\n'))
main()
