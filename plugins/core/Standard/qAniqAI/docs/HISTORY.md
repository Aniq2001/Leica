# Leica Cloud Mapper — handover

Paste this into a new chat to carry the context over.

---

## What exists

Two applications built from source on Windows, both rebranded.

**Leica Cloud Mapper** (formerly PostTerra CloudMapper 2027) — built from CloudCompare 2.14 source.
Uses the Leica Geosystems name and logo; Leica Geosystems has given the company permission.
**ANIQBLENDER** — built from Blender 5.2 source.

---

## Paths that matter

| What | Where |
|---|---|
| CloudCompare source | `C:\cc-git\CloudCompare` |
| App (run this one) | `C:\CloudCompare\CloudCompare\LeicaCloudMapper.exe` |
| App icon (Leica logo) | `C:\cc-git\CloudCompare\qCC\images\icon\cc_icon.ico` + `cc_icon_16/32/64/256.png` |
| Splash / About banner | `C:\cc-git\CloudCompare\qCC\images\imLogoV2Qt.png` |
| Theme | `C:\cc-git\CloudCompare\qCC\leica\` (`leica_dark.qss`, `check.png`, `partial.png`) |
| App icons | `C:\cc-git\CloudCompare\qCC\images\` |
| Plugin icons | `C:\cc-git\CloudCompare\plugins\core\<GL or Standard>\<plugin>\images\` |
| Installed plugins | `C:\CloudCompare\CloudCompare\plugins\*.dll` |
| Blender source | `C:\blender-git\blender` |
| Blender app | `C:\blender-git\build_windows_Full_x64_vc17_Release\bin\Release\blender.exe` |
| Blender add-on | `%AppData%\Blender Foundation\Blender\5.2\extensions\user_default\aniq_3d` |
| Qt | `C:\Qt\6.11.2\msvc2022_64` |
| vcpkg | `C:\vcpkg` (laszip3, eigen3 installed) |
| Installer script | Inno Setup `.iss`, output to `C:\installer-output` |

---

## Build commands

**CloudCompare** — needs the x64 Native Tools Command Prompt for VS 2022:

```
cd C:\cc-git\CloudCompare
cmake --build build --config Release --parallel
cmake --install build --config Release
```

Close the app first or the install fails with "Permission denied".
The exe inside `build\qCC\Release\` does not run ("no Qt platform plugin") — always use the installed one.

**Blender:**

```
cmd /k "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
cd C:\blender-git\blender
make full
```

**Full CloudCompare reconfigure** (only needed when adding or removing a plugin).
The 11 plugins removed for Task 2 are set to OFF here — do not turn them back on:

```
cmake -B build -S . -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="C:/Qt/6.11.2/msvc2022_64" -DCMAKE_INSTALL_PREFIX="C:/CloudCompare" -DOPTION_MP_BUILD=ON -DLASZIP_LIBRARY="C:/vcpkg/installed/x64-windows/lib/laszip3.lib" -DLASZIP_INCLUDE_DIR="C:/vcpkg/installed/x64-windows/include" -DLASZIP_DLL="C:/vcpkg/installed/x64-windows/bin/laszip3.dll" -DEIGEN_ROOT_DIR="C:/vcpkg/installed/x64-windows/include/eigen3" -DPLUGIN_STANDARD_3DMASC=OFF -DPLUGIN_IO_QPHOTOSCAN=OFF -DPLUGIN_GL_QEDL=ON -DPLUGIN_GL_QSSAO=ON -DPLUGIN_IO_QLAS=ON -DPLUGIN_IO_QADDITIONAL=ON -DPLUGIN_IO_QCSV_MATRIX=ON -DPLUGIN_STANDARD_QANIQAI=ON -DPLUGIN_STANDARD_QDSMTODTM=ON -DPLUGIN_STANDARD_QBATCH=ON -DPLUGIN_STANDARD_QDTM=OFF -DPLUGIN_STANDARD_QLAYOUT=ON -DPLUGIN_STANDARD_QANIMATION=OFF -DPLUGIN_STANDARD_QBROOM=OFF -DPLUGIN_STANDARD_QCANUPO=ON -DPLUGIN_STANDARD_QCLOUDLAYERS=ON -DPLUGIN_STANDARD_QCOMPASS=OFF -DPLUGIN_STANDARD_QCSF=ON -DPLUGIN_STANDARD_QFACETS=OFF -DPLUGIN_STANDARD_QHOUGH_NORMALS=OFF -DPLUGIN_STANDARD_QHPR=OFF -DPLUGIN_STANDARD_QM3C2=OFF -DPLUGIN_STANDARD_QMPLANE=ON -DPLUGIN_STANDARD_QPCV=OFF -DPLUGIN_STANDARD_QPOISSON_RECON=OFF -DPLUGIN_STANDARD_QRANSAC_SD=OFF -DPLUGIN_STANDARD_QSRA=OFF -DPLUGIN_STANDARD_QTREEISO=ON -DPLUGIN_STANDARD_QVOXFALL=ON -DPLUGIN_STANDARD_QCOLORIMETRIC_SEGMENTER=ON
```

Check a plugin's setting with:
`findstr /c:"PLUGIN_STANDARD_QM3C2:BOOL" build\CMakeCache.txt`

---

## Task 2 — Leica Cloud Mapper (done, Sept 2026)

**Name and exe.** Window title, app name, About box and console say "Leica Cloud Mapper".
The exe is `LeicaCloudMapper.exe` (set by `project( LeicaCloudMapper ... )` in `qCC\CMakeLists.txt`).
Settings are stored under the new app name, so they started fresh after the rename.

**About box.** Heading "Leica Geosystems", icon only, description lines removed.
The banner keeps "Based on CloudCompare · GNU GPL" — that credit must stay.

**Theme.** "Leica Dark": Fusion style + dark graphite palette + Leica red accents, the default style.
Code in `libs\CCAppCommon\src\ccApplicationBase.cpp` (`setAppStyle`), listed in
View → Display settings → Application style. Toolbar icons 24 px (`qproperty-iconSize` in the .qss).
A `leica_dark.qss` placed next to the exe overrides the built-in one (for tweaking without a rebuild) —
delete it afterwards.

**Icons.** 188 original line icons (light grey + Leica red), same file names as the originals:
65 main window, 64 DB tree / dialogs, 59 plugins. Made for the dark theme.
`git checkout -- qCC/images` restores the CloudCompare originals.
CSF Filter got an icon for the first time (`info.json` + `qCSF.qrc`).

**Menus** (match the "Remain" part of the task sheet): File, Edit, Tools, View, 3D Views, Help.
- Display renamed to View (`mainWindow.ui`).
- Extensions menu: removed for Task 2, then put back on the boss's request (24 Sept 2026,
  `extensions_menu_back.ps1`): it sits between View and 3D Views, titled "Extensions"
  (`ccPluginUIManager.cpp`), lists the installed plugins, and qAniqAI adds a "DSM to DTM"
  entry that opens a settings window and runs the assistant's DSM-to-DTM routine (no API key).
- Help shows only "About ..." and "Enable Qt warnings in Console".
- Kept on purpose (newer than the sheet's screenshots): Edit → Cloud and Circle submenus;
  View → Toggle clipping planes, Current 3D view Information, Restore window geometry on startup, Reset all VBOs.

**Plugins.**
Removed (OFF): Animation, CEA Virtual Broom, Compass, Facets, Hough Normals, Hidden Point Removal,
M3C2, PCV/ShadeVis, PoissonRecon, RANSAC Shape Detection, Surface of Revolution.
("DSM to DTM" from the sheet does not exist in this build.)
Kept: qAniqAI, qBatch, qDTM, qLayout, CSF, CANUPO, Cloud Layers, Colorimetric Segmenter,
MPlane, TreeIso, VoxFall, plus EDL and SSAO (View → Shaders & Filters).

**Scripts used** (PowerShell, run from Command Prompt with `powershell -ExecutionPolicy Bypass -File ...`):
`rename_to_leica.ps1`, `about_leica.ps1`, `leica_theme.ps1`, `plugin_icons_setup.ps1`, `menus_remain.ps1`
(`extensions_to_tools.ps1` was superseded by `menus_remain.ps1`). All are safe to run twice.

---

## Plugins written from scratch

All in `C:\cc-git\CloudCompare\plugins\core\Standard\`, each with the layout
`CMakeLists.txt`, `info.json`, `<name>.qrc`, `include/`, `src/`, `images/`,
and a line in `plugins\core\Standard\CMakeLists.txt`.

**qAniqAI** — "Gemini AI Assistant". Since update 12 it is a chat panel that stays open beside the
3D view (You / Action / Assistant blocks, Clear, Settings, "Include the current selection" box,
Send with Ctrl+Enter). Actions run straight away (Settings can switch that off), then Gemini sums
up the result. "Get the building outline" gives PostTerra-style footprints: an outline around
everything above the ground on a 1 m grid, "footprint N" in "Footprints [step 1]", white, over the
cloud in top view; "buildings only" gives the tidy squared building outlines. Update 13: footprint lines are straight by
default (grid steps straightened, square shapes squared, walls as straight bars); "smooth" rounds
trees but keeps buildings square; "grid" gives the raw cell steps. Your build uses Qt's
QStringBuilder, so string sums assigned to QJsonValue need a QString(...) around them. Updates 14-19: thicker lines and colours, join_gaps (2 m
footprints / 0.5 m buildings), smoothing in metres (Taubin, shrink-free), right_angles (every
building squared to 90 degrees: raw -> Douglas-Peucker -> squared, robust rectangle fallback),
shapes that cannot be squared or are rounder than a square go to a hidden "Not square (probably
trees)" group, and fill_insides (buildings scanned only from outside: an area closed in by walls with
no points inside is filled as the building). Engine tests live in the container under ai/test
(outline_test, ragged_test, hollow_test, stages_test). Calls the Gemini API (`generativelanguage.googleapis.com`,
`x-goog-api-key` header, model `gemini-3.6-flash`; the key is typed into the window, never
hard-coded). Answers questions in prose, or replies with a JSON action and a Run button.
Remembers the last few exchanges, so "run it" / "do it for me" runs what it just proposed.
Operations: `build` (many parts at once), `create_sphere`, `create_box`, `create_cylinder`,
`sample_points`, `subsample`, `color_by_height`, `move_to_origin`, `compute_octree`,
`dsm_to_dtm` (CSF + gridding like Rasterize, contours, height above ground, LAS/ASC),
`volume` (cut and fill), `slice`, `save` (any format the app can write),
`building_outlines` (update 10: LAS class 6, or roofs above the ground from class 2 / CSF
with trees left out; one polyline per building with area and height; saves DXF, SHP, GeoJSON,
CSV), `display` (update 10: background colour or gradient, point size, standard views, zoom,
projection, RGB / scalar field), `filter_by_value` (update 11: e.g. keep LAS class 6),
`ground_filter` (update 11: CSF into ground / off-ground), `command_line` (update 11: runs a
CloudCompare command-line sequence by starting LeicaCloudMapper.exe itself with `-SILENT` on a BIN
copy of the selection in `Documents\Leica Cloud Mapper\AI runs\<date>_<name>\`, then loads the
results back; `-O`, `-LOG_FILE`, `-COMMAND_FILE`, `-FILE` and file paths are refused, and every
`-KEYWORD` is checked against the real command list first).
Saving, background colours and simple building-outline requests are recognised locally,
without calling Gemini. The CSF sources are compiled into the plugin from `..\qCSF`.
The outline engine is plain C++ in `src\ccBuildingOutlines.cpp` (tested separately).

**Update 23 (building outlines on ground / mobile scans).** Tuned on the boss's
`Sample-Layout.bin` (18.5 M points, a street-level scan: walls, no roofs, nothing scanned
inside the buildings; the file also holds his 16 green reference outlines). What changed:
- "get the building outline(s)" now runs mode `buildings` (footprints stay for the word
  footprints alone). Footprints on a dense ground scan join everything into one blob.
- Walls-only buildings: `Extract` gets a **ground-seen** mask (cells with a point within
  0.5 m of the DTM, or class 2), not "any point". An area with no ground seen, walled in on
  75 %+ of its border, compact (cells / perimeter² ≥ 0.02), not the unseen gap between two
  buildings (60 %+ of its walls backed by another such area within 4 m) is filled as the
  inside of a building. Leaks up to ~1 m wide are cut by an erosion first. Then the walls
  within 3 m of a filled inside are closed by 2 m (gateways, shop fronts), holes narrower
  than 3 m are filled (arcades), and filled cells never split a building by height.
- Squaring is now `regularize()`: the building's cells on a 1 m grid turned to its main
  direction, 1-cell and 2-cell bumps removed (unless ≥ 30 m², a wing), traced, DP 1.1 m,
  edges snapped to 0/90° within 20° and to 45° within 12° (chamfers kept). A building =
  85 %+ of the outline on those directions and ≤ 40 corners. Trees: outline compactness
  < 1.15 or convex-hull compactness < 1.08.
- Every building carries two lines: the green squared outline ("Building N") and the white
  true edge as scanned underneath ("Building N true edge"); footprints get "footprint N
  squared" in green. `colour`, `edge_colour`, `both_lines`. DXF layers BUILDINGS +
  TRUE_EDGES (or FOOTPRINTS + FOOTPRINTS_SQUARED).
- Known limits on that sample: one building whose back wall was never scanned comes out
  with a notch; a covered strip beside the long block is included; the messy right side of
  the site (low sheds, trees) gives shapes that land in "Not square (probably trees)".
- Update 27: `fillDtmNearest` puts ground under every roof (the DTM fill otherwise leaves
  areas that touch the edge of the data empty, so a cloud cut down to one building lost its
  roof); a cloud with under 5% CSF ground, or named remaining/segmented/off-ground, is
  "groundless": everything 0.5 m above that ground counts, and no envelope is drawn.
- Update 28: `BuildingOutlines::Envelope` - each building's outline drawn like CloudCompare's
  contour tool draws a segmented building (the boss's "segmented contour"): convex envelope of
  the cells at least half the building's height above ground (plus the building's own cells),
  cut back along the four main wall directions to the outermost line occupied along 35% of the
  side (overhangs, canopies), rejected when what it adds is open ground (more than 5% of it
  seen ground). Filled insides take the median height of their walls (was NaN, which joined
  neighbours). Buildings nested inside another's envelope are dropped. On Sample-Layout vs the
  boss's 16 reference lines: IoU 0.97 (77, 97), 0.96 (102), 0.89 (107), 0.72 (135, which takes
  in a lean-to shed); 87+92 (shed + annex, 1.5 m roof step) stay merged; 112/117/127/140
  (partly scanned small sheds) missed. `sample/score.py` scores an outline file against them.
- `sample/read_bin.py` reads CloudCompare BIN v2 files (v34–49: groups, clouds with colours,
  normals, scalar fields, polylines) in Python; `make_grid.py` + `test/real_test.cpp` +
  `render_real.py` run the exact engine on the real cloud and draw it over the reference.

**Installing a qAniqAI update** (zip contains the `qAniqAI` folder; `install_update23.cmd`
does all of this, including the "(1)" download names and the size checks):

```
taskkill /im LeicaCloudMapper.exe /f
cd /d C:\cc-git\CloudCompare\plugins\core\Standard
tar -xf "%USERPROFILE%\Downloads\qAniqAI_update23.zip"
rmdir /s /q C:\cc-git\CloudCompare\build\plugins\core\Standard\qAniqAI\QANIQAI_PLUGIN.dir
cd /d C:\cc-git\CloudCompare
cmake -S . -B build
cmake --build build --config Release --parallel
cmake --install build --config Release
```

The window's grey footer line shows the build date and the list of operations;
if it still shows the old list, the old DLL is still installed.

**Delaunay triangulation (CGAL).** CloudCompare's 2.5D Delaunay needs CGAL, and
`CCCORELIB_USE_CGAL` is OFF by default ("CGAL library not supported"; the AI's DSM to DTM
then skips interpolation). `enable_triangulation.ps1` installs `cgal:x64-windows-release`
with vcpkg in `C:\vcpkg`, appends it to `CMAKE_PREFIX_PATH`, sets `GMP_LIBRARIES` in the
`optimized;<lib>;debug;<lib>` form (CloudCompare's `InstallCGALDependencies.cmake` reads the
second entry on Visual Studio builds), rebuilds, copies the GMP/MPFR DLLs from vcpkg's `bin`
next to the exe (CloudCompare only globs the `lib` folder, where vcpkg has none) and tests
with `-O test.xyz -DELAUNAY -AA -SAVE_MESHES`. With CGAL in, the binary as a whole is GPL v3:
the installer ships GPL-3.0.txt and LGPL-3.0.txt, and THIRD-PARTY-NOTICES.txt names CGAL,
GMP and MPFR.

**qBatch** — batch processor. Input folder, file pattern, SOR filter and
subsample, writes to an output folder with a log.

**qDTM** — grids a ground cloud into a terrain model. Exports Arc ASCII Grid,
Surfer Grid, XYZ. Has a hillshade option (Horn's method, sun azimuth/altitude).

**qLayout** — slices a cloud at a height, traces outlines from the occupancy
grid, simplifies with Douglas-Peucker, outputs polylines and DXF.

---

## Blender add-on

`aniq_3d` — Gemini-backed, generates and runs `bpy` Python. Panel in the N
sidebar. Has code extraction that dedents, strips `<think>` blocks, discards
non-compiling blocks, and an "Open in Text Editor" fallback.

---

## Gotchas that cost hours

**Stale object files.** When an edit is definitely in the source but does not
appear in the app, MSBuild relinked without recompiling. Fix:

```
dir /s /b C:\cc-git\CloudCompare\build\<file>.obj
```
then `del` that path and rebuild. This happened four times.

**Check timestamps before blaming the build.** `dir` on the source file. A
stale timestamp means the edit never saved.

**Close the app before building.** `LNK1104` and "Permission denied" are
always this.

**Switching a plugin OFF does not remove it.** `cmake --install` never deletes
anything, so delete its `.dll` from `C:\CloudCompare\CloudCompare\plugins` by hand.

**Old reconfigure commands bring removed plugins back.** Only use the one above.

**New files in a `.qrc` need `cmake -S . -B build`** before building, or the
resource may not pick them up.

**Silence means success.** `tar -xf` and commands ending in `> file.txt` print
nothing when they work.

**A path alone on a command line means "open this".** The verb at the front
makes it an instruction.

**Command Prompt vs PowerShell.** Everything here is Command Prompt syntax.
`cmake` and `make` need the x64 Native Tools window.

**Windows caches icons.** A changed exe icon may look unchanged. Copy the exe
to an unseen path to see the truth, or run `ie4uinit.exe -show`.

---

## PostTerra playlist (35 videos) - what the AI covers

Source: YouTube playlist "PostTerra CloudMapper Engineering Tools" (MyscadSupport), titles pasted by the
user on 25 Sept 2026 (the videos themselves could not be opened from here).

| Videos | AI operation | State |
|---|---|---|
| DSM2DTM Forest / Building / IPS3, LndSvy DSMtoDTM flow exportGM | `dsm_to_dtm` | done (presets per scene: update 33) |
| Contour HillShade, Create contour & hill shade | `dsm_to_dtm` contours, `terrain` hillshade + contours | done (update 30) |
| VolumeCalculation, PT Volume Cal Concept, Volume Calculation | `volume` | done |
| Layout strataTitle, Strata Layout Plan From LAS | `building_outlines` | done |
| Postterra classification | `classify` | done (update 30) |
| PT manual classification Concept | `set_class` | done (update 30) |
| Noise cleaning, Clean the Noise for the Surface, LAS filtering/merging/cleaning | `clean_noise`, `filter_by_value` | done (update 30); merge: update 31 |
| Data editing Clone, Command Cut Move Edit Merged, Adding las and edit point | clone / cut / move / merge | update 31 |
| PT Manual Transformation Alignment, Transformation alignment, Auto Align 2 Cloud | transform, align (ICP) | update 31 |
| Save point cloud as screenshot format | screenshot | update 31 |
| CrossSection | cross section | update 32 |
| ColorTheLAS RGB | colour from orthophoto / another cloud | update 32 |
| LndSvy DTMchecking Editing (Building, Forest), DTM editing by adding point | DTM check / edit | update 32 |
| Create Animation 1 and 2 | animation | update 33 |
| AutoDigitising, Automation, Automation Method, Automation of LAS file | batch over a folder | update 33 (what AutoDigitising outputs still unknown) |

## Update 30 (25 Sept 2026)

New engine `ccTerrainTools.h/.cpp` (plain C++, tested in `ai/test/terrain_test.cpp` and `classify_test.cpp`),
compiled into both plugins (both CMakeLists list it). New AI operations in `ccAniqAIDlg.cpp`:

- `classify`: ground (file class 2 or CSF), vegetation 3/4/5 by height (2 m, 5 m), buildings 6 (the building
  outline engine's roofs, plus broad flat roofs that cannot be squared, plus thin parts touching a building),
  1 for walls/fences/cars/poles/wires (option `others: "vegetation"` for the classic height-only way),
  7 low points. Trees inside a building outline are told apart by the shape of the points: 0.5 m cubes whose
  1.5 m neighbourhood is scattered (smallest/largest spread > 0.1), in clusters of 30+ in the 2.5 m block,
  spread both ways seen from above (so roof edges and parapets do not count), grown by one cube.
  Old classification kept as field "Classification (before)". Class colours via a custom colour scale.
- `set_class`: rules from / min_height / max_height / min_z / max_z / box / inside (polyline name or
  "selected") / field + min / max.
- `clean_noise`: isolated (1 m cubes, fewer than 3 others in the 3 m block), SOR (CCCoreLib), low points
  (TerraScan-style: alone or groups of up to 5 lying 0.5 m below everything in the 3 x 3 m columns, and
  below the ground model), high (above max_height). Mode remove (split, noise hidden) or classify (7 / 18).
- `terrain`: DTM grid (cloud itself when named DTM/ground, else class 2 or CSF), Horn slope, aspect,
  roughness (RMS residual of the 3 x 3 plane), hillshade (Lambert, sun 315/45). Shows hillshade, relief,
  slope (Malaysian hill-land classes I-IV: 15/25/35 degrees), aspect, roughness or elevation on the surface
  mesh; fields on the hidden grid points; contours optional; saves asc grids and a PNG with a .pgw world file.
- Local phrases (no Gemini needed): "classify the cloud", "reclassify class 1 to 6", "clean the noise",
  "hillshade", "create contour & hill shade", "slope analysis", "aspect map".
- Tested here: Sample-Layout (18.5 M points) and BUILDING_ROOF_3D; picture `update30_preview.jpg`.

## Updating installed copies without the full setup (25 Sept 2026)

Every update so far changes only the two AI plugin DLLs (`plugins\QANIQAI_PLUGIN.dll`,
`plugins\QDSMTODTM_PLUGIN.dll`), so the app installed with the full setup does not need a new setup:
- this PC: `update_installed_app.cmd` copies the freshly built DLLs into the installed folder (found from the
  setup's uninstall entry, AppId 246546F3-...), asking for administrator rights once;
- other PCs: `LeicaCloudMapper-AI-Update.iss` compiles to a small `LeicaCloudMapper-AI-Update-<date>.exe`
  (same AppId, not uninstallable, installs only the two DLLs into the existing install folder, refuses to
  run where the app is not installed). Settings and the API key live in the user's registry (QSettings), untouched.
- A new full setup is only needed when the app itself changes (core library, e.g. CGAL; menus; icons; Qt).
- From update 31 the install_updateXX.cmd scripts should also refresh the installed copy.

## Update 31 (25 Sept 2026)

- **All sides of a building** (`building_outlines` with `all_sides: true`; phrases "all sides", "every side",
  "top and bottom", "elevations", "3d outline", "wireframe"): per building, the top outline as before, a
  **bottom outline** (cyan) traced from the wall-base band 0.3-2.5 m above the base plus the roof interior
  shrunk by 1 m, closed 1 m, holes filled, squared - used when its area is 50-110% of the top, else a copy of the
  top - and **four side elevations** (yellow) on the building's minimum bounding rectangle
  (`BoundingRectangle`): all points of the building's cells projected on each side, gridded at the cell size,
  `Silhouette()` (close 1 m, fill, straight lines). Names carry the compass facing. DXF: 3D POLYLINEs on
  `BUILDINGS_SIDES`, bottom on `BUILDINGS_ON_GROUND`. Engine functions in ccBuildingOutlines; harness
  `ai/test/sides_test.cpp`, picture `update31_all_sides.jpg`.
- **Teaching file** `Documents\Leica Cloud Mapper\AI teaching.txt` (template written on first start, "Teach"
  button opens it): `request => {json}` lines and `rule: ...` lines. Exact (normalised) match of a request runs
  its json at once without Gemini; all rules and examples are appended to the system prompt on every call.
  Parser tested in `ai/test/teach/`.
- **gemini_training/** (scripts, README): Gemini API keys cannot be fine-tuned (removed May 2025); the scripts
  build a Vertex AI supervised-tuning dataset from example lines (73 seed examples, EN + MY) and start the job
  with `google-genai`. Untested here (no Google Cloud). The app would need a Vertex endpoint option to use a
  tuned model.
- install_update31.cmd also copies the DLLs into the setup-installed folder when it can.

## Update 32 (25 Sept 2026): windows and doors

- `building_outlines` with `windows: true` (phrases: windows, doors, openings; implies all_sides). Per building, each
  wall = an edge of the bottom outline (or the top when the bottom is a copy), 2.5 m or longer. Wall plane = the mode
  of the signed distance of nearby points (within 1.5 m) in 5 cm bins. Grid over the wall at cell = clamp(cellSize/2,
  0.1, 0.25) m: wall cells (|d| <= 0.3 m), front cells (d > 0.4 m), per-cell depth (mode of a 10 cm histogram of d
  within 1 m), per-cell brightness (mean RGB, or Intensity scaled 2nd-98th percentile; none otherwise).
- `Openings()` in ccBuildingOutlines: extent = wall closed 1 m + filled; inside = extent eroded 2; local brightness =
  box mean 3 m x 1.5 m (summed-area table); candidate = dark (< 0.66 x local) | recessed (< -0.10 m) | empty inside;
  4-connected patches, split at columns with < 1/3 of the tallest column; size 0.5-5 m wide, 0.5-4 m tall, fill >=
  0.55, < 1/4 front-occluded, top at least 0.6 m below the wall top (eave shadows); door = reaches the wall bottom
  (3 cells); rectangle when fill >= 0.8 else traced (arches).
- Result on BUILDING_ROOF_3D (photogrammetric colours): most upper-floor windows and the arcade arches found; some
  adjacent windows merge, some in shaded wall parts missed. Harness `ai/test/windows_test.cpp`, picture
  `update32_windows.jpg`. Tree names "window 3 (1.1 x 1.6 m, north wall)" in a group under the building; DXF layers
  BUILDINGS_WINDOWS / BUILDINGS_DOORS (3D polylines).

## Update 33 (26 Sept 2026): the boss's task list

Boss's list: fix bugs (SF, DSM to DTM, DTM building / forest / mobile lidar), train AI, filter all the trees, fix the
rasterize, entire building footprint, building footprint, filter the scalar field. Bug reports not yet received.
- `filter_trees` (mode remove | keep, min_height): runs the classifier (`classifyCloud()`, factored out of
  opClassify) and splits vegetation classes 3-5 into "Trees (n)" and "<name> without trees". Phrases: filter /
  remove / take out the trees, trees only, buang pokok.
- `rasterize` (cell_size, statistic max|min|mean, fill none|interpolate|nearest, colours, save_as asc/png/las/laz/ply):
  own gridding, `gridEntities()` (factored out of buildDtmGrid) for the point cloud + surface, mean colour per cell
  (an ortho when saved as PNG + .pgw), hillshaded height picture otherwise. Interpolation falls back to nearest
  without CGAL.
- `dsm_to_dtm` scene presets: forest (rigidness 1, cloth 1, lowest, smooth 1), building (rigidness 3), mobile
  (0.5 m, cloth 1, threshold 0.3, mean), relief (default). Local phrases "dsm to dtm forest / building / mobile lidar",
  and a plain "make a dtm" (with optional "N m contours", "N m grid") now runs without a key.
- Scalar field filter phrases: "filter intensity above 100", "filter the scalar field between 10 and 20" (field
  "active"), "keep X below N", "remove points with return number above 1" -> filter_by_value.
- Entire / building footprint: already there ("full building outline", "get the building footprints").

---

## Update 34 (26 Sept 2026): Undo, inside the AI panel

"can you make undo function inside my Leica Cloud Compare?" - scoped to the AI panel (undoing what
the assistant's own actions changed), not a CloudCompare-wide undo/redo system (CloudCompare itself
has never had one; that would be a much bigger change outside the two plugins). Only
`ccAniqAIDlg.h`/`.cpp` changed - no new files, no CMakeLists changes.

- **How to use it**: the "Undo" button in the panel's header row (next to Clear/Settings/Teach),
  typing *undo* / *undo that* / *undo the last action* in the chat, or Ctrl+Z while the panel has
  focus. It steps back through up to 8 actions, most recent first, and shows what it undid in the
  chat ("Undone: ..."). The button's tooltip names what the next Undo will undo, and it is greyed
  out with "Nothing to undo" when the stack is empty.
- **How it works**: `runPending()` (the one place every action actually runs - typed prompts, a
  local phrase match, a Gemini reply, and the Extensions-menu DSM-to-DTM entry via `runNow()` all
  funnel through it) takes a snapshot right before calling `runAction()`, and - only if the action
  succeeds - turns the difference into a `std::function<void()>` closure pushed onto a small stack:
  - every entity `addToDB` added is found again by unique ID and removed with `removeFromDB` (an op
    that creates results always adds a fresh top-level group; none of them delete an existing entity);
  - every entity's shown/hidden (`setEnabled`/`setVisible`) state from anywhere in the whole DB
    tree is restored, which also undoes the "hide the original, show the result" pattern nearly
    every op uses;
  - for the cloud(s) the action actually worked on (resolved the same way the dispatcher itself
    does: `firstSelected()`, `firstSelectedCloud()`, `resolvedSelection()`), a full content
    snapshot - colours, normals, every scalar field's values, which one is displayed, the
    colours/SF/normals-shown flags, and the GL transform history - is restored too. This is what
    puts back a straight recolour (*colour by height*) or an in-place reclassify (*reclassify* /
    *set_class*) that no new-entity/hide diff would catch, and undoes *move to origin* by computing
    the inverse of whatever rigid transform got baked into the points (`getGLTransformationHistory()`
    before vs. after), so it works for any transform, not just that one op.
  - a cloud over 30 million points is not content-snapshotted (memory), so undo for an action that
    recoloured or reclassified a cloud that large will still remove anything it added and restore
    visibility, but not the exact old colours/classes on that one huge cloud - flagged here rather
    than silently guessed at.
  - entities are tracked by unique ID and re-found in the tree (`ccHObject::find`), not by raw
    pointer, so Undo stays safe even if the user deletes something from the DB tree by hand in
    between.
  - `save` never pushes an undo step (nothing in the DB tree changes); everything else only pushes
    one when something actually changed (a new entity, a visibility change, or a snapshotted cloud).
- Traced by hand against the actual code for every op that matters here - `classify` / `set_class`
  (in-place "Classification" field), `color_by_height` (in-place colours), `move_to_origin` (in-place
  transform), `filter_trees` / `clean_noise` / `ground_filter` / `dsm_to_dtm` (new group + hide the
  original) - to check the snapshot/restore logic actually covers what each one does. Note on
  testing: this file (`ccAniqAIDlg.cpp`) is the Qt panel and dispatcher, wired straight into
  CloudCompare's live DB tree and GUI - the same as every other update to it in this project, it
  cannot be run end to end from here (no Windows, no GUI). What I could do, and did: syntax-check
  the whole file with g++ against the *real* CloudCompare/CCCoreLib headers from the project's own
  source tree (not stub headers, unlike earlier updates) - it compiles clean, which also caught and
  fixed one real bug (a `const`-correctness issue comparing transforms) before shipping.
- **Please test this one on your machine** and tell me if anything looks off: run an action (e.g.
  *classify the cloud*), press Undo, check the cloud is back to how it looked before; try *colour by
  height* then Undo; try two or three actions in a row then Undo a few times.
- Note: the Extensions menu's "DSM to DTM" command opens its own small window (it reuses this same
  panel's code under a different title, via `qDsmToDtm.cpp`'s `m_runner`) - it gets its own working
  Undo button too, but it undoes only what was run from that window, separately from the main
  Gemini AI Assistant panel's own Undo stack.

---

## Update 35 (26 Sept 2026): no "Teach" button in the shipped panel

update34's rebuild did not visibly take on the user's machine (screenshot showed the old panel,
still no Undo button) - cause not confirmed yet, waiting on the actual build console output. Rolled
straight into this update rather than a separate fix, along with a new request: "the teach button
... what user gonna do with that they doesnt understand anything" - a customer opening a raw
teaching-file text editor with JSON examples in it is not a good look for a shipped product.

- Removed the "Teach" button and its click handler from the panel header (`ccAniqAIDlg.cpp`,
  constructor). The teaching mechanism itself is untouched and keeps working exactly as before -
  built-in rules always apply, and anything already saved in
  `Documents\Leica Cloud Mapper\AI teaching.txt` still loads and is still followed - the file is
  just not something the panel invites anyone to open. `ensureTeachingFile()` still runs quietly at
  startup so the file exists if it's ever needed by hand.
- Removed the now-unused `QDesktopServices` include.
- `install_update35.cmd` is hardened versus update34's: every exit path now `pause`s so the console
  window stays open and readable even if the script was double-clicked instead of run from an open
  Command Prompt (a likely reason the previous failure went unseen), and on success it launches
  Leica Cloud Mapper directly so there's no separate "now go open the app" step.
- Still open (carried into 36): confirm why update34's build didn't take.

## Update 36 (26 Sept 2026): Undo and Redo, like Word

"make redo and undo button just undo abit and redo abit like it work like WORDS software".
- Two buttons, "↶ Undo" and "Redo ↷", in the panel header; typed *undo* / *redo* in the chat too;
  Ctrl+Z / Ctrl+Y (Ctrl+Shift+Z) when the focus is in the panel but not in the typing box (there,
  Ctrl+Z undoes typing, as in any text box). Each click is one action; the tooltips say which.
  Word's rule: running a new action after an Undo clears the Redo list.
- Redo does not re-run the action (no recompute, same result, instant). The closure-based
  `UndoStep` from update 34 is replaced by `ccAniqAIDlg::UndoRecord` (declared in the header,
  defined in the .cpp; stacks are `std::vector<std::shared_ptr<UndoRecord>>`):
  - Undo: snapshots the current ("after") state of the affected clouds and visibility, takes the
    action's new entities out of the tree with `removeFromDB(obj, false)` - detached, not deleted -
    and restores the "before" snapshots.
  - Redo: `addToDB` the same detached objects back (same unique IDs), restores the "after"
    snapshots, and frees them.
  - A record dropped while undone (Redo list cleared by a new action, or the panel closed) deletes
    its detached entities in its destructor - they are out of the tree, so nothing else owns them.
- Still up to 8 steps back. Syntax-checked clean (g++, real CloudCompare/CCCoreLib headers) for
  `ccAniqAIDlg.cpp`, `qAniqAI.cpp` and `qDsmToDtm.cpp`. Not run end to end here (Windows GUI). Once the user runs update35 with the window
  staying open, its console output (or a screenshot of it) will show whether it's a bad zip, a
  compile error, or a permissions issue copying the DLL into the installed copy.

---

## Still open

- **Installer** — `LeicaCloudMapper.iss` is up to date (Leica name, exe, icon, VC++ runtime).
  The licence page was removed at the boss's request (Sept 2026); instead `THIRD-PARTY-NOTICES.txt`
  and `GPL-2.0.txt` ship in the app folder (both must sit next to the .iss when compiling).
  That keeps the GPL's "give the licence to the recipient" rule. The source-offer rule still
  applies if the installer goes to customers.
- **3D view background** — default is now red fading to black (`ccColorTypes.h`,
  `defaultBkgColor` 160, 20, 45). The assistant can change it ("change the background to black").
- **Auto digitising / strata layout** — qLayout is an interpretation, not a
  match for what PostTerra actually produces. Need to see `Sample-Layout.bin`
  or the training video to know what the real output contains.
- **Animation in the Blender add-on** — generates scripts but they have not
  worked yet. Not diagnosed.
- **Random silent app closes** in CloudCompare with a 103 MB file. Suspect
  memory. Check Event Viewer for the faulting module.
- **MeshIO plugin** — assimp is bundled, so `-DPLUGIN_IO_MESHIO=ON` might
  build with no extra work and add FBX, DAE, 3DS support.

---

## Licence

CloudCompare and Blender are both GPL. The builds keep their attribution and
licence notices, which is required (for Leica Cloud Mapper: the "Based on
CloudCompare · GNU GPL" line on the splash/About banner). If the installer is
given to anyone, the modified source must be offered to them as well.

## Update 37 (28 Sept 2026): Undo / Redo for the whole app, and undoable Delete

"i want ctrl Z can do the undo or redo ... i want undo and redo can undo and redo deleted file"
- Ctrl+Z / Ctrl+Y (and Ctrl+Shift+Z) are now application-wide (`Qt::ApplicationShortcut` on the main
  window): 3D view, DB tree, AI panel - the panel does not need to be open. In the panel's typing
  box they still undo typing while there is typing to undo (event filter on ShortcutOverride);
  once the box is empty (e.g. after Send) they go to Undo / Redo.
- Delete is undoable: `installAppWideUndo()` finds CloudCompare's `actionDelete` (bin button, Del
  key, Edit menu) and the DB tree's right-click "Delete" (a QAction owned by `ccDBRoot`), cuts only
  their connection to `ccDBRoot` and points them at `deleteSelectedUndoable()`, which applies the
  same rules as `ccDBRoot::deleteSelectedEntities` (read from CloudCompare's source: not locked, not
  inside another selected entity, not a mesh's / polyline's vertices alone) but takes the entities
  out with `removeFromDB(obj, false)` instead of deleting them. Undo puts each back under its old
  parent at its old position (`addChild(obj, DP_PARENT_OF_OTHER, index)` then `addToDB`, which
  keeps an existing parent - checked in `ccDBRoot::addElement`). No "Are you sure?" any more:
  Ctrl+Z is the safety net. A delete becomes permanent only when it drops off the end of the
  Undo list (10 steps) or the app closes.
- Deletes and AI actions share one Undo / Redo list. Delete records look entities up by unique ID
  on Redo, so anything removed meanwhile by another command is skipped, never touched through a
  stale pointer. Action undo now restores only the shown/hidden states the action itself changed.
- The assistant panel is now created hidden at plugin load (`qAniqAI::getActions` ->
  `createDialog()`, hooks installed on a zero timer), so all this works from startup.
- The Extensions > DSM to DTM entry (qDsmToDtm) now finds the assistant by object name
  ("LeicaAIAssistant") and runs through `runFromMenu` (Q_INVOKABLE), so its runs are on the same
  Undo list; falls back to its own panel if the assistant plugin is missing.
- Tested: a headless Qt test app reproducing the mechanics (global shortcut with focus in the tree
  and in the panel, typing-box pass-through, Del key / bin / right-click rewired and other
  listeners kept, cross-plugin invokeMethod with a QJsonObject) - 9/9 pass. The three plugin files
  syntax-check clean against the real CloudCompare/CCCoreLib headers. Not run inside the real app.
- Installer line endings: 34-36's .cmd files were written with LF endings; cmd.exe can fail to find
  `:labels` in such files, a likely reason update 34 did not install. 37's is CRLF again.

## Update 38 (28 Sept 2026): windows and doors always rectangles

"just make it square for the window outline since its hard to detect to see through the image".
- `Openings()` (ccBuildingOutlines.cpp): every opening is now an axis-aligned rectangle on the wall
  (u along the wall, v up) - the traced shape for arched / ragged patches is gone. The box is the
  patch's extent after trimming edge columns / rows holding under 1/4 of the fullest one (scan
  speckle); a door keeps its bottom edge (it has to reach the ground). Width / height are the box's.
- BUILDING_ROOF_3D: same 65 openings as before (42 windows, 23 doors), all 4 corners now (before:
  50 rectangles plus 15 traced triangles / diamonds / odd shapes). Picture
  `windows_square_before_after.jpg`. Still open: some neighbouring windows merged, a few boxes on
  bare wall, shaded-wall windows missed.

## Update 39 (28 Sept 2026): windows and doors much more accurate

"make it more accurate when seeing the window and the doors". Measured against a hand-marked answer
key for 7 walls of BUILDING_ROOF_3D (101 windows / doors / arches; `ai/test/win/gt.py`, scorer
`ai/test/win/score.py`, harness `ai/test/windows_test.cpp`):
- update 38: 36% found, 20 false boxes (F1 46)  ->  update 39: 91% found, 1 false box (F1 95).
What changed (engine `ccBuildingOutlines`, shared by the plugin and the harness):
- `BuildWallGrid()` (new): the wall grids are built in the engine. The wall's surface is found per
  metre along the wall (mode of the distance from the outline edge, pooled with neighbours, running
  median over 5 m) instead of one straight line - walls that drift or step back were missed whole
  (on the 35 m wall a 17 m stretch with 12 windows). Points gathered within 2.5 m of the edge;
  depth kept from 2.5 m behind to 1 m in front (arcade back walls, rooms behind glass).
- `Openings()`: the wall's extent is built from everything seen on or behind the surface; a ground
  line (lowest thing seen, carried 1.5 m either side across arches by the piers) closes arches and
  doorways that are open to the ground, so they count as openings (were all missed). Cells hidden by
  something in front (and empty cells within 0.5 m of it) are no evidence. New rejections: slivers
  and bands (h/w > 4.5 or w/h > 3), no wall on both sides (a gap at a wall end or between wings),
  windows under 0.8 m tall, doors under 1.2 m tall, narrow (< 0.5 m) ones unless tall slot windows.
  Rows of 3+ windows (or arches) get one shared sill / head line.
- Plugin (`ccAniqAIDlg.cpp`): uses `BuildWallGrid`; minimum opening size 0.35 m (narrow slot windows);
  each opening is drawn on the wall's surface at its own position.
- Still missed: windows behind trees, two arches of a porch standing in front of the wall, a few
  neighbouring windows merged. Syntax-checked clean against the real CloudCompare headers; the
  engine is the tested part (the plugin's wiring was not run inside the app).

## Update 40 (28 Sept 2026): clean side views

User's screenshot: the yellow side view had a second long line and a zigzag at one end ("is it grass?").
The second line is the side view's own ground edge (a side view is a closed loop); the zigzag was the
bottom following gaps in the scan at the foot of the wall and things against it. Now:
- The side views use the building's own points only (`candidate[i]`: 0.5 m or more above the ground,
  no ground / vegetation / noise classes) and skip green points (excess green > 0.08).
- `Silhouette(..., standOnGround = true)`: specks dropped, then the skyline (highest cell per column;
  empty columns interpolated), a stepped roof-line profile simplified by Douglas-Peucker (tolerance
  max(cell, 0.3 m)), closed with vertical ends and one straight ground line at the base. On
  BUILDING_ROOF_3D the four sides go from 13-28 corners with a notched bottom to 14-23 corners, straight
  bottom, straight ends (`side_views_clean_before_after.jpg`; harness `ai/test/sides_test.cpp`, options
  `clean=0`, `rgb=`). Windows result unchanged (F1 95).

## Update 41 (28 Sept 2026): side views on the real walls

User's screenshot (BUILDING_ROOF_3D, L-shaped): the yellow side views stood on the building's minimum
bounding rectangle, so on the notched side the box ran across empty ground. Now:
- `WallFaces()` (engine): for every edge of the bottom outline (>= 1 m), the building's own points
  within 3 m behind the wall (and 0.5 m in front) projected square-on to the wall, gridded, and traced
  with `Silhouette( ..., standOnGround = true, fullWidth = true )` - skyline from corner to corner,
  straight ground line, vertical ends at the wall's corners. Returned in (u along the wall, h).
- Plugin 8b: the box / `BoundingRectangle` sides are gone; the building's filtered points (same
  filter as update 40) are collected per building in the existing pass, faces built per building
  after its bottom outline. Named "Building N wall M side view (facing, length)"; DXF layer
  BUILDINGS_SIDES as before (now one polyline per wall). BUILDING_ROOF_3D: 14 walls -> 14 faces, from
  above they sit on the bottom outline (`side_views_on_walls.jpg`; harness `sides_test.cpp` writes
  FACE lines). Windows unchanged (F1 95).

## Update 42 (28 Sept 2026): windows and doors on shophouse fronts, tested on a second file

User: "fix all these problems of incomplete outline on the other [buildings], try another file".
Footprints (`Extract()`): a part at most ~3 m thick (90th-percentile distance to its edge <= 1.5 m,
`partThickness()`) whose median height is at least its neighbour's median - 1 m joins that
neighbour (`mergeParts( ..., thinCells, &height, 1 m )`). Building C's street facade was its own
"building" in update 41 (`outline_C_before_after.jpg`); lower thin parts (cars, porches, canopies)
stay apart, so every other outline on Sample-Layout and BUILDING_ROOF_3D is unchanged.
Windows: `Openings()` in ccBuildingOutlines.cpp plus two numbers in the plugin call
(ccAniqAIDlg.cpp 8c: `Openings( ..., 0.35, 8.0, 5.0 )` - widest opening 8 m, tallest 5 m; was 5 / 4).
- Ground line: besides the running minimum over 1.5 m, it now runs straight between "pier feet"
  (columns whose lowest seen point is within 0.5 m of the wall's usual foot, the lowest tenth).
  Five-foot-way shopfronts with nothing scanned inside were "below ground" before, so never found.
- A patch taller than any opening (a set-back strip up the joint between two shophouses joins the
  shopfront to the windows above) is cut into floors where few of its cells lie in a row (under a
  third of the widest row); only the floor on the ground (the shopfront band) is kept and looked at.
- Column split: a piece still wider than maxWidth is split again counting only open / dark cells
  (not recessed-only): the piers of a five-foot way sit ~0.45 m behind the wall above, so they are
  "recessed" like the shopfronts; the shopfronts are empty, the piers are not.
- Empty doorways (found by emptiness alone, reaching the ground) need wall beside them in their lower
  half too - piers reaching the ground. Stops unscanned wall feet being taken for 6 m doors.
- Wall beside: searched 0.2-0.4 m out (was a single column 0.3 m out). Past the grid edge, a clearly
  recessed patch (2/3 of cells) gets the benefit of the doubt only if >= 1 m wide and off the ground.
- New pass before row snapping: windows (not doors) under 0.25 m apart, sharing >= 70% of their
  height (heights within 0.6x), are joined when the gap between them is darker than the wall around
  (median brightness / median local brightness <= 1.0; piers on BUILDING_ROOF_3D are 1.19-1.37,
  glazing bars on building B 0.61-0.82). No colours -> nothing joined. Doors are never joined.
- Tried and dropped (worse on the answer keys): opening the evidence mask globally; cutting thin
  links by erosion (made 3.4 m "windows" at ROOF_3D wall ends); an upper-half wall-brightness
  reference / 3x3 smoothing for "dark"; closing glazing bars in the mask (-6 F1).

Answer keys (win/score_all.py; harness windows_test.cpp now takes maxw= / maxh=, defaults 8 / 5):
                 update 41 (maxw 5, maxh 4)      update 42
  ROOF_3D        92/101 found, 1 false           93/101, 2 false
  A              8/9, 3 false                    9/9, 3 false (the 3 look like real slot windows)
  B              9/24, 11 false                  16/24, 8 false
  C              6/18, 0 false                   13/18, 2 false
  ALL F1         82                              88
Still missed: B's two left bays (flush shutters, no signal), C's "CENTRAL INN" 8.0-12.6 m windows
(flush, joined to a set-back strip), C's shopfront at the grid edge (x = 0).

Second file: IGN Stereopolis mobile-mapping sample (Paris 6e, 12.35 M points, Potree 1.7 LAZ octree
in github.com/iTowns/iTowns2-sample-data/stereopolis_pointcloud, ECEF -> local ENU; licence
CC-BY-NC-ND 3.0 FR with IGN attribution wording - research / evaluation only, do not ship it).
Scripts in sample/stp (load_stp.py, ground.py, make_grid.py). Street-only scan: no roofs, so the
building outline tool finds facade strips and trees, not footprints - walls taken from the strips.
Windows / doors on three facades (`new_file_paris_before_after.jpg`): apartment block 15/15 upper
windows + 5 ground openings (the column cut by the wall end missed); arcade building 7/7 first-floor
windows, 6/7 oculi, 4/7 arches (3 behind trees, no data below); pavilion 8/8 tall arched windows
(update 41: 0/8 - they are 4.7 m tall), 3 false (a traffic light, a pole, a low grille taken as a door).

## Update 43 (29 Sept 2026): "make a 3D model of this scan"

User (Aniq): wants the AI to create a model from the LAS that looks like the scan (like BUILDING_ROOF_3D),
so outlines are easier on it. Chose "same looking as the las model" (a coloured mesh, not a clean LOD model).
- New engine file `ccModelTools.h/.cpp` (plain C++, testable): `ThinningCell` / `Thin` (one averaged
  point per cube, colours and normals averaged), `FaceUpByPieces` (pieces = points linked within
  3 x cell, union-find on grid cells; each piece flipped when its clearly-down normals outnumber its
  clearly-up ones), `DepthFor`, `Reconstruct` (PoissonReconLib, Real = float, parameters used:
  depth, withColors, density off, samplesPerNode 2, pointWeight 4, threads), `Trim` (drops triangles
  whose centre is more than max(0.1 m, 3 x cell) from every thinned point, then unused vertices).
  Written against the wrapper API common to the 2022/2023 (91dc798) and Sept 2026 (85bb872)
  cloudcompare/PoissonRecon submodule; both were compiled and run here with identical results.
- Plugin `opMakeModel` (op "make_model", aliases mesh/model/surface; detail low / medium / high =
  0.6 / 1.5 / 3 M points, cell factor 3 / 2 / 1.5, max level 10 / 11 / 12; save_as optional via
  `saveOneEntity`). Normals: the scan's own if it has them, else `computeNormalsWithOctree(LS,
  UNDEFINED, 4 x cell)` + `orientNormalsWithMST(8)` on a temporary cloud, then FaceUpByPieces. The
  work runs in a std::thread (try/catch -> "not enough memory") while StepProgress shows the stage.
  Result: ccMesh "3D model - <cloud>" with coloured vertices (child, hidden), per-vertex normals,
  global shift copied, scan hidden, mesh selected; undoable like every action.
- Outlines on a selected mesh: building_outlines samples it (5 x vertices, 1-8 M points, with RGB)
  into a hidden "<mesh> - points for outlines" cloud and traces that.
- Local phrases (`localModelAction`, checked right after outlines so "make a model and save it as
  OBJ" is not taken as a save): model/mesh/surface + make/create/build/generate/turn/convert +
  las/scan/cloud/points/this/it/building. Excludes dtm/ground/outline/tower/box...; detail from
  high/fine/detailed or low/fast/draft; save_as from obj/ply/fbx/stl/off/dxf/vtk.
- CMake: qAniqAI links QPOISSON_RECON_LIB and defines LCM_WITH_POISSON when
  PLUGIN_STANDARD_QPOISSON_RECON is on; qDsmToDtm compiles ccModelTools without it (not needed
  there). The installer fetches the PoissonRecon submodule if missing and configures with
  -DPLUGIN_STANDARD_QPOISSON_RECON=ON.
- Tested on BUILDING_ROOF_3D (4.17 M points): thinned to 1.22 M (5.7 cm), level 10, 1.4 M triangles
  after trimming, Poisson + trim 26 s on 2 cores (normals were done with Open3D in the test, 74 s;
  CloudCompare's MST is untested here). `model_from_scan.jpg`.
- Honest result for the user's idea: outlines from the model are the same as from the points
  (2,192 vs 2,191 m2), windows/doors slightly worse (91/101 found, 7 wrong vs 93/101, 2 wrong) -
  `outline_scan_vs_model.jpg`. The model is for looking at and exporting; trace outlines on the scan.

## Update 44 (29 Sept 2026): the 3D model as accurate as the scan allows

User: "make it more perfect accurate AS YOU CAN". Measured first, then changed only what the numbers
confirmed. Metrics (harness `test/model_test.cpp` + `sample/acc/eval_mesh.py`, Open3D ray casting):
scan->model distance for 400k scan points (median, p90, share within 2 cm), model->scan (share of the
model surface more than 10 cm from any scan point = invented), colour error at the closest point.
- The whole pipeline now lives in `ModelTools::BuildModel()` (plain C++); the plugin only copies the
  cloud into arrays (every k-th point above 30 M), runs it in a worker thread and makes the ccMesh, so
  the tested code is exactly what runs. CloudCompare's normal / MST code is no longer used.
- `TypicalSpacing` (distinct points within 25 cm of 20k samples; repeated points of merged scans
  counted once - BUILDING_ROOF_3D has half its points duplicated, spacing 49 mm; Paris 21 mm).
  unit = max(thinning cell, spacing); every distance below is in units.
- `EstimateNormals`: PCA of up to 30 neighbours within 4 units, orientation by Prim's MST over the 8
  nearest (both ways), each piece grown from its most upward-facing point facing up, then a per-piece
  vote. 5 s for 1.9 M points (Open3D took 74 s) and slightly better surfaces.
- Surface: pointWeight 32 (was 4: p90 9.3 -> 4.7 mm at the same level), samplesPerNode 1.5, level =
  round(log2(extent / unit)) capped 10 / 11 / 12 for low / medium / high (maxPoints 1 M / 2.5 M / 5 M;
  low uses 1.5 units).
- `TrimToScan`: against the full scan (not the thinned points), a triangle stays when its centre and
  corners are within max(2 units, 10 cm) of a scan point (invented area 1.15% -> 0.00% on
  BUILDING_ROOF_3D, 21% -> 0.3% on Paris). `RemoveSmallPieces` (< 100 triangles).
- `ColourFromScan`: Gaussian-weighted colours of the full scan within 1 unit (colour error 14 -> 6).
- `MeasureDeviation`: exact point-to-triangle distance for 50k scan points (grid on triangle
  centres, reach = search + longest edge); matches the Open3D numbers; shown in the plugin's report.
- `SmoothNoise` (bilateral, 3 units, noise 8 mm, 2 passes) only with "smooth": it makes walls calmer
  but moves the model away from the points (p90 1.6 -> 3-5 mm), so it is off by default.
- Tried and dropped: snapping vertices to the thinned points' planes (median better, p90 worse),
  denser input than the scan's spacing (no gain), trimming at 2 x cell when the cell is below the
  spacing (holes between scan lines -> the 10 cm floor).
- Bug found on the way: PointGrid searches for points above/below the grid's z range walked every cell
  (unsigned wrap) - trimming took 170 s instead of 2 s. Fixed (c1 < c0 -> skip).
Results, medium (BUILDING_ROOF_3D, 4.2 M points, 2-core test box): 5.7 M triangles, 107 s; half the scan
within 0.7 mm, 90% within 1.6 mm, 100% within 2 cm (update 43: 1.9 / 9.3 mm, 97.1%). Medium = high here
(the scan's 49 mm spacing is the limit). Paris crop (6.1 M points): medium 93% within 2 cm (update 43:
81%), high 97.6%, 12 M triangles, 225 s, 3.2 GB peak. Both Poisson library versions give the same.
Windows/doors traced on the new model: 92/101 found, 5 wrong (points: 93/101, 2 wrong; update-43
model 91/101, 7 wrong). Pictures: `model_accuracy_u43_vs_u44.jpg`, `model_accuracy_paris.jpg` (IGN
attribution on it).

## Update 45 (29 Sept 2026): everything more accurate - DTM, 3D model, outlines, windows

User (Aniq): "can you improve everything? make it more better accurate as you could" - chose all four:
windows/doors, building outline, 3D model, DSM -> DTM. Every change was measured against an answer
key first; changes that did not improve the numbers were dropped (listed at the end).

**DSM -> DTM** (`ccAniqAIDlg.cpp`: `robustCellHeights`, `removeRaisedGround`, `csfGround`,
`buildDtmGrid( ..., int statistic, ... )`). New test: `test/csf/csf_run` (the qCSF core without Qt,
same settings as the plugin), `test/dtm_eval.py` (the plugin's gridding: despike, Delaunay fill,
bilinear height at the cell centres) and `test/dtmc` (the new C++ helpers with a mock ccPointCloud),
scored against the ground class of classified lidar: Autzen (PDAL sample data, 3 crops of
500 m, converted to metres: stadium, suburb, trees) and lidR's Topography / MixedConifer / Megaplot.
- Cell height: new default statistic "robust" for every scene = the median of the ground points from
  the cell's 10th percentile up to 20 cm above it (the lowest point sits under the ground: bias -5 cm;
  the mean is lifted by grass/kerbs). "lowest" and "mean" still on request. Assistant prompt updated
  (template sends "robust"; "only send statistic when the user asks for lowest or mean").
- Raised ground removed after CSF (`remove_raised`, default true): on a 1 m grid of the ground's
  robust height, cells join while neighbours differ by <= 1 m; every part but the largest whose edge
  (looked for up to 3 cells out) is seen against other ground on >= 30% and drops by > 1 m on >= 50%
  of what was seen is taken out of the ground (5 passes: roof on a roof). Report line
  "Raised parts: N ... taken out of the ground". CSF now runs through `CSF::Apply( wl::PointCloud, ... )`
  so the mask can be edited before the ground / off-ground clouds are made.
- Results (DTM minus true ground at the reference ground points; half within / 95% within):
  stadium 4.0 / 16 cm -> 1.9 / 10 cm; suburb 4.5 / 29 cm -> 2.1 / 25 cm and roofs taken as ground
  10.1% -> 4.2% of the ground; trees 4.4 / 19 -> 2.0 / 13 cm; hills and forest unchanged or better.
  Bias -5..-9 cm -> about -1 cm. Picture `dtm_before_after.jpg`.
- Not solved: CSF still misses ground on steep banks (levee in the suburb crop, ridges in
  Topography) - rigidness 1 ("forest") helps there; the outline tool's own DTM still uses "lowest".
- Risk to know: a terrace with a retaining wall all round and no ramp is "raised" and gets
  interpolated under; `remove_raised: false` keeps it.

**3D model** (`ccModelTools.cpp`: new `Simplify()`; `BuildModel` presets; plugin stage labels + report):
- medium now goes to level 12 (was 11) - the surface level is what limits accuracy on big scans,
  not the number of points (2.5 M points at level 12 = 5 M points at level 12).
- `Simplify( mesh, maxError, maxEdge, maxColour )`: quadric edge collapse (Garland & Heckbert,
  area-weighted planes, border planes x10 so the border stays put, link condition, no triangle may
  turn by more than 60 degrees, only ends of nearly the same colour). Stage 7 "Making flat, evenly
  coloured parts lighter", check is now stage 8. medium: 3 mm, colour 2; low: 5 mm, colour 6;
  high: none (every triangle kept).
- Paris crop, medium: 93.0% -> 97.5% of scan points within 2 cm, p90 16.7 -> 9.3 mm, colour error
  3.8 -> 2.8, 4.3 M -> 5.1 M triangles, 294 s and 3.5 GB peak on the 2-core test box.
  BUILDING_ROOF_3D, medium: 0.7 / 1.7 mm / 100% (was 0.7 / 1.6 / 100%) with 2.9 M triangles instead of
  5.7 M; colour error 6.0 -> 6.9 (not visible at normal zoom; "high detail" keeps every triangle and
  gives update 44's result). Low: 0.43 M triangles. Picture `model_accuracy_u44_vs_u45.jpg` (IGN
  attribution on it).

**Building outline** (`ccBuildingOutlines.cpp` `Envelope( ..., const std::vector<float>* lowAbove )`;
plugin builds `lowAbove` = lowest point >= 0.5 m above the DTM per cell): where a side's outermost
line is roof only (eave / awning, nothing below it) and a wall reaching down to within 2 m of the
ground runs along >= 35% of that side within 2 m inside, the side is drawn on the wall (outside part
may have at most 30% wall-reaching cells). Sample-Layout vs the boss's reference: long building
0.89 -> 0.96, 77: 0.95 -> 0.96, 102: 0.96 -> 0.97, all matched 0.76 -> 0.79 (harness now also drops
nested outlines like the plugin; grid `sample/real_grid_csf2.bin` from `make_grid2.py` has lowAbove).
Picture `outlines_eaves_before_after.jpg`. Settings stable (1.5-2.5 m, 1.5-3 m, 25-35%, 0.3-0.5).
Still: 87+92 merged (1.5 m roof step; splitting at 1-2 m steps breaks other buildings), 2 tree
outlines (81, 142 m2) kept as buildings; the 954 m2 "extra" is a real building the reference skips.

**Windows / doors**: one rule kept - a doorway at the very end of the grid (wall on one side only) is
taken when >= 2 doors of the same wall share its foot and head within 0.3 m and it is at least 0.6 x
their median width (C's shopfront at x = 0: C 13 -> 14 of 18). ALL 131 -> 132 of 152, false 15, F1 88.
Tried and dropped (numbers worse or no better): continuous cell depth (kept out - no change) with
glass 5-7 cm behind the local wall face (merges ROOF_3D window pairs: F1 95 -> 89), a second
brightness pass without dark cells (B +2, ROOF_3D -3), both only where nothing was found (+2 found,
+3..7 false), hidden cells counted in the fill (+1 / +1), trim thresholds, minimum slot width.
B's remaining misses need a different method (flush shutters, a car in front).

## Update 46 (30 Sept 2026): stress test - many buildings and trees, the biggest files

The boss (James Bong), forwarded by Aniq: "make it multiple building and pokok and etc.. see the limit",
"try remove tree for biggest dataset and many tree and building", "try on windows and outline for many
building... see can?". Read as: run tree removal, building outlines and windows/doors on the biggest
real files with many buildings and trees, fix what breaks, and report the limits (time, memory,
failure modes). Test data (Aniq's Downloads, staged through the device bridge): SAMPLE BUILDING
FOOTPRINT.bin (76.3 M points, handheld scan inside and out, intensity only), kch_cbd.1.las (Kuching
CBD drone photogrammetry, 22.5 M points, RGB), plus the Autzen answer key (PDAL sample, 10.6 M points,
classes 2/5/6) and the window answer keys (ROOF_3D, A, B, C). Exported parts are in Downloads\LCM test
parts (safe to delete) - about 1.3 GB, can be deleted.

**Tree removal** (`ccTerrainTools.cpp/.h`, `PointClasses::Classifier`):
- Shape cubes at least twice the grid cell (`kCubeCells` 2): a sparse airborne scan still has enough
  points per 3x3x3 block. Cluster threshold scales with the cube size; 2 grow passes.
- Flat cubes (`m_flat`, l3/l1 < 0.04) are surfaces: green on them is paint, not leaves. Green also
  needs G > R (yellow paint has as much excess green as leaves).
- Canopy regions: a "building" whose top-of-column cubes (within 1.5 m of the top) are mostly crown
  is a tree canopy - share >= 0.35, or >= 0.55 when its corners are square (a real building can have a
  third of its top under trees). Its cells stop being building.
- Inside a building, crown-shaped points more than 1.5 m under the top of their column are indoor
  clutter / stairs / furniture - unless the column's top cube is itself crown (a courtyard tree).
- A point with 2+ crown cubes above or below it in its column (`m_leafyColumns`) is a branch or trunk.
- New public `leafy( x, y, z )` for the outline tool.
- Autzen answer key: trees removed 47.8% -> 87.0%, building points removed by mistake 1.93% -> 1.19%,
  95.5% of what is removed really is tree. Kuching: forest and street trees out, roofs intact.
  76 M file: trees around the compound out, building 41.1 M points kept.
  Pictures `tree_removal_autzen.jpg`, `tree_removal_kuching.jpg`, `tree_removal_footprint.jpg`.

**Building outlines** (`ccAniqAIDlg.cpp` opBuildingOutlines step 6a + the nested-drop step):
- 6a crown test (buildings mode with a ground model; `crown_test: false` turns it off): a shape-only
  `PointClasses::Classifier` pass over the candidate points (cp.cellSize = the outline grid, no colour
  grids), then per shape the share of its top points (within 1.5 m of the top of their cell) in crown
  cubes, and (colour scans) the share of its cells whose top is green (> 0.1 excess green).
  Square shape -> canopy when crown >= 0.55, or crown >= 0.2 and crown + green >= 0.75 (a green metal
  roof is smooth: no crown). Not-square shape -> kept as a building of its own shape when crown < 0.3,
  crown + green < 0.5, area >= 50 m2 and width (2 x area / perimeter) >= 4 m. Report line
  "Trees vs roofs: ...". Canopies go to the hidden "Not square (probably trees)" group.
- A small shape (< 100 m2) at least a fifth over a building 5x its size is part of it (entrance
  canopy, lift room, lean-to): dropped with the nested ones.
- Kuching: 17 canopies out, the star-shaped and curved buildings kept, 39 buildings, 11 s, 0.7 GB.
  76 M file: main building kept (crown share 0.44 at its top, square), the tree belts dropped, the
  4 entrance canopies folded in: 2 buildings, 30 s with windows, 2.1 GB (test harness, points included).
  Tested thresholds: 0.4 for square shapes dropped the main building; 0.55 alone let 3 small Kuching trees
  through - the green share catches them. Pictures `outlines_kuching.jpg`, `outlines_footprint.jpg`.

**Windows / doors** (`ccBuildingOutlines.cpp` Openings, the "taller than any opening" step):
- A patch taller than any opening is first cut at its thin links (eroded by 0.125 m, pieces grown
  back): the shadow of a ledge / string course, a drainpipe, a railing had joined a whole wall's
  windows, the garage openings and the eave line into one patch, and only its ground band was kept.
  The cut is taken only when most of the patch ends up in pieces no taller than an opening (so a
  shophouse front joined to the floors above by a broad set-back strip still goes through the band
  split, unchanged); the floors above the ground band are now split up like any other patch instead
  of being thrown away.
- Answer keys unchanged (ALL 132/152, false 15, F1 88 - the first version without the "came apart"
  check cost C one window, so the check was added). 76 M file, main building's long walls: 2 -> 23
  windows and 1 -> 5 doors (3 garage openings), and 17 -> 35 windows / 2 -> 5 doors. Whole file:
  94 windows, 19 doors. Picture `windows_footprint.jpg`. Harness `test/grid_open.cpp` runs Openings on
  a wall grid dumped by `site_test dumpb=<building>` (to /tmp/fpgrids).
- Tried and dropped: a wall "sharpness" measure (spread of the points about the wall surface per
  0.5 m square) to flag drone-photo walls - drone walls 5-18 cm, but good laser walls with windows and
  sparse side walls also 2-26 cm, so it could not tell them apart.

**Limits found** (2-core / 7 GB test box; times scale linearly):
| Step | 22.5 M (Kuching) | 76 M (biggest) | 152 M (biggest x2) |
|---|---|---|---|
| Tree classification | 10 s | 6 s (13 s with reading) | 12 s |
| Outlines + windows | 11 s | 30 s | 28 s (no intensity) |
- Memory in CloudCompare: "remove trees" makes two new clouds (trees, the rest) that together are as
  big as the original, so it needs free memory of about twice the cloud (xyz + intensity: 16 bytes a
  point -> 76 M ~ 1.2 GB, peak ~3 GB). Estimate: ~300 M points on a 16 GB PC, ~150 M on 8 GB; split
  bigger clouds into tiles. Outlines add ~0.65 GB per 76 M points; building points are copied into
  the result only up to 10 M candidate points.
- Area: the classification and outline grids are capped at 16 million cells, so above ~1 km2 at
  0.25 m the cell grows (2 x 2 km -> 0.55 m) and outlines / small trees get coarser. Tile big areas.
- Windows need ground-level scans (handheld / terrestrial / mobile). On the Kuching drone model the
  boxes on the tall buildings are guesses. Closed roller shutters flush with the wall are not found;
  a garage opening under a dark header strip comes out ~1 m too tall; stair towers give a few false
  windows (railing shadows).
- Small things above 20 m2 still outlined as buildings (a bus in a car park, kiosks) - raise
  min_area. Buildings seen only as one or two walls at the edge of a scan are not outlined.
- Drone data: there is no ground under a canopy, so removing trees leaves holes.

Files: `ccTerrainTools.h/.cpp`, `ccBuildingOutlines.cpp`, `ccAniqAIDlg.cpp`. Harness updates:
`test/site_test.cpp` (the plugin's buildings-mode flow on raw arrays: crown test, attached-shape
drop, `labels=1`, `dumpb=`), `test/grid_open.cpp`, `test/classify_test.cpp` builds as before.

## Update 47 (1 Oct 2026): fixing the limits the stress test found

Aniq: "can you fix or try to improve it?" (the limits listed after update 46). Every window change was
checked against the four answer keys first: ALL stays 132/152 found, 15 false, F1 88, box fit 0.69.

**Windows / doors** (`ccBuildingOutlines.cpp` Openings):
- Wall tone: per 0.5 m block, the 85th percentile of the wall brightness within 6 m sideways and
  1.5 m up/down (64-bin histograms, summed-area tables - the first version without them made the
  Kuching run 47 s instead of 14 s). The local mean used before is pulled down by big dark openings.
- Closed shutters / doors flush with the wall (`kShutterDark` 0.6): solid cells darker than 0.6 x
  the tone, per column the dark run up from the ground line (slat lines up to 0.25 m do not end it);
  columns with runs >= 2 m side by side (gaps <= 0.25 m), 1.5 m to maxWidth wide, 2 m to maxHeight
  tall, >= 80% of columns dark all the way, an even head (2/3 of tops within 0.3 m of the median),
  below the wall top, light wall (>= 0.8 x tone) or an opening already found on both sides.
  76 M file: all 3 closed shutters found (7.4, 7.5 and 3.9 m wide).
- Door heads: for a door empty in its lower 60%, top rows that stick out >= 0.1 m (a ledge) or are
  mostly light solid wall (>= 0.75 x tone) are cut, one dark row between them too (the shadow under
  the ledge); a dark fanlight / panel stays. Cut at most 40%, keep >= 1.8 m. Garage openings
  5.0 -> 4.5 m (true head about 4.1 m: the dark lintel underside stays in).
- `kSlotWidth` 1.1 m: a strip narrower than that and 2.5x as tall, found only by being set back (not
  dark), is not a window (stair flights, railings). 76 M file: 3 such strips gone.
- 76 M file whole: 89 windows, 22 doors (update 46: 94, 19). Picture `windows_footprint_u47.jpg`.

**Outlines** (`ccAniqAIDlg.cpp` step 8): vehicles set aside into a hidden "Vehicles (not buildings)"
group when the outline's smallest rectangle is <= 3.5 m wide and >= 2.5x as long, area <= 60 m2 and
roof (95th percentile) <= 4.5 m above the ground; `drop_vehicles: false` / "keep vehicles" lists them.
Report line "Vehicles: ...". Kuching: the bus (13.1 x 3.4 m, 3.8 m high) and a lorry (10.9 x 2.9 m)
set aside, kiosks and guard houses kept: 37 buildings. Picture `vehicles_kuching.jpg`,
`outlines_kuching_u47.jpg`. Also fixed: the hidden groups leaked when no building was left.

**Memory and area** (`ccTerrainTools` `TerrainTools::AvailableMemory()` - GlobalMemoryStatusEx on
Windows, sysconf on Linux; windows.h is included at the very end of ccTerrainTools.cpp because it
defines `near`/`far`; checked with a mingw cross-compile):
- Tree removal: the tree flags reuse the class array and the two index lists are reserved at their
  real sizes (was 2 x the cloud). When copying both parts would need more than the free memory minus
  0.5 GB, or `in_place: true` ("save memory"), the trees are moved out of the cloud itself with
  `createNewCloudFromVisibilitySelection( true, &table, nullptr, true )`: only the trees are copied,
  the original becomes "<name> without trees" in place (the file on disk is unchanged; the report says
  so). Not done for a mesh's vertices or a locked cloud. Not run here (no CloudCompare runtime in the
  test box) - built against the CC 2.14 headers; check it once on a big cloud.
- Grid cap `maxGridCells()`: 16 M cells, or free memory / 200 bytes, up to 64 M (outline tool and
  classification). With 8 GB free a 2 x 2 km area gets 0.4 m cells instead of 0.55 m.
- Not changed: the classifier's shape cube stays 2 x the grid cell; tying it to the point density
  instead would grow its hash map several times on big airborne areas.

## Update 48 (1 Oct 2026): tested on public scans from other places

Aniq: "can you try test different dataset that u can find in google?" Only GitHub is reachable from
the test box, so the public samples there were used (research tests only, nothing shipped):
| Name | Where from | Points | Kind | Labels |
|---|---|---|---|---|
| Zurich | LAStools repo `data/zurich.laz` | 657 k, 100 x 100 m, 65 /m2 | city airborne, intensity | ground, veg, building, low noise, overlap (12) |
| IGN toy | IGNF/myria3d `tests/data/toy_dataset_src` | 116 k, 100 x 100 m, 11 /m2 | France Lidar HD, RGB (Licence Ouverte) | ground, veg, building |
| IGN buildings | IGNF/myria3d `tests/data/las_subset_buildings` | 394 k, 165 x 190 m, 12 /m2 | same | ground, building |
| house | LAStools `data/house.laz` | 57 k, 42 x 42 m | steep site | ground, high veg, building |
| Toronto | LAStools `data/TO_core_last_zoom.laz` | 213 k, 250 x 250 m, 3 /m2 | downtown towers | none |
| Madison | opengeos/data `lidar/madison.laz` (US survey feet) | 4.9 M, 1.5 x 1.5 km, 2 /m2 | suburbs, lakes | ground, custom classes |
| Autzen | PDAL sample (as before) | 10.6 M | | ground, high veg, building, 0 = stadium etc. |
Pipeline as the plugin: CSF (2 m, 0.5, rigidness 2) -> `dtmc` (raised ground, robust 1 m grid) ->
`/tmp/above3.py` (spike removal like `removeDtmSpikes`, Delaunay fill) -> `classify_test`, `site_test`.
Prep script `/tmp/prep.py` (laspy), scorers `/tmp/score2.py` (classes), `/tmp/outline_score.py`
(outline area against the class-6 footprint at 0.5 m).

**Ground: reflections far below the ground** (`TerrainTools::DeepPoints`, `deepNoiseMask`): Zurich has
~200 points 7-40 m under the ground (ghost copies of buildings in glass/water). CSF's cloth fell into
them and lost a whole courtyard block: the ground model was more than 2 m off on 25% of the ground.
Now, per 2 m column the lowest point; a point more than 5 m below the 16th lowest of those within 11 m
(11 x 11 columns, needs 32 columns) is left out of CSF - in `csfGround` (DSM to DTM, report line
"Reflections: ...") and `groundGridFor` (classification, outlines; noted in the ground source). Zurich:
2 m errors 25% -> 0.5%. Flags no ground point on Autzen, Topography, MixedConifer, IGN, house; 3 of
2.1 M on Madison, 11 of 7389 on Megaplot (sparse forest - the first version with the 25th percentile
in 7 m flagged 381 there, and roofs between Kuching towers). Kuching: 6,293 flagged, checked - drone
artefacts under the ground and inside the DUN. Only used when the file has no ground class (with one,
the plugin takes the file's ground).

**Tree removal**: grey roof edges in colour scans (`kGreyRoof` 0.03): a scattered point near the top of
a building cell that is not even slightly green (excess green < 0.03) is building - eaves, gutters,
dormers at 0.8 m cubes. IGN buildings: building points lost 2.2% -> 1.2%; Autzen 1.19% -> 0.86% with
trees 87.0% -> 86.8%. (Smaller cubes, 1.0 or 1.5 x the cell, fixed IGN but cost Autzen 12-39 points of
tree removal - not taken.) Results now: Zurich all vegetation 46% -> 62% removed (u45 vs now; 97% of
what is removed is vegetation; low veg (class 3) is mostly left as "other"), IGN toy trees 92% -> 98%
and building loss 7.5% -> 3.9% (the rest is green-coloured roof edges: the colouring put tree colours
on them), house trees 36% -> 93% (but CSF fails on that steep 42 m tile: 22% of ground taken as veg).

**Outlines** (`ccAniqAIDlg.cpp` 6a, 6c; `BuildingOutlines::RectangulateSmall`):
- Small trees in sparse airborne scans: a shape under 100 m2 with crown share >= 0.3 at its top and
  6-40 m high is canopy (Autzen: trees outlined as buildings 29 -> 9, real buildings outlined 56 -> 56;
  small Autzen buildings have crown <= 0.28; Kuching kiosks are 3-4 m high and stay).
- Sparse scans (cells >= 0.5 m): right-angled buildings under 600 m2 filling >= 80% of a rectangle
  (70% when a fifth of the outline is on the slant: the envelope's cut corners) are drawn as that
  rectangle, on the area-weighted direction of the buildings within 60 m unless their own smallest
  rectangle fits >= 0.05 better (`rectangles: false` keeps the traced shape). Madison: 272 houses.
  Dense data (0.25-0.45 m cells) is left alone: there it lowered IoU by 1-4 points.
- Outline scores (area vs the labelled buildings): Zurich found 4/4, IoU 72%; IGN toy 6/6, 85%; IGN
  buildings 10/12, 64%; Autzen 46/52 (the "false" ones are mostly the stadium and other class-0
  structures, 1 bridge). Pictures `zurich_ground_u47_vs_u48.jpg`, `madison_houses_u47_vs_u48.jpg`,
  `outlines_new_datasets.jpg`.
- Known: a bridge deck is outlined as a building (Autzen); towers on podiums give overlapping outlines
  (split by height, Toronto); CSF on very steep small tiles (house) needs "steep slope"; no public
  ground-level facade scan was reachable, so windows were not re-tested.
Window answer keys unchanged (132/152, 15 false). Kuching and the 76 M file give the same outlines.

## Update 49 (1 Oct 2026): floor plans, comparing two scans, tiles and batches

Aniq asked what else could go in the assistant and said "i want your pick". The pick was: 1) tile-by-tile
and folder processing, because it fixes the size limit James asked about; 2) floor plans, because the
indoor data to test with was already there; 3) comparing two scans, because clients understand it at once.

**New code**: `ccSurveyTools.h/.cpp`, namespace `SurveyTools`, pure C++ and testable on its own. It is
added to both `qAniqAI/CMakeLists.txt` and `qDsmToDtm/CMakeLists.txt` (qDsmToDtm compiles
ccAniqAIDlg.cpp too, so without it the link fails). The operations are at the end of `ccAniqAIDlg.cpp`:
`opFloorPlan`, `opCompareScans`, `opSplitTiles`, `opBatch`, `runStepOnCloud`. A generic R12 DXF writer,
`writeLinesDxf`, takes lines and texts on named layers. `collectPolylinesForDxf` gets each line's layer
from the polyline's `dxf_layer` metadata, or from its name with the numbers taken out.

**Floor plans** (`floor_plan`):
- **How the floors are found.** `LevelFinder` uses 0.5 m columns and 5 cm height bins, thinned to about
  4 M points. A height counts as a floor where at least 30 m2 of columns have a thin horizontal surface
  (`near*10 >= 6*wide`) and where it stands out at least 1.8 times above the median within ±1.5 m.
  When two slabs are within 1 m of each other, the upper one is kept.
- **How the walls are found.** `PlanBuilder` cuts a 20 cm slice 1.2 m above the floor and finds the
  main direction from histogram sharpness. On a rotated 5 cm grid it takes straight runs, which must be
  at least 60% filled, open on one side and supported. Near-duplicate runs within ±2 lines are merged,
  and collinear runs are joined.
- **Doors and windows.** A gap of 0.6–5 m between two runs, each at least 1 m long, is an opening. It
  is a window when the low slice (0.15–0.5 m above the floor) has points under it, otherwise a door.
  Walls shorter than 1.5 m that touch no long wall are dropped.
- **Options:** `levels` (`all`, a number, a list, `top` or `ground`), `floor_z` (number or string),
  `cut_height`, `cut_thickness`, `min_wall`, `min_opening`, `max_opening`, `openings`, `show_cut`, and
  `save_as` (`dxf` with layers `L<n>_WALLS`, `L<n>_DOORS`, `L<n>_WINDOWS` and a `L<n>_LABEL` text, or `csv`).
- **In the tree:** one group per level, with Walls, Doors and Windows as 2-point polylines (white,
  orange, blue) and the hidden slice cloud the walls were taken from. Only the first level with walls is
  shown, and the scan is hidden.
- **Results on the 76 M indoor file:** 10 s for 5 levels. Level 1: 982 m of wall, 21 doors, 16 windows.
  Level 4 (offices): 689 m, 23 doors, 6 windows. The results are the same with the coordinates in cm
  (unit 100). Picture: `floorplan_u49.jpg`.
- Test harness: `test/plan/plan_test.cpp`, run as `plan_test xyz.f32 out.txt [cut=] [band=] [level=] [unit=]`.

**Compare two scans** (`compare`, also `change_detection`):
- **Which scan is earlier.** Two selected clouds. The earlier one is `before` (or `reference`) when
  given. Otherwise it is the one with the older date in its name (2023, 2023-05, 20230514), then one
  whose name has before/old/lama, or new/baru, as a separate word (underscores count as separators).
  Failing all that, it is the first one selected, and the report says how to swap.
- **How changes are found.** `ChangeFinder` takes the highest point per cell of each scan on one grid
  (0.5 m by default; the cell grows if the grid would not fit in memory), over the overlap of the two
  scans only. The overall height shift is the median difference where the change is under 1 m, and it
  is removed unless `align` is false. Noise is 1.4826 × MAD, and the threshold is max(0.3 m, 4 × noise).
  Changed cells are kept only when a 2 × 2 block of the same sign holds them (opening), then grouped as
  8-connected regions. Regions under `min_area` (2 m2) are dropped.
- **Kind of each change.** Roughness is measured on the inside cells of each region:
  - vehicle: raised, at most 25 m2, mean rise 1–4 m, roughness under 0.12;
  - mean change of 2 m or more: new or removed structure when roughness is under 0.12, otherwise
    vegetation grown or cut;
  - roughness of 0.25 or more: vegetation;
  - otherwise: ground raised or lowered.
- **When the scans are far apart in height.** If under 20% of the overlap is within 1 m (another height
  datum, or the scans are not registered), it stops and says to align them first. Before this check
  was added, the result said "nothing changed".
- **Output.** A height change map (mesh with a "Change (m)" field: Blue>White>Red, symmetric, white
  under the threshold), an outline per change named "Change N: kind, area, volume (mean)" with DXF
  layers `CHANGE_<KIND>`, and a "Change (m)" field on the later scan (only if memory allows). Both scans
  are hidden. `save_as` is `csv` or `dxf` (the DXF has labels).
- **Test pair:** made from Kuching with five known changes, then shifted 5 cm and given 2 cm of noise.
  All five were found with the right kind, with a shift of 0.050 and noise of 0.021. Units in mm give
  the same result. Picture: `compare_u49.jpg`. No real two-date public pair could be downloaded from the
  test box (the Autzen 2023 file is LFS and was blocked), so try it on real repeat surveys first.

**Tiles** (`split_tiles`): tiles of `tile_size` m (by default, about 20 M points per tile, rounded to
25 m) on round real-world coordinates, named `<cloud>_E<x>_N<y>`. Optional `overlap`, capped at the tile
size. `format` is laz, las or bin (laz falls back to las, then bin). A folder dialog asks where to save.
The points are sorted once by tile (4 bytes per point), and `partialClone(..., false)` is used so that
the clouds' children are not copied.

**Batches** (`batch`):
- **Two sources.** `source: "folder"` asks for a folder, opens one LAS, LAZ, E57, PLY, BIN, PTS or XYZ
  file at a time (`loadFile` silent) and writes to `<folder>/Results yyyy-MM-dd HHmm`.
  `source: "tiles"` works through the selected cloud tile by tile (`tile_size`, about 15 M points per
  tile by default) with `overlap` (20 m by default) and asks for an output folder.
- **Steps.** Each step runs through `runStepOnCloud`. Allowed: building_outlines, footprints,
  floor_plan, filter_trees, classify, clean_noise, ground_filter, dsm_to_dtm, subsample. `save_as`,
  `save_grid` and `save` are taken out of the steps.
- **Steps feed into each other.** After clean_noise (remove mode), filter_trees or subsample, the next
  step works on the one cloud that step shows. When a file or tile already has fewer points than
  `count`, subsample does nothing.
- **What is saved:**
  - every new shown cloud, and any cloud placed directly in a result group: `cloud_format`, LAZ by default;
  - shown meshes, as PLY;
  - shown lines, plus every line with `dxf_layer`, in one DXF per job and one "all lines" DXF (`combine`);
  - the input cloud as "processed" if a step reclassified it or changed its fields or point count.
- **Tiles are cut back.** Clouds are cropped to the tile's own square, and lines are kept only when
  their centre is inside it. Meshes keep the overlap. A building reaching more than the overlap past the
  tile edge can come out as two partial outlines.
- **Output names.** Names that would clash get " (2)" and so on.
- **E57 files.** The scans in one E57 are joined with `append(..., ignoreChildren)` when their shift
  and scale match; the others are left out and noted. For BIN, only the largest cloud is used.
- **During the run.** Everything is removed from the tree after each job. The progress window is
  application-modal, so the tree cannot be edited mid-batch. A `std::bad_alloc` in a step fails only
  that job. A `bad_alloc` in the four new operations, even outside a batch, becomes an error message
  instead of a crash.

**Phrases recognised without Gemini** (in `onAsk`, before the outline phrases):
- `localBatchAction`: "for every file in a folder", "all the las files in the folder", "batch",
  "tile by tile", "too big"; the step comes from the words in `batchStepFrom`.
- "split into 100 m tiles".
- `localCompareAction`: "what changed", "compare the two scans", "change detection", "before and after",
  "apa yang berubah". Volume and cut-and-fill phrases are excluded.
- `localFloorPlanAction`: "floor plan", "floorplan", "pelan lantai", "as built plan", "floor plan of
  level 2" or "2nd floor plan", "walls only", "save as dxf/csv".

"floor plan" no longer goes to the building outlines ("layout plan" and "site plan" still do). The
prompt documents the 4 operations, and there are 18 new teaching examples.

**Checks:**
- Syntax: g++ on the full plugin with and without Poisson, plus mingw on the pure files.
- Phrase test: `test/phrases/phr.cpp`, 31 phrases.
- An independent review of the new code found the issues fixed here: partialClone copying children
  and a 4 GB lookup table per tile, the classification result not saved when the field already existed,
  steps not chained, the cut and low bands of the floor plan, unsafe merging, an uncropped save after a
  failure, and the datum check.
- `ccBuildingOutlines`, `ccTerrainTools` and `ccModelTools` are unchanged since update 48, so the
  outline, window and DTM results are as before (window answer keys 132/152, 15 false).

**Not tested in the real application** (there is no CloudCompare build here), so watch for these:
- the first batch on real files, especially the LAS writer's behaviour with `alwaysDisplaySaveDialog = false`;
- the E57 merge;
- the colour scale on the change map.

**Known limits:**
- Floor plans need Z up, and floors of at least 30 m2. Curved walls come out as short pieces or not at all.
- Compare uses the top surface only, so a change under a roof or under trees is not seen.
- A batch on tiles still needs the whole cloud loaded once; it removes the processing limit, not the
  file-loading limit.

## Update 50 (1 Oct 2026): update 49 run for real, rooms, real two-date data

Aniq asked "anything u can improve ??".

**A real CloudCompare core to test in** (`/home/claude/rt`):
- **What it is.** CCCoreLib, qCC_db (with `stub/ccShader.h` standing in for CCFbo), qCC_io's
  FileIOFilter and BinFilter, and the whole plugin dialog. They run with `QT_QPA_PLATFORM=offscreen`
  behind a stub `ccMainAppInterface` in `main.cpp`. It links with `--unresolved-symbols=ignore-all`,
  which is fine as long as no GL code is called.
- **Dialogs are answered automatically.** File dialogs are filled from a queue (`g_answers`), and
  message boxes get their default button.
- **Test data.** The f32 test files are loaded as real-world coordinates (500000 / 170000), stored with
  a global shift; the later scan has another shift on purpose.
- **Tests.** Run `./build/rt <test>` with one of: `floor`, `compare`, `datum` (the later scan 5 m
  higher), `ahk`, `tiles`, `checktiles` (reloads every tile and checks point count and bounds),
  `fullout`, `batchtiles [size] [overlap]`, `batchfolder`, `inspect <file>`.
- **Build:** `cd rt/build && make -j3` takes about 3 minutes from scratch.

**Fixes found by running it:**
- **Checking files.** The outline operation wrote a checking grid file to Documents for every tile or
  file of a batch. Batches now pass `keep_grid: false`.
- **Empty tiles.** A tile with no building counted as a failure. "Nothing found" errors (no building or
  footprint, nothing above the ground, none squarable, no floor or walls) now end that job as
  "nothing found" and keep whatever the earlier steps made.
- **Tile edges.**
  - *The problem:* outlines were kept by their own centre, so a building cut at the overlap edge came
    out twice, once partial and once whole. That gave 3,171 m2 of tile outlines lying on top of each
    other (100 m tiles, 20 m overlap).
  - *The fix:* a line now goes by its owner, the outermost polyline it hangs under, so a building's
    true edge and windows go with its outline. It is kept when the owner's middle is in the tile's own
    square and the owner does not run into a cut edge (within 1.5 m). Pieces cut in every tile are added
    to the all-lines DXF only where nothing whole covers them, and the report counts them.
  - *Default overlap:* now max(20 m, a quarter of the tile).
  - *Result on Kuching:* with 200 m tiles and 50 m overlap, the overlap between outlines is 425 m2,
    the same as one full-cloud run (440). IoU with the full-cloud run is 0.91; the differences come from
    each tile having its own ground and tree context.
- **Batch output.**
  - Classify in a batch defaults to `split: false`, so you get one classified cloud, not a file per class.
  - A cloud that the next cleaning step replaces is not saved.
  - File names no longer repeat the tile or file name ("tile - tile - cleaned" became "tile - cleaned").
  - Before these changes it was 149 files for 16 tiles; now it is 44.
- **Big height offsets.**
  - *The problem:* the offset between the scans used to be the median of cells within 1 m. With a 5 m
    datum offset, that picked up the wrong cells.
  - *The fix:* it is now the median of all the differences first, then refined within 1 m of it. A 5 m
    offset (ellipsoid against MSL) gives the same 7 changes and says so.
  - Offsets of 10–50 cm get a hint: if the scans were tied to the same control, ask again with
    `align: false`.

**Floor plans** (`SurveyTools::TidyPlan`, `SurveyTools::FindRooms`):
- **Joined corners.** A wall end within 45 cm of a wall across it is taken to that wall's line. If the
  other wall ends short of it, it is extended too, which makes an L corner. Pieces of one wall that now
  meet are joined. On the 76 M scan, wall ends that meet a wall went from 142 to 434 of 874 on level 1,
  and from 100 to 285 of 534 on level 4. Ends stopping 5–45 cm short went from 252 to 7.
- **Rooms.**
  - *How they are found:* walls, doors and windows are drawn on a 10 cm grid, 20 cm thick on each side,
    which closes gaps up to about 30–40 cm. For the rooms only (not drawn), pieces of one line up to
    1.5 m apart are joined, and a wall end up to 1.2 m short of a wall across it is extended. The outside
    is flood-filled from the border, and what is left (2–2000 m2) is a room, grown back by 20 cm to the
    wall faces.
  - *Label:* each room is labelled at the point furthest from its edge.
  - *Results:* level 4 has 18 rooms (219 m2), the offices being 16–17 m2. Level 1 has 13 rooms. Only
    rooms closed all round are found; open halls and rooms with unscanned walls are not.
  - *Output:* a green "Rooms (N, A m2)" group per level, `L<n>_ROOMS` and `L<n>_ROOM_LABELS` ("R3 16.5 m2")
    in the DXF, and `room` rows in the CSV. `rooms: false` turns them off. Picture: `floorplan_rooms_u50.jpg`.

**Compare on real data.**
- **The data:** the py4dgeo test data could be downloaded through GitHub releases
  (`release-assets.githubusercontent.com` works). It has a real rock-glacier ULS pair, AHK 2017/2018,
  1.2 M points each over 37 × 36 m, licensed CC BY 4.0 (Winiwarter et al. 2021, heiDATA
  doi:10.11588/data/XHYB10). It also has a simulated Trier pair with no licence stated, so it is used
  for numbers only.
- **The problem:** the AHK surface moves everywhere, so the noise came out as 41 cm, the threshold as
  1.66 m, and nothing was found.
- **The fix:** noise is now the cell-to-cell part, |d − median of the 3 × 3 cells around it|, which
  gives 13 cm and a 0.53 m threshold. That finds 10 lobes of 2–27 m2 that match the visible pattern.
  Kuching and Trier are unchanged.
- **New report lines.**
  - "Whole compared area, cell by cell": the % of cells that rose or sank by the threshold, their
    volumes, and the net of everything.
  - When the raw spread is more than 0.1 m and more than twice the noise, a note says the surface moved
    broadly (settlement, a landslide, a rock glacier) or the scans are tilted, and that the map shows it.
- **Accessor:** `ChangeFinder::spread()`. Picture: `compare_real_u50.jpg`, with the CC BY credit.
- **Known:** the kinds use construction words ("ground raised (fill, stockpile)") even for natural
  ground. Thin removed objects one cell wide (a fence) are dropped by the 2 × 2 opening.

**Checks:**
- Syntax: g++ with and without Poisson, plus mingw on `ccSurveyTools`.
- The harness ran floor, compare, datum, ahk, tiles plus checktiles, batchtiles and batchfolder, all OK.
- `ccBuildingOutlines`, `ccTerrainTools` and `ccModelTools` are unchanged.

## Update 51 (2 Oct 2026): a better rasterize

Aniq asked "can you improve the rasterize?". `opRasterize` was rewritten (same place in `ccAniqAIDlg.cpp`).

**What changed:**
- **Grid.**
  - The grid sits on round real-world coordinates (the origin is floor(min / cell) × cell), so rasters
    of neighbouring files and tiles line up.
  - `cell_size` left out is chosen from the point spacing over the covered area: 1.2 × spacing with
    colours, 1.6 × without, rounded to 2, 2.5, 5, 10, 15, 20, 25… cm.
- **Two passes over the points.**
  - Pass 1 keeps the highest and lowest point and the count per cell (float arrays), plus the class of
    the extreme point.
  - Pass 2 takes the colours (and field values) only from points within the "surface band" of the
    cell's top: max(0.15, min(1, 0.5 × cell + 0.1)) m below it, or above the lowest point for min.
    The old way averaged every point in the cell, which mixed roof edges with the ground and wall colours.
- **Statistics.** `max` (DSM), `min`, `mean`, `range`, `count` (points per m²), `height` (height above
  the ground, a canopy height model, from `groundGridFor` Auto), `intensity`, `classification`, or
  `field` with any scalar field. Class fields take the class of the highest point; other fields take
  the band mean.
- **Fill.**
  - `small` is now the default: an empty cell with data on at least 4 of its 8 neighbours is filled,
    3 passes; edges don't grow.
  - `interpolate` is now our own, with no CGAL needed (it used to fall back to nearest on builds
    without CGAL). An empty cell with data in at least 6 of 8 directions within `max_gap` (10 m by
    default) gets the inverse-distance mean of the nearest data in each direction; colours and the
    surface are blended the same way, and classes take the nearest. The outside of the data stays empty.
    Rasters over 30 M cells fall back to `small`.
  - `nearest` fills every cell, as before.
- **Files.**
  - **GeoTIFF** (`writeGeoTiff`, no GDAL needed): Deflate strips via `qCompress` without its 4-byte
    length, a float32 band with GDAL_NODATA −9999, and ModelPixelScale, ModelTiepoint and the
    GeoKeyDirectory, with EPSG from `epsg` (codes 4000–4999 are treated as geographic). With colours,
    an RGBA ortho GeoTIFF is written too.
  - **ASC** is written row by row (`writeAscRows`).
  - **PNG** keeps its world file. Value rasters use a blue–green–yellow–red ramp stretched over the
    2–98 % of values; intensity is grey and classes use the ASPRS colours.
  - Names: `<cloud>_<dsm|chm|count|range|intensity|classification|min|mean>_<cell>m.ext`, and
    `_ortho_` for the pictures.
- **Size.** Up to 16 M cells, the raster goes into the 3D view (points and surface; value rasters get
  their field shown with the same stretch). Beyond that it goes straight to the files, up to
  min(400 M, free memory / 48) cells. Without `save_as` it says to ask for tif, png or asc.
- **Batches.**
  - `rasterize` (also `raster`, `grid`) is a batch step and keeps its `save_as`; GeoTIFF is the default.
  - While the steps run, `m_batchOutputFolder`, `m_batchJobName` and `m_batchFiles` (header members)
    send the files to the results folder with no dialogs.
  - In tiles mode, `m_rasterClip` clips each tile's raster to the tile's own square.
  - "Nothing of the cloud in this tile" and "Almost no cells have a point" count as nothing found.

**Phrases:**
- `localRasterizeAction` handles tif/geotiff/gis, `epsg 3376`, "canopy height model", chm, ndsm,
  "intensity image", "density map", "classification map", "no fill" and "fill the holes".
- `batchStepFrom` recognises raster words, e.g. "rasterize every file in the folder to geotiff".
- `localClassifyAction` no longer takes "classification map".
- There are 7 new teaching examples, and `rasterize` alone now uses the automatic cell size.

**Tests** (in the real-core harness, `rt kch <json>` for the Kuching drone scan with RGB and classes,
`rt run <file.bin> <json>`):
- **Kuching ortho.** Automatic cell 0.1 m (spacing 6 cm), 4730 × 4630 cells, 11 s, 1.6 GB peak.
  GDAL (rasterio) reads both GeoTIFFs with EPSG:3376, the right transform, nodata and deflate.
  The ASC matches the tif within 0.5 mm. Of 200,000 random points, none lies above its DSM cell.
- **5 cm.** 9459 × 9259 = 87.6 M cells went straight to files in 22 s, 3.8 GB peak. The old limit
  was 25 M cells.
- **Tiles.** 200 m tiles mosaic into exactly the full raster's grid: 99.994 % of cells are identical
  and the others are pinholes at tile edges.
- **Other paths.** Class, canopy height, density and intensity (the ground scan), plus a folder batch
  of 16 files (tif and png): all OK.
- **Regression.** Compare and the outline batch still pass.
- **Pictures:** `ortho_u51.jpg` (before and after, a 10 cm close-up) and `raster_kinds_u51.jpg`.

## Update 52 (2 Oct 2026): full outline checked on 5 datasets

Aniq asked to run "outline everything" on 5 datasets to check it is OK. Each run used
`{"operation": "building_outlines", "mode": "buildings", "all_sides": true, "windows": true, "save_as": "dxf"}`
in the real-core harness (`rt kch`, `rt run <bin>`, and `rt xyz <xyz.f32> <rgb|-> <base x> <base y> <name> <json>`).

Datasets:
1. **Kuching drone**, 22.5 M points, RGB, classes.
2. **Sample-Layout ground/mobile scan**, 18.6 M points, RGB and intensity (walls, no roofs).
3. **BUILDING_ROOF_3D.bin**: one building cut out of the Kuching CBD, 4.2 M points. Note that
   `rt run` segfaults loading this file in the harness (it has LAS metadata), so it was converted
   with `read_bin.py`. That crash is in the harness, not the plugin.
4. **Autzen** (public airborne), 10.6 M points.
5. **The 76 M points file** (no colour).

**Problems found and fixed** (all in `ccAniqAIDlg.cpp`):
- **Different results on every run.** The ground for outlines, and in `groundGridFor` (used by
  classify, tree removal and canopy height), was built with CSF on a *random* 5 M sample
  (`subsampleCloudRandomly`). So the same file gave different buildings each time; the 76 M file gave
  5 buildings one run and 2 the next. `evenSample()` now takes every n-th point (by fractions). Two runs
  of all 5 datasets gave identical DXFs.
- **The DUN in Kuching was missing.** It is the largest, star-shaped building. With the buildings
  taken from LAS class 6, the crown test is skipped, so a shape that could not be squared went to
  "Not square (probably trees)". Now, when the class says building, such shapes (at least 20 m² and
  3 m wide) are kept with their own shape. A report line says so: "Own shapes: 7 buildings…".
  Kuching went from 37 buildings / 14,949 m² to 44 buildings / 21,679 m².
- **Walls and fences.** Shapes under 3 m wide (bounding rectangle of the grid outline), at least six
  times as long and at most 6 m high now go to a hidden "Walls and fences (not buildings)" group
  (`drop_thin`: false keeps them). The height limit matters: a 34 m tower cut by the edge of the
  Kuching scan shows as a 30.7 × 2.5 m strip, with 112 windows on its front, and must stay. None of
  the 5 datasets hit this rule in the end.

**Final results** (pictures: `outline_check_1..5_*.jpg`):

| Dataset | Buildings | Windows / doors | Time | Peak memory |
|---|---|---|---|---|
| Kuching | 44 | 928 / 119 | 12 s | 1.3 GB |
| Layout | 7 | 111 / 25 | 9 s | 1.2 GB |
| Roof | 3 | 68 / 48 | 3 s | 0.3 GB |
| Autzen | 102 | 3 / 1 | 41 s | 0.6 GB |
| 76 M | 4 | 66 / 21 | 20 s | 2.0 GB |

**Known, not fixed:**
- **Kuching B19 "0.1 m" high.** The file classes the deck around it as ground (class 2 at 10.6 m),
  so the height is wrong.
- **Roof crop.** A 31 m² tree patch at a corner counts as a building. The crown test needs ground,
  and this crop has only 2.3 %.
- **Autzen.** The bridge is outlined as a building, and thin stadium stand strips (2.5 m wide, 9–24 m
  high) are kept. On an airborne scan, windows mean nothing.
- **Layout.** B6's outline leans more than the building, and the open sheds and canopies are not
  outlined.

## Update 53 (2 Oct 2026): every function on 15 datasets

Aniq asked to test everything in the assistant on 15 datasets to find the problems that can happen.

**How it was tested.** A `suite` mode in the real-core harness (`/home/claude/rt/main.cpp`) runs a plan of
steps (`run` an action, `ask` a typed phrase, `undo`, `redo`, `menu` = the DSM to DTM menu path, `select`)
on one dataset, a fresh process per test, with dialog answers fed in. `suite/run_suite.py` holds the
datasets and about 50 tests per dataset (every operation and its options, saves, cancels, undo/redo
checks with a hash of points, colours and fields), plus edge cases, a "nothing selected" set, bad
parameters, 88 typed phrases and a cloud name full of `: / * ? < > | "` and Chinese characters.
`summarise.py` and `matrix.py` make the table and `test_matrix_u53.png`.

**Datasets (15)**:
- Kuching drone, 22.5 M points (RGB, classes).
- Kuching 2024/2025 pair, 2 × 15.8 M points, in different local frames.
- Sample-Layout BIN, 18.6 M points.
- The 76 M points indoor/TLS file.
- Building roof drone, 4.2 M points.
- Autzen aerial, 10.7 M points.
- Madison 1.5 km tile, 4.9 M points (sparse).
- IGN Lidar HD toy and IGN buildings.
- Zurich, Toronto downtown, single house.
- Mixed conifer forest.
- AHK rock glacier 2017/2018 pair.
- Trier rock-face simulation pair (numbers only).

Also edge clouds: 441 points, a flat grid, 1 point, a line, and a block with 3 points 3–10 km away.

**Result:**
- 1,192 test runs, no crash.
- 1 time-out: SOR on the 18.6 M Layout scan, running on one core in the harness. CCCoreLib there has no
  parallel build.
- Every other failure is a clear refusal that is right for the data, or a part the harness does not have
  (LAS writer, Poisson, 3D view).

Times and peak memory in the harness (2 cores, 7 GB):

| Job | Kuching 22.5 M | Layout 18.6 M | Autzen 10.7 M | 76 M file |
|---|---|---|---|---|
| Building outlines + save | 8 s, 1.2 GB | 5 s, 1.1 GB | 6 s, 0.6 GB | 13 s, 1.6 GB |
| Outlines all sides + windows | 14 s, 1.2 GB | 8 s, 1.2 GB | 7 s, 0.6 GB | 23 s, 2.2 GB |
| DTM + contours + ASC | 4 s, 1.3 GB | 6 s, 1.5 GB | 5 s, 0.8 GB | 20 s, 3.3 GB |
| CSF ground filter | 12 s, 1.6 GB | 4 s, 1.6 GB | 70 s, 0.9 GB | 13 s, 3.7 GB |
| Classify | 27 s, 1.5 GB | 13 s, 1.5 GB | 30 s, 0.8 GB | 35 s, 1.6 GB |
| Remove trees | 24 s, 1.4 GB | 12 s, 1.4 GB | 30 s, 0.8 GB | 36 s, 3.0 GB |
| Clean noise (auto) | 18 s, 1.3 GB | 16 s, 1.4 GB | 21 s, 0.7 GB | 49 s, 3.0 GB |
| Noise with SOR | 64 s, 1.2 GB | > 25 min | 45 s, 0.6 GB | 13 min, 3.0 GB |
| Rasterize GeoTIFF + PNG | 4 s, 0.9 GB | 3 s, 1.0 GB | 11 s, 0.9 GB | 6 s, 1.3 GB |
| Slice (2 cuts) | 7 s, 2.0 GB | 6 s, 2.1 GB | 3 s, 1.0 GB | 18 s, 4.0 GB |

**Problems found and fixed** (all in `ccAniqAIDlg.cpp`; no header change):
1. **Far stray points froze jobs.**
   - Three points 3–10 km away made outlines and CSF build a cloth over 8 × 5 km. It ran 7+ minutes at
     2.5 GB and never finished. DTM, volume and terrain refused ("8001 × 5001 cells").
   - Now `FindStrayPoints` finds tiny groups beyond a wide empty gap:
     - beside the scan (X, Y): ≤ 0.1 % of points past max(250 m, the width of the rest);
     - above or below it (Z): ≤ 0.01 % past max(250 m, twice the height range).
   - Towers and cranes are continuous, so they are never cut.
   - `SetAsideStrayPoints` moves them into a hidden "Stray points of …" cloud before every gridding job
     (outlines, DTM, volume, CSF, classify, noise, terrain, trees, rasterize, model, floor plan, compare,
     tiles, a batch by tiles, slice from the lowest point, set_class by height). The report says so.
   - Undo puts them back. A failed job puts them back at once.
   - Clouds a mesh or a label uses by point number are left alone, with a note.
   - Footprints on that cloud: 0.2 s.
2. **Undo after "remove trees in place" lost the trees.**
   - In-place mode turns on by itself when a copy does not fit in memory.
   - Undo now merges the trees back exactly where they were (`mergeBackInOrder`, 1 bit per point),
     and Redo cuts them again (`cutAgain`).
   - Undo/Redo chains of five steps (classify, trees in place, colour, set_class, slice) come back
     bit-identical: points, colours and fields.
   - The undo step also keeps the content snapshot, so classes come back too.
3. **Undo of a step whose clouds were changed outside the assistant** no longer sticks or corrupts. It
   says so and drops that step (`UndoResult::Stale`). Out of memory keeps the step (`NoMemory`).
4. **Outline check grids filled Documents.**
   - One file per run, up to 93 MB each; 707 MB after 47 runs here.
   - Now only the 3 newest are kept, and none over 150 MB.
5. **Compare took "epoch 1" as the earlier scan of "epoch 0 / epoch 1"** (and "t1" as later), so every
   sign came out reversed. Now names that differ in one number put the lower first (`numberOrderInNames`).
6. **Compare on cliffs.** When over 25 % of the area is steeper than 60° (Trier rock face: 32 %), the
   report says 2.5D differences there are rough and points to C2C / M3C2.
7. **Overlapping squared outlines.**
   - Toronto had 7 pairs overlapping, up to 50 % of a building.
   - The outline whose squared shape covers the other building's cells (blamed by the label grid) goes
     back to its true edge, with area and perimeter recomputed. A report line says so.
   - Toronto now has 4 slivers of at most 2.8 %.
8. **DSM to DTM ignored the file's ground class.**
   - It always ran CSF. On the House tile, CSF found only 75 % of the ground: RMSE 0.39 m against the
     file's class 2.
   - Now `source` "auto" uses class 2 when it is at least 2 % of the points. "csf", any CSF setting, a
     scene, and the DSM to DTM menu still run CSF.
   - DTM against the files' ground class: RMSE 4–12 cm on IGN, Zurich and the forest.
9. **"rasterize the classification" ran classify** and overwrote the classes. Now it makes a class map.
10. **Offline phrases (no API key)**: keep only the buildings, ground only, remove the ground, remove the water,
    reclassify low vegetation to unclassified, change the buildings to ground, set / classify the points inside
    the selected outline(s) to class 6 / as buildings, point size 4, subsample to 50000 points, thin out to 20
    thousand points, colour by height, move it to the origin, contour 0.5 m, keep a slice at 1.2 m 5 cm thick,
    volume against 10 m (`localEverydayAction`, `classesNamed`). The reviewer's 19 trap phrases ("reduce the
    noise using 6 neighbours", "volume change from 2019 to 2024", "crop the cloud inside the selected polygon
    to 5"...) are not caught and go to Gemini.
11. **rasterize `statistic: field`** was refused although documented; it now works. An unknown statistic
    names all the choices.
12. **set_class "inside the selected outline"**:
    - With only the outlines or their group selected, it now uses the scan they came from.
    - Never "Building points" or the polylines' vertices.
    - It also handles names with " - " ("Layout - LAS") and a file's own CAD polylines.
13. **A mesh selected for a points job** now gets a clear message (sample points first).
14. **Plain "rasterize" on a big drone survey** failed (21.9 M cells at 0.1 m). It now takes the finest size
    the 3D view holds (0.15 m for Kuching) and says how to get the full detail (save as tif).
15. **SOR had no progress and no Stop** (13 min on the 76 M file here). It now has a progress dialog with Stop.
16. **Floor plan on an outdoor scan** "found" floors. A note now says there is no ceiling (under 25 % of
    a floor covered 2–8 m above).
17. **Cancelled save dialogs**:
    - Outlines, DTM, terrain, raster, floor plan, compare and cloud saves said nothing; the report now has
      a "Not saved…" line.
    - "Grid too big" messages now name the cell size that fits.
    - Wording fixed in the noise counts (points found by two tests), the filter remove report,
      "Done: About to…", and "1 tiles" / "selected cloud:," in batch reports.

An independent review of the diff found 10 issues (2 high). All are fixed above; it also checked the merge
on 20,000 random interleavings.

**Known, not fixed:**
- Display, LAS/LAZ writing, the Poisson model and the CGAL triangulation are not in the harness. They are
  CloudCompare's own code, tested in the app.
- SOR is slow on very large or very uneven scans. CloudCompare runs it on all cores; the plugin now shows
  progress with Stop.
- Slice and filters copy the kept and the removed points: 4 GB peak on the 76 M file.
- Thresholds are in metres. Autzen is in feet.
- Volume between two clouds averages the points in each cell, as CloudCompare's 2.5D volume does. On a
  busy scene, gross fill and cut are large while the net is small; compare is the tool for "what changed".

## Update 54 (2 Oct 2026): LAS/LAZ saving, the 3D model and the 3D view tested in the real code

Aniq asked to test the three parts the update 53 harness could not run: the 3D view, LAS/LAZ saving and
the 3D model.

**How it was tested.** A second harness, `/dev/shm/rt2` (RAM disk; the main disk is full), is built from the
real CloudCompare code:
- the LAS plugin (`qLASIO`, with LASzip built from GitHub);
- the 3D view (`qCC_glWindow` and `CCFbo`), drawn on a virtual screen (Xvfb + Mesa) and saved as PNG;
- the real Poisson library (`PoissonReconLib`, CloudCompare's pinned commit);
- the OBJ/STL/PLY/ASCII writers.

The `qCoreIO` and `qCC_io` files come from CloudCompare commit 4f324ad, which matches the source tree on
the PC. `full_tests.py` holds the three groups. `run_suite.py` takes `SUITE_RT`, `SUITE_DIR` and `RT_GL=1`
for the view. Every LAS/LAZ was read back with laspy, independently of CloudCompare.

**Results:**
- **LAS/LAZ:** 1,427 files written by every path that saves point clouds: save, classify, trees, DTM,
  raster, tiles, batches, phrases.
  - All are readable.
  - Direct saves on 15 datasets have the same point count as the source, coordinates within 0.5 mm (the
    1 mm LAS scale), and identical classes and colours. This includes Kuching 22.5 M, Layout 18.6 M,
    Autzen 10.7 M and the 76 M file.
  - Tiles and tile batches keep every point exactly once (IGN 116,147 and 393,779, House 57,084,
    Roof 4,169,120).
- **3D model:** 28 runs with the real Poisson library, low, medium and high detail, saved as OBJ, PLY and
  STL.
  - 25 built a model. 1 was a correct refusal (a one-point cloud).
  - 2 ran out of the test machine's memory before fix 10 below; both built after it.
  - Every saved file reloads with all its triangles at the real coordinates.

| Model | Time | Peak | Triangles | Half of the scan within | Within 2 cm |
|---|---|---|---|---|---|
| House, low / medium / high | 9–12 s | 0.25 GB | 233 k / 266 k / 339 k | 7 mm | 75 % |
| Roof 4.2 M, low / medium / high | 61 / 188 / 201 s | 1.0 / 2.9 / 2.7 GB | 0.5 M / 2.9 M / 5.7 M | 1.7 / 0.7 / 0.7 mm | 99–100 % |
| IGN buildings, medium | 58 s | 1.2 GB | 1.5 M | 4.4 mm | 86 % |
| Kuching 22.5 M, low / medium | 66 / 109 s | 1.8 / 2.3 GB | 0.5 M / 2.1 M | 62 / 20 mm | 24 / 50 % |
| Layout 18.6 M, medium (memory-limited) | 122 s | 2.2 GB | 2.1 M | 17 mm | 55 % |
| 76 M file, low / high | 107 / 121 s | 2.4 GB | 1.2 M / 1.8 M | 17 mm | 53 % |
| Autzen, low | 49 s | 1.2 GB | 0.8 M | 106 mm | 11 % |

- **3D view:**
  - Datasets: IGN toy, IGN buildings, Zurich, House, Roof, Madison, the Kuching pair change map, and
    nothing loaded.
  - Checked with screenshots: every background (Leica default, gradients, plain colours, RGB lists), top,
    front, left and iso views, point sizes, perspective and orthographic, classes, intensity, RGB, plain,
    zoom, typed phrases, and outlines with undo.
  - Also checked, run one after another: DTM, hillshade, raster and classify.
  - Autzen, Kuching and the 76 M file did not fit the test machine's memory with a software renderer.
    A graphics card does that in the app.
- **Regression:** the 797 update 53 tests on 17 datasets (everything except the five big ones), rerun on
  this harness.
  - 770 give exactly the same result as update 53.
  - Of the other 27: 25 now work (LAS saves and the model, which the old harness could not do), 1 is a save
    dialog the test left unanswered, and 1 is the same "folder is empty" message with a different path.
  - All 104 typed phrases propose the same action as in update 53.

**Problems found and fixed:**
1. **Saving as LAS/LAZ lost the colours and every class** of a cloud with classes above 31 (IGN 64–66,
   Autzen) that did not come from a LAS 1.4 file. CloudCompare wrote LAS 1.2 format 0.
   - `markForLas14IfNeeded` now marks such clouds as LAS 1.4 (format 7 with colours, 6 without) before
     every save. That includes copies of LAS 1.2/1.3 files whose classes were set above 31.
   - Result: identical classes and colours.
   - CloudCompare's own bug (`LasDetails.cpp`) is also fixed for File > Save (see the install section below).
2. **ASCII STL rounded the coordinates to 6 digits:** 6143455 m was written as 6143460 m. This is fixed in
   CloudCompare's `STLFilter.cpp`. The report also notes that STL cannot hold real-world coordinates, and
   that OBJ and STL keep no colours (PLY does).
3. **Results hidden behind earlier ones in the 3D view.**
   - "Hillshade" after a DTM, or "classify" after a raster, looked as if nothing had happened.
   - A new map (DTM, terrain map, raster, change map) now hides the earlier maps over the same area, and so
     does any new result they would cover. The report names what was hidden. Undo shows it again.
   - Results made from a hidden cloud came out hidden too (CloudCompare's `partialClone` copies "hidden").
     They now start shown (`cloneShown`).
   - Picture: `view_results_u54.jpg`.
4. **Contour lines were invisible on the DTM surface**, because they lay exactly on it. The surface is now
   drawn 2 % of a cell lower. This is a display setting only: the points, contours and files keep their
   heights, and the plugin's "move to origin" takes it off first. After CloudCompare's own Apply
   transformation or ICP on the DTM surface, the surface stays that 2 % low.
5. **Points without colours disappeared on a white or light grey background.** They are now drawn dark
   grey on light backgrounds.
6. **"Auto classify and save as laz" and "export the dtm as asc" only saved the selected cloud.** This
   could not be seen in update 53, whose harness had no LAS or ASCII writer.
   - These now run the job and save its result. An .asc DTM is the grid, not a list of points.
   - "Save the dtm as laz" and "save the cloud without trees as laz" stay plain saves.
   - "Simpan sebagai laz" works without the API key.
7. **"…and save as laz" was ignored** on remove trees, clean noise, CSF, slice, subsample, set class and
   filters. The cloud the job shows is now saved; for CSF that is the ground.
8. **Rasterize to LAZ asked twice** (a folder for the pictures, then a file). The LAZ now goes beside the
   tif/png. In a batch, the LAZ was not written at all; it now is.
9. **Splitting into tiles made sliver tiles** of 7–16 points from the points on the far edge (IGN tiles
   end exactly on x100.00). Those points now go in the last tile. Batch file names no longer carry point
   counts.
10. **The 3D model ran out of memory** on Layout at medium detail in the 6 GB test machine.
    - The point limit now fits the free memory (about 1.6 kB per point, 70 % of what is free).
    - The report says when it was lowered.
    - Also: "more than 500 mm away" instead of "within 500 mm", a note when the scan is mostly trees,
      "1 point in 3" instead of "every 3th point", and FBX is no longer suggested.
11. **DTM saved as LAS** now carries class 2 (ground) on every point.
12. **Display refusals** name the fields the cloud has. Classes 32–255 get colours of their own.
13. **MSVC:** a variable named `far` (a Windows macro) in the STL note was renamed.

An independent review of the diff found 9 issues. 8 are fixed above. The ninth, "every class shows the
colour of the class below it", was checked with a strip of classes 0–9, 17 and 64 drawn by the real view:
the colours are right.

**Install (`install_update54.cmd`, run as before).** It now:
- unpacks into `%TEMP%\lcm_update54` and checks every size before copying anything;
- applies the two CloudCompare fixes:
  - `plugins\core\IO\qLASIO\src\LasDetails.cpp` (1 line);
  - `plugins\core\IO\qCoreIO\src\STLFilter.cpp` (1 line);
  - each file is replaced only if its SHA-256 matches the expected original (LF or CRLF line endings) and
    is left alone otherwise, which the window says. The AI's own saves are fixed either way;
  - to undo: `git checkout -- plugins/core/IO/qLASIO/src/LasDetails.cpp plugins/core/IO/qCoreIO/src/STLFilter.cpp`;
- rebuilds, and copies the AI DLLs plus `QLAS_IO_PLUGIN.dll` and `QCORE_IO_PLUGIN.dll` into the Program
  Files copy (`update_installed_app.cmd` does the same with administrator rights).
Both CloudCompare bugs are still in CloudCompare's own GitHub code, so updating CloudCompare will not
remove the need for these fixes.

**Known, not fixed:**
- Classify replaces the file's own classes that it does not make itself (water 9, bridge 17, IGN 64–66).
  `keep_classes` keeps them; it is not the default.
- "Undo" right after a view change undoes the view change, not the step before it.
- The triangulation (CGAL) is not in the test build, so DTM gaps were filled by growing from the edges.
  The app uses CGAL where it is installed.
- 3D view memory with millions of points in a software renderer is not representative of a PC with a
  graphics card.

## Update 55 (5 Oct 2026): the 3D model as OBJ with its colours, tested on the office TSS scan

Aniq asked to test every function on `Office_TSS.bin`, then to improve one, and picked "3D model OBJ with
colours".

**The update 54 install on the PC worked** (`qaniqai_build.txt`): `LasDetails.cpp` was rebuilt and the
QLAS_IO, QANIQAI and QDSMTODTM DLLs were built. `STLFilter.cpp` was not rebuilt, so the STL fix was
probably skipped: the install leaves the file alone when it differs from the expected original. The AI's own
STL saves are fixed either way.

**The office TSS scan.**
- How it got here: the file was too big to attach, so it was read on the linked PC and exported in 90 MB
  pieces. Every piece's checksum was checked.
- The scan: 27,406,029 points ("car test result.laz.segmented"), RGB, classes and intensity.
- **LAS/LAZ:** every point, class and colour comes back exact; coordinates within 0.007 mm.
- **Other functions:** classify, trees, DTM, raster, tiles, batch, CSF, the 62-test sweep and the 3D model
  all run.
- **Not run here:** slice_two, noise_classify and the full-size 3D view ran out of the test machine's 6 GB
  (a PC with more memory and a graphics card is not limited this way).
- **AI classify against the file's own classes:** 86.8 % agree on ground, vegetation and building. Wires (16)
  and class 21 become unclassified: see "Known" below.

**New: a coloured 3D model saved as OBJ keeps its colours.**
- **Why it was needed:** OBJ has no place for per-point colours, so CloudCompare wrote the model grey.
- **What is written now** (`writeColouredObj`): the OBJ plus a texture beside it, `<name>.mtl` + `<name>.png`.
  This is the form Blender, 3ds Max, MeshLab and CloudCompare all read.
  - Each triangle gets its own 3 × 3 texel square, with its corners on texel centres.
  - Up to 7.45 M triangles fit one 8192² picture. Beyond that there are more pictures, one material each.
  - Coordinates are real-world.
- **How exact the colours are:**
  - Every corner is exact. Triangle middles are within 0.35 of a level.
  - Checked on IGN, Roof, House, the TSS models and a 5-texture model.
  - CloudCompare and trimesh read it back.
  - Where the colours change sharply, a few texels just outside a triangle's long edge are clipped. A
    viewer drawing the model small blends neighbouring squares.
- **Safe saving:**
  - Nothing is replaced until everything is written. A full disk leaves the old files as they were (tested
    with a 300 kB and a 3 MB file-size limit).
  - Texture names are plain letters (spaces and accented letters become `_`). They never take the name of
    an existing file, so another program's `site.png` beside `site.obj` is left alone.
  - Re-saving over a model's own OBJ removes its old texture.
  - A progress window has a Stop button.
- **What stays on CloudCompare's writer:** maps (DTM, hillshade, raster: their colours show heights or
  slopes) and meshes over 29.8 M triangles. The report says that the OBJ keeps only the shape, and suggests
  PLY for the colours.
- Picture: the TSS model reopened from the OBJ (in the chat only, as it is office data).

**Improvements found while testing on the TSS scan:**
1. **Volume base (plane mode, no `base_level`).** 11 stray points 11 m under the ground had set the base,
   and made the cut 35,038 m³.
   - The base is now the lowest cell height of the surface, using each cell's median, so a few stray
     points do not pull it down.
   - Stray-point cells (`findStrayPits`) are not used:
     - **small hollows:** found by flooding the grid from its edge, more than 1 m (or a cell) deep and
       25 m² or smaller;
     - **isolated low cells:** at open edges.
   - Stray-point cells below the base are left out of the sums. The report says how many.
   - Slopes, ditches that run to the edge, and large excavations are kept.
   - **TSS 1-in-10 copy:** base 5.47 m on a 0.5 m grid and 5.50 m on a 2 m grid (the old rule gave 5.17 m
     and 5.50 m on the full scan).
   - **Synthetic stray patches of 1–6 cells,** including strays in a no-data hole: base 0, as built.
   - The volume is still summed on cell means, as with a base level given and between two clouds.
2. **The model used more of the memory it was allowed.** The TSS medium model is now built from 418,671
   points (limit 437,916; before 270,046).
3. **A new result hides the earlier results of the same scan.** Before, "remove the trees" after
   "classify" still showed the trees in the class clouds.
   - Each result carries its scan's token (`LCM.from`).
   - A scan gets a lasting token of its own (`LCM.scan`, tied to its point count), so a crop from
     CloudCompare's Segment tool counts as another scan.
   - Only jobs that work on the selected cloud do this. "Create a box" does not.
   - Outlines and line drawings stay shown, and so does the cloud a job keeps shown (volume).
   - Undo shows everything again.
4. **Undo no longer keeps a copy of a cloud the job left unchanged.** Volume, maps, models and saves had
   each kept about 500 MB of the TSS scan, up to 10 steps back, and the test machine ran out at the third
   volume. Now three volumes stay at 710 MB.

**Reviews and tests.**
- Two independent reviews of the diff: 9 findings, then 7. All are fixed except two, left as they are on
  purpose: the volume sums use cell means (see above), and writing one large PNG cannot be stopped midway.
- **Regression:** the 797 tests on 17 datasets give the same results as before the review fixes.
  - Against update 53: 770 identical.
  - The other 27: 25 that the old harness could not run now work, 1 is a save dialog the test left
    unanswered, and 1 is the same message with a different path.
- **Targeted harness tests** (`/dev/shm/rt2/fix/run.py`, with `tree`, `savebin` and `ccsegment` steps):
  - lineage: create_box, a scan above the 30 M undo limit, volume inside a class group, a BIN round trip,
    a Segment-style crop, undo after a view change;
  - OBJ: names, re-saves, full disk;
  - volume: TSS and synthetic scenes.

**Install:** `install_update55.cmd`, run as before. It includes updates 34–54. If update 54 is installed,
the CloudCompare fixes say "already fixed".

**Known, not fixed:**
- Classify replaces the file's own classes that it does not make itself: water 9, bridge 17, IGN 64–66,
  and on the TSS scan wires 16 and class 21. `keep_classes` keeps them; it is not the default. This waits
  on Aniq's answer.
- The test machine could not hold the full 27 M scan for the model after many runs. The model and OBJ were
  re-checked on the 1-in-10 copy (2.7 M points).

## Update 56 (5 Oct 2026): building outlines of a street scan (TSS_Indoor_OutDoor.bin)

Aniq sent `TSS_Indoor_OutDoor.bin` (51.7 M points, 37 × 32 m) with a screenshot of the "all sides, windows and doors"
outline and asked for it to be fixed. The scan is a shophouse block scanned from the street on all four sides plus
one shop inside, with no roof. In the screenshot, yellow side views ran up and down across the facades, and the
lines and boxes went round the parked cars.

**What was wrong:**
1. **No building with default settings.** The scan has no roof, only the tops of the walls cut edge-on, and these
   looked like tree crown (65 % "crown") to the canopy test. So it reported "Found 1 shape, but none of them can be
   squared", and needed "keep irregular shapes".
2. **Cars were part of the building.** With a lower minimum height (1 m, as Gemini may set), each car next to the
   wall was a small part, and small parts are merged into the building they touch (a rule meant for stair towers on
   roofs). The footprint grew from about 500 to 510 m² over the cars, and the walls and side views went round them.
3. **Side views dipped.** Their roof line fell from 18.4 m to 10 m in places and came back up, which drew the
   vertical lines.
   - The parapet cells had been left out of the building as "rough".
   - The squared outline runs up to 1 m inside the east facade, while the side view only looked 0.5 m in front of
     each wall.
4. **"Windows" sat on things in front.** A shopfront seen above something standing in front of it started above
   that thing, so it came out as a window whose bottom edge sat on it. Here the thing was the raised step of the
   five-foot way; in the screenshot it was a car.
5. **The bottom outline was copied from the top.** The search for the wall line was boxed to the squared top, which
   cut off the north wall.

**Fixes** (`ccAniqAIDlg.cpp`, `ccBuildingOutlines.cpp/.h`):
- **Walls-only buildings are recognised.** `Building::wallsOnlyShare` is the share of cells the tracing filled in as
  "closed in by walls, nothing scanned inside". At 25 % or more (`roofUnscanned`):
  - the building is never judged as tree canopy;
  - its envelope is also drawn with thin pieces taken off (`Envelope(..., wallsOnly)`): pieces under 6 m² that stick
    out more than 1.5 m, such as poles, lamp arms and trees against the wall. That version is used when it is within
    10 % of, and not larger than, the plain envelope;
  - its bottom is searched over all its cells, within 1.5 m of its outline;
  - its side views also take the points within 1.5 m around its cells, capped at its own top, and look 1.5 m in
    front of each wall.
  - Empty cells alone were tried first and rejected: a sparse airborne scan (Madison) also has empty cells inside
    trees, and 500 trees became buildings.
- **Cars stay out.** When `min_height` is under 2.5 m, the ground grid goes to the tracing (`Params::ground`). A small
  part under 2.5 m above the ground is then not merged into a building more than twice its height; it is dropped as
  small. A porch or carport under 2.5 m and under `min_area` is dropped with it.
- **Doors behind things in front.** An opening at least 2 m wide is drawn down to the ground as a door, when the wall
  below it is hidden by something in front, under 30 % of that wall shows, and either:
  - the thing in front stands 1.2–2.6 m high (a car or van) with at least 1 m of the opening seen above it; or
  - the opening is at least 2 m tall and starts within 1.2 m of the ground (a shopfront behind a step).

  A picture window behind a hedge is neither. These doors are named "seen above something in front", and the report
  counts them so they can be checked.

**Result on the TSS scan** (default settings, all sides, windows):
- found without "keep irregular", 512 m²;
- the top outline on the parapet line;
- the bottom traced from the walls;
- clean side views;
- 43 windows and 7 shopfront doors; no line goes round a car.

With `min_height` 1 m: 13 car-sized parts are left out, 506 m².

Picture: `tss_indoor_outline_fix.jpg` (chat only, office data).

**Checks:**
- **Old against new on 13 scans:**
  - Airborne IGN, Zurich, Toronto, House, Madison, Forest, Trier, Autzen and the drone Roof give identical
    buildings, areas, side views, bottoms, windows and doors.
  - The Sample-Layout ground scan: 6 of 7 buildings are identical; one envelope is 2.5 % tighter at one corner.
  - Kuching (drone): 6 shopfronts behind cars became doors.
- **Regression:** the 797 tests, with no new failures.
- **An independent review of the diff:** 8 findings, 7 fixed.
  - Left open: on drone data, a hole in a tree crown that gets filled in can make the tree count as walls-only, which
    would keep it out of the canopy test. Kuching showed no change in buildings.

**Install:** `install_update56.cmd`. It includes updates 34–55.

## Update 57 (5 Oct 2026): street-scan outlines fitted to the walls (TSS_Indoor_OutDoor.bin)

**The request:** make the building outlines of `TSS_Indoor_OutDoor.bin` more accurate. Update 56 drew the top
0.5–1.2 m outside the facades and turned up to 4°: poles, lamp arms and trees pulled the envelope out. The splayed
street corners were squared off. The bottom went round the cars and the step of the five-foot way.

**What changed** (all in `opBuildingOutlines` and the new `BuildingOutlines::SnapToWalls`). It applies only to a
squared building seen only as walls (`wallsOnlyShare` ≥ 0.25: ground, mobile or TLS scans). Airborne and drone
buildings are untouched.
- **Step 6e, top fitted to the facades.** The points on the upper floors are taken: from 3.5 m above the ground
  (less on a low building) to 1 m under the top, within 1.5 m of the outline, thinned to about 4 million.
  - **Each edge** of at least 1.5 m: the densest surface within 1.5 m is found. Every 0.5 m along the edge, the
    building's outer face is taken: the outermost surface with at least a third as many points as the densest
    (cladding or railings, not an air conditioner here and there). A robust straight line goes through them, and
    an edge turned more than 8° keeps its line.
  - **Short edges** (up to 4 m) between fitted walls, with no wall along them, are dropped when the walls meet
    nearby. An edge at least 1.5 m long with points along most of it is kept.
  - **Corners** are where the lines meet; lines under 10° apart are joined by a short step.
  - **Splayed corners:** when both walls stop at least 40 cm short of a corner and the points carry on between
    their ends, the cut is fitted as a wall of its own.
  - **Clean-up:** edges turned round by the moves are removed one by one. A result that crosses itself, or changes
    the area by more than 25 %, is refused.
- **Base.** It is the median of the lowest point per cell 0.25–1.25 m outside the walls (the pavement). It is no
  longer the ground model drawn in under the building. TSS: 12.1 m high, not 12.5.
- **Bottom.** The fitted top is fitted again with every point 1–2.8 m up, not only the candidates (those start
  2.5 m above the ground model).
  - The search reaches 20 cm out and 4.5 m in. Each half metre takes the outermost surface, and the line goes
    where most of them are. So the ground-floor walls set back behind a five-foot way, or under an overhang, are
    found, and the columns in front are left out.
  - Nothing is cut at this height. A short edge stays when there is wall along it, or when one wall beside it did
    not move.
- **Side views and windows** stand on the fitted top (the facade), with 0.5 m in front (`record.sidesOnTop`).
- **A part inside the envelope of a walls-only building** (6b, nested) now gives its points to that building for
  side views and openings (`nestedHost`/`ownerOf`). Sample-Layout's building C had its upper floors in such a part,
  so its side views showed only the ground floor and its upper-floor windows were missing.
- **Option and report.** `"fit_walls": false` (or "envelope", "including the balconies", "don't fit") gives update
  56's result. TSS with it: 60 of 60 lines identical. The report gets a "Fitted to walls" line.

**Result on TSS** (all sides, windows):
- Top, against the facade on the upper floors: RMS 0.03 m, max 0.03 m, angle 0.2°. Update 56: 0.76 m, 1.18 m, 4.1°.
- Corners: the NW and SW chamfers and the NE and SE splays follow the walls.
- 453 m² (was 512).
- Bottom: on the walls on the west, south and east sides. On the north side it is on the shopfront line, 3.35 m
  behind the columns, with the end of the five-foot way at the NE.
- 39 windows and 7 doors (was 43 and 7).
- Picture: `tss_outlines_u57.jpg` (chat only).

**Sample-Layout** (the ground scan with the reference contours):
- Tops lie on the walls. Against the contour-tool references, IoU is:
  - A 0.974 (was 0.956);
  - C 0.956 (was 0.948);
  - B2 0.923 (was 0.971);
  - B4 0.943 (was 0.974).
- B2 and B4 fall because the reference contours run 0.2–0.5 m outside the outermost scanned points (no points
  there at all).
- Bottoms are clean set-back lines; update 56 had notches and cut across the middle of building C.
- Building C's north and west side views show all floors: 11 windows and 7 doors on the north wall (was 0 and 3).

**Checks:**
- **Old against new on 13 scans:** IGN ×2, Zurich, Toronto, House, Forest, Roof, Madison, Kuching and Autzen are
  identical. The indoor TLS scan changes 1 of 5 shapes, a tree group with a wall.
- **The regression suite:** 850 tests, no new failures.
  - 21 are better: the LAS/Poisson build.
  - 4 "Save cancelled" are a harness artifact: the folder dialogs remember a folder that the RAM clean-up deleted.
    The update-56 binary fails them the same way.
- **An independent review:** 8 findings, 7 fixed.
  - `wallEnd` with a sparse far slice; stale corners after the cap; short cut corners dropped at the bottom; the
    bottom flagged when the fit failed; the reported move; courtyards left outside; an unclamped index.
  - Left as is: the per-building low points are thinned to 4 million, which bounds the time.

**Not done:** window detection itself was not changed. On the TSS north wall a few windows are still missed, a fill
under 0.55, and so is the last shopfront bay (fill 0.51). The same happened in update 56.

**Install:** `install_update57.cmd`. It includes updates 34–56.

## Update 58 and the 20-dataset test (6 Oct 2026)

Aniq's boss asked for a test on 20 datasets, with what worked and what failed, to send on.

**Datasets.**
- **7 office files:**
  - Kuching CBD survey (22.5 M points);
  - the Kuching 2024/2025 pair;
  - Kuching CBD tile 2, `kch_cbd_1.las`, 10.85 M points, opened from LAS. Aniq added it on 6 Oct. `kch_cbd_2.las` is an identical copy, and `kch_cbd.1 (1).las` is dataset 1;
  - the TSS indoor/outdoor scan;
  - Sample-Layout;
  - the 76 M indoor file;
  - the building roof.
- **13 public files:**
  - Autzen and Madison;
  - IGN toy and IGN buildings;
  - Zurich, Toronto and house;
  - France and sample LAZ (opened from LAZ);
  - mixed conifer, plus Megaplot and Topography (opened from LAZ);
  - the AHK pair.
- The simulated Trier pair moved to the extra checks: its authors give no licence.

**How it was run.**
- Scripts:
  - `suite/run_suite20.py`: the suite with the new datasets added;
  - `/dev/shm/rt2/run20.sh`, in RAM;
  - `rt/rep20/analyze20.py`: categories, matrix and dataset facts;
  - `build_pdf.py` (reportlab, Carlito font), `build_xlsx.py` (openpyxl, with COUNTIFS/SUMIFS/MAXIFS formulas, recalculated, 0 errors), `names.py` and `summary_text.json`.
- Results are in `/dev/shm/rt2/suite20/results_d20.jsonl`.
- Each dataset's output files were emptied after it ran, keeping the folders. Deleting the folders made later folder dialogs "cancel": they remember a folder that is gone.
- Staging:
  - Root disk free was 86–89 MB. TSS and the new LAS were split on the PC into 40 MB pieces in "LCM test parts (safe to delete)", staged one at a time, then joined in RAM. The md5 was checked.
  - The workspace had restarted overnight, so the harness was rebuilt with `rebuild.sh`.

**Result on the 20 datasets.**
- 1,036 tests:
  - 928 worked (90 %);
  - 87 refused correctly;
  - 20 display tests (no 3D view in the test build);
  - 1 time-out: SOR on Layout, 25 min, one core;
  - 0 failed, 0 crashes.
- SOR on the 76 M indoor file: 12.6 min.
- Indoor slice:
  - The first run was killed by the OS for memory (the test box was holding 2.5 GB of other data in RAM).
  - The rerun with that data freed worked: 4.1 GB.
- Extra checks: 467 tests, 257 worked, 202 refused correctly or cancelled on purpose, 8 display, 0 failed.

**Found and fixed (update 58).**
- `scalarFieldIndex` matched names exactly (case-insensitive). "GpsTime" did not find the LAS filter's "Gps Time".
- An exact match is still tried first. Then names are compared without spaces, underscores and dashes.
- The 4 LAZ GpsTime tests were rerun: they work. Nothing else changed.

**Delivered:**
- `LCM_AI_test_20_datasets.pdf`: 9 pages, landscape. Summary, datasets, matrix, per dataset, everything that did not work, two example pictures (Kuching tile 2 outlines, TSS u57), method and credits.
- `LCM_AI_test_20_datasets.xlsx`: Summary (formulas), All tests, Did not work, Datasets, Extra checks.
- `qAniqAI_update58.zip` and `install_update58.cmd`.
- The 14 public LAS/LAZ files, with a README of sources and licences:
  - in the PC's Downloads → "LCM test datasets (public)";
  - Autzen (74 MB) was joined there from 25 MB pieces;
  - the chat limit is 30 MiB.

## Update 59 (6 Oct 2026): the assistant does the job, not menu steps

**The problem.** In the app, "reduce the point cloud to 10% only" on Batu15(3)_12.laz (84.9 M points) got menu steps (Edit > Subsample). "Do it for me" then got "I don't have an automated tool for subsampling". The plugin can subsample, but:
- the local recogniser took only a number of points, and skipped anything with "%";
- so the request went to Gemini, which ignored its rules and answered in words.

**What changed (ccAniqAIDlg.cpp / .h only).**
- A share of the points is recognised locally, with no AI call and no API key. Each phrase becomes `{"operation": "subsample", "percent": N}`:
  - "reduce the point cloud to 10% only", "reduce to 10%", "keep 10 percent", "subsample 25%";
  - "reduce by 90%" or "remove 90% of the points" keep 10%; a bare "reduce the cloud 10%" means *by* 10%;
  - "halve", "to half", "by a quarter" (keeps 75%), "a tenth", "1/20", "every 5th point";
  - Malay: "kurangkan point kepada 10%" (to), "sebanyak" (by);
  - not taken: the point size, the noise, a mesh, classes, trees, ground, buildings.
- `subsample` accepts `percent` (or `fraction`, or a count written "10%"). It works for one cloud, and per file or tile in a batch. A percentage outside 0-100 is refused with a plain message.
- Before Run, the action shows the share and the point count, e.g. "10% of its points: 487,943 of 4,879,433".
- The report reads: "Subsampled X: N of M points kept (10%), picked at random… the original is hidden, not deleted; Undo brings it back."
- **Send-back.** When a request to *do* something gets menu steps or "I cannot / I don't have a tool", it is sent back to Gemini once, asking for the operation's json. The menu text is not shown.
  - Requests that ask how or what keep their answer in words.
  - The check covers "tell me", "explain", "how do I" and "what is", and a "?" unless the request starts "can you / could you / please".
- **"Do it for me" after an answer in words** looks again at the request before it. If it was a how-to question, the question words are taken off ("how do I reduce the cloud to 10%?" becomes the job). If it is recognised locally, it runs.
- Built-in teaching examples no longer say "From your teaching file" when they match. That note now appears only for the user's own file.
- The system prompt and the built-in teaching have percent examples, and the subsample entry says never to answer with Edit > Subsample.

**Tested in the real CloudCompare core** (Madison tile, 4.88 M points):
- 22 phrasings were recognised correctly (18 subsample, 4 correctly not).
- 10% gave 487,943 of 4,879,433, in under 1 s, and Undo brought the original back.
- "Reduce by 90% and save as laz" saved a 7.4 MB LAZ.
- "Do it for me" after a how-to question ran the job. After an unrelated question, nothing ran.
- Odd values were handled: −5, 0, 150, "10%", fraction 0.25, count "5%".
- A 10% batch over 1 km tiles worked.
- The 88 typed-phrase regression tests are unchanged, except 2 that now work: "thin out the cloud by 30%" (keeps 70%) and "subsample to 10%".
- Not tested here: the send-back with real Gemini (no API key in the test box). The detector was tested on the actual reply text.

## Update 60 (7 Oct 2026): "footprint by colour index", the PostTerra tutorial done automatically

**The request.** The boss wanted the automation of MYSCAD/PostTerra's tutorial video "6.1 a FootPrint Semi Automation By Color Index" (YouTube ihhcjylEd4M).
- The video could not be opened here. Its two screenshots and the tutorial file (6.1.a_SampleData-FootPrint_LAS_tutorial2.bin, 299 MB) came from the user.
- The file is one cloud, "Originallas.remaining": 8,551,527 points with RGB and normals. Its ground has been cut out.

**What the tutorial does.**
1. Edit > Scalar fields > Convert RGB adds R, G, B and Composite. Composite = (R + G + B) / 3, which is CloudCompare's code.
2. The Composite display range is narrowed by hand to 98.26–98.43. That is one value: R+G+B = 295.
3. From the top, the points of that colour stack up along walls into outline-looking lines.

Measured on the file:
- The band keeps 19,096 points (0.22%).
- 33% of them face sideways; the rest are on roofs and the ground.
- They touch only 3,017 of the 34,162 wall cells (about 1 in 11).
- The colour is real photo colour (RGB565-quantised greys), so no colour picks out walls.

**The existing building outlines fail on this file.** They found 10 buildings and 1,079 m². CSF finds no ground because the ground was removed.

**New: `footprint_lines`.**
- **Plugin code:** `SurveyTools::FootprintLines` (ccSurveyTools.h/.cpp, no CloudCompare types) and `opFootprintLines` (ccAniqAIDlg).
- **Steps:**
  1. Candidates are points with |nz| < 0.3.
  2. On a 0.25 m grid, a cell is a wall when its candidates stand ≥ 1.8 m high. That drops cars, kerbs and bushes.
  3. Each wall cell's facing comes from its normals, as a doubled angle. Cells with coherence above 0.5 are kept.
  4. Region growing joins neighbouring cells within 12° of the seed's facing.
  5. A PCA line is fitted to each region's points, keeping inliers within 0.25 m, and is cut at gaps over 1 m (1st–99th percentile ends).
  6. The site's main directions come from a length-weighted orientation histogram (up to 4). Lines within 6° of one are squared to it.
  7. Collinear pieces are merged across gaps up to 3.5 m (within 4° and 0.35 m offset).
  8. Façades bending along a curved street are joined (1–25°, ends within 2 m). Corners are closed (≥ 30°, within 1.5 m).
  9. Lines shorter than 1 m are dropped. Z is the 2nd percentile of each line's points: the foot of the wall.
- **Output:**
  - group "Footprint lines - <cloud>";
  - the lines (yellow, width 2, DXF layer FOOTPRINT), shown;
  - "Footprint points (walls)", with a cyan temp colour, hidden so the points don't cover the lines (`show_points: true` shows them);
  - the scan is hidden.
- **Saving:**
  - `save_as` dxf gives the lines (LINE entities, real coordinates);
  - csv gives a line table;
  - las, laz, bin and similar save the wall points;
  - shp and geojson are refused, since these are lines.
- **No normals:** `computeNormalsWithOctree` (LS, +Z, 0.5 m radius) runs first, and the normals are kept on the cloud.
- **The tutorial's own way:** `colour_index` [min, max], or one value ± 0.17, keeps exactly that band. The result is a new cloud with a "Colour index" field, cyan temp colour, top view. DXF is refused there (points).
- **Typed phrases:**
  - "footprint by colour index", "footprint semi automation by color index", "footprint lines (save as dxf)", "wall lines", "outline the walls", "footprint from the walls";
  - with numbers, "footprint by colour index 98.26 to 98.43" or "colour index 98.3";
  - plain "footprint" and "building footprints" still go to building_outlines.
- **System prompt and built-in teaching:** documented, with 4 examples.

**Results on the tutorial file:**
- Wall points: 1,881,424 of 8,551,527 (in 34,162 wall cells).
- Lines: 650, 3,924 m in all; 446 squared (main directions 58.5° and 146.5°).
- Accuracy: wall points are 6 cm from their lines (median), 90% within 10 cm.
- Time: 1.1–1.3 s, peak 1.3 GB.
- DXF: 650 LINEs, layer FOOTPRINT, at about 427,2xx / 172,2xx, z ≈ 38–39 m.
- Colour band 98.26–98.43: 19,096 points, the same as the tutorial.
- Without normals (the same cloud written to LAS): 643 lines, 3,707 m. Normals took about 220 s on the 2-core test box.

The 13 new phrase checks pass. The 88-phrase regression is unchanged apart from update 59's two percentage fixes.

**Delivered:**
- `qAniqAI_update60.zip` and `install_update60.cmd` (includes 34–59);
- `AI_footprint_by_colour_index_demo.png` (the tutorial's way vs the AI, a close-up and the chat panel);
- `6.1.a_footprint_lines.dxf`.

## Update 61 (7 Oct 2026): footprint lines checked against the tutorial's own result, and tried on open scans

**The tutorial's result (6.2_Sample_Data-FootPrint_LINE_Only_tutorial.bin, 13 MB).** It contains:
- "FootPrint.FilterByScalarFill": 309,146 points with Composite 126.67–127.33, i.e. R+G+B = 380–382;
- "FootPrint_Auto": 171 green polylines;
- "FootPrint_Semi": 8 groups with 1,521 polylines named "FootPrint.extract.contour (part N)", all at z 43.01 (flat).

That makes 1,692 lines, 34.6 km. They cover a bigger area than the 6.1 scan; in the 6.1 scan's area they come to 6.8 km. They trace mainly the outer edge of each block, plus loops round trees and lines across streets (colour-band noise).

**Compared inside the 6.1 scan** (`/home/claude/rt/open/compare62.py`: 0.25 m samples, 3 m inside the edge of the data):

| Version | Tutorial lines with an AI line within 1 m | AI lines with a tutorial line within 1 m |
|---|---|---|
| Update 60, all lines | 80% | 57% |
| Update 61, layer FOOTPRINT | 73% | 75% |

- On a wall (a wall point within 0.3 m): 98% of the AI lines, against 95% of the tutorial's.
- What separated them was the walls inside blocks (between shophouses), which the tutorial does not draw.
- Tried and dropped (option `block_outline: true` only): block outlines from a roof-height mask with `BuildingOutlines::Extract` + `SnapToWalls`. It merged blocks across narrow streets (4 blocks) and followed the roof edge: 57% / 56%, and only 73% on walls.

**What changed:**
- **Edge or inside.** Each wall line is tested every 0.5 m, perpendicular to it, out to 6 m on each side, on a 0.5 m mask. The mask holds cells whose top is ≥ 2.5 m above the lowest point within 7.5 m.
  - A side is open when there are 0.75 m of free cells in a row.
  - Buildings on both sides at ≥ 60% of the stations makes it an inside wall.
  - Edge lines: yellow, layer FOOTPRINT, shown. Inside walls: orange, FOOTPRINT_INSIDE, hidden (`show_inside`).
  - The DXF holds both layers; the CSV has a kind column.
- **No normals (SurveyTools).** Every point is a candidate.
  - A wall cell must span ≥ 1.8 m and have ≥ 60% of its 0.5 m height layers filled (a 64-bit mask, `std::bitset` for MSVC).
  - Each wall cell faces across the structure tensor of the wall cells within 0.75 m, with coherence above 0.6.
  - On 6.1 without normals: 693 lines, 7 cm accuracy; 68% / 50% against the tutorial (with normals: 80% / 57%).
  - It takes seconds. `use_normals: true` (typed "use / using normals") computes normals first. The radius is CloudCompare's own guess for ~16 neighbours, kept within 0.1–0.5 m. Dense street scans take far longer; a 0.5 m radius ran over 30 minutes.
- **Messages:**
  - The no-walls message is specific to scans without normals.
  - A note appears when less than 30 m of wall is found in a scan more than 60 m across (airborne lidar), pointing to the building outlines.
- **Phrases:** "using normals", "block outline(s)". The system prompt has the layers and options.

**Open scans tried** (all from the iTowns2-sample-data GitHub repo, since only GitHub is reachable from the test box):

| Scan | Points | Result | Time |
|---|---|---|---|
| IGN Stereopolis, Paris street (mobile) | 12.35 M | 110 lines, 394 m along the scanned façades; 6 cm | 1.1 s |
| Église Saint-Blaise square, Arles (ground) | 19.08 M | 18 lines, 72 m round the square; 4 cm | 1.9 s |
| Zurich (airborne) | 0.66 M | 7 m of wall, plus the airborne note | 0.1 s |
| IGN Lidar HD buildings tile (airborne) | 0.39 M | no-walls message | 0.1 s |

- Paris: Potree LAZ nodes, ECEF converted to Lambert-93 (EPSG:2154) with pyproj. CC-BY-NC-ND-3.0, research use, credit "IGN research iTowns2 sample dataset".
- Arles: Potree "CIN" nodes (24-byte min/max header, float32 xyz in mm from the node's corner, then RGBA). Maxime Seguin, CC BY-NC-SA.
- The scripts are `/home/claude/rt/open/get_stereopolis.sh` and `get_arles.sh`.

**Checks:** 19 of 19 phrase checks pass (`/home/claude/rt/open/phrases61.py`). The 88-phrase regression is unchanged.

**Delivered:**
- `qAniqAI_update61.zip` and `install_update61.cmd` (includes 34–60);
- `AI_footprint_open_data_test.png`;
- `6.1.a_footprint_lines_u61.dxf` (FOOTPRINT 431 lines, FOOTPRINT_INSIDE 219).

## Update 62 — "Footprint the color index" done the tutorial way (colour-index slice)

**Why:** on the user's kch_cbd.1.las (Kuching CBD, Skyline PhotoMesh photogrammetry, 22.5 M points, ground included, no normals, RGB 8-bit) update 61 gave broken straight pieces, and walls under deep eaves/canopies went to the hidden inside layer. The user then sent the tutorial 6.2 result again and a friend's PostTerra screenshot. Both show the tutorial's colour-index view: the scan coloured by height, one band kept = a thin horizontal slice (the 6.2 file's slice points all sit at local Z 42.95–43.07, about 3.9 m above the street), traced into green "extract contour" polylines.

**What it does now (default for footprint_lines, unless mode "walls" or block_outline):**
- Ground: 0.5 m grid of cell lows. Seeds are cells within 0.3 m of the lowest within 25 m (van Herk min filter, `squareMinimum`). A flood fill spreads in steps of ≤ 0.5 m. On top of that, 5 m squares hold the median of their ground cells (≥ 5), and empty squares are filled from the nearest.
- Flat site (ground 10–90 % spread ≤ 2.5 m): one flat slice at the median street Z + slice_height. Otherwise the slice follows the ground, bilinear between the 5 m squares.
- slice_height defaults to 3.5 m. A sweep on 6.1 against the tutorial gave the best match at 3.5 m; 5 m or more cuts eaves and roofs. slice_thickness defaults to 0.25 m. Leaf-coloured points (2G−R−B > 15) are left out.
- `SurveyTools::TraceSlice` traces the slice:
  - 0.1 m grid, closing 0.2 m, specks < 0.1 m² dropped;
  - parts wider than 0.6 m (opening) traced round their edge;
  - thin parts thinned (Zhang-Suen);
  - cells chained greedily (loose ends first, least bend, a branch starts at the cell it leaves);
  - Douglas-Peucker 5 cm, lines < 0.5 m dropped.
- Output in "Footprint lines - <cloud>":
  - "Footprint (N lines)": blue (30,110,215), width 2, layer FOOTPRINT, shown;
  - "Footprint slice (colour index)": blue points, size 2, hidden;
  - "Wall lines, straight": hidden, layer FOOTPRINT_WALLS;
  - inside walls: FOOTPRINT_INSIDE;
  - wall points;
  - las/laz saves the slice points.
- If the slice cuts nothing, the straight lines are shown instead.
- Phrases: "at 4 m" / "5 m above" set slice_height, "25 cm" sets slice_thickness, "straight"/"wall lines" set mode walls. A colour-index number followed by m or cm is not a colour band.

**Also in 62 (straight wall lines, no-normals path):**
- A patchy column (30–60 % of its height filled) counts as a wall when its 8 neighbours, set to the same height, fill it to 60 % (`lumpyWalls`).
- A second line test at 1.5 m when the 0.75 m test fails.
- Per wall region, a line through the densest strip; further strips ≥ 1.2 m away, up to 4.
- `FootprintLine::leafy`: lines with leafy ≥ 0.5 and length < 6 m, or leafy ≥ 0.85, are dropped ("Trees:" line in the report).
- Inside classification:
  - a wall standing on the ground (ground cell within 2.5 m at foot ±1 m, or a covered ground cell with the foot up to 4.5 m higher, for wall bases hidden under canopies) is never inside;
  - a side with ≥ 1 m of covered floor at foot level within 3 m counts as open (five-foot way, canopy).

**Results:**
- 6.1 vs tutorial 6.2, FOOTPRINT layer:
  - 91 % of the tutorial lines within 0.5 m of ours, 96 % within 1 m;
  - 76 % / 80 % of ours near the tutorial's;
  - 95 % on walls, the same as the tutorial.
  - Update 61 was 73 % / 75 %.
  - The tutorial file covers a much larger area: only 21 % of its lines fall over the 6.1 sample.
- kch: 3.5 m slice following the ground (the site rises 9 m), 794 lines, 3.8 km, 3.8 s.
- Phrases: 24 of 24 (`/home/claude/rt/open/phrases62.py`).

**Files:**
- `qAniqAI_update62.zip`, `install_update62.cmd`;
- `AI_footprint_colour_index_vs_tutorial.png`;
- `AI_footprint_colour_index_6.1_3_angles.png`;
- `AI_footprint_kch_cbd_before_after.png` (user's own data: chat only);
- `6.1.a_footprint_colour_index.dxf`;
- `kch_cbd.1_footprint_colour_index.dxf`.

Test copy of kch: Downloads\LCM test parts (safe to delete)\kch\kch_p00–p03 (mm LAZ, md5 dc2fced0…).

## Update 63 — the friend's PostTerra look: blue slice, green block outlines, orange shophouse units; any colour

**What the user asked for:**
- different colours, for example green;
- then "i want look like this": a screenshot of a friend's PostTerra CloudMapper V2 result on 6.1, showing the blue slice, 9 green closed outlines (30,640 m²) and 148 orange shophouse units.

**Default view now:**
- **Slice points:** shown, blue (30,110,215).
- **Group "FOOTPRINT - N buildings":** green (0,255,0), closed, layer FOOTPRINT.
- **Group "FOOTPRINT units - M":** orange, layer FOOTPRINT_UNITS.
- **Hidden:**
  - the traced slice lines (layer FOOTPRINT_SLICE);
  - the straight wall lines (FOOTPRINT_WALLS) and inside walls (FOOTPRINT_INSIDE).

**Block outlines:**
- **Roof cells:**
  - the cell is occupied, or its top is 2.5 m or more above the ground model;
  - and its top point is not leaf-coloured.
- **Leaf colour (`leafColour`):** G > R, G > B and 2G−R−B > 15. The old test caught tan and golden roofs.
- **Outside:** a flood fill from the grid edge, with the slice cells grown by 1 m as walls.
- **Block mask:** (roof ∧ (inside ∨ wall band)) ∨ roof shrunk by 1.5 m.
- **Tracing:** Extract (holeArea 100 m²), then SnapToWalls onto the slice points.
- **Dropped:** shapes under 150 m² with less than 10 % of their outline near the slice.

**Units:**
- **Strip direction:**
  - first, the straight wall lines at least 3 m inside the block, by direction (needs 20 m in total and a 1.5× ratio);
  - else the roof-change rate per direction (1.15× ratio);
  - else across the long sides.
- **Rows:** split while deeper than 35 m, at the strongest height change or slice wall between 35 % and 65 % of the depth.
- **Cuts along each row,** every 0.5 m, comparing the 2 m on either side:
  - score = dh/0.6 + dRGB/45 + slice-wall fraction/0.3 + straight party walls/0.3;
  - cut at ≥ 1.25, keeping cuts at least 3.5 m apart.
- **Unit shape:** the block ring clipped to the strip (Sutherland-Hodgman).
- A per-facade version with bisectors was tried and was worse (messy diagonals), so it was reverted.

**Colours:**
- `footprint_colour` (a name or [r,g,b]) sets the slice and slice-line colour; blue by default.
- `footprint_colour` operation: target slice, lines, outline, units or both. It recolours the selected or last footprint group, or makes one if there is none.
- Recogniser `localFootprintColourAction`, which also understands Malay colour words.

**Results:**
- 6.1: 6 outlines, 32,288 m², 2 courtyards, 42 % on walls; 353 units, about 95 m² each.
- kch: 28 outlines, 22,593 m²; 238 units.
- Phrases: 29/29 (`phrases63.py`).

**Files:**
- `qAniqAI_update63.zip`, `install_update63.cmd`;
- `AI_footprint_u63_6.1_3_angles.png`, `AI_footprint_u63_green_and_kch.png`;
- `6.1.a_footprint.dxf`, `kch_cbd.1_footprint.dxf`.

**Staging note:** staging several 40 MB pieces in one call often drops some, so stage one piece per call. A re-stage of the same file can also fail; copy it under a new name (fp61\q00 was made that way).

## Update 64 — colour-index footprint tested on open data from GitHub and made safer

**Why:** the user asked whether a client's other scans would give a bad footprint, and asked for a test on data found on GitHub instead of kch.

**Test data (iTowns2-sample-data, internal testing only, credit IGN / Maxime Seguin):**
- Paris Stereopolis: a mobile street scan (12.4 M points).
- Arles: a ground scan of a church square, coloured.
- Sète: IGN LiDAR HD airborne lidar, classified.
- Also 6.1 (tutorial) and kch_cbd (the user's own scan).
- Scripts: `rt/open/get_*.sh`, `rt/open/batch64.py <tag> <datasets...>` (needs no QT_QPA_PLATFORM in the shell: offscreen plus RT_GL crashes with rc=139).

**Changes in `opFootprintLines` (ccAniqAIDlg.cpp):**
- **Street level:** no longer the very lowest point within 25 m. Now each 5 m square's 10th percentile, then the 4th lowest square within 25 m (fewer on a small scan). Noise pits under a photo survey (up to 114 cells and 4 m deep in 6.1) no longer count.
- **Flat or not:** decided from that level's p90 − p10. 6.1 is flat again (1.3 m spread).
- **Pits:** cells more than 0.5 m below that level are raised to it.
- **Ground flood stays off roofs:** it does not enter a cell steeper than 45° (over 1 m within its 3×3), or a sloping cell (over 0.3 m within its 3×3) that is 2.5 m or more above the lowest ground within 7.5 m.
  - This stopped the flood climbing kch's petal roof, which used to lift the ground model.
  - A flat car park on a terrace stays ground.
- **Roof rule:** (occupied or top − g ≥ 2.5 m) and cellLow − g ≥ 2 m, and not leafy. A scan with over 1000 class-6 points uses only class-6 cells.
- **Shape tests:**
  - roof cells under 50 % of the shape, or under 40 % surface, or under 50 % smooth → left out;
  - facade bands (2A/P < 2.5 m) → left out;
  - new: one-sided roofs → left out. That is over 25 % of the edge facing no data within 1.5 m, with under 30 % on the walls. It catches a Haussmann mansard seen from the street.
- **No outlines:** the slice lines are shown, and the report says why (a street or ground scan).

**Results:**

| Scan | Outlines | Area | Units | Notes |
|---|---|---|---|---|
| 6.1 | 7 | 29,973 m² | 316 | Tutorial match: 90 % within 0.5 m, 95 % within 1 m (compare62.py, FOOTPRINT_SLICE) |
| Paris | none | – | – | Slice lines only (correct) |
| Arles | none | – | – | Slice lines only (correct) |
| Sète | 152 | 106,343 m² | 1,134 | Checked over its colour ortho: outlines sit on the blocks |
| kch | 20 | 10,315 m² | 100 | Update 63 gave 28 / 22,593 m², which included car parks, a road, half buildings at the scan edge and roof overhangs. The round building is now outlined on its walls under the petals. |

- Phrases: 29/29.

**Files:**
- `qAniqAI_update64.zip`, `install_update64.cmd` (pack64.py);
- `AI_footprint_u64_open_data.png`, `AI_footprint_u64_6.1_and_kch.png`, `AI_footprint_kch_u63_vs_u64.png` (kch and 6.1: chat only).

**Open:**
- Partial buildings at the edge of a scan are now left out.
- A roof edge with its eaves is still available through "building outlines".

## Update 65 — the colour-index footprint made exact, on the 2.5 GB waterfront scan

**Why:** "make it VERY VERY ACCURATE, try it on the latest 2.5 GB file" (Downloads\4e70b4cc-fb1b-4d37-9efa-4e83c30f2d57.las: Skyline photogrammetry, 104.9 M points, UTM 49N, 974 × 1069 m, the Kuching waterfront with the DUN building).

**Getting the file in:** too big to stage (limits 400 MB a file). On the computer's shell (`/sessions/<id>/`, Downloads mounted at `mnt/Downloads`): `tolaz4.py` converts a range of points to LAZ (1 mm, offsets 426700/171800) in five parts, each `split -b 45000000` under `Downloads\LCM test parts (safe to delete)\new`, staged one piece per call into RAM (`/dev/shm/stage`), reassembled and merged to `/dev/shm/new/new_scan.laz` (598 MB). The harness needs 3.4 GB peak for it; keep `/dev/shm` under ~2.5 GB or the run is OOM-killed (rc=137). `batch64.py` has the `new` dataset.

**Changes (ccAniqAIDlg.cpp, ccBuildingOutlines.cpp/.h):**
- **Ground model:** seeds only within 1.5 m of the street level over 60 m (`seedLevel`), the flood blocked at 35° slopes and on sloping cells 2.5 m above the ground within 7.5 m. Stops the ground climbing onto low roofs and melted edges.
- **Roof test:** a roof that is ≥85 % smooth passes the surface test even when its cells reach far down (domes, deep eaves in a mesh-derived scan).
- **Exact outlines (`exact` lambda):** probes every 0.5 m along the block ring (simplified to 1.5 m first so a slanting side's probes face one way), each moved onto the wall the slice cut or the roof's edge less the eaves (eave = median roof-edge − wall over the site, ≤1.5 m). Then `BuildingOutlines::FitSides` (dynamic-programming fewest straight sides, λ 6/12/24/48 m², main directions snapped within 12°), accepted when area 0.5–2×, every side within 3.5 m + eave of the traced ring, IoU ≥ 0.85. If no λ passes: **`BuildingOutlines::TraceEdge`** — median-of-5 offset smoothing, loops cut out at crossings (shorter arc ≤ n/10 + 2), Douglas-Peucker 0.2 m, must be simple; accepted when area 0.6–1.6×. Otherwise the old SnapToWalls ring. Report: "N drawn with the fewest straight sides, M traced along the edge within 20 cm" (kept blocks only).
- **Units (facade-based, replacing the strip method):** street facades = simplified-ring sides ≥ 8 m, within 12° of the block's main direction, street (no roof) 2 m outside. Along each, every 25 cm, `change` = (height steps ≥ 25 cm + 0.7·colour changes ≥ 35) over the lot depth (1–20 m) + 1.2·slice-wall share + 1.2·party-wall lines running back. Peaks ≥ 0.35, ≥ base + 0.15 and ≥ 1.3·base (base = median along the facade), ≥ 2.8 m apart; a facade qualifies when base ≤ 0.6, ≥ 2 cuts, typical width 2.8–9.5 m, ≥ 50 % of widths within 0.6–1.5× typical. Lots run back to the block's far side (half way when a facade is behind and the block > 24 m deep; 40 m max; stop at courtyards), clipped from the ring.
- Debug code (grid dump, FPDBG prints) removed before packaging; `/dev/shm/tmp/ccAniqAIDlg_v13_debug.cpp` keeps the instrumented copy.

**Results (u65):**

| Scan | Outlines | Area | Units | Fitted / traced | Notes |
|---|---|---|---|---|---|
| waterfront (new) | 76 | 96,274 m² | 207 (139 m²) | 17 / 42 | 64 % of outline length on walls; 68 s; PEAK 3.4 GB |
| 6.1 | 7 | 30,287 m² | 121 (166 m²) | 3 / 2 | tutorial match unchanged: 90 % within 0.5 m, 95 % within 1 m |
| kch | 23 | 12,151 m² | 15 | 3 / 17 | petal building outlined on its walls incl. annex |
| Paris, Arles | none | – | – | – | slice lines only (correct) |

Phrases 29/29.

**Known remaining:** a few units on big flat roofs (the India Street mall, kch museum); dark tree rows along the waterfront road give small bogus outlines (not leaf-coloured); kch rows with hardly any party-wall evidence get no units (u64's strip method gave 100, many of them guesses).

**Files:** `qAniqAI_update65.zip`, `install_update65.cmd` (pack65.py — now also ships ccBuildingOutlines.cpp/.h), `4e70b4cc_waterfront_footprint.dxf`, `AI_footprint_u65_waterfront.png`, `AI_footprint_u65_6.1_and_kch.png` (all three scans are the user's / tutorial data: chat only).

**Session note:** a 2-hour turn on this request was interrupted and its context lost; its steps were recovered from the transcript JSONL (`/root/.claude/projects/.../*.jsonl`). The main disk is full (pip/uv caches were cleared for 500 MB); `/home/claude/sample` (11 GB) is test data, not to be deleted without asking.

## Update 66 — the footprint as polygons

**Why:** "this is poliline can you do polygon ?? ... add polygon idk what is polygon but can you do it" — the footprint's outlines and units came as polylines (open-looking lines in CloudCompare, 3D polylines in the DXF, no GIS export: "SHP is for areas"). Read as: polygons wherever the user looks (CloudCompare, AutoCAD, QGIS/ArcGIS).

**Changes (ccAniqAIDlg.cpp/.h, ccBuildingOutlines.cpp/.h):**
- `BuildingOutlines::Triangulate(outer, holes, vertices, triangles)`: ear clipping with the holes bridged into the ring (rightmost hole first, bridge from its rightmost point to the ring edge the +x ray hits, reflex vertices inside the bridge triangle checked). Tested on squares, L/U, holes, annulus, star; area always equal to the polygon's.
- **Filled polygons in the view:** `filledPolygon()` makes a flat ccMesh per block (at line Z − 0.3 m, holes cut) and per unit (− 0.25 m), colour = the line colour × 0.45, in group "FOOTPRINT polygons (filled) - N buildings, M units" (shown by default, under the lines). `opFootprintColour` recolours them with the lines.
- **Tags on every polyline and fill:** fp_kind (building / courtyard / unit), fp_block, fp_unit, fp_area_m2, fp_base_z, fp_roof_z (global Z; roof = median cell top of the block's roof cells / the unit's cells), fp_height_m.
- **Shapefile / GeoJSON for the colour-index footprint:** save_as "shp" / "geojson" (also "shapefile", "polygon(s)", "gis", "json"): `collectFootprintPolygons()` builds OutlineRecords (courtyards as holes; old untagged footprints read from names, no heights) → `<name>_footprint.shp` (ID, AREA_M2, PERIM_M, BASE_Z, ROOF_Z, HEIGHT_M) and `<name>_footprint_units.shp` (+ BLOCK, UNIT). OutlineRecord got `block`/`unit`; writeOutlinesShp adds BLOCK/UNIT when any unit > 0; NaN heights are blank.
- **.prj:** `writePrjBeside()` — from action "epsg"/"crs" (WGS 84 UTM zones 326xx/327xx and 4326 generated as ESRI WKT; others → note with the code), else the LAS WKT VLR if CloudCompare kept it ("LAS.projection"). GeoTIFF-key files (the user's LAS: EPSG 32649 in key 3072) are not read — CC keeps the VLR bytes in a plugin-private QVariant type. Phrases: "EPSG 32649", "UTM zone 49N".
- **DXF:** a closed flat polyline is now a 2D closed POLYLINE (70 = 1) at its elevation — a polygon with an area in AutoCAD; non-flat/open ones stay 3D polylines (70 = 8/9).
- **New operation `footprint_polygons`** (`opFootprintPolygons`): "polygon", "can you do polygon", "i want polygons not polylines", "save the footprint as a shapefile", "footprint polygons for qgis" — the footprint already made (or made now): fills added if missing (untagged footprints too), saved as shp/geojson/dxf when a format is named. `localFootprintPolygonsAction` runs after the footprint-lines matcher; "what is a polygon", "crop ... polygon", "building outlines as shp" are left alone. AI prompt + teaching examples updated.
- **Unit lots no longer self-intersect:** `clipPolygonPieces()` cuts a ring by a line into simple pieces (chains linked along the line in travel order) instead of Sutherland-Hodgman; the unit is the largest piece. Before, 1 of 19 kch units was invalid for GIS.

**Harness:** `full/rebuild.sh` rebuilt everything in /dev/shm after the workspace restart (CC sparse checkout + LASzip + rt, ~10 min). New suite step `strip_tags` (main.cpp) = a footprint from an older build. `open/phrases66.py` (41 cases, all pass; "crop the cloud inside the selected polygon" goes to the AI as before). The waterfront LAZ was re-staged from `Downloads\LCM test parts (safe to delete)\new\n00_00…n04_03` (3–4 pieces per call worked this time) and merged with laspy into `/dev/shm/new_scan.laz`; `new/ortho_chunked.py` + `new/overlay_fill.py` (translucent fills) for the sheet.

**Results:** outlines/units unchanged (A/B with the u65 sources on the same kch copy: identical; waterfront 76 / 96,274 m² / 207 units as u65). All shapefile polygons valid (shapely), areas equal the AREA_M2 column; .prj resolves to EPSG:32649 (pyproj). kch 24/19 here vs 23/15 in the u65 table: that table was from the mm-LAZ copy, this run from sample/kch f32 — not a code change.

**Files:** `qAniqAI_update66.zip`, `install_update66.cmd` (pack66.py), `4e70b4cc_footprint_polygons.zip` (shp/shx/dbf/prj ×2, geojson ×2, dxf — the user's scan: chat only), `AI_footprint_u66_polygons.png`.

### Update 66, second part — 3D buildings and polyline → polygon

**Asked:** "can you make the polygon into 3D building too and i want polyline to polygon also".

- `BuildingOutlines::CleanRing()` public (what Triangulate does to a ring), so `extrudedPolygon()` can rely on Triangulate's vertex order.
- **`extrudedPolygon(outer, holes, baseZ, roofZ, ref, name, colour)`:** a closed mesh — roof (Triangulate, facing up), floor (reversed), walls as two triangles per ring edge (outer CCW and holes CW both face out). Per-triangle normals, vertex colours.
- **In `opFootprintLines`:** group "FOOTPRINT 3D buildings - N blocks", hidden by default (its roofs would hide the lines from above; `"show_3d": true` shows it). Per block: base = the lowest ground along the outline; a block without units → one box to the block's median roof; with units → one box per unit to its own roof (`unitPieces`), plus the **remainder** (block minus holes minus units, on a 25 cm mask over the block's bbox, `BuildingOutlines::Extract` with minArea 8 m², DP 0.3 m) as "building N part k" boxes to their own median roof. Boxes under 1.5 m are skipped. Colours: blocks/parts (200,200,192), units (232,196,150). Tags as the polygons (fp_kind "part" for remainders).
- **Saving 3D:** `mergedMeshOf()` (cloneMesh + ccMesh::merge) → `saveMeshesAs()` → `saveOneEntity` (CloudCompare's own savers; OBJ gets the coloured-OBJ writer's texture). Footprint save_as obj/ply/stl/fbx/off/vtk/3ds now means the 3D buildings (las/laz/e57/bin still the slice points).
- **`footprint_3d` op** (`opFootprint3d`): shows the group (hides the fills), saves obj/ply/stl/dxf; shp/geojson go through footprint_polygons. No footprint yet → runs footprint_lines with show_3d. Phrases: "3d buildings", "make the polygons into 3d buildings", "extrude the footprint", "lod1 ..."; not "3d model"/"mesh" without polygon/footprint words (that is the model op), not "3d outline" (building_outlines).
- **`polylines_to_polygons` op** (`opPolylinesToPolygons`): the selected polylines (or those in selected groups) → CleanRing → filled polygons in "Polygons from N polyline(s)" (open ones closed, counted). `"3d": true` → heights from the scan: 5th / 95th percentile Z of the scan's points inside each ring (scan = selected cloud, else the largest; ≥ 50 points needed); `"height"` metres above the polyline's z (or base_z); `"roof_z"`/`"base_z"` outright. Boxes in "3D buildings from N polyline(s)". Saves shp/geojson (records built directly), dxf (layer POLYGONS), obj/ply/stl (the boxes, else the flat fills). Phrases need the "polyline → polygon" structure ("polyline to polygon", "polygons from the polylines", "convert/close/fill the polylines"); "polygons not polylines" stays footprint_polygons.
- `saveFormatsIn()` shared; `footprintGroup()` member. Format lists in the new matchers follow the order named in the prompt (the harness answers file dialogs in order).
- **Checks:** kch — 47 boxes (16 buildings, 19 units, 12 parts), 3.2–86.6 m (the hotel towers); polyline→polygon on the FOOTPRINT group gives the same 24 polygons, heights from the scan within ~0.6 m of the footprint's. Waterfront — 320 boxes (53 + 207 + 60), 3.4–52.7 m; OBJ 12,026 v / 22,778 f. phrases66.py 55/56 (the crop case is the AI's). Harness `select: name:<entity>` + display zoom "selection" gives close-up shots.
- **Files:** `qAniqAI_update66.zip` / `install_update66.cmd` (both parts), `4e70b4cc_footprint_polygons.zip` (+ `4e70b4cc_footprint_3d.obj/.mtl/.png`, `.stl`), `AI_footprint_u66_polygons_3d.png`.

### Update 66, third part — tried on the other scans ("can you try on other file??")

- The workspace restarted between turns again (/dev/shm wiped: harness, waterfront LAZ, orthos); `full/rebuild.sh` ran once more (~10 min). The runner for these checks is on disk now: `fix/run66others.py` (datasets f61 = `/dev/shm/f61.bin`, the 6.1 tutorial CC bin re-staged from `Downloads\LCM test parts (safe to delete)\new\f61_00…06`; layout = `sample/Sample-Layout.bin`; fp = `sample/fp` (the 76 M compound TLS, intensity only); kch).
- **6.1:** 7 polygons / 30,287 m² / 121 units as before; 142 3D blocks 2.9–17 m (2 whole buildings, 121 units, 19 parts); polyline→polygon on its FOOTPRINT group gives the same 7 polygons with the 2 courtyards as holes, heights 8.6–13.8 m. `6.1.a_polygons_3d.zip` (shp ×2, dxf, obj+mtl+png).
- **Sample-Layout** (street-level, walls only): the footprint finds 1 roofed building (3 units) — the rest are facades, so slice lines, as documented. Its 16 reference outlines (polylines at the root of the bin) → "polyline to polygon, 3d" → 16 buildings 2.0–12.4 m standing in the scan (`layout_ref/iso_ref3d.png`): the best demo of that feature.
- **76 M compound** (ground scanner): 3 small roofed buildings (545 m², 6–11 m); the main building has no roof in the scan → lines only. Expected.
- **Fixes from these runs:** (1) `opPolylinesToPolygons` reads the scan in ONE pass for all polygons (a 10 m cell index of their boxes): 355 polygons on 76 M points 117 s → 18 s. (2) A footprint's courtyard lines become holes of their building (matched by fp_block, converted between the lines' own vertex frames). (3) `"open": "skip"` / phrase "closed only" leaves open polylines out; the report counts open lines closed across a gap longer than a quarter of their length (slice wall traces make slivers otherwise). (4) Struct `Item` holds each polygon's ring/holes/heights.
- phrases66: 55/56 (crop = AI). Sheet `AI_update66_other_scans.png`.

### Update 66, fourth part — tree removal taking buildings ("improve the removing tree since its also removed the building")

**Found on the waterfront scan** (tree points dumped with a new harness step `dump_xyz` (`name:Trees (`, `every`), colours recovered from the LAZ by mm-key matching, counted inside the footprint polygons): 30.5 % of the scan went out as trees; 14.4 % of the points inside building polygons were "trees"; 16 of 76 buildings lost over 30 % — Plaza Merdeka's tower whole, roof edges, the DUN podium rim, railings, kiosks, and every car on every street. Cause: crown cubes were purely geometric (scattered + round cluster), and the canopy-region test then dropped whole building labels; photogrammetry makes rough tops, cars and balconies "scattered" too.

**Fix (ccTerrainTools.cpp/.h):** `Moments` gets `g` (green: excess green > greenLimit and G > R) and `gi` (a little green: > kGreyRoof 0.03 and G ≥ R); `addShape(..., rgb)` fills them (the classify op passes `colourOf(i)`; the building_outlines canopy check still passes none). In `finishShape`, for colour scans (`m_colourShapes`): a crown seed must be green (≥ kCrownGreen 0.3 of its points), the cluster counts only scattered cubes at least a little green (≥ kCrownGreenish 0.3), and growth only into such cubes. Measured first: real crown cubes 50–100 % green (median 0.88), building cubes taken for trees 0–5 % (p90 0.5); threshold 0.3 keeps 79 % of crown cubes and 13 % of the wrong ones. Scans without colours: unchanged.

**Results:** waterfront 30.5 % → 22.5 % trees; building points lost 14.4 % → 2.8 %; buildings losing > 30 %: 16 → 1 (a 142 m² one, 36 %). Trees away from buildings 25.2 M → 21.7 M points (−14 %: branches/shaded interiors and non-green scatter; crowns visibly intact). kch 28.9 % → 25.5 % (A/B maps: roofs and tower edges clean, forest and street trees the same). Sample-Layout 5.7 %: crowns out, buildings kept. Report line "Tree test: ..." added. Picture `AI_tree_removal_u66_before_after.png`. Not re-run: Autzen/IGN/Zurich answer keys (no colour → unaffected for Autzen; IGN/Zurich are coloured lidar — would need re-download).

### Update 69 — trees removed whole ("every green tree you see, remove all, cleaner")

**Why:** after update 68 the user's 3D view showed tree skeletons and crown remnants: on photogrammetry a crown is a shell — smooth on top (cubes flat, not scattered), hollow inside, branches/trunk grey — so cube-by-cube crown detection (now colour-gated) left half of each crown plus the trunks (side view `side_new_trees3.png`: ~1,100 points above 2 m left in one 24 m box).

**Changes (ccTerrainTools.cpp/.h):**
- Growth in colour scans: up to `kGrowPassesColour` 10 passes (stops when nothing grows); a grey scattered cube joins by touch when it is not in a building cell (`inBuildingCell` from the cube's column); green(ish) cubes join anywhere; the lidar path keeps its 2 colour-blind passes.
- **Crown columns** (`m_crownCols`, `crownColumn()`): for colour scans, a 2D map at the cube size of the columns with a crown cube, hollow middles filled (non-crown components not touching the map edge, ≤ 100 m²), grown one cube out. In `classify()`: a point not in a building cell whose column is a crown column is vegetation, whatever its cube looks like (so the smooth crown top, the hollow middle, branches, trunk, and anything standing under the tree outside buildings — cars under trees go too).
- Report "Tree test" line says so.

**Results (waterfront):** trees 22.5 % → 25.3 % of the scan; in the test box by the field 1,123 → 224 points left above 2 m (−80 %); left-over points > 2 m up in tree cells away from buildings 2.07 M → 1.32 M (the rest is building parts next to trees: the DUN's overhang, the amphitheatre); tree-classed points inside building polygons 2.8 % → 3.5 % (hedges and eaves beside trees). kch 25.5 % → 26.7 %, roofs intact, crowns solid. Harness `fix/sidecheck.py <run> <x> <y>` draws a 24 m side view of trees vs rest; `new/restview.py` a height map of what is left.
**Files:** `qAniqAI_update69.zip` / `install_update69.cmd` (pack69.py; all sources), `AI_tree_removal_u69_whole_trees.png`.

### Update 70 — Undo / Redo for everything ("can undo and redo everything even not using AI", "like Word")

**Why:** Ctrl+Z only knew the assistant's own actions and Delete; after a native tool (the screenshot showed the clipping box) the console said "Nothing to undo".

**Design (ccAniqAIDlg.cpp, "the steps of Leica Cloud Mapper's own tools and menus"):** CloudCompare has no undo hooks, so the assistant watches from outside:
- `installNativeUndo(window)` (from `installAppWideUndo`): finds the DB tree model (`ccDBRoot`, by class name) and connects `rowsAboutToBeRemoved` / `rowsRemoved` / `rowsInserted` / `dataChanged`; installs the panel as an application-wide event filter (`qApp->installEventFilter`); a 250 ms `QTimer` files steps.
- **A step (`NativeStep`) opens just before a tool runs** — `nativeHook()` sees a QMenu release (`actionAt`), a tool-button release (`defaultAction`), a `QEvent::Shortcut` on a QAction, a click in an item view (DB tree, properties), or Return/Delete in the 3D view while a tool is active. It keeps the cheap state of every entity (`EntityState`: parent/index, name, shown, transform history, cloud flags/fields, a 256-point sample) and, for "heavy" actions (`actionChangesClouds`: anything not in the list of view-only / add-only / move-only entries; unknown plugin actions count as heavy), a full copy (`copyOf`, `cloneThis`, ≤ 40 M points and ≤ 40 % of free memory) or a snapshot of each selected cloud. Light hooks never copy (so a tick box or "Edit > Clone" costs nothing).
- **Tree events:** an entity about to leave with `DP_DELETE_OTHER` has that flag removed so it is detached, not deleted, and the step owns it (`removed`); `rowsRemoved` checks it really left (sorting children emits remove+insert for all rows without removing anything → flag restored, entry dropped); temporary removals (no delete flag: `removeObjectTemporarilyFromDBTree`) go to `tempOut` and cancel against the matching insert; other inserts are `added`. "Close all" (`actionCloseAll`) sets `noKeep`; "Open" sets `noRecord`.
- **Segmentation tool:** on the validate/validate-and-delete buttons or Return/Delete, `keepSegmentation()` copies each tool cloud's visibility table (1 bit a point; the clouds with a visibility table the size of the cloud) and, in delete mode, a `partialClone` of the points that will be deleted. After the tool applies, the step becomes an `InPlaceSplit` (the existing merge-back / cut-again machinery: exact, works on the 105 M-point scan) or, for delete mode, the whole cloud is rebuilt once (`mergeBackInOrder` into the kept part, `setUniqueID` to the deleted cloud's ID) and stands in as a removed entity.
- **Filing (`closeNativeStep`):** once the UI is not frozen (`menuBar()->isEnabled()`, CloudCompare's `freezeUI`), no modal dialog is open and ≥ 300 ms passed (or a tree event happened): compares now against the cheap state and the copies (`sameContent`, full compare) and builds an `UndoRecord` of kind `Native` with: `addedIDs`, removed (`deletedIDs/deleted/places`, place from the step's start), `splits`, `contents` (points changed → copies before/after, restored in place with `restoreContent` = clear + append, same object), `tails` (a cloud only grown, e.g. merge → `resize` back, tail kept), `beforeClouds` snapshots (colours/normals/fields only; made from the copy), `transforms` (history delta, inverse applied with `applyGLTransformation_recursive` to the topmost moved entity), `renames`, `moves` (parent/index changes: drag & drop, sort; applied lowest index first), `beforeVis`, `beforeFlags`. Unrestorable changes (too big, or no copy) are reported in the console and the step is marked "(partly)". A step that changed nothing stays as the baseline (copies dropped) so a later rename/tick box compares against it. Steps are named after the menu entry / tool, or after what changed.
- A tool over the 3D view that adds entities (cross section export, point picking labels) files one step per addition while active; the segmentation step waits for the tool to apply.
- `NativeSuspend` counts the assistant's own tree changes out (runPending, onUndo, onRedo, deleteSelectedUndoable); each of those files a pending native step first. `kMaxUndoSteps` 30 and a kept-bytes budget (`keptBytes()`, ≤ 50 % of free memory) in `pushUndo`. Everything kept is deleted at `aboutToQuit` while the GL windows still exist.

**Tests:** harness `rt nativeundo` (main.cpp: a `ccDBRoot` model like CloudCompare's, hooks sent as events, changes made as the tools make them): removal by a tool, merge (order of the tree restored), set unique colour, scale, apply transformation, segment (split) and segment+delete (rebuilt with the same ID), hide / rename / drag-and-drop / sort from the tree, interleaving with an AI action — all undo/redo exactly. Phrase tests 55/56 (unchanged). AI undo regression on kch OK. Not testable here: the real menus/toolbars/overlay dialogs (class names `ccOverlayDialog`, button names `validButton` / `validAndDeleteButton` from CC's sources at the pinned commit).

**Also in 70:** the tiled 3D model build (ccModelTools `BuildModelTiled`, opMakeModel: sites over 150 m across are built in tiles with 5 m overlap; `"one_piece": true` / "in one piece" builds as before; progress dialog cancel works via `StepProgress::wasCanceled`). kch (22.5 M points, 473 m): 4 tiles of 264 m, 231 s, 6.8 M triangles, half within 7 mm, one point per 18.4 cm instead of 35 cm.
**Files:** `qAniqAI_update70.zip` / `install_update70.cmd` (pack70.py; all sources).
- **View moves (added after "accidentally turn their las"):** a mouse press / wheel / key on a 3D view (`isGLView` by class name, `FromQObject`) opens or re-arms the step with the window's `ccViewportParameters` (`watchView`); every step also keeps the active view's camera at open. At filing, a changed camera becomes `UndoRecord::hasView/viewWin/viewObj (QPointer)/viewBefore`; `viewAfter` is read at undo time. A view-only record is labelled "View moved", merges into a view-only record already on top (one step per run of moves between two edits) and is pushed with `pushUndo(record, false)` so it never clears Redo. Tested under Xvfb (`RT_GL=1 rt nativeundo`, section 8d).

### Update 71 — DSM to DTM and the outline improved, measured ("can you improve the outline? and improve more dsm to dtm")

**DSM to DTM** (ccAniqAIDlg.cpp), scored by the real pipeline through the harness (`rt/fix/dtm_truth.py <tag> [json] [names]`: runs `dsm_to_dtm` saved as ASC on the classified crops in `sample/dtm/` — Autzen stadium / suburb / trees, lidR Topography / MixedConifer / Megaplot — and scores the DTM at the class-2 points, plus ground recall / precision from a `dump_xyz` of "Ground points"):
- **Banks** (`densifyGround`, after `removeRaisedGround` in `csfGround`): cell by cell from the CSF ground outward, a cell with points but no ground takes its lowest point as ground when the slope to the nearest ground cells (≤ 2 cells) is ≤ `bank_slope` (1.0) and the point is ≤ `bank_above` (0.3 m) above the plane fitted to the ground cells within 3 cells; `bank_passes` 8; `"banks": false` turns it off. Report line "Banks: N m² ...". Autzen RMSE 10.5/12.3/12.9 → 6.6/8.3/7.7 cm; >1 m errors 0.32/0.52/0.36% → 0.04/0.03/0.06%; Topography ground found 86.7 → 95.2%. Tried slope 0.7 (worse) and 1.5/0.5 (Topography better 13.6, suburb more wrong ground): kept 1.0/0.3.
- **Fill without CGAL** (`fillDtmByDirections`): the Delaunay path needs CGAL (off in the user's build and in the harness: "triangulation failed" → the old ring-grow + fringe/island cleaning, which left sparse lidar 32–54% covered). Now the default: eight-direction ray fill (IDW of the first hit per ray = linear interpolation across gaps; a cell needs ≥ 5 of 8 directions, so the outside stays empty), then `relaxFilledCells` 40 passes (`"relax"`) to take the star patterns out. `fill_mode: "delaunay"` keeps the CGAL path. Coverage → ~100% on every crop; on the cells both had, RMSE equal or better everywhere.
- **Cloth** default = min(cell size, 1 m) (a 2 m cell made a 2 m cloth: Topography at 2 m was RMSE 119 cm, bias −51 cm → 21 cm / −3 cm).
- Pictures: `AI_dtm_u71_before_after.png`. Error maps: `/dev/shm/dtm/errmaps.png` (gone with the workspace).
- Not done: the remaining Topography p95 24 cm is sparse-data interpolation; "wrong ground" 30–50% on the lidR plots is class-1 (unclassified) points at ground level that the vendor did not label, same before and after.

**Outline** (ccAniqAIDlg.cpp opBuildingOutlines, ccBuildingOutlines.cpp):
- **Tree test first**: buildings by height (no building class) on a scan seen from above now run `classifyCloud` (the "remove the trees" classifier: shape, crown columns, green) and leave its vegetation points (classes 3/4/5) out of the candidates (`vegetationByClassifier`, `"tree_test"`). Gate: a scan from the street (walls, unseen building insides) skips it — the share of unseen holes among the scanned cells (an unseen cell with scanned cells within 3 m on both sides) ≥ 20% → street (Layout 38%, the 76 M TLS 27%, Kuching drone 9.7%). On the street scan the test had made things worse (trees between houses removed → one 697 m² blob). Kuching by height vs its class-6 outlines (`/dev/shm/tmp/score_kch.py`): false buildings 13 (1,529 m²) → 6 (851 m²), IoU unchanged 0.885. Picture `AI_outline_u71_tree_test.png`. Costs the classification (~13 s on 11 M points).
- **Walls-only yards**: `Params::minWallHeight` (3 m, `"min_wall_height"`): an unseen area is filled as a walls-only building only when the tallest thing within a metre behind each border cell is ≥ 3 m (median) — a yard behind a boundary wall or fence is not. Needs `tallAbove` (height above ground of topZ, passed to Extract). On Sample-Layout every walled inside passes (medians 4.4–12 m), so no change there (the 954 m² "Building 3" there is not a walls-only fill but tree blobs joined by the closing: crown share 0.31, green 0.08 — not solved). Also `wallsOnlyCanopy`: a walls-only shape whose scanned top is ≥ 55% crown and ≥ 25% green is a canopy.
- Sample-Layout vs the boss's 16 reference outlines (`fix/score_layout.py`): overall IoU 0.826 before and after (7 buildings; 87+92 still merged; 112/117/127/140 small houses still missed; "Building 3" false).
**Files:** `qAniqAI_update71.zip` / `install_update71.cmd` (pack71.py).

### Update 72 — the DTM without humps and pits ("make it more accurate", screenshot of the Sample-Layout DTM)

**What the screenshot showed (reproduced on Sample-Layout, `/dev/shm/tmp/dtm_layout.py` + `show_dtm.py`):** humps of 1–3 m inside the long shophouse block and pits of 1.5–2.5 m along the west edge. Section views (`layout_sections.png`): the humps were points *inside* the buildings seen through the shopfronts (a floor 3.5 m up, goods, steps — 27 points in 18 m² next to a street with hundreds per m²) that update 71's bank step climbed cell by cell (each step ≤ 45° to the last); the pits were laser reflections in glass under the street (a thin scatter 2–2.5 m down that the cloth took along, with the real street as a denser cluster above it in the same cells).

**Changes (ccAniqAIDlg.cpp):**
- `densifyGround`: a cell joins only when the points within 0.2 m of its lowest number at least 20% of what a ground cell of this scan typically has (`band`, `needBand`) — a surface, not strays. Layout banks 214 → 61 m²; the humps are gone. Truth crops unchanged.
- `robustCellHeights`: when a 0.2 m band at least 0.4 m above the lowest band holds twice its points and half the cell's, that denser band is the ground (reflections under a street). Pits with any real street points in them are fixed.
- `removeRaisedGround` runs again after the bank step (`raised_step`, 1 m, new option).
- `removeDtmBlobs` (grey-scale closing / opening, window `blob_width` 14 m, `blob_depth` 0.3 m, 8-way blobs ≤ `blob_area` 150 m² (pits 300 m²) made empty and interpolated): bumps on dense scans (≥ 30 ground points / m²: terrestrial, mobile, photogrammetry); pits only on laser scans (an intensity field that varies — photogrammetry has no reflections, and on Kuching the pit step had raised the roads between kerbs by up to 1 m). Airborne lidar (sparse) is left alone: with the filter on, Topography went RMSE 18.8 → 57 cm and the stadium 6.5 → 11 (hills and berms flattened), so the gate matters; the final truth scores equal update 71's. `"blob_depth": 0.3` forces the step, 0 turns it off. Report: "N pit and M bump cells taken out".
- Pictures: `AI_dtm_u72_layout_before_after.png`.
- Left: a few small pit marks at the Layout's west edge where the cells hold only reflections (no street points, blob > 300 cells along the facade); the raised yard area at the east (real, 2 m higher).
**Files:** `qAniqAI_update72.zip` / `install_update72.cmd` (pack72.py).


### Update 73 — "improve everything on my AI, and before doing that test on other files"

**Test first (what was run):** the function suite (`rt/suite/run_suite.py`, 838 tests on the small sets, statuses compared with `results_final.jsonl`) and a new **quality sweep** `rt/fix/quality.py <tag> [datasets] [tests]` that runs classify / building outlines / tree removal / DSM-to-DTM through the harness on the public scans *loaded without their class field* and scores them against it (per-class recall / precision, outline IoU against the class-6 raster, trees removed vs class 5, DTM vs class-2 heights; results `/dev/shm/q/<tag>_<dataset>.json`), plus `dtm_truth.py` (the six DTM crops) and `score_layout.py` (the boss's Sample-Layout outlines). The harness `dump_xyz` step gained `"sf": "<field>"` (x y z value) for this. Statuses: no regression (the only changes: LAS saving and Poisson now work in the harness, and two phrase tests below). The quality sweep found the real problems:

| scan | before (u72) | after (u73) |
|---|---|---|
| House (42 m hillside tile, 33 pts/m²) classify | ground recall **10 %**, building precision 19 % (everything was "building"), trees 57 % removed, outline IoU 0.23 | ground 94.7 %, building precision 85.8 %, trees 84 %, outline IoU 0.79 |
| House DTM | RMSE 21.4 cm, bias −9 cm, 79 % of the ground found | 16.4 cm, −4.5 cm, 93 % |
| Zurich (city lidar 66 pts/m²) classify | ground recall 88.6 %, building precision 74 %, vegetation recall 63 % | 98.0 %, 88.7 %, 72.8 % |
| Zurich outlines / trees | IoU 0.73, 2 false; 77 % of the trees removed | IoU 0.88, 1 false; 88 % |
| IGN buildings tile (13 pts/m²) | ground recall 95 %, building precision 76 %, outlines IoU 0.64 (21 false of 56) | 99.6 %, 82.8 %, IoU 0.71 (13 false of 48) |
| IGN toy, Autzen, Kuching | — | unchanged within 1 % (Kuching: ground 96 / 99 %, buildings 99 / 91 %) |
| DTM crops (lidR Topography / Autzen stadium, suburb, trees / MixedConifer / Megaplot) | 18.8 / 6.5 / 8.3 / 7.7 / 5.0 / 5.0 cm RMSE | 13.4 / 5.8 / 7.4 / 6.9 / 5.2 / 4.7 cm |

**Changes (ccAniqAIDlg.cpp unless said):**
- **One ground model for every tool.** `groundGridFor` (classify, trees, terrain, set_class heights, raster "height") and the building outlines' own CSF now call `csfGround` — the DSM-to-DTM pipeline: reflections kept out, raised parts (roofs the cloth settled on) taken out, and the new steep-ground pass — instead of a plain 2 m CSF. The bank step stays off for them (`resetBankSettings(); s_densifyGround = false`: on the Kuching drone survey it climbed 4,000 m² of roofs next to the ground). Cloth: 1 m on airborne lidar (a 2 m cloth bridged the courtyards and lanes of Zurich: 12 % of its ground lost), 2 m on a dense scan (`pointDensity` ≥ 100 pts/m²: photogrammetry, TLS — a 1 m cloth settles on a mall's 17 m parking deck in the Kuching survey, and its roofs were then classed as ground; the deck is 80 m wide with 10 m ramps and its foot hidden under its own overhangs, so neither the raised-parts test nor a platform test by walls / drops / a second cloth could pick it out safely — tried and dropped, see below). The same density rule now sizes the DSM-to-DTM cloth (`opDsmToDtm`: 2 m on dense scans, else min(cell, 1 m) as before): Kuching DTM against its ground class RMSE 32 → 22 cm, > 1 m errors 1.35 → 0.39 %; Sample-Layout streets unchanged (median difference 1 cm; only the interpolated building insides move).
- **Steep ground** (`csfGround`, `groundSlopeMedian`): after the cloth, the median slope of the ground found (2 m cells, robust heights) ≥ 0.07 → the cloth is run again at 0.5 m (or `sqrt(area / 4 M nodes)` when the scan is large; skipped when the cloth size was given or `"steep": false`), then the raised parts / banks again. A coarse cloth is held up on hillsides: on the House tile a 2 m cloth found 9 % of the ground, 1 m 72 %, 0.5 m 93 %; flat town scans are left at 1 m (a finer cloth there starts climbing onto low roofs and cars: Autzen stadium 6.5 → 17 cm at 0.5 m). Report lines: "Steep ground: the ground slopes N % (median), so the cloth was run again at 0.5 m" (DTM) and in the "Ground model: CSF (...)" line of the other tools.
- **DTM on slopes** (`buildDtmGrid`, statistic "robust"): the lowest 20 cm band of a cell lies along its downhill edge, below the ground at the cell's centre (a 1 m cell on a 1:2 slope: 25 cm). After the first pass the local slope of the grid (central differences, same sign on both sides, clamped at 1.5; ridges and valley floors left alone) brings each cell's points to the cell centre and the band is taken again. Topography 18.8 → 13.4 cm (with the finer cloth), House bias −10 → −4.5 cm, flat crops within ±0.3 cm.
- **Platform pass** in `removeRaisedGround` (conservative): the parts are also cut at narrow necks (eroded by 2 cells, relabelled, grown back) and a piece ≥ 100 cells whose edge mostly drops ≥ 2 m to ground seen beside it, or whose rim has walls going down from it (points ≥ 2 m below) round ≥ 40 % of it, leaves the ground; the main part is kept. The emptied cells are kept out of the bank step (`densifyGround(... taken)`). The looser rules tried for the Kuching deck (drops + walls ≥ 15 % of the edge, nothing level beside it; a 5-cell neck cut; a deck test against a 2 m cloth) each took real ground out somewhere (a 14,000 m² piece of Kuching; the whole upper half of the House hillside) and are not in.
- **Walls-only fill only on street scans** (building outlines): the gate below is computed first and `params.unseenFillArea` is 0 when the scan is from above (unless `fill_insides` was given): from above an unseen inside is dense canopy or a courtyard, and on the Mixed-conifer forest crop the fill made 17 "buildings" (1,903 m²) once the tree test ran there; Autzen walls-only fills 34 → 4, the House's 1,451 m² false building was one.
- **Tree-test gate** (building outlines): the "scan from the street" test (share of unseen holes) ran on the outline grid, where a sparse airborne scan (5–13 pts/m², 0.4–0.5 m cells) leaves half its cells empty and looked like a street scan (IGN 31 %, Autzen 37 %: the tree test was skipped there). Now on cells sized for the scan's density (~10 points per cell, 1–4 m), all points, threshold 10 % (Layout 12.5 %, the 76 M TLS ~15 %, airborne < 1 %, the drone roof scan 4.5 %).
- **Roof roughness by density** (classify, `max_roughness` not given): 0.3 m up to 20 pts/m², 0.2 m from 60 pts/m² (linear between). On Zurich (66/m²) a quarter fewer tree points were taken for buildings; a sparse scan at 0.2 m lost roof (IGN toy building recall 93 → 90 %), so it keeps 0.3.
- **Wall side views** (ccBuildingOutlines.cpp `Silhouette`, `WallFaces(..., closeMetres)`): dips in a wall's roof line narrower than 3 m (6 m for a building seen only from the street, `roofUnscanned`) are gaps in the scan — a tree or a lamp post in front, the top of the facade caught here and there — and are closed (1D closing of the skyline). On Sample-Layout the side views went up and down by several metres every half metre (the spiky yellow lines in the user's screenshot); e.g. "Building 1 wall 5" had 29 jumps > 2 m along 60 m.
- **"sample points" on a mesh** (`opSamplePoints`): `MeshSamplingTools::samplePointsOnMesh` with the triangle of each sample; the mesh's colours (texture or vertex colours), normals and the scalar field its vertices show (the DTM surface's Elevation) are interpolated onto the points (`computeInterpolationWeights`), else the cloud is coloured by height — a sample of the DTM surface was a white blob. With a cloud selected the error now says it is already a point cloud and how to subsample it.
- **Mouse wheel over the Properties panel** (`wheelGuard`, from the app-wide event filter installed for undo): the wheel over a drop-down list / spin box / slider that was not clicked is sent to the list it sits in instead (the Properties tree scrolls); in a dialog it does nothing until the control has the focus. In the user's video the wheel over "Current Display" flipped it to "None" and the cloud vanished.
- **Phrases:** "compute the volume inside the selected polygon relative to 25" / "keep the points inside the selected polygon from 2 to 5" were taken for a footprint-polygons job (`localFootprintPolygonsAction` matched "polygon"); inside / within / volume / count / keep / remove / compute / class... now leave it alone (phrases2 tests back to OK).
- Harness: `rt/fix/quality.py`, `eval_all.sh <tag> <binary>`, `outline_layout.py`, `layout3d.py` (front / iso / top shots of the Layout outlines); `runo.py` writes to `/home/claude/rt/out/fix` (disk) instead of /dev/shm, which the compiles need.

**Still open:** the Kuching mall deck is bridged by the 2 m cloth now, but any dense scan with a deck narrower than ~20 m, or a sparse one with any deck, still has it as ground; Sample-Layout outlines vs the boss's 16 references: overall IoU 0.78 with the current scoring (87+92 merged, 112/117/127/140 missed, 77 under-sized at 622 of 857 m²); the harness's Autzen outlines (595 shapes, truth class 6 is only 3 % of the points — the truth is incomplete, not scored); Madison's classes 3/4/11 are not ASPRS (not scored for trees).
**Files:** `qAniqAI_update73.zip` / `install_update73.cmd` (pack73.py; all sources), `AI_u73_quality_before_after.png`, `AI_outline_u73_layout_sides.png`.

### Update 74 — "improve more accurate, much better" + "change CloudCompare entities to Leica"

**Where the remaining errors were (quality sweep on the lidar sets):** a per-point "Why" field (RT_FULL only: `Classifier::lastWhy`, the `Why` scalar field added by classifyCloud) showed, on Zurich, that of the 17,800 vegetation points classed as building, 8,900 were killed by the *roof-clutter* rule (a leafy cube in a roof cell within 3 m under the top = a parapet) — twice as many as the parapet points it kept right — 5,400 sat in cubes that are not scattered (dense foliage looks like a surface at 0.5 m), 1,500 in scattered cubes no crown reached, 1,200 by the *under-the-top* rule. A further 18,500 low-vegetation points went to ground (heights 0.3 m median, under the 0.5 m ground threshold — left alone) and 6,000 hedges away from buildings to unclassified.

**Changes (ccTerrainTools.cpp / .h):**
- **Roof-clutter rule refined:** a leafy cube in a roof cell within 3 m under the top stays vegetation when its column holds three or more crown cubes (`m_leafyColumns`, 1.5 m of foliage stacked): a tree over the roof edge, not a parapet.
- **Hedges and shrubs (`m_shrub`):** scattered cubes stacked without a gap from the ground (lowest cube within 1 m of it, `Moments::above` = the cube's lowest height above ground) 1 to 6 m tall, in a column whose cell top is not a roof more than a metre above the stack (indoor clutter under a ceiling stays out); in a colour scan half the cubes must be at least a little green. Vegetation whatever the building rules say (the crown test wants a round cluster of 30 cubes, which a hedge along a wall never is). Modest on its own (+0.6 % on Zurich; most of the missed points sat under the clutter rule), kept because it is right where it fires.
- Zurich: vegetation recall 72.8 → 78.4 %, trees removed 88.4 → 94.4 %, building recall 97.6 → 96.4 % (building precision 88.7 → 90), outline IoU 0.88 → 0.91 (0 false). House, IGN, Autzen within 0.3 %; Kuching (photogrammetry, green test) vegetation 87.2 → 88.0 %, building recall 98.9 → 98.7 %.

**Sample-Layout outlines (the boss's 16 reference lines; `fix/outline_layout.py`, `score_layout.py`, `/dev/shm/q/layout_ref_vs_ours.png`):** update 72 and 73 give the same 7 buildings (overall IoU 0.781). Now 0.826:
- **Yards filled on street scans** (`Params::fillYards`, `"fill_yards"`, on when the scan is from the street): the walls-only fill no longer stops at cells where the ground shows through gaps and gateways — an area closed in by walls (≥ 75 % of its border, walls ≥ 3 m) is the building's, yard or not; the leak test (erosion by the throat, no touch of the grid edge, ≤ `fill_insides` m²) still keeps streets and open squares out. Reference block 77 (857 m²): 622 m² jagged, unsquared → 817 m², squared, IoU 0.72 → 0.95; the false 937 m² "Building 3" (a pitched roof plus a walled yard of trees at the east edge) now comes out as an unsquarable 2,030 m² shape and is left out with the trees. The 76 M TLS street scan: 4 buildings, 3,720 → 3,896 m² (same buildings). From above the fill is off anyway (update 73).

What is left and why it was not changed:
- 87/145/167 (one building drawn at three contour levels) and 92/150 (its annex, roof 1.2 m lower) come out as one outline: a finer height split (1 m) with pieces joined back unless both sides are flat plateaus split the shophouse block 107 (flat roofs at several levels, one building for the boss) instead — tried in two forms, both dropped (overall 0.72 / 0.63).
- 112 / 117 / 127 (small houses at the scan's south edge, in a jumble of walls and trees) and 140 (a 1.4 m hut) are missed.
- The 3D side views are unchanged from 73 (block 77 now has a squared top, so its side views sit on straight walls).

**"Leica" instead of "CloudCompare" (user: "change CloudCompare entities to Leica", then "remove any copyright that does not have the Leica name"):** `cc_patches/leica_names.ps1` (PowerShell, run by `install_update74.cmd` on C:\cc-git\CloudCompare before the build) replaces 19 exact texts in CloudCompare's own sources — window title, "CloudCompare started!", the restart messages, "CloudCompare entities (*.bin)" (BinFilter.h), the "too old" BIN error, the generated-by tags written into PLY / OBJ / LAS files (`generating_software`), the main window / command line / About / global shift / plugin info dialog strings — with "Leica Cloud Mapper". Each is applied once (a second run finds nothing), BOM and CRLF are kept, a file or text that is not there is reported and skipped (the user's checkout is at commit 4f324ad; all 19 texts were checked against a later checkout). Not touched: licence headers, the GPL notice and www.cloudcompare.org link in the About box, the "(CloudCompare Team)" author credit of the core plugins, QSettings names, the XML / translation-file names (`CloudCompare_xx.qm`). The plugin's own BIN saves use `BinFilter::GetFileFilter()` instead of the literal, and its messages say "Leica Cloud Mapper" where they said CloudCompare (command_line help, STL note, Poisson message), `info.json` too. The header change makes the whole program rebuild once.

**Open from the user:** "it's more broken than before" with a screenshot of the Layout outlines from above (green squared / white true edge / yellow side views / cyan bottoms / orange doors) — asked which part; the plan-view outlines are identical to 72 in the harness.
**Files:** `qAniqAI_update74.zip` / `install_update74.cmd` (pack74.py).

### Update 75 — "outlines very accurate, improve everything, doors and windows" + star building + "wireframe for each building, 1 million" (both: full-detail points and roof lines) + "save as glb"

(The session was cut by a workspace restart mid-way; "re do it again" = resumed. Lost /dev/shm, rebuilt with `rt/full/rebuild.sh`.)

**Measuring the outlines against the facades** (`rt/acc/wallacc.py <lines.tsv>`: for every edge of each top outline, the densest band of upper-floor points within ±2 m across it = the facade as scanned; `rt/acc/facade.py <lines.tsv> <png> <building> [walls]`: the points within 1.2 m of a wall projected onto it, with the side view, windows and doors drawn; `rt/fix/layout_below.py`: shots without the cloud, from below / iso, as in the user's screenshot - new harness step `{"hide": "main"}` / `{"show": ...}`). Update 74 on Sample-Layout: the shophouses seen only as walls within 5 cm of their facades, the two low houses with the roof seen from the street 0.4 to 1.9 m inside them on every side (their outline came from the roof cells, the roof seen only on its near slope).

**Changes (ccAniqAIDlg.cpp / ccBuildingOutlines.cpp / .h):**
- **Street scans: every building fitted to its facades** (6e, `fitStreetWalls` = `fromStreet`): before, only buildings "seen only as walls" (`roofUnscanned`); now also those whose roof was seen from the street (reach 2.5 m, 2.5 m outwards). Layout: 43 edges with a facade, |offset| median 0.10 → 0.05 m, mean 0.33 → 0.23 m; boss's reference 0.826 → 0.837 (135: 0.76 → 0.84). Report "Fitted to walls: N buildings (k seen only as walls, j with the roof seen from the street)".
- **No white "true edge" under a building fitted to its facades** (unless `"both_lines": true`): the facade is the outline there; its traced roof edge wandered 1-2 m inside (the white wiggles in the user's screenshot).
- **Roof edges at full detail, from above** (new 6f, `"fit_roof_edges"`, not on street scans): each side of a squared outline is moved onto the roof's edge as the points show it - every half metre the second-outermost roof point (points at least halfway up the building, the building's cells + 1 m, up to 1 M a building) plus half the point spacing, a robust line, corners where lines meet (`SnapToWalls(..., edgeSpacing)`, a new mode of the wall fitter; ±1 m, 5° turn max, skipped when the spacing is over 0.7 m). Point-level IoU (`rt/acc/ptiou.py`: points within 3 m of the outlines, class 6 vs inside): House 0.815 → 0.846, IGN toy / Zurich / IGN bld +0.1 to +0.5 %, fewer ground points inside the outlines everywhere. (The 1 m raster IoU in quality.py drops a little - its truth cells are biased half a cell outwards; quality.py now scores only the main "Building N (" lines and has `score_outlines()`.)
- **Top outline drawn at the roof edge** (eaves: median top of the cells within 1 m of the outline), not at the 95 % top: a star-shaped hall's outline floated 26 m above its eaves at the spire's height. `"z": "top"` gives the old height; metadata "Eave Z".
- **Star / round / cut-out buildings**: the crown test now runs on a cloud with almost no ground (a segmented building): without it a building that cannot be squared went with the trees (the user's `kch_cbd.1.las.segmented`: 4 bits of 199 m² → one building of 6,279 m², 64 corners following the ring of cone roofs). A shape judged canopy is no longer rescued as "a building of its own shape" (the else-branch did not check `canopy`: IGN tile 623 m² clump of trees). New canopy rule: crown share ≥ 0.15 and less than 60 % of its cells scanned (sparse airborne tree groups). IGN bld raster IoU 0.698 → 0.736, false 4 → 3; Autzen false 45 → 38.
- **Roof wireframe** (`BuildingOutlines::RoofWireframe`, with all sides, `"roof_lines"`): the roof points (own cells, ≥1.5 m up, up to 1 M a building) on a height grid (~4 points a cell, 0.25-1 m), local plane fits (1.5 m windows), planes grown from the smoothest cells (12 cm, 12°, ≥3 m²), borders between planes split into stretches; where two planes cut each other along the border (gap ≤ 30 cm, ≥ 8° apart, the roof at the line's height along half of it) a ridge (level) / hip (sloping) / valley (concave), where they jump ≥ 0.5 m along a straight border ≥ 2.5 m between planes ≥ 5 m² a step. Drawn per building ("Building N roof lines (r ridges, h hips, v valleys, s steps; p roof planes)"), DXF layer BUILDINGS_ROOF_LINES. Checked on hillshades (`rt/fix/rooflines.py <tag> <dataset> [crop]`, `PX=`, `DRAW_ONLY=1`): Zurich sawtooth / gable ridges on the ridges; the House "ridge" is really a 0.8 m step (profile `rt/acc/profile.py`); the star's 8 radial creases. Curved surfaces give some extra lines.
- **Windows and doors** (Openings, debug picture with `RT_WALLDBG=<dir>` under RT_FULL: wall grey, dark blue, recessed green, empty red, in front magenta, rejected pieces dotted by reason, WALLDBG lines): panes parted by a mullion under 30 cm are one window; a tall gap two cells wide is kept open (louvre panes were closed as speckle); a patch with one band top to bottom is split at its open rows (two windows joined by a recessed spandrel), the strips between floors are not thrown away; ragged patches (< 55 % filled) are cut at thin links; the wall round an opening must be seen solidly (≥ 60 % for an empty one, 35 % for a dark / recessed one) - holes in walls caught at a grazing angle are not windows. Layout 141 → 150 windows, 31 doors.
- **GLB export** (`writeGlb`, `GlbFilter` registered at start-up as "glTF binary (*.glb)", so File > Save shows it too; `"save as glb"`, `max_points` default 20 M): meshes (vertex colours / the field shown, normals, textures per material with JPEG/PNG embedded, UV v flipped), clouds as POINTS with colours (KHR_materials_unlit), polylines as line strips / loops in their colour; Y up, centred on the middle (offset in asset.extras.offset_xyz and the report). Khronos glTF validator: 0 errors 0 warnings on a cloud, the DTM surface, outlines and a textured OBJ (`rt/fix/glbtest.py`, validator in /tmp/claude-0/gv).

**Sweeps:** eval_all u75base vs u75n / u75s: classify, trees, DTM identical; outlines as above; Layout 0.837 (u75n had 0.402 from a looser own-shape threshold for large shapes - reverted, the east tree yard came back as a 2,362 m² "building").
**Files:** `qAniqAI_update75.zip` / `install_update75.cmd` (pack75.py), `AI_u75_star_building.png`, `AI_u75_windows_before_after.png`, `AI_outline_u75_layout_3d.png`.

### Update 76 — "for the glb I want any file I want as glb"

- **GLB takes anything:** `GlbFilter::canSave` is true for every type (what has no geometry - a label, a viewport - is left out); a sub-mesh goes in when it is what was selected; "save everything as glb" (`target: all`) writes all that is loaded (shown) into one GLB (before: everything only as bin); "gltf" is read as glb.
- **New operation `convert`** (`opConvert`): files on the disk to another format without loading them into the tree - `"source": "files"` (pick any files the program opens: the import filter list) or `"folder"` (`"recursive": true` for sub-folders), `"format"` (glb by default, any writable format; non-GLB formats take the file's largest cloud or mesh that the writer accepts), next to the original (`"output_folder"` to put them elsewhere; existing names get " (2)"; `"overwrite": true`), `max_points` for GLB. Each file is loaded with auto shift / no dialogs, written, freed; a file with nothing 3D (a text file that parses as one point) is reported, not written. Phrase recogniser `localConvertAction` (needs "files" / "every file" / a folder and "to/as <format>"; job words - outlines, classify, DTM, trees, tiles... - go to batch; "save all the clouds as las" stays a save). Model prompt: save / convert docs and examples.
- Tests: `rt/fix/convtest.py` (folder of LAS, LAZ, OBJ+MTL+PNG, a text file; picked file; everything; a sphere) - every GLB passes the Khronos validator (0 errors, 0 warnings); the 18.5 M-point Sample-Layout.bin (cloud + 16 polylines) converts in 39 s to a 283 MB GLB, valid. Suite (430 tests, small sets + phrases) unchanged from update 75.
**Files:** `qAniqAI_update76.zip` / `install_update76.cmd` (pack76.py).

### Update 77 — "improve everything inside AI"

**Lidar return numbers** (Return Number / Number Of Returns, as the LAS reader names them; the harness got `"fields": {name: u8 file}` in a dataset spec, and `zurich_r`, `house_r`, `ign_bld_r`, `ign_toy_r` in run_suite DS with the returns written from the LAZ files to `<set>/rn.u8`, `nr.u8`; Madison's LAZ order differs from its f32, left out). Measured first (`rt/acc/retan.py`): in 1 m cubes, ≥ 50 % not-last returns holds 90-97 % of the vegetation points and 5-13 % of the building points (roof edges), and most of the remaining classify errors (Zurich vegetation → unclassified / building, House trees → unclassified).
- `PointClasses::Classifier::addReturn / multiReturn` (metre cubes, ≥ 3 points, ≥ half not-last): outside building cells such a cube is foliage (`leafy`), so a point that would be "unclassified" becomes vegetation. `classifyCloud` feeds it when both fields are there and the data has more than one return; `"use_returns": false` turns it off; report line "Lidar returns: ...". Results (classify vegetation recall / precision, trees removed): House 84.1 / 88.3 → 94.8 / 88.7, trees 84 → 95 %; Zurich 78.4 / 95.8 → 81.0 / 95.5, trees 94.4 → 97.0 % (building points removed 2.7 → 3.1 %); IGN toy 99.1 / 91.5 → 99.5 / 89.9 (161 unclassified → low vegetation, 101 building-edge points → vegetation). Ground and buildings unchanged.
- Building outlines' crown test: the share of a shape's top points that are not-last returns (`nlShare`, RT log "not-last"): canopy at ≥ 0.4, or ≥ 0.3 with a little crown or green (roofs 0.03-0.16, a 1,700 m² roof with many edges 0.25; tree clumps 0.33-0.95). Zurich: the 26 m² "building" (a tree top) the returns-based tree test had let through is gone, IoU 0.892; IGN bld false outlines 3 → 1, IoU 0.732 → 0.749 (one more small truth building counted missed - it was under the removed 119 m² tree shape).

**Speed:**
- `cachedCsfGround`: the CSF ground of the last cloud (pointer, size, a 512-point coordinate signature, cloth / threshold / rigidness / cloth-given) is kept and reused by classify, tree removal and the outlines (`groundGridFor` and the outlines' CSF both go through it); report "... - the ground found for this cloud a moment ago, reused". Autzen (10.6 M points): outlines 208 → 143 s (its tree test reused the outlines' ground), classify right after 120 → 46 s. The DSM-to-DTM ground (banks on) is not cached.
- `Classifier::finishShape`: the two heavy loops (3×3×3 moments → scattered / flat cubes, the 5×5×5 crown cluster test) run in parts on every core (`parallelParts`, std::thread, ≤ 16); identical classes on Zurich, House, IGN toy, Kuching (0 points differ). Harness has 2 cores; the user's PC more. (CSF itself already runs on OpenMP in the CloudCompare build - CMakeExternalLibs sets the flags globally; the harness build has no OpenMP, so its CSF times are single-core.)
- RT_FULL: `STEPTIME` lines from the outline tool's steps and from StepProgress (classify etc.).

**The AI chat (Gemini):** the request body is kept (`m_lastBody`, `postRequest()`); 429 / 500 / 502 / 503 / 504 / no connection → tried again after 3 s and 8 s ("Gemini is busy (503) - trying again in 3 s..."); a model that is not found (404, or 400 naming the model) → `gemini-flash-latest` (Google's alias for its current Flash model) once, saved in the settings, with a note; 2-minute transfer timeout; clearer errors for a bad key (400 "API key") and a used-up quota (429).

**Checked:** eval_all u77d (all sets without returns) vs u75s; quality on the `_r` sets; suite (small sets + phrases) vs u76.
**Files:** `qAniqAI_update77.zip` / `install_update77.cmd` (pack77.py).

### Update 78 — long section and cross sections along a line; new AI icon

**What it does** (`operation: "sections"`, also `cross_sections`, `cross_section`, `long_section`, `profile`): the selected polyline(s) (drawn with the polyline tool, or imported DXF / SHP) are the centre line; the scan is the selected cloud, or the largest shown cloud the line crosses; with no line selected, the newest polyline in the tree that the AI did not make (not an outline, contour, section...) is used and the report says so.
- Long section along the line: chainage 0+000 from the first point (`start_chainage`), a level every `long_step` (min(1 m, interval / 10)), in a ±0.5 m band.
- Cross sections every `interval` m (20) at round chainages (0+020, 0+040 ... from `start_chainage`), plus the start and the end (`at_vertices` adds the bends, square to the bisector there), `width` m wide (30; or `half_width` / `each_side`); levels every `step` (a round 0.05 / 0.1 / 0.2 / 0.25 / 0.5 m from the point spacing) in a slice `thickness` thick.
- Levels: the points within +0.3 / −0.5 m of the ground model (the file's ground class, or CSF; `source: "csf"`); where none, the ground model's level, but only in gaps (under something standing there, or ≤ 3 m between scanned bins - never past the edge of the scan). Points never used: the file's noise classes (7, 18) and `deepNoiseMask` reflections; when the file has a ground class and reflections, the model is built from class 2 without them.
- **Hollows:** a stretch 2 m or more under the ground beside it (both sides, or running to an end of the profile) with a *flat, dense* surface over it at the level beside it (≥ 40 % of its bins with ≥ 3 points within 30 cm of the line between the edges - more for an open end - and std ≤ 10 cm; leaves 3-5 not counted) takes the surface's levels, "surface" in the CSV, report line "Hollows: ...". Found on the user's Kuching drone scan: a ghost layer 4-5 m under the road by the covered walkway (partly class 2) put a 5.5 m dip in the long section and 4 m slots in the cross sections; now flat road. Open drains, ditches, valleys stay (no flat surface over them).
- "Top of what stands on it" (grey): highest point per bin, drawn where > 0.3 m above the ground, cut off `top_height` (3) m above the highest ground; on the cross sections by default (`top`), off on the long section (`long_top`), where trees and buildings along a road would squash its levels.
- Output: group "Sections - <line>" in the tree with the long section (orange) and every cross section ("CH 0+020", green) as 3D polylines on the ground; one save dialog → `<name>.dxf`, `<name>.pdf`, `<name>_cross_sections.csv`, `<name>_long_section.csv` (`save_as` any of dxf / pdf / csv; default all three).
- DXF (R12): metres along / across, levels × the vertical scale above the datum written under each (long ×10 `vertical_scale`, cross ×2 `cross_vertical_scale`); layers SEC_GROUND, SEC_SURFACE, SEC_GRID, SEC_DATUM, SEC_CL, SEC_TEXT, SEC_TITLE; level and chainage / offset rows under each, the long section on top, cross sections three to a row below.
- PDF (A3 landscape, `writeSectionsPdf`): true usual scales and 3 mm texts whatever the scale. Long section: the largest scale ≤ 1:1000 that fits the page width, else 1:1000 (1:2000 past 10 km) in pieces of whole intervals; the vertical exaggeration is lowered (10 → 5 → 2.5 ...) if the levels would not fit. Cross sections: one scale for all, stacked down 1-4 columns like a drawing sheet (each as tall as its own levels), the largest scale that keeps about one page per four sections; scales in the corner of each page; legend in the header. The level lines are spaced for their labels (`niceStep(range, 1.8 h / v)`).
- CSV: Line, Section, Chainage, Offset (+ right looking along the line), Easting, Northing, Ground level, From (points / model / surface), Top level; long: Line, Chainage, Easting, Northing, Ground level, From, Top level.
- Phrases (`localSectionsAction`, before the slice and batch matchers): cross section(s), x-section, sections across, long / longitudinal section or profile, L-section, chainage, keratan rentas / melintang / memanjang; "every N m", "N m apart", "setiap N m"; "N m wide", "N m each side", "N m kiri kanan"; vertical exaggeration / scale N; start(ing) at ch 1+200; at the bends; ground only; dxf / pdf / csv. "cross section" alone (the clipping-box tool) is not taken.
- Speed: one pass over the cloud through a 2 m cell index of the sections and the line (a second one only when hollows are found): Kuching 22.5 M points, 167 m line, 10 sections: 2.5 s.

**AI icon:** `qAniqAI/images/aniq_ai.png` (128 px, "Leica 3": dark graphite chat bubble with a Leica-red rim #EC1D42, white "AI", red sparkle), chosen by the user from 3 + 3 options for being easy to find on the toolbar and in the menus; the chat panel window shows it too (`setWindowIcon`), and the toolbar tooltip starts with **AI Assistant**. The `.qrc` already listed the file; the install script deletes `QANIQAI_PLUGIN_autogen` so Qt's resource compiler runs again. Drawing script: `rt/icon/make_icons.py` (`leica3()`).

**Checked:** Kuching (22.5 M points, 167 m line with a bend, 10 sections, 2.5 s), Autzen (1,049 m line over the creek and river, 54 sections, 1.9 s: gaps over the water, no levels made up past the scan; PDF 3 + 10 pages), House without classes (CSF ground; a hollow there was the CSF model under the real ground - true class-2 points sat on the "surface" found); 9 phrases incl. "keep a 10 cm slice at 1.2 m" (still a slice) and "open the cross section tool" (not taken); DXF audited with ezdxf (0 errors); suite small sets + phrases (430 tests) identical to u77. The plugin entry file (`qAniqAI.cpp`, not in the harness) syntax-checked against the plugin stub headers.
**Files:** `qAniqAI_update78.zip` / `install_update78.cmd` (pack78.py); pictures `AI_icon_options.png`, `AI_icon_leica_options.png`, `AI_u78_sections.png`.

### Update 79 — DSM to DTM like PCI Geomatica (the user's YouTube tutorial)

The video ("Tutorial Filtering DSM to DTM Hasil Foto Udara Menggunakan Aplikasi PCI Geomatica", Papua Mapping Center) runs PCI's DSM2DTM on a DSM raster from aerial photos: terrain filter (object size, gradient, terrain type), bump / pit filters, median, clamp, then touch-ups with polygons (DEM editing) and before / after comparison. Parameters as documented by CATALYST (DSM2DTM / DEM Convert pages).

**Open a DSM / DTM raster** (`open_raster`, also `open_dsm`, `load_raster`...; phrases "open the dsm geotiff", "load the tif", "import dem"): new `ccRasterIO.h/.cpp` (`RasterIO::Read`, no GDAL): GeoTIFF and BigTIFF, both byte orders, strips or tiles, 8/16/32/64-bit integers or 32/64-bit floats, uncompressed / LZW / Deflate / PackBits, predictor 2 and 3 (floating point), band 1 of several (pixel or band interleaved), GDAL_NODATA (and float min/max as no data), tie point + pixel scale or the transformation matrix, PixelIsPoint, EPSG from the GeoKeys; Arc ASCII grids. JPEG / LERC / ZSTD / WebP: a clear message to export again with LZW or Deflate. Checked against rasterio/GDAL on 14 variants (identical sums, corners, nodata counts). A cloud with a point per cell at its centre (blocks of cells, their highest, above `max_points` 50 M), "Elevation" field, shifted like the app does with large coordinates; metadata `LCM.rasterCell`, `LCM.rasterPath`, `LCM.epsg`. A geographic raster (degrees) gets a note to reproject.

**DSM filter** (`dsm_to_dtm` with `method: "filter"`; the default for a cloud from `open_raster`; any filter setting also picks it): `TerrainTools::FilterDsm` (plain C++, testable alone - `rt/dsm/drv.cpp`):
1. holes inside the data filled (up to 20 m; water and areas not flown stay empty - an unlimited eight-direction fill had drawn X patterns over the unflown corners of the Kuching survey);
2. terrain filter, SMRF-like: openings (square, van Herk / Gil-Werman: a few operations a cell whatever the window) of radius 1, 2, 3 ... growing by a third up to object_size / 2; a cell lowered by more than terrain_slope x radius is standing on the ground; each part taken out whose sides are gentler than `gradient` almost all round (< 25 % steep edge cells; 40 % mountainous) is a hill and goes back (not on flat); then the provisional terrain (filled) and every cell judged against it: within `elevation_threshold` (0.3 m) + 1.25 x its slope x cell it is ground;
3. bump / pit filters ([size cells, gradient deg] pairs, negative size = before the terrain filter), hybrid median (7; negative = plain), clamp [size, %].
Everything taken out is filled by `pushPullFill` (a pyramid of averages then bilinear from the coarser level, then relaxed) - the eight-direction fill made star patterns under large buildings (the Kuching star building).
Presets by `terrain`: flat (objects 150 m, gradient 25, slope 0.12), hilly (100, 35, 0.15, default), hilly_aggressive (150, 30, no hill test), mountainous (80, 50, 0.3). `scene` words map too.
Measured (`rt/dsm/plug_tif.py`, DSM GeoTIFFs made from 6 classified lidar sets - highest point per 1 m, like a photogrammetric DSM; RMSE at the true ground points, all / where the DSM sees the ground): filter 18.9/9.1, 23.5/7.6, 26.5/7.0, 31.3/18.9, 13.3/10.0, 34.7/4.0 cm (Autzen stadium, suburb, trees, Topography, MixedConifer, Megaplot) vs CSF on the same DSMs 12.9/8.4, 27.7/9.1, 37.6/7.8, 30.6/19.8, 12.7/11.6, 214/14.5 - mean 24.7/9.4 vs 56.0/11.9. On lidar point clouds CSF stays better (5-13 cm vs 6-21) and stays the default there. Tried and left out: a 1-cell buffer round objects (Topography 31 -> 145 cm), no hill test (stadium seen 9 -> 17 cm), slope 0.1-0.12 (stadium 88 cm). Deep-noise masking is only for laser scans in this path (it took the ground seen through canopy gaps for reflections on Megaplot: 313 -> 35 cm once off).
Kuching drone DSM GeoTIFF (0.25 m, 1892 x 1855): 1,572 objects (38,000 m²) in 7 s.

**Outputs:** `dsm: true` - a clean DSM (highest point per cell, single-cell spikes > 2 m out, holes up to 20 m filled) as "DSM x m (clean)" (hidden) - also on the CSF path; `ndsm: true`; `save_as: "tif"` writes `<name>_DTM_<cell>m.tif` (+ `_DSM_`, `_nDSM_` when asked) and `<...>_before_after.png` (DSM hillshade with what was taken out in red | DTM hillshade); EPSG from the raster or `epsg`. "Taken out (buildings, trees...)" cloud (hidden; red terrain filter, orange bumps, blue pits). Ground / off-ground points = within the elevation threshold of the DTM. DTM points carry `LCM.dtmCell / OriginX / OriginY / Cols / Rows / Source / Contours / epsg`; a dsm_to_dtm request on a DTM itself with save_as tif / asc saves its grid instead of making a DTM of a DTM.

**Touch-ups** (`edit_dtm`, phrases "remove this building from the dtm", "clean the dtm inside the polygon", "put back the hill", "flatten the pond (to 127 m)", "touch up the dtm"): the selected closed polyline(s) and the DTM (or the newest DTM under the polygon): `remove` (fill from the ground round, push-pull), `restore` (the source cloud's lowest 20 cm / the raster's own heights - PCI's Smart GeoFill), `flatten` (the 10th percentile of the cells round it, or `level`). A new level "DTM x m (edited)" with surface and contours; the old one hidden.

**DSM to DTM menu window** (qDsmToDtm): Method (DSM filter / CSF; the filter for a DSM raster by default), Terrain type (sets the tutorial values), Object size, Gradient, Median, bump and pit filters (7, 5), clean DSM + nDSM, Save GeoTIFF; CSF settings only shown for CSF; the raster's own cell size by default. `qDsmToDtm/CMakeLists.txt` compiles ccRasterIO too.

**Checked:** raster reader vs rasterio (14 files); the six truth sets end to end; Kuching; phrases (10, `rt/dsm/phr79.py`); suite small sets + phrases vs u78. `qDsmToDtm.cpp` and `qAniqAI.cpp` syntax-checked (not in the harness).
**Files:** `qAniqAI_update79.zip` / `install_update79.cmd` (pack79.py; new files ccRasterIO.h/.cpp in the checks); picture `AI_u79_dsm_to_dtm.png`.

### Update 80 — the CloudMapper tutorial result on any LAS / LAZ (the user's PostTerra CloudMapper screenshot)

The screenshot: CSF on the raw cloud (ground points / off-ground points), DTM_1m and DTM_5m, CSF again on the off-ground points ("off-ground points…_csf"), shown as the low points in blue and the rest coloured by Coord. Z (blue > green > yellow > red) in an iso view on a light grey to black background.

**`ground_vegetation`** (also `ground_and_vegetation`, `vegetation_by_height`, `csf_workflow`, `tutorial_workflow`; `opGroundVegetation`, on the first selected cloud):
1. ground / off-ground: the file's class 2 when it has ≥ 500 points and ≥ 2 % (7 / 18 noise left out of both), else `csfGround` (cloth 2 m at ≥ 100 pts/m², else 1 m; threshold 0.5; rigidness 2; raised parts taken out as in dsm_to_dtm); `source: "csf"` forces CSF;
2. `DTM_1m` and `DTM_5m` (`cell_sizes` changes them) by `buildDtmGrid` (despike, 30 m fill, surface), each a level with the point-per-cell cloud + surface and the usual `LCM.dtm*` metadata, hidden;
3. `CSF::Apply` on the off-ground points (cloth `second_cloth_resolution` 2 m, `second_class_threshold` 0.5) → group "off-ground points_csf": "ground points" RGB (0,0,220), "off-ground points" with SF "Coord. Z" (global Z) on the default scale, point size 2 both; the colours spread over 0.5–99.5 % of the values (saturation) so a bird or a wire doesn't squeeze the trees into one colour; `colour_by: "height_above_ground"` uses the height above DTM_1m instead (sloping ground); `colour_bar` shows the scale. (CSF's partialClone copies the hidden state of its source - both clones are enabled explicitly.)
4. the source cloud hidden, iso view, zoom fit, background (235,235,235) → black (`tutorial_background: false` keeps it; "background default" puts the Leica red back), the vegetation cloud selected; report with the counts, DTM sizes and ranges and the vegetation's height above ground (99.5 % and mean, sampled ≤ 200k).
Phrases (`localGroundVegetationAction`, first after the sections in the chain): "do it like the tutorial", "like this picture / screenshot", "same as the screenshot", "ground and vegetation", "separate ground and trees and colour it by height", "vegetation coloured by height (above ground)", "csf twice", "cloudmapper workflow"; "keep my background", "height above ground / agl / tree height" set the options. Not taken: "colour by height", "classify ground and vegetation", "remove the trees…", outlines / sections / contours / volume, and a "like the video / picture" that names another job (dsm, dtm, pci, raster, tif, filter, mesh, model, building…) - "dsm to dtm like the video" stays dsm_to_dtm. Welcome list and the build line mention it.
**Checked:** MixedConifer (class 2 and CSF), Megaplot, Autzen trees (2.25 M, 4 s), House, Kuching (22.5 M points, 7.5 s) with GL shots; phrases 13/13 (`rt/gv/phr80.py`); suite (small sets + phrases) identical to u79 (430 tests).
**Files:** `qAniqAI_update80.zip` / `install_update80.cmd` (pack80.py), picture `AI_u80_ground_vegetation.png`; tests `rt/gv/gv80.py`, `phr80.py`, `pic80.py`.

### Update 81 — the CloudMapper video look (the user's three screenshots of youtube.com/watch?v=UOu3VWebg20)

The video page itself could not be read (YouTube refused the fetch); built from the three screenshots: (1) the 1 m DTM point grid "ground points.raster(1).segmented" coloured by height, green low > yellow > orange/red high, no blue; (2) "off-ground points" of the second CSF coloured by height standing on that grid shown in dark points ("ground points" of the second CSF unticked); (3) the grid alone in dark points. Perspective view, background white (≈251 at the top) fading to black. Tree: CM_Merge…bin > ground points.raster(5), DTM_5m, DTM_1m…, off-ground points…, "off-ground points.segmented.clone_csf" > off-ground points, ground points, ground points.raster(1).segmented.

**`ground_vegetation` now** (same steps as 80, then):
- the finest DTM (1 m) cloned as **"ground points.raster(1)"** into "off-ground points_csf" (order off-ground points, ground points, raster - as in the video): SF "Coord. Z" (global) on the new **"Green>Yellow>Red (CloudMapper tutorial)"** scale (`tutorialHeightScale`, 0 green, 0.5 yellow, 1 red) and RGB (25,25,25) for the dark look; point size 2;
- the vegetation's height field uses the same scale (`addHeightColours`: replaces a field of the same name, 0.5–99.5 % saturation);
- `show` (string): `trees` (default, picture 2), `dtm` (picture 1), `dtm_plain` (picture 3), `low` (update 80's look: trees + blue low points, no grid), `all`; `applyGroundVegetationLook` sets which clouds are enabled and SF vs RGB on the grid; `display: false` skips the view change;
- display: `projection` perspective (default), iso, zoom fit, then `backOffPerspective` steps the camera back 0.35 × the cloud's diagonal (zoom-to-fit in perspective lets the near corner run off the bottom); background (255,255,255) → black (`tutorial_background: false` keeps it).
**`ground_vegetation_view`** (`tutorial_view`, `show_ground_vegetation`; `opGroundVegetationView`): the newest "… - ground and vegetation" group in the tree (`newestGroundVegetation`), `show` as above, `zoom: true` zooms to fit. Phrases (`localGroundVegetationViewAction`, only when such a result exists, right after `localGroundVegetationAction`): start with show / display / view / see / switch to / colour / change, no job words (make, save, remove, classify, contours, section, volume, outlines, class N…): blue / low points → low; everything → all; trees / vegetation / canopy / off-ground → trees; dtm / dem / ground grid / terrain / raster / ground + black / dark / plain / no colour → dtm_plain; else dtm. Welcome list: "*do it like the tutorial* … then *show the dtm coloured by height*".
**Checked:** Topography (hilly, 286 m, CSF), MixedConifer, Megaplot, Autzen trees, Kuching (22.5 M, 8 s): the five views each (`rt/gv/gv81.py`); phrases 22/22 (`rt/gv/phr81.py`; "show me the classes" shows a stale DISPATCHED line - no dispatch, the no-key answer); suite (small sets + phrases) identical to u80 (430 tests).
**Files:** `qAniqAI_update81.zip` / `install_update81.cmd` (pack81.py), picture `AI_u81_video_look.png`. `rt/full/rebuild.sh` now falls back to `make -j1` (two big files at once ran out of memory).

### Update 82 — the prompt "separate ground and trees", and DSM to DTM tried on kch_cbd_2.las

**Prompt** ("why type do it like tutorial, the user won't understand"): the main request for `ground_vegetation` is now **"separate ground and trees"**. `localGroundVegetationAction` also takes "separate / split / extract / divide (seperate) … ground … trees / vegetation" either way round, "ground and trees", "trees and the ground"; "do it like the tutorial" and the others still work. Not taken: anything with save / export ("separate ground and trees and save as laz" goes on as before), classify, remove the trees…; "separate the ground", "split ground and off-ground", "run csf" stay the CSF ground filter. Welcome list, report ("To do it again on another cloud: … separate ground and trees"), view-switch errors, model docs and examples changed. Phrases 33/33 (`rt/gv/phr82.py`; the "show me the classes" line is the known stale DISPATCHED, no dispatch).

**DSM to DTM on the user's kch_cbd_2.las** (staged from C:\Users\User\Downloads; identical to kch_cbd_1.las, md5 of the ends equal; 10,852,516 points, drone photogrammetry with RGB, no classes, Kuching CBD east of kch_cbd.1; converted to `sample/kch2/` f32/rgb, base 426000/171000; test `rt/kch2/run_dtm.py <tag> [ask]`, `look.py` (DSM / DTM / taken out hillshades), `bumps.py` (where the DTM stands out of a 9×9 median)): CSF default 3.4 s, buildings and trees out, 26 % of the area. The DSM-filter method (update 79) on this cloud left square platforms - CSF stays the default for point clouds. Left in the DTM: a 5 m deep "basement" under a glass-roofed building (the cone in the hillshade) and dishes 2-3 m deep under other roofs: ghost surfaces the photogrammetry matched through glass / under roofs (profiles: curved sheets floating 2-5 m under the pavement).
**Fix** (`removeCoveredHollows`, in `buildDtmGrid`'s pit step, only for photogrammetry - no intensity - dense scans, where the reflection pits do not run): a cell is covered when the cloud's highest point there is ≥ 2.5 m over its ground; a covered cell more than 2 m under the median of the open (uncovered) ground cells within 7 m is deep; deep cells joined 8-ways, up to 2 × blob_area (300 m²), are taken out and filled like holes. Ground seen under eaves or trees is level with the ground round it and stays. kch_cbd_2: 342 pit cells, the DTM's lowest 32.75 → 34.91 m, the cone and the dishes gone; kch_cbd.1 (22.5 M): 797 cells, the dark pits at the centre-right gone (4,871 cells changed > 10 cm, by +6.6 to −1.9 m). The six classified lidar truth sets (`fix/dtm_truth.py`): identical to u81 (not dense enough / the rule never fires). First try (a closing reference, like the other blob rules) missed it: the hollow touches the empty inside of the building, so the closing came out as low as the hollow; then a patch-of-covered-cells version: the patch ran 722 cells over the ground under the eaves (median at ground level).
**Checked:** suite (small sets + phrases) vs u81: identical (430 tests; one "about 0.02 / 0.025 m" hint follows the free memory); phrases; truth sets; kch1/kch2 before/after pictures.
**Files:** `qAniqAI_update82.zip` / `install_update82.cmd` (pack82.py); picture `AI_u82_prompt_and_kch2_dtm.png`. `rt/full/rebuild.sh` falls back to `make -j1`.
**Next (update 83):** outlines with every corner and the columns / poles in front of the buildings (the user: "only the in front of the building, like the main pole for the building, not inside"). Started: `rt/ol/columns_block.cpp` (`BuildingOutlines::FindColumns`), header block `rt/ol/columns_header.txt`, standalone driver `rt/ol/drv/coldrv.cpp` (`-DCOLUMNS_DEBUG` prints each rejected candidate and why), plot `rt/ol/plot_layout.py` (COLS=1 COLS_FILE=…), Layout points cached `sample/layout_xyz.npy` (+ `layout_above.npy`), `rt/ol/drv/layout_xyh.f32`.

### Update 83 — columns / poles in front of the buildings; handover for Claude Code

The user: "for the outline can you improve and make it outline every corner includes poles for the building, or if can't detect it's fine but try first"; then "for pole only the in front of the building like main pole for the building not the inside building"; then "give me handover also, I want to use code chat so it can do better".

**Columns** (`BuildingOutlines::FindColumns` in ccBuildingOutlines.cpp/.h; step 8d of `opBuildingOutlines`): points near each building's outline (cells 2.5 m inside to 1 m outside; height above the DTM, else the base; green left out) on a 5 cm grid, 10 slices 0.3-2.8 m; standing cells (≥ 8 slices with points in the 3x3 neighbourhood, the bottom two and top two among them); parts 0.2-1.2 m, centre ≤ 1.5 m inside the top outline or ≤ 0.6 m outside, not behind ground-floor walls that stand back; alone (≤ 8 % standing in the ring 0.35-0.9 m round it); straight (slice centres within max(0.15, 0.35 × size)); something above (≥ 5 points in the 3 m over the band). Round → 16-point circle ("pole N (Ø d m)"), else a rectangle squared to the nearest outline edge ≥ 3 m ("column N (w x d m)"); one face seen → drawn square towards the building. Orange polylines at ground level in "Building N columns in front (k)"; `OutlineRecord::columns` → DXF layer BUILDINGS_COLUMNS (colour 30), GeoJSON features kind "column", `<name>_columns.shp`, CSV `columns` count; report line "Columns: ...". `COLUMNS_DEBUG` (compile-time) prints each rejected candidate and why. Standalone driver `rt/ol/drv/coldrv.cpp` (also shipped as qAniqAI/docs/dev/coldrv.cpp).
Default **on for street scans** (`fromStreet`), **off from the air** (kch_cbd_2 drone: 155 "columns", mostly lamp posts / bollards / people on paving; Kuching 170; BUILDING_ROOF_3D 27). Phrases: "with the columns / poles / pillars" → on, "without the columns" → off; "columns / pillars / piers" now count as building words for the outline matcher ("outline every corner including the pillars").
Sample-Layout (street): 56 columns - the north building's walkway row (~5.8 m spacing) and west row, the south shophouse row's five-foot-way columns at the party walls (11, ~6.1 m), a few posts. Airborne sets (House, Zurich, IGN): none.
**"Every corner": not done** - analysis in HANDOVER.md (minJog = max(3 cells, 2 m), regularize on a 1 m grid, rectangle fallback; 6e/6f move edges but add no corners) with a plan and how to measure (the 16 reference outlines inside Sample-Layout.bin).
**Handover for Claude Code:** `qAniqAI/CLAUDE.md` (paths, build commands, code map, how to add an operation, conventions/traps, testing, privacy), `qAniqAI/HANDOVER.md` (state, update 83 details, next jobs, how the user works), `qAniqAI/docs/HISTORY.md` (this whole log), `qAniqAI/docs/dev/coldrv.cpp`. All copied into the plugin folder by the installer.
**Checked:** suite (small sets + phrases) identical to u82 (430 tests); DXF (ezdxf audit 0 errors; 56 entities on BUILDINGS_COLUMNS), GeoJSON (56 column features), SHP + <name>_columns.shp, CSV columns count on Sample-Layout; phrases ("with the poles", "without the columns", "outline every corner including the pillars and save as dxf").
**Files:** `qAniqAI_update83.zip` / `install_update83.cmd` (pack83.py), `CLAUDE.md`, `HANDOVER.md` also sent on their own; picture `AI_u83_columns.png`.

### Update 84 — split a building into levels (like the user's "office_split" picture)

The user sent a side view of "building 2" cut into coloured levels ("building 2 - level 1 (floor at -0.35)", "level 2 (floor at 3.70)", "level 3 (floor at 7.05)", from an "office_split" folder) and asked: "i want the outline can be divided like this, idk about this image but can you do it?".

**New operation `split_levels`** (`opSplitLevels`, end of ccAniqAIDlg.cpp, helpers in the anonymous namespace just above it): 
- **Floors** (`findLevelFloors`): `LevelFinder` (SurveyTools) horizontal surfaces of 10 m² or more; a floor needs points 0.3-1.8 m above it (a storey on it) - counts above/below from a 5 cm histogram; a surface with little above (< 0.2 × below) after the first floor is the roof; floors closer than `min_storey` (2.2 m) are skipped; a top "level" with less than `min_storey` of headroom under the roof (or the top) is a roof deck, not a level. No floors inside (≤ 1) and taller than 1.6 storeys → storeys of `storey` (3.3 m) from the ground up, marked "estimated".
- **Pieces**: the selected cloud(s); with a "<cloud> - Building outlines" group: building by building along the outlines (owner grid 0.5 m, 1 m round each outline); **without outlines, `findBuildingsByStoreys`**: the 0.5 m cells where something stands ≥ 1 m tall between the first upper floor + 0.3 m and the roof + 1 m (walls, corridors - not the overhead wires, which are thin), closed by one cell, 8-connected groups, courtyards filled; a building is a group of ≥ 100 m² with its courtyards (tree crowns stay smaller); numbered from the largest; each point to the building it is in or within 1 m of; the rest in a hidden "<cloud> - around the buildings" cloud. Used only with 2+ buildings found and real floors (not estimated); else the whole cloud is one piece.
- **Each level**: the points from its floor (−5 cm) up to the next floor → cloud "<piece> - level k (floor at Z)" (global Z, 2 decimals), temp colour tab10 (blue, orange, green, red...; the real colours stay in the points); outline traced at its floor (points floor+0.3 to +2.5 m, 0.25 m grid, `BuildingOutlines::Extract` with closeCells 2, rooms not holes, min 8 m², right angles) as a child polyline "level k outline (floor at Z m)", DXF layer `LEVEL_k`. The ground level's outline is kept within 1 m of the level-2 outline (`ringMask`), else the building's outline, else where there are points above (`upperFootprint`, 0.75 m) - at street level the scan has cars, fences and the neighbours.
- Tree: "<cloud> - levels" > "<piece> (n levels[, estimated])" > level clouds; originals hidden; front view.
- `save_as` las/laz/bin/e57/ply...: a folder chosen once (`getExistingDirectory`, or the batch folder) → "<cloud>_split" with each level file and "<piece> - levels side view.png" (`writeLevelsSideView`: 1600×720 plot along the building's main direction, axes in metres, legend - the user's picture).
- Keys: `storey` (3.3), `min_storey` (2.2), `buildings: [2]` / `building: 2`, `per_building` (true), `save_as`.
- Phrases (`localSplitLevelsAction`, before the ground/vegetation recogniser): split / divide / separate / cut ... levels / floors / storeys; by / per / each / every level / floor; outline of each level; "storey height 3.5 m"; "building 2"; "and save as las". Not taken: floor plan(s), rooms, dtm, ground, contours, tiles, volume, sections, "by height".

**Measured on the user's office scan (Office_TSS, 27.4 M points):** 2 buildings found by their upper storeys (the overhead wires joined everything until the ≥ 1 m standing test); building 1 (the long block): floors 0.17 / 3.67 / 6.92 m, roof 10.22; building 2 (the user's "building 2"): −0.13 / 3.67 / 6.42 m, roof 9.77 (the user's picture had −0.35 / 3.70 / 7.05; the floor surface of level 3 is at 6.35-6.45 in the points, nothing at 7.05). The crop of building 2 alone: −0.33 / 3.67 / 6.42. The level outlines follow the facades; the ground floor sits back under the corridors of building 1. 
**Note:** "building outlines" on this scan is still poor (the tree test takes 3.5 M points, the "from above" gate; 2 buildings of 233 + 19 m²) - `split_levels` therefore does not need them.
**Checked:** suite identical to u83 (430 tests); phrases (21: the split phrases, floor plan / tiles / "by height" / ground and trees / building outlines / dtm stay where they were); House (airborne, no floors inside): estimated storeys; the 2 saved LAS sets reopen.
**Files:** `qAniqAI_update84.zip` / `install_update84.cmd` (pack84.py), picture `AI_u84_split_levels.png`; CLAUDE.md / HANDOVER.md updated.

### Update 85 — building outlines find the floors; the "street or air" test fixed for terrestrial scans (Claude Code)

The user: "i want you improve my AI and i want my outline can detect floors too" (with the "office_split" side view of
building 2 cut into levels at -0.35 / 3.70 / 7.05). First update made in Claude Code directly on `C:\cc-git\CloudCompare`
(no zip / install script).

**Test harness on this PC** (`docs/dev/harness/`, see CLAUDE.md "Testing"): a console program that loads the plugin DLL
as built, gives it a stand-in main window and runs actions or typed requests on a scan offscreen, printing the reports
and the DB tree. `cmake -DQANIQAI_HARNESS=ON build` (option in the plugin's CMakeLists, off by default), target
`QANIQAI_HARNESS`, run through `run_harness.cmd`. "building outlines" on the 27 M office scan: 5-9 s.

**The office scan (Office_TSS.bin = "car test result.laz.segmented", classified, class 6 = 19.4 M points) was outlined
badly**: the long block 518 m² with a 14 m wide "courtyard" cut out of it, the east block 191 m² (half of it). The scan
is terrestrial, from outside only (walls, and the ceilings seen through the windows); the insides were never seen.
- **"Street or air" gate** (`opBuildingOutlines` step 4): it measured only the unseen holes within 3 m of scanned cells on
  both sides (3.5 % here, < 10 %), so a building wider than 6 m scanned from outside counted as "from the air" (no walls-only
  fill, no wall fitting, no columns). Two more ways to be "from the ground":
  1. `BuildingOutlines::UnseenInsides` (new, plain C++): areas closed in all round by scanned cells (on the 1-4 m gate grid,
     cores eroded by a cell so a door does not open them), ≥ 25 m², ≥ 60 % of their border standing ≥ 2.5 m above the
     lowest point within 5 m. Street when they total ≥ 100 m² and ≥ 0.1 of the tall area. Measured (Python replica on 19
     scans): office 0.29, Sample-Layout 0.16, TSS 0.14; every drone / airborne scan 0.00-0.01 (fp61 236 m² of 23,742).
  2. ≥ 5 % holes and ≥ 5,000 points a m²: the TSS indoor/outdoor scan (66,000 / m², 6.8 % holes) had become "from above"
     since the gate came in - its walls taken for trees, 2 "buildings" of 128 m² drawn round the parked cars (update 56 had
     found the block). From above: 0-1.3 % holes (5.5 % on cut-down drone scans) and ≤ ~2,000 points a m².
  The report has a new line "Scanned from: above / the street (n % holes) / the ground (the insides of n buildings, A m²,
  were never seen)".
- **Classified scans from the ground get a ground model** (from class 2, after the gate) so step 6e fits the outlines to
  the facades: before, with class 6 there was no DTM and no wall fitting - the long block was outlined round its walkway
  canopy's posts, 2 m outside the facade.
- Result: long block 1,138 m² (8 corners), east block 460 m² (chamfered corners as built), the stair tower joined to the
  block; the 30 m tall class-6 object and a hut stay as they were.

**Floors in the building outlines** (step 8e, buildings mode, `floors` default true; `storey` 3.3, `min_storey` 2.2,
`level_clouds` true):
- From the ground (`fromStreet`) or when asked (`"floors": true`): each building's points (within its outline + 1 m,
  `pointsOfRings`), `findLevelFloors` (the split-levels floor finder). Storeys above the last floor seen up to the roof
  (else the eaves) are added at the median spacing seen, marked "estimated" (a street scan sees the walkway ceiling but
  not the floors above).
- Each level's outline: the building's outline with each wall moved onto that level's own walls (`SnapToWalls`; ground
  floor as the bottom outline: 0.2 m out / 4.5 m in, outermost; upper floors 1.5 m out / 3 m in, outermost - an open
  corridor's railing counts), else the building's outline. Drawn at the floor height in the level colours, DXF layers
  `BUILDINGS_LEVEL_n`; under the building as "Building N floors (k levels)" with the level clouds "Building N - level k
  (floor at Z)" (blue, orange, green...; up to 30 M points in all, then a note). The scan is hidden under the level clouds
  (outside batches).
- From the air: storeys estimated from base to eaves / 3.3 m (no clouds, no level outlines).
- Records: `storeys`, `floorsSeen`, `floors` (Z), `levelRings`, `floorArea` (gross: the level outlines added up; estimated:
  storeys x footprint). DXF level layers + "B3 (12.1 m, 3 storeys)" labels; SHP fields STOREYS, FLOOR_SEEN, FLOOR_M2 (when
  any); GeoJSON `storeys`, `floors_seen`, `floor_levels`, `floor_area_m2` + a feature per level (`kind: "level"`); CSV
  columns storeys, floors_seen, floor_levels (`;`), floor_area_m2. Report lines "Floors:" (per building) and "Storeys:".
- Phrases: "building outlines with the floors / levels / storeys" → `floors: true`; "without the floors" → false; SYSTEM_PROMPT
  and BUILTIN_TEACHING (3 lines) document it; welcome list and info.json mention it.

**Floor finder** (`findLevelFloors`, shared with split_levels; `LevelFinder::surfaces` new - `finish` unchanged for the
floor plans): a scan from the ground sees a slab from below; a weaker surface (≥ 2 m², ≥ 8 % of the level's) 0.25-0.65 m
over a level that is not the lowest and not already the upper of a pair is the floor on that slab. Office east block
("building 2" of the user's picture): -0.13 / 3.67 / 6.42 → 0.02 / 3.67 / **6.87** (user: -0.35 / 3.70 / 7.05); long
block 0.17 / 3.67 / 6.92 (roof 10.22). split_levels gets the same floors. Helpers moved up next to the outlines
(`levelsOf` shared; a crash for a one-level building in split_levels after the refactor was caught by the harness).

**Measured** (harness, `building outlines` on 19 scans, installed u84 DLL vs this build): every drone / airborne scan
(kch_cbd.1, kch_cbd_2, BUILDING_ROOF_3D, 6.1.a, Autzen, Madison, IGN x2, Zurich, Toronto, House, rural, sample tile,
forests, hilly) has the same buildings and areas, plus the estimated storeys line; Sample-Layout same buildings, floors
found in 3 (e.g. -0.61 / 2.94 / 5.59, roof 9.09; one block has a 1.90 m level that may be a ledge - street-scan floors are
less sure, the report says to check them); office as above; TSS "street" again: the block 423 m² + a 101 m² strip.
**Not done / open:** TSS's north strip takes in the parked cars (an outline tracing issue: with `split_by_height` false
the block fails the square test - it was one 512 m² building in update 56); "every corner" (see HANDOVER).

### Update 85 (chat) — levels on any scan (the user's TSS_Indoor_OutDoor came out as one blue level); outlines on scans made inside a building

*Made in a Claude chat at the same time as the Claude Code update 85 above, from the same update 84; never installed on its own - merged with it into update 86.*

The user ran "split the building into levels" on TSS_Indoor_OutDoor.bin (indooroutdoor.laz.segmented, 51.7 M points, a corner shophouse block: ground floor scanned inside, the upper floors from the street) and got one level ("floor at 40.08"), all blue; and the building outlines on it were two wavy strips. "u didnt test any of that ... I WANT IT WORKED ON ANY FILES".

**Why one level:** the slab over the ground floor (43.98) has little over it (the upper storeys were not scanned inside), so the "roof" rule (above < 0.2 × below) stopped there; 43.98 − 40.08 < 1.6 storeys, so no storeys were estimated either.
**Floors now (`findLevelFloors`):**
- `LevelFinder::finish( minArea, mergeSlabs = false )` (new parameter, the floor plan keeps the old merge): every surface; a slab's ceiling/floor pair < 1 m apart keeps the upper only when it is at least 0.4 × the lower's area (the ground with car bonnets 0.9 m and roofs 1.4 m up keeps the ground).
- A roof needs little above it **and** the building ending there (within `min_storey` of the 98th percentile, or < 3 % of the points higher up); a bare slab with the building going on above is a floor whose storey was not scanned inside.
- Floors seen up to a point and the building going on: the storeys above are added at the spacing of the ones seen (2.5-5 m) up to the roof, reported "(estimated)"; `LevelSplit::seen`.
- TSS_Indoor_OutDoor: 40.08 / 43.98 / 46.73, roof 50.08 (the window rows fall in the right bands of the side view).
**Scans of the outside only (`insideShare`):** the share of 0.5 m columns with two flat horizontal surfaces (each seen in 3 of the 4 neighbouring columns) 2.2-4.5 m apart, nothing flat between - a floor under its ceiling. Measured: TSS_Indoor_OutDoor 0.20, building 2 crop 0.17, the 76 M indoor scan 0.087, Office_TSS 0.055 | Sample-Layout 0.022, kch_cbd_2 0.035, Zurich 0.033-0.035, Kuching 0.019, BUILDING_ROOF_3D 0.013, House 0.002, Madison / Autzen / IGN 0. Threshold 0.045 (`"inside": true/false` overrides).
- Below it (drone, airborne, street): the buildings come from `opBuildingOutlines` (mode buildings) run first when the cloud has none (its report is kept out of the levels report), each building split into estimated storeys of `storey` from its foot (2nd percentile of its points, the ground round it) to its roof; levels take the building's outline. `findBuildingsByStoreys` is not used there (on Madison / Autzen it made 160-190 "buildings" of tree crowns with 8-13 "levels").
- Above it (scans made inside): `findBuildingsByStoreys` / the whole cloud as before, and existing building outlines are **ignored** (`"use_outlines": true` uses them) - the user's outlines of that scan were wrong strips.
**Building outlines** on scans made inside: the "street / above" gate (holes in the coverage) called them "above" (they see their insides) → the tree test ran and took 3.5-5 M wall points. Now `insideShare >= 0.045` → treated as a ground scan (no tree test, walls-only fill, fitted walls, columns on); `"scan_from": "street" / "air"` overrides. TSS_Indoor_OutDoor: 2 wavy strips, 128 m² → Building 1 423 m² squared + columns along the arcade; still a "Building 2" strip (101 m²) along the north arcade with the parked cars, and a 23 m² piece. Office_TSS: 233 + 19 m² → 1,328 m² (the long block, but merged with the car-park trees on its west side, not squared) + 456 m² (building 2, squared, right). Sample-Layout and the airborne / drone sets unchanged.
**Other fixes:** pieces under 1000 points crashed (`perLevel[0]` of an empty floor list) - now one level from the lowest point; min piece 100 points (airborne houses); "cut and fill above base level 12.5 m" went to split_levels (the "cut … level" pattern; it was so in update 84 too) - heights ("base / sea / water level", "level of 12", "at level", cut and fill, stockpile) are excluded; split_levels added to the stray-point set-aside list (edge_outliers ran out of memory in the outlines grid); `upperFootprint` grid capped.
**Checked:** split on 11 scans (TSS_Indoor_OutDoor, Office_TSS, building 2, House, Madison, BUILDING_ROOF_3D, Kuching, Sample-Layout, IGN, Zurich, Autzen) + ign_toy, forest, AHK, Trier, Toronto + 5 edge sets: no errors, reports read right; the user's flow (full building outline, then "split the building into levels and save as las") on TSS_Indoor_OutDoor: 3 LAS + side view; phrases 26/26 (`rt/lv/phr85.py`); suite identical to u84 (430 tests).
**Files:** `qAniqAI_update85.zip` / `install_update85.cmd` (pack85.py), picture `AI_u85_levels_any_scan.png`. Tests: `rt/lv/run_any.py <set>`, `run_all_any.sh`, `levels_sim*.py`, `stacked*.py` (the measures in numpy), `run_ol_any.py`.

### Update 86 — the two update 85s merged (Claude Code, 15 Oct 2026)

The user sent the chat's handover for its update 85 ("levels on any scan") while the Claude Code update 85 ("floors in the outlines", the harness) was already installed; both were made from update 84 at the same time. The user chose to merge them. The chat's 84 and 85 zips are on the git branch `chat-updates` as they came; the merge is a git merge commit on `leica`.
**Conflicts and how they were joined:** Claude Code had moved the levels helpers (findLevelFloors...) before opBuildingOutlines for its step 8e, the chat had changed them in place - the chat's changes were applied to the moved block. `findLevelFloors`: Claude Code's `LevelFinder::surfaces` (the chat's `finish(min, false)` did the same and was dropped) + the chat's 0.4-area rule for a slab's two faces + Claude Code's slab-top fix + the chat's roof rule, estimated storeys above the last floor seen (`seen`), `outsideOnly`, one level under 1000 points. Step 8e no longer adds the estimated storeys itself (the finder does) and counts `split.seen`. The "street or air" gate keeps Claude Code's tests (holes, unseen insides, dense terrestrial) and then the chat's `insideShare` and `scan_from`; the report says why a scan counts as from the ground (`groundWhy`). split_levels: Claude Code's `levelsOf` with the chat's empty-piece guard and estimated levels taking the building's outline; its "building outlines first" call passes `floors: false` (else every level twice).
**Found in testing:** split_levels stopped with "too large to split building by building" on Madison and Autzen: they are in feet (5,000 x 5,000 units), 64-100 M cells at 0.5 units; the ownership grid now gets coarser up to 60 M cells. Files in feet are treated as metres everywhere (areas, heights, storeys) - open point.
**Also:** STLFilter.cpp (qCoreIO) writes ASCII STL with 12 significant digits (the chat's cc_patches expected an older CloudCompare file and were never applied; only that line mattered).
**Measured with the harness, before (85 Claude Code) / after:** building outlines identical on Zurich, IGN, Madison, Autzen, BUILDING_ROOF_3D, kch_cbd_2, Sample-Layout; Office_TSS the same buildings and floors, except Building 2 (112 m², 30.4 m tall) 7 levels, 2 seen (was 2: the roof rule); TSS_Indoor_OutDoor the same 3 buildings, the main block now with floors 41.35 / 44.00 / 47.15 (was 1 storey estimated), "Scanned from: the ground (a terrestrial scan: 77,318 points a m² with 6.4% unseen holes)". Split into levels: TSS 3 levels 40.08 / 43.98 / 46.73, roof 50.08 (was 1); Office unchanged; Sample-Layout 6 outlined buildings with estimated storeys (was 4 "storey" buildings); kch_cbd_2 23 buildings (was 8 lumps); Madison 121, Autzen 99, Zurich 9, IGN 18 buildings (was 1 / 1 / 5 / 1).

### Update 87 — buildings and columns in 3D, levels as outlines, outline fixes on public scans, progress videos (Claude Code, 15 Oct 2026)

The user saw "split the building into levels" as coloured point bands and asked for outlines instead, poles for the main building only (outside, not inside), in 3D, and better outlines - tested on open-source scans from GitHub / Google - and asked for 1-minute test videos (Snipping Tool, subtitles, the full Leica screen) for their boss.
**3D:** each building's outline stood up from its base to its main roof (75th percentile of its roof tops, at least its top floor + 2.2 m) with an edge up each corner - one open line, "Building N in 3D", DXF BUILDINGS_3D (`frame`); FindColumns measures each column's top (where the points spread out round it above the band: a beam, a walkway's ceiling; else as high as its own points go) and the columns are drawn in 3D (BUILDINGS_COLUMNS as 3D polylines); 8e's level clouds hidden, the scan left shown; split_levels shows the level outlines and the building in 3D (white), its level clouds hidden ("show_points"), iso view; "3d view"; an iso fit with room round it (the plain fit cut the top off in the short 3D view under the console).
**Fixes:** a building over a gap in the ground model took the lowest point of the whole scan as its base (Zurich Building 1: 65.6 m high, really 17.9 m) - now the ground beside it, else its own lowest point; class-6 shapes that cannot be squared kept from 15 m² and a width figure of 1.8 from the outline simplified to 0.5 m (was 20 m² and 3 from the zigzag trace) - steep-site house 1/2 -> 2/2 buildings, IoU 0.83 -> 0.89, IGN 10/12 -> 11/12; a slender shape (taller than 2.5 x sqrt(area), at most 30 m, under 150 m²) that the squaring changes by over 25 % on a scan without building classes is a tree crown - the lidR forest sample's "51 m², 23.9 m" building gone, Madison 416 -> 377. The user's 5 scans unchanged.
**Public scans** (`docs/dev/tools/plot_outlines.py`, IoU against the file's class 6): Autzen 0.94 (58/58 buildings), Zurich 0.86 (4/4), IGN toy 0.87 (6/7), IGN buildings 0.80 (11/12), house 0.89 (2/2). Open: Toronto's 90 x 10 m "Building 1" (expressway or SkyWalk), leaning towers unsquared, feet files read as metres.
**Videos:** Videos\Leica progress videos - 1 split into levels (TSS), 2 outlines with floors and 3D columns (Sample-Layout), 3 outlines in 3D (Zurich). Tools and the recording steps: docs/dev/tools/README.md.
**After 87:** columns that are the piers of a wall between windows rejected (wall low and high on 2+ sides), overlapping posts one; videos 4 (columns off the windows) and 5 (why some outlines are incomplete: what the scanner saw).

### Update 88 — vehicles out of the outlines; cut corners checked; steps in walls (Claude Code, 15 Oct 2026)

The user: "can fix the outline because it detect VEHICLE TOO PLEASE FIX IT" (TSS: parked cars and motorbikes in the outlines), "outline every corner", and hide the computer-use glow in the videos.
**Vehicles:** on a ground scan whose cloud has almost no ground (min height 0.5 m), cells under 2.5 m above the ground where the ground was seen within 1.5 m on the same side of the walls are left out ("Vehicles:", `leave_out_vehicles`). TSS_Indoor_OutDoor: 3 buildings 547 m² -> 1 building 456 m². Not on scans from above (BUILDING_ROOF_3D's courtyards moved with the metre grid).
**Corners:** `RestoreCorners` squares a 45 deg cut corner where the wall points run on along both sides into it (street scans, after SnapToWalls) or where the building's cells fill it (scans from above). On Sample-Layout, Office_TSS and TSS every cut corner left is a real splayed corner (the walls follow the cut), so none changes; the reference score stays IoU 0.877, corners 5/20 (the boss's outlines are at the roof edge, ~0.5-1 m outside the walls).
**Steps in walls:** `AddWallSteps` puts in steps of `wall_steps` (0.8 m default) along 2 m or more, from the facade's outer face every half metre (dynamic programming over flat runs). At 0.4 m it caught ledges and cladding.
**Videos:** the five re-made with the glow cropped off; the slide's red bar under its title. Tools: score_reference.py, zoom_changes.py; subtitle_video.py "crop".

### Update 89 — TSS's white line; DSM to DTM tested and fixed; videos for Telegram (Claude Code, 15 Oct 2026)

The user: "fix the white line", "test dsm to dtm ... make sure its working perfectly fine", "try all prompt for dsm to dtm", videos on other files, and no GIFs (Telegram).
**White line:** the wall fit now runs on a cut-out cloud scanned from the street (TSS_Indoor_OutDoor.laz.segmented): its outline on the facades, no white true edge (as for every building fitted to its facades).
**DSM to DTM** (a sub-agent's harness test against class 2; CSF on lidar p95 0.05-0.29 m): fixed the glass-roof hollow coming back from the Extensions menu (cloth now "auto"), the filter and 5 m grids; coarser grids taken from the finer DTM; robust cells kept within their points; the filter measures the ground's slope (forest hilltop 268 -> 285 m, CSF 293); the filter's object count; class 12 out of the filter (Zurich craters gone); raster holes over 20 m get a floor for the filter and are filled from the terrain (IGN hole median +2.24 -> +0.18 m); a touch-up after "separate ground and trees" no longer hides the trees; stale steep-ground line; ten wordings ("flatten the pond", "make a dem", "filter the dsm", "make dtm 1 m and 5 m"...). Open: feet files, filter misjudgements on hillside towns, small artefacts, report wording, GeoTIFF EPSG from LAS.
**Videos:** tests 6-9 (vehicles, white line, windows and doors, DSM to DTM on SAMPLE_DATA_DSM_DTM); all nine H.264 with a silent AAC track (with_silence.ps1) so Telegram sends them as videos; copied to Videos\Leica videos for Telegram.

(Updates 90-92 and the dated work since 23 Oct are in HANDOVER.md and in the commit messages.)

### AI plan step 1 — the harness safe to test the AI with (Claude Code, 16 Nov 2026, branch leica-ai)

The owner: "improve the AI". Step 1 of the 16-step plan: nothing the user sees changes; the tests can no longer send or lose letters.
**Nothing sent:** `--with-key` without `--key-from-app` posted the system text and the scene with the stand-in key. Now the harness sets LCM_HARNESS_REQUEST_FILE to `request.*.json` in a folder of its own (`--requests <dir>`) before the plugin loads; `AiProvider::HarnessRequestFile()` numbers the requests (request.001.json...; ccPictureAI's too) and the harness prints "REQUEST written, not sent: <file>". Checked: `--with-key --prompt "what is a dtm"` wrote request.001.json (96,541 bytes); no connection outside the PC in 43 looks at the process's TCP connections; no reply.
**Not counted:** `LCM_PROMPT_LOG=off` (set by the harness unless `--log-prompts`): logPrompt writes nothing. AI prompts.csv the same size before and after.
**Reports whole:** `dispToConsole` cut 12 characters off both prefixes; "[Leica AI] " is 11, so every report lost its first letter ("uilding outlines from").
**Saves:** a second save of the same name in one harness run hung for ever: the watchdog accepted the save dialog from inside its timer slot, and the dialog's "replace it?" question then waited for the watchdog, which does not run again until its slot returns. The harness now says it replaces the file and tells the dialog not to ask. The 4 crashes after a save of the live test (CSV, DXF, the levels as LAS, LAS) did not come back: 10 runs of LAS + DXF + CSV + levels saves, and 10 LAS saves in one run, all ended cleanly.
**Settings of its own:** every harness run wrote the same registry key (HKCU\Software\LCM harness), and with two runs at once (this PC's jobs run theirs side by side) one run's empty key can reach the other's panel between being written and read: a with-key diff of routes.txt once showed 3 of 662 routes the no-key way, and 0 when run again. Each run now has an INI file in a folder of its own in the temp folder (`--shared-settings`: the registry, as before).
**Route checks:** `check_routes.py` / `diff_routes.py` read only the first two tab columns and know GEMINI, ANSWER[:id], ASK, QUEUE:[op,op], OFFER (a new column crashed json.loads). `plain_words.py`: the plain-words check, no rules yet.
**The eval set** moved out of the repository to `C:\cc-git\lcm-eval\` (the owner's own prompts stay out of git) with a frozen held-out split and the 16 Nov baseline.

### AI plan step 2 — the measured local misreads fixed (Claude Code, 17 Nov 2026, branch leica-ai)

The 16 Nov measurement of the 718 realistic requests named 17 requests the panel read wrong without the AI (and with it: the recognisers decide first). All 17 are right now; nothing that was right changed.
**Outlines, not the colour-index footprint:** "shp" or "polygon" sent a request to the footprint's polygon job unless it said "building outlines" word for word, so "outline the buildings, save dxf and shp", "outline the bangunan and simpan shp", "classify, then outline the buildings and save as shp" and "expor the outlines to shapfile" made a new colour-index footprint of the scan. The polygon job now gives way to a request about the building outlines or about the outlines made, unless the colour index is named ("the footprint polygons of the buildings" stays). The owner's shorthand "outline + dxf + shp + kmz + gdb, epsg 32649" is the outlines with all four files (KMZ and GDB were dropped). A save reads "shapefile" as SHP ("export the outlines to shapefile": a save of the outlines). onAsk's "and save as X after a drawing job" takes a "too / also / as well / juga" at the end ("save as shp too" after the outlines).
**Pictures of the scan:** "buat gambar dari atas" (a picture from above) is a picture of the scan seen from the top, and "buat gambar atas ortho" the orthophoto (rasterize, PNG) - both asked the AI to paint a picture. The snapshot job takes `"view"` for its one picture.
**Floors, the Malaysian way:** `Understand::LevelFromWords` (ground floor 1, first floor 2, "2nd floor" 3, "tingkat atas" / top floor "top") for the floor plan, see inside and the levels' cut: "floor plan of the first floor" drew every floor. The floor plan read "2nd floor" as level 2 before; see inside and the AI's instructions had it as 3.
**Details kept:** "print the floor plan on a3" saves the PDF; "pelan lantai dengan perabot" draws the furniture; "design a poster ..., landscape" is 16:9; "top view with white background and bigger points" keeps all three; "make the modle ligther 100k" keeps 100,000 triangles; "turn the mesh into points, 100000 points" samples the model (it made a model from the points); "record a video of the scan going round so the boss can see" is the fly-around (only a recording of the screen or a tutorial is not); "check / chweck the classification" shows the classes (it classified again); "bigger" means thicker lines only with "lines".
**Where the words are:** `src/ccUnderstand.cpp`, one table of word lists (name, words, what for) so they can be read from the shared Leica / PostTerra AI folder later; the recognisers ask `Understand::Has( text, "list" )`.

### AI plan step 3 — the AI's replies cleaned up, and a mock AI for the tests (Claude Code, 17 Nov 2026, branch leica-ai)

What the owner saw on 16 Nov: "HTTP 429: Your project has exceeded its monthly spending cap ... wait a little" (after three posts), and two summaries opening with the model's reasoning in Chinese. New file `src/ccAiReply.cpp`, its texts in one table.
**Leaked reasoning:** after the `<think>` strip, a reply that starts "thought", "Thinking Process", "Understand the Goal", "**Thinking" or (in Chinese) "thinking process" / "thinking" / "analysis" loses that block up to where the answer starts: after the reasoning's last character in another script than the request's, or where the answer is glued to the last numbered step ("...is included.I have built") or starts a line of its own. Nothing left: after a job the report is enough; a question is told "The AI sent back only its own working notes". Before the chat, the step card, the day's log and the conversation. The 7 saved leaks (5 summaries of 2 Nov, 2 of the live test): 0 shown, each cut at its answer's first word.
**No money left:** Gemini's spending cap (429), OpenAI's insufficient_quota (429), Anthropic's credit balance (400): no retry, one plain message ("Google has stopped the AI for this month: the spending limit on this AI key is reached. It can be raised at ai.studio/spend, or pick ChatGPT or Claude in Settings. Jobs that work without the AI still work."). A plain rate limit is still tried twice more, after its Retry-After when it gives one (at most a minute).
**Honest answers shown:** the send-back ("you answered with menu steps, or said you cannot") fired on "I can't", "I cannot", "I don't have" and hid the answer the user should read ("send the dxf to my boss on telegram"). It keeps only its menu-path trigger, and never fires on an answer that asks something back.
**No file paths leave the PC:** `AiReply::ForAi` on every turn text sendToAi builds (the question, the scene, a job's report for its summary or failure review) and on what remember() keeps: absolute Windows and UNC paths become the file's (or folder's) name, the user folder "~".
**The mock AI:** postRequest writes the request file and, with LCM_HARNESS_REPLIES (harness `--replies`), hands the next canned `{status, body}` to the new `onReplyBody( status, body, networkError, retryAfterMs )` (split out of onReplyFinished) through a timer; a line marked "summary" waits for the next summary request. `docs/dev/tests/make_replies.py` writes Gemini, ChatGPT and Claude replies from a short script; `--clean-reply` shows a reply cleaned. The harness's `--prompt` waits, with the mock, until the panel stays idle (an answer starts a job, the job asks for its summary).
**Harness folder pickers:** a folder dialog was answered with `selectFile( <folder> )`, which types the folder's name into its parent; with the parent's listing not in yet the answer was the parent, and the levels of "split into levels" went next to the folder chosen (the live test's M211, and 1 of 2 runs of the 10-job session here). The folder is now opened and nothing typed.

### The shared AI folder read (Claude Code, 17 Nov 2026, branch leica-ai)

Leica Cloud Mapper and PostTerra CloudMapper V2 share one AI script (Documents\Leica Cloud Mapper\Shared AI: AI script.txt, Jobs.csv, Examples.txt, Tests.tsv), so the same request gives the same job and settings in both. The owner: "Yes, build it"; "Shared files win" over his AI teaching.txt; "Yes, build them in" for customer editions.
**Reading and checking** (`src/ccSharedAI.cpp`): Jobs.csv by its columns' names (VERSION 4's "sources", the postterra_* columns and any new column are never read); the shared structure checked as the folder's check.py does (a fault: the folder is not used and the panel says why once); a bad example line skipped and counted; the leica_* columns checked against Leica's operations and the keys each reads (`data/leica_jobs.tsv`, from the verified table of keys) - a cell Leica cannot use is left out and listed, never worked round in code. Read again when a file changes (time and size).
**Translation** shared -> Leica json and back: value maps, the conversions it knows (true:, one of a list, a list, two clouds, a file name, the zoom - others left out and listed: add_shape's part sizes, slice's heights, cloud_attribute's commands), merge_into_previous (contours into the DTM), a "save" step after a job that saves by itself as that job's save_as, list items' keys checked (the shared parts' shape / size_m / centre_m are not build's type / size / pos: that example is "can't in Leica" and the user's own line stays). Where Leica's own reading of a request agrees with the shared answer (the same job, every shared key the same), Leica's own runs, with the details it adds ("top view" keeps its zoom to fit).
**Hooks:** loadTeaching - built-in < AI teaching.txt < shared, a differing user line dropped and said once; ASK / WORDS lines never run here. teachingText - the shared rules after Leica's instructions, each shared job's meaning in Leica's json, a line for each job Leica can't do with the closest one from its notes (code references taken out, logged), the ASK / WORDS lines, the examples under their own heading, the user's own heading only when the file has something. Status line "AI script v4 (shared)" / "(built in)" / "Leica's own (why)". Settings: the shared folder on / off and where.
**Built in:** `LcmSharedAi.cmake` runs the folder's make_customer_copy.py (else its own column filter), checks the copy for "tripo", "credits", ".cpp:" and builds it in (`:/lcm_shared_ai`); VERSION 3 was refused (12 notes held code references), VERSION 4 built in.
**Harness:** `--shared-tests`, `--shared-folder`, `--no-shared-ai`, "AI SCRIPT ..." after the plugin loads; it refuses to start without QT_PLUGIN_PATH (a direct start put Qt's "no platform plugin" box on the owner's screen).

### Every 3D outline with its doors and windows (Claude Code, 17 Nov 2026, branch leica-ai)

The owner: "keep outline 3D include doors and window fix it for both". An all-sides outline now finds and draws the doors and windows unless the action says "windows" false (footprints mode never); before, only when they were named - and naming them to leave them out drew them ("3d outline, no windows", "outline semua sisi bangunan tanpa tingkap").
**Recognisers:** the word list no_openings ("no windows", "without doors", "leave out the windows", "skip the doors", "windows off", "tanpa tingkap / pintu", "plain") sets windows false, every other all-sides wording true; "outline the building, no windows" alone is the flat outline. **The AI is told** the same; five built-in examples say "windows": true, a new one "3d outline, no windows" false. **Tests:** check_routes.py reads keys in an expected route (`building_outlines{all_sides=true,windows=false}`); routes.txt checks the windows on 4 lines and 12 new ones.
**Measured:** routes.txt 706 of 707 (the loader's build: 693 - the 13 doors-and-windows lines), with a key 11 of 11; diff_routes 13 changed, all of them those lines; the eval set unchanged (475 / 482 of 716, 0 changes); footprints-mode and flat outlines the same to the vertex (--tree, --hash); an all-sides outline of a small house (149,495 points) 5.1 s with its 7 windows and 7 doors, 4.9 s without.

### The shared AI loader's follow-ups (Claude Code, 17 Nov 2026, branch leica-ai)

"Use the shared AI script" unticked (and --no-shared-ai) is Leica's own script only (before: the copy built in). The copy built in names no one: its AI script.txt starts "VERSION n, yyyy-mm-dd, CloudMapper shared AI script" (the folder's make_customer_copy.py, and Leica's own column filter the same); the user edition builds nothing in otherwise. The translator: a DTM then a hillshade / slope map of it is one terrain call, and back; slice's two heights, add_shape's one part, add_shapes' part keys and cloud_attribute's command line converted both ways; every value Leica can't take listed, at the shared default too (which "one", roof "scan"); VERSION 5's "-{value:-}" cells read.
**Measured on VERSION 4:** --shared-tests 19 pass, 7 fail, 4 the AI's (before 18 / 8 / 4; T21, T22 pass, T03 fails on which "one"); examples 51 the same, 13 can't, 0 different; 1 cell left out at load (before 14); the other side's reference converter the same on 92 of 96 actions (the 4 hillshade / slope rows one call here).

### Volume between two scans: the reference named with or without its file ending (Claude Code, 17 Nov 2026, branch leica-ai)

The shared AI script names the ground of a volume as the user says it ("stockpile_on_slope_before"); Leica matched the cloud's name exactly, so the first cloud selected became the reference and the volumes came out swapped (fill 3.943 m3, cut 992.850 m3 on the shared test scans). Now case aside and with or without a file ending: fill 992.850 m3, cut 3.943 m3 for "stockpile_on_slope_before", "Stockpile_On_Slope_Before.LAS" and "stockpile_on_slope_before.las" alike.

### Sections on the DTM made before (Claude Code, 18 Nov 2026, branch leica-ai)

"Make a DTM, then sections" (the shared AI script's two steps; a 0.5 m DTM in both apps) cut the sections on a ground model the sections job made again. Now `opSections` takes the DTM made before as its ground model: the one named by "surface", a DTM selected with the line, else the newest DTM made from the scan that the line lies on; the scan's points still give the levels ("levels": "dtm" takes the DTM's own heights); with no DTM, as before. R06 (shared result test, scorer 1.1): on the 0.5 m DTM the same five shares as round 1 (0.973 / 0.940 / 0.980 / 0.977 / 0.940); with the DTM's own heights 0.957 / 0.960 / 0.957 / 0.960 / 0.957.

### "Footprint" alone is the buildings (Claude Code, 18 Nov 2026, branch leica-ai)

The owner's one meaning for the shared AI script (fix list item 14): "footprint" or "footprints" on its own now gives the building outlines (mode buildings), as in PostTerra CloudMapper; the outline around everything only for "footprints of everything", "trees too", "all shapes", "the whole site" (mode footprints, now said in the action). The recogniser, the folder's batch steps, the AI's instructions, the built-in example "get the footprints" and two hints in the outline report follow it; the job's own default (no mode) is unchanged. The eval set's "get the footprints" expects the buildings now.

### "Clean the noise for the surface" is the ground filter with a fine cloth (Claude Code, 18 Nov 2026, branch leica-ai)

The owner's choice (fix list item 15; the shared AI script's clean_surface): "clean the noise for the surface", "clean the road", "keep only the ground" and "keep only the road surface" run the ground filter with a 0.5 m cloth and a 0.25 m threshold (ccUnderstand's clean_surface word list, the built-in examples, the AI's instructions); "clean noise" stays the noise cleaning, "the ground points" / "the ground class" keep class 2. On the shared test scan road.las those settings keep all of the ground; the filter's defaults (2 m cloth) 64 %.

### A newer shared AI script leaves out only what this Leica can't read (Claude Code, 18 Nov 2026, branch leica-ai)

The other side's request: a shared folder that adds a new job or setting type must not stop an older Leica. A Jobs.csv row of a type Leica does not know is left out with its settings (a job) or alone (a setting) and listed; what really breaks the file (the VERSION line, a required column, a pair twice, an empty meaning, a setting before its job) still stops the whole folder. The status line counts what is left out, as PostTerra CloudMapper does ("AI script v4 (shared; 1 setting not in this build)"), and the panel's one-time note says it in plain words ("This Leica can't use 1 entry of the shared AI script: cloud_attribute's reference. The rest of it is used."). --shared-tests plants a "workflow" job, a "colour" setting and a "-{all:-}" cell in a test copy and checks the folder is still used and only those are left out. VERSION 4 and the VERSION 5 trial: the same tests and round trip as before.

### "Save it as ..." after a job saves what the job made (Claude Code, 18 Nov 2026, branch leica-ai)

The owner's yes to the save survey: the save took the selection, which after a ground filter, a raster or the building outlines was still the original scan ("save it as dxf" after the outlines wrote the scan's 210,746 points as a 26 MB DXF). The save now takes `"target": "newest"`: the part of what the last job made that suits the format - its lines for DXF / SHP, its groups of lines for KMZ / KML / GDB, its model for PLY / OBJ / STL / FBX, its cloud for LAS / LAZ / E57 (the one shown; the ground of a ground filter; the cloud of a raster), all of it for BIN / GLB - but only when that job was the last one and nothing else was picked since (then the selection, as before); "save it" picks the format from what the job made. The shared AI script's save of the newest result ("now save it as las", input newest) is sent so, and back. Leica's own reading: "save it / that / them / the result (as ...)" is the newest result; "save this", "save the scan", "save as las" the selection.

### Attached blocks split at their own roof levels (Claude Code, 18 Nov 2026, branch leica-ai)

Aniq's choice for the 0.8 m question ("try a better method"): the 2.5 m cell-to-cell split runs through the cells along a roof step (they hold both levels and the wall), so the shared test scan's B5 (17.0 m) and B6 (18.5 m), two blocks side by side, were one building; at 0.8 m, 8 of the 22 single-building clips and DUN split wrongly (an annex, a porch, a tower, 2.4 to 35 m below or above the main roof). Now each building's roof parts (cells within 0.5 m of each other, so a pitched roof stays one part) are compared by their own level (median): two touching parts are two buildings when they stand 1 m or more apart and are peers - the lower at least 75 % as high above the ground as the higher, the smaller at least half the larger's area, a step along 3 m or more, each touching the building's outside along at least the step's length (Pejabat Jabatan Muzium's raised inner roof, split off on the first try, stays). The higher block's edge is fitted to its own roof, and no building's edge fitting reaches into another building's cells. "keep the attached blocks together" (peer_split false) keeps them as one. Measured: B5 / B6 two buildings (R01 plan IoU 0.9324 / 0.9554 with the shared scorer 1.3, before 0.4830 each); the 22 clips and DUN: no split, the same buildings, two areas 0.04 % smaller (the fitting). TSS not measured (free RAM under 6 GB): to follow.

### The 3D outline at the real eaves; columns only where they stand on their own (Claude Code, 18 Nov 2026, branch leica-ai)

The shared 3D result tests (scorer 1.3) and both owners' swap to the more accurate way (PostTerra's method note as input, Leica's own code). A pitched or hipped roof (its tops span a metre or more and rise from cell to cell by 0.15 or more) has its eaves where its own slope meets each wall: a straight line across each eave side through the roof's points 0.35 to 1.2 m inside it, read where the roof's own points end; gable ends (the roof rises along them) are left out; the main roof's eave sides are the group along the most wall, a metre or less under the edge band's middle (an annex's sides, metres down, are not - the House clip). The outline, its true edge and the 3D frame stand at those eaves; before, the 1 m band's middle (0.4 m up the slope) and the frame at the roof's three quarters (2.3 m over the eaves on the gable house). Flat roofs keep their edge and frame rule (TSS's five-foot way). Side views lost their one-cell rounding (a flat roof drawn 0.17 to 0.30 m high), and a pitched roof's walls are drawn from their own points, to the eaves, the gables to the roof line. A stack seen from one face only at a wall's corner, or with the wall running on from it, is the wall's, not a column. "porch_split": true (off by default until both apps' checks on real scans decide it; on Leica's 22 clips it splits 4 annexes and porches off) makes a porch's roof its own building: a flat roof 1.5 m or more under the building it touches, 25 m2 and 1.5 m wide or more, mostly outside it, the roof stepping a metre along half their border; it has no side views and is no vehicle. R09: 6 of 6 (eaves within 3 cm; before 1 of 6, eaves up to 2.26 m high); R11: pillars 4 of 4 and no false one with the porch rule (FAIL without it: 2 false, the ridge 0.81 m off - the porch joined to the house); R01 and R10 as before.

### The ridge where its roof sides meet; the porch rule only for a roof open on its columns (Claude Code, 18 Nov 2026, branch leica-ai)

A level ridge moves to where its two roof sides meet (PostTerra's note 8a2: near each of its ends a line across it through the highest point of every 0.3 m square 0.3 to 3 m either side, each side falling away within 12 cm; moved up to 0.6 m, the hips and valleys that met it with it): R09's gable ridge 0.04 m off (before 0.18), the hip's 0.007 (0.026); R11's 0.002 m (before 0.11), and 0.08 with the porch joined (0.81). Every stack the column finder keeps is the wall's when the wall runs on from it (a corner seen from both sides too). The porch rule (still off by default) takes the shared guard: the low roof 20 m long at most and 2.3 m wide, its outer edge open underneath along 60 % (nothing from 1 m over the ground to under the roof), two columns or more under it. On the 22 clips and DUN it now splits one porch off (the House clip's 35 m2 roof 3 m high; before the guard, four annexes), so it stays off; R11 passes with it on, and with it off fails on 2 side-view uprights at the corners of the walls found 0.35 m inside the house only.

### The shared result names; a taken file name is never replaced unless asked (Claude Code, 18 Nov 2026, branch leica-ai)

The results take PostTerra CloudMapper's names (Aniq: "Yes, same names"), so the shared AI script's next step finds them in both apps: remove trees "<cloud>.without_trees" and the hidden "<cloud>.trees"; noise cleaning "<cloud>.cleaned" and the hidden "<cloud>.noise"; the ground filter "<cloud>.ground" (shown, also when its cloud was hidden) and the hidden "<cloud>.off_ground"; the surface clean (0.5 m cloth, 0.25 m threshold) "<cloud>.cleaned" and "<cloud>.noise", or "<cloud>.surface" when a "<cloud>.cleaned" is in the tree already; the DTM "<cloud>.DTM" (a point per cell), "<cloud>.DTM_mesh", "<cloud>.ground" and the hidden "<cloud>.off_ground", with " (<cell> m)" when two or more cell sizes are made; "separate ground and trees" the same names. Every lookup that found the old names finds the new ones (the DTM's copy in the video look carries a mark instead of its name; the views, edit_dtm, sections on the DTM, "save it" after a job). Kept as they were (known differences): the noise cloud (PostTerra keeps none), the groups ("DTM <cell> m", which edit_dtm replaces as a whole, and the video's "off-ground points_csf"), the GDB (its feature classes are replaced by name). An AI save into a name that is taken goes beside it as "<name> (2)" and says so; "overwrite" replaces it; the file name drops a file ending inside the cloud's name ("tile.las.without_trees" saves as "tile.without_trees.las"); File > Save is as before. Measured on a copy of scan_a: each job's names as above, two saves "scan_a.ground.las" and "scan_a.ground (2).las" with the note, with "overwrite" one file; the eval set and routes.txt as before (726 of 727, the known one), the shared tests on the round 5 trial folder line for line as before (42 / 69 / 15).

### The shared edge snap on the walls' bottom; a side view's upright by a column left to the column (Claude Code, 18-19 Nov 2026, branch leica-ai)

PostTerra's 3D method 8b, items 1-4 (Aniq: "Yes, wait for it"): `BuildingOutlines::EdgeSnap` moves each straight side of a ring (a run of edges within 3 degrees on one line, 2 m or longer, on the outline's main directions within 3 degrees; oblique sides stay) onto the 2 % outermost of the points near it (1.5 m inside to 1 m outside, 0.5 m from its ends, 30 points or more along half its length) when that is 0.05 to 0.6 m away, every vertex on its line with it. Leica's outline already lies on the roof's own edge (step 6f), so it goes on the ring the walls stand on: the bottom traced from the wall-base cells, with the walls' points 1.9 to 2.8 m up (over the cars), the 2 % taken step by step along the wall and the side put where most steps put it (over the whole side, the piers in front of the Sarawak Tourism Board's set-back ground floor pulled its bottom out 0.49 m and 8 stacks behind its walls became columns). "edge_snap": false leaves the bottom as traced. A side view's upright at a corner within 0.75 m of a column drawn there is the column's and is not drawn again (the face goes on as open lines). R11 with the porch joined (Leica's default): PASS - pillars 4 of 4, 0 false (before 2: the uprights at the bottom's corners 0.35 m inside the house), column centres 0.009 / 0.007 / 0.003 / 0.004 m off (before 0.12 / 0.007 / 0.003 / 0.075), plan IoU 0.950 (0.947), eaves, ridge and ridge line as before; with the porch rule on, PASS (plan IoU 0.934). R09 6 of 6 as before (B6's plan IoU 0.9244, before 0.9243); R01 line for line, R10's shares as before. The 22 clips and DUN (all sides): every plan the same, bottoms moved on 13 of 23 (60 sides, 0.22 m on average, 0.52 m at most), columns as before (267 segments), side views 1945 -> 1932 segments, doors and windows 4980 -> 5036 (found again on the moved walls).

### --shared-tests by the four agreed scoring rules (Claude Code, 18-19 Nov 2026, branch leica-ai)

Both apps' runners score the shared tests the same way: 1. a setting with no Leica cell, or one the loader left out, is taken out of the expected answer; 2. a setting that only names which entity (compare's before / after, sections' line and surface, the names to measure, move or organise, cloud_attribute's reference) passes when Leica leaves it out; 3. a job with no Leica cell expects Leica's "can't" in words naming its closest job - no job runs here and the AI is told "Leica can't do <job> (...). <the closest>."; 4. in building_from_photo a setting the user did not give (storeys, sizes, roof, facade: read off the picture) is an estimate and is not compared, the job, its calls and any setting the user gave are (the shared script's line 102). Each row says which rule changed it ("[rule 1; old: FAIL]"), and "old scoring: ..." keeps the count before. VERSION 5 trial: 51 pass, 45 fail, 11 the AI's (old 43 / 51 / 13); rounds 4 and 5: 51 / 62 / 13 (old 42 / 69 / 15) - T03, T10, T27, T31, T32, T41, T47, T97 and T109 pass by rule 1; T52 and T73 fail by rule 3 (organise's notes name no closest job); T38, T46, T121 are Leica routing gaps (a job runs where Leica should say it can't). Rule 4 has nothing to act on in T51 / T83 / T85 / T86 / T87 yet: Leica's own photo call is not turned back (the folder's cell fixes "engine": "leica" and "anyway": true, which Leica's call leaves out) and T83 goes to make_model; on a test copy with a plain cell, estimates are left out and a given "3 storeys" is compared.

### A file type Leica doesn't write: the closest type first (Claude Code, 19 Nov 2026, branch leica-ai)

Aniq: "Yes, closest first". For the types only one app writes (the VERSION 5 save job's format row: "ifc: dxf, shp or gdb; 3dtiles or 3tz: 3dml for a mesh, or slpk; geojson: shp; 3dml: 3dtiles"), a refused save says "The selection cannot be saved as XYZ. The closest: <type>. Formats that work for it: ..." - the first of the list Leica writes for that selection; the list is read from the shared folder in use and built in for one without the row. A type with no such closest (a polygon as LAS, 3D Tiles of polylines) keeps the line as before. "format": "3dml" writes 3D Tiles for TerraExplorer, as "save it as 3dml" typed did since 10 Nov, instead of refusing it. Measured: a scan as IFC "The closest: DXF.", as GeoJSON "The closest: SHP.", as 3DML saved as 3D Tiles; outlines as IFC and GDB saved, as GeoJSON "The closest: SHP.", as 3DML / 3D Tiles refused as before; the eval set and routes.txt as before.

### The shared undo / redo, one shape, the distances to a model; compare's own alignment (Claude Code, 19 Nov 2026, branch leica-ai)

The translator's list of Leica operations has undo and redo (no keys), so the shared undo / redo jobs convert both ways, and an AI's {"operation": "undo"} / "redo" runs the panel's own Undo / Redo (it was "not something I can do yet"). A build of one part turns back into the shared add_shape (its type through the shape map, size and position by their x, y, z), not add_shapes. cloud_attribute's reference is command_line's new "reference": the cloud or model the selected cloud is compared with, by its name with or without its file ending, taken second (the scan first: the other cloud selected, else the largest), and a model measured with -C2M_DIST instead of -C2C_DIST; "-C2M_DIST" turns back into the shared distances. A fixed key of a job's Leica steps that Leica's own call leaves out still fits when it is what Leica does anyway (compare's "align": true), so Leica's "change detection" is the shared compare again. Round 5 trial: 55 pass, 58 fail, 13 the AI's (before 51 / 62 / 13): T30, T124, T77, T81 now pass; round trip 134 the same, 39 can't, 13 differ (before 129 / 42 / 15: undo, redo, the reference, the two add_shape examples); left out only batch_folder.steps. Still different: T104 (Leica's own compare runs for "compare the scan to the design model"), T79 (its volume), "compute the roughness" (-ROUGH needs a radius the shared answer does not give), T18 is the AI's and converts as the reference converter's.

### The five decisions of 18 Nov: 15 m2 buildings, a photo built at once, a DTM without its surface, "photo-real" is the detailed model, EXTRACT_CC 9 (Claude Code, 19 Nov 2026, branch leica-ai)

Aniq's yes to five items, the same as the shared AI script's fixed steps: the building outlines keep buildings from 15 m2 (was 20; footprints stay 10); a building from fewer than four photos is built at once, the walls with no photo drawn as guesses and named in the answer ("anyway": false asks for the others first); dsm_to_dtm makes the DTM's surface only when asked - a terrain mesh, a TIN, a 3D model of the terrain, or a model file (obj, ply, glb, stl) - since contours, the terrain maps, sections, volumes and edit_dtm read the DTM's grid, not its mesh; "realistic", "photo-real", "reality mesh" ask for the detailed model (make_model detail high), "light" / "lighter" the light one; the AI's text separates a cloud's detached pieces with -EXTRACT_CC 9 100. The translator takes Leica's own calls without those fixed keys as the shared jobs (min_area 15, surface false, anyway true, engine leica). Measured: on the 22 clips and DUN two more buildings (the Historical Kuching District Office's 18 m2 structure 3.9 m high, the Sarawak Tourism Board's 16 m2 one 4.5 m high, 39 -> 41 in all); R01 and R09 line for line as before; one photo: built at once (before: "send the other 3"), "No photo of the back, the left side, the right side: drawn as a guess"; a DTM: no mesh, its contours, sections and edit as before ("dtm mesh" and "dtm and save as obj" ask for the surface); T125 "make a photo-real model of this building" routes to detail high; the shared tests on round 5: 62 pass, 51 fail, 13 the AI's (before 55 / 58 / 13; T51, T61, T65, T74, T85, T86, T125 now pass); the eval set and routes.txt as before.

### The AI's level is Max unless the user picked one (Claude Code, 19 Nov 2026, branch leica-ai)

Aniq: "High, like Anthony". A level never chosen in the panel's Effort menu is Max (Gemini: thinkingLevel high, 32768 output tokens), not Auto; a level the user picked is saved and stays. The request the panel would send for "what is a dtm" (written to a file, not sent): generationConfig {"maxOutputTokens": 32768, "thinkingConfig": {"thinkingLevel": "high"}} - before {"maxOutputTokens": 8192}.

### "Save the footprints for GIS" saves what was made, as polygons (T43; Claude Code, 19 Nov 2026, branch leica-ai)

The shared answer for "save the footprints for GIS" right after the footprints is a save of the newest result as SHP. "Save / export the footprints / buildings / outlines for GIS / QGIS / ArcGIS / Google Earth / AutoCAD" is now that save (shp, gdb, kmz, dxf) instead of making the outlines again; a format named ("as a shapefile", "as kmz") goes to the matchers before, as before. A save of a colour-index footprint's lines as SHP or GeoJSON writes its polygons with ID, AREA_M2, PERIM_M, BASE_Z, ROOF_Z and HEIGHT_M (what "save the footprint as a shapefile" makes); a save of closed lines (the building outlines) as SHP writes polygons, not lines (File > Save keeps the program's own choice). Measured: after the building outlines, "save the footprints for GIS" wrote a PolygonZ shapefile of the 5 buildings from the outlines made (before, the outlines were made again; a save of them as SHP wrote lines, PolylineZ); after a colour-index footprint, the footprint's polygon with its areas and heights; the shared tests on round 5: 63 pass, 50 fail, 13 the AI's (T43 now passes, every other line as before).

### The AI's text after the shared audit (Claude Code, 19 Nov 2026, branch leica-ai)

The 95 items of PostTerra's audit of Leica's AI text (parts 1-3; part 4 waits for the owners), with the bridge's merge notes: 75 done (37 + 93 + 120 and 41 + 96 as one edit each, 44 = 113 and 47 = 115 once): the outline of a building is the 3D outline with doors and windows, a recolour of outlines already made is said and offered, right_angles false unless squaring is insisted on, scan_from, the 3D buildings' flat roofs said, "save the buildings as ..." saves what was made, open_file by a name, the layout / strata plan is Leica's "can't" with its closest jobs (its two examples gone), a filter with no field asks, "remove everything above N m" asks which datum (above the ground: clean_noise high; above an elevation: slice, relative false), the forest scene instead of rigidness 1, no cell size or cloth sent unless given, the DTM examples without a cell size, compare lines the scans up (align true), volume between two clouds is a pile or a design against the existing ground, two dated scans are compare, a cell of 0.5 m, filter_trees' ground_threshold and site rigidness, one shape is a build with one part (create_sphere / box / cylinder no longer listed), a photo model only without the building's scan or when the photo is named, snapshot listed, the gradient, move_to_origin only when asked, subsample 10 % with no figure, split_levels cuts every level, -DELAUNAY only when typed, the Tripo engine only when named and confirmed. Already in the text: 4, 9, 10, 11, 12, 80. Skipped: 25 and 108's file-3 part (Leica's jobs list sits in the AI teaching check folder), 48, 49, 85 (open_raster takes a path, not a bare name), 63 (waits with 62), 88 (39 done), 98 (Leica builds at once now), 105 and 106 (108 and 107 done), 118 (Leica's step first: whether the radius commands take an automatic radius). Wrong for Leica (4, taken back): 60 and 78 ("shaded relief" is the hillshade), 100 (the model for ArcGIS Pro as GDB), 117 (the point density map without its PNG) - Aniq's eval set expects "shaded relief and save as png" as relief, the ArcGIS Pro model light as GLB, and the density map as PNG; with them, 3 of its rows went from right to wrong. Measured: the eval set as before with the four taken back (dev 312 / 514, held-out 163 / 202), routes.txt 728 of 729.

### 2.16's release check: the saves of "what the last job made", the DTM's surface for GDB / KMZ, the "(2)" names (Claude Code, 19 Nov 2026, branch leica)

The release check of 2.16 compared it with 2.15 on copies of the shared test scans (private copies of the harness, nothing sent). Fixed: "save it as las" after the trees were removed in place saved the removed trees (now the scan without them, as 2.15: 269,438 points); after classify it saved "Ground (2)" alone, or failed when stray points were set aside (now the classified scan, as 2.15); a DTM saved as GDB, or as KMZ without contour lines, wrote nothing and said nothing (the surface is made for them again, and a missing one is said); "save the footprints for GIS" on a scan with no outlines saved the scan's points as a 6.7 MB shapefile (the outlines are made with that save again; right after outlines or footprints it is still a save of them, T43); after a ground filter the next job ran on the ground alone ("make the building outlines" found nothing; the scan stays selected, as 2.15); "make a dtm surface" made no surface; "save it as las and overwrite" added "(3)", "(4)"... (the word now replaces the file); a save of several files with one name checked only the first for "(2)"; after "separate ground and trees" "save it as las" saved its 754 low points as the ground (now the trees it selects); every SHP save of closed lines wrote polygons (now only the outlines' and footprints'). The route checker takes list values, and the harness tools' installed-folder guard reads either slash.

### 2.16's release check, round 2: "don't overwrite", the outlines saved for GIS, the attached blocks' bottoms, the gables square to the grid (Claude Code, 19 Nov 2026, branch leica)

The second round of 2.16's release check (private copies of the harness, the shared test scans and made-up ones, nothing sent). Fixed: "save it as las, don't overwrite the old one" (and "without overwriting", "do not replace the file", "so it doesn't overwrite my scan", "keep the old file") replaced the file - the overwrite word is now not taken when it is said not to, and a file replaced when asked is said in the reply; "save the footprints for GIS" (or "now save it as shp / dxf", "for autocad", "for google earth") right after the building outlines wrote the lines through the program's own writer - one column, no .prj, the courtyard lost, "19 entities" for a file of 6 - and now writes them as the outline job's own save does (the kept buildings of the last outline job, let go when another job makes something; one deleted or hidden in the tree is left out); a DTM saved as GDB / KMZ with "surface": false said the surface "could not be made" (now that it was turned off), as KML it made the surface and saved nothing (KML now as KMZ: the surface goes in a KMZ), and as KMZ with its contour lines it made a surface nobody saved (now only without contour lines; flat ground with no contour line says so); "make the contours of the terrain surface" asked for a mesh; the sections' CSVs were checked for "(2)" under a name they never have; "building outlines, keep the attached blocks together" also turned off the 2.5 m height split; the bottoms of attached blocks split at their roofs (C9) stopped 1 m short of their shared wall, which got two side views 1.5-2 m apart inside the blocks (gable_house B5 / B6: now both on the wall, within 0.34 m; a block on a slope: within 0.32 m); a gable square to the grid was taken for a flat roof (its rises along the ridge, about 0, were half the samples: one sample a cell, the steeper rise, now - the 0 degree gable house at 14.00 m like the turned ones, a shed roof at its low eaves 14.04 m, flat roofs 0.05 against the 0.15 threshold). The outline job's save is one function now (saveOutlineFiles): its own files byte for byte as before.

### 2.16's release check, round 3: "don't overwrite" in other words, the DTM's surface asked for in plain words, the flat-ground KMZ (Claude Code, 20 Nov 2026, branch leica)

The third round of 2.16's release check (private copies of the harness, the shared test scans, nothing sent). Fixed: "save it as las instead of overwriting the old one" (and "rather than overwrite", "avoid / prevent overwriting", "so the old file isn't / shouldn't / cannot be overwritten", "mustn't", "I wouldn't want to overwrite", "nothing should be overwritten", "overwrite nothing", "overwriting is not allowed") replaced the file and said "replaced, as asked" - the negation is now one check of the clause before the word (and "nothing" / "not" after it), and the spelling check leaves "shouldnt" alone (it made it "should"); "I don't need the old one so overwrite it" and "no need to keep the old one, overwrite it" now overwrite (they went beside it as "(2)"); "make a dtm with the surface" (and "and its surface", "I need the surface too", "dtm for google earth with the surface") made no surface since the DTM has one only when asked - in a DTM request the word "surface" now asks for it, except when said not to ("without the surface", "no mesh": "without a mesh" had made one) and for contour lines "of / on the surface"; "dtm for google earth" on ground flatter than its default 1 m contours saved nothing (round 2 made the surface for a KMZ only without contour lines) - the surface is made then after all and its save offered, as 2.15; the DTM's report says "plus a surface" when one was made, and how to ask for one when none was. Measured: 53 overwrite phrasings 28 -> 53 right, 49 DTM requests 28 -> 49 right; routes.txt, routes_key.txt, the shared tests and the outline saves as before.

### The LAS classes in their own colours in the 3D view (Claude Code, 20 Nov 2026, branch leica; Aniq's yes for 2.16)

Since 14 Oct 2026 the 3D view showed every LAS class in the colour of the class below it: a building (6) in high vegetation's dark green 0,110,0, the ground (2) in unclassified grey 205,205,205 (the class maps were right: they take lasClassColour directly). The class colour scale gave class c the band c / 256 to (c + 1) / 256 of a scale from -0.5 to 255.5, but the view's look-up with 256 steps - and the colour-ramp shader's table - takes class c from the scale's table entry just below c / 256, in the band of class c - 1. Each class's band now runs from c - 0.8 to c + 0.2 in class units ((c - 0.3) / 256 to (c + 0.7) / 256), as PostTerra fixed it. Checked with the program's own colour scale code for every class 0 to 255: 255 of 256 classes in the wrong band (237 in a wrong colour) on the stepped look-up and on the shader's, 0 now; the unstepped look-up right before and after.

### 2.16's release check, round 4: "don't just overwrite", the DTM's surface "as a tin not a grid", flat roofs with a top floor, the pitched terraces' bottoms (Claude Code, 20 Nov 2026, branch leica)

The fourth round of 2.16's release check (private copies of the harness, the shared test scans and made-up scans, nothing sent). Fixed: round 3's clause rule ended the "not" at a "just" right after it and no longer took "donot", so "save it as las, don't just overwrite the old one" (and "do not just replace the file", "never just overwrite", "donot overwrite the old file") replaced the file and said "replaced, as asked"; a later mention without a "not" won ("don't overwrite the old one, overwriting it would lose my edits"); "jangan / tak nak overwrite", "dun", "refrain from", "stop / be careful about overwriting", "never, ever overwrite", "do not, I repeat, overwrite", "make sure overwriting doesn't happen" and a "not" further than 30 characters before were not understood - now a verb's "not" reaches 60 characters and past "just / simply / ever", a "not" right before a comma reaches past it, and any mention said not to keeps the file; "no problem / never mind / don't worry" are not a "not" ("it's not a problem to overwrite the old one" overwrites). The DTM's surface: round 3 took the "not" of something else for the surface's, so "make a dtm as a tin not a grid", "a dtm surface not contours", "a dtm without trees as a mesh", "without vegetation as a tin", "I don't want contours I want a dtm surface" and "don't forget the surface" made none (2.15 made a surface for every DTM) - a "not" before the word now counts only when nothing but small words ("a", "the", "need", "want", "any", ...) stands between them, and after it only "is not / isn't" or a "not" that ends the request ("surface not needed"). The 3D outlines: a flat roof with a top floor or a plant room on a quarter to three quarters of it, 3.5 cm rough or more, was taken for a pitched roof with no eave edge (the rise from a 25 cm cell to the next was its noise), so its 3D frame and side views stopped at its edge, under the top floor - the outermost cells' height is now taken for the eaves only when the roof also rises over a metre. On a terrace of pitched-roof houses split by their roofs (C9), round 2 left the bottoms unshrunk along the shared walls and they ran 0.6-0.8 m into the neighbour - along an attached block's top, the bottom is now cut back to it. Measured: overwrite phrasings 24 -> 46 of 47 and 27 -> 40 of 42 (the misses route to the file conversion, as before), 4 -> 9 of 9, round 3's 53 of 53 kept; DTM requests 22 -> 37 of 39, round 3's 49 of 49 kept; a new set of 65 63 right; "as a tin not a grid", "without trees as a mesh", "don't forget the surface" 0 -> 28,322 triangles (as 2.15); the set-back and two-level roofs' frames 18.0 -> 19.5 / 20.5 m (as 2.15), the pitched terrace's bottoms 17.3 m2 of overlap -> 0 (within 0.1 m of the party walls), the mirrored one 26.8 -> 1.0 m2; the owner's 25 clips, routes.txt and routes_key.txt as before.

### Leica's own built-in AI rules kept in Python (Claude Code, 21 Nov 2026, branch leica)

Aniq asked for Leica's own AI text in Python instead of text inside the C++. SYSTEM_PROMPT (the instructions sent to the AI with every request, with its developer-only Tripo and token parts) and BUILTIN_TEACHING (the 211 built-in examples) moved out of src/ccAniqAIDlg.cpp (980 lines) into ai/leica_ai_script.py. The build runs that file (LcmAiSources.cmake, at configure time and again whenever the .py changes; Python 3 is now needed to build) and it writes leica_ai_script.h into the build folder, which ccAniqAIDlg.cpp includes; the header is only rewritten when its text changes. Proof: the old C++ text and the text made from the .py, compiled side by side, are byte-identical for every edition setting (developer 69,650 + 20,092 characters, user 68,555 + 20,092); both editions build; the user edition still holds no Tripo or credits text; routes.txt gives the same 729 answers as 2.16, no request written. The shared AI script with PostTerra is unchanged (its own folder). `python ai/leica_ai_script.py text developer` prints the rules as the developer edition sends them.

### A building's 2D drawings: the footprint plan, the roof plan and a flat elevation of each side (Claude Code, 21-23 Nov 2026, branch leica; Aniq's "Yes, build it in 2.17")

The shared job building_2d_drawings, new in Leica as the operation of the same name (`opBuilding2dDrawings`). It draws the building's 3D outline (building_outlines, buildings, all sides, windows unless "no windows", columns unless "no pillars"; the one just made on the same scan is used again) and flattens it, measuring nothing again, the way PostTerra flattens its own (its method note of 21 Nov 2026, 4.1-4.6, sent by the shared session): the footprint plan (FOOTPRINT, ACI 7: the 3D outline's bottom as it is; courtyards on FOOTPRINT_COURTYARD), the roof plan (ROOF_PLAN, ACI 10: the 3D outline's top, the roof's edge at the eaves; ROOF_PLAN_LINES, ACI 1: its ridges, hips and valleys seen from above; the steps of flat roofs on a layer of their own, ROOF_PLAN_STEPS, and the towers on ROOF_PLAN_TOWERS) in the scan's own X Y with a .prj, and the elevations: the ground ring walked counter-clockwise from its first corner turning more than 15 degrees, an edge joining the side being built when within 12 degrees of its first edge with its far end within 0.3 m of its line, or shorter than 0.2 m; no elevation under 2 m; X along the side from its left end as one faces it, Y the scan's Z, the foot at the building's ground, the sides from the one facing nearest north clockwise, 10 m apart, each named by the way it faces ("North side", two the same way numbered) - its largest text. A side's top is the highest of the wall's top at its corners (the 3D outline's side views there, else the eaves), the roof parts' corners (the roof edge, each tower's top) and the roof lines' points within 0.4 m of its line (so a gable climbs to its ridge), and a tower whose ring crosses that band (Leica's towers are blocks of their own); points under 5 cm apart merged, a middle point within 2 cm of its neighbours' line dropped. Windows and doors are the 3D outline's own with every corner within 0.6 m of the side's plane (0.3 m past either end), each with its size; columns on the nearest side they stand in front of (0.3 m behind to 4 m in front) on ELEVATION_PILLARS (ACI 9); floor lines only for floors seen in the scan (over 0.5 m above the ground, 0.3 m under the top: never guessed storeys), the levels' heights at the right end, the width, the height and the storeys as dimensions; the layers and colours of Leica's elevations (ELEVATION 7, _WINDOWS 5, _DOORS 30, _LEVELS 1, _TEXT 7, _DIMENSIONS 8). Files: <scan>_building_<n>_plans.dxf and _elevations.dxf (R12), a PNG of each beside it and one of each side alone (writeDxfPicture: another name and title; a text's letters now count in the picture's frame - a level at a side's right end was cut off), in a folder picked, the batch's folder, or a "folder"; a taken name gets " (2)". Settings: products (footprint, roof, elevations, joined by +; default all three), which (one: the building in the selected or named polyline, "building 3", else the largest, said; all), building, openings, pillars, detail (taken; the 3D outline has no finer setting yet, so detailed draws the same). Routing: `localDrawingsAction` before the four views, the picture maker and the levels - elevations of a building, elevation drawing(s), flat elevation, facade with drawing / DXF / plan / heights, side view with heights, 2D drawings, footprint plan, roof plan, lukisan elevation, pelan bumbung, the Chinese elevation / roof plan / 2D drawing words, "outline it in 3D and give me the elevations"; not floor plan, footprints, 2D outline, an elevation that is a height, the 3D outline alone or split by floor. The AI rules (ai/leica_ai_script.py) describe the job, six new built-in examples, "elevations of the building" and "side view of the building with the heights of each floor" now this job; registered in the operation lists, the batch, the step report, data/leica_jobs.tsv (and make_leica_jobs.py) and the welcome text. Measured (offline, nothing sent): routes.txt's 729 requests of 5015c34f give the same answers but the three meant to move (elevation drawing of the building, elevations of the building, roof plan of the building); with 39 new lines 767 of 768 right (the one wrong, "make a 3d model from the 4 views", as before); routes_key.txt 11 of 11; the shared tests on the trial 8b folder 61 / 67 / 17 -> 61 / 68 / 16 (T140-T145 now run building_2d_drawings, which the folder's Jobs.csv still sends to split_levels), and on a test copy with Leica cells for the job 67 / 62 / 16 (T140-T145 pass). St Peter (every 5th point, 16 M): 48 s, footprint 910.5 m2, roof plan 1,421.5 m2 with 9 roof lines, 50 sides with the 3D outline's 18 windows and 10 doors - its 3D outline's ground ring has 246 corners (190 pieces under 2 m), so the west front between the towers has no side of 2 m and only one tower reaches a side (25.3 m on north side 8); straightening the ring by 1-2 m still leaves 41-61 sides: the 3D outline of the church, not the flattening, is what to improve. Sample-Layout: building 8, 23 sides, 3 windows, 3 pillars; the shared gable house: 4 sides, the gables up to the ridge (9.01 m), the long sides at the eaves.

**25 Nov 2026 - building outlines "walls first" (S1.1), fixed and measured.** St Peter's church (Aniq: "can you focus on doin st peter church"): its nave roof is so thinly scanned (264 points a m2, 22 % of 0.25 m cells empty) that the roof-first outline kept 40 % of the church. Step 6w (`ccWallsFirst`, `ccWallPlanes`): each building's walls as planes - upright surfaces in two height bands (the walls at the ground, 0.3 m to 45 % of the height; the main walls, 45-70 %), the inside found by rays in the grid's 8 directions (gaps up to 3 m bridged) and filled; an open arcade standing out up to 5 m in front of a main wall left out as an overhang (the shared rule of 23 Nov 2026: the footprint on the main wall), with the arcade's roof pieces; walled parts with no roof over them (a yard of screens) left out; the outer edge traced, each edge refitted to the wall points (three trimmed least-squares rounds), edges within 10 degrees of the main directions turned onto them, walls in one line (0.8 m, Leica's smallest wall step) joined, corners where walls meet, square steps where parallel walls are offset. Used for the bottom where walls were seen along 60 % of it, and as the outline itself where the roof outline covers under 85 % of the walls' footprint and walls were seen along 70 % ("walls first"). On by default from above; a street scan keeps its facade fit unless "wall_planes": true. 8c: the windows and doors also on an open arcade's face (one long face per wall), an opening reaching the ground there an ARCH (record.arches, on the doors' layer, named "arch"); one box per opening (two on one face overlapping by 15 cm or more each way become one box round both; an arcade's and the wall's behind it, the arcade's kept; "one_box": false). 2D drawings: the shared main-sides rule ("main_sides", on), each side's top along its wall from the wall's own points (6w: the third highest point every 0.25 m within 0.25 m of the wall plane - the nave at 13.2-13.3 m as the points, not the dormers behind it; a tower's part flat at its top), each opening on one side only (its depth band, PostTerra's rule, or an arcade's face up to 4.5 m in front), plan corners under 5 cm apart merged (PostTerra's method note 2.5). St Peter every-5th: footprint 910.5 m2 / 236 corners -> 1,904 m2 / 33 corners (the main walls, both west towers, transepts, chancel, apse, SE annex; 302 m2 of arcade strips as overhang); 50 sides -> 22; openings 18 W / 10 D -> 42 W / 17 D / 9 arches (16 found twice drawn once); lines within 10 cm 9.6 % -> 22.7 %; against Aniq's confirmed reference (82): any kind precision 0.39 -> 0.57, recall 0.13 -> 0.48, by kind 0.11 / 0.04 -> 0.51 / 0.43 (arches 9 of 9 right, 9 of 16 found). Synthetic scenes: walls first never chosen (their roofs are whole); the bottoms come to the scenes' exact sizes (gable house 442.7 -> 431.9 m2, sides 24.25 x 18.25 -> 24.00 x 18.00 m as built; porch house 135 -> 108 m2 with the post-held porch roof as overhang, 5 sides -> 4 of 12.00 / 9.00 m; podium 620.9 -> 599.9, set-back 303.8 -> 300.0, shapes 265.1 -> 240.0).

**25 Nov 2026 (2) - walls first, St Peter's three scans.** A gap in the walls no longer cuts a building in half (7 of 8 ray directions; strips against the strict inside and on the outer edge): drone bottom 1,110 -> 1,862 m2. Pieces of an open arcade's roof are left out as overhang on every wall-planes run, not only walls first (drone / clean: 11 small buildings gone). On trial, off ("annexes_apart"): lower buildings against a building (under 0.6 of its height, half inside its walls, not in its overhang strips) left out of its footprint - on St Peter every-5th it cut the SE annex's roofed part and left its screened yard, a notched ring (37 corners, 26 sides), so the SE annex stays in on every-5th (65.7 m2) and out on the drone (its own building there) for now. Each wall's foot (0.3-2.5 m up) seen share: the bottom's AR.status OBSERVED (90 %+) or RECONSTRUCTED, AR.ground_seen, and the report's "Seen at the ground" line (St Peter: every-5th 81 %, drone 38 %, clean 44 % - the main walls behind the arcade are drawn down from the clerestory). An open arcade's arches also found by its piers (WallPlanes::ArcadeArches): drone arches 1 -> 14 of 16 found. The 3D outline's DXF names each window, door and arch on the shared AR_NAMES layer ("B1-W-001|window|OBSERVED|Window_001 (2.1 x 2.9 m)"), so the shared scorer reads the class without the tree. On trial, off: "open_front" (an overhang strip's front must be open at 0.5-2 m; on St Peter's scans the arcade fronts read 90-100 % filled, so it cannot tell them from a solid ground floor yet); a synthetic pair (tools: ground floor 4 m deep under a set-back upper block, solid front or arcade) stays a building of its own either way.

**25 Nov 2026 (3) - windows, doors and arches on St Peter, and the elevations' short sides.** (Commit 50064de6 before it: a door or an arch starts within "door_sill" + 0.6 m of the ground, else a window; an opening set back 0.3-2.4 m is drawn at its own depth, "recessed_openings"; pieces of one window side by side (under 0.35 m apart) or one over the other (0.5 m) are one box; REJECTED, the shared scheme's section 4: neither a hole nor darker and no wall round it - logged, counted, not drawn, "reject".) Now, each behind its own key (false: as before): the cells of a piece that is no saved building no longer keep a wall's points from the building's openings ("openings_free_cells" - St Peter every-5th: 12 m of the nave's north clerestory had no points, W01 10 -> 23 of 25 found); the stretch in line with an open arcade's face beyond its ends is a face of its own ("arcade_in_line"); on an arcade's face an opening down to the ground shut at the face (under 5 % of it more than 0.6 m behind, under half of it with no points) is a doorway, an open one an arch ("arcade_doors"); Openings() takes speckleFilled - a wall cell with 5 of its 8 neighbours dark or set back is opening too (a gate's bars, a tracery's thin stone), not within a metre of the grid's ends ("openings_speckle") - and slenderMaxHeight - an opening 0.6 of its height wide or less may be 10 m tall (lancets, the great west window), one over 5 m and 2.2 times as tall as wide reaching the ground is a window ("tall_openings"). 2D main sides: a tower's top only on a side whose own wall tops under it (away from its corners) reach within 2 m of it, and a lone top point 1.5 m or more below both its neighbours left out, the side's top then marked "top RECONSTRUCTED" under it and in the report ("side_tops_clean"). The developer's dump of each face's points (LCM_OUTLINE_DEBUG with LCM_OPENINGS_DUMP=<folder>) and docs/dev/opendrv.cpp to run one face through BuildWallGrid + Openings with the RT_FULL picture. St Peter against Aniq's confirmed reference (82; shared scorer v2), 50064de6 -> now, by kind precision / recall: every-5th 0.55 / 0.44 -> 0.73 / 0.73 (W 21 -> 35, D 6 -> 11, A 9 -> 14 of 48 / 18 / 16), drone 0.41 / 0.49 -> 0.65 / 0.63 (D 0 -> 4), clean 0.47 / 0.54 -> 0.66 / 0.61; boxes covering under half of their opening 8 / 19 / 10 -> 9 / 13 / 5. Drone elevations: North side 2's V-shaped top (a stray point at 0.7 m) gone; clean's two tower-corner returns 8.0 / 8.7 m off -> 3.7 / 0.3 m. The synthetic scenes and the routes unchanged.

**25 Nov 2026 (4) - the vision openings TRIAL (developer edition only, off by default).** "vision_openings": true runs the shared cmvision step cm_openings.py (SAM 2 on wall pictures of the scan) on this PC once for the scan (`ccVisionOpenings`: the cloud written to a temporary LAS 1.2, at most 8 million points, the local Python of C:\cc-git\deps\cmvision-env - LCM_VISION_PYTHON / _SCRIPT / _WEIGHTS - under the shared GPU lock LCM_GPU_LOCK, default C:\cc-git\deps\cmvision-gpu.lock, its DXF read back, the temporary files deleted; nothing sent anywhere). Its boxes lying on a building's faces (parallel, within 1 m) join Leica's own: one box per opening, Leica's door rule, named "vision finder (trial)"; the report says how many it gave and how many were on the walls. The user edition has none of it (LCM_WITH_VISION 0, the source not built). St Peter (shared scorer v2), by kind precision / recall, own finder -> with the trial: every-5th 0.73 / 0.73 -> 0.74 / 0.85 (87 boxes, 67 on the walls; W 35 -> 43, A 14 -> 16 of 16), drone 0.65 / 0.63 -> 0.62 / 0.63 (8 boxes), clean 0.66 / 0.61 -> 0.65 / 0.62 (12 boxes): SAM 2 finds little on the sparser drone pictures at 5 cm. 2 to 3 minutes a scan on the GTX 1650 (every-5th: 2.5 min). Then: the wall pictures' pixel from the scan's density (1.25 / the square root of the points a square metre of its plan, 5 to 15 cm; LCM_VISION_PX to set it): every-5th stays at 5 cm, the drone 9 cm (8 -> 84 boxes; by kind 0.64 / 0.76), clean 8 cm (12 -> 80 boxes; by kind 0.66 / 0.72).

**25 Nov 2026 (5) - elevation tops: corners and sides with few wall points.** "side_tops_clean" (on): a main side's own wall tops leave out the next wall's tops at its corners (within 0.2 m of its ends, on a side over 1.2 m) - the low annex sides of St Peter were drawn over their walls by the higher wall at their corner - and a side with its own wall tops in under half of its half metres is drawn "top RECONSTRUCTED (few wall points on this side)" (under it and in the report). Sides whose median top is within 0.3 m of their wall's points: every-5th 8 -> 9 of 22, drone 17 -> 18 of 24, clean 16 -> 17 of 22. Synthetic scenes unchanged.

**25 Nov 2026 (6) - a taller building's wall over a lower one's cells.** "openings_above_lower" (on): a point 1 m or more over the top of the building whose cells hold it goes to a taller building reaching that high within 3 m (its windows and doors are looked for on that building's walls). St Peter drone and clean: the west canopy's cells along the two towers' west faces held the towers' walls. By kind precision / recall: drone 0.65 / 0.63 -> 0.67 / 0.68 (W 34 -> 38), clean 0.66 / 0.61 -> 0.68 / 0.66 (W 33 -> 37); every-5th unchanged. Synthetic scenes unchanged.

**25 Nov 2026 (7) - doors on decks and sloping floors; the shared joining guard.** PostTerra's regression of Leica's kind rule (a door or an arch starts within 1.2 m of the building's ground) on 17 Kuching scans: on podium towers every entrance stands on a raised plaza deck 3.0 / 4.6 m over the building's lowest ground and became a window. Now ("door_deck", on) a door's foot is also measured from a floor seen in front of its wall: every point of the scan within 0.3-2 m in front of the wall under the opening (from 1.5 m below its bottom to 0.3 m over it, 30 or more) - level (80 % within 0.15 m, under 6 cm a metre across the depth, the opening within 1.2 m over it) or sloping (a street on a slope, a ramp: under 1 in 5, 80 % within 0.15 m of the fitted slope, the opening's foot within 0.6 m of it where it meets the wall) - but not the building's own roof left out as an overhang (half of the points on an arcade's or a porch's roof: St Peter's clerestory windows over the nearly flat arcade roof stay windows). The shared joining guard ("join_guard", on; PostTerra's and Leica's one rule of 25 Nov): two openings side by side or one over the other, a cell (0.125 m) or more apart, stay two when wall stands in their gap at 80 % or more of the height steps of their shared span (one step a cell; a step is wall when one of the gap's cells at that height is light wall - points on the face's surface, neither dark nor set back; "join_wall_test": "points" counts any point within 0.3 m of the face instead, PostTerra's way); a mullion or a transom (under a cell), or a gap with no wall, still joins. On trial, off ("pier_guard"): the same test inside the openings finder (its speckle fill and its pane merges under 0.3 m) - it parts the synthetic ribbon of panes between 0.22 m piers, but on St Peter splits W01.14 and W11.5 and loses W08.2 and W16.1 (every 5th). Synthetic scenes (tools synth_deck.py): deck_tower 17 W / 1 D -> 14 W / 4 D (truth); window_band 6 W either way (9 with "pier_guard"). St Peter: unchanged on all three scans. Real scans on C: (installed 63f361f9 -> 71d9d615 -> now, doors): the Kuching city tile (116 buildings) 192 -> 167 -> 184, DUN 32 -> 30 -> 32; the synthetic regression scenes unchanged.

**25 Nov 2026 (8) - elevation tops on their own ground; two trials for openings (off).** The walls' tops (6w: each wall face's third highest point every 0.25 m) are heights over the ground under them; they were put on the building's lowest ground, so a part standing on higher ground was drawn that much too high - St Peter every-5th's annex, on ground 0.5-0.6 m over the church's base, had its three sides drawn 0.4-0.6 m over their walls. Now ("wall_tops_ground", on) each top stands on the ground under it. Sides whose drawn top is within 0.3 m of their wall's points (median over half metres), by three measures of the wall's top - the 99th percentile / the 3rd highest point / the 95th percentile of a 0.5 m running max: every-5th 9 / 13 / 14 -> 12 / 17 / 17 of 21 sides with points, drone 18 / 18 / 18 -> 18 / 19 / 19 of 24, clean 17 / 17 / 16 -> 17 / 18 / 15 of 22. The gables' drawn tops already follow their coping (within 0.02-0.16 m of the 3rd highest point; the 99th percentile sits 0.4-1.2 m under a sparse coping). LCM_SIDE_TOPS_DEBUG=1 prints each elevation side's top candidates. On trial, off: "reject_shadow" (a window with no point in its box while something standing 0.3-2 m in front within 0.4 m of it reaches over its top is a scan shadow, REJECTED): St Peter unchanged (none of its false windows is empty), DUN 3 and the Kuching city tile 1 rejected; "wall_bands" (4 m bands of a face standing 0.4 m or more behind its lowest band, upright, get their own surface): St Peter by kind precision / recall 0.73 / 0.73 -> 0.61 / 0.77, 0.67 / 0.68 -> 0.49 / 0.66, 0.68 / 0.66 -> 0.51 / 0.63 (false windows along the eaves), the city tile 425 -> 445 windows on 23 buildings, DUN 165 -> 184. Synthetic scenes unchanged.

**25 Nov 2026 (9) - the 3D outline's lines on the scan.** Aniq: "some of the line arent accurate", "some of the line from the roof that u have to do redundant scan for that". Five changes to the 3D outline (building_outlines, all sides), each behind its own key (false: as before); measured by the coordinator's line_fit (each line's 0.25 m pieces against the nearest scan point). "frame_from_walls" (8f): a building drawn from its walls (6w) has its 3D frame (BUILDINGS_3D) on its bottom - the walls' ring - each side up to its own walls' tops at its two ends (the highest wall top within 0.6 m of its line, 0.2-2 m in from that end), each corner edge up to the higher of its two sides' ends; it stood on the roof's edge at one height, over the arcades and in front of the walls. Only the DXF's BUILDINGS_3D and the view read the frame (the shapefile, GeoJSON, GDB, KMZ and IFC write the footprints; SLPK and 3D Tiles the points and meshes). "side_tops_own" (8b): a walls-first building's 3D side views take their top from the walls' own tops on their line (the highest each half metre, not within 0.2 m of the side's ends, where they cover half of it). The side views' faces reach 0.6-3 m behind the wall, and on St Peter's steep nave roof they took in the roof 1.2-1.3 m behind it: the nave sides' tops stood a median 2.3 m over the wall's own top (15.6-16.4 m against 13.1-13.7 m over the base), in bumps where the cross gables rise. "tower_fit" (8g, `ccTowerFit`): each side of a tower's box moved onto its wall (the densest 0.1 m layer of points 1 m outside to 1.5 m inside it, along the middle 60 % of the side, over the body's upper two thirds) and its spire fitted to its own points (16 directions round the tip's axis, the 90th percentile distance in 0.5 m slices, the slope to the tip: four corners when the diagonals stand out 1.2 times the faces, else eight); the 2D drawings' tower blocks keep the box as found. St Peter's west towers: sides moved in 0.35-0.85 m (5.5 m boxes round 4.3-4.6 m towers), spires eight-sided, 1.7 m from their axis at the foot (the pyramid's corners stood 3.9 m out). "roof_lines_check" (8a, `ccRoofCheck`), the roof lines' second look: every 0.5 m along a ridge, hip, valley or step the roof's profile across it (0.25 m along, 2 m across, 0.2 m bins, the 90th percentile top) and the best break 1.4 m either side - a crease (slopes differing 0.15 or more) or a step (0.3 m or more), fitting at least twice as well as one straight line (3 cm noise floor). A line is SUPPORTED when its break lies within 0.4 m (height within 0.6 m) along half of its seen length (drawn as before), NEEDS_REVIEW when the break is there but 0.4-1.4 m away (drawn off its crease: kept, dashed, in the 3D outline and the roof plan, AR.status NEEDS_REVIEW, dotted over in the view), else NOT IN THE SCAN (REJECTED: left out, counted in the report). Its control (the supported lines moved 1, 2 and 3 m to each side): on St Peter's three scans none of the copies comes out supported (1 m copies all NEEDS_REVIEW; 2-3 m copies half NEEDS_REVIEW, half rejected); on DUN 40 of 2,220 copies and on the Kuching city tile 69 of 3,726 do (plus 6 and 24 landing on another drawn line) - every one looked at (DUN, 13) lands on a real step or valley in the scan at its new place that the wireframe did not draw. A refit of the off-crease lines onto their creases was measured and left out (its own control moved 11-19 % of the copies onto another crease). "reconstructed_dashed" (8h, `ccLineSeen`): every 3D line (frame, side views, towers, roof lines and steps, columns) cut into 0.25 m pieces; a piece with no scan point within 0.3 m of its middle is RECONSTRUCTED - in the DXF each straight run of them a LINE in the DASHED line type with AR.status RECONSTRUCTED in its extended data (APPID AR), the rest as before; dotted over in the view (a polyline cannot be dashed there); the DXF's picture draws them dashed. The closed 2D rings (BUILDINGS, BUILDINGS_ON_GROUND, TRUE_EDGES) stay whole polygons; ON_GROUND keeps its ring's AR.status. Figures, line_fit within 0.3 m / within 1 m / median, 71d9d615's final set (DUN: 50f6340a) -> now: BUILDINGS_3D clean 32 / 57 % / 0.64 m -> 51 / 80 % / 0.29 m, drone 31 / 59 / 0.66 -> 48 / 82 / 0.31, every-5th 40 / 63 / 0.50 -> 50 / 83 / 0.29, DUN 14 / 32 / 2.23 -> 20 / 45 / 1.12; SIDES 48 / 73 / 0.33 -> 57 / 83 / 0.24, 44 / 75 / 0.37 -> 53 / 83 / 0.27, 51 / 79 / 0.29 -> 61 / 93 / 0.22, DUN 22 / 49 / 1.03 -> 23 / 49 / 1.02; TOWERS 23 / 76 / 0.66 -> 61 / 93 / 0.21, 27 / 82 / 0.59 -> 66 / 95 / 0.17, 37 / 85 / 0.49 -> 69 / 93 / 0.21, DUN 5 / 14 / 4.13 -> 22 / 45 / 1.40. Roof lines SUPPORTED / NEEDS_REVIEW / rejected: clean 27 / 40 / 0, drone 33 / 37 / 0, every-5th 19 / 6 / 4, DUN 453 / 128 / 141, the city tile 1,260 / 418 / 159. Dashed (RECONSTRUCTED or NEEDS_REVIEW) share of the 3D lines: clean 3D 49 %, sides 42 %, towers 39 %, roof lines 43 %, steps 76 %; drone 51 / 47 / 33 / 40 / 86 %; every-5th 49 / 38 / 30 / 36 / 85 %; DUN 80 / 77 / 78 / 21 / 50 %; the solid pieces 97-100 % within 0.3 m of the scan (every-5th's 23 m of solid steps 88 %). Unchanged: the openings (the shared scorer's results identical on St Peter's three scans; DUN 165 W / 32 D, the city tile 425 W / 184 D), the 2D elevations (against 50f6340a, all sides on the three scans), the roof plan's lines on clean and drone (42, 46; NEEDS_REVIEW ones dashed there) - every-5th 9 -> 6 (3 rejected); the routes (767 / 768, with the key 11 / 11); the synthetic scenes - shop, gable and porch house as before (the gable house: 1 of its 6 roof lines, a 5.8 m hip, NEEDS_REVIEW), and five stand-ins for the lost repair4 scenes (stpeter_keep tools/synth_regress.py: an arcade, a podium with its tower, two turned gable houses, a set-back block, mixed shapes) with the five keys on against off and against the 71d9d615 build: buildings, footprints, windows, doors, true edges and names identical, only the 3D line layers differ.


**26 Nov 2026 - straight side views.** Aniq: "some of the line arent straight like the building itself" - the 3D outline's side views (BUILDINGS_SIDES) followed every bump of the scan: St Peter's big gables came out rounded, its nave pinnacles as humps twice their width, its towers' sides in curves. "straight_sides" (on; `ccStraightSides`): each side view in its own plane - its outline simplified at 0.3 m (Douglas-Peucker), neighbouring pieces turning under 12 degrees made one straight piece (a least-squares line through their points, new corners where the lines meet: a rounded gable becomes straight slopes), pieces under 0.5 m merged into their neighbours, pieces within 6 degrees of level or upright squared; and a bump on a level wall top (under 2.5 m wide, standing 0.4 m or more over the wall top - the median of the wall's own tops 2.5 m either side) redrawn from its own points ("redraw_bumps"): its base edges where the wall tops stand 0.2 m over the wall top, its height the 98th percentile of the face's points over it, pointed when those points (the second highest in each 0.1 m) narrow to under half its base at 80 % of its height, else a flat top between upright sides. "sides_under_towers" (on): a side view along a fitted tower's walls stops at the tower body's top (St Peter: its towers' side views stood 0.4-0.6 m over the bodies' top, 26.1 m over the base; the spires start there and are drawn on BUILDINGS_TOWERS). Measured with the keys on against off on the same build (dashing off, so each side view is one line): within 0.3 m of the scan - clean 57.4 -> 57.5 %, drone 52.6 -> 54.1 %, every-5th 61.2 -> 63.8 %, DUN 23.0 -> 22.7 %; corners 486 -> 323, 533 -> 380, 580 -> 380, 1,763 -> 1,477; bends (turns over 10 degrees) per 10 m 2.22 -> 1.54, 2.34 -> 1.63, 2.11 -> 1.50, 1.57 -> 1.35 - of which at the side views' own four corners 0.85 -> 0.82, 0.86 -> 0.80, 0.92 -> 0.89, 1.07 -> 1.06, on the tops' bumps (the pinnacles and gablets, now three or four straight pieces each) 0.82 -> 0.62, 0.83 -> 0.72, 0.60 -> 0.40, 0.14 -> 0.14, and elsewhere 0.55 -> 0.10, 0.65 -> 0.11, 0.59 -> 0.21, 0.36 -> 0.16. The nave pinnacles against the points within 0.6 m of the wall: clean drawn 1.80 -> 0.95 m wide (the points 0.80 m; 6 of 7 within 0.25 m), centres within 0.15 m 5 -> 6 of 7, height 2.1-2.3 m against the points' 2.3-2.4 m; drone 1.60 -> 0.95 m (6 of 10 within 0.25 m), every-5th 1.80 -> 0.90 m (10 of 11). Unchanged with the keys off against on: every other 3D layer (St Peter's three scans, DUN, the five stand-in synthetic scenes), buildings, windows and doors, and the 2D drawings (plans and elevations, all their figures); the 2D drawings job now passes the 3D outline's line keys on. Routes 767 / 768, with the key 11 / 11.


**26 Nov 2026 (2) - the 3D frame's tops level, stepping at corners.** fac072b6's "frame_from_walls" gave each side of a walls-first building's frame (BUILDINGS_3D) the highest wall top within 2 m of each of its ends, so a side ending at a tower sloped from the nave's height to the tower's: a piece 51 m long rising 11 m on St Peter every-5th, 23 m rising 13 m on the drone (the walls under them stand level at 13.1-13.4 m). Now each side's top is level at its walls' own height - the 20th percentile of their tops along it (the highest in each half metre within 0.6 m of its line), so a pinnacle, a gable's rise or a tower standing along part of it does not lift it - unless the walls under it slope (a straight line through their tops within 0.3 m RMS along 60 % of the side, rising 0.5 m or more); where two sides' tops differ the frame steps at their corner, upright. A side with too few tops of its own (a short facet of an apse) takes the tops within 1 m of it and of its ends, else the lower of its nearest neighbours' (the roof's edge had left St Peter every-5th's apse facets floating 4-7 m over their walls). Frame top pieces over 8 m sloping over 0.5 m: clean 2 -> 0, drone 4 -> 0, every-5th 5 -> 0, DUN 2 -> 0, the Kuching city tile 0 (none kept for walls that slope). BUILDINGS_3D within 0.3 m / within 1 m / median, fac072b6 -> now: clean 50.9 / 79.9 % / 0.29 m -> 56.1 / 80.7 % / 0.24 m, drone 48.5 / 81.9 / 0.31 -> 53.4 / 83.1 / 0.27, every-5th 50.5 / 83.2 / 0.29 -> 61.9 / 91.3 / 0.21, DUN 20.3 / 45.4 / 1.12 -> 20.8 / 45.8 / 1.10. Against ab303414 on the same inputs only BUILDINGS_3D differs (St Peter x3, DUN, the five stand-in synthetic scenes); buildings, windows and doors, the 2D drawings (all figures) and the city tile's counts unchanged; routes 767 / 768, with the key 11 / 11. Against the 71d9d615 final set, the length of 3D line over 3 m from the scan: clean 204 -> 25 m, drone 204 -> 23 m, every-5th 304 -> 0 m, DUN 2,453 -> 844 m (against 50f6340a); on St Peter and DUN no layer has more line far from the scan than it had; on the city tile (against 50f6340a) only its side views have a little more, 7,666 -> 7,671 m (fac072b6 / ab303414's side views).

**26 Nov 2026 (3) - PostTerra's joining test (c), on trial (off).** The shared joining rule of 25 Nov left "wall stands in the gap" unsettled (PostTerra: any point within 0.3 m of the face in 0.2 m steps; Leica: its grid's light-wall cells, 0.125 m) and PostTerra proposed (c), to test in both apps after 27 Nov: keep the any-point test, but keep pieces side by side apart only if the gap also looks more like the wall round the pair (0.1 to 0.6 m over their heads and under their sills) than like the pair's insides, in depth OR brightness. Built behind "join_test_c" (false: as before; `BuildingOutlines::PiecesApart`): the any-point test on the wall grid's cells (points within 0.3 m of the face) in 0.2 m steps of the shared height, wall at 80 % of them; then the medians of depth and of light of the gap (per row its cell nearest the wall round: at 0.125 m cells a 0.22 m pier fills one cell in some rows and its neighbour's in others), of the wall round and of the insides (cells with no points there count as seen through, 2.5 m back); one over the other the any-point test alone (across the shared width). It takes the light-wall test's place wherever Leica joins pieces side by side: the shared joining guard over the found boxes (8c, one box per opening) and, in the openings finder (Openings, its argument joinTestC), the speckle fill (a strip one or two cells wide with points on the face and an opening's cells either side is left unfilled when (c) keeps its sides apart over the rows it runs, and a column so marked over half of a patch's rows is a cut), the column splits and the panes' joins. LCM_JOINC_DEBUG=1 logs each decision (JOINC lines), LCM_JOINC_STAGES picks which joins take it (1 the fill, 2 the column splits, 4 the panes, 8 the boxes side by side, 16 one over the other), docs/dev/opendrv.cpp takes OPENDRV_JOINC. Measured key off -> on on one build (shared scorer v2 unchanged, against Aniq's reference; clean against the drone's), by kind precision / recall: every-5th 0.732 / 0.732 -> 0.659 / 0.732 (82 -> 91 boxes drawn; W 35 -> 36, D 11 -> 10, A 14 of 16 both), drone 0.667 / 0.683 -> 0.611 / 0.671 (84 -> 90; W 38 -> 37), clean 0.675 / 0.659 -> 0.585 / 0.671 (80 -> 94; W 37 -> 38); reference openings drawn in two or more boxes 3 -> 5 (W01.14 and W11.5 now in pieces, the two windows "pier_guard" split too), 6 -> 7 (W03.5), 2 -> 3 (W01.19); boxes covering under half of their opening 9 -> 9, 13 -> 16, 7 -> 9. By its joins (drawn boxes every-5th / drone / clean, by kind found 60 / 56 / 54 off): the boxes side by side only 82 / 86 / 80 (by kind 60 / 56 / 54), with one over the other 87 / 87 / 84, the finder's joins only 88 / 87 / 87 (60 / 55 / 55), the finder and the boxes side by side 89 / 89 / 89, all 91 / 90 / 94 (60 / 55 / 55): no part of it finds more of the reference, each draws more boxes; with depth AND brightness instead of either (a trial build) 89 / 85 / 87 boxes, by kind 59 / 56 / 55, the ribbon 8. The ribbon scene (synth2 window_band.las, truth 9 windows: a window of 4 panes parted by 0.08 m mullions, a ribbon of 4 panes parted by 0.22 m piers - Anthony's "four windows" - and 4 on the north wall): 6 -> 9 windows, the ribbon 1 -> 4, the mullioned window one either way (the finder's joins carry it: the boxes' joins alone leave 6). Unchanged with the key on (the DXF byte for byte): the five stand-in synthetic scenes, deck_tower (14 W / 4 D), the gable and porch houses; the shophouse scan has no building either way. DUN and the Kuching city tile not run yet (under 6 GB of free memory on the PC). Routes 767 / 768, with the key 11 / 11. Kept off: no gain on St Peter, 6 to 14 more boxes a scan.

**26 Nov 2026 (4) - the open-face cue for arcade strips, on trial (off).** The shared rule of 25 Nov: an arcade strip counts as an overhang (left out of the footprint) only when its outer face is OPEN; a solid-fronted podium shop or lean-to stays in. "open_front"'s fill (70-80 % of the low band filled) did not part St Peter's drone arcade from a solid front, and the cue was to be chosen from two: a regular row of arch openings on the strip's outer face, or darkness in the arches where the scan has colours. Both built, behind "open_face" (false: every strip an overhang, as before; true or "either": open when any of the three readings below finds a row; "seen", "dark", "together": one alone) in WallPlanes (`OpenFaceRow`; the walls step's points carry their light now, `WallPoint::bright`). The strips along one side are judged together (an arcade's bays come as pieces parted by its buttresses: 10-20 of them on St Peter; gaps up to 1.5 m bridged): its front, next to the outside and within a metre of the strips' deepest from the main wall, seen square on along the line through it as far as the strips reach; the face's surface the median depth of its points 2.5 to 6 m up, its points within 0.6 m of it, 0.25 m columns from 0.5 to 2 m up - seen through (a fifth of the height or less filled; a pier half or more), dark (under 0.66 of the face's light, the 85th percentile of the columns' medians; a pier 0.8 or more), or read together (open when either, a pier when filled and not dark). An opening: a run of open columns 0.75 to 5 m wide (one column of another kind inside it bridged), a pier within 0.5 m either side, reaching the ground (at 0.1 to 0.5 m up 60 % of its columns seen through or dark - a shop window's stall riser is neither). Open: three or more in a row - of those 0.6 to 1.6 times their median width (a narrow gap beside a buttress is no arch), each the next a step on, or two or three (arches missed between), the step the lower quartile of their spacings within 30 % - filling a third of the row's length or more (a solid front's door and windows in a row do not). A strip judged solid stays in the footprint; the report says how much ("... m2 standing out in front of its walls kept in: its front is solid, no open arcade"), LCM_OUTLINE_DEBUG prints each side's openings (OPENFACE lines), docs/dev/walldrv.cpp takes WALLDRV_OPENFACE and the light (WALLDRV_BRIGHT; LCM_WALLS_DUMP_BRIGHT writes it). Groups under 10 m2 or with a front under 4 m (no room for three openings: ragged bits at St Peter's apse and transepts) are left out as before. Measured key off -> on on one build. St Peter: all six arcade sides (north and south on each scan) judged open - drone by the readings together (8 openings in a row on each side; seen through alone 2 in a row, the photogrammetry surface spans the arches; dark alone 5 in a row north, 2 south), clean (together 8 and 5; seen through alone open north only, dark alone south only), every-5th (seen through 8 in a row on both; no colours): the DXF byte for byte as before on all three - footprint_parts v1 (drone reference for drone and clean) drone 1,984.6 m2 (church without the porch 1,864.3; nave + west front 1,053.1), clean 1,974.3 (1,871.9), every-5th 2,039.5 (1,915.3), the arcade strips out 286 / 295 / 306 m2, openings unchanged. One reading alone would have kept arcade sides in: seen through - drone 2,288.2 m2 (268 m2 kept in, openings by kind 0.667 / 0.683 -> 0.345 / 0.244), clean 2,127.1; dark - drone 2,137.7, clean 2,136.5, every-5th 2,354.9 (no colours: nothing dark). Synthetic scenes (tools af\synth_openface.py --gable: a 24 x 12 m block, gable roof, and in front of its south wall a strip 3.5 m deep - a lean-to with a solid front (a door and two windows), a podium shop (three glazed shop windows 3.6 m wide over a 0.4 m stall riser between 1.2 m piers, a door), an open arcade (7 arches 2.4 m, piers 0.8 m), the same arcade with its arches spanned by a dark surface as a photogrammetry mesh spans them), the ground ring off -> on against the truth: lean-to 288.0 -> 372.0 m2 (372), shop 288.1 -> 369.9 (372), arcade 288.0 -> 288.0 (288), spanned 288.0 -> 288.0 (288). With a flat main roof the strips are buildings of their own (their roofs over 2.5 m under it) and the cue is not reached; docs/dev/walldrv.cpp with the strip in the building gives the same verdicts (seen through alone misses the spanned arcade, dark alone the open one). Not parted: a shopfront glazed down to the ground reads as dark openings reaching it. Unchanged with the key on (the DXF byte for byte): the five stand-in synthetic scenes, window_band, deck_tower, the gable and porch houses (the shophouse scan has no building either way). DUN and the Kuching city tile not run yet (under 6 GB of free memory). Routes 767 / 768, with the key 11 / 11. Kept off for the shared decision; on St Peter it changes nothing, on the synthetic solid fronts it keeps the strip in.

**26 Nov 2026 (5) - the tinted-car case for the tree removal; a shell guard on trial (off).** PostTerra's four synthetic scenes of 25 Nov (C:\cc-git\lcm-eval\trees_tint\scenes: a house, an annex, a block, four trees, a hedge and a parked car - a grey box 4.5 x 1.8 x 1.5 m - in true colours and tinted (-4, +6, -8: a grey reads excess green 0.05-0.08), each with and without a clipped hedge of car size beside the car), scored with their script's "score" command unchanged (each part's share of points taken as trees; checks: trees 85 % or more, roofs and walls 2 % or less, ground 1 %, the car 10 %, the hedges 50 % or more). Leica's own tree removal (filter_trees, remove) as built: trees 99.33 %, hedge 99.99 %, clipped hedge 76.23 %, ground 0.00 %, roofs 0.00-0.09 %, walls 0.06-0.86 % - and the car 15.13 % (true), 90.42 % (tinted), 28.25 % (true + clipped hedge), 90.42 % (tinted + clipped hedge): the car check failed on all four (PostTerra's figures of 25 Nov for the shared method, Leica's note 10 as they built it: the same trees / hedges, the car 3.23 / 21.38 / 4.02 / 23.54 %). The car's panels are smooth but their 3 x 3 x 3 cube blocks hold its edges, so its cubes read scattered like a crown, and a little green they became a shrub and green points leaves. "shell_guard" (false: as before; `PointClasses::Params::shellGuard`, read by every job that classifies - the tree removal, classify; the building outlines' own tree test does not take it): a cube whose own points lie within about 2.5 cm of a plane (10 or more) is smooth; a cube under 3 m whose 3 x 3 x 3 block holds half of its points or more in smooth cubes is a shell - left out of the scattered cubes (no crown, no shrub), and outside buildings its points are no plants whatever their colour. Key on: the car 1.01 / 7.35 / 0.85 / 6.93 %, every check passed on all four; trees, hedge and clipped hedge unchanged (99.33 / 99.99 / 76.23 %), roofs and walls 0.00 %. On St Peter's scans (the tree removal off -> on): drone 62,204 -> 46,365 points taken as trees and bushes, clean 25,609 -> 10,615, every-5th 413,656 -> 411,402; the points kept only with the guard (15,889 / 15,165 / 2,254) are grey, not green (excess green median 0.03, leaves 0.1 and more; every-5th dark grey), mostly 0 to 2.4 m over the ground - a group of low grey objects north-east of the chancel, the foot of the walls and the west porch - (what they are not checked by eye yet); taken with it but not without: 50 / 171 / 0. Unchanged with the key on (it is not read there; the DXF byte for byte): the 3D outline on St Peter's three scans, the five stand-in synthetic scenes, window_band, deck_tower, the gable and porch houses. DUN and the Kuching city tile not run yet (under 6 GB of free memory). Routes 767 / 768, with the key 11 / 11. Kept off for the shared decision.

**27 Nov 2026 - wall tops from the wall's own face, on trial (off).** Two wrong heights on St Peter (height_judge v1, 26 Nov): every-5th "North side 3" (3.06 m, the low wall north of the chancel) drawn 13.09 m - its face stands 0.75 m behind the footprint's edge, outside the wall finder's 0.25 m and the side tops' 0.6 m, so the side had no wall tops of its own and took the outline's eaves height; and "South side 1" (2.2 m, the NORTH-west tower's south face - not the south-west tower, as it was called on 26 Nov) drawn 23.22 / 18.67 / 18.41 m (every-5th / drone / clean) - the tower's face 0.4-0.5 m behind its edge, the edge's points topping out at the tower's lower stage, so "side_tops_clean"'s tower test (54815e2d: a tower's top only where the side's own tops reach within 2 m of it) refused the tower. Aniq, 27 Nov: that face is drawn to the tower's top, as the tower's other faces. "wall_face_near" (false: as before; WallPlanes::Params::faceNear, through WallsFirst::Find; the 2D drawings job passes it on to the 3D outline): for each wall, the depth within 1.5 m of its edge whose 0.2 m layer fills the most 0.25 m cells (2 m or more up, no higher than the edge's own points reach). (A) the empty-edge rule: that face 0.2 to 1.0 m behind the edge and the edge's own layer a quarter of its cells or fewer - the wall's tops (Wall::faces, so the side tops and the 3D frame) from the points 0.25 m round it. (B) the tower rule: a layer 0.2 to 0.5 m behind filling 20 cells or more over the edge's own top and rising 2 m or more over it - the tops from 0.3 m round a line fitted through those points (it may run askew to the edge: clean, 0.67 m behind one end, 0.35 m the other), and the 2D drawings give that side its tower's top (towerOnSide; OutlineRecord::towerFaces). A moved face's tops are put on the ground under that face. Faces in front of the edge (buttresses, pinnacles, canopies) and over 1 m behind are never taken - the first tries took every-5th East side 1 to a face 1.35 m in front (+0.75 m) and clean East side 1 to one 1.30 m behind (-2.5 m). LCM_OUTLINE_DEBUG prints each wall's search (WALLFACE? lines), the walls moved and by which rule (WALLFACE) and a moved face's top every 0.25 m (WALLFACE bins). Measured key off -> on on one build, height_judge v1: every-5th North side 3 13.09 -> 9.55 m (0.01 m off its face, was 3.56), South side 1 23.22 -> 26.14 m (no longer flagged); drone South side 1 18.67 -> 26.07 m (0.55 m off its face, was 7.06), North side 2 9.43 -> 9.75 m (0.04, was 0.41); clean South side 1 18.41 -> 26.03 m (2.51 m over the face the judge finds: the tower's lower stage, 23.2 m; its belfry stage stands up to a metre further back). Every other side within 0.05 m (20 of 22, 22 of 24, 21 of 22); judged sides within 0.3 m 11 / 10 / 13 either way; the 2D plans unchanged. The 3D outline (building_outlines, all sides, windows): only BUILDINGS_3D and BUILDINGS_SIDES differ on St Peter, line_fit within 0.3 m / median, off -> on: every-5th 3D 62 % / 0.21 m -> 61 % / 0.22 m, sides 64 % / 0.21 m -> 63 % / 0.21 m; drone 53 / 0.27 -> 53 / 0.28, 54 / 0.26 -> 54 / 0.26; clean 56 / 0.24 -> 56 / 0.25, 57 / 0.24 -> 57 / 0.24; the five stand-in synthetic scenes byte for byte. Key off: the 2D drawings byte for byte as before on St Peter's three scans. Routes 767 / 768, with the key 11 / 11. DUN and the Kuching city tile not run (under 6 GB of free memory). Kept off until Aniq has seen the before/after pictures (lcm-eval after_friday pics heights wall_face_near_v8_proof.png).

**27 Nov 2026 (2) - "wall_face_near" on.** Aniq, 27 Nov ("do everything", after the before/after pictures of c265a9ae): the wall tops from the wall's own face are on by default (false: as before). Checked on the build: with no key given, the 2D drawings of St Peter's three scans are byte for byte those of c265a9ae with the key on. Not checked yet: DUN and the Kuching city tile (under 6 GB of free memory).

**27 Nov 2026 (3) - the AI keys: the developer's own, never the user edition's.** Aniq: "the API can be use ONLY ON DEVELOPER SIDE" - "never use my key" - "make it env just for developer (me) only". Both editions keep one settings store on a PC (CCCorp / Leica Cloud Mapper), so a user edition installed beside the developer edition read the developer's key. Now (1) the user edition keeps its keys apart: AiProvider::KeySetting gives "user/apiKey", "user/openaiKey", "user/claudeKey" there (LCM_USER_KEYS=1, LcmAiSources.cmake) - it never sees the developer's; a user edition that had a key saved before asks for it once again. (2) The developer edition takes a key from its own Windows environment when one is set - LCM_GEMINI_API_KEY, LCM_OPENAI_API_KEY, LCM_CLAUDE_API_KEY (AiProvider::EnvKey / EffectiveKey) - over the one in Settings; it is never written to Settings, a file or a setup (the dialog keeps the saved key apart, m_savedApiKey / m_savedGeminiKey; its key field says "the key from the environment (...) is used"), and the user edition has no code that reads it. Checked with a FAKE key on the developer test program (requests written to files, never sent): with LCM_GEMINI_API_KEY set a request is made, without it "I need an AI key"; the fake key found in neither settings store (CCCorp, LCM harness). The user edition's plugin holds the "user/" key names, the developer's does not.

**30 Nov 2026 - the 3D outline cleaner: no white dots at first, no roof line to the floor.** Aniq: "some of the outline are white colour no green colour", "make it more cleaner outline", "some of the roof outline went to the floor" (the MERGE scan, St_Peter_Church_MERGE.bin, its AIRBORNE cloud, 1.03 M points). (1) The RECONSTRUCTED and NEEDS_REVIEW dots (RGB 240,240,240, size 4, every 0.15 m) read as thick white lines over the green and yellow ones: hidden in the view at first, ticked in the tree or "show_unseen_dots": true they show; the DXF keeps those lines dashed (ff3ecbca). (2) "roof_lines_height" (on; ccRoofCheck: Check(..., heightOffMax)): the second look counted a place on a roof line as off its crease (NEEDS_REVIEW) when a crease lay 0.4-1.4 m beside it in plan whatever its height - a hip of the MERGE scan ran from the south transept's ridge (18.4 m over the ground) down to 3.1 m, its real hip up to 15 m over it, and was kept (dashed, white). Now a crease more than 4 m over or under the line is not the line's: that place is unsupported, and a line unsupported along half of what the scan saw is left out as NOT IN THE SCAN. 2 m was tried first: it also left out real cross-gable valleys over the nave (3.7 m from eaves to tip). With 4 m: the MERGE scan loses that hip only (one line of 88); St Peter every-5th / drone / clean: the 3D outline DXF byte for byte as before; the five stand-in synthetic scenes byte for byte.


**30 Nov 2026 - the 3D outline's NEEDS_REVIEW roof lines hidden in the view.** Aniq, on his St Peter outline: "some of the line too messy make it more BEAUTIFUL". The roof lines drawn 0.4-1.4 m off their crease (NEEDS_REVIEW) made the zig-zags along the nave: on the AIRBORNE cloud of St_Peter_Church_MERGE.bin 45 of the roof lines. They now go into a group of their own, "Building N roof lines NEEDS REVIEW (n lines, ... - tick to show)", unticked; "show_review_lines": true shows them. Lines shown 224 -> 179 on that scan. The DXF and the roof plan are written from the record, not the view: the DXF is byte-identical (ebba4816...).


**30 Nov 2026 (2) - roof lines moved onto their crease ("roof_lines_refit", on).** Aniq: "still the roof truss arent lining well make it better", on St_Peter_Church_MERGE.bin. A NEEDS_REVIEW roof line (its crease or step found 0.4-1.4 m beside it) is now moved onto it: along each segment the crease's place across the line and its height are fitted as straight lines (RoofCheck::Refit; the places that found a neighbouring crease dropped one at a time, the crease may run askew), the line moved onto them - again from there, twice at most - its ends joined to a supported neighbour's end or to the other moved lines' (within 1 m), then checked: kept only if SUPPORTED and no point moved over 1 m up or down (a crease that far over or under is a neighbouring roof part: gablet hips were taken 3.7-4.3 m down onto the aisle roofs). Moved lines are drawn solid and shown. St Peter MERGE (AIRBORNE): 12 of 45 lines moved (101 m), roof lines shown 27 -> 39; clean scan 12 of 40, drone 8 of 37. Every other layer, the windows and the doors identical (clean, drone); the roof plan follows the moved lines.


**30 Nov 2026 (3) - the roof truss from the roof's faces, on trial ("roof_from_faces", off).** Aniq: "how can i improve the line of outline 3D ? any plugin" - option 2, the plane-based way (as CloudCompare's RANSAC shape detection, PolyFit and City3D do it), written in Leica (ccRoofFaces): the roof on a 0.25 m height grid, a plane fitted at each cell to its 5 x 5 neighbourhood, the flat cells (RMS under 8 cm) grown into faces (8 degrees, 15 cm; 1.5 m2 or more), each face's plane fitted and grown into the cells between faces; where two faces meet (a 2 m border, slopes 12 degrees apart) the line is their planes' intersection cut to their border; ends within 1 m joined at one corner on the meeting planes; ridge, hip or valley from which plane the roof lies on beside it. The crease way's steps are kept. Roof lines shown, within 0.3 m of the scan - St Peter MERGE (AIRBORNE): 39 at 93 % -> 62 at 99 %; clean 39 at 93 % -> 69 at 97 %; drone 41 at 88 % -> 75 at 94 %. Off by default: the DXF is byte-identical to eb99ed56 (clean, drone).


**30 Nov 2026 (4) - the 3D outline's view: each wall edge drawn once ("clean_view", on).** Aniq: "too messy of line there can you fix it". The side views (yellow) and the bottom ring (cyan) lay on the green 3D frame - on St Peter's MERGE scan the bottom ring 100 % and the frame 89 % within 15 cm of another line, half the side views on another side view - so each wall edge showed as two to four lines. They now go into "Building N side views and bottom (n lines - tick to show)" under each building, unticked. Lines shown 214 -> 163. The DXF, SHP and 2D drawings come from the records: byte-identical (eed585f5).

**30 Nov 2026 (5) - a 3D model laid over a scan ("overlay", new).** Aniq: "can you make my AI can do overlap the size of GLB or any file". His St Peter GLB (Leica City Builder) came in 1 m wide at 0,0; the scan is 75 m long at its map coordinates. New job overlay (ccOverlay.cpp, plain C++): the scan's building found (2 m or more over a ground opened over 20 m, the biggest patch), the model's footprint sized by area and turned by the long sides (4 ways, +/- 8 deg, 0.8-1.2x, +/- 6 m on a 1 m grid, then 0.5 m / 0.5 deg), its base on the ground, then a 3D fit (nearest points 2 m -> 0.5 m, closest 70 %, size + turn round Z + move, 30 rounds). The model takes the scan's global shift, so a GLB saved after it is at map coordinates. Local words (no AI call): overlap / overlay / superimpose / lay over / fit onto / align ... to / same size / tindih; "keep its size" -> resize false; not for tiles' overlap, sections or questions. St Peter: 81x bigger, turned 178 deg, footprints overlap 77 %, typical gap 0.18 m, 2.7 s. Pictures: lcm-eval/overlay_2026-11-30/overlay_st_peter.png.

**30 Nov 2026 (6) - the 3D outline with windows crashed on a cloud with no colours and no intensity.** Aniq: "why my cloud mapper crashed when i did outline with this glb" (GLB AND 3D OUTLINE.bin: the GLB's mesh, 500,263 corners, no colours). BuildingOutlines::Openings read the brightness grid in 6 places without checking it was there (first: rowIsWall, the head of an open doorway) - an empty grid, an access violation (Windows log: QANIQAI_PLUGIN.dll +0x39ae29; stack from the 28 Nov RelWithDebInfo build, lcm-eval/crash_2026-11-30/catch_crash.py). Now a missing brightness or depth grid is read as unknown (NaN) everywhere. His file: 5 buildings, 48 windows and 6 doors in 3.6 s. St Peter MERGE outline DXF byte-identical (eed585f5).

**30 Nov 2026 (7) - no floors on a 3D model.** Aniq, on the 3D outline of his St Peter GLB: "there a outline on it like it do 3 floor for that building". The model's thick roofs and ledges (a top and an underside each) passed for floor slabs: 7 storeys, 11 level outlines. On a mesh's vertices floors are no longer looked for (unless "floors": true); storeys are estimated from the height. GLB AND 3D OUTLINE.bin: 11 level outlines -> 0 (crash_2026-11-30/floors_before_after.png).

**30 Nov 2026 (8) - a GLB saved with the outline keeps the outline.** Aniq: "why I save the GLB with outline inside and when I open it again there is no outline anymore". opSave sent a GLB save through resolvedSelection, which keeps only clouds and meshes: the outline's lines never reached the GLB writer (which writes lines, and the reader reads them back). A GLB save now takes the selection as it is (groups whole; a model's "vertices" -> the model). His GLB + its 3D outline: 0 -> 163 lines saved (every line shown), 163 back on opening, same coordinates.

**30 Nov 2026 (9) - the overlay stretches the model each way ("stretch", on).** Aniq: "the overlap fit i want you to continue the work". One size for all left his St Peter GLB (Leica City Builder, not built to the church's proportions) short at both ends, its tower ~5 m off. Now, after the one-size fit: the footprint with length and width on their own (0.8-1.25x, +/- 2 deg, 1.5 m round), then a 3D fit with the three sizes free (0.75-1.33x the one size), kept only when it scores better (footprint overlap + model within 0.5 m + scan covered). St Peter: 90x long, 75x across, 78x high (was 81x); footprints 77 -> 82 %, model within 0.5 m 32 -> 37 %, scan covered 39 -> 43 %. "keep its shape" -> stretch false. Picture: overlay_2026-11-30/overlay_before_after.png.
**30 Nov 2026 (10) - every model format laid over a scan, and compared with it.** Aniq: "i want every model format can be overlap like want to compare". (a) Overlay::Fit tries the model as it is and stood up from Y up (x, y, z -> x, -z, y: glTF, FBX, COLLADA, Blender's OBJ come lying on their side) and keeps the better fit ("upright", on). (b) A model's display transformation (MeshIO keeps a file's node placement that way) is put into its points first. (c) The comparison ("compare", on): the building's scan points (on the building's patch, 0.5 m or more over the ground) coloured by their distance to the model laid on it - green within 0.3 m, yellow to 1 m, red over 1 m - a new cloud "Model vs scan - differences" with the field "Distance to the model (m)"; the report gives the shares. St Peter GLB: 410,508 points, 27 % / 34 % / 39 %. (d) Local words "compare the model / glb / fbx ... with the scan" run it. (e) MeshIO (Assimp, plugins/core/IO/MeshIO, local branch leica) switched on in build/ (developer edition only - not build_user): COLLADA, IFC2x3 / STEP, and new FBX, 3DS and 3MF readers; its glTF reader left out (Leica reads GLB / glTF itself with the map offset). One DLL, MeshIO.dll (Assimp linked in). Tested on the St Peter church written as DAE, FBX (ASCII 7.4, Y up, cm units), 3DS (5 objects), 3MF, plus OBJ / PLY / STL / OFF / DXF / SLPK / GLB / a Y-up OBJ: all laid over the scan, footprints 82-86 %. A cut-short FBX fails cleanly ("load failed"). IFC4 is not read (Assimp: "Unrecognized file schema: IFC4") - IFC2x3 is.

**30 Nov 2026 (11) - no floors on a model selected whole either.** Aniq, after (7): "it still has this floor tho". He had selected the GLB model itself: the outline job traces points spread over it ("<model> - points for outlines"), not the mesh's own corners, so (7) did not see a model. Those points now carry LCM.model_points (and the name is recognised in older projects). GLB AND 3D OUTLINE.bin, building_part_2 selected: 20 level outlines -> 0 (crash_2026-11-30/floors2_before_after.png).

**1 Dec 2026 (1) - an open arcade's arches on a layer of their own.** Aniq: "give arches their own layer". The arches the 3D outline finds on an open arcade's face (the shared rule of 23 Nov 2026) were written on the doors' layer, so in AutoCAD and on the plans they read as doors (St Peter clean: 23 "doors", 14 of them the north and south arcades). Now: the 3D outline DXF puts them on <main>_ARCHES (BUILDINGS_ARCHES, ACI 200 violet), the 3D view draws them violet (doors stay orange), and the 2D drawings' elevations put them on ELEVATION_ARCHES (ACI 200); the DXF pictures draw ACI 200 violet. Their AR_NAMES text is unchanged ("arch"). St Peter clean (lcm-eval/stpeter_tmp/runs/arch_cl against app_demo, 09700b51): BUILDINGS_DOORS 23 -> 9, BUILDINGS_ARCHES 0 -> 14, the doors before = the doors + arches now; every other layer byte for byte the same. Elevations: ELEVATION_DOORS 3, ELEVATION_ARCHES 14 (north side 1: 6 arches violet, 1 door orange).

**2 Dec 2026 (1) - gables drawn as gables, in the side views and the 3D frame.** Aniq: "improve outline" ("i want everything", tested on St Peter MERGE.bin). (a) The side views' pinnacle redraw (RedrawBumps, 26 Nov) read a gable's peak as a pinnacle: the wall top 2 m either side of a symmetric peak is at one height, on its two slopes. St Peter MERGE's transept ends, gables rising from 28.5 to 37.1 m over 9 m, were drawn as a 2 m spike on a level top. A bump is now redrawn only where the wall top is level on each side of it by itself, 1 to 3 m out, within 0.25 m ("bump_gable_guard", on; false as before). (b) The 3D frame drew every side's top level, at its walls' 20th percentile. Under the transept gables that was 30.2 m, 6-7 m under the peak and 1.5 m over the eaves, and the gables appeared only in the side views, which "clean_view" hides. A level side 6 m long or more now follows its side view's top when that top is a gable: it rises 2 m or more over the level and stands 1 m over it along 40 % of the side, with under half its rises upright (a tower's sides are upright; the towers are drawn on their own) ("frame_gables", on; false as before). St Peter MERGE: 3 gables in the frame (both transept ends and the west front). The frame's top within 1 m of the scan's top (98th percentile of the points within 0.4 m) went from 64 to 76 %, and more than 1 m under it from 27 to 13 %. The test scene "turned" (two gable houses) went from 97.5 to 99.0 % of its lines within 0.3 m of the points. outline_check: arcade, podium, setback and shapes are unchanged. Tools: C:\cc-git\lcm-eval\outline_2026-12-02 (top_judge.py, view3d.py).

**2 Dec 2026 (1) - the Review tab.** Aniq asked for CAD-style tools to improve the outline; the first, from the list: the roof lines the 3D outline's second look is unsure of (NEEDS_REVIEW, 0.4-1.4 m off their crease, hidden in a group of their own) one at a time. A new tab beside the assistant and the Measure tab (toolbar button: a red tick; ccLineReview.h/.cpp): the lines found in the tree again (a polyline whose extended data say AR.status = NEEDS_REVIEW); clicking one shows it (ticked, selected, zoomed to); Keep joins it to the roof lines (AR.status KEPT_BY_USER); Drop takes it out; Keep all / Drop all. What is decided is decided in the outline kept for saving too (s_keptOutlines: reviewKeptLine finds the line by its corners within 2 cm, in both the records and the truss copies), so "save as dxf" afterwards writes it - a kept line is no longer dashed, a dropped one is gone. Test: --test-review {"show":n,"keep":[..],"drop":[..],"keep_all":true,"save_dxf":true,"png":..}. St Peter clean: 17 lines to review; 2 kept and 3 dropped, DXF saved again: roof line pieces 100 -> 90 and the NEEDS_REVIEW marks 24 -> 17, every other layer identical (lcm-eval/review_2026-12-02/review_before_after.png). outline_check against the gables build: the same figures as before the tab (the tab changes no job). Not done yet: moving a line onto its crease by hand, dragging corners, drawing a line, undo.

**2 Dec 2026 (2) - the CAD engine (ccCadEngine.h/.cpp).** Aniq: "add CAD engine inside my cloud mapper". A drawing of the outline's 3D lines (every roof line, step, side, tower, window, door, arch, column and the frame is an entity with its layer, building, review mark and the marks of which pieces the scan shows) with the commands of a CAD program, each one step of undo / redo (a change list per command; an erased line comes back to its place): add, erase, move, rotate, move / insert / delete a corner, split, join, offset (parallel, mitred at the corners), trim / extend to another line, set the height; and snapping (end, middle, crossing, perpendicular from a point, nearest, the scan's own point through a probe the caller gives) with ortho and parallel locks. No screen code. cadImport / cadExport in ccAniqAIDlg.cpp bring the outline kept for saving in and out (a line edited loses its seen-marks: solid in the DXF). Checks: --test-cad runs the engine's own 37 checks (every command, undo, redo, a run undone and redone, every snap) and the commands on the outline just made: St Peter clean, 216 lines in and out again unchanged; 3 dropped, 2 moved, 2 steps offset, 2 split, 1 raised, saved as DXF: roof lines 61 -> 62, steps 39 -> 41, every other layer identical; the same with the last 3 undone: steps back to 39 (lcm-eval/cad_2026-12-02/cad_before_after.png). Also: the Review tab's Drop took the line out of the sets but left its seen-marks, so the lines after it slipped by one - fixed. Not yet: the tools in the 3D view (pick, drag a corner, draw with snaps) and the Edit tab.

**2 Dec 2026 (3) - the Edit tab: the CAD engine's tools in the 3D view (ccCadEdit.h/.cpp).** Aniq: "go ahead build it". A new tab beside the assistant (toolbar button: a polyline with square corners). Load the outline: the kept outline's 3D lines become a drawing, shown as a group "CAD edit" in the tree (the building's own lines hidden while it stands in for them - their contents, not the building: hidden, the outline would count as deleted when saved). Tools by clicking in the 3D view (the picking hub, as Measure): Select, Draw (corners snap to line ends, middles, crossings, perpendiculars and the scan's own point; "Right angles" holds each corner square; the layer to draw on), Move (pick, base point, target), Corner (click a corner, then where it goes), Split, Join (ends within 1 m), Offset (click the line, then the side and how far), Trim / extend (the end nearer the click to the line it is to reach), Erase; Undo, Redo; Apply puts the drawing back into the outline kept for saving (cadExport), so "save as dxf" writes it. Picking a line takes the line nearest the click (0.9 m), not an end or middle near it. Test: --test-edit with clicks on the lines (click_on, click_end, pick, tool, finish, undo, redo, apply, save_dxf). St Peter clean, clicks only: erase 1 roof line, draw 1, move a corner, split 1 step, offset 1 line, move 1: 216 -> 218 lines; the saved DXF: roof lines 61 -> 62, steps 39 -> 40, every other layer identical (lcm-eval/cad_2026-12-02/edit_tools_before_after.png). Not yet: picking by dragging, a live snap marker under the cursor, dimensions, layers panel.
