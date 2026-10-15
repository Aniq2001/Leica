"""Close-ups of where two runs' outlines differ: py -I zoom_changes.py <before dir> <after dir> <out.png> [half size m] [max views]
Each dir: tree.txt + the harness's point dump (names.txt, 0.f32). Before dashed orange, after green; points 2.5 m and more
above the lowest near them (the walls, upper floors) light, lower ones dim."""
import re
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


def rings(tree):
    res, name = [], None
    for line in open(tree, encoding="utf-8", errors="replace"):
        s = line.strip()
        m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
        if m:
            name = m.group(2)
            continue
        if s.startswith("V ") and name:
            p = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])[:, :2]
            if re.match(r"^Building \d+ \(", name):
                res.append(p)
            name = None
    return res


before, after = rings(sys.argv[1] + "/tree.txt"), rings(sys.argv[2] + "/tree.txt")
out = sys.argv[3]
half = float(sys.argv[4]) if len(sys.argv) > 4 else 8.0
most = int(sys.argv[5]) if len(sys.argv) > 5 else 4
old = np.vstack(before) if before else np.zeros((0, 2))
# the after corners with no before corner within 0.2 m, grouped
new = [p for r in after for p in r if not len(old) or np.min(np.hypot(*(old - p).T)) > 0.2]
centres = []
for p in new:
    if all(np.hypot(*(p - c)) > half for c in centres):
        centres.append(p)
centres = centres[:most]
print(len(new), "new corners,", len(centres), "views")
if not centres:
    sys.exit()
first = open(sys.argv[2] + "/names.txt", encoding="utf-8").readline().split("\t")
ox, oy = (float(v) for v in first[3].split())
xyz = np.fromfile(sys.argv[2] + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
xyz[:, 0] += ox
xyz[:, 1] += oy
fig, axes = plt.subplots(1, len(centres), figsize=(6 * len(centres), 6), dpi=95)
axes = np.atleast_1d(axes)
fig.patch.set_facecolor("#16181b")
for ax, c in zip(axes, centres):
    x0, x1, y0, y1 = c[0] - half, c[0] + half, c[1] - half, c[1] + half
    sel = (xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1)
    p = xyz[sel]
    ax.set_facecolor("#16181b")
    if len(p):
        g = np.percentile(p[:, 2], 2)
        lo, hi = p[p[:, 2] < g + 2.5], p[p[:, 2] >= g + 2.5]
        ax.scatter(lo[:, 0], lo[:, 1], s=0.3, c="#4a4f55", linewidths=0)
        ax.scatter(hi[:, 0], hi[:, 1], s=0.4, c="#c8ccd0", linewidths=0)
    for r in before:
        q = np.vstack([r, r[:1]])
        ax.plot(q[:, 0], q[:, 1], "--", color="#ffa040", lw=1.2)
    for r in after:
        q = np.vstack([r, r[:1]])
        ax.plot(q[:, 0], q[:, 1], "-o", color="#39ff5a", lw=1.3, ms=3)
    ax.set_xlim(x0, x1)
    ax.set_ylim(y0, y1)
    ax.set_aspect("equal")
    ax.set_xticks([])
    ax.set_yticks([])
fig.suptitle("before (orange dashed) / after (green); light = points 2.5 m and up (walls), dim = lower", color="white")
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out)
