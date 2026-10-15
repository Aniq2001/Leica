"""Close-ups of reference outlines: py -I zoom_ref.py <tree.txt> <points dir> <out.png> k1,k2,... [other tree.txt]
Points 0.5 m and up above the lowest nearby (grey), reference (white), outlines (green; the other tree's dashed orange)."""
import re
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


def read(tree):
    refs, outs = [], []
    name = None
    with open(tree, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
            if m:
                name = m.group(2)
                continue
            if s.startswith("V ") and name:
                p = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])[:, :2]
                if name.startswith("1-ok.segmented.contour"):
                    refs.append(p)
                elif re.match(r"^Building \d+ \(", name):
                    outs.append((name.split(" (")[0], p))
                name = None
    return refs, outs


refs, outs = read(sys.argv[1])
pts_dir, out, ks = sys.argv[2], sys.argv[3], [int(k) for k in sys.argv[4].split(",")]
other = read(sys.argv[5])[1] if len(sys.argv) > 5 else []
first = open(pts_dir + "/names.txt", encoding="utf-8").readline().split("\t")
ox, oy = (float(v) for v in first[3].split())
xyz = np.fromfile(pts_dir + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
xyz[:, 0] += ox
xyz[:, 1] += oy
fig, axes = plt.subplots(1, len(ks), figsize=(6.5 * len(ks), 6.5), dpi=100)
axes = np.atleast_1d(axes)
fig.patch.set_facecolor("#16181b")
for ax, k in zip(axes, ks):
    r = refs[k - 1]
    x0, y0 = r.min(axis=0) - 4
    x1, y1 = r.max(axis=0) + 4
    sel = (xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1)
    p = xyz[sel]
    if len(p):
        zlo = np.percentile(p[:, 2], 2)
        p = p[p[:, 2] > zlo + 0.5]
        p = p[:: max(1, len(p) // 250000)]
        ax.scatter(p[:, 0], p[:, 1], s=0.3, c=p[:, 2], cmap="Greys_r", linewidths=0)
    ax.set_facecolor("#16181b")
    q = np.vstack([r, r[:1]])
    ax.plot(q[:, 0], q[:, 1], color="white", lw=1.6)
    for nm, o in outs:
        if (o[:, 0].max() < x0) or (o[:, 0].min() > x1) or (o[:, 1].max() < y0) or (o[:, 1].min() > y1):
            continue
        q = np.vstack([o, o[:1]])
        ax.plot(q[:, 0], q[:, 1], color="#39ff5a", lw=1.3, marker="o", ms=2.5)
    for nm, o in other:
        if (o[:, 0].max() < x0) or (o[:, 0].min() > x1) or (o[:, 1].max() < y0) or (o[:, 1].min() > y1):
            continue
        q = np.vstack([o, o[:1]])
        ax.plot(q[:, 0], q[:, 1], color="#ffa040", lw=1.0, ls="--")
    ax.set_xlim(x0, x1)
    ax.set_ylim(y0, y1)
    ax.set_aspect("equal")
    ax.set_xticks([])
    ax.set_yticks([])
    ax.set_title(f"reference {k}", color="white")
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out)
