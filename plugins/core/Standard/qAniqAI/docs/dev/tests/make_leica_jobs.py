"""data/leica_jobs.tsv: Leica's operations and the keys each one reads, for the shared AI folder's check (ccSharedAI.cpp checks
the leica_* columns of the folder's Jobs.csv against it).

python -I make_leica_jobs.py <jobs_keys.csv> [out.tsv]
  jobs_keys.csv: the verified table of keys per operation ("Documents\\Leica Cloud Mapper\\AI teaching check\\jobs_keys.csv",
  made from ccAniqAIDlg.cpp at cd71194a, 16 Nov 2026): operation, aliases, setting, type, ..., edition, ...
Only the names, the types and the edition go into the table - nothing of its code references or notes.
One line an operation:  operation <TAB> aliases (comma) <TAB> edition (both | developer) <TAB> key:type,key:type,...
type: bool, number, text, list or any; a list of objects with its items' keys after it: parts:list[type|size|pos|...].
"""
import csv
import os
import sys
from collections import OrderedDict


def kind(t):
    t = (t or "").strip().lower()
    if t.startswith("bool") and "or" not in t:
        return "bool"
    if t in ("number", "integer"):
        return "number"
    if t == "text":
        return "text"
    if t.startswith("list") and "or" not in t:
        return "list"
    return "any"


def main():
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "data", "leica_jobs.tsv")
    ops = OrderedDict()
    for r in csv.DictReader(open(src, encoding="utf-8-sig")):
        op = r["operation"].strip()
        if not op:
            continue
        o = ops.setdefault(op, {"aliases": set(), "edition": set(), "keys": OrderedDict()})
        for a in (r.get("aliases") or "").replace(",", " ").split():
            o["aliases"].add(a.strip())
        o["edition"].add((r.get("edition") or "both").strip() or "both")
        key = (r.get("setting") or "").strip()
        if not key:
            continue
        item = key.split("[].", 1)[1].split(".")[0] if "[]." in key else ""  # parts[].height -> parts, item key height
        key = key.split("[")[0].split(".")[0]
        if key and key not in o["keys"]:
            o["keys"][key] = kind(r.get("type"))
        if item:
            o.setdefault("items", OrderedDict()).setdefault(key, [])
            if item not in o["items"][key]:
                o["items"][key].append(item)
    # Undo and Redo: operations of the panel that read no keys (the table lists the jobs' keys), for the shared undo / redo jobs
    # (the VERSION 5 trial's rows 320-321, T30 and T124; 19 Nov 2026)
    for op in ("undo", "redo"):
        ops.setdefault(op, {"aliases": set(), "edition": {"both"}, "keys": OrderedDict()})
    # command_line's "reference": what the selected cloud is compared with, taken second (the shared cloud_attribute's
    # reference; a model measured with -C2M_DIST), 19 Nov 2026
    if "command_line" in ops:
        ops["command_line"]["keys"].setdefault("reference", "text")
    # building_2d_drawings (2.17, 21 Nov 2026: the shared job of the same name; newer than the verified table of keys)
    if "building_2d_drawings" not in ops:
        ops["building_2d_drawings"] = {"aliases": {"2d_drawings", "building_drawings", "elevation_drawings"}, "edition": {"both"},
                                       "keys": OrderedDict((k, t) for k, t in (
                                           ("building", "any"), ("columns", "bool"), ("detail", "text"), ("folder", "text"),
                                           ("new_outline", "bool"), ("openings", "bool"), ("overwrite", "bool"), ("pillars", "bool"),
                                           ("products", "text"), ("save_as", "any"), ("which", "text"), ("windows", "bool")))}
    lines = ["# Leica's operations and the keys each one reads (made by docs/dev/tests/make_leica_jobs.py from the verified table of keys,",
             "# 16 Nov 2026, commit cd71194a): operation <TAB> aliases <TAB> edition <TAB> key:type,..."]
    for op, o in ops.items():
        edition = "developer" if o["edition"] == {"developer"} else "both"
        items = o.get("items", {})
        lines.append("\t".join([op, ",".join(sorted(o["aliases"])), edition,
                                ",".join("%s:%s%s" % (k, t, "[" + "|".join(items[k]) + "]" if k in items else "") for k, t in o["keys"].items())]))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(len(ops), "operations ->", os.path.abspath(out))


if __name__ == "__main__":
    main()
