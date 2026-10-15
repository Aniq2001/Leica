"""Heights and classes of the points in and round one building outline: py -I inspect_building.py <dataset dir> <tree.txt> <building number>"""
import re
import sys

import numpy as np
from matplotlib.path import Path

folder, tree, number = sys.argv[1], sys.argv[2], int(sys.argv[3])
ring = None
frame = None
name = None
with open(tree, encoding="utf-8", errors="replace") as f:
    for line in f:
        s = line.strip()
        m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
        if m:
            name = m.group(2)
            continue
        if s.startswith("V ") and name:
            pts = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])
            if re.match(rf"^Building {number} \(", name):
                ring = pts
            elif name.startswith(f"Building {number} in 3D"):
                frame = pts
            name = None
print("outline drawn at z", ring[0, 2] if ring is not None else None)
if frame is not None:
    print("3D frame from z %.2f to %.2f" % (frame[:, 2].min(), frame[:, 2].max()))
first = open(folder + "/names.txt", encoding="utf-8").readline().split("\t")
ox, oy = (float(v) for v in first[3].split())
xyz = np.fromfile(folder + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
xyz[:, 0] += ox
xyz[:, 1] += oy
cls = np.fromfile(folder + "/0.cls", dtype=np.uint8)
inside = Path(ring[:, :2]).contains_points(xyz[:, :2])
print("points inside:", inside.sum())
for c in np.unique(cls[inside]):
    z = xyz[inside & (cls == c), 2]
    print("  class %2d: %7d points, z %.1f .. %.1f (median %.1f)" % (c, len(z), z.min(), z.max(), np.median(z)))
# the ground round it: class 2 within 10 m of the outline's box
x0, y0 = ring[:, 0].min() - 10, ring[:, 1].min() - 10
x1, y1 = ring[:, 0].max() + 10, ring[:, 1].max() + 10
near = (xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1) & ~inside
for c in np.unique(cls[near]):
    z = xyz[near & (cls == c), 2]
    print("  round it, class %2d: %7d points, z %.1f .. %.1f (median %.1f, 2nd pct %.1f)" % (c, len(z), z.min(), z.max(), np.median(z), np.percentile(z, 2)))
