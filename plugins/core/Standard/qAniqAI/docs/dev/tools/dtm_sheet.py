"""Side-by-side DTMs of several runs: py -I dtm_sheet.py <out.png> <dsm points .f32 + names.txt dir> <run dir>:<label> ...
Each run dir holds the harness dump of its "DTM" cloud(s) (names.txt + n.f32). Shaded relief coloured by height (one colour
scale for all), and a height profile along the scan's long diagonal: the DSM (top of everything) and each DTM."""
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np


def load(d, want=None):
    for line in open(d + "/names.txt", encoding="utf-8"):
        k, n, name, shift = line.rstrip("\n").split("\t")
        if want is None or name.startswith(want):
            p = np.fromfile(f"{d}/{k}.f32", dtype=np.float32).reshape(-1, 3).astype(np.float64)
            sx, sy = (float(v) for v in shift.split())
            p[:, 0] += sx
            p[:, 1] += sy
            return p, name
    return None, None


out, dsm_dir = sys.argv[1], sys.argv[2]
runs = [a.split(":", 1) for a in sys.argv[3:]]
dsm_pts, _ = load(dsm_dir, "SAMPLE")
x0, y0 = dsm_pts[:, 0].min(), dsm_pts[:, 1].min()
nx, ny = int(dsm_pts[:, 0].max() - x0) + 1, int(dsm_pts[:, 1].max() - y0) + 1


def grid(p, top=True):
    g = np.full((ny, nx), np.nan)
    ix = np.clip((p[:, 0] - x0).astype(int), 0, nx - 1)
    iy = np.clip((p[:, 1] - y0).astype(int), 0, ny - 1)
    o = np.argsort(p[:, 2]) if top else np.argsort(-p[:, 2])
    g[iy[o], ix[o]] = p[o, 2]
    return g


def shade(z):
    zz = np.where(np.isnan(z), np.nanmean(z), z)
    gy, gx = np.gradient(zz)
    s = (-gx * 0.7 - gy * 0.7 + 1) / np.sqrt(gx ** 2 + gy ** 2 + 1)
    return np.where(np.isnan(z), np.nan, s)


dsm = grid(dsm_pts)
grids = []
for d, label in runs:
    p, name = load(d, "DTM")
    grids.append((label, grid(p) if p is not None else None, name))
vals = np.concatenate([g[np.isfinite(g)] for _, g, _ in grids if g is not None])
lo, hi = np.percentile(vals, 1), np.percentile(vals, 99.5)
cols = len(grids) + 1
fig = plt.figure(figsize=(4.2 * min(cols, 4), 4.4 * ((cols + 3) // 4) + 3.6), dpi=90)
fig.patch.set_facecolor("#16181b")
rows = (cols + 3) // 4
panels = [("DSM (the scan: top of everything)", dsm)] + [(l, g) for l, g, _ in grids]
for k, (label, g) in enumerate(panels):
    ax = fig.add_subplot(rows + 1, 4, k + 1)
    ax.set_facecolor("#16181b")
    if g is not None:
        ax.imshow(g, origin="lower", cmap="terrain", vmin=lo, vmax=hi + (25 if k == 0 else 0))
        ax.imshow(shade(g), origin="lower", cmap="gray", alpha=0.45)
        ax.set_title(f"{label}\n{np.nanmin(g):.0f} - {np.nanmax(g):.0f} m", color="white", fontsize=10)
    else:
        ax.set_title(label + "\n(no DTM)", color="#ff6060", fontsize=10)
    ax.axis("off")
# profile along the long diagonal of the scanned area
ax = fig.add_subplot(rows + 1, 1, rows + 1)
ax.set_facecolor("#1d2024")
t = np.linspace(0, 1, 600)
fin = np.argwhere(np.isfinite(dsm))
a = fin[np.argmin(fin[:, 0] + fin[:, 1])]
b = fin[np.argmax(fin[:, 0] + fin[:, 1])]
r = (a[0] + t * (b[0] - a[0])).astype(int)
c = (a[1] + t * (b[1] - a[1])).astype(int)
dist = t * np.hypot(b[0] - a[0], b[1] - a[1])
ax.plot(dist, dsm[r, c], color="#7fbf5f", lw=1, label="DSM (trees)")
palette = ["#ffffff", "#4fc3f7", "#ffb74d", "#ba68c8", "#ef5350", "#fff176", "#80cbc4"]
for (label, g, _), colr in zip(grids, palette):
    if g is not None:
        ax.plot(dist, g[r, c], color=colr, lw=1.3, label=label)
ax.set_xlabel("metres along the diagonal", color="white")
ax.set_ylabel("height (m)", color="white")
ax.tick_params(colors="white")
ax.legend(fontsize=8, facecolor="#1d2024", labelcolor="white", ncol=4)
ax.set_title("Height profile across the scan: the DSM (green, the tree tops) and each DTM", color="white", fontsize=10)
fig.tight_layout()
fig.savefig(out, facecolor=fig.get_facecolor())
print(out)
