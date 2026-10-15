"""Burns subtitles into a screen recording (and writes the same as an .srt next to it), trimmed and scaled, muted (a silent
sound track, so Telegram sends it as a video, not a GIF).

py -I subtitle_video.py <subs.json>
subs.json: {"input": "...mp4", "output": "...mp4", "start": 9.0, "end": 63.0, "width": 1280,
            "subs": [[t0, t1, "text"], ...]}   (times in seconds of the input video)
"""
import json
import os
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

cfg = json.load(open(sys.argv[1], encoding="utf-8-sig"))
src, dst = cfg["input"], cfg["output"]
start, end = float(cfg.get("start", 0.0)), cfg.get("end")
width = int(cfg.get("width", 1280))
subs = cfg["subs"]

cap = cv2.VideoCapture(src)
fps = cap.get(cv2.CAP_PROP_FPS) or 30.0
n = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
w0, h0 = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)), int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
end = float(end) if end is not None else n / fps
# trim the edges of every frame: the red glow round the screen while the computer is being controlled
# ("crop": [left, top, right, bottom] pixels to cut off; about 46, 42, 46, 10 for that glow)
cl, ct, cr, cb = (int(v) for v in cfg.get("crop", [0, 0, 0, 0]))
w0c, h0c = w0 - cl - cr, h0 - ct - cb
height = int(round(h0c * width / w0c / 2)) * 2

font_path = next((p for p in (r"C:\Windows\Fonts\seguisb.ttf", r"C:\Windows\Fonts\segoeui.ttf", r"C:\Windows\Fonts\arial.ttf")
                  if os.path.exists(p)), None)
font = ImageFont.truetype(font_path, max(18, width // 44)) if font_path else ImageFont.load_default()


def overlay(text):
    """An RGBA strip with the text, wrapped, on a dark rounded box, for the bottom of the frame."""
    draw = ImageDraw.Draw(Image.new("RGBA", (10, 10)))
    words, lines, line = text.split(), [], ""
    for word in words:
        trial = (line + " " + word).strip()
        if draw.textlength(trial, font=font) > width * 0.86 and line:
            lines.append(line)
            line = word
        else:
            line = trial
    if line:
        lines.append(line)
    asc, desc = font.getmetrics()
    lh = asc + desc + 4
    bw = int(max(draw.textlength(l, font=font) for l in lines)) + 36
    bh = lh * len(lines) + 20
    im = Image.new("RGBA", (width, bh + 24), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    x0 = (width - bw) // 2
    d.rounded_rectangle([x0, 12, x0 + bw, 12 + bh], radius=10, fill=(10, 10, 12, 190))
    for k, l in enumerate(lines):
        tw = d.textlength(l, font=font)
        d.text(((width - tw) / 2, 22 + k * lh), l, font=font, fill=(255, 255, 255, 255))
    a = np.asarray(im).astype(np.float32)
    return a[:, :, :3][:, :, ::-1].copy(), a[:, :, 3:4] / 255.0  # BGR, alpha


strips = [(float(t0), float(t1), *overlay(text)) for t0, t1, text in subs]

writer = None
# MPEG-4 at about 2.5 Mbit/s (20 MB a minute) through OpenCV's FFmpeg; Media Foundation's H.264 here is fixed at
# fps x width x height bits a second (200 MB a minute), so it is only the fallback
os.environ["OPENCV_FFMPEG_WRITER_OPTIONS"] = "b;" + str(int(cfg.get("bitrate", 2500000)))
for backend, code, name in ((cv2.CAP_FFMPEG, "mp4v", "MPEG-4"), (cv2.CAP_MSMF, "H264", "H.264 (Media Foundation)")):
    wr = cv2.VideoWriter(dst, backend, cv2.VideoWriter_fourcc(*code), fps, (width, height))
    if wr.isOpened():
        writer, codec = wr, name
        break
if writer is None:
    sys.exit("no video writer")

cap.set(cv2.CAP_PROP_POS_FRAMES, int(start * fps))
f = int(start * fps)
written = 0
skips = [(float(a), float(b)) for a, b in cfg.get("skip", [])]  # parts left out (waiting for a result)
while f < end * fps:
    ok, frame = cap.read()
    if not ok:
        break
    t = f / fps
    if any(a <= t < b for a, b in skips):
        f += 1
        continue
    # a close-up: [t0, t1, x0, y0, x1, y1] in the input's pixels (same shape as the frame, or it is stretched)
    zoomed = False
    for z in cfg.get("zoom", []):
        if z[0] <= t < z[1]:
            x0, y0, x1, y1 = (int(v) for v in z[2:6])
            frame = frame[y0:y1, x0:x1]
            zoomed = True
            break
    if not zoomed and (cl or ct or cr or cb):
        frame = frame[ct:h0 - cb, cl:w0 - cr]
    frame = cv2.resize(frame, (width, height), interpolation=cv2.INTER_AREA if frame.shape[1] >= width else cv2.INTER_CUBIC)
    for t0, t1, rgb, alpha in strips:
        if t0 <= t < t1:
            sh = rgb.shape[0]
            y = height - sh - 8
            roi = frame[y:y + sh].astype(np.float32)
            frame[y:y + sh] = (roi * (1 - alpha) + rgb * alpha).astype(np.uint8)
    writer.write(frame)
    written += 1
    f += 1
# still pictures at the end (an explanation): {"image": path, "seconds": 8, "caption": "text"}
for slide in cfg.get("slides", []):
    still = cv2.imread(slide["image"])
    if still is None:
        continue
    sh, sw = still.shape[:2]
    scale_ = min(width / sw, height / sh)
    canvas = np.full((height, width, 3), (27, 24, 22), np.uint8)
    nw, nh = int(sw * scale_), int(sh * scale_)
    canvas[(height - nh) // 2:(height - nh) // 2 + nh, (width - nw) // 2:(width - nw) // 2 + nw] = cv2.resize(still, (nw, nh), interpolation=cv2.INTER_AREA)
    if slide.get("caption"):
        rgb, alpha = overlay(slide["caption"])
        y = height - rgb.shape[0] - 8
        roi = canvas[y:y + rgb.shape[0]].astype(np.float32)
        canvas[y:y + rgb.shape[0]] = (roi * (1 - alpha) + rgb * alpha).astype(np.uint8)
    for _ in range(int(float(slide.get("seconds", 8)) * fps)):
        writer.write(canvas)
        written += 1
writer.release()
cap.release()

# the same subtitles as an .srt (times of the trimmed video)
def stamp(s):
    s = max(0.0, s)
    return "%02d:%02d:%02d,%03d" % (s // 3600, (s % 3600) // 60, s % 60, (s * 1000) % 1000)
def out_time(t):
    """the input's time t in the output (after the start and the skipped parts)"""
    return t - start - sum(max(0.0, min(t, b) - a) for a, b in skips)
with open(os.path.splitext(dst)[0] + ".srt", "w", encoding="utf-8") as srt:
    for k, (t0, t1, text) in enumerate(subs, 1):
        srt.write(f"{k}\n{stamp(out_time(float(t0)))} --> {stamp(out_time(min(float(t1), end)))}\n{text}\n\n")
print(f"{dst}: {written} frames, {written / fps:.1f} s, {width}x{height}, {codec}, {os.path.getsize(dst) / 1e6:.1f} MB")

# finished as H.264 with a silent sound track (Windows' own MediaComposition, with_silence.ps1 next to this script): a
# video with no sound track at all is sent as a GIF by Telegram and looped like one by chat apps - the user sends these
# to their boss on Telegram. "telegram": false skips it
if cfg.get("telegram", True):
    import subprocess
    import tempfile
    import wave
    here = os.path.dirname(os.path.abspath(__file__))
    wav = os.path.join(tempfile.gettempdir(), "leica_video_silence.wav")
    seconds = int(written / fps) + 5
    with wave.open(wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(48000)
        w.writeframes(b"\x00" * (48000 * 4 * seconds))
    tmp = os.path.splitext(dst)[0] + ".tmp.mp4"
    res = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", os.path.join(here, "with_silence.ps1"),
                          "-In", dst, "-Wav", wav, "-Out", tmp], capture_output=True, text=True)
    if os.path.exists(tmp) and os.path.getsize(tmp) > 100000 and b"mp4a" in open(tmp, "rb").read():
        os.replace(tmp, dst)
        print(f"{dst}: H.264 with a silent sound track (plays as a video on Telegram), {os.path.getsize(dst) / 1e6:.1f} MB")
    else:
        print("could not add the silent sound track (Telegram will show it as a GIF):", res.stdout[-300:], res.stderr[-300:])
