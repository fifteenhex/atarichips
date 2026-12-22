#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# kicad_sym_pins.py FILE.kicad_sch LIBNAME - print a lib symbol's pins (number name type)
import re, sys
s = open(sys.argv[1]).read()
i = s.index('(symbol "%s"' % sys.argv[2])
# find matching paren
d = 0; j = i
while True:
    c = s[j]
    if c == '(': d += 1
    elif c == ')':
        d -= 1
        if d == 0: break
    elif c == '"':
        j = s.index('"', j + 1)
    j += 1
body = s[i:j]
pins = re.findall(r'\(pin (\w+) \w+\s*\(at ([-\d.]+) ([-\d.]+) (\d+)\)\s*\(length [\d.]+\)(?:\s*\(hide yes\))?\s*\(name "([^"]*)".*?\(number "([^"]*)"', body, re.S)
for t, x, y, a, name, num in sorted(pins, key=lambda p: int(re.sub(r'\D', '', p[5]) or 0)):
    print(num, name, t)
print(len(pins), "pins", file=sys.stderr)
