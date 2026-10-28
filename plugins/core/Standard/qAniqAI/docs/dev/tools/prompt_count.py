"""How many prompts the user typed each day - to Claude Code, and into Leica Cloud Mapper's AI panel - for the boss's daily report.

py -I prompt_count.py              the count per day (all days), and today's prompts listed
py -I prompt_count.py 2026-10-15   that day's prompts listed
Also writes the table to Documents\\Leica Cloud Mapper\\Prompt count.txt.

Read from Claude Code's session files (%USERPROFILE%\\.claude\\projects\\*\\*.jsonl), on this computer only: the
messages the user typed (also those sent while Claude was busy, which are stored as "queued" messages). Not counted:
tool results, image placeholders, "[Request interrupted]", slash commands such as /model, sub-agent prompts, the
summaries written when a long session is compacted. Claude chats on claude.ai or the phone are not in these files.
Days are the computer's local days.
"""
import datetime as dt
import glob
import json
import os
import re
import sys

home = os.path.expanduser("~")
files = glob.glob(os.path.join(home, ".claude", "projects", "*", "*.jsonl"))


def local_day(stamp):
    t = dt.datetime.fromisoformat(stamp.replace("Z", "+00:00")).astimezone()
    return t.date().isoformat(), t.strftime("%H:%M")


def typed_text(o):
    """The text the user typed in this line of a session file, or None."""
    if o.get("isSidechain") or o.get("isMeta") or o.get("isCompactSummary"):
        return None
    if o.get("type") == "user":
        c = o.get("message", {}).get("content")
        if isinstance(c, str):
            text = c
        elif isinstance(c, list):
            parts = [x.get("text", "") for x in c if x.get("type") == "text"]
            if not parts or any(x.get("type") == "tool_result" for x in c):
                return None
            text = "\n".join(parts)
        else:
            return None
    elif o.get("type") == "attachment":
        a = o.get("attachment") or {}
        if a.get("type") != "queued_command" or (a.get("origin") or {}).get("kind") != "human":
            return None
        text = a.get("prompt") or ""
        if isinstance(text, list):  # a message with a picture: its text parts
            text = "\n".join(x.get("text", "") for x in text if isinstance(x, dict) and x.get("type") == "text")
    else:
        return None
    text = text.strip()
    # (not typed: notes the app adds when a background task or watch reports back)
    if not text or text.startswith(("[Request interrupted", "<local-command", "<command-name>", "<system-reminder>",
                                     "<task-notification>", "[Image: source:", "This session is being continued")):
        return None
    return text


prompts = {}  # (day, minute, text) -> prompt; the same message stored twice counts once
for path in files:
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            try:
                o = json.loads(line)
            except ValueError:
                continue
            text = typed_text(o)
            if text is None or not o.get("timestamp"):
                continue
            day, hm = local_day(o["timestamp"])
            prompts[(day, hm, text)] = (day, hm, text)

per_day = {}
for day, hm, text in prompts.values():
    per_day.setdefault(day, []).append((hm, text))

# the prompts typed into Leica Cloud Mapper's AI panel (the plugin logs each one since 16 Oct 2026): "app" typed in the
# application, "test" sent through the test harness one by one, "auto-test" a scripted run of hundreds of requests
leica = {}
leica_log = os.path.join(home, "Documents", "Leica Cloud Mapper", "AI prompts.csv")
if os.path.exists(leica_log):
    import csv
    with open(leica_log, encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            day, where = row.get("Date", ""), row.get("Where", "app")
            # (rows logged before 17 Oct 2026 could be split by a prompt typed over several lines: the rest of the prompt
            # came out as a row of its own with no date - "ines\"" - and stopped the count)
            if re.fullmatch(r"\d{4}-\d\d-\d\d", day or ""):
                leica.setdefault(day, {"app": 0, "button": 0, "test": 0, "auto-test": 0})
                leica[day][where if where in ("app", "button", "test", "auto-test") else "app"] += 1

lines = ["Prompts per day", ""]
for day in sorted(set(per_day) | set(leica)):
    d = dt.date.fromisoformat(day)
    claude = len(per_day.get(day, []))
    l = leica.get(day)
    ai = (f"  |  Leica AI: {l['app']} typed in the app" + (f" + {l['button']} button clicks" if l.get("button") else "") + (f" + {l['test']} test" if l["test"] else "")
          + (f" + {l['auto-test']} in automatic test runs" if l["auto-test"] else "")) if l else ""
    lines.append(f"{d.strftime('%a %d %b %Y')}: Claude {claude}{ai}")
lines.append("")
lines.append(f"Total to Claude: {sum(len(v) for v in per_day.values())} prompts on {len(per_day)} days")
if leica:
    lines.append(f"Total to Leica AI: {sum(v['app'] for v in leica.values())} in the app, {sum(v['test'] for v in leica.values())} test, "
                 f"{sum(v['auto-test'] for v in leica.values())} in automatic test runs "
                 f"(logged since 16 Oct 2026 in {leica_log})")
table = "\n".join(lines)

want = sys.argv[1] if len(sys.argv) > 1 else dt.date.today().isoformat()
detail = [f"", f"Prompts on {want}:"]
for hm, text in sorted(per_day.get(want, [])):
    one = " ".join(text.split())
    detail.append(f"  {hm}  {one[:110]}{'...' if len(one) > 110 else ''}")
if want not in per_day:
    detail.append("  (none)")

out = os.path.join(home, "Documents", "Leica Cloud Mapper", "Prompt count.txt")
try:
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write(table + "\n" + "\n".join(detail) + "\n")
except OSError:
    out = None
sys.stdout.buffer.write((table + "\n" + "\n".join(detail) + "\n" + (f"\nSaved: {out}\n" if out else "")).encode("utf-8"))
