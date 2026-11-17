"""Words the user should not read by default (operation names, JSON keys, menu paths, "DB Tree", CSF, "cells"...), looked for in
what the panel showed: the CHAT and REPORT blocks of harness output files.

python plain_words.py <harness output.txt> [more files]   (prints each hit; exit code 1 when there is one)

RULES is empty for now (16 Nov 2026, step 1 of the AI plan): the rules come with the steps that change the texts (from step 5),
each a (name, regular expression) pair, case-insensitive. A rules file can be given instead: --rules <file.tsv> with
name<TAB>regex lines, so the shared Leica / PostTerra AI folder can hold them later.
"""
import re
import sys

RULES = []  # (name, regex)


def blocks(text):
    """the texts the user read: what is between CHAT: / REPORT: and END CHAT / END REPORT"""
    out, cur = [], None
    for line in text.splitlines():
        if line in ("CHAT:", "REPORT:"):
            cur = []
        elif line in ("END CHAT", "END REPORT"):
            if cur is not None:
                out.append("\n".join(cur))
            cur = None
        elif cur is not None:
            cur.append(line)
    return out


def main():
    args = sys.argv[1:]
    rules = list(RULES)
    if "--rules" in args:
        i = args.index("--rules")
        for line in open(args[i + 1], encoding="utf-8"):
            if line.strip() and not line.startswith("#"):
                name, rx = line.rstrip("\n").split("\t", 1)
                rules.append((name, rx))
        del args[i:i + 2]
    compiled = [(n, re.compile(r, re.I)) for n, r in rules]
    hits = 0
    for path in args:
        for b in blocks(open(path, encoding="utf-8", errors="replace").read()):
            for name, rx in compiled:
                for m in rx.finditer(b):
                    hits += 1
                    print("%s: %s: ...%s..." % (path, name, b[max(0, m.start() - 30):m.end() + 30].replace("\n", " ")))
    print(hits, "hits,", len(compiled), "rules")
    sys.exit(1 if hits else 0)


if __name__ == "__main__":
    main()
