# Leica Cloud Mapper AI plugin (qAniqAI) — notes for Claude Code

This folder is the **qAniqAI** plugin: a chat panel ("Gemini AI Assistant") inside **Leica Cloud Mapper**,
which is CloudCompare built from source and renamed. The user (Aniq, PhD student) types a request in plain
words ("separate ground and trees", "get the building outlines and save them as DXF", "dsm to dtm") and the
plugin runs it on the selected point cloud. Most common requests are recognised locally (no AI call);
anything else goes to the Google Gemini API, which answers with a JSON action that the plugin runs.

Read `HANDOVER.md` (same folder) for what is in progress and what to do next.
The whole-app notes (build, branding, the other plugins, git) are in `CLAUDE.md` at the source root.
History: updates 1-36 (and the rebranding) are in `doc/leica/handover-2026-09-28.md` at the source root.
`docs/HISTORY.md` (the full change log of updates 34-83, written in the earlier chat sessions) was **never copied
to this PC** - it is not in the source tree or in any update zip in Downloads. Most rules in the code were added
for a reason measured on a real scan; when a rule looks odd, look for a comment next to it before changing it.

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
| `src/ccAniqAIDlg.cpp`, `include/ccAniqAIDlg.h` | Everything else: the chat panel, the Gemini call, the local phrase recognisers, all the operations, undo/redo, the writers (DXF/SHP/GeoJSON/CSV/GLB/PDF) |
| `src/ccBuildingOutlines.cpp/.h` | Plain C++ (no CloudCompare types, testable alone): building outlines from a grid (trace, simplify, square, regularize), envelopes, wall fitting (`SnapToWalls`), side views, windows/doors (`Openings`), roof wireframe, **columns (`FindColumns`, new in update 83)** |
| `src/ccTerrainTools.cpp/.h` | Plain C++: DTM helpers (`HeightAt`, `FillGaps`, `FillSmooth`), the PCI-style DSM filter `FilterDsm` |
| `src/ccRasterIO.cpp/.h` | Plain C++: GeoTIFF / BigTIFF / Arc ASCII reader (LZW, Deflate, PackBits, predictors) without GDAL |
| `src/ccSurveyTools.cpp/.h`, `src/ccModelTools.cpp/.h` | Survey helpers (sections, volumes...), 3D model / mesh helpers |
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
  `opGroundVegetation` (end of file), `opSections`, `opOpenRaster`, `opEditDtm`, `opClassify`, `opFilterTrees`,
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

- There is no automated test suite on this PC. The earlier sessions used a Linux harness (headless CloudCompare
  with the plugin, plans of steps, screenshots) - not available here. Test by building and running the app on the
  user's scans, and check the report text and the tree.
- The plain-C++ modules can be tested alone with a small console driver compiled together with the module
  (`cl /O2 /std:c++17 /EHsc /I include <driver>.cpp src\ccBuildingOutlines.cpp`). The earlier sessions had one,
  `docs/dev/coldrv.cpp` for `BuildingOutlines::FindColumns`, but like `docs/HISTORY.md` it was never copied to this
  PC - write a new one when needed. Building `ccBuildingOutlines.cpp` with `/DCOLUMNS_DEBUG` prints every rejected
  column candidate and why.
- Before calling something done, run at least: a drone scan (kch_cbd.1.las or kch_cbd_2.las), the street scan
  (Sample-Layout.bin - it has the boss's 16 reference outlines in it, the "1-ok.segmented.contour" polylines), and a
  small airborne file; compare with the previous result.

## Data and privacy

- The user's scans are their own data: do not upload or share them; pictures made from them are for the user only.
- The "tutorial 6.1" data is for internal use only.
