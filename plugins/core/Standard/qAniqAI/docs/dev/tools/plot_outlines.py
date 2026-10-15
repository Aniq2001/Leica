"""Top-view pictures and a class-6 score of the building outlines made by the qAniqAI harness.

py -I plot_outlines.py <dataset dir> [<dataset dir> ...]
Each dataset dir holds the harness's tree.txt (--tree file: polylines with global vertices), names.txt and
0.f32 / 0.cls (--clouds: the scan's points, x y z float32 minus an offset, and their LAS classes).
Writes <dir>/outlines.png and prints one line of scores per dataset.
"""
import os
import re
import sys

import numpy as np
import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.path import Path


def read_tree(path):
    polys = []
    name = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            s = line.strip()
            m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
            if m:
                name = m.group(2)
                continue
            if s.startswith("V ") and name is not None:
                pts = []
                for t in s[2:].split(","):
                    v = t.split()
                    if len(v) >= 2:
                        pts.append((float(v[0]), float(v[1])))
                if len(pts) >= 2:
                    polys.append((name, np.array(pts)))
                name = None
    return polys


def read_points(folder):
    with open(os.path.join(folder, "names.txt"), encoding="utf-8", errors="replace") as f:
        first = f.readline().rstrip("\n").split("\t")
    ox, oy = (float(v) for v in first[3].split())
    xyz = np.fromfile(os.path.join(folder, "0.f32"), dtype=np.float32).reshape(-1, 3).astype(np.float64)
    xyz[:, 0] += ox
    xyz[:, 1] += oy
    cls_path = os.path.join(folder, "0.cls")
    cls = np.fromfile(cls_path, dtype=np.uint8) if os.path.exists(cls_path) else np.zeros(len(xyz), np.uint8)
    if len(cls) != len(xyz):
        cls = np.zeros(len(xyz), np.uint8)
    return xyz, cls


def dilate(mask, steps=1):
    out = mask.copy()
    for _ in range(steps):
        m = out.copy()
        m[1:, :] |= out[:-1, :]
        m[:-1, :] |= out[1:, :]
        m[:, 1:] |= out[:, :-1]
        m[:, :-1] |= out[:, 1:]
        out = m
    return out


def erode(mask, steps=1):
    return ~dilate(~mask, steps)


def rasterize(polys, x0, y0, cell, cols, rows):
    mask = np.zeros((rows, cols), bool)
    for ring in polys:
        if len(ring) < 3:
            continue
        cx0 = max(0, int((ring[:, 0].min() - x0) / cell))
        cx1 = min(cols - 1, int((ring[:, 0].max() - x0) / cell) + 1)
        cy0 = max(0, int((ring[:, 1].min() - y0) / cell))
        cy1 = min(rows - 1, int((ring[:, 1].max() - y0) / cell) + 1)
        if cx1 < cx0 or cy1 < cy0:
            continue
        gx, gy = np.meshgrid(np.arange(cx0, cx1 + 1), np.arange(cy0, cy1 + 1))
        centres = np.column_stack([x0 + (gx.ravel() + 0.5) * cell, y0 + (gy.ravel() + 0.5) * cell])
        inside = Path(ring).contains_points(centres).reshape(gy.shape)
        mask[cy0:cy1 + 1, cx0:cx1 + 1] |= inside
    return mask


def groups(mask):
    """4-connected groups of a (small) boolean grid: list of cell counts and a label grid."""
    labels = np.zeros(mask.shape, np.int32)
    sizes = []
    rows, cols = mask.shape
    for start in zip(*np.nonzero(mask)):
        if labels[start]:
            continue
        sizes.append(0)
        lab = len(sizes)
        stack = [start]
        labels[start] = lab
        while stack:
            r, c = stack.pop()
            sizes[-1] += 1
            for rr, cc in ((r + 1, c), (r - 1, c), (r, c + 1), (r, c - 1)):
                if 0 <= rr < rows and 0 <= cc < cols and mask[rr, cc] and not labels[rr, cc]:
                    labels[rr, cc] = lab
                    stack.append((rr, cc))
    return sizes, labels


def score(xyz, cls, outlines, holes):
    """Area IoU / precision / recall of the outlines against the file's own building class (6), and how many of
    the class-6 buildings (groups of 20 m2 or more) the outlines catch (half of their area or more)."""
    b = cls == 6
    if b.sum() < 500:
        return None
    x0, y0 = xyz[:, 0].min(), xyz[:, 1].min()
    w, h = xyz[:, 0].max() - x0, xyz[:, 1].max() - y0
    # building points per unit of area actually covered by buildings (1-unit cells with a building point)
    occupied = len(np.unique(((xyz[b, 1] - y0).astype(np.int64) * (int(w) + 2) + (xyz[b, 0] - x0).astype(np.int64))))
    density = b.sum() / max(1.0, occupied)
    cell = max(0.5, 1.6 / np.sqrt(max(density, 1e-6)))  # about 2-3 building points a cell
    while (w / cell + 2) * (h / cell + 2) > 16e6:
        cell *= 1.25
    cols, rows = int(w / cell) + 2, int(h / cell) + 2
    truth = np.zeros((rows, cols), bool)
    truth[((xyz[b, 1] - y0) / cell).astype(int), ((xyz[b, 0] - x0) / cell).astype(int)] = True
    truth = erode(dilate(truth, 1), 1)  # close the gaps between points
    pred = rasterize(outlines, x0, y0, cell, cols, rows) & ~rasterize(holes, x0, y0, cell, cols, rows)
    inter = (truth & pred).sum()
    union = (truth | pred).sum()
    iou = inter / union if union else 0.0
    precision = inter / pred.sum() if pred.sum() else 0.0
    recall = inter / truth.sum() if truth.sum() else 0.0
    # buildings: class-6 groups of 20 m2 or more on a 1 m grid
    gcell = max(1.0, cell)
    gc, gr = int(w / gcell) + 2, int(h / gcell) + 2
    coarse = np.zeros((gr, gc), bool)
    coarse[((xyz[b, 1] - y0) / gcell).astype(int), ((xyz[b, 0] - x0) / gcell).astype(int)] = True
    coarse = erode(dilate(coarse, 1), 1)
    sizes, labels = groups(coarse)
    pc = rasterize(outlines, x0, y0, gcell, gc, gr)
    big = [k + 1 for k, s in enumerate(sizes) if s * gcell * gcell >= 20.0]
    caught = sum(1 for lab in big if (pc & (labels == lab)).sum() >= 0.5 * (labels == lab).sum())
    return dict(cell=cell, iou=iou, precision=precision, recall=recall, buildings=len(big), caught=caught)


def picture(folder, xyz, outlines, edges, columns, title, out):
    n = len(xyz)
    step = max(1, n // 1500000)
    p = xyz[::step]
    z = p[:, 2]
    lo, hi = np.percentile(z, 2), np.percentile(z, 98)
    w, h = np.ptp(p[:, 0]), np.ptp(p[:, 1])
    size = 11.0
    fig_w, fig_h = (size, size * h / w) if w >= h else (size * w / h, size)
    fig, ax = plt.subplots(figsize=(max(fig_w, 5), max(fig_h, 5)), dpi=130)
    fig.patch.set_facecolor("#16181b")
    ax.set_facecolor("#16181b")
    ax.scatter(p[:, 0], p[:, 1], c=np.clip(z, lo, hi), cmap="gray", s=0.15 if len(p) > 300000 else 0.6,
               linewidths=0, alpha=0.9)
    for ring in edges:
        r = np.vstack([ring, ring[:1]])
        ax.plot(r[:, 0], r[:, 1], color="white", lw=0.4, alpha=0.6)
    for ring in outlines:
        r = np.vstack([ring, ring[:1]])
        ax.plot(r[:, 0], r[:, 1], color="#39ff5a", lw=1.3)
    for ring in columns:
        r = np.vstack([ring, ring[:1]])
        ax.plot(r[:, 0], r[:, 1], color="#ff9a1f", lw=1.0)
    ax.set_aspect("equal")
    ax.set_xticks([])
    ax.set_yticks([])
    for s in ax.spines.values():
        s.set_visible(False)
    ax.set_title(title, color="white", fontsize=10, loc="left")
    fig.tight_layout()
    fig.savefig(out, facecolor=fig.get_facecolor())
    plt.close(fig)


def main():
    for folder in sys.argv[1:]:
        name = os.path.basename(os.path.normpath(folder))
        polys = read_tree(os.path.join(folder, "tree.txt"))
        outlines = [r for n, r in polys if re.match(r"^Building \d+ \(", n)]
        edges = [r for n, r in polys if n.endswith("true edge")]
        holes = [r for n, r in polys if "courtyard" in n.lower()]
        columns = [r for n, r in polys if n.startswith("column") or n.startswith("pole")]
        xyz, cls = read_points(folder)
        s = score(xyz, cls, outlines, holes)
        if s:
            line = ("{:<30} {:>3} outlines | vs class 6 (cell {:.2f}): IoU {:.2f}, precision {:.2f}, recall {:.2f}; "
                    "buildings caught {}/{}").format(name, len(outlines), s["cell"], s["iou"], s["precision"],
                                                       s["recall"], s["caught"], s["buildings"])
            title = "{}  -  {} building outlines  -  IoU {:.2f} with the file's building class, {}/{} buildings".format(
                name, len(outlines), s["iou"], s["caught"], s["buildings"])
        else:
            line = "{:<30} {:>3} outlines | no building class in the file".format(name, len(outlines))
            title = "{}  -  {} building outlines".format(name, len(outlines))
        print(line, flush=True)
        picture(folder, xyz, outlines, edges, columns, title, os.path.join(folder, "outlines.png"))


if __name__ == "__main__":
    main()
