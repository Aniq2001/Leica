# Test and video tools (Windows, made in update 87)

Python: `py -I` (Python 3.13 with numpy, matplotlib, Pillow, OpenCV 5; no scipy). The harness is `docs/dev/harness`.

| Tool | What it does |
|---|---|
| `run_tests.ps1 -Tag before -ExeDir <folder with QANIQAI_HARNESS.exe + QANIQAI_PLUGIN.dll> -Scans a,b -Ops outlines,split` | Runs the harness on each scan, one action per run (`tests\<op>.json`), report + tree in `results\<tag>\`. Copy a build's two files to a folder first to keep a "before" while building the "after". |
| `compare.ps1 -Names scan1,scan2` | The key report lines of `results\before` and `results\after` side by side. |
| `plot_outlines.py <dir>...` | Top view (points by height, green outlines, white true edges, orange columns) and, where the file has LAS class 6, IoU / precision / recall of the outlines against it and buildings caught. A dir = harness `--tree <dir>\tree.txt --every n --clouds <dir> <cloud name>`. |
| `before_after.py out.jpg <before dir> <after dir> ...` / `contact_sheet.py` | Sheets of those pictures. |
| `check_3dtiles.py <tileset.json or .3tz> [--utm 49N e0 e1 n0 n1] [--las scan.las] [--picture top.png]` | An independent check of a 3D Tiles save (ccTilesIO): every 3D Tiles 1.0 / 3tz rule on bytes and alignment, feature / batch tables, the GLB in each b3dm (accessors, min / max, indices, batch ids, normals, images), each tile's content inside its box and its parents', the 3tz index; where it is (longitude / latitude / ellipsoid height). `--las`: every LAS point turned here (Kruger's series, not GDAL) - the extents must agree. For when Cesium's 3d-tiles-validator (npm) cannot run. |
| `geoid_pack.py us_nga_egm96_15.tif ..\..\..\data\egm96_15.bin` | Made the EGM96 geoid compiled into the plugin (see `data/EGM96_README.txt`). |
| `plot3d.py tree.txt out.png [elev azim]` | 3D picture of the outlines, 3D frames, level outlines and columns in a tree file. |
| `outline_shapes.py tree.txt [name regex]` | Area, length, width, height, elongation of each outline. |
| `inspect_building.py <dir> tree.txt N` | Heights and classes of the points in and round building N (found the Zurich base bug). |
| `video_frames.py video.mp4 out.jpg [s]` | Size, fps, length and a frame every s seconds - **look at it before sending a video**. |
| `subtitle_video.py cfg.json` | Trims, scales (1280), burns subtitles in (Segoe UI on a dark box) and writes an .srt; optional close-ups `"zoom": [[t0, t1, x0, y0, x1, y1]]`. MPEG-4 at 2.5 Mbit/s (~20 MB a minute) through OpenCV's FFmpeg - OpenCV's Media Foundation H.264 here is fixed at fps x w x h bit/s (~190 MB a minute), and H.264 through FFmpeg needs Cisco's openh264 DLL (not installed). No sound. |

## Recording a test video (the user's boss gets them; one test a video, about a minute)

- The Snipping Tool (the user asked for it, not OBS): video mode, New, drag over the app (not the taskbar), then
  start / stop / discard through UI Automation (PowerShell `UIAutomationClient`: window "Snipping Tool Overlay"
  button `StartButton`, `SystemAudioToggleButton`; while recording window "Recording toolbar" buttons `StopButton`,
  `DiscardButton`, `MicrophoneToggleButton`) - the toolbar is hidden from screenshots. Saved in
  `Videos\Screen Recordings`; finished videos go to `Videos\Leica progress videos`.
- Prepare the scan before recording (open it, LAS dialog, global shift, select the cloud). The user wants the full
  Leica screen: open the AI panel only to type, then close it (it is a separate window "AI Assistant": close it
  through UI Automation `WindowPattern.Close()`; its X did not respond to clicks).
- **Minimize the Claude window first** and check the frames afterwards: computer-use screenshots mask other apps, the
  recording does not (a first take had the chat over the app for 35 s).
- Do not use computer-use `open_application` on Leica: it starts a second copy. Bring it forward with Alt +
  `SetForegroundWindow` (user32) instead.

## Added after the column fix (update 87)

| Tool | What it does |
|---|---|
| `coverage.py <dir> tree.txt N out.png [title]` | Which walls of building N the scan saw: along its outline every 0.25 m, points within 0.6 m at the ground floor (1-3 m) and higher up - green both, yellow one, red none - and the share of its roof seen. TSS block: 75 / 23 / 2 %, roof 5 %. The picture that explains to the boss why an outline cannot be complete. |
| `reasons_slide.py out.png cfg.json` | A text slide (title, "Heading: text" lines, footer); `reasons_example.json` is the "why the AI cannot always outline a building completely" slide. |
| `columns_compare.py <dir> before.tree after.tree N out.png` | Top view of building N's columns kept (green) / removed (red) between two runs, over the points 0.5-2.5 m up. |
| `subtitle_video.py` | also `"skip": [[t0, t1]]` (cut a wait) and `"slides": [{"image": png, "seconds": 10}]` (stills at the end). |

## Added in update 88 (vehicles, corners)

| Tool | What it does |
|---|---|
| `score_reference.py tree.txt [out.png] [points dir]` | Sample-Layout: each of the boss's 16 reference outlines ("1-ok.segmented.contour") against the best AI outline - IoU, cover, its corners (turn >= 20 deg, edges >= 0.4 m) hit within 0.5 m; overall IoU / precision / recall. Picture: references white, outlines green, corners hit green / missed red. Update 88: IoU 0.877, 12/16, corners 5/20. |
| `zoom_changes.py <before dir> <after dir> out.png [half m] [views]` | Close-ups wherever two runs' outlines differ (new corners), over the points 2.5 m and up (walls) - how the cut corners and wall steps were checked. |
| `subtitle_video.py` | also `"crop": [left, top, right, bottom]` px cut off every frame: `[46, 42, 46, 10]` takes off the red glow round the screen while computer-use runs (the user asked for it gone). |

Debug prints from the plugin (stderr, harness): `RT_CORNERDBG=1` each cut-corner decision, `RT_STEPDBG=1` each edge's
flat runs for the wall steps (`RT_WALLDBG=<dir>` as before).

## Added in update 89

| Tool | What it does |
|---|---|
| `with_silence.ps1 <in.mp4> <silence.wav> <out.mp4>` | H.264 with a silent AAC sound track through Windows' MediaComposition (no ffmpeg). **Telegram turns a video with no sound track into a GIF** - the user sends these to their boss there. `subtitle_video.py` runs it at the end (`"telegram": false` skips it). |
| `to_h264.ps1 <in.mp4> <out.mp4>` | Re-encodes to H.264 only (MediaTranscoder). |
| `dtm_sheet.py out.png <dsm dump dir> <dtm dump dir>:<label> ...` | DTMs of several runs side by side (shaded relief) and a height profile across the scan with the DSM - how the filter's cut hill top was seen. |
| `zoom_ref.py` | Close-ups of Sample-Layout's reference outlines against the AI's. |

## Daily prompt count (the boss asked for it in the daily report, 16 Oct 2026)

`prompt_count.py [YYYY-MM-DD]` counts the prompts the user typed to Claude Code per day (also those sent while Claude was busy, stored as queued messages; not tool results, image placeholders, slash commands, sub-agents or compaction summaries) from `%USERPROFILE%\.claude\projects\*\*.jsonl`, lists one day's prompts, and writes `Documents\Leica Cloud Mapper\Prompt count.txt`. Double-click shortcut: `Documents\Leica Cloud Mapper\Count my prompts.cmd`. Claude chats on claude.ai / the phone are not in those files. It also counts the prompts typed into Leica's AI panel: the plugin appends each one to `Documents\Leica Cloud Mapper\AI prompts.csv` (date, time, `app` or `test` = the harness, cloud, prompt; `logPrompt` in `onAsk`, since 16 Oct 2026).
