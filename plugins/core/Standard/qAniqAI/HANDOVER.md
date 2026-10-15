# Handover — where the work stands (14 Oct 2026, after update 85)

The plugin has been developed in Claude chat sessions as numbered updates (an `install_updateNN.cmd` + a
`qAniqAI_updateNN.zip` in Downloads, run from a Command Prompt; the script checks the file sizes, copies the
sources here, rebuilds and installs). With Claude Code working in this folder directly, that packaging is no longer
needed: edit, build (see CLAUDE.md), run. `docs/HISTORY.md` has every update's notes.
**Careful:** an `install_updateNN.cmd` made in a chat copies its whole zip over the plugin folder - sources, CMakeLists
and docs - so one made from older sources undoes later Claude Code work (update 84 was installed from a chat while update
85 was being made here; 85 was built on top of it).

## What the last updates did

- **78** Long section + cross sections along a selected polyline (DXF, PDF at true scales, CSV). New Leica-red AI icon.
- **79** DSM to DTM like PCI Geomatica's DSM2DTM (object size, gradient, terrain type, bump/pit, median, clamp) for DSM
  rasters; GeoTIFF reader/writer without GDAL (`ccRasterIO`); touch-ups inside a polygon ("remove this building from
  the dtm", "flatten the pond"). For lidar / photogrammetry point clouds CSF stays the default (measured better).
- **80/81** "Ground and vegetation" like the user's PostTerra CloudMapper tutorial video: ground/off-ground (file's
  class 2, else CSF), DTM_1m + DTM_5m, CSF again on the off-ground points, the trees coloured green > yellow > red by
  height on the 1 m DTM grid ("ground points.raster(1)"), perspective view on white > black. View switches:
  "show the dtm coloured by height", "show the dtm in black", "show the trees on the dtm", "show the blue low points".
- **82** The main prompt is now **"separate ground and trees"** (the user found "do it like the tutorial" unclear).
  DSM to DTM: in photogrammetry scans, "ground" more than 2 m under the open ground nearby and under a roof is taken
  out (ghost surfaces matched through glass roofs - the user's kch_cbd_2.las had a fake 5 m hole). `removeCoveredHollows`.
- **83** **Columns / poles in front of buildings** in the building outlines - see below.
- **84** **Split a building into levels** ("split the building into levels [and save as las]") - see below.
- **85** (this one, made in Claude Code) **Building outlines find the floors**; the "street or air" test fixed for
  terrestrial scans (office, TSS); a ground model for classified ground scans; the slab-top floor fix; a **test harness**
  (`docs/dev/harness`, see CLAUDE.md "Testing") - see below.

## Update 85: floors in the building outlines (done, first version)

The user: "i want you improve my AI and i want my outline can detect floors too" (after update 84's split).

- `opBuildingOutlines` step **8e**: per building (buildings mode), the floors from its points when scanned from the
  ground (`findLevelFloors`, the split-levels finder), storeys above the last floor seen added as estimated; each level's
  outline = the building outline fitted to that level's walls (`SnapToWalls`), drawn at its floor (DXF
  `BUILDINGS_LEVEL_n`), level clouds "Building N - level k (floor at Z)" coloured by level (scan hidden under them); from
  the air storeys estimated from the height. Storeys / floor levels / gross floor area in SHP, GeoJSON, CSV; report lines
  "Floors:" and "Storeys:". Keys `floors`, `storey`, `min_storey`, `level_clouds`.
- Gate (step 4): also "from the ground" when unseen building insides add up (`BuildingOutlines::UnseenInsides`) or the
  scan is dense (≥ 5,000 pts/m²) with ≥ 5 % holes. Report line "Scanned from:".
- Classified ground scans now get a ground model from class 2 so the outlines are fitted to the facades (6e).
- Office (Office_TSS.bin): long block 518 → 1,138 m², east block 191 → 460 m²; floors 0.17 / 3.67 / 6.92 and 0.02 / 3.67 /
  6.87 (the user's picture: -0.35 / 3.70 / 7.05). 17 other scans: same buildings, storeys line added.

### Still to do on floors
1. Street (mobile) scans: a ledge or an awning can pass for a floor (Sample-Layout: one block has a level at 1.90 m).
   A check against the facade's window rows (`Openings` finds them) would help.
2. The ground floor's "floor" is the lowest large surface within the outline + 1 m (the walkway or the road outside on a
   street scan): fine for the levels, but the reported height can be the pavement's.
3. Split-level buildings / mezzanines (as for update 84).

## Update 84: split into levels (done, first version)

The user sent a side view of "building 2" of their office scan cut into coloured levels ("building 2 - level 1 (floor
at -0.35)", "level 2 (floor at 3.70)", "level 3 (floor at 7.05)", files in an "office_split" folder) and asked for that.

- `opSplitLevels` (end of `ccAniqAIDlg.cpp`; helpers just above it in an anonymous namespace: `findLevelFloors`,
  `findBuildingsByStoreys`, `upperFootprint`, `ringMask`, `levelOutline`, `writeLevelsSideView`, `levelColour`).
- Floors = large horizontal surfaces (`LevelFinder`, >= 10 m2) with a storey on them (points 0.3-1.8 m above); the
  roof = a surface with little above it; a top "level" with < 2.2 m headroom is a roof deck. No floors seen (scan of
  the outside only) -> storeys of 3.3 m assumed ("estimated"; `storey` changes it).
- Several buildings: along the building outlines if made on the cloud, else `findBuildingsByStoreys` (cells where
  something stands >= 1 m tall in the upper storeys - this drops overhead wires - grouped, >= 100 m2 with courtyards);
  the rest goes to a hidden "<cloud> - around the buildings".
- Each level: a cloud from its floor to the next (temp colour blue/orange/green/red...), its outline at the floor
  (DXF layer LEVEL_k; ground floor kept within 1 m of the level-2 outline); `save_as` -> "<cloud>_split" folder with a
  file per level and "<building> - levels side view.png".
- Office scan: building 1 floors 0.17 / 3.67 / 6.92, building 2 -0.13 / 3.67 / 6.42 (the user's picture: -0.35 / 3.70
  / 7.05 - the points show the level-3 floor surface at 6.35-6.45).

### Still to do on levels
1. Split-level buildings / mezzanines (a floor over part of the plan only) - `LevelFinder` keeps any surface >= 10 m2
   but the levels are cut at one height for the whole building. Per-zone floors would need the plan divided first.
2. Sloping sites: the ground-floor "floor" is the lowest large surface (often the road outside). Fine for the office,
   check on a hillside scan.
3. "building outlines" on the office scan itself is still poor (the tree test takes 3.5 M points; the "seen from above"
   gate; 2 buildings of 233 + 19 m2) - `findBuildingsByStoreys` finds the two buildings properly; its idea (standing
   >= 1 m in a height band drops wires) could help the outline tool's gate on TLS scans.

## Update 83: columns in front of the buildings (done, first version)

The user asked: "outline every corner, includes poles for the building, or if can't detect it's fine but try first",
then: "for pole only the in front of the building, like the main pole for the building, not the inside building".

- `BuildingOutlines::FindColumns` (end of `ccBuildingOutlines.cpp`, header block at the end of `ccBuildingOutlines.h`):
  points near a building (x, y, height above the ground) on a 5 cm grid with 10 height slices from 0.3 to 2.8 m;
  a cell "stands" when most slices have points (with the 3x3 neighbours), including near the ground and at the top;
  standing parts 0.2-1.2 m across, **in front**: centre at most 1.5 m inside the top outline or 0.6 m outside it, and
  not behind the ground-floor walls (bottom outline) when those stand back; **on its own** (little else standing
  0.35-0.9 m round it); straight (the slice centres within max(0.15, 0.35 x size)); something above it (points in
  the 3 m over the band). Shape: round (circle fit on an arc of 120 deg or more) -> 16-point circle "pole"; else a
  rectangle squared to the nearest wall of the outline (edges of 3 m or more); a thin strip (one face seen) is drawn
  square, its hidden side towards the building.
- `opBuildingOutlines` step **8d**: the cells within 2.5 m inside / 1 m outside each building's outline, a pass over
  the points (height from the DTM, `groundAt`, else the building's base), plants (green) left out; the results under
  each building as "Building N columns in front (k)" > "column 3 (0.55 x 0.50 m)" / "pole 2 (Ø 0.30 m)", orange, at
  ground level; `OutlineRecord::columns` (global rings) -> DXF layer `BUILDINGS_COLUMNS`, GeoJSON features
  `kind: "column"`, `<name>_columns.shp`, a `columns` count in the CSV. Report line "Columns: ...".
- **Default:** on for a scan from the street (`fromStreet`, the walls-only test), **off for scans from the air**
  (drone / airborne): there it found lamp posts, bollards and people on the paving round the buildings (kch_cbd_2:
  155 "columns", most not columns). Asking "building outlines with the columns / poles" turns it on;
  "without the columns" turns it off (`"columns": true/false`).
- Measured on Sample-Layout (street scan): the walkway columns of the north building (a regular row ~5.8 m apart) and
  the five-foot-way columns of the south shophouse row (11, ~6.1 m apart, at the party walls) are found; a few small
  posts along the facades too.

### Still to do on columns
1. **Drone / airborne scans:** make it reliable enough to turn on: e.g. keep only columns that line up in a row (2+ at
   a similar distance from the same outline edge, roughly even spacing), require a roof over the column (top of the
   cloud there near the eaves height), and drop things on open paving (more than ~1 m from any facade point).
   Check on kch_cbd_2.las and kch_cbd.1.las (both in Downloads).
2. Columns hidden behind parked cars/motorbikes are missed (south row of Sample-Layout: the low band is blocked).
   Possible: accept a column that stands from 1.2 m up when the cells below are blocked by something in front.
3. Sizes come out ~0.1 m large when 3 faces are seen (the 3x3 neighbour test); trimming by half a cell each side
   would help.

## "Outline every corner" (NOT done yet — the next job)

What drops small corners today (all in `BuildingOutlines::Extract`, `ccBuildingOutlines.cpp`, step "4. trace,
simplify, square"):
- `tol = max(1.5 x cell, 0.6 m)` Douglas-Peucker tolerance on the traced outline;
- `minJog = max(3 x cell, 2.0 m)`: "steps in a wall shorter than this are jogs, not corners" - every recess or
  projection under 2 m is squared away;
- with `rightAngles` (the default): `regularize(...)` redraws the building on a **1 m grid** turned to its main
  direction ("bumps go") and that becomes the outline; if it fails, `rectangleFallback` (a plain rectangle!).
- afterwards step 6e (street scans: `SnapToWalls` fits each edge to the facade) and 6f (scans from above: each side
  moved onto the roof edge points) move the edges but **do not add corners**.

Suggested approach:
1. Measure first. Sample-Layout.bin contains the boss's 16 reference outlines ("1-ok.segmented.contour",
   group "Layout Plan Frm Cloud"); the previous best overall IoU against them was 0.837. Also count corner recall:
   reference corners (turn >= 20 deg, both edges >= 0.4 m) with an outline vertex within 0.5 m (it was 11 of 24, but
   several misses are buildings not found at all). For scans from above, a class-6 (building) footprint traced at
   0.25 m from IGN / Zurich / House data gives the true corners.
2. Then add corners where the points show them: along each fitted edge (6e/6f already sample the facade / roof edge
   every 0.5 m), find steps where the offset changes by >= 0.3-0.4 m and stays for >= 1 m -> split the edge into two
   parallel pieces joined by a perpendicular jog; lower `minJog` to about 0.75 m and the regularize grid to 0.5 m
   only when the scan is dense enough (cell <= 0.25 m); keep the rectangle fallback only for sparse scans.
3. Re-check the measurements and look at the outlines over the points (top view) on Sample-Layout, kch_cbd.1, the
   TSS indoor/outdoor scan and an airborne file. Watch for new zigzags on noisy roof edges (trees, AC units).

## Other known open points (from the history)

- Office_TSS (TLS, buildings + car park): outlines fixed in update 85.
- TSS_Indoor_OutDoor: "street" again since 85 (it had become "from above": 2 blobs round parked cars), but the block comes
  out as 423 m² + a 101 m² strip along the north/east that takes in the parked cars; with `split_by_height` false the
  block fails the square test. Update 56 had it as one 512 m² building - something in the tracing changed since.
- Sample-Layout: buildings 87 and 92 still merged; small houses 112/117/127/140 missed; "Building 3" is a false
  building made of tree blobs.
- DSM to DTM on drone data still keeps some 1-3 m lumps where CSF stood on raised planters / steps (kch_cbd_2 north
  edge). Real drains and banks must stay - be careful.
- Topography (sparse lidar): the remaining DTM error is interpolation; "wrong ground" there is class 1 points at
  ground level that the vendor did not label.

## How the user likes to work

- Short informal messages ("can you improve the outline?"); answer in plain words, with a picture of the result
  when something visual changed (before / after). Name the exact prompt to type.
- They test by opening their own scans in the app; they report problems with screenshots.
- Do not send their scans or pictures of them anywhere.
