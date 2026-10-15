"""Before / after sheet: py -I before_after.py <out.jpg> <before dir> <after dir> [<before dir> <after dir> ...]"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

out, dirs = sys.argv[1], sys.argv[2:]
pairs = [(dirs[i], dirs[i + 1]) for i in range(0, len(dirs), 2)]
font_path = r"C:\Windows\Fonts\seguisb.ttf"
font = ImageFont.truetype(font_path, 34) if os.path.exists(font_path) else ImageFont.load_default()
tile = 820
sheet = Image.new("RGB", (2 * tile, len(pairs) * tile + 70), (22, 24, 27))
d = ImageDraw.Draw(sheet)
d.text((tile // 2 - 60, 16), "BEFORE", font=font, fill=(255, 140, 120))
d.text((tile + tile // 2 - 50, 16), "AFTER", font=font, fill=(120, 255, 140))
for r, (b, a) in enumerate(pairs):
    for c, folder in enumerate((b, a)):
        im = Image.open(os.path.join(folder, "outlines.png")).convert("RGB")
        im.thumbnail((tile - 10, tile - 10))
        sheet.paste(im, (c * tile + (tile - im.width) // 2, 70 + r * tile + (tile - im.height) // 2))
sheet.save(out, quality=88)
print(out, sheet.size)
