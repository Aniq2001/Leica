"""Today's prompt count as a slide (1280 x 680), from Documents\\Leica Cloud Mapper\\AI prompts.csv and the Claude Code
session files (prompt_count.py): py -I count_slide.py out.png [YYYY-MM-DD]"""
import csv
import datetime as dt
import os
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

out = sys.argv[1]
day = sys.argv[2] if len(sys.argv) > 2 else dt.date.today().isoformat()
log = os.path.join(os.path.expanduser("~"), "Documents", "Leica Cloud Mapper", "AI prompts.csv")
rows = [r for r in csv.DictReader(open(log, encoding="utf-8-sig", newline="")) if r["Date"] == day]
app = [r for r in rows if r["Where"] == "app"]
test = [r for r in rows if r["Where"] == "test"]
counter = r"C:\cc-git\CloudCompare\plugins\core\Standard\qAniqAI\docs\dev\tools\prompt_count.py"
text = subprocess.run(["py", "-I", counter, day], capture_output=True, text=True, encoding="utf-8").stdout
d = dt.date.fromisoformat(day)
claude = next((l.split("Claude ")[1].split()[0] for l in text.splitlines() if l.startswith(d.strftime("%a %d %b %Y"))), "0")

W, H = 1280, 680
im = Image.new("RGB", (W, H), (22, 24, 27))
g = ImageDraw.Draw(im)
title = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 32)
big = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 60)
head = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 20)
body = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 19)
mono = ImageFont.truetype(r"C:\Windows\Fonts\consola.ttf", 18)
g.text((40, 24), f"Prompts today - {d.strftime('%A %d %B %Y')}", font=title, fill=(255, 255, 255))
g.rectangle([40, 72, 160, 75], fill=(200, 16, 46))
# (only the Leica AI's own counts: the user does not want the Claude count in the videos)
boxes = [(str(len(app)), "typed into Leica's AI panel"), (str(len(test)), "Leica AI test runs (no window)")]
for i, (n, label) in enumerate(boxes):
    x = 40 + i * 460
    g.rounded_rectangle([x, 96, x + 440, 196], radius=12, fill=(34, 37, 42))
    g.text((x + 20, 104), n, font=big, fill=(255, 220, 120))
    g.text((x + 20 + g.textlength(n, font=big) + 16, 132), label, font=body, fill=(220, 224, 230))
g.text((40, 222), "The prompts typed into Leica's AI panel today (logged automatically in AI prompts.csv):", font=head, fill=(255, 220, 120))
y = 252
step = 30 if len(rows) <= 11 else max(18, int(370 / max(1, len(rows))))
for r in rows:
    where = "" if r["Where"] == "app" else "  (test)"
    cloud = r["Cloud"] if len(r["Cloud"]) < 46 else r["Cloud"][:43] + "..."
    g.text((56, y), f'{r["Time"][:5]}  "{r["Prompt"]}"', font=mono, fill=(230, 232, 236))
    g.text((600, y), f"{cloud}{where}", font=body, fill=(150, 155, 160))
    y += step
g.text((40, H - 46), "Every prompt is saved with its time and file; \"Count my prompts.cmd\" gives the number per day for the report.",
       font=body, fill=(150, 220, 150))
im.save(out)
print(out, len(app), len(test), claude)
