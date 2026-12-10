#!/usr/bin/env python3
"""Embed web/rx.html into ats-mini/PageRx.h as a C string literal."""
import pathlib, re
root = pathlib.Path(__file__).resolve().parent.parent
html = (root / "web" / "rx.html").read_text(encoding="utf-8")
# Light minification: drop leading indentation and blank lines
html = "\n".join(line.strip() for line in html.splitlines() if line.strip())
assert ')RXPAGE"' not in html
out = ("// Generated from web/rx.html by tools/embed_page.py - edit the HTML, not this file.\n"
       "#ifndef PAGE_RX_H\n#define PAGE_RX_H\n\n"
       "static const char PAGE_RX[] = R\"RXPAGE(" + html + ")RXPAGE\";\n\n#endif\n")
(root / "ats-mini" / "PageRx.h").write_text(out, encoding="utf-8")
print("PageRx.h:", len(html), "bytes of HTML")
