"""3D picture of the building outlines in a harness tree file: py -I plot3d.py <tree.txt> <out.png> [elev azim]"""
import re
import sys

import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

tree, out = sys.argv[1], sys.argv[2]
elev = float(sys.argv[3]) if len(sys.argv) > 3 else 28
azim = float(sys.argv[4]) if len(sys.argv) > 4 else -55
lines = []
name = None
closed = False
with open(tree, encoding="utf-8", errors="replace") as f:
    for line in f:
        s = line.strip()
        m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
        if m:
            name, closed = m.group(2), bool(m.group(1))
            continue
        if s.startswith("V ") and name is not None:
            pts = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])
            if closed:
                pts = np.vstack([pts, pts[:1]])
            lines.append((name, pts))
            name = None

def colour(n):
    if " in 3D" in n:
        return "#39ff5a", 1.0
    if n.startswith("column") or n.startswith("pole"):
        return "#ff9a1f", 1.6
    if n.startswith("window") or n.startswith("door"):
        return "#7fd3ff", 0.6
    m = re.match(r"level (\d+) outline", n)
    if m:
        return ["#1f77b4", "#ff7f0e", "#2ca02c", "#d62728", "#9467bd", "#8c564b"][(int(m.group(1)) - 1) % 6], 1.6
    if re.match(r"^Building \d+ \(", n):
        return "#39ff5a", 1.6
    return None, 0

allp = np.vstack([p for n, p in lines if colour(n)[0]])
ox, oy, oz = allp[:, 0].min(), allp[:, 1].min(), allp[:, 2].min()
fig = plt.figure(figsize=(11, 8), dpi=120)
fig.patch.set_facecolor("#16181b")
ax = fig.add_subplot(111, projection="3d")
ax.set_facecolor("#16181b")
for n, p in lines:
    c, w = colour(n)
    if not c:
        continue
    ax.plot(p[:, 0] - ox, p[:, 1] - oy, p[:, 2] - oz, color=c, lw=w)
span = np.ptp(allp, axis=0)
ax.set_box_aspect((span[0], span[1], max(span[2], 1.0)))
ax.view_init(elev=elev, azim=azim)
ax.set_axis_off()
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out, len(lines), "lines")

