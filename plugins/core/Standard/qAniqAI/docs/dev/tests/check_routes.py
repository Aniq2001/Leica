"""Runs the harness's --routes on routes.txt and lists the requests that went to the wrong job.
python check_routes.py [harness dir] [scan]"""
import json
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
hdir = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(here, "h-sweep")
scan = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")
routes = os.path.join(here, "routes.txt")
expected = {}
order = []
for line in open(routes, encoding="utf-8"):
    line = line.rstrip("\n")
    if not line.strip() or line.startswith("#"):
        continue
    req, exp = line.split("\t")
    expected[req.strip()] = exp.strip().split("|")
    order.append(req.strip())

env = dict(os.environ)
env["PATH"] = r"C:\CloudCompare\CloudCompare;C:\Qt\6.11.2\msvc2022_64\bin;" + env["PATH"]
env["QT_PLUGIN_PATH"] = r"C:\Qt\6.11.2\msvc2022_64\plugins"
cmd = [os.path.join(hdir, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(hdir, "QANIQAI_PLUGIN.dll"),
       "--io", r"C:\CloudCompare\CloudCompare\plugins", "--open", scan, "--routes", routes]
out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env).stdout
got = {}
for line in out.splitlines():
    if line.startswith("ROUTE "):
        req, _, js = line[6:].partition("\t")
        got[req.strip()] = js.strip()

bad, ok = [], 0
for req in order:
    js = got.get(req, "MISSING")
    op = "GEMINI" if js == "GEMINI" else ("MISSING" if js == "MISSING" else json.loads(js).get("operation", "?"))
    if op in expected[req]:
        ok += 1
    else:
        bad.append((req, "|".join(expected[req]), op, js))
print(f"{ok} of {len(order)} went to the right job")
for req, exp, op, js in bad:
    print(f"  WRONG  {req!r}: expected {exp}, got {op}   {js if op not in ('GEMINI', 'MISSING') else ''}")
