"""Video facts and a strip of frames: py -I video_frames.py <video.mp4> <out.jpg> [seconds between frames]"""
import sys

import cv2
from PIL import Image

path, out = sys.argv[1], sys.argv[2]
every = float(sys.argv[3]) if len(sys.argv) > 3 else 5.0
cap = cv2.VideoCapture(path)
fps = cap.get(cv2.CAP_PROP_FPS)
n = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
w, h = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)), int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
print(f"{w}x{h}, {fps:.2f} fps, {n} frames, {n / fps if fps else 0:.1f} s")
thumbs = []
t = 0.0
while t * fps < n:
    cap.set(cv2.CAP_PROP_POS_FRAMES, int(t * fps))
    ok, frame = cap.read()
    if not ok:
        break
    im = Image.fromarray(cv2.cvtColor(frame, cv2.COLOR_BGR2RGB))
    im.thumbnail((480, 270))
    thumbs.append((t, im))
    t += every
cols = 4
rows = (len(thumbs) + cols - 1) // cols
sheet = Image.new("RGB", (cols * 480, rows * 290), (20, 20, 20))
from PIL import ImageDraw

d = ImageDraw.Draw(sheet)
for k, (t, im) in enumerate(thumbs):
    x, y = (k % cols) * 480, (k // cols) * 290
    sheet.paste(im, (x, y))
    d.text((x + 6, y + 272), f"t = {t:.0f} s", fill=(255, 255, 0))
sheet.save(out, quality=85)
print(out)
