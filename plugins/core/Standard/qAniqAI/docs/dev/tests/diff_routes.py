"""Routes of a request list under two builds, side by side where they differ: python diff_routes.py <old dir> <new dir> <list> [scan] [--with-key]
Only the first two tab columns of the harness's ROUTE lines are compared (the request and where it goes); the list's own
columns after a tab (an expected answer) are not read."""
import os, subprocess, sys
old, new, lst = (os.path.abspath(a) for a in sys.argv[1:4])
rest = sys.argv[4:]
key = "--with-key" in rest
rest = [a for a in rest if a != "--with-key"]
scan = rest[0] if rest else os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")


sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from harness_env import harness_command  # (the harness copy's own run.cmd, or a self-contained start: never the installed program)


def routes(d):
    cmd, env = harness_command(d, "diff_routes", ["--open", scan, "--routes", lst] + (["--with-key"] if key else []))
    out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, cwd=d).stdout
    rows = []
    for l in out.splitlines():
        if l.startswith("ROUTE "):
            cols = l[6:].split("\t")
            rows.append((cols[0], cols[1] if len(cols) > 1 else "MISSING"))
    return rows


a, b = routes(old), routes(new)
print(len(a), len(b), "routes")
changed = [(x[0], x[1], y[1]) for x, y in zip(a, b) if x[1] != y[1]]
for req, x, y in changed:
    print(f"* {req}\n    old {x}\n    new {y}")
print(len(changed), "changed")
