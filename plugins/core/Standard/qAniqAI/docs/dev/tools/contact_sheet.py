"""Puts the outlines.png of each dataset dir on one sheet: py -I contact_sheet.py <out.png> <dir> [<dir> ...]"""
import os
import sys

from PIL import Image

out, dirs = sys.argv[1], sys.argv[2:]
tiles = []
for d in dirs:
    p = os.path.join(d, "outlines.png")
    if os.path.exists(p):
        im = Image.open(p).convert("RGB")
        im.thumbnail((900, 900))
        tiles.append(im)
cols = 3
rows = (len(tiles) + cols - 1) // cols
w = max(t.width for t in tiles)
h = max(t.height for t in tiles)
sheet = Image.new("RGB", (cols * w, rows * h), (22, 24, 27))
for k, t in enumerate(tiles):
    sheet.paste(t, ((k % cols) * w + (w - t.width) // 2, (k // cols) * h + (h - t.height) // 2))
sheet.save(out, quality=88)
print(out, sheet.size)
