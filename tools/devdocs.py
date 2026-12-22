#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# devdocs.py QUERY [[TYPE:]TITLE OUT]... - list a search of docs.dev-docs.org (the
# Atari Document Archive), or fetch the entries whose title is exactly TITLE
# (TYPE PDF, HYP or ZIP picks one of several) into OUT. The archive hands
# out per-session download keys, so a search is made first every time.
import re, base64, sys, subprocess, tempfile, os
B = "https://docs.dev-docs.org/htm"
cj = tempfile.mktemp()
def curl(*a):
    return subprocess.run(["curl", "-s", "-m", "900", "-A", "Mozilla/5.0", "-b", cj, "-c", cj, *a],
                          capture_output=True).stdout
q = sys.argv[1]
s = curl(f"{B}/search.php?find={q}").decode("latin-1")
items = []
for m in re.finditer(r"value=\"(\w+)\" onclick=download\('([^']*)','([^']*)'\).*?darkgreen\">([^<]*)<.*?print\('([^']*)'\)", s):
    items.append((m.group(1), m.group(2), m.group(3), m.group(4), base64.b64decode(m.group(5)).decode("utf-8", "replace")))
args = sys.argv[2:]
if not args:
    for i in items: print(i[0], i[3], i[4])
for t, out in zip(args[::2], args[1::2]):
    ty = None
    if t[:4] in ("PDF:", "HYP:", "ZIP:"): ty, t = t[:3], t[4:]
    hits = [i for i in items if i[4] == t and (ty is None or i[0] == ty)]
    if len(hits) < 1:
        print("no exact title", t); continue
    i = hits[0]
    d = curl("-e", f"{B}/search.php?find={q}", "--data-urlencode", f"item={i[1]}", "-d", f"key={i[2]}", "-d", "click=1", f"{B}/download.php")
    open(out, "wb").write(d)
    print(out, len(d), d[:8])
os.unlink(cj)
