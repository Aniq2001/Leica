"""Do the phrase matchers agree with the plugin's own examples? Each example is sent reworded ("<example> please") so the
word-for-word match does not answer; the route is compared with the example's JSON. python agree.py <harness dir> [--with-key]"""
import json, os, subprocess, sys
d = os.path.abspath(sys.argv[1]); key = "--with-key" in sys.argv
src = open(r"C:\cc-git\CloudCompare\plugins\core\Standard\qAniqAI\src\ccAniqAIDlg.cpp", encoding="utf-8").read()
block = src[src.index('BUILTIN_TEACHING = R"TEACH(') + 27: src.index(')TEACH"')]
ex = [(l.split(" => ")[0].strip(), json.loads(l.split(" => ", 1)[1])) for l in block.splitlines() if " => " in l]
lst = os.path.join(os.path.dirname(os.path.abspath(__file__)), "agree_list.txt")
open(lst, "w", encoding="utf-8").write("".join(f"{r} please\n" for r, _ in ex))
env = dict(os.environ)
env["PATH"] = r"C:\CloudCompare\CloudCompare;C:\Qt\6.11.2\msvc2022_64\bin;" + env["PATH"]
env["QT_PLUGIN_PATH"] = r"C:\Qt\6.11.2\msvc2022_64\plugins"
scan = os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")
cmd = [os.path.join(d, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(d, "QANIQAI_PLUGIN.dll"), "--io", r"C:\CloudCompare\CloudCompare\plugins",
       "--open", scan, "--routes", lst] + (["--with-key"] if key else [])
out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env).stdout
got = [l[6:].split("\t", 1)[1] for l in out.splitlines() if l.startswith("ROUTE ")]
same = gem = 0
for (req, want), js in zip(ex, got):
    if js == "GEMINI":
        gem += 1
        print(f"  GEMINI     {req}")
        continue
    have = json.loads(js)
    if have.get("operation") != want.get("operation"):
        print(f"  OTHER JOB  {req}: want {want['operation']}, got {have.get('operation')}  {js}")
        continue
    missing = {k: v for k, v in want.items() if have.get(k) != v}
    if missing:
        print(f"  SETTINGS   {req}: missing {json.dumps(missing)}  got {js}")
    else:
        same += 1
print(f"{same} of {len(ex)} the same as the example, {gem} to Gemini")
