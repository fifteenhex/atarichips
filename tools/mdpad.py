#!/usr/bin/env python3
# mdpad.py FILE.md... - pad every Markdown table so its | columns line up
# in a fixed-width viewer, the separator row's dashes the full column
# width. Rewrites the files in place; prints the ones it changed.
#
# SPDX-License-Identifier: GPL-2.0-or-later
import re
import sys


def cells(line):
    s = line.strip()
    if s.startswith('|'):
        s = s[1:]
    if s.endswith('|'):
        s = s[:-1]
    # split on | not inside backticks
    out, cur, tick = [], '', False
    for c in s:
        if c == '`':
            tick = not tick
        if c == '|' and not tick:
            out.append(cur.strip())
            cur = ''
        else:
            cur += c
    out.append(cur.strip())
    return out


def is_sep(cs):
    return all(re.fullmatch(r':?-{1,}:?', c) for c in cs)


def pad(rows):
    n = max(len(r) for r in rows)
    rows = [r + [''] * (n - len(r)) for r in rows]
    w = [max(3, max(len(r[i]) for r in rows if not is_sep(r))) for i in range(n)]
    out = []
    for r in rows:
        if is_sep(r):
            out.append('| ' + ' | '.join('-' * w[i] for i in range(n)) + ' |')
        else:
            out.append('| ' + ' | '.join(r[i].ljust(w[i]) for i in range(n)) + ' |')
    return out


def fix(text):
    lines = text.split('\n')
    out, i = [], 0
    fence = False
    while i < len(lines):
        ln = lines[i]
        if ln.strip().startswith('```'):
            fence = not fence
        if not fence and ln.lstrip().startswith('|'):
            j = i
            block = []
            while j < len(lines) and lines[j].lstrip().startswith('|'):
                block.append(cells(lines[j]))
                j += 1
            if len(block) >= 2 and is_sep(block[1]):
                out += pad(block)
            else:
                out += lines[i:j]
            i = j
            continue
        out.append(ln)
        i += 1
    return '\n'.join(out)


for p in sys.argv[1:]:
    t = open(p).read()
    n = fix(t)
    if n != t:
        open(p, 'w').write(n)
        print(p)
