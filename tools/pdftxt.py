# SPDX-License-Identifier: GPL-2.0-or-later
# pdftxt.py FILE.pdf [FIRST-LAST] - print the text layer, page by page (PyMuPDF).
import pymupdf, sys
d = pymupdf.open(sys.argv[1])
pages = range(d.page_count)
if len(sys.argv) > 2:
    a, b = sys.argv[2].split('-') if '-' in sys.argv[2] else (sys.argv[2], sys.argv[2])
    pages = range(int(a) - 1, int(b))
for i in pages:
    print(f"===== page {i+1}")
    print(d[i].get_text())
