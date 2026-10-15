"""Top view of one building's columns before / after: removed ones red, kept ones green, over the points between
0.5 and 2.5 m above the lowest nearby (the walls and columns at walking height).
py -I columns_compare.py <points dir> <before tree> <after tree> <building number> <out.png>"""
import re
import sys

import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


def read(tree, number):
    outline, columns, name = None, [], None
    inside = False
    with open(tree, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
            if m:
                name = m.group(2)
                continue
            g = re.match(r"\[group\] Building (\d+) columns in front", s)
            if g:
                inside = int(g.group(1)) == number
                continue
            if s.startswith("[group]"):
                inside = False
            if s.startswith("V ") and name:
                p = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])
                if re.match(rf"^Building {number} \(", name):
                    outline = p
                elif inside and (name.startswith("column") or name.startswith("pole")):
                    columns.append((name, p))
                name = None
    return outline, columns


folder, tb, ta, number, out = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
outline, before = read(tb, number)
_, after = read(ta, number)
first = open(folder + "/names.txt", encoding="utf-8").readline().split("\t")
ox, oy = (float(v) for v in first[3].split())
xyz = np.fromfile(folder + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
xyz[:, 0] += ox
xyz[:, 1] += oy
x0, x1 = outline[:, 0].min() - 6, outline[:, 0].max() + 6
y0, y1 = outline[:, 1].min() - 6, outline[:, 1].max() + 6
sel = (xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1)
p = xyz[sel]
ground = np.percentile(p[:, 2], 3)
band = p[(p[:, 2] > ground + 0.5) & (p[:, 2] < ground + 2.5)]
fig, ax = plt.subplots(figsize=(12, 12 * (y1 - y0) / (x1 - x0)), dpi=120)
fig.patch.set_facecolor("#16181b")
ax.set_facecolor("#16181b")
ax.scatter(band[:, 0], band[:, 1], s=0.3, c="#9aa0a6", linewidths=0)
o = np.vstack([outline, outline[:1]])
ax.plot(o[:, 0], o[:, 1], color="#39ff5a", lw=1.2)
centres_after = [c[1][:, :2].mean(axis=0) for c in after]
for name, c in before:
    centre = c[:, :2].mean(axis=0)
    kept = any(np.hypot(*(centre - a)) < 0.3 for a in centres_after)
    ring = c[: len(c) // 4 + 1, :2] if len(c) > 8 else c[:, :2]
    ax.plot(c[:, 0], c[:, 1], color="#39ff5a" if kept else "#ff4040", lw=1.6)
    ax.annotate(name.split(" (")[0].split()[-1], centre, color="white", fontsize=7)
ax.set_aspect("equal")
ax.set_xticks([])
ax.set_yticks([])
ax.set_title(f"Building {number}: columns kept (green) / removed as wall piers (red) - points 0.5 to 2.5 m up", color="white")
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out, len(before), "before,", len(after), "after")
