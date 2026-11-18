"""Do the phrase matchers agree with the plugin's own examples? Each example is sent reworded ("<example> please") so the
word-for-word match does not answer; the route is compared with the example's JSON. python agree.py <harness dir> [--with-key]"""
import json, os, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
from harness_env import harness_command  # (the harness copy's own run.cmd, or a self-contained start: never the installed program)
d = os.path.abspath(sys.argv[1]); key = "--with-key" in sys.argv
src = open(os.path.join(here, "..", "..", "..", "src", "ccAniqAIDlg.cpp"), encoding="utf-8").read()  # (this source tree's)
block = src[src.index('BUILTIN_TEACHING = R"TEACH(') + 27: src.index(')TEACH"')]
ex = [(l.split(" => ")[0].strip(), json.loads(l.split(" => ", 1)[1])) for l in block.splitlines() if " => " in l]
lst = os.path.join(os.path.dirname(os.path.abspath(__file__)), "agree_list.txt")
open(lst, "w", encoding="utf-8").write("".join(f"{r} please\n" for r, _ in ex))
scan = os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")
cmd, env = harness_command(d, "agree", ["--open", scan, "--routes", lst] + (["--with-key"] if key else []))
out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, cwd=d).stdout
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
