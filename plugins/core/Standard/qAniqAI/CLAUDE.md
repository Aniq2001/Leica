# Leica Cloud Mapper AI plugin (qAniqAI) — notes for Claude Code

This folder is the **qAniqAI** plugin: a chat panel ("AI Assistant") inside **Leica Cloud Mapper**,
which is CloudCompare built from source and renamed. The user (Aniq, PhD student) types a request in plain
words ("separate ground and trees", "get the building outlines and save them as DXF", "dsm to dtm") and the
plugin runs it on the selected point cloud. Most common requests are recognised locally (no AI call);
anything else goes to the AI chosen in Settings - Google Gemini, OpenAI ChatGPT or Anthropic Claude
(`src/ccAiProvider.cpp` builds each request and reads each answer) - which answers with a JSON action that the
plugin runs.

Read `HANDOVER.md` (same folder) for what is in progress and what to do next.
`docs/HISTORY.md` is the full change log of updates 34-87 (long; grep it for a feature name before changing it -
most rules in the code were added for a reason measured on a real scan, and the reason is written there).
The whole-app notes (build, git branch `leica`, branding, the other plugins, the installer) are in `CLAUDE.md` at the
source root; updates 1-36 and the rebranding are in `doc/leica/handover-2026-09-28.md`.

## Paths on this PC

| What | Where |
|---|---|
| CloudCompare source (upstream commit fe5a0187, our work on git branch `leica`) | `C:\cc-git\CloudCompare` |
| This plugin | `C:\cc-git\CloudCompare\plugins\core\Standard\qAniqAI` |
| The DSM to DTM menu plugin (same sources, small dialog) | `C:\cc-git\CloudCompare\plugins\core\Standard\qDsmToDtm` |
| CSF sources compiled into both | `...\Standard\qCSF\src` (CSF.cpp, Cloth.cpp, ...) |
| Build folder (Visual Studio, CMake) | `C:\cc-git\CloudCompare\build` |
| Installed app (what the user runs) | `C:\CloudCompare\CloudCompare\LeicaCloudMapper.exe` (plugins in `...\plugins`) |
| A second installed copy (setup in Program Files) | registry uninstall key `{246546F3-5864-4C15-87E9-CA3B8B872C4A}_is1`, InstallLocation |
| User settings / teaching file / run logs | `Documents\Leica Cloud Mapper\` (`AI teaching.txt`, `AI runs\`) |
| The user's scans | `C:\Users\User\Downloads` (kch_cbd.1.las 22.5 M pts, kch_cbd_2.las 10.9 M, Sample-Layout.bin, ...) |

## Build and run

From a "x64 Native Tools Command Prompt for VS 2022" (or any shell with cmake and MSVC on the path):

```
cd /d C:\cc-git\CloudCompare
cmake build                                   (only when CMakeLists changed or a file was added)
cmake --build build --config Release --target QANIQAI_PLUGIN QDSMTODTM_PLUGIN --parallel
cmake --install build --config Release
C:\CloudCompare\CloudCompare\LeicaCloudMapper.exe
```

- Close LeicaCloudMapper.exe before building (the DLL is locked while it runs).
- If the build seems to use stale objects, delete `build\plugins\core\Standard\qAniqAI\QANIQAI_PLUGIN.dir`
  and `...\QANIQAI_PLUGIN_autogen` (the old install scripts did that every time).
- After installing, copy `C:\CloudCompare\CloudCompare\plugins\QANIQAI_PLUGIN.dll` (and QDSMTODTM_PLUGIN.dll) over the
  Program Files copy too if the user runs that one (needs admin).
- The welcome text at the bottom of the panel shows the build date/time: use it to check the new DLL is loaded.
- `ccAniqAIDlg.cpp` is ~30,000 lines (1.4 MB): one translation unit, a slow compile (minutes). Keep that in mind.
- Poisson reconstruction ("make a 3D model") needs the qPoissonRecon submodule
  (`git submodule update --init plugins/core/Standard/qPoissonRecon/extern/PoissonRecon`) and
  `-DPLUGIN_STANDARD_QPOISSON_RECON=ON`.

## Code map

| File | What is in it |
|---|---|
| `src/qAniqAI.cpp`, `include/qAniqAI.h` | The plugin class: toolbar action (Leica-red AI icon), the dock with the chat panel |
| `src/ccAniqAIDlg.cpp`, `include/ccAniqAIDlg.h` | Everything else: the chat panel, the Gemini call, the local phrase recognisers, all the operations (incl. **split into levels, new in update 84**), undo/redo, the writers (DXF/SHP/GeoJSON/CSV/GLB/PDF) |
| `src/ccBuildingOutlines.cpp/.h` | Plain C++ (no CloudCompare types, testable alone): building outlines from a grid (trace, simplify, square, regularize), envelopes, wall fitting (`SnapToWalls`), side views, windows/doors (`Openings`), roof wireframe, **columns (`FindColumns`, new in update 83)** |
| `src/ccTerrainTools.cpp/.h` | Plain C++: DTM helpers (`HeightAt`, `FillGaps`, `FillSmooth`), the PCI-style DSM filter `FilterDsm` |
| `src/ccRasterIO.cpp/.h` | Plain C++: GeoTIFF / BigTIFF / Arc ASCII reader (LZW, Deflate, PackBits, predictors) without GDAL |
| `src/ccSurveyTools.cpp/.h`, `src/ccModelTools.cpp/.h` | Survey helpers (sections, volumes...), 3D model / mesh helpers |
| `src/ccTilesIO.cpp/.h` | Plain C++ / Qt: OGC 3D Tiles 1.0 written (for Skyline TerraExplorer - it turns them into 3DML - and Cesium): point clouds (pnts, additive octree) and 3D models (b3dm, every tile textured, coarse copies for big ones), a folder with tileset.json or a .3tz; ECEF root transform; the EGM96 geoid (`data/egm96_15.bin`, `data/lcm_geodata.qrc`). The File > Save filter is `TilesFilter` in ccAniqAIDlg.cpp. Checked by `docs/dev/tools/check_3dtiles.py` |
| `src/ccSlpkIO.cpp/.h` | Plain C++ / Qt: Esri scene layer packages (.slpk) written and read - point clouds (I3S 2.0: octree, LEPCC via Esri's `extern/lepcc`, Apache 2.0) and 3D models (I3S 1.8 3D Object / Integrated Mesh, laid out as Esri's sample packages: node pages, geometry buffers, JPEG textures, the 1.6 documents); ECEF boxes, the ZIP64 store and its MD5 hash table, gzip / inflate. The File > Open / Save filter is `SlpkFilter` in ccAniqAIDlg.cpp (models from `gdbModelOf`) |
| `../qDsmToDtm/src/qDsmToDtm.cpp` | Menu entry "DSM to DTM" with a settings dialog; it calls the same `dsm_to_dtm` operation via `runFromMenu` |

Landmarks in `ccAniqAIDlg.cpp` (line numbers drift; search for the names):
- `SYSTEM_PROMPT` (~line 200): what Gemini is told - the list of operations and their JSON keys, with examples.
  `BUILTIN_TEACHING` (~745): request => JSON examples. The user's own `AI teaching.txt` is added after them.
- `local...Action( const QString& prompt )` (about 30 of them, ~1400-3000): the phrase recognisers.
- `onAsk()` (~5800): undo/redo/run words, then the user's teaching examples word for word, then the
  `recognise` lambda: the local recognisers **in order** (the order matters - comments say why), else `sendToGemini`.
- `extractAction` (~6175), `describeAction` (~6394, the "About to ..." line), `handleAction`/`runPending`.
- `runAction( action, error )` (~7411): the dispatch, `if ( op == "..." )` per operation, each calling `opXxx(...)`.
- The operations: `opDsmToDtm`, `opBuildingOutlines` (~14745, the biggest: steps 1-10 marked `// ---- N.`),
  `opGroundVegetation`, `opSplitLevels` (end of file), `opSections`, `opOpenRaster`, `opEditDtm`, `opClassify`, `opFilterTrees`,
  `opRasterize`, `opMakeModel`, `opFloorPlan`, `opFootprintLines`, `opCompareScans`, `opSplitTiles`, `opCommandLine`...
- `showReport( text )`: what the user reads after an operation. Plain English, numbers with units, what is where in
  the tree, and how to ask for the other option ("\"columns\": false leaves them out").

## How a new operation is added (checklist)

1. `bool opXxx( ... )` declared in `ccAniqAIDlg.h`, defined in the .cpp.
2. Dispatch in `runAction` (`op == "xxx" || op == "alias"`), and the "About to ..." text in `describeAction`.
3. Document it in `SYSTEM_PROMPT` (keys, defaults, "Use it for: <phrases>") and add 1-3 lines to `BUILTIN_TEACHING`.
4. A local recogniser `localXxxAction` added to the `recognise` chain at the right place (before matchers that
   would steal its phrases), returning `QJsonObject()` for anything it does not own. Test that the neighbours'
   phrases still go where they went ("colour by height", "classify ...", "make a dtm", "remove the trees").
5. Results go into the DB tree under one group named after the cloud; big helper clouds hidden; set the view only
   when not in batch mode (`m_batchOutputFolder.isEmpty()`).
6. Undo works by itself for things added to the tree through `m_app->addToDB` (see the UndoRecord code) - check it.
7. `info.json` description and the welcome list in `onClear()` if it is something the user should discover.

## Conventions and traps

- **Coordinates:** clouds are stored local (shifted and scaled). Grids and rings in the plugin are in local units;
  `scale` = the cloud's global scale (grid units per metre) - distances in metres are multiplied by `scale`.
  Records written to files are global (`cloud->toGlobal3d`). Never mix the two.
- **Qt macros:** do not name variables `slots`, `emit`, `signals`, `foreach`. `QStringBuilder`: wrap ternaries mixing
  `QString` and `QStringLiteral` concatenations in `QString(...)`.
- `#ifdef RT_FULL` blocks are for the Linux test harness used before (prints timings / debug lines); they are not
  compiled in the real build. Leave them, or delete them - they do nothing on Windows.
- Polylines carry a `dxf_layer` metadata key; the DXF writers use it. Building outline records (`OutlineRecord`) are
  written by `writeOutlinesDxf / Shp / GeoJson / Csv`.
- Metadata keys the plugin reads back: `LCM.dtmCell / OriginX / OriginY / Cols / Rows / Source / Contours`,
  `LCM.rasterCell`, `LCM.epsg`, `LCM.from / scan / map`.
- `StepProgress` shows a progress dialog with the current step text; call `progress.step("...")` between steps.
- The reports and names are written for a surveyor, not a programmer: "Building 3 columns in front (11)",
  "column 2 (0.55 x 0.50 m)". Keep that tone. The user writes short informal messages; reply in plain words.

## Testing

- **Headless harness (update 85):** `docs/dev/harness/` - a console program that loads the plugin DLL as built, gives it
  a stand-in main window (DB tree, selection, console; no 3D view), opens scans with CloudCompare's own readers (BIN, and
  LAS/LAZ/E57 through the installed file plugins) and runs actions or typed requests, printing each report and the DB
  tree. Runs offscreen in a few seconds a scan, without touching the app the user has open. Build once with
  `cmake -DQANIQAI_HARNESS=ON build` (an option in the plugin's CMakeLists, off by default), then
  `cmake --build build --config Release --target QANIQAI_HARNESS` (rebuilds the plugin DLL too). Run through
  `docs\dev\harness\run_harness.cmd` (sets PATH / QT_PLUGIN_PATH), e.g.
  `run_harness.cmd --open "%USERPROFILE%\Downloads\Office_TSS.bin" --prompt "building outlines" --tree out.txt`.
  Options: `--dll <plugin.dll>` (another build, e.g. the installed one for a before/after; not `--plugin`, Qt takes that),
  `--select <name>`, `--run <json | @file>`, `--prompt <text>`, `--tree [file]` (with a file: polyline vertices too),
  `--every n --clouds <dir> <name part>` (dumps clouds as float32 xyz + .cls). Message boxes and file dialogs are
  answered Cancel and printed (so `save_as` asks nothing and saves nothing here).
  Note: every outline run writes an "outline grid <date>.bin" in `Documents\Leica Cloud Mapper\AI runs` (the newest 3 are
  kept), harness runs included.
- **Tools (update 87):** `docs/dev/tools/` - before/after runs of the harness, the key report lines side by side,
  top-view pictures scored against a file's LAS class 6 (IoU, buildings caught), 3D pictures of the outlines, and the
  progress videos for the user's boss (Snipping Tool + subtitles). See its README.md. Public test scans:
  `Downloads\LCM test datasets (public)` (README.txt there has the sources and licences).
- Otherwise test by building and running the app on the user's scans, and check the report text and the tree.
- The plain-C++ modules can be tested alone: `docs/dev/coldrv.cpp` is a small console driver for
  `BuildingOutlines::FindColumns` (reads x, y, height-above-ground float32 triples and polygons from a text file).
  Compile it with `ccBuildingOutlines.cpp` (`cl /O2 /std:c++17 /EHsc /I include docs\dev\coldrv.cpp src\ccBuildingOutlines.cpp`).
  Building `ccBuildingOutlines.cpp` with `/DCOLUMNS_DEBUG` prints every rejected column candidate and why.
- **Before calling something done, run it on every kind of scan the user has** (they test on all of them and are rightly
  upset when something was tried on one file only): a scan made inside and round a building (TSS_Indoor_OutDoor.bin,
  Office_TSS.bin), a drone scan (kch_cbd.1.las or kch_cbd_2.las), the street scan (Sample-Layout.bin - it has the boss's
  16 reference outlines in it, the "1-ok.segmented.contour" polylines), BUILDING_ROOF_3D.bin, and an airborne lidar file
  (Madison / Autzen laz, in `Downloads\LCM test datasets (public)` with Zurich and IGN); compare with the previous
  result (the harness with `--dll` on a copy of the previous build), and look at the result, not only the report.
- Only ~15 GB RAM: run one big scan at a time (TSS_Indoor_OutDoor is 51.7 M points), not next to a full build.

## Data and privacy

- The user's scans are their own data: do not upload or share them; pictures made from them are for the user only.
- The "tutorial 6.1" data is for internal use only.
