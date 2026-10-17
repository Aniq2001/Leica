"""debug20.py <out dir>: runs the AI's everyday jobs on 20 scans in the harness (each job in its own process, then
"undo"), and appends one JSON line per run to <out dir>/results.jsonl (a run already there is not run again)."""
import concurrent.futures as cf
import json
import os
import re
import subprocess
import sys
import threading
import time

out = os.path.abspath(sys.argv[1])
os.makedirs(out, exist_ok=True)
H = os.path.abspath(os.environ.get("LCM_HARNESS_DIR", os.path.join(os.path.dirname(os.path.abspath(__file__)), "h-sweep")))  # the harness and the plugin to test
D = r"C:\Users\User\Downloads"
P = os.path.join(D, "LCM test datasets (public)")
SCANS = [os.path.join(P, n) for n in (
    "16_Mixed_conifer_forest.laz", "13_Single_house_steep_site.laz", "14_France_rural_tile.laz", "17_Forest_megaplot.laz",
    "18_Hilly_terrain.laz", "12_Toronto_downtown.laz", "15_Sample_tile.laz", "11_Zurich_city_block.laz",
    "10_IGN_LidarHD_buildings.laz", "09_IGN_LidarHD_toy_tile.las", "19a_Rock_glacier_2017.laz",
    "08_Madison_1.5km_tile.laz", "07_Autzen_Oregon.laz")] + [os.path.join(D, n) for n in (
    "Sample-filterByTime.bin", "BUILDING_ROOF_3D.bin", "SAMPLE_DATA_DSM_DTM.las", "kch_cbd_1.las", "kch_cbd_2.las",
    "Sample-Layout.bin", "Office_TSS.bin")]
JOBS = ["make a dtm", "classify ground vegetation and buildings", "separate ground and trees", "get the building outlines",
        "clean the noise", "hillshade", "dtm with 1 m contours", "subsample to 50%", "see inside the building",
        "floor plan", "divide the building by floor", "rasterize"]

# (a trial: debug20.py <out> <number of scans> <number of jobs>)
if len(sys.argv) > 3:
    SCANS, JOBS = SCANS[:int(sys.argv[2])], JOBS[:int(sys.argv[3])]

env = dict(os.environ)
env["PATH"] = r"C:\CloudCompare\CloudCompare;C:\Qt\6.11.2\msvc2022_64\bin;" + env["PATH"]
env["QT_PLUGIN_PATH"] = r"C:\Qt\6.11.2\msvc2022_64\plugins"
env["LCM_PROMPT_SOURCE"] = "auto-test"  # counted apart from the prompts typed by hand (daily report)
lock = threading.Lock()
results = os.path.join(out, "results.jsonl")
done = set()
if os.path.exists(results):
    for line in open(results, encoding="utf-8"):
        r = json.loads(line)
        done.add((r["scan"], r["job"]))


def harness(args, timeout):
    cmd = [os.path.join(H, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(H, "QANIQAI_PLUGIN.dll"),
           "--io", r"C:\CloudCompare\CloudCompare\plugins"] + args
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, timeout=timeout)
        text, code = p.stdout + p.stderr, p.returncode
    except subprocess.TimeoutExpired as e:
        text = e.stdout if isinstance(e.stdout, str) else (e.stdout or b"").decode("utf-8", "replace")
        code = "TIMEOUT"
    return text, code, time.time() - t0


def tree_of(text):
    return text.split("TREE:", 1)[1].split("END TREE", 1)[0].strip() if "TREE:" in text else ""


def chats(text):
    return [c.split("END CHAT", 1)[0] for c in text.split("CHAT:")[1:]]


def run(scan, k, job, baseline):
    text, code, secs = harness(["--open", scan, "--route", job, "--prompt", job, "--prompt", "undo", "--tree"], 1800)
    name = os.path.basename(scan)
    open(os.path.join(out, f"{os.path.splitext(name)[0]}__{k:02d}.txt"), "w", encoding="utf-8").write(
        f"REQUEST {job}\nEXIT {code}\n{text}")
    cs = chats(text)
    first = cs[0] if cs else ""
    lines = [l.strip() for l in first.splitlines() if l.strip()]
    route = re.search(r"^ROUTE .*?\t(.*)$", text, re.M)
    op = ""
    if route:
        m = re.search(r'"operation"\s*:\s*"([^"]+)"', route.group(1))
        op = m.group(1) if m else route.group(1)[:60]
    times = re.findall(r"^TIME ([\d.]+) s", text, re.M)
    errors = re.findall(r"^(?:ERROR: |CONSOLE ERROR: |PLUGIN NOT LOADED|LOAD FAILED).*$", text, re.M)
    dialogs = re.findall(r"^(?:MESSAGE BOX|DIALOG \(cancelled\)).*$", text, re.M)
    # what the panel said: the lines after "Action ..." (or the Assistant's answer)
    said = ""
    for i, l in enumerate(lines):
        if l.startswith("Action") or l == "Assistant":
            said = " ".join(lines[i + 1:i + 4])
            break
    if code == "TIMEOUT":
        status = "Timed out (30 min)"
    elif code != 0:
        status = "Crashed"
    elif any(l == "Action failed" for l in lines):
        status = "Not done"
    elif any(l.startswith("Action") for l in lines):
        status = "Done"
    elif "Assistant" in lines:
        status = "Answered / asked"
    else:
        status = "No answer"
    undo_chat = cs[1] if len(cs) > 1 else ""
    undone = "Undone" in undo_chat or "undone" in undo_chat
    tree_back = tree_of(text) == baseline if baseline else None
    if status == "Done":
        undo = "OK" if undone and tree_back else ("Undone, but the tree is not as before" if undone else "NOT undone")
    else:
        undo = "OK" if (tree_back or tree_back is None) else "Tree changed although the job was not done"
    r = dict(scan=name, size_mb=round(os.path.getsize(scan) / 2 ** 20, 1), job=job, k=k, operation=op, status=status,
             said=said[:400], job_secs=float(times[0]) if times else None, total_secs=round(secs, 1),
             undo=undo, errors=" | ".join(errors)[:400], dialogs=" | ".join(dialogs)[:300], exit=str(code))
    with lock:
        with open(results, "a", encoding="utf-8") as f:
            f.write(json.dumps(r) + "\n")
        print(f"{name[:34]:34s} {job[:38]:38s} {status:18s} {r['job_secs']!s:>7}s  undo {undo}", flush=True)


def scan_info(scan):
    text, code, secs = harness(["--open", scan, "--tree"], 1200)
    m = re.search(r"^OPENED .*? in ([\d.]+) s: (\d+) cloud\(s\), selected \"(.*?)\" \((\d+) points\)", text, re.M)
    info = dict(scan=os.path.basename(scan), size_mb=round(os.path.getsize(scan) / 2 ** 20, 1),
                open_secs=float(m.group(1)) if m else None, clouds=int(m.group(2)) if m else None,
                points=int(m.group(4)) if m else None, opened=bool(m), exit=str(code))
    with lock:
        with open(os.path.join(out, "scans.jsonl"), "a", encoding="utf-8") as f:
            f.write(json.dumps(info) + "\n")
    print(f"OPEN {info['scan']}: {info['points']} points, {info['open_secs']} s", flush=True)
    return tree_of(text)


baselines = {}
known = os.path.join(out, "scans.jsonl")
seen = set(json.loads(l)["scan"] for l in open(known, encoding="utf-8")) if os.path.exists(known) else set()
for scan in SCANS:
    big = os.path.getsize(scan) > 300 * 2 ** 20
    if os.path.basename(scan) in seen:
        # (again for the tree to compare with)
        text, _, _ = harness(["--open", scan, "--tree"], 1200)
        baselines[scan] = tree_of(text)
    else:
        baselines[scan] = scan_info(scan)
    todo = [(k, j) for k, j in enumerate(JOBS) if (os.path.basename(scan), j) not in done]
    with cf.ThreadPoolExecutor(1 if big else 2) as ex:
        list(ex.map(lambda kj: run(scan, kj[0], kj[1], baselines[scan]), todo))
print("ALL DONE", flush=True)
