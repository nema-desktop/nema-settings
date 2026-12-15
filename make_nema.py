#!/usr/bin/env python3
"""Merge nema.core.c + ui.html into the single-file, standalone nema.c."""
import pathlib, sys

here = pathlib.Path(__file__).resolve().parent
core = (here / "nema.core.c").read_text(encoding="utf-8")
html = (here / "ui.html").read_text(encoding="utf-8")


def lit(line: str) -> str:
    out = []
    for b in (line + "\n").encode("utf-8"):
        c = chr(b)
        if b >= 0x80 or b < 0x20:
            out.append("\\n" if b == 10 else "\\%03o" % b)
        elif c in '"\\':
            out.append("\\" + c)
        elif c == "?":
            out.append("\\?")
        else:
            out.append(c)
    return '    "' + "".join(out) + '"'


lines = ",\n".join(lit(l) for l in html.split("\n")[:-1] if True)
block = ("/* --- built-in UI (generated from ui.html by make_nema.py) --- */\n"
         "static const char *const UI_LINES[] = {\n" + lines + ",\n    0\n};\n")
marker = "/*@@UI@@*/"
if marker not in core:
    sys.exit("marker missing")
(here / "nema.c").write_text(core.replace(marker, block), encoding="utf-8")
print("wrote nema.c")
