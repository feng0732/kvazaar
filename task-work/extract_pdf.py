#!/usr/bin/env python3 -I
import sys
sys.path.insert(0, "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/pylibs")
from pypdf import PdfReader
r = PdfReader("/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/h265.pdf")
out = []
for i, p in enumerate(r.pages):
    t = p.extract_text() or ""
    out.append(f"\n===PAGE {i+1}===\n{t}")
with open("/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d/task-work/h265.txt", "w") as f:
    f.write("".join(out))
print("pages", len(r.pages))
