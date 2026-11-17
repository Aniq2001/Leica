"""Routes of a request list under two builds, side by side where they differ: python diff_routes.py <old dir> <new dir> <list> [scan] [--with-key]
Only the first two tab columns of the harness's ROUTE lines are compared (the request and where it goes); the list's own
columns after a tab (an expected answer) are not read."""
import os, subprocess, sys
old, new, lst = (os.path.abspath(a) for a in sys.argv[1:4])
rest = sys.argv[4:]
key = "--with-key" in rest
rest = [a for a in rest if a != "--with-key"]
scan = rest[0] if rest else os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")


def routes(d):
    env = dict(os.environ)
    env["PATH"] = r"C:\Qt\6.11.2\msvc2022_64\bin;" + d + r";C:\CloudCompare\CloudCompare;" + env["PATH"]
    env["QT_PLUGIN_PATH"] = r"C:\Qt\6.11.2\msvc2022_64\plugins"
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["QT_QPA_FONTDIR"] = r"C:\Windows\Fonts"
    env.setdefault("LCM_HARNESS_REQUEST_FILE", os.path.join(os.environ.get("TEMP", "."), "LCM diff_routes requests", "request.*.json"))
    # (without Qt's platform plugins the harness put a message box on the screen of whoever is at the PC: refused here)
    if not os.path.isfile(os.path.join(env["QT_PLUGIN_PATH"], "platforms", "qoffscreen.dll")):
        sys.exit("refused: Qt's platform plugins are not in " + env["QT_PLUGIN_PATH"])
    os.makedirs(os.path.dirname(env["LCM_HARNESS_REQUEST_FILE"]), exist_ok=True)
    cmd = [os.path.join(d, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(d, "QANIQAI_PLUGIN.dll"), "--io", r"C:\CloudCompare\CloudCompare\plugins",
           "--open", scan, "--routes", lst] + (["--with-key"] if key else [])
    out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env).stdout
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
