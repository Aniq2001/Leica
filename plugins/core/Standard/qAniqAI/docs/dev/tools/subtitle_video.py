"""Burns subtitles into a screen recording (and writes the same as an .srt next to it), trimmed and scaled, muted (a silent
sound track, so Telegram sends it as a video, not a GIF).

py -I subtitle_video.py <subs.json>
subs.json: {"input": "...mp4", "output": "...mp4", "start": 9.0, "end": 63.0, "width": 1280,
            "subs": [[t0, t1, "text"], ...]}   (times in seconds of the input video)
Several videos one after the other: {"output": ..., "width": 1280, "parts": [{"input": ..., "start", "end", "skip",
            "zoom", "crop", "subs", "fit"}, ...]} - each part's times are its own video's; "fit": true letterboxes a video
            of another shape (a video the AI made) instead of stretching it.
Camera work on a recording: "zoom": [[t0, t1, x0, y0, x1, y1, ease s]] (a smooth zoom in and back out), "hold": [[t, s]]
(stop on the frame at t for s seconds), "marks": [[t0, t1, x0, y0, x1, y1]] (a yellow box round what to look at).
"""
import json
import os
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

cfg = json.load(open(sys.argv[1], encoding="utf-8-sig"))
dst = cfg["output"]
width = int(cfg.get("width", 1280))
parts = cfg.get("parts") or [cfg]


def crop_of(part):
    # trim the edges of every frame: the red glow round the screen while the computer is being controlled
    # ("crop": [left, top, right, bottom] pixels to cut off; about 46, 42, 46, 10 for that glow)
    return [int(v) for v in part.get("crop", [0, 0, 0, 0])]


# the output's shape and frame rate: the first part's
first = cv2.VideoCapture(parts[0]["input"])
fps = float(cfg.get("fps") or first.get(cv2.CAP_PROP_FPS) or 30.0)
w0, h0 = int(first.get(cv2.CAP_PROP_FRAME_WIDTH)), int(first.get(cv2.CAP_PROP_FRAME_HEIGHT))
first.release()
cl, ct, cr, cb = crop_of(parts[0])
height = int(round((h0 - ct - cb) * width / (w0 - cl - cr) / 2)) * 2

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


def letterbox(image):
    """the picture whole, centred on the dark background"""
    sh, sw = image.shape[:2]
    scale_ = min(width / sw, height / sh)
    canvas = np.full((height, width, 3), (27, 24, 22), np.uint8)
    nw, nh = int(sw * scale_), int(sh * scale_)
    canvas[(height - nh) // 2:(height - nh) // 2 + nh, (width - nw) // 2:(width - nw) // 2 + nw] = cv2.resize(
        image, (nw, nh), interpolation=cv2.INTER_AREA if scale_ < 1 else cv2.INTER_CUBIC)
    return canvas


def burn(frame, rgb, alpha):
    y = height - rgb.shape[0] - 8
    roi = frame[y:y + rgb.shape[0]].astype(np.float32)
    frame[y:y + rgb.shape[0]] = (roi * (1 - alpha) + rgb * alpha).astype(np.uint8)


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

written = 0
srt_lines = []  # (output start, output end, text)
for part in parts:
    cap = cv2.VideoCapture(part["input"])
    pfps = cap.get(cv2.CAP_PROP_FPS) or fps
    n = int(cap.get(cv2.CAP_PROP_FRAME_COUNT))
    pw, ph = int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)), int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
    start = float(part.get("start", 0.0))
    end = float(part["end"]) if part.get("end") is not None else n / pfps
    skips = [(float(a), float(b)) for a, b in part.get("skip", [])]  # parts left out (waiting for a result)
    pcl, pct, pcr, pcb = crop_of(part)
    fit = bool(part.get("fit", False))
    strips = [(float(t0), float(t1), *overlay(text)) for t0, t1, text in part.get("subs", [])]
    offset = written / fps

    def out_time(t):
        """the part's time t in the output (after its start and the skipped parts)"""
        return offset + t - start - sum(max(0.0, min(t, b) - a) for a, b in skips)

    for t0, t1, text in part.get("subs", []):
        srt_lines.append((out_time(float(t0)), out_time(min(float(t1), end)), text))

    cap.set(cv2.CAP_PROP_POS_FRAMES, int(start * pfps))
    f = int(start * pfps)
    kept = 0.0  # seconds of this part written so far
    part_frames = 0
    while f < end * pfps:
        ok, frame = cap.read()
        if not ok:
            break
        t = f / pfps
        f += 1
        if any(a <= t < b for a, b in skips):
            continue
        # boxes drawn round what to look at: [t0, t1, x0, y0, x1, y1] in the input's pixels (they zoom with the frame)
        for m in part.get("marks", []):
            if m[0] <= t < m[1]:
                cv2.rectangle(frame, (int(m[2]), int(m[3])), (int(m[4]), int(m[5])), (0, 212, 255), 2, cv2.LINE_AA)
        # a close-up: [t0, t1, x0, y0, x1, y1] in the input's pixels (same shape as the frame, or it is stretched);
        # a 7th value eases into it and back out over that many seconds (a camera zoom, not a cut)
        zoomed = False
        for z in part.get("zoom", []):
            if z[0] <= t < z[1]:
                x0, y0, x1, y1 = (float(v) for v in z[2:6])
                ease = float(z[6]) if len(z) > 6 else 0.0
                if ease > 0.0:
                    k = min(1.0, (t - z[0]) / ease, (z[1] - t) / ease)
                    k = k * k * (3.0 - 2.0 * k)  # smooth start and stop
                    fx0, fy0, fx1, fy1 = pcl, pct, pw - pcr, ph - pcb
                    x0, y0 = fx0 + (x0 - fx0) * k, fy0 + (y0 - fy0) * k
                    x1, y1 = fx1 + (x1 - fx1) * k, fy1 + (y1 - fy1) * k
                frame = frame[int(round(y0)):int(round(y1)), int(round(x0)):int(round(x1))]
                zoomed = True
                break
        if not zoomed and (pcl or pct or pcr or pcb):
            frame = frame[pct:ph - pcb, pcl:pw - pcr]
        if fit:
            frame = letterbox(frame)
        else:
            frame = cv2.resize(frame, (width, height), interpolation=cv2.INTER_AREA if frame.shape[1] >= width else cv2.INTER_CUBIC)
        for t0, t1, rgb, alpha in strips:
            if t0 <= t < t1:
                burn(frame, rgb, alpha)
        # as many output frames as this input frame lasts (the parts can have other frame rates); "hold": [[t, seconds]]
        # stops on the frame at t for that long (time to read what is zoomed in on)
        kept += 1.0 / pfps
        for h in part.get("hold", []):
            if t <= float(h[0]) < t + 1.0 / pfps:
                kept += float(h[1])
        while part_frames < round(kept * fps):
            writer.write(frame)
            written += 1
            part_frames += 1
    cap.release()

# still pictures at the end (an explanation): {"image": path, "seconds": 8, "caption": "text"}
for slide in cfg.get("slides", []):
    still = cv2.imread(slide["image"])
    if still is None:
        continue
    canvas = letterbox(still)
    if slide.get("caption"):
        burn(canvas, *overlay(slide["caption"]))
    for _ in range(int(float(slide.get("seconds", 8)) * fps)):
        writer.write(canvas)
        written += 1
writer.release()


# the same subtitles as an .srt (times of the trimmed video)
def stamp(s):
    s = max(0.0, s)
    return "%02d:%02d:%02d,%03d" % (s // 3600, (s % 3600) // 60, s % 60, (s * 1000) % 1000)


with open(os.path.splitext(dst)[0] + ".srt", "w", encoding="utf-8") as srt:
    for k, (t0, t1, text) in enumerate(srt_lines, 1):
        srt.write(f"{k}\n{stamp(t0)} --> {stamp(t1)}\n{text}\n\n")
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
    # backslashes: Windows' StorageFile cannot open "C:/..." (an output written with forward slashes got no sound track)
    res = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", os.path.join(here, "with_silence.ps1"),
                          "-In", os.path.normpath(dst), "-Wav", os.path.normpath(wav), "-Out", os.path.normpath(tmp)],
                         capture_output=True, text=True)
    if os.path.exists(tmp) and os.path.getsize(tmp) > 100000 and b"mp4a" in open(tmp, "rb").read():
        os.replace(tmp, dst)
        print(f"{dst}: H.264 with a silent sound track (plays as a video on Telegram), {os.path.getsize(dst) / 1e6:.1f} MB")
    else:
        print("could not add the silent sound track (Telegram will show it as a GIF):", res.stdout[-300:], res.stderr[-300:])
