"""Which walls of a building the scan saw: py -I coverage.py <points dir> <tree.txt> <building number> <out.png> [title]
Along the building's outline, every 0.25 m: points within 0.6 m of the wall line at the ground floor (1-3 m up) and
higher up (3 m to the roof edge). Green = the wall seen there, yellow = only one of the two, red = not seen at all.
The roof: share of its 1 m cells with points near the top (seen from above)."""
import re
import sys

import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
from matplotlib.path import Path

folder, tree, number, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
title = sys.argv[5] if len(sys.argv) > 5 else ""
outline = bottom = None
height = None
name = None
with open(tree, encoding="utf-8", errors="replace") as f:
    for line in f:
        s = line.strip()
        m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
        if m:
            name = m.group(2)
            continue
        if s.startswith("V ") and name:
            p = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])
            if re.match(rf"^Building {number} \(", name):
                outline = p
                h = re.search(r"([\d.]+) m high", name)
                height = float(h.group(1)) if h else None
            elif name.startswith(f"Building {number} bottom"):
                bottom = p
            name = None
first = open(folder + "/names.txt", encoding="utf-8").readline().split("\t")
ox, oy = (float(v) for v in first[3].split())
xyz = np.fromfile(folder + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
xyz[:, 0] += ox
xyz[:, 1] += oy
ring = outline[:, :2]
x0, x1 = ring[:, 0].min() - 8, ring[:, 0].max() + 8
y0, y1 = ring[:, 1].min() - 8, ring[:, 1].max() + 8
near = xyz[(xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1)]
base = bottom[0, 2] if bottom is not None else np.percentile(near[:, 2], 3)
top = base + height if height else outline[0, 2]
inside = Path(ring).contains_points(near[:, :2])

# grid of the points by height band for quick look-ups (0.25 m cells)
cell = 0.25
gx0, gy0 = x0, y0
cols, rows = int((x1 - x0) / cell) + 1, int((y1 - y0) / cell) + 1
def grid(mask):
    g = np.zeros((rows, cols), np.int32)
    q = near[mask]
    np.add.at(g, (((q[:, 1] - gy0) / cell).astype(int), ((q[:, 0] - gx0) / cell).astype(int)), 1)
    return g
gLow = grid((near[:, 2] > base + 1.0) & (near[:, 2] < base + 3.0))
gHigh = grid((near[:, 2] >= base + 3.0) & (near[:, 2] < max(top, base + 4.0)))

def seen(g, px, py, ux, uy):
    """points within 0.6 m of the wall line (either side) and 0.25 m along it"""
    total = 0
    for d in np.arange(-0.6, 0.61, cell):
        cx, cy = px - uy * d, py + ux * d
        c, r = int((cx - gx0) / cell), int((cy - gy0) / cell)
        if 0 <= r < rows and 0 <= c < cols:
            total += g[r, c]
    return total >= 3

segs, lengths = [], {"both": 0.0, "one": 0.0, "none": 0.0}
for i in range(len(ring)):
    a, b = ring[i], ring[(i + 1) % len(ring)]
    L = np.hypot(*(b - a))
    if L < 0.1:
        continue
    ux, uy = (b - a) / L
    for t in np.arange(0.0, L, 0.25):
        p = a + (b - a) * (t / L)
        q = a + (b - a) * (min(t + 0.25, L) / L)
        lo, hi = seen(gLow, *p, ux, uy), seen(gHigh, *p, ux, uy)
        kind = "both" if lo and hi else ("one" if lo or hi else "none")
        lengths[kind] += min(0.25, L - t)
        segs.append((p, q, kind))
perimeter = sum(lengths.values())
# the roof: 1 m cells inside the outline with a point within 1.5 m of the top
roofCells = 0
roofSeen = 0
rc = 1.0
inside_pts = near[inside]
high = inside_pts[inside_pts[:, 2] > top - 1.5]
occ = set(zip((high[:, 0] // rc).astype(int), (high[:, 1] // rc).astype(int)))
for cx in np.arange(ring[:, 0].min(), ring[:, 0].max(), rc):
    for cy in np.arange(ring[:, 1].min(), ring[:, 1].max(), rc):
        if Path(ring).contains_point((cx + 0.5, cy + 0.5)):
            roofCells += 1
            roofSeen += (int((cx + 0.5) // rc), int((cy + 0.5) // rc)) in occ
share = {k: 100.0 * v / perimeter for k, v in lengths.items()}
roofShare = 100.0 * roofSeen / max(1, roofCells)
print("walls seen at both heights %.0f%%, at one height only %.0f%%, not seen %.0f%%; roof seen %.0f%%; perimeter %.0f m"
      % (share["both"], share["one"], share["none"], roofShare, perimeter))

fig, ax = plt.subplots(figsize=(12.8, 6.8), dpi=100)
fig.patch.set_facecolor("#16181b")
ax.set_facecolor("#16181b")
band = near[(near[:, 2] > base + 0.3) & (near[:, 2] < top + 2)]
band = band[:: max(1, len(band) // 400000)]
ax.scatter(band[:, 0], band[:, 1], s=0.2, c="#7d838a", linewidths=0)
colours = {"both": "#39ff5a", "one": "#ffd21f", "none": "#ff3b3b"}
for p, q, kind in segs:
    ax.plot([p[0], q[0]], [p[1], q[1]], color=colours[kind], lw=4, solid_capstyle="butt")
ax.set_aspect("equal")
ax.set_xticks([])
ax.set_yticks([])
for sp in ax.spines.values():
    sp.set_visible(False)
ax.legend(handles=[Line2D([0], [0], color=colours["both"], lw=4, label="wall seen by the scanner (%.0f%%)" % share["both"]),
                   Line2D([0], [0], color=colours["one"], lw=4, label="seen only low or only high (%.0f%%)" % share["one"]),
                   Line2D([0], [0], color=colours["none"], lw=4, label="never seen - no points (%.0f%%)" % share["none"])],
          loc="lower left", facecolor="#24272b", edgecolor="#444", labelcolor="white", fontsize=11)
ax.set_title(title or ("Building %d: which walls the scan saw (roof seen: %.0f%%)" % (number, roofShare)), color="white", fontsize=14)
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out)
