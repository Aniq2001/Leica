"""Runs requests for real in the harness, each in its own process (a crash cannot hide the others), with "undo" after
each, and writes what happened: python sweep.py <scan> <requests file or "examples"> <out dir> [parallel] [harness dir]
The requests file has one request a line (text after a tab is ignored); "examples" takes the plugin's built-in examples."""
import concurrent.futures as cf
import csv
import os
import re
import subprocess
import sys
import time

here = os.path.dirname(os.path.abspath(__file__))
scan, which, outdir = sys.argv[1], sys.argv[2], sys.argv[3]
parallel = int(sys.argv[4]) if len(sys.argv) > 4 else 2
hdir = os.path.abspath(sys.argv[5]) if len(sys.argv) > 5 else os.path.join(here, "h-sweep")
os.makedirs(outdir, exist_ok=True)

if which == "examples":
    src = open(r"C:\cc-git\CloudCompare\plugins\core\Standard\qAniqAI\src\ccAniqAIDlg.cpp", encoding="utf-8").read()
    block = src[src.index('BUILTIN_TEACHING = R"TEACH(') + 27: src.index(')TEACH"')]
    requests = [l.split(" => ")[0].strip() for l in block.splitlines() if " => " in l]
else:
    requests = [l.split("\t")[0].strip() for l in open(which, encoding="utf-8") if l.strip() and not l.startswith("#")]

env = dict(os.environ)
env["PATH"] = r"C:\CloudCompare\CloudCompare;C:\Qt\6.11.2\msvc2022_64\bin;" + env["PATH"]
env["QT_PLUGIN_PATH"] = r"C:\Qt\6.11.2\msvc2022_64\plugins"
env["LCM_PROMPT_SOURCE"] = "auto-test"  # counted apart from the prompts typed by hand (daily report)


def run(k, request):
    cmd = [os.path.join(hdir, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(hdir, "QANIQAI_PLUGIN.dll"),
           "--io", r"C:\CloudCompare\CloudCompare\plugins", "--open", scan, "--route", request, "--prompt", request,
           "--prompt", "undo", "--tree"]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, timeout=1800)
        out, code = p.stdout + p.stderr, p.returncode
    except subprocess.TimeoutExpired as e:
        out, code = (e.stdout or "") if isinstance(e.stdout, str) else "", "TIMEOUT"
    secs = time.time() - t0
    open(os.path.join(outdir, f"{k:03d}.txt"), "w", encoding="utf-8").write(f"REQUEST {request}\nEXIT {code}\n{out}")
    route = re.search(r"^ROUTE .*?\t(.*)$", out, re.M)
    times = re.findall(r"^TIME ([\d.]+) s", out, re.M)
    # the first chat: the request's answer
    chat = out.split("CHAT:", 1)[1].split("END CHAT", 1)[0] if "CHAT:" in out else ""
    first_action = chat.split("Action", 1)[1].strip().splitlines()[0] if "Action" in chat else ""
    errors = re.findall(r"^(?:ERROR: |CONSOLE ERROR: |PLUGIN NOT LOADED|LOAD FAILED).*$", out, re.M)
    boxes = re.findall(r"^(?:MESSAGE BOX|DIALOG \(cancelled\)).*$", out, re.M)
    undo_chat = out.split("PROMPT undo", 1)[1] if "PROMPT undo" in out else ""
    undone = re.search(r"Undone[^\n]*", undo_chat)
    return dict(k=k, request=request, exit=code, secs=round(secs, 1), job_secs=times[0] if times else "",
                route=route.group(1)[:120] if route else "", answer=first_action[:200], errors=" | ".join(errors)[:300],
                boxes=" | ".join(boxes)[:300], undo=(undone.group(0)[:120] if undone else "NOT UNDONE"))


rows = []
with cf.ThreadPoolExecutor(parallel) as ex:
    futs = [ex.submit(run, k, r) for k, r in enumerate(requests)]
    for f in cf.as_completed(futs):
        r = f.result()
        rows.append(r)
        print(f"{r['k']:3d} {r['exit']!s:>7} {r['secs']:6.1f}s  {r['request'][:50]:50s} {r['answer'][:70]}", flush=True)
rows.sort(key=lambda r: r["k"])
with open(os.path.join(outdir, "summary.csv"), "w", newline="", encoding="utf-8-sig") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)
print("done", len(rows))
