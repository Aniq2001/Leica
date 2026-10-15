"""Scores building outlines against reference outlines in the same tree file (Sample-Layout: the boss's 16
"1-ok.segmented.contour" polylines). py -I score_reference.py <tree.txt> [out.png] [points dir]
Per reference: the best outline's IoU, its corners (a turn of 20 deg or more between edges of 0.4 m or more) hit by an
outline corner within 0.5 m. Overall: IoU of the union of the references and the union of the outlines."""
import re
import sys

import numpy as np
from matplotlib.path import Path

tree = sys.argv[1]
out = sys.argv[2] if len(sys.argv) > 2 else None
pts_dir = sys.argv[3] if len(sys.argv) > 3 else None
refs, outs, shapes = [], [], []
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
            elif re.match(r"^shape \d+ \(", name):
                shapes.append(p)
            name = None


def corners(ring, turn_deg=20.0, min_edge=0.4):
    n = len(ring)
    res = []
    for i in range(n):
        a, b, c = ring[i - 1], ring[i], ring[(i + 1) % n]
        e1, e2 = b - a, c - b
        if np.hypot(*e1) < min_edge or np.hypot(*e2) < min_edge:
            continue
        t = abs(np.degrees(np.arctan2(e1[0] * e2[1] - e1[1] * e2[0], e1 @ e2)))
        if t >= turn_deg:
            res.append(b)
    return np.array(res).reshape(-1, 2)


allp = np.vstack(refs + [p for _, p in outs])
x0, y0 = allp.min(axis=0) - 2
x1, y1 = allp.max(axis=0) + 2
cell = 0.1
gx = np.arange(x0, x1, cell) + cell / 2
gy = np.arange(y0, y1, cell) + cell / 2
XX, YY = np.meshgrid(gx, gy)
centres = np.column_stack([XX.ravel(), YY.ravel()])


def mask(ring):
    bx0, by0 = ring.min(axis=0)
    bx1, by1 = ring.max(axis=0)
    sel = (centres[:, 0] >= bx0) & (centres[:, 0] <= bx1) & (centres[:, 1] >= by0) & (centres[:, 1] <= by1)
    m = np.zeros(len(centres), bool)
    m[sel] = Path(ring).contains_points(centres[sel])
    return m


refMasks = [mask(r) for r in refs]
outMasks = [mask(p) for _, p in outs]
refU = np.any(refMasks, axis=0)
outU = np.any(outMasks, axis=0) if outMasks else np.zeros(len(centres), bool)
inter, union = (refU & outU).sum(), (refU | outU).sum()
outCorners = np.vstack([p for _, p in outs]) if outs else np.zeros((0, 2))
rows = []
hitTotal = cornerTotal = found = 0
for k, (r, rm) in enumerate(zip(refs, refMasks), 1):
    best, bestName = 0.0, "-"
    for (nm, _), om in zip(outs, outMasks):
        u = (rm | om).sum()
        iou = (rm & om).sum() / u if u else 0.0
        if iou > best:
            best, bestName = iou, nm
    cov = (rm & outU).sum() / max(1, rm.sum())
    cs = corners(r)
    hits = sum(1 for c in cs if len(outCorners) and np.min(np.hypot(*(outCorners - c).T)) <= 0.5)
    hitTotal += hits
    cornerTotal += len(cs)
    found += cov >= 0.5
    rows.append((k, rm.sum() * cell * cell, best, bestName, cov, hits, len(cs)))
print("%3s %8s %6s %-12s %6s %8s" % ("ref", "area m2", "IoU", "outline", "cover", "corners"))
for k, a, iou, nm, cov, h, c in rows:
    print("%3d %8.0f %6.2f %-12s %5.0f%% %4d/%-3d" % (k, a, iou, nm, 100 * cov, h, c))
print("overall: IoU %.3f, precision %.3f, recall %.3f; references found %d/%d; corners hit %d/%d"
      % (inter / union, inter / max(1, outU.sum()), inter / max(1, refU.sum()), found, len(refs), hitTotal, cornerTotal))

if out:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(14, 14 * (y1 - y0) / (x1 - x0)), dpi=110)
    fig.patch.set_facecolor("#16181b")
    ax.set_facecolor("#16181b")
    if pts_dir:
        first = open(pts_dir + "/names.txt", encoding="utf-8").readline().split("\t")
        ox, oy = (float(v) for v in first[3].split())
        xyz = np.fromfile(pts_dir + "/0.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
        xyz[:, 0] += ox
        xyz[:, 1] += oy
        sel = (xyz[:, 0] > x0) & (xyz[:, 0] < x1) & (xyz[:, 1] > y0) & (xyz[:, 1] < y1)
        p = xyz[sel][:: max(1, sel.sum() // 600000)]
        ax.scatter(p[:, 0], p[:, 1], s=0.15, c="#5b6066", linewidths=0)
    for s_ in shapes:
        q = np.vstack([s_, s_[:1]])
        ax.plot(q[:, 0], q[:, 1], color="#8a8f96", lw=0.6, ls="--")
    for k, r in enumerate(refs, 1):
        q = np.vstack([r, r[:1]])
        ax.plot(q[:, 0], q[:, 1], color="white", lw=1.4)
        ax.annotate(str(k), r.mean(axis=0), color="white", fontsize=9)
        for c in corners(r):
            hit = len(outCorners) and np.min(np.hypot(*(outCorners - c).T)) <= 0.5
            ax.plot(c[0], c[1], "o", ms=4, color="#39ff5a" if hit else "#ff3b3b")
    for nm, p in outs:
        q = np.vstack([p, p[:1]])
        ax.plot(q[:, 0], q[:, 1], color="#39ff5a", lw=1.2)
    ax.set_aspect("equal")
    ax.set_xticks([])
    ax.set_yticks([])
    ax.set_title("white = reference (boss), green = AI outline, dashed = set aside as not square; dots = reference corners hit (green) / missed (red)",
                 color="white", fontsize=10)
    fig.tight_layout()
    fig.savefig(out, facecolor=fig.get_facecolor())
    print(out)
