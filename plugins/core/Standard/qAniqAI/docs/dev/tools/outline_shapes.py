"""Size and shape of each building outline in a harness tree file: py -I outline_shapes.py <tree.txt>"""
import re
import sys

import numpy as np

name = None
rows = []
with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
    for line in f:
        s = line.strip()
        m = re.match(r"\[polyline \d+( closed)?\] (.*)", s)
        if m:
            name = m.group(2)
            continue
        if s.startswith("V ") and name and re.match(r"^Building \d+ \(", name):
            p = np.array([[float(v) for v in t.split()[:3]] for t in s[2:].split(",") if len(t.split()) >= 3])[:, :2]
            area = 0.5 * abs(np.dot(p[:, 0], np.roll(p[:, 1], 1)) - np.dot(p[:, 1], np.roll(p[:, 0], 1)))
            # minimum-area rectangle over the hull's edge directions
            best = None
            for i in range(len(p)):
                d = p[(i + 1) % len(p)] - p[i]
                if np.hypot(*d) < 1e-9:
                    continue
                u = d / np.hypot(*d)
                v = np.array([-u[1], u[0]])
                a, b = p @ u, p @ v
                r = (np.ptp(a) * np.ptp(b), max(np.ptp(a), np.ptp(b)), min(np.ptp(a), np.ptp(b)))
                if best is None or r[0] < best[0]:
                    best = r
            h = re.search(r"([\d.]+) m high", name)
            rows.append((name.split(" (")[0], area, best[1], best[2], float(h.group(1)) if h else 0.0, len(p)))
            name = None
print("%-12s %9s %8s %8s %7s %6s %7s" % ("outline", "area m2", "length", "width", "height", "elong", "corners"))
for n, a, L, W, h, c in sorted(rows, key=lambda r: -r[2] / max(r[3], 0.1)):
    print("%-12s %9.0f %8.1f %8.1f %7.1f %6.1f %7d" % (n, a, L, W, h, L / max(W, 0.1), c))
