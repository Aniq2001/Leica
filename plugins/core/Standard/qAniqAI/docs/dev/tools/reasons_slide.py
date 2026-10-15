"""A text slide (1280 x 680): py -I reasons_slide.py <out.png> <slides.json>  (json: {"title": "...", "lines": ["...", ...]})"""
import json
import sys

from PIL import Image, ImageDraw, ImageFont

out, cfg = sys.argv[1], json.load(open(sys.argv[2], encoding="utf-8-sig"))
W, H = 1280, 680
im = Image.new("RGB", (W, H), (22, 24, 27))
d = ImageDraw.Draw(im)
title = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 34)
body = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 23)
bold = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 23)
d.rectangle([0, 0, W, 6], fill=(200, 16, 46))
d.text((48, 30), cfg["title"], font=title, fill=(255, 255, 255))
y = 100
for line in cfg["lines"]:
    head, _, rest = line.partition(":")
    words = rest.split() if rest else []
    x = 64
    d.text((40, y), "-", font=bold, fill=(200, 16, 46))
    if rest:
        d.text((x, y), head + ":", font=bold, fill=(255, 220, 120))
        x += d.textlength(head + ": ", font=bold)
    else:
        words = head.split()
    cur = x
    for w in words:
        wl = d.textlength(w + " ", font=body)
        if cur + wl > W - 50:
            y += 31
            cur = 64
        d.text((cur, y), w, font=body, fill=(230, 230, 230))
        cur += wl
    y += 44
if cfg.get("footer"):
    d.text((48, H - 48), cfg["footer"], font=body, fill=(150, 155, 160))
im.save(out)
print(out)
