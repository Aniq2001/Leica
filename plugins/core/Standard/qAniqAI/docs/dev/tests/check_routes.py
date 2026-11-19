"""Runs the harness's --routes on routes.txt and lists the requests that went to the wrong job.
python check_routes.py [--with-key] [harness dir] [scan]
--with-key: routes_key.txt instead, recognised as in the app with a Gemini key (numbers and long requests go to Gemini)

Only the first two tab columns are read, of routes.txt and of the harness's ROUTE lines (more may follow). The expected
column is one or more kinds separated by '|': an operation, GEMINI (no local job), ANSWER or ANSWER:<id> (answered in
words; ANSWER matches any), ASK (asked back), QUEUE:[op,op] (several jobs, in that order) or OFFER (offered, not run).
An operation may carry keys its action must have: building_outlines{all_sides=true,windows=false} (json values; a key
=- must be absent)."""
import json
import os
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
args = sys.argv[1:]
with_key = "--with-key" in args
args = [a for a in args if a != "--with-key"]
hdir = os.path.abspath(args[0]) if len(args) > 0 else os.path.join(here, "h-sweep")
scan = args[1] if len(args) > 1 else os.path.expanduser(r"~\Downloads\LCM test datasets (public)\11_Zurich_city_block.laz")
routes = os.path.join(here, "routes_key.txt" if with_key else "routes.txt")
expected = {}
order = []
for line in open(routes, encoding="utf-8"):
    line = line.rstrip("\n")
    if not line.strip() or line.startswith("#"):
        continue
    cols = line.split("\t")
    req, exp = cols[0], cols[1] if len(cols) > 1 else ""
    expected[req.strip()] = [e.strip() for e in exp.strip().split("|")]
    order.append(req.strip())


def kind_of(result):
    """the kind of a harness answer: an operation, GEMINI, MISSING, ANSWER:<id>, ASK, QUEUE:[ops] or OFFER"""
    r = result.strip()
    if r in ("GEMINI", "MISSING"):
        return r
    if r.startswith("{"):
        try:
            return json.loads(r).get("operation", "?")
        except ValueError:
            return "BAD JSON"
    if r.startswith("["):  # several jobs as a list of actions
        try:
            return "QUEUE:[" + ",".join(a.get("operation", "?") for a in json.loads(r)) + "]"
        except ValueError:
            return "BAD JSON"
    for k in ("ANSWER", "ASK", "QUEUE", "OFFER"):
        if r.upper().startswith(k):
            return r.split()[0]
    return r


def matches(got, exp):
    if exp == got:
        return True
    if exp.upper() == "ANSWER" and got.upper().startswith("ANSWER"):
        return True
    if exp.upper().startswith("QUEUE:") and got.upper().startswith("QUEUE:"):
        norm = lambda q: [x.strip() for x in q[len("QUEUE:"):].strip("[] ").split(",")]
        return norm(exp) == norm(got)
    return False


sys.path.insert(0, here)
from harness_env import harness_command  # (the harness copy's own run.cmd, or a self-contained start: never the installed program)

cmd, env = harness_command(hdir, "check_routes", ["--open", scan, "--routes", routes] + (["--with-key"] if with_key else []))
out = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace", env=env, cwd=hdir).stdout
got = {}
for line in out.splitlines():
    if line.startswith("ROUTE "):
        cols = line[6:].split("\t")
        got[cols[0].strip()] = cols[1].strip() if len(cols) > 1 else "MISSING"

def split_keys(body):
    """'k=v,k2=["a","b"]' -> ['k=v', 'k2=["a","b"]']: a comma inside [], {} or quotes is part of its value (a list value was
    cut at its commas - the release check of 19 Nov 2026)"""
    parts, cur, depth, quoted = [], "", 0, False
    for ch in body:
        if ch == '"':
            quoted = not quoted
        elif not quoted and ch in "[{":
            depth += 1
        elif not quoted and ch in "]}":
            depth -= 1
        if ch == "," and depth == 0 and not quoted:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    parts.append(cur)
    return parts


def keys_match(js, exp):
    """'op{k=v,...}': the action has each key at that json value (=-: not there); else True"""
    if "{" not in exp or not js.startswith("{"):
        return True
    try:
        action = json.loads(js)
    except ValueError:
        return False
    for pair in split_keys(exp[exp.index("{") + 1:exp.rindex("}")]):
        k, _, v = pair.partition("=")
        k, v = k.strip(), v.strip()
        if v == "-":
            if k in action:
                return False
            continue
        try:
            want = json.loads(v)
        except ValueError:
            want = v
        if action.get(k) != want:
            return False
    return True


bad, ok = [], 0
for req in order:
    js = got.get(req, "MISSING")
    op = kind_of(js)
    if any(matches(op, e.split("{")[0]) and keys_match(js, e) for e in expected[req]):
        ok += 1
    else:
        bad.append((req, "|".join(expected[req]), op, js))
print(f"{ok} of {len(order)} went to the right job")
for req, exp, op, js in bad:
    print(f"  WRONG  {req!r}: expected {exp}, got {op}   {js if js.startswith('{') else ''}")
