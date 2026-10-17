"""make_excel.py <debug20 dir> <out.xlsx> [notes.json]: the 20-scan test as a workbook (Summary, Problems and fixes,
By scan and job, Runs to look at, All runs, About). notes.json: {"scan|job": "what it means"} for "Runs to look at";
fixes20.json next to it: the problems found and what was fixed."""
import json
import os
import sys
from datetime import date

from openpyxl import Workbook
from openpyxl.formatting.rule import FormulaRule
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter

src, dst = sys.argv[1], sys.argv[2]
notes = json.load(open(sys.argv[3], encoding="utf-8")) if len(sys.argv) > 3 else {}
runs = [json.loads(l) for l in open(os.path.join(src, "results.jsonl"), encoding="utf-8")]
scans = {}
for l in open(os.path.join(src, "scans.jsonl"), encoding="utf-8"):
    s = json.loads(l)
    scans[s["scan"]] = s
order = list(dict.fromkeys(r["scan"] for r in runs))  # the order they were run in: small to large
jobs = list(dict.fromkeys(r["job"] for r in sorted(runs, key=lambda r: r["k"])))
runs.sort(key=lambda r: (order.index(r["scan"]), r["k"]))

F = "Arial"
base = Font(name=F, size=10)
bold = Font(name=F, size=10, bold=True)
head = Font(name=F, size=10, bold=True, color="FFFFFF")
title = Font(name=F, size=14, bold=True)
grey = Font(name=F, size=9, italic=True, color="666666")
headfill = PatternFill("solid", fgColor="2B2B2B")
totalfill = PatternFill("solid", fgColor="EDEDED")
thin = Side(style="thin", color="D0D0D0")
box = Border(left=thin, right=thin, top=thin, bottom=thin)
wrap = Alignment(wrap_text=True, vertical="top")
center = Alignment(horizontal="center", vertical="center")
GREEN, ORANGE, RED, BLUE = "C6EFCE", "FFE0B2", "FFC7CE", "DDEBF7"

wb = Workbook()


def header(ws, row, names, widths=None):
    for c, n in enumerate(names, 1):
        cell = ws.cell(row=row, column=c, value=n)
        cell.font, cell.fill, cell.border = head, headfill, box
        cell.alignment = Alignment(horizontal="center", vertical="center", wrap_text=True)
    if widths:
        for c, w in enumerate(widths, 1):
            ws.column_dimensions[get_column_letter(c)].width = w


def status_colours(ws, ref, first_cell):
    for text, colour in (("Done", GREEN), ("Not done", ORANGE), ("Crashed", RED), ("Timed out", RED),
                         ("No answer", RED), ("Answered", BLUE)):
        ws.conditional_formatting.add(ref, FormulaRule(formula=[f'LEFT({first_cell},{len(text)})="{text}"'],
                                                       fill=PatternFill("solid", fgColor=colour)))


# ---- All runs (the data the other sheets count) ----
ar = wb.active
ar.title = "All runs"
cols = ["Key", "Scan", "Job asked", "AI operation", "Result", "What the AI said", "Job time (s)", "Whole run (s)",
        "Undo check", "Errors", "Windows that popped up"]
header(ar, 1, cols, [8, 30, 34, 18, 13, 90, 11, 11, 22, 40, 40])
for i, r in enumerate(runs, 2):
    vals = [None, r["scan"], r["job"], r["operation"], r["status"], r["said"], r["job_secs"], r["total_secs"], r["undo"],
            r["errors"], r["dialogs"]]
    for c, v in enumerate(vals, 1):
        cell = ar.cell(row=i, column=c, value=v)
        cell.font, cell.border = base, box
        if c in (6, 10, 11):
            cell.alignment = wrap
    ar.cell(row=i, column=1, value=f'=B{i}&" | "&C{i}').font = Font(name=F, size=8, color="999999")
    ar.cell(row=i, column=7).number_format = "0.0"
    ar.cell(row=i, column=8).number_format = "0.0"
last = len(runs) + 1
ar.freeze_panes = "C2"
ar.auto_filter.ref = f"A1:K{last}"
ar.column_dimensions["A"].hidden = True
status_colours(ar, f"E2:E{last}", "E2")
ar.conditional_formatting.add(f"I2:I{last}", FormulaRule(formula=['I2<>"OK"'], fill=PatternFill("solid", fgColor=RED)))
R = lambda col: f"'All runs'!${col}$2:${col}${last}"

# ---- Summary ----
sm = wb.create_sheet("Summary", 0)
sm["A1"] = "Leica Cloud Mapper - AI test on 20 scans"
sm["A1"].font = title
sm["A2"] = (f"{date.today():%A %d %B %Y}. Each job was asked in plain words, run for real in the test program, then "
            f"undone. {len(jobs)} jobs x {len(order)} scans.")
sm["A2"].font = grey
cols = ["Scan", "Size (MB)", "Points", "Jobs run", "Done", "Not done", "Crashed", "Timed out", "Other", "Undo problems",
        "Done %"]
header(sm, 4, cols, [34, 10, 14, 9, 8, 10, 9, 10, 8, 11, 9])
for i, name in enumerate(order, 5):
    s = scans.get(name, {})
    sm.cell(row=i, column=1, value=name)
    sm.cell(row=i, column=2, value=s.get("size_mb")).number_format = "#,##0.0"
    sm.cell(row=i, column=3, value=s.get("points")).number_format = "#,##0"
    sm.cell(row=i, column=4, value=f"=COUNTIF({R('B')},$A{i})")
    sm.cell(row=i, column=5, value=f'=COUNTIFS({R("B")},$A{i},{R("E")},"Done")')
    sm.cell(row=i, column=6, value=f'=COUNTIFS({R("B")},$A{i},{R("E")},"Not done")')
    sm.cell(row=i, column=7, value=f'=COUNTIFS({R("B")},$A{i},{R("E")},"Crashed")')
    sm.cell(row=i, column=8, value=f'=COUNTIFS({R("B")},$A{i},{R("E")},"Timed out*")')
    sm.cell(row=i, column=9, value=f"=D{i}-E{i}-F{i}-G{i}-H{i}")
    sm.cell(row=i, column=10, value=f'=COUNTIFS({R("B")},$A{i},{R("I")},"<>OK")')
    sm.cell(row=i, column=11, value=f'=IF(D{i}=0,"",E{i}/D{i})').number_format = "0%"
    for c in range(1, 12):
        sm.cell(row=i, column=c).font, sm.cell(row=i, column=c).border = base, box
t = len(order) + 5
sm.cell(row=t, column=1, value="All scans")
for c in range(2, 11):
    L = get_column_letter(c)
    sm.cell(row=t, column=c, value=f"=SUM({L}5:{L}{t - 1})")
sm.cell(row=t, column=2).number_format = "#,##0.0"
sm.cell(row=t, column=3).number_format = "#,##0"
sm.cell(row=t, column=11, value=f'=IF(D{t}=0,"",E{t}/D{t})').number_format = "0%"
for c in range(1, 12):
    sm.cell(row=t, column=c).font, sm.cell(row=t, column=c).fill, sm.cell(row=t, column=c).border = bold, totalfill, box
for col, colour in (("G", RED), ("H", RED), ("I", RED), ("J", RED)):
    sm.conditional_formatting.add(f"{col}5:{col}{t}", FormulaRule(formula=[f"{col}5>0"], fill=PatternFill("solid", fgColor=colour)))

j0 = t + 3
sm.cell(row=j0 - 1, column=1, value="By job").font = bold
header(sm, j0, ["Job asked", "Scans", "Done", "Not done", "Crashed", "Timed out", "Undo problems", "Done %"])
for i, job in enumerate(jobs, j0 + 1):
    sm.cell(row=i, column=1, value=job)
    sm.cell(row=i, column=2, value=f"=COUNTIF({R('C')},$A{i})")
    sm.cell(row=i, column=3, value=f'=COUNTIFS({R("C")},$A{i},{R("E")},"Done")')
    sm.cell(row=i, column=4, value=f'=COUNTIFS({R("C")},$A{i},{R("E")},"Not done")')
    sm.cell(row=i, column=5, value=f'=COUNTIFS({R("C")},$A{i},{R("E")},"Crashed")')
    sm.cell(row=i, column=6, value=f'=COUNTIFS({R("C")},$A{i},{R("E")},"Timed out*")')
    sm.cell(row=i, column=7, value=f'=COUNTIFS({R("C")},$A{i},{R("I")},"<>OK")')
    sm.cell(row=i, column=8, value=f'=IF(B{i}=0,"",C{i}/B{i})').number_format = "0%"
    for c in range(1, 9):
        sm.cell(row=i, column=c).font, sm.cell(row=i, column=c).border = base, box
jl = j0 + len(jobs)
for col in ("E", "F", "G"):
    sm.conditional_formatting.add(f"{col}{j0 + 1}:{col}{jl}", FormulaRule(formula=[f"{col}{j0 + 1}>0"], fill=PatternFill("solid", fgColor=RED)))
n = jl + 2
for line in ('"Done": the job finished and gave a result.',
             '"Not done": the AI did not run the job and said why (for example a floor plan on a scan taken from the air '
             '- no walls inside). The answers worth reading are on the sheet "Runs to look at".',
             '"Crashed" / "Timed out": the program stopped, or the job took more than 30 minutes.',
             '"Undo problems": after Undo the scan was not exactly as before.',
             'These results are from the AI as it was before this test. The problems found are fixed in the new version '
             '- see the sheet "Problems and fixes".'):
    sm.cell(row=n, column=1, value=line).font = grey
    n += 1
sm.freeze_panes = "B5"

# ---- By scan and job ----
mx = wb.create_sheet("By scan and job", 1)
header(mx, 1, ["Scan"] + jobs, [34] + [14] * len(jobs))
mx.row_dimensions[1].height = 45
for i, name in enumerate(order, 2):
    mx.cell(row=i, column=1, value=name).font = bold
    mx.cell(row=i, column=1).border = box
    for c in range(2, len(jobs) + 2):
        L = get_column_letter(c)
        cell = mx.cell(row=i, column=c, value=f'=IFERROR(INDEX({R("E")},MATCH($A{i}&" | "&{L}$1,{R("A")},0)),"")')
        cell.font, cell.border, cell.alignment = base, box, center
ml = len(order) + 1
status_colours(mx, f"B2:{get_column_letter(len(jobs) + 1)}{ml}", "B2")
mx.freeze_panes = "B2"

# ---- Problems and fixes: what was wrong in Leica, and what was fixed ----
fixes = json.load(open(os.path.join(os.path.dirname(os.path.abspath(sys.argv[3])), "fixes20.json"), encoding="utf-8")) \
    if len(sys.argv) > 3 else []
pf = wb.create_sheet("Problems and fixes", 1)
pf["A1"] = "Problems found in Leica's AI, and what was fixed"
pf["A1"].font = title
pf["A2"] = ("Found by this test. The fixes are in the new version of the AI installed in Leica "
            f"on {date.today():%d %B %Y}; each one was checked again on the scan where it showed up.")
pf["A2"].font = grey
header(pf, 4, ["#", "Problem found in Leica", "Where it showed up", "What you would see", "What was fixed",
               "Checked after the fix", "Status"], [5, 36, 30, 46, 60, 40, 10])
for i, fx in enumerate(fixes, 5):
    vals = [i - 4, fx["problem"], fx["where"], fx["seen"], fx["fix"], fx["checked"], fx["status"]]
    for c, v in enumerate(vals, 1):
        cell = pf.cell(row=i, column=c, value=v)
        cell.font, cell.border, cell.alignment = (bold if c == 2 else base), box, wrap
    pf.cell(row=i, column=7).fill = PatternFill("solid", fgColor=GREEN if fx["status"] == "Fixed" else ORANGE)
    pf.cell(row=i, column=1).alignment = Alignment(horizontal="center", vertical="top")
if not fixes:
    pf.cell(row=5, column=2, value="No problems found.").font = base
pf.freeze_panes = "A5"

# ---- Runs to look at: the runs behind the problems, and the answers worth reading ----
pb = wb.create_sheet("Runs to look at", 3)
header(pb, 1, ["Scan", "Job asked", "Result", "What the AI said", "Undo check", "What it means"], [30, 30, 13, 70, 22, 60])
row = 2
for r in runs:
    key = f"{r['scan']}|{r['job']}"
    worth = r["status"] not in ("Done", "Not done") or r["undo"] != "OK" or r["errors"] or key in notes
    if not worth:
        continue
    for c, v in enumerate([r["scan"], r["job"], r["status"], r["said"], r["undo"], notes.get(key, "")], 1):
        cell = pb.cell(row=row, column=c, value=v)
        cell.font, cell.border, cell.alignment = base, box, wrap
    row += 1
if row == 2:
    pb.cell(row=2, column=1, value="Nothing: no crashes, time-outs or undo problems.").font = base
status_colours(pb, f"C2:C{max(row, 2)}", "C2")
pb.freeze_panes = "A2"

# ---- About ----
ab = wb.create_sheet("About")
ab.column_dimensions["A"].width = 28
ab.column_dimensions["B"].width = 100
info = [("Tested", f"{date.today():%d %B %Y}"),
        ("AI", "The test ran on the AI installed on 16 Oct 2026 (step report, stage 1). The fixes for what it found are in "
               f"the version installed on {date.today():%d %b %Y} - see \"Problems and fixes\"."),
        ("How", "Each job ran in the test program (the same AI as in Leica, without the window), one job per run, "
                "followed by \"undo\". Nothing was sent to Gemini: these jobs are recognised in Leica itself."),
        ("Jobs asked", "; ".join(jobs)),
        ("Scans", f"{len(order)}: 13 public test scans and 7 of your own (kch_cbd, Office_TSS, the sample files)."),
        ("Windows that popped up", "In the test program a window that asks for a file is closed with Cancel, so a job "
                                   "that needs one is reported as Not done.")]
for i, (k, v) in enumerate(info, 1):
    ab.cell(row=i, column=1, value=k).font = bold
    c = ab.cell(row=i, column=2, value=v)
    c.font, c.alignment = base, wrap

for ws in wb.worksheets:
    ws.sheet_view.showGridLines = ws.title in ("All runs",)
wb.calculation.fullCalcOnLoad = True
os.makedirs(os.path.dirname(dst), exist_ok=True)
wb.save(dst)
print("saved", dst, len(runs), "runs", len(order), "scans")
