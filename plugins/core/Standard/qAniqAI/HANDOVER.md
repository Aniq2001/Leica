# Handover — where the work stands (20 Oct 2026, after update 92)

The plugin was developed in Claude chat sessions as numbered updates (an `install_updateNN.cmd` + a
`qAniqAI_updateNN.zip` in Downloads, run from a Command Prompt; the script checks the file sizes, copies the
sources here, rebuilds and installs). Now Claude Code works in this folder directly: edit, build (see CLAUDE.md),
test with the harness, install, commit on the git branch `leica`. `docs/HISTORY.md` has every update's notes.
**Make code changes only here.** Update 85 was made twice at the same time - in a chat and here, both from update 84 -
and had to be merged by hand (update 86). An `install_updateNN.cmd` from a chat copies its whole zip over this folder
(sources, CMakeLists, docs), so one made from older sources silently undoes later work: do not run them any more. The
chat's updates 84 and 85 are kept as they came on the git branch `chat-updates`.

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
- **85 (Claude Code)** **Building outlines find the floors**; the "street or air" test fixed for terrestrial scans; a
  ground model for classified ground scans; the slab-top floor fix; a **test harness** (`docs/dev/harness`).
- **85 (chat)** **Levels on any scan** (TSS_Indoor_OutDoor gave one level) and building outlines on scans made inside
  a building (they were eaten by the tree test); `insideShare`.
- **86** The two 85s merged, tested before / after on 10 scans with the harness; "split into levels" on
  large airborne tiles no longer stops; ASCII STL keeps full coordinates.
- **87** **Buildings and columns in 3D**, levels shown as **outlines** (not coloured points); outline fixes
  found on public scans; the first progress **videos** for the user's boss; columns no longer on window piers.
- **88** **Vehicles left out** of the outlines on ground scans; cut corners checked against the wall points
  ("outline every corner"); steps in walls; videos without the remote-control glow.
- **89** TSS's **white line** gone (outline on the facades); **DSM to DTM tested** and nine faults fixed;
  test videos 6-9; every video H.264 with a silent sound track for Telegram.
- **90** (16 Oct, "improve everything") **See inside / fly-around** (the tutorials "Automation" and "Creating
  Animation 2"), "see inside level 2"; **many more ways of asking** understood; **files in feet** handled. See below.
- **91** (17 Oct) **20-scan test** (12 everyday jobs on 13 public scans + 7 of the user's, each job + undo in its own
  harness process; Excel in `Documents\Leica Cloud Mapper\Test results`) and its fixes. See below.
- **92** (19 Oct) **E57**, **Esri File Geodatabase** for the building outlines (GDAL), every everyday wording without a
  key, **light textured 3D models** for the web / ArcGIS / city builders, **trees removed completely**. See below.

## 16 Nov 2026: the AI panel - plan steps 1-3 (branch leica-ai)

The owner: "improve the AI". The plan (16 steps) was written from five studies and three measurements of the panel; its
steps 1-3 are on the branch `leica-ai` (a worktree, `C:\cc-git\CloudCompare-ai`), one commit each, to be rebased onto
`leica` after the speed-up work lands.
- **The eval set** is out of the repository: `C:\cc-git\lcm-eval\` (not in git, not pushed - 138 of its 718 requests are
  the owner's own prompts). `requests.tsv` (request, expected, kind, split: 203 rows held out, never read while writing
  patterns), `baseline_16nov.json`, `tools\route_all.py` (routes every row through a private harness copy, emulating
  the parts of onAsk that --route skips), `score_local.py`, `summary.py` (right / wrong / not understood by split, and
  the rows that changed). Measure on a private copy of the harness and the plugin, never on the build folder's.
- **Step 1 (harness and tests):** `--with-key` never sends anything (each request is written to a file and printed as
  "REQUEST written, not sent"; `--requests <dir>`); test runs are not counted in `AI prompts.csv` (`LCM_PROMPT_LOG=off`,
  `--log-prompts` to count them); the reports keep their first letter; a second save of the same name in one harness
  run no longer hangs (the dialog's "replace it?" question); `check_routes.py` / `diff_routes.py` read only the first two
  columns and know GEMINI, ANSWER[:id], ASK, QUEUE:[...], OFFER; `plain_words.py` (no rules yet); each harness run has
  settings of its own (an INI file in the temp folder; `--shared-settings` for the registry as before), so two runs at
  once cannot change each other's AI key. The 4 crashes after saves of the live test did not come back in 10 runs of 4
  saves each (LAS, DXF, CSV, the levels as LAS) and 10 saves of one file in one run.
- **Step 2 (the measured misreads):** the 17 rows the plan named are right (wrong actions on the 716 rows 52 -> 36,
  right 458 -> 475, nothing that was right changed; the held-out rows unchanged). The word lists are in a new
  `src/ccUnderstand.cpp` (one table, `Understand::Has( text, "list" )`, so they can move to the shared Leica /
  PostTerra AI folder later) with `Understand::LevelFromWords` (the floor a request names, the Malaysian way: first
  floor = level 2, "2nd floor" = 3, "tingkat atas" = top - floor plan, see inside and the levels' cut now agree) and
  `CountFromWords` ("100k"). Note: the floor plan read "2nd floor" as level 2 before; it is level 3 now, as see inside
  and the AI's instructions already had it. The snapshot job takes a `"view"` ("top"...) for one picture.
- **Step 3 (the AI's replies):** a new `src/ccAiReply.cpp` (`AiReply::`): the model's leaked reasoning ("thought /
  Thinking Process: 1. Understand the Goal ...", or a Chinese block before an English answer) is dropped before the
  chat, the step card, the day's log and the conversation see it; Gemini's monthly spending cap, OpenAI's
  insufficient_quota and Anthropic's credit balance are told in plain words, once, with no retries (a plain rate limit
  is still tried again, after its Retry-After); an honest "I can't" or an answer that asks back is shown, not sent back
  (the send-back keeps only its menu-path trigger until plan step 14); no file path and no Windows user name in what is
  sent (`AiReply::ForAi` on every turn text and on what `remember()` keeps). `onReplyFinished` reads the reply and
  hands it to `onReplyBody( status, body, networkError, retryAfterMs )`. **The mock AI:** `LCM_HARNESS_REPLIES`
  (harness `--replies <file.jsonl>`; `docs/dev/tests/make_replies.py` writes Gemini / ChatGPT / Claude replies from a short
  script: `reply`, `summary`, `json`, `status`, `cap`, `busy`) answers each request with the next canned reply, nothing
  sent; `--clean-reply` shows a reply as the user would read it. Reply scripts: `docs/dev/tests/fixtures/`. The 7 real
  leaked replies are in `C:\cc-git\lcm-eval\fixtures\leaks` (the owner's sessions: not in git).
- The harness's folder pickers answered once in two runs with the parent of the folder chosen (the levels of "split into
  levels" went next to it - the live test's M211): fixed in the harness (step 3's commit).
- The public test scans (`Downloads\LCM test datasets (public)`, the Zurich laz) are no longer on this PC: the route
  checks ran on a copy of a small scan of the owner's.

## 17 Nov 2026: every 3D outline with its doors and windows

The owner: "keep outline 3D include doors and window fix it for both". `opBuildingOutlines`: an all-sides outline draws
the doors and windows unless "windows" (or "openings", "doors") is false; footprints mode never. Recognisers: the
ccUnderstand word list `no_openings` ("no windows", "without doors", "tanpa tingkap / pintu", "plain"...) sets windows
false; `localOutlineAction` and the folder's batch steps set it true otherwise. The prompt and five built-in examples
say the same (a new one: "3d outline, no windows"). `docs/dev/tests/check_routes.py` checks keys in an expected route
(`building_outlines{all_sides=true,windows=false}`; `=-`: the key must be absent).

## 17 Nov 2026: Leica reads the shared AI folder (one AI script with PostTerra CloudMapper V2)

Leica Cloud Mapper and PostTerra CloudMapper V2 share one AI script folder (`Documents\Leica Cloud Mapper\Shared AI`,
its README.txt; the master copy is Anthony's): AI script.txt (the rules, "VERSION n, date, who" first), Jobs.csv (the
shared jobs and settings with each app's columns), Examples.txt ("request => shared answer"), Tests.tsv. The owner's
choices: "Yes, build it"; "Shared files win" over his AI teaching.txt; "Yes, build them in" for customer editions.
- `src/ccSharedAI.cpp` (`SharedAI::`): reads the three files (Jobs.csv by its columns' names - postterra_*, sources and
  any other column are never read), checks them like the folder's check.py (a fault in the shared structure: the folder
  is not used; a bad example line: skipped and counted; a Leica cell Leica cannot use: that job or setting left out and
  listed), checks the leica_* columns against Leica's operations and their keys (`data/leica_jobs.tsv`, made by
  `docs/dev/tests/make_leica_jobs.py` from the verified table of keys), and translates a shared answer to Leica's json
  and back (value maps, the conversions it knows - the others are left out and listed -, merge_into_previous, a "save"
  step after a job that saves by itself as that job's save_as, list items' keys checked: build's parts).
- Hooks: `loadTeaching()` - built-in examples < the user's AI teaching.txt < the shared examples (a user line that differs
  is dropped and said once in the panel); ASK / WORDS lines never run here (rules for the AI). `teachingText()` - the shared
  rules after Leica's own instructions, each shared job's meaning in Leica's json, one line for each job Leica can't do
  (with the closest job from its notes, code references taken out), the ASK / WORDS lines, then the examples, then the
  user's file (its heading only when it has something). The status line: "AI script v4 (shared)", "(built in)" or "AI
  script: Leica's own (why)". Settings: "Use the shared AI script" and its folder (AI/sharedEnabled, AI/sharedFolder).
- Built in: `LcmSharedAi.cmake` (cache LCM_SHARED_AI_DIR, default the folder above; empty: none) runs the folder's own
  `make_customer_copy.py leica` when Python is there (else its own column filter), checks the copy again (no "tripo",
  "credits", ".cpp:") and builds it in as `:/lcm_shared_ai`; both editions use it when no live folder is found. Made
  again when the folder's files change.
- Harness: `--shared-tests <Tests.tsv>`, `--shared-folder <dir>`, `--no-shared-ai`; the line "AI SCRIPT ..." after the
  plugin loads. The harness refuses to start without QT_PLUGIN_PATH (17 Nov: a direct start put Qt's "no platform plugin"
  box on the owner's screen).
- Follow-ups (17 Nov): the Settings switch off = Leica's own script (not the copy built in); the copy built in starts
  "VERSION n, date, CloudMapper shared AI script" (no names; the user edition refuses any other first line); the
  translator: one terrain call for "dtm, then hillshade / slope map" (and back), slice's min / max heights, add_shape's
  one part, add_shapes' part keys (shape -> type, size_m -> size, radius_m -> radius, height_m -> height, centre_m ->
  pos), cloud_attribute's command line (its reference left out); every value Leica can't take listed, defaults too;
  "-{value:-}" cells (VERSION 5): nothing sent, the mapped values are what Leica does anyway.
- 18 Nov: a Jobs.csv row of a type Leica does not know leaves out that row only (a job with its settings), listed; the
  structural faults still stop the folder. `SharedAI::LeftOut` counts what is left out for the status line ("AI script
  v4 (shared; 1 setting not in this build)") and the panel's one-time note ("This Leica can't use 1 entry of the shared
  AI script: ... The rest of it is used."); --shared-tests plants such rows in a test copy ("PLANTED ROWS").
- 18 Nov: the save's `"target": "newest"` (`ccAniqAIDlg::newestResultsFor`, `m_newestResults` set in runPending by every
  job but save / convert / display / view / zoom / undo / redo): what the last job made, the part that suits the format;
  only while the selection is what the job left (`m_selectionAfterJob`), else the selection. The translator sends it for
  the shared save's input "newest"; the recogniser for "save it / that / them / the result"; "save it" picks the format
  from the result (model PLY, lines DXF, cloud LAS).

## 10 Nov 2026: 3D Tiles (for Skyline TerraExplorer, "3DML") and Cesium - point clouds and 3D models saved

The user asked for **3DML** for Skyline TerraExplorer. 3DML is Skyline's own closed format (no public description; only
PhotoMesh, TerraExplorer's "Models to 3DML" and SLMeshConverter write it), so Leica writes **OGC 3D Tiles**, which
TerraExplorer imports and turns into a 3DML layer itself (Layers > the arrow beside Load 3D Mesh > Import 3D Tiles Layer,
pick tileset.json, output WGS84 4326 with Reproject Elevation ticked - Skyline's help; Skyline's own 3D Tiles export is
b3dm). The same files open in Cesium. File > Save as "3D Tiles - Skyline TerraExplorer / Cesium: a folder with
tileset.json (*.json)" or "3D Tiles archive (*.3tz)" (TerraExplorer 7.3+ loads a .3tz directly); in the chat "save as 3d
tiles", "for terraexplorer", "3dml", "tileset for cesium", "3tz", "save the 3d buildings as 3d tiles" (footprint_3d's
save_as). `src/ccTilesIO.cpp` (plain C++ / Qt) + `TilesFilter` in ccAniqAIDlg.cpp.
- **Format**: 3D Tiles 1.0 written from the spec (github.com/CesiumGS/3d-tiles: tileset, b3dm, pnts, feature / batch
  tables; 1.1 keeps these) and the 3D Tiles Archive Format 1.3 (zip stored, `@3dtilesIndex1@` last: MD5 of each name +
  local header offset, sorted as two little-endian uint64; ZIP64 fields only where needed). Tiles in `tiles/N.b3dm|pnts`.
- **Placement**: the root tile's transform = east-north-up at the middle of the data -> ECEF; every point / corner turned
  from its longitude / latitude (GDAL, `LonLat::Transform`, as the SLPK) to ECEF to those metres exactly. Boxes in them.
- **Heights**: 3D Tiles (ECEF) are above the WGS 84 ellipsoid. The user's Kuching scans are GNSS ellipsoid heights
  already (Plaza Merdeka's ground by the river at 34.9 m, the EGM96 geoid there +32.9 m), so heights go as they are by
  default. A scan whose system has a vertical datum (compound WKT, VERT_CS not type 2002) or "heights above sea level"
  gets the **EGM96 geoid** added: `data/egm96_15.bin` (PROJ's us_nga_egm96_15.tif, NGA, public domain; 15' grid, cm,
  zlib, 0.9 MB) compiled in through `data/lcm_geodata.qrc`; bilinear as PROJ (`Tiles3D::GeoidHeight`, 32.91 m at
  Kuching = PROJ's). Leica's GDAL has no geoid grids, so GDAL could not do it.
- **Points** (pnts): octree, additive refinement (every point once): a tile holds the first point of each cell of 1/128
  of its cube (coarser if over 60,000), the rest go to its 8 children; at most 100,000 points a leaf. Positions float32
  from RTC_CENTER (the tile's middle), RGB (or the colours of the field shown), Intensity / Classification in the batch
  table (tileset `properties` min / max). Geometric error 4 x the cell.
- **Models** (b3dm, glTF 2.0 inside: y up, the tile's middle as the node's translation, `_BATCHID` a model, batch table
  "name"): up to 100,000 triangles a tile; bigger, an octree whose inner tiles are coarse copies (vertices merged on a grid
  of 1/128 of the tile per model, colours averaged from the textures) that the children replace. **Every tile textured**
  (TerraExplorer's 3DML is texture-based): a model's own pictures cut to what the tile uses - one piece, or its patches
  (triangles joined at corners) packed on a picture of the tile's own (8 x 8 blocks kept for painted squares) - and
  colours painted per tile (8 x 8 texels a triangle, as gdbModelOf). Textures, photos and scan colours unlit
  (KHR_materials_unlit); one-colour models (the 3D buildings) lit with flat normals (CesiumJS draws a model without normals
  unlit). Models from `gdbModelOf` when they have textures / material colours, else their corners' shown colours.
- A model in its own local metres (X Y within 2 km of 0) is saved where the system puts it, with a CAREFUL note.
- **Tested** (harness, fresh --save-dir, files in the session scratchpad): McDougallHall.las 413,935 points -> 20 tiles,
  dun.las 8,487,797 points -> 343 tiles / 5 levels in ~8 s: every LAS point turned independently (Kruger's series in
  `docs/dev/tools/check_3dtiles.py --las`) has the tiles' extent to < 0.1 mm; "heights above sea level" +32.91 m. The light
  model of kch_cbd_1 (149,999 triangles, a 4096 texture) -> 5 tiles 28 MB, folder and .3tz: placed as the GLB's own corners
  (7 decimals). Plaza Merdeka's 3D buildings (6 blocks) -> 1 tile, 6 named features. A Poisson model of McDougallHall
  (617,483 triangles, scan colours) -> 25 tiles / 3 levels, 76 MB. `check_3dtiles.py` (every spec rule on alignment,
  headers, feature / batch tables, the GLB's accessors / min-max / indices / batch ids / images, content inside its box
  and its parents', the 3tz index) passes all of them. CesiumJS 1.123 (local page, tiles from 127.0.0.1) loads and draws
  every one with 0 failed tiles at their places. Routes: `docs/dev/tests/routes.txt` (3D Tiles block), with and without a key.
- **Not done**: Cesium's own 3d-tiles-validator (npm) was not run - installing it was not allowed in that session; not yet
  opened in TerraExplorer (the user checks: import the tileset.json of a 3D model). Points: TerraExplorer imports 3D Tiles
  as 3D meshes, so for TerraExplorer a scan is meshed first ("make a 3d model") - its point cloud tiles are for Cesium.
  Painted (vertex-coloured) models are big (each triangle its own corners: 76 MB for 617k triangles); COLOR_0 would be
  ~5x smaller but TerraExplorer's import of vertex colours is unknown. No reader (File > Open of 3D Tiles).

## 10 Nov 2026: SLPK (Esri scene layer package) for point clouds and 3D models - saved and opened

The user asked whether Leica can export SLPK (the boss wants a 3D of the Kuching waterfront in ArcGIS). It now can, for
point clouds: File > Save as "Esri scene layer package (*.slpk)", or "save as slpk" / "scene layer package" / "for
arcgis online" in the chat; File > Open reads one back. `src/ccSlpkIO.cpp` (plain C++ / Qt) + `SlpkFilter` in
ccAniqAIDlg.cpp.
- **Format**: I3S 2.0 Point Cloud Scene Layer, written from the spec (github.com/Esri/i3s-spec docs/2.0-2.1) and the
  package Esri's LEPCC repository ships (testData/SMALL_AUTZEN_LAS_All.slpk, made by ArcGIS): same file names, ZIP64
  store, the `@specialIndexFileHASH128@` hash table last (MD5 of each name as written, "3dSceneLayer.json.gz" with its
  capitals). Points / colours / intensity are Esri's LEPCC (`extern/lepcc`, Apache 2.0, copied unchanged - see its
  LEICA_README.txt; its LICENSE and NOTICE are installed in `licences\lepcc`); LAS classes raw UInt8, gzipped.
- **Placement**: longitude / latitude (wkid 4326, ECEF oriented boxes - the quaternion's columns are east, north, up,
  checked on Esri's package) from the scan's system through GDAL (`LonLat::Transform`); heights in metres
  (gravity-related, as surveyed). Without GDAL: the scan's own system (a local scene in Pro). The source EPSG is written
  in the layer's description ("(from EPSG:32649)"), so opening it back returns to that system (else UTM of its longitude).
- **Tree**: octree, at most 20,000 points a leaf; node switching (children replace the parent - every point once in the
  leaves, each inner node one point per 1/64 of its size, ~30 % more points in all); lodThreshold = the effective area
  (cells of 1/16 the node's size its points are in, inner nodes the sum of their children's). Max error 5 mm
  (`SlpkFilter::s_maxErrorMetres`; Esri's tools use 1 cm).
- **Reader**: the leaves only (every point once), RGB / Intensity / Classification back as colours and scalar fields,
  `LCM.epsg` set. Other layer types (3D object, integrated mesh, building) are refused with what they are.
- **Tested** (harness, fresh --save-dir, `--stats` added to the harness for this): DUN Kuching.las 14,534,590 points ->
  70 MB SLPK in ~18 s (2,978 tiles), opened back: same count, box within 2 mm, same mean colour and intensity, EPSG 32649
  again; at 110.347 E 1.561 N. An independent check (Python + Esri's own LEPCC decoder as a DLL: every tile decodes, every
  point inside its own box and all its parents', hash table and node pages right) passes on our files and on Esri's.
- **3D models (10 Nov, afternoon; "add slpk export for 3d models too")**: the same filter saves meshes - one model as an
  I3S 1.8 **Integrated Mesh**, several (a group, the 3D buildings, models selected together) as **3D Objects** (one feature
  each: OBJECTID + NAME, clickable in ArcGIS); `"layer": "objects"` / `"mesh"` (or "as 3d objects", "each building",
  "as an integrated mesh") chooses. `Slpk::WriteMesh / ReadMesh`. The layout was copied from Esri's own packages on
  ArcGIS Online (Rancho_Mesh_v18 integrated mesh, Montreal_Buildings_v18 textured 3D objects, Buildings_NewYork_v18 - read
  by HTTP ranges, ~6 MB in all, the user's OK): node pages with `mesh {material, geometry, attribute}` and a separate
  `resource`; `geometries/0.bin.gz` = vertexCount, featureCount, then position offsets from the box centre (degrees,
  degrees, metres), zero normals, uv0, white RGBA, UInt64 feature ids, UInt32 face ranges - 3 vertices a triangle;
  `textures/0.jpg`; attributes `f_0` (Oid32) and `f_1` (strings: count, byte total, byte counts with the NUL, text);
  `statistics/f_1/0`; plus the 1.6 `3dNodeIndexDocument` / `shared/sharedResource` / `features/0` beside each node and
  `nodes/root`. **uv v runs from the picture's top** (I3S) - measured on Rancho: across texture seams the colours match
  that way round (difference 16 against 41 for random pairs), not the other. Models come from `gdbModelOf` (the KMZ /
  GDB's: colours painted on as a texture when there is none, textures power-of-two, 4096 at most) - JPEG in the package.
  Tiles: a model's triangles on one picture, cut in two along the longest side until 100,000 at most; untextured
  pieces packed together; all leaves under an empty root (groups of 32 between when there are more than 64) - no
  coarser copies yet, so every tile is drawn when in view (root lodThreshold 1 px², leaves Esri's 3,141,592.7).
  Reader: the leaves; a corner in several tiles welded within 4 float steps of the biggest tile (inside one tile only
  the same bits), textures back as materials, 3D objects in a group named after the layer.
- **Tested** (harness, fresh --save-dir; `--select-also` added to select several, `--stats` prints models with their
  exact distinct corner count): Riverbank Suites GLB (283,694 triangles, 1 texture) -> integrated mesh, 4 tiles, 12 MB;
  opened back: 283,694 triangles, 141,762 corners = the GLB's distinct corners, same box, its texture. Riverbank + Jala
  Jala Seafood GLBs together -> 3D objects (2 features, 8 tiles, 22 MB): both back exact (139,639 / 279,458 and 141,762 /
  283,694), names kept ("building_part_2 (2)"). A model made from DUN Kuching.las (make_model detail low: 1,378,133
  triangles, real UTM 49N coordinates, its colours painted on) -> integrated mesh, 16 tiles, 120 MB, ~58 s with the model;
  back: 694,380 corners and 1,378,133 triangles as before, the same box in UTM, EPSG 32649, at 110.347 E 1.561 N. Each
  tile's picture is the piece of the model's picture its triangles use (151 MB with the whole picture in every tile);
  most of the rest is I3S's uncompressed geometry (Esri adds a Draco copy). Independent check (`check_slpk_mesh.py` in the session scratchpad):
  layer keys as Esri's (none missing), buffer layout identical to Esri's, every buffer's byte length, face ranges,
  OBJECTIDs, JPEGs and texelCountHint, every corner inside its own and its parents' boxes - OK.
- **Heights (10 Nov, checked by the user in ArcGIS Pro 3.5)**: the user's Kuching scans carry GNSS heights above the
  ellipsoid (ground 35-41 m; EGM96 geoid +32.9 m there), so the export turns them to sea level by default
  (`Tiles3D::GeoidHeight`; "keep the scan's heights" / `"heights": "keep"` leaves them) and marks it in the layer's
  description (opening turns them back). It writes **no height-system label**: labelled EGM96 (vcsWkid 5773, what
  ArcGIS's own Create Point Cloud Scene Layer Package writes) Pro drew the points ~30 m above its ground in a global
  scene; unlabelled they sit on it (the user: "it sits on the ground now"); the scan's own heights labelled 115700
  (ellipsoid) sat on it too. Measured independently: the points' lowest per 5 m cell are 0.8 m (median) under Esri's
  World Elevation, read from its LERC tiles with Pro's Python `lerc` (its REST identify / exportImage give wrong values
  round Borneo). Pro's Validate Scene Layer Package passes every package; arcpy cannot draw a 3D scene (2D camera only).
- **Not yet**: coarser copies (LOD) of big models; Draco and DDS copies (Esri adds them for speed, optional); 1.6-only
  packages (no node pages) and Draco-only tiles are refused when opening. (Both the points and the DUN Kuching 3D model
  were looked at by the user in ArcGIS Pro on 10 Nov: both sit on the ground.)

## 5 Nov 2026 (afternoon): each floor cut on its own, elevations with the heights

The boss (James Bong, Telegram): "u need to cut the las ... all lvl 1 2 and 3 all inside one file ... need zoom on side
view"; the user: "cut floor 1 file another floor", "to make sure each floor height is correct you have to cut 1 floor",
"architecture want side view also", "not only top view for floor plan, also height for that building".
- **TSS_Indoor_OutDoor checked** (zoomed square-on facades in the scan's colours, two rows of upper windows): 3 storeys -
  floors 40.08 (ground: open car park + shops), 43.98, 46.73, roof deck 50.08, parapet top ~52.1 m. The split was right;
  each saved LAS holds one floor only (z 34.5-43.9 / 43.9-46.7 / 46.7-52.7). Inside, only the ground floor was scanned.
- **Elevations** (`buildingElevations` in the levels namespace, plain inputs: cloud, point indices, outline ring in the
  cloud's coordinates, floor Z list, roof Z; returns `Elevation`: facing, length, QImage, outline / windows / doors /
  levels for a DXF): one per side of the building's outline (sides under 3 m and turns under 20 deg merged), points 1.5 m
  inside to 2.5 m outside the side, drawn far-first in the scan's colours; floor lines named "LEVEL n" with Z and height
  from the ground floor, ROOF and TOP, storey heights and the building's height on the left, a scale bar. Windows / doors
  from the outlines' `BuildWallGrid` + `Openings`, the silhouette from `Silhouette`. `writeElevationsDxf` (before
  opSplitLevels, uses writeLinesDxf unchanged): elevations side by side, layers ELEVATION, _WINDOWS, _DOORS, _LEVELS,
  _TEXT, _DIMENSIONS; opens in Leica's DXF reader. One floor alone: `firstLevel` + `ceilingZ` (the floor above; the top
  floor up to its top with the roof marked).
- **split_levels saves them** with the floor files ("<name> - north elevation.png", "<name> - elevations.dxf", "<name> -
  level 2 alone - north side.png" for each floor saved: the check of each floor's height). `"elevations": true` saves
  them without point files (a folder is asked), `false` leaves them out. Phrases: "side view / elevations with the
  heights / floor levels", "architect side view" -> split_levels elevations (plain "elevations of the building" stays the
  outlines on all sides); "cut each floor into its own las file" -> cut all + save las.
- The floor plan job (other session) can call `buildingElevations` for its sheet. TSS run: 22-26 s with the elevations.

## 5 Nov 2026: DXF fixed, the architect's floor plan, rooms named, a white 3D view

- **DXF** ("can you fix DXF" - "saved DXF looks wrong"): the AI's R12 DXF (`writeOutlinesDxf`, `writeLinesDxf`) had only
  `$ACADVER` in its header. Both now share `putDxfStart`: `$EXTMIN/$EXTMAX`, `$LIMMIN/MAX`, an `*ACTIVE` viewport fitted to
  the drawing (AutoCAD opened on an empty view round 0,0), `$DWGCODEPAGE ANSI_1252` (the writers write Latin-1: "m²"),
  the STANDARD style. Every DXF save writes `<name>.prj` (`prjTextOf`: the EPSG asked for, else `crsOf` the scan's) -
  checked with ArcGIS Pro's arcpy (`D:\ARCGISPRO\bin\Python\envs\arcgispro-py3\python.exe`, the D: drive plugged in):
  "Unknown" coordinate system before, WGS 84 / UTM 49N (DUN Kuching) and GDM2000 / East Malaysia BRSO (TSS) after.
  CloudCompare's own DXF (a model, through `saveOneEntity`) and the building outlines' shapefile get the .prj too.
- **Architect floor plan** (the user's estate-agent plan, "like this", "for the architecture drawn only"):
  `FloorPlanSheet::ToCad` draws the plan as the sheet's Architect style does - walls as faces (`WALLS`) and filled
  (`WALLS_FILL`, R12 SOLIDs: each wall's band minus the openings, ear-clipped), door leaves and swings (`ARC`), windows,
  furniture, the rooms' names and areas, a dimension chain along each side (`chainStops`: where the walls square to a
  side reach it; the sheet has them too now) and a title. `opFloorPlan` writes it for every style but the Outline plan
  (style 5), **a file a floor** ("<name> - Level 1.dxf"...), in real coordinates. `writeLinesDxf` takes SOLIDs and ARCs.
- **Rooms named** ("put label on the floor so they understand what room is that"): `FloorPlanSheet::RoomNames` from the
  size, shape and furniture (Corridor, Store, Hall, Meeting room, Lounge, Office, Store room, Room n); `OpenSpaces` names
  the spaces the rooms leave out (an open hall: walls drawn 1 m wider either side close gaps up to 2 m; "about N m²").
  On the sheet, in both DXFs and on the floor in the 3D view (`showNameIn3D` on the room outlines, a small mark per
  open space). Names shrink to fit their room.
- **The Floor plan button** asks first (`chooseFloorPlan`): two picture buttons, "Outline plan" (thin lines) and
  "Architect plan" (thick walls...), "Also save it as a DXF" (remembered, `qAniqAI/planDxf`), "More styles..." (the ten).
  Styles renamed for customers: 0 "Architect plan", 5 "Outline plan", 9 "Footprint only". `--grab-dialogs` takes its picture.
- **White 3D view by default** ("the old man cant see the colours well, make it white that easy to see when doing
  outline"): `ccGuiParameters.cpp` - white, plain, black text, dark grey points without colours; a view kept from before
  is switched once (`OpenGL/leicaWhiteView`). On a light view the AI's lines (`onView`, `onViewWidth` in the two polyline
  makers) are darker (white -> near black, light colours darker in their hue) and a pixel wider.
- Harness: `set QT_QPA_FONTDIR=C:\Windows\Fonts` before run_harness.cmd, or the offscreen sheets' text is empty boxes.

## 4 Nov 2026: IFC (BIM) export for architects - Revit, ArchiCAD, Tekla, ArcGIS Pro

The user picked "export for architects (IFC)" from a list of ideas. `ccIfcWriter.h/.cpp` writes IFC 4 as text (no
library); `IfcFilter` (beside the KMZ / GDB / SHP filters in ccAniqAIDlg.cpp) is "Save as IFC" in File > Save and the
AI's save. Both editions have it.
- **A building** (a building outline with its storeys, or a block pulled up from its outline - `extrudedPolygon` now
  keeps its rings' sizes as `lod_rings`, read back by `lodBuildingOf`) becomes an IfcBuilding: its storeys (found or
  estimated by the outline job; one without), an IfcWall per side (20 cm, inside the measured outline, full height),
  a floor IfcSlab each storey, a flat IfcRoof, and Qto_ quantity sets (height, footprint, floor area, volume, wall
  length and area) plus a "Leica Cloud Mapper" property set. Blocks made before this build have no `lod_rings`: they
  go in as plain models.
- **Any other mesh** goes in as it is (IfcTriangulatedFaceSet, its average colour): IfcWall / IfcRoof / IfcWindow /
  IfcDoor / IfcSlab / IfcColumn when its name says so, a DTM / ground surface as IfcGeographicElement (terrain), else
  IfcBuildingElementProxy. Over 3 million triangles is refused ("make the model lighter").
- Coordinates from a whole-metre corner; with the coordinate system known (whereOnEarth, as for KMZ) IfcMapConversion
  places it on the map and IfcSite gets its latitude / longitude (LonLat, needs GDAL: not in the harness).
- Asked for with: `building_outlines` save_as "ifc", `footprint_3d` save_as "ifc", `save` format "ifc"; the words
  ifc / bim / revit / archicad / architect.
- Tested on DUN Kuching.las (harness): outlines -> 8 buildings, 130 walls; footprint 3D -> 9 buildings, 285 walls;
  a scan's model (Shophouse test data) -> 538,317 triangles. A checker (parse, reference / attribute-count / GlobalId
  checks, the geometry rebuilt and drawn) found no problems; not yet opened in Revit (none here).

## 4 Nov 2026: two editions - the user one (licence dongle, no Tripo) and the developer one

The user: "do a 2 different setup 1 with dongle for the user. for the user u have to remove tripo function inside AI
... completely. and second setup is for ME(dev)... i want the application to be terminated at ONCE whenever the user
unplug the dongle... i dont want any folder exe that can be open without using dongle except the second setup".

- `LCM_EDITION` (CMake, `leica/licence/LcmLicence.cmake`): `dev` (build folder `build`) or `user` (`build_user`).
  The whole picture, the setups and `make_setups.ps1`: the root `CLAUDE.md`, "Two editions".
- **No Tripo in the user edition**: `LcmAiSources.cmake` defines `LCM_WITH_TRIPO` (0 / 1) and adds `ccTripo.*` only for
  dev. Fenced with `#if LCM_WITH_TRIPO`: the AI instructions about Tripo (engine, scan views, credits, `tripo_switch`),
  the Tripo button, its settings and Settings rows (key, model, texture), `setTripoOn` / `opTripoSwitch`,
  `localTripoAction` and the "with / without tripo" engine words, the describe texts, the Credits window's Tripo box
  (the user edition's button says **Tokens**), the Tripo branch of `opBuildingFromPhoto`, `tripoNow` in
  `opScanViewsModel` (always the scan-shaped model), `tripoUnread`, the "Tripo button on" sentence when sides are asked
  for, `AiUsage`'s Tripo jobs / balance, the step name. Not defined counts as 0. **A new Tripo line goes inside the fence.**
- **No Credits and tokens in the user edition** either (the user, after testing: "remove token and credit for the USER
  setup only"): `LCM_WITH_USAGE` (0 / 1), `ccAiUsage.*` dev only. Fenced: the Credits button and `creditsDialog`, the
  "credits" operation (instructions, `localCreditsAction`, describe, run), `AiUsage::Record` (here and in ccPictureAI).
- **Newest models** for both editions (the user: "i want it latest model for the user also and for me also"):
  `AiProvider::DefaultModel` = `gemini-4-argon`, `gpt-6.1-terra`, `claude-opus-5-5`; once (setting `newestModels` =
  "2026-11") every AI's saved model is moved to it; `reasoning_effort` sent to gpt-6 and later too.
- **Unplugged = locked, not closed** (the user chose the friend's DongleGuard.hpp way after testing): every window
  greyed out under a "SOFTWARE LOCKED" box; Retry with the dongle back unlocks (work kept), Cancel closes. The
  friend's new public key (kit (2), 09:55) is in `DongleGuardConfig.h`. Tested: locked at once, Retry unlocked in 0.4 s.
- **The dongle**: `LcmLicence::ForPlugin()` at the top of `qAniqAI::getActions` and `qDsmToDtm::getActions` (the user
  edition only, `LCM_DONGLE`): the application has checked already (a flag on qApp); copied into another program, the
  plugin checks itself, then watches. No dongle: no AI actions.

## 2 Nov 2026: 3D buildings from photos - shaped by the four outlines, true size, sides as named

The user: "some of the building i see just square triangle ... i want it detail as possible by using 4 angles method
(front back left right) ... try test redundant image ... TEST it on everybuilding that exist in Kuching", then "use real
photo using google image, duckcapture for google map". Tested image-only on the 24 Kuching scans' four pictures (drawn
from the scans: `opScanViewsModel`'s views, given as photos with no scan open), on look-alike / mixed-up / repeated
pictures, and on real photos (Google Images, Street View stills) - harness runs with Leica's own Gemini key
(`--key-from-app`, Gemini 4 Argon - the answers' `modelVersion` confirmed it), `LCM_BUILDING_DEBUG=1` prints
Gemini's JSON (`[building read]`).

- **Every building with its front's and a side's outline is shaped by the outlines** (`hullBuilding`, roof 4), not only
  curved roofs: gables, hips, towers, wings and tiers come out; the box (with one of four roofs) stays for photos whose
  outlines cannot be traced. BUILDING_QUESTION asks for an outline on every picture; the back's outline is folded into
  the front's (each step the lower of the two).
- **Size**: a traced outline is sized from the walls' height (Gemini's storeys at their storey height, blended with
  the door - `door_height_m`, heritage doors 3 m and more) over the front wall's height in pixels (`frontWallPx`), not
  from Gemini's width (read short). Image-only size error on the 24 scans (median, against the scan's own box):
  round 1 width 71% / depth 61% / height 29%; with the outlines but the old scale 61 / 56 / 47; now about
  14 / 11 / 20 (`imgonly_check.py`).
- **Sides as the message names them**: "these are the front, back, left and right side photos" - one side word per
  picture, in turn - fixes each picture's wall (`m_lastAttachedSides`, `m_buildingSides` when the other sides are
  asked for and come later, "here is the back" with one picture). Gemini had called the Round Tower's front its left.
  Not named: Gemini places them (a mixed-up McDougall Hall came out turned 90 degrees but consistent); one picture sent
  twice counts once.
- **Outline tracing**: Gemini sometimes sends the outline all the way round the building (back to its start) - its top
  half is taken (the Waterfront Office had become an arch); anything narrower than 4% of the width is dropped (a
  flagpole, battlement teeth stood up as spikes on a real photo of the Square Tower).
- **Painting**: a picture's plain light background next to the building is filled with the nearest building colour
  (`fillBackground` - the colour measured on the top row, 254/255/249 after JPEG; white stripes ran along walls' corners
  and hips); roofs facing up get tiles in the roof's colour over the plan (one texel before: flat plastic).
- **Scan route**: "make a 3d model from the las using front back left and right pictures" (or the same words with a
  scan selected and no photo named - "from 4 pictures" used an earlier message's photos, 2 Nov) makes the model
  shaped by the scan itself (Tripo off); its walls were missing - `RemoveSmallPieces` deleted the wall strips of a 2.5D
  surface, now skipped for 2.5D, with a skirt down to the ground (`BuildOptions::skirt`).
- Real photos: straight-on photos of each side work best; corner shots give a box with the front photo, or a rougher
  shape (Chinese History Museum). Test photos are in `Pictures\Kuching real photos` (local only). A photo whose wall
  is in strong perspective (Gemini's corners: top/bottom or left/right sides more than a third apart - `angled[]`) no
  longer shapes the building, only paints its wall; on a roof Gemini reads as flat, nothing narrower than 15% of the
  width stays in a traced outline (the Square Tower's battlements, carried through the building, had made a ribbed
  roof - the user's "LMAO what is this").
- Gemini not answering in time (or busy, 5xx / 429) is asked once more before the photos fall back to the usual sizes
  (three jobs at once: the Police Station came out a 12 x 10 m box).
- Videos Test 34-38 (2 Nov, real Leica, no subtitles): McDougall Hall and Medan Selera from 4 photos, the Police
  Station's look-alike sides, the Square Tower from 3 Google photos, the Museum's scan as 2.5D and as full 3D.
  `subtitle_video.py`'s own call of `with_silence.ps1` fails when started from Git Bash - run `with_silence.ps1` from
  PowerShell afterwards (`"telegram": false` in the config).
- **Floor plan as a sheet** (the user: a picture of an estate agent's plan, "should be like this", "make a button", "list
  me 10 style"): `FloorPlanSheet` (ccFloorPlanSheet) draws each floor of `opFloorPlan` on A3 at a true scale (1:50 to
  1:10000, the largest that fits): walls 25 cm along the outside / 15 cm inside, doors with their swing (double doors
  1.4-2.6 m, wider openings their jambs), windows in the wall, rooms named (Store, Corridor, Hall, Room n) with m2,
  furniture symbols by kind, overall dimensions, north arrow, scale bar, title block - in 10 styles (Architect,
  Blueprint, Coloured rooms, Leica dark, Presentation, CAD lines, Hand sketch, Measured survey, Minimal, Outline only).
  PNG shown in the panel + PDF in `Documents\Leica Cloud Mapper\Floor plans`. The "Floor plan" quick button opens the
  style list (the last one kept, `qAniqAI/planStyle`); words: "floor plan, blueprint style", "floor plan, all styles"
  (the ten side by side). "Outline" / footprint requests stay the outline job.
- **Panel buttons**: "Chat" (20 chat styles - `ChatStyles`: the step report and 19 HTML ways of drawing the text chat,
  which is now kept as `m_chatLog` and drawn again when the style or theme changes), "Style" (the ten themes of
  Settings > Style one click away), "Effort" (Auto / Low / Medium / High / Max: Gemini 3+ `thinkingConfig.thinkingLevel`
  low / high - medium the model's own; Gemini 2.5 `thinkingBudget`; OpenAI reasoning models `reasoning_effort`; more
  answer room at High / Max; shown in the status line; `qAniqAI/aiEffort` - checked with Gemini 4 Argon at low and high).
  The typing box is the splitter's third part: drag the bar above it (sizes in `qAniqAI/panelSplit3`).
- **How the AI opens** (`AiLauncher`, ccAiLauncher; the user: "like shopee agent", then "keep the old one and build
  everything but u can change it"): Style > How the AI opens, or right-click a launcher - 1 docked panel (default, as
  before), 2 floating round chat button over the 3D view's corner (the panel pops up over it as a floating dock, a badge
  counts answers while it is closed), 3 the same with a "Hi, I'm Leica AI" card and three quick jobs at start, 4 a red
  "AI ASSISTANT" tab on the right edge, 5 an "Ask AI" pill beside the AI toolbar button (a box with suggestions drops
  down), 6 the command bar only. Ctrl+K opens the command bar in every mode. The launchers are frameless tool windows
  owned by the main window (not children of the OpenGL view), placed from the central widget on move / resize.
  Setting `qAniqAI/launcher` (Leica: HKCU\Software\CCCorp\Leica Cloud Mapper\qAniqAI). The floating button is small
  (42 px), fades when idle, is dragged anywhere and slides to the nearer side (`launcherSide`, `launcherY`), has an x on
  hover (and "Hide it" on right-click) - the toolbar's AI button brings it back. The check box sits on its own row with
  Chat / Style / Effort / Tripo under it (one row made the panel too wide to pop up over the button).
- **Put away, never lost**: the button's x leaves a thin red strip on the view's edge (click: back); the toolbar's AI
  button and picking a way in Style > How the AI opens bring it back too (the user: "if i close it how do i open it").
- **Start screen** (`offerStart`, from the AI button and the floating button): "How would you like to use Leica AI?" -
  Chat or Buttons only, an x (keeps the last way), "Remember my choice" (`qAniqAI/workModeRemember`). A Chat | Buttons
  only switch over the panel's controls changes it any time (`qAniqAI/workMode`): buttons only hides the box to type in
  and shows the job buttons big (picture over the words).
- **Job button styles** (Style > Button style, `qAniqAI/quickStyle`, `LCM_QUICK_STYLE` for previews): Chips, Outline,
  Filled, Soft, Tiles, Icons only, Links, Large, Square, Glossy (`AiTheme::quickSheet`). The buttons are QToolButtons
  now (picture beside / over the words / alone) with a white picture under the mouse where they fill with the main
  colour - the red picture vanished on the red hover.
- **Agent chat style** (21st) and **agent icons**: a support chat with round icons and "online"; 10 icons drawn in code
  (`ChatStyles::Avatar` - headset agent, robot, smiley, AI, bubble, sparkles, owl, hard hat, scan dots, LC) under
  Chat > Agent icon; the Teams style uses them too.
- 2.5D or full 3D for a scan (the user asked): the scan route makes 2.5D (light, clean roofs, walls straight down);
  "make a full 3d model" makes the fitted surface - on the Museum's scan it followed the points far closer (half
  within 1.9 mm against 63 mm) and showed the windows, at 5 x the triangles.

## 24 Oct 2026: roof truss, faster long jobs, floor plan on split floors

- **"Outline the roof truss"** (the user's words, after "make it like real roof outline" and a photo of the Sarawak
  DUN building): `RoofWireframe` finds a dense scan's roof lines by its **folds and steps** - a plane through every
  cell's half-metre neighbourhood; across each cell, in 8 directions, the planes either side: a fold where they face
  15 deg or more apart (both smooth: rms 6 cm), a step where they are 35 cm+ apart (higher side smooth). Fold cells
  thinned across the line, step cells at the top edge, then grown into straight lines (30 cm corridor, gaps under
  80 cm, 1.5 m+, steps 2.5 m+ and higher on one side in 6 of 9 places across), and broken pieces joined (same kind,
  5 deg, 30 cm, gap under 3 m). Ridge vs valley by the slope across dropping or rising. **Sparse scans (cells over
  30 cm) keep the old plane growing** (Autzen 454 lines that way, 10 by folds). The DUN (cut from kch_cbd_0.las, 14.5 M
  points round 427470, 172635): 36 folds of the pleated golden roof, its star edge, the pyramids' hips - 124 lines,
  16 hips + 10 valleys before. Pictures: `Documents\Leica Cloud Mapper\Test results\DUN Kuching - roof truss - 2026-10-24.png`.
  - The roof points: every point on the building's cells (the tree test took parts of the DUN roof for crowns), the
    **top layer only** (within 30 cm of the top of each 12.5 cm cell) before thinning to a million: the DUN's
    photogrammetry has as many points under its roof as on it, and every 5th point left 1 cell in 8 without roof.
  - Words: "roof truss", "roof lines", "roof plan", "roof structure", "ridges and valleys" (with a building word),
    "kekuda bumbung", "rangka bumbung" -> `roof_lines: true` **without all sides** (no side views); the per-building
    loop does the roof lines first, then `if ( !allSides ) continue;`. Gemini's instructions have `roof_lines`.
  - Debug: `LCM_ROOF_DEBUG=<folder>` prints each roof's cell counts and writes its height grid (`roofz_WxH.f32`);
    `LCM_OUTLINE_DEBUG=1` prints every building's outline after each outline step (6-traced ... 6g) and its final number.
  - **Complete, curved, one colour** (26 Oct; the user: "not fully line the roof - I want it completed", then a picture
    of yellow pleat lines curving from the eaves to the top): weak folds (9-15 deg) carry a strong fold on, or make one
    of 3 m+ (a weak one must stand 1.5 deg over a neighbour across - an even dome folds the same everywhere); every fold
    is then carried both ways while it stands out of its sides 35 cm away by half as much as where it was found (4 cm
    at least; folds under 8 cm are not carried - on kch_cbd_1 the drone noise carried hips right across the roofs),
    gaps up to 60 cm, half of the last metre showing it, no further than its own length, stopped where the roof drops
    50 cm; the same fold twice keeps the longer; folds pointing at one point (8+ within 1 m, all round it)
    meet there (`atApex`; from where a fold was last seen to the top it goes on at its slope - draped, it climbed the
    spire to 138 m); each fold is laid on the roof (`RoofLine::path`: x y z every 0.5 m, highest cell on a ridge,
    lowest in a valley, median of 5, kept where it bends 5 cm+); steps along the pleats are dropped. DUN: 36 pleats,
    one every 10 deg, all to the top at 126 m. All roof lines take the outline's colour (the user: "use only 1 colour").
  - **Roof plan** (26 Oct; the user, with a picture of kch_cbd_1's long hall in loose pieces: "the result not satisfied
    my taste - fix it"): `roofPlan()` cuts the roof grid into planes (grown from cells with a 0.5 m plane of rms <= 5 cm:
    12 cm, 12 deg; planes 2 m2+, rms <= 8 cm, not steeper than 55 deg), merges neighbours one plane fits (within 10 deg,
    rms <= 8 cm and <= 2 cm worse - a drone scan's flat roof waves), gives every cell to the plane it lies on (25 cm) or
    the nearest, folds planes under 3 m2 into a neighbour and smooths the borders. Nodes = grid corners with 3+ labels
    (outside counts), clustered within 80 cm, placed where their planes meet (least squares of the planes agreeing in
    height within 40 cm) or at the outline's corner. Each border stretch between two planes: a fold (median gap <= 30
    cm) is a straight line node to node; a step is the border (chained, Douglas-Peucker 30 cm) at the top of the plane
    higher on most of it. Heights kept within the two planes' measured cells within 1 m (next to kch_cbd_1's 20 m tower a
    step rose 7 m otherwise). Used unless: under 70 % of the cells within 25 cm of a plane, over a third of the folds
    rounded (the roof 15 cm+ under where the planes meet - a curved roof in facets), 60+ planes, or 8+ folds meet at a top
    (a cone: the folds stay). The tree test's points stay out of the roof points again (crowns made roof faces).
    `LCM_ROOF_DEBUG` prints `PLAN` lines (cells, planes, covered, folds / weak).
  - `tidyRoofLines()` (one line per fold, ends carried to the line or outline they nearly reach, corners, meeting
    points, loose pieces under 3 m dropped) is used where the plan is not.
  - **Colours and flat roofs** (26 Oct; the user: "u can change colour for roof truss", "for flat roof keep it, if got
    roof truss change the colour", "or remove the building that doesn't have roof truss"): ridges, hips and valleys in
    `roof_colour` (default yellow 255,220,0; "red"/"blue" mean the bright ones), the steps of flat roofs in the
    outline's colour (`OutlineRecord::roofLines` = truss, `roofSteps` = steps; DXF layers BUILDINGS_ROOF_LINES in the
    nearest ACI, BUILDINGS_ROOF_STEPS green). Roof lines asked alone (`truss_only`, default true without all sides):
    only buildings with a truss are shown and saved - truss 25 %+ of the roof lines' length, or its longest line 60 %+
    of the building's width (sqrt of the area); the rest move, as they are, into a hidden group "Flat roofs - no roof
    truss"; none with a truss: all stay. Words: "roof truss in red", "red roof truss", "roof lines orange" ->
    roof_colour; "on every building" / "flat roofs too" -> truss_only false. kch_cbd_1: 16 of 22 kept (its 2,900 m2
    flat block with rooftop boxes: 17 % truss, out; the long hall: 30 %, its ridge its length, in).
- **Footprints fixed** (26 Oct, "can fix footprint"): "get the footprints" (everything 0.5 m+ above the ground) gave one
  footprint over most of each scan. (1) The ground was kept by the cloud's NAME ("building", "segmented", "remaining"...):
  now only when the file has no ground class AND the data agrees (under 30 % of the 2 m squares have their lowest point
  within 1 m of the scan's lowest level - a cut-out building); IGN "..._buildings" was one 31,700 m2 footprint. (2) With a
  ground class, footprints now build the ground model from it and take 0.5 m+ above it (by the class alone, unclassified
  ground made Zurich one 10,000 m2 footprint). (3) Split by height (2.5 m) and a 0.5 m grid (density-based, 0.5 m at the
  finest) by default: kch_cbd_1 24 -> 121 footprints (buildings, tree groups and parked cars apart), DUN 36 -> 107,
  Sample-Layout 3 -> 53, IGN 1 -> 119, Zurich 1 -> 17, Office_TSS 1 -> 26. "Don't split" keeps them whole.
  Pictures: `Documents\Leica Cloud Mapper\Test results\Footprints fixed - 2026-10-26`.
- **Footprints made cleaner** (26 Oct, "can you fix this footprint make it better", a screenshot of white wiggly lines,
  specks and a green line beside each white one): (1) one line each - a building's footprint IS its squared outline
  (b.regular swapped into b.outer before 6g); the traced shape is the second line only with "both lines" (both_lines
  now false by default for footprints). (2) The crown test (6a) runs for footprints too, and green is gridded for them:
  a tree crown square enough to get a regular outline keeps its own shape (kch 20 such). (3) Edges "smooth" by default:
  trees round, buildings square (straight runs zigzagged round every crown). (4) Opening of one cell (0.5 m grid) cuts
  parts under 1.5 m wide - kerbs, railings, fences, a kerb joined to the hall; strips still under 1.5 m wide on average
  and 6x as long go to a hidden "Kerbs, fences and low walls (thin strips)" group. "footprints, keep the thin strips"
  -> drop_thin false (both off). (5) min_area 10 m2 (cars, bins: specks). (6) Ground carried over terrace edges and
  banks where the CSF cloth sags below them ("ground_steps"): from ground cells into cells whose top runs on within
  0.3 m, flat (points within 0.3 m), at most 3 m above the model - kch 446 m2, DUN 5,100 m2 (its landscaped mound).
  kch_cbd_1 121 -> 83 footprints, DUN 107 -> 95, Sample-Layout 53 -> 29, IGN 119 -> 86, Office_TSS 26 -> 21. Building
  outlines unchanged (kch 23, Zurich 9). Left: rows of trees along a road stay (they are above the ground); a building
  joined to trees that touch it at the same height is one smooth shape (Zurich's west block).
  Pictures: `Documents\Leica Cloud Mapper\Test results\Footprints made cleaner - 2026-10-26`.
- **29 Oct, the boss's ArcGIS test** (KMZ / GDB / GLB made in the app, opened in ArcGIS Online; screenshots in
  `Documents\Leica Cloud Mapper\Exports\Boss test 2026-10-29`) found two faults, both fixed:
  - **A stray "Save" step**: with a Gemini key, "building outlines and save as kmz and gdb, epsg 32649" went to Gemini
    (localOutlineAction sends requests with numbers there), on the way the plain save took "save as kmz" for the scan
    (ran first, failed), and Gemini's fix waited for Run. An EPSG / UTM code no longer counts as a number there
    (`withoutCrsCode`), and a request naming the outline job never becomes a save of the scan (`namesOutlineJob`).
    The harness had no key, so its routes never showed it: `check_routes.py --with-key` runs `routes_key.txt` (11 of 11);
    routes.txt 626 of 626, and with a key all 626 route as before but that one.
  - **GeoJSON in longitude / latitude**: it was written in the scan's X Y (UTM), which ArcGIS Online and web maps read
    as degrees (RFC 7946) - nowhere. Now `LonLat::Transform` (ccGdbWriter, the KMZ's own GDAL transformation, shared)
    turns it to WGS 84 when the system is known (the epsg asked, else the scan's); else the scan's X Y and the report
    says so. kch_cbd_1: Building 1 to the 8th decimal the same as in the KMZ; the KMZ byte for byte as before.
  - Free ArcGIS Online (a public account): the KMZ opens in Map Viewer on the right roofs; a GDB uploads but cannot be
    published; a GLB is not a file type it takes. The 3D view (Scene Viewer) takes a GeoJSON by URL, extruded by height_m.
  - **The 3D model as KMZ and GDB** ("why i cant save as kmz and gdb" - a model was refused as KMZ, and its GDB was only
    the OBJ + .bat kit for ArcGIS Pro): `KmzWriter::WriteModel` writes a KMZ with a COLLADA model (models/model.dae and
    its texture, the light model's, right way up; x east, y the grid's north, z up from the lowest corner, which stands on
    Google Earth's ground - relativeToGround; heading = the grid's north from true north, 359.98 deg at Kuching) - for
    Google Earth and SketchUp's File > Import. `GdbWriter::WriteModel` writes the model into the GDB itself as one
    multipatch feature (layer Model_3D, a TIN - as rings, a reader sorting rings into holes read back 29,295 of 49,999
    triangles; as a TIN all of them), grey; the kit beside it adds Model_3D_textured to the same GDB in ArcGIS Pro.
    Up to 1,000,000 triangles (`kMaxModelTriangles`; heavier: "make the model lighter" first, said before the save
    window). A model's own points selected ("vertices" in the tree) count as the model (`meshIn`). "make a 3d model and
    save as kmz" makes the light model. Checked on kch_cbd_1's long block (50,000 triangles): KMZ 5.6 MB, the COLLADA
    parsed and drawn from above with its texture (the roof, the blue tanks); GDB 1 MB read back whole. Not yet opened
    in Google Earth, SketchUp or ArcGIS Pro.
  - Then, from the user trying it (the Yayasan Sarawak model, 1,233,411 triangles): File > Save as KMZ said only
    CloudCompare's "writing error (disk full/no access right?)" - the reason (too heavy) was in the console. A refusal
    is now said in plain words (`refusedSave`: a message box from File > Save, the chat from the assistant) and returned
    as cancelled, so no misleading box comes after it. GDB was not in File > Save at all: `GdbFilter` (a model into
    Model_3D; building outlines into Buildings + Buildings_3D from what the outline job put on their lines - Base Z,
    Roof Z, area, perimeter, storeys - `outlineBuildingsIn`, shared with the KMZ). And "save as gdb" on that model made
    the kit only (over 1,000,000 triangles): a GDB now takes up to 5,000,000 (`kMaxGdbTriangles`, with a note that it is
    slow in ArcGIS Pro); the KMZ keeps 1,000,000. "save as gdb" with outlines selected goes to the GdbFilter too.
  - **The preview tab** (the user, with a screenshot of a web page placing a model on a satellite map: "i want a tab
    when it export ... so the user can test before put it inside arcgis pro"; "dont put match the lidar scan"): a model
    saved as KMZ or GDB (File > Save, the assistant, the model GDB) opens a browser tab (`ccModelPreview`: a QTcpServer
    on 127.0.0.1, a random token in the address and every request, the Host checked) - three.js 0.160 from unpkg,
    the model as GLB on Esri World Imagery tiles (zoom 19) laid in metres round it, its grid's north turned; Move (drag),
    Turn, Rotate view, Top view, Reset view; latitude, longitude, turn, scale %, width / height / depth; Turn 180, Undo
    my changes; Save KMZ / GDB / both -> `previewSave`: the KMZ with the Model's Location, heading (+ turn) and Scale
    (`KmzWriter::Placement`), the GDB from the corners moved (`placedModel`: scaled from the middle and the lowest
    corner, turned clockwise on the grid, the middle at `LonLat::FromLonLat` of the new place). A second file of the
    same model shows in the open tab (it asks for info.json every 4 s). Not opened in the harness (offscreen) or with
    LCM_NO_BROWSER; harness `--preview-dump <folder>`, `--preview-save <json>`, `--wait <s>`. Checked: kch's long block
    sits on its own roof in the photo (top view); turn 30 + 150 % + a drag in the page; Save both through the server
    rewrote the KMZ (heading 89.98 for a 90 turn) and the GDB (moved, turned, 1.5 x: 36.5 m high, 130 x 105 m as
    worked out); a request without the token 403.
  - **The Map check tab instead of the browser** (the user, after trying it on the Yayasan Sarawak model: "i dont want
    the thing open the user google chrome i want it like AI tab its compact"; Leica has no Qt WebEngine - 200 MB to add):
    `ccMapCheckPanel`, a dock "Map check" tabbed with the assistant's (LeicaMapCheckDock): latitude / longitude, arrows
    by a step (0.1-10 m), turn and scale sliders, W / H / D, Turn 180, Undo my changes, Top view, the photo on / off,
    Save KMZ / GDB / both (`previewSave`, as the web page's). In Leica's own 3D view the model is shown where the panel
    puts it by its GL transformation only (`showMapPlacement`; taken back when the tab closes or another model is
    checked - nothing in the model changes until Save), on a satellite photo: Esri World Imagery tiles at zoom 19
    (about 380 x 380 m for kch's block) fetched with Qt Network, laid as a textured 2-triangle mesh just under the
    model's lowest corner (`fetchMapPhoto` / `layMapPhoto`, removed with the tab). Harness `--test-map-check` (with
    --window and LCM_TEST_MAPCHECK): the display matrix for turn 30, 150 % (1.299 -0.75 | 0.75 1.299 | 1.5), the photo's
    corners, its GLB (north-west = the picture's top-left: right way up). The web page stays for --preview-dump only.
  - **The assistant's panel resizes** ("can you make my ai can resize so i can see the prompt i type since the bar is too
    big"): the steps and the controls under them split by a bar with a grip (`GripSplitter`); dragged down the quick-job
    buttons scroll (in a QScrollArea, any height), double-click folds them away or back; remembered (qAniqAI/panelSplit).
    The footer is one line ("built ..."; what the panel does in its tooltip).
  - **Gemini, ChatGPT or Claude, chosen from lists** ("i dont want a typing the model ... can be choose either can use
    chatgpt,gemini,claude etc the only thing that need copy paste is the API key"): Settings has **AI** (a list),
    **API key**, **Model** (a list: the usual models, then the key's own models read from its provider as soon as the key
    is pasted - "The key works: 21 models to choose from", or "... did not accept this key") and **Gemini key
    (pictures)** when the AI is not Gemini (pictures and a building's other sides are drawn by Google's models).
    Each AI keeps its own key and model (qAniqAI/provider, apiKey + model for Gemini as before, openaiKey /
    openaiModel, claudeKey / claudeModel). `ccAiProvider` builds each request and reads each answer: Gemini
    generateContent (unchanged body), OpenAI Chat Completions (`max_completion_tokens` 16000), Anthropic Messages
    (`anthropic-version: 2026-10-21`, no temperature, the long instructions cached with `cache_control`, pictures before
    the words, `fallbacks: "default"` + beta `server-side-fallback-2026-07-01` on Fable / Opus 5 / 5.5 / Sonnet 5.5 -
    asked again without it if refused; `stop_reason: "refusal"` shown as declined). Claude's default model is Claude
    Opus 5.5, ChatGPT's GPT-5 (the key's newest is offered first). Reading a building off photos (`PictureAI::AskJson`)
    goes to the chosen AI too. The panel is now "AI Assistant" (its header "Claude AI Assistant" etc.); the console's
    "[Gemini AI]" lines are "[Leica AI]". The system prompt no longer says "You are Gemini". Harness: `--provider`,
    `--grab-dialogs <folder>`; `--prompt` waits for a real answer (`--key-from-app`).
  - **Where on Earth - the whole of Malaysia** ("i dont want it only on kching i want it WHOLE MALAYSIA"): the EPSG box
    of a KMZ / GDB of a scan without a coordinate system is a list (`kMalaysiaCrs`, `askWhereOnEarth`, codes checked in
    PROJ's database): the whole country (WGS 84, GDM2000), Peninsular Malaysia (GDM2000 Peninsula RSO 3375, UTM 47N /
    48N, the nine Cassini state grids 3377-3385, Kertau RSO 3168) and Sabah, Sarawak and Labuan (GDM2000 East Malaysia
    BRSO 3376, UTM 49N / 50N, Timbalai RSO Sarawak LSD 29874, RSO Borneo 29873, UTM 29849 / 29850), or another code
    typed (its name shown from PROJ). Requests may name them in words ("peninsula rso", "brso", "cassini selangor",
    "johor grid": `malaysiaCrsIn`); a shapefile's .prj is now written for any code PROJ knows (`LonLat::EsriWkt`), not
    only WGS 84 / UTM; the system prompt lists Malaysia's codes.
  - **ArcGIS Pro: Zoom To Layer, a black model, no texture** (the user's photo of ArcGIS Pro with the Yayasan Sarawak
    model, "the kmz file cant be use inside arcgis pro because of zoom to layer cant find where is the building is"):
    - GDB: GDAL leaves each feature class's extent empty in GDB_Items (`<Extent xsi:nil="true">` - every GDB we wrote,
      the buildings' too): `fillExtents` reopens the GDB (LIST_ALL_TABLES) and writes the extent (with Z) in.
    - GDB: Esri's front side of a multipatch triangle is clockwise; the models are counter-clockwise from outside
      (measured on the Yayasan model: 14,073 of 21,429 sampled triangles, roofs 711 up / 121 down) - ArcGIS Pro lit every
      face from behind, so the model was black. `WriteModel` writes them clockwise.
    - KMZ: a model-only KML has no area in ArcGIS Pro: an invisible **Footprint** polygon (the model's box, turned with
      its heading) and a LookAt on the placemark. The model and its textures now sit beside doc.kml (not in models/):
      the .dae names its textures from its own folder (Google Earth's rule), ArcGIS Pro looked from doc.kml's; a
      ResourceMap says it too.
    - The GDB still has no texture (GDAL cannot write Esri's textured multipatch): the kit (.bat -> ArcGIS Pro's
      Import 3D Files on the OBJ, in real-world X Y; the assistant's "save the model as gdb" writes it). KML To Layer is
      no way: it makes points, lines and polygons only. The user confirmed the KMZ's Zoom To Layer works.
    - Textures go into the KMZ a power of two each way, 4096 at most (the Yayasan model's was 4096 x 4088).
  - **A 3D model as SHP** ("for shp how about that?"): CloudCompare's own SHP writes a model only when it is one
    triangle strip or fan - never a scan's model - and "save the model as shp" went to the footprint job ("There is no
    footprint ..."). Now `ShpWriter::WriteModel` (ccGdbWriter): a MultiPatch shapefile, each triangle a 3-point strip
    (the 1998 specification's own), clockwise, the box and heights in the header, NAME / TRIANGLES in the .dbf, the .prj
    for any EPSG code (or the scan's WKT); no texture (a shapefile has none). `ShpModelFilter` in File > Save
    ("Shapefile 3D model - ArcGIS MultiPatch (*.shp)", Where on Earth asked as for the KMZ); "save the model as shp" /
    "the 3d model as a shapefile" route to it, and "save as shp" with a model selected (no footprint) runs it too.
    Read back by GDAL: one feature, 50,000 triangles, UTM 49N, Z 33.6-57.9 m, clockwise. The ArcGIS kit ("save the
    model as gdb") now writes the shapefile beside the GDB too ("where is shp format?").
  - **The texture inside the GDB** ("make like this for GDB format ... it can saved the texture inside arcgis pro make it
    as ONE FOLDER", with a GDB ArcGIS Pro wrote from a SketchUp KMZ by a procedural rule): `GdbWriter::WriteModel` adds
    **Model_3D_textured** beside Model_3D - Esri's textured multipatch, which GDAL cannot write: GDAL makes the layer
    with a stand-in feature (the model's box), then `replaceGeometry` writes the row again at the table's end with the
    textured geometry (`texturedGeometry`) and points the .gdbtablx at it (header: largest row, file size). The layout,
    read off the user's sample (scratchpad esri_sample, fgdb_read.py / check_textured.py) and GDAL's filegdbtable.cpp:
    type 54 | 0x80000000 Z | 0x04000000 textures | 0x01000000 materials (0x08000000 normals - left out); GDAL's varint
    geometry; then the texture coordinates (varuint count, 2, each part's count but the last, u v float32) and the
    materials (varuint count, 3, 0 extra bytes, each length, then each: 01 RGB, 02 bpp w h size 3 JPEG, 04 01); a
    part's material is its type >> 16. The uncompressed size: GDAL's + 4 (2 + parts) + 8 texture coordinates +
    4 (7 + materials) + the materials' bytes - it gives both of the sample's sizes exactly. **Confirmed by the user in
    ArcGIS Pro (29 Oct 2026): the texture shows, the right way up** - so v from the top (turned over), no normals, the
    header's "3", 0 extra bytes and one triangles part per material are all fine; leave them. (Still unexplained, not
    needed: the 4 extra bytes Esri wrote for its 287 materials, 85 40 44 00.) The kit's own layer is now
    Model_3D_textured_ArcGIS (to compare).
  - **Saved once, from the Map check** (30 Oct: "instead saving twice i want it save by using that only for KMZ AND GDB
    ... i want the user manually change the path"): a 3D model saved as KMZ / GDB - File > Save (KmzFilter / GdbFilter,
    after Where on Earth), the assistant's "save as kmz / gdb" (opSave), "save the model as gdb" (the kit's branch) and
    "make a 3d model and save as gdb / kmz" - is not written: `saveViaMapCheck` puts it in the Map check tab with
    **Save to: Folder (Browse...) / Name** (File > Save's choice, else the last save folder and the model's name) and
    "and a shapefile (SHP) beside the GDB" (ticked); Save KMZ / Save GDB / Save both write there (`previewSave` takes
    folder / name / shp), asking before replacing. File > Save then logs "Not saved yet ..." and returns cancelled
    (CloudCompare adds "process canceled by user"). Where the tab cannot open (no main window - the harness without
    LCM_TEST_MAPCHECK - or the model not placed) the files are written as before. Tested on the external drive's
    English Tea House.las (D:\LAS FILES\las; kch_cbd_1.las is gone from Downloads): nothing written by "save as kmz",
    then my model.kmz / .gdb / .shp in the folder chosen.
  - **The model on ArcGIS's ground** (30 Oct, "do number 6"): the Kuching scans' heights are GPS ones - the ground of
    yayasan_sarawak 36.3 m, English Tea House 36.8 m, DUN Kuching 31.3 m, where Esri's World Elevation (ArcGIS Pro's
    ground) has 11.1 m: a GDB / SHP model floated 20-26 m. The Map check now has **Base height** (`ccMapCheckPanel`
    setScanBase / setGround, buttons "ArcGIS's ground" / "As scanned", a note): `fetchMapGround` asks Esri's Terrain3D
    ImageServer exportImage (8 x 8 Float32 GeoTIFF over the footprint, no sign-in; its getSamples / identify give only
    the coarsest level) and `LonLat::RasterMean` reads it; the base is set to that ground unless set by hand.
    `placedModel` puts the lowest corner at Placement::base (GDB, SHP); the KMZ keeps relativeToGround. Tested on DUN
    Kuching.las (Documents\Leica Cloud Mapper\Test results): ground 11.06 m found, the GDB / SHP Z 11.06-121.1 m.
  - Fixed on the way: `placedModel` dropped the texture, so a GDB saved from the Map check had no Model_3D_textured;
    the Map check is in a scroll area (its rows were squeezed on a small dock).
  - **The Measure tab** (30 Oct, "what other things ... very very useful for the user instead using AI" - number 3):
    `ccMeasurePanel` (ccMeasure.h/.cpp), a picking-hub listener while its tab is shown: Distance (two clicks: the
    distance, flat and up), Height (the ground, then the top), Area (the corners, Finish area: on the map, as drawn,
    the perimeter); Undo last point; each one a coloured line in the view with its value shown in 3D (group
    "Measurements"), a row in the list, "Save to Excel (CSV)" (Documents\Leica Cloud Mapper\Measurements, UTF-8 with
    a BOM). Its button (a ruler) on the plugin's toolbar and Leica's everyday toolbar (in place of Leica's point picking,
    which stays in Expert), the 3D view's right-click "Measure" and the cut card's "Measure first". Harness:
    `--test-measure {"mode","points","finish","csv","png"}` (3-4-5 = 5.00 m, 7.50 m, a 10 m square 100.00 m2).
  - **The colours of a model made from the scan in its KMZ / GDB** (30 Oct, "the texture didnt save like before.
    before this its saved gdb and gdb(texture)"): only a textured model (made lighter) got a texture; the user's
    English Tea House model (274,463 triangles, colours on its corners) went into the KMZ and the GDB grey, the GDB
    without Model_3D_textured. Then "i want it to be everytime i saved others file to gdb and kmz its has textures":
    `gdbModelOf` gives every triangle a picture - the model's own textures; a one-colour material (an OBJ's Kd, no
    picture) an 8 x 8 picture of its colour (when the view shows the materials, or the corners have no colours: a white
    default material does not hide the scan's colours); the rest its corners' colours painted on pictures
    (`paintCornerColours`, as `writeColouredObj`: a square of up to 8 x 8 texels a triangle, 4096 x 4096 at most a
    picture, JPEG) - the colours the view shows: the colour scale's when a scalar field is shown (a DTM surface by
    height), else the RGB. Not for the shapefile (`gdbModelOf( mesh, false )`). Grey only when a model has no colours
    at all. Tested (harness, D:\LAS FILES\las): English Tea House, McDougallHall (617,470 triangles), Round Tower, Museum
    Sarawak - KMZ with a 4096 x 4096 texture, the colours where they belong (roofs, walls, grass, cars), the GDB
    Model_3D + Model_3D_textured (decoded to the end); a light model (its own texture); two boxes with Kd red / blue
    (two 8 x 8 pictures, 230,26,27 and 26,51,231; the GDB's two materials); a DTM surface by height (512 x 512); the
    same from the Map check's Save.
  - **"save it as kmz" after a DTM** (30 Oct, "yes fix it"): with the DTM's surface clicked in the tree it ran the DTM
    again (the follow-up rule: a drawing job's own file) and saved nothing. Now `runPending` keeps what is selected when
    a job is done (`m_selectionAfterJob`, `selectedIds`); a save of something picked since that can be saved so is
    saved as asked (`pickedSince` in onAsk's follow-ups). Without picking, the DTM job's KMZ is its contour lines as
    before, and when it has none (flat ground, none asked for) its surface as a 3D model in its height colours
    (`<scan>_DTM_<n>m_surface.kmz`); "save it as gdb" / "make a dtm and save as gdb" (the DTM job now takes gdb - it
    refused it, and its points went to a GDB that takes none) its surface in a GDB, layers DTM_3D + DTM_3D_textured.
    Tested (harness, Museum Sarawak): picked + kmz / gdb, not picked + kmz / gdb, contours every 0.1 m + kmz (the contours'
    KMZ), outlines + "and save as dxf" (the outlines' DXF, unchanged), a model's KMZ + GDB; routes 635 of 635.
  - **A model made from photos in a KMZ / GDB** (30 Oct, "what if i create 3D using image and then put it as kmz and
    dgb does it work"): it has no place of its own (metres round 0, 0): saved as it is, the KMZ stood at 0.00005,
    106.51 (at sea) and the GDB had no coordinate system. It is put on its building in the Map check (latitude /
    longitude, turn), but the satellite photo and ArcGIS's ground stayed where it first stood (ground 0 m: the GDB 11 m
    under Kuching's). Now `fetchMapPhoto` / `fetchMapGround` look up where the tab has it (`m_mapPanel->lat() / lon()`,
    `m_mapFetchedLat / Lon`), and `showMapPlacement` looks both up again 1.5 s after a move of more than 15 m
    (`m_mapRefetch`; `m_groundFetch` drops an older answer; `m_groundAnswers` for the harness, whose `--test-map-check`
    now waits for them and prints the photo's middle). Tested: "make a 3d house 12 by 10 m ..." placed at the museum
    (1.5548145, 110.3434577, turned 30): photo under it, ground 11.17 m, the GDB Z 11.17-20.9 m in UTM 49N, the KMZ there
    on the ground; the English Tea House scan unchanged (ground 11.10 m).
- **31 Oct, a curved roof from a photo** ("fix my 3D model": a photo of a wave-roofed chapel, sent four times as front,
  back, left and right, came out a box with a gable roof - the four roof kinds were all there was).
  - Gemini may now answer `roof: "curved"` (arched, wavy, dome, shell) and, for the front and back, an `outline`: the
    whole building against the sky, bottom-left on the ground, over the top, to bottom-right (shares; pixels or
    thousandths turned into shares). `ModelTools::TraceOutline` makes it a height over each pixel column along the base,
    moves each column onto the sharpest change of brightness within 3% of the picture's height (the AI points a few
    pixels off), smooths it (middle of 7, mean of 5) and gives the picture's part from the base to the top.
  - `BuildingSpec::roof = 4` + `outline` (metres): `curvedBuilding` in ccBuildingModel.cpp carries the outline straight
    back through the depth - the front and back flat with the photo (the back: its own traced photo, else the front's
    turned round), the top one smooth surface in the roof's colour, an end wall where the outline starts or ends above
    the ground. No outline (or no photo): an arch from the eaves, the walls drawn with windows. The atlas code is now
    `paintFaces`, shared with the box building.
  - Size of a curved building: metres a pixel from the width the user gave, else the door (2.1 m) and Gemini's width
    together (their geometric mean when within x2 of each other), else one of them.
  - Also: the same photo sent more than once counts once (and the report says so); a single photo is always the front
    (Gemini read the shophouse's front as its left side, so the photo landed on a wall out of view). The local
    recogniser takes curved / arched / wavy / dome / vaulted / barrel / shell roof. routes.txt: 636 of 636.
  - Tested: the chapel with a stand-in answer and with the real Gemini (22.3 x 16 m, 6.6 m high, the outline on the
    waves), the Sydney Opera House picture the user sent (180 x 120 m, 71 m, the outline along the shells), and box
    buildings unchanged: the Chinese History Museum's 4 pictures, two Kuching shophouses from one photo, "make a 3d
    house 12 by 10 m ... gable roof". Renders: scratchpad render_obj.py (z-buffer, texture per pixel).
  - **Every side's photo used** (the user: "use front back left and right side photo to make better 3D"; the DUN
    from one Wikimedia photo came out a long ridge): Gemini gives an outline for every picture and `plan` round /
    long. The sides' outlines are traced too, sized so their top is the front's (that gives the depth), both sides
    together (each step the lower) -> `BuildingSpec::sideOutline`; one photo of a round building -> `roundPlan`.
    `hullBuilding`: a height over a 140 x 140 grid of the plan - min(front(x), side(y)), or the front's outline
    turned round its middle - walls round the edge; each triangle painted from the photo it faces most (front,
    back, left, right: the missing ones the front's), the roof's colour where it faces up (n.z >= 0.8). DUN (1 photo,
    Kuching_Sarawak_Dewan-Undangan-Negeri-Sarawak-01.jpg, CC BY-SA, CEphoto Uwe Aranas, test only): 60 x 60 m,
    43 m, round with its spire; chapel front + a made-up side (stand-in answer): the shape both allow. Routes 636/636.
  - Limits told to the user: one photo shows one side, so the model is that outline pushed straight back; the sides and
    back are guesses. Tripo (image / multiview to 3D, paid credits, the photos go to Tripo) was discussed as the way to
    a model that looks right from every side; not built.
- **31 Oct, Tripo** ("i want button for tripo can be disable and enable also do it on AI also"): `ccTripo.cpp/.h`
  (Tripo's API v3, developers.tripo3d.com: POST /files multipart `file` -> data.file_token; POST
  /generation/image-to-model `input` = token, or /generation/multiview-to-model `inputs` = [{"front": token}, ...]
  (front required, 2+ views); texture true, pbr false (30 credits on the price list); GET /tasks/{id} every 3 s, status
  queued / running / success / failed / cancelled, output.model_url; GET /account/balance data.balance). Settings: "Tripo
  key (3D)" (`tripoKey`); the panel's "Tripo 3D: On / Off" button (`tripoOn`, green on) next to "Include the current
  selection". opBuildingFromPhoto, after Gemini has read the sides and Leica has measured the width: Tripo on (or
  `engine: "tripo"` - "with tripo"; "without tripo" = "leica") sends every side Gemini placed, loads the GLB (kept in
  Models as "Tripo model <time>.glb"), turns it -90 deg about Z (Tripo faces +x; Leica's front is at low y), scales it
  to the measured width, stands it at (0, 0, 0), samples points; report with credits used / left. On with no key: Leica
  makes it and says so; asked by name while off: refused with how to switch on. `tripo_switch` {"on": bool}
  (localTripoAction: turn on / off, enable / disable, stop using, use from now on). Routes 642 of 642.
  **Not tested against Tripo itself** (no key yet): the harness's `LCM_TRIPO_FAKE_GLB=<glb>` stands in for Tripo's answer
  (Balance 1000); the orientation (+x forward) and "left" meaning the left as seen facing the front are from the docs,
  to check on the first real model. Also fixed: loadSettings set "Include the current selection" with its toggled()
  connected to saveSettings, which wrote the report name, chat style and Tripo key back as empty before they were read.
  Scan models are now named "<scan without .las> 3D model" (the user: "dun 3D model"), the scan kept in `lcmScan`.
- **31 Oct, a model of a scan from four pictures of it** ("i want my AI generate using las and i want that can take image
  front back right and left so after that using that image to generate 3D model"): `scan_views_model` /
  `opScanViewsModel`. The selected scan, its ground / noise / water (classes 2, 7, 18, 9) left out when classified, is
  turned to the building's own direction (the smallest rectangle round its points from above: convex hull edges tried,
  the long side along x; within 1 deg of the map axes kept on them) and drawn straight on from the front (-y), back,
  left (-x) and right by `ModelTools::ScanViews` (software: each point a 3 x 3 dot, nearest in front, gaps with 5+ of 8
  neighbours filled 3 times; the pixel at least 0.6 of the points' spacing - Round Tower's drone scan came out speckled
  at the dense scans' pixel). The four saved in Pictures ("<scan> - front ... .png" and a sheet "4 views from the scan"
  shown in the panel), put in `m_lastViews`, and opBuildingFromPhoto runs on them (`photo: views`, sides known, width
  and depth the scan's, `straight_on`: the walls' height from the front's proportions; `fit_box`: Tripo's model fitted to
  the scan's box on every axis; Tripo on with a key: Gemini is not asked). Then the group (`m_lastBuildingGroup`) is
  moved back onto the scan (its corner, turned back, the scan's global shift, `lcmScan`, LAS.projection) and the scan
  unselected (with it selected too, "save the model as obj" was refused). Tested with the real Gemini on Museum Sarawak
  (58.8 x 25.9 m, gable roof, 14 triangles, photos on all 4 walls; turned, it had been 61 x 45 m of map box), Round Tower
  and English Tea House; Tripo's path with the stand-in GLB on Round Tower. Routes 645 of 645. Settings also got
  "Tripo model" (H3.1 / v3.0 / v2.5) and "Tripo texture" (standard 30 / detailed 40 credits).
- **31 Oct, Tripo in the user's Leica, and Credits and tokens**:
  - **Tripo's regions**: the user's key was refused ("Tripo did not accept the key"): openapi.tripo3d.com is mainland
    China's server; the international one is openapi.tripo3d.ai (developers.tripo3d.ai). Keys work only in their own
    region (checked with the user's key, which they pasted: .ai/v3/account/balance 200, 10,280 credits; .com 401
    "Invalid API key"; the old api.tripo3d.ai/v2/openapi/user/balance 200 too). ccTripo now asks .ai first, the other
    when the key is refused (balance, and the first upload), and keeps the one that took it.
  - **Not waiting for four photos with Tripo on** (askForBuildingSides returns at once; Tripo makes every side), and
    the same picture pasted several times counts once there too ("3 of 4 photos" for one picture three times).
  - **Round only when it stands up**: Gemini called the wave-roofed chapel round, turned round it became a drum; a
    round plan now needs the outline at least 0.45 as high as wide (DUN 0.72, chapel 0.3).
  - **Credits and tokens** (the user's picture of PostTerra's window): `ccAiUsage.cpp/.h` counts every answer's tokens
    (Gemini usageMetadata, OpenAI / Anthropic usage; PictureAI::Call and onReplyFinished) per AI per day in the
    settings (qAniqAI/usage, two months kept), Tripo's jobs (kind, credits: balance before - after, else its price) and
    last balance, and a monthly token budget of the user's own. A "Credits" button beside Settings opens
    `creditsDialog` (Tripo: credits left, checked at, used this month, about how many models, Tripo on / off; the AI:
    tokens today, requests, this month, budget, next question about (last system + turns / 4), from the cache; the
    last Tripo jobs; Check again). "how many credits left" / "tokens today" = `credits` (the same in words).
    Routes 647 of 647.
  - **The first real Tripo model** (the user's go, 30 credits; their key in the harness's settings for the run, removed
    after): the international server requires `model` (it listed P1-20260311, P2-20260801, v2.5-20250123,
    v3.0-20250812, v3.1-20260211) - the first in Tripo::Models() (H3.1) is sent when none is chosen; P1 / P2 added to
    the list. The chapel photo: task 9baacc39-..., 30 credits (10,280 -> 10,250), a GLB of 1.4 M triangles (168 MB as
    OBJ); faces the front as expected (the walkway at -y after the -90 deg turn), 17.6 x 16.0 m, 6.9 m. Now
    `face_limit` 200,000. Picture: Documents\Leica Cloud Mapper\Tripo test - chapel 2026-10-31.png.
- **31 Oct, a model of a scan for SketchUp** (the boss on a DUN KMZ in SketchUp: "many geometry lines... cracking at
  the roof area, missing some part... extra unknown stuff at the ground area"; the user: "universal fix", "dont try
  dun only"): make_model `for: "sketchup"` ("make a 3d model for sketchup"). dun.las has no classes, so all of it - the
  plaza, trees, cars - went into the model. Now: the ground's height on a 1 m grid (class 2, else csfGround); the
  building's patches = cells something rises 2.5 m+ over, the biggest and those >= 15% of it, 1 m round them; under
  them every point is kept (a first version took the CSF ground away everywhere and Central Police Station's raised
  base went with it: a crack right through its ground floor), outside them the points within 0.5 m of the ground go;
  trees, noise and water by class when there are classes. The model is built from those (a clone, `building_only`)
  with holes up to 900 m2 / 30 m closed (`BuildOptions::holeArea / holeSpan`, FillSmallHoles to 30 m), loose pieces
  under 1% dropped, at most 150,000 triangles (texture). The report tells how to Soften/Smooth Edges in SketchUp (the
  triangle lines). Measured (scratchpad obj_check.py: open edges, pieces, flat ground near the bottom), normal ->
  SketchUp: Museum Sarawak 397k -> 150k triangles, flat ground 644 -> 332 m2; Steamship 360k -> 150k, 5 pieces -> 1;
  Police Station 519k -> 150k, one piece, no crack; Natural History Museum, Kuching District Office 150k, 1-2 pieces.
  The scan is unselected after it (save as obj / kmz takes the model). Routes 649 of 649.
- **28 Oct, "do everything"** (the list of 10 the user was given, all done):
  - Tool search: everyday words beside each tool (`everydayWords`: cut, measure, slice, dem...), the last 5 tools used
    when the box is clicked empty (`qAniqAI/recentTools`, `showRecent`).
  - Cut out this area: more buildings into the same cut ("Add this building to the cut" while the card is open; the
    op takes "polygons" + "tops"); "Save it as..." (LAS/LAZ/E57 or OBJ/PLY/GLB: the cut, then the save op on the part
    kept, `lastCutPartID`); "Keep the outline" (keep "outline": closed polylines at the roofs, map coordinates, area in
    their names); Keep inside frames the view on the areas' box (Zoom all took a box made far bigger by stray points).
  - Leica's "Picking acceleration" question set to Always at start-up while it is still "ask" (ccGui display params).
    The LAS open box and the Global shift box are in Leica's main program (qCC): not changed.
  - Quick buttons and the search's AI jobs log as "button" in AI prompts.csv (`s_promptFromButton`): not "typed" in the
    panel, the PDF ("and N button clicks") and prompt_count.py.
  - 34 everyday wordings that went to Gemini now run their jobs (`localCasualAction`, the last local try; "how much
    material" also before the asks-to-be-told rule): routes 625 of 625, casual2 145 of 145 local. New op **snapshot**
    (pictures of the view, or "views": 4 for front/back/left/right, PNG in Documents\Leica Cloud Mapper\Pictures); open
    by a file name or kind (Downloads, Documents, Desktop, one folder down) or File > Open when nothing is named.
  - Outlines 6h: a rectangle with all four corners within 3 m, 90 %+ filled, dents under 2.5 m / 8 % of the short side
    is the rectangle (kch building 7: 13 corners -> 4; building 13 too). Bench on the 5 public scans unchanged; the DUN
    unchanged. "building outlines, keep the dents" keeps them.
  - Remove the trees: planted beds on buildings (`m_planter` in ccTerrainTools: colour scans, scattered cubes on building
    cells 80 %+ green, standing 10 cm+ in height, 4+ touching; a point only when more green than blue - a podium pool is
    cyan). kch: +787 points (the hedge strip along the car park, a bush, a crown over a roof edge), DUN +105 (planter
    shrubs). Hedge points the rule is not sure of stay with the building.
  - Installer for another PC: `docs/dev/installer/LeicaCloudMapper.iss` (Inno Setup 7): the installed folder + the VC++
    runtime, 77 MB, to Documents\Leica Cloud Mapper\Installer. No key, settings or scans in it.
- **28 Oct, the tidier window** ("now build it": the user's styles 6 + 7 + 8, seen as pictures first) - `ccLeicaShell`
  (qAniqAI plugin only, made with the panel in `qAniqAI::getActions`):
  - **Simple / Expert** at the right of the menu bar: Simple shows one toolbar "Leica: everyday tools" (Open, Save, Undo,
    top / iso / zoom all, Segment, Point picking, the AI), Expert the toolbars shown before (`qAniqAI/expertToolbars`;
    the mode in `qAniqAI/expertMode`, Simple the first time). The everyday toolbar greys with the menus while a tool runs.
  - **Tool search** beside it: every menu entry (by any word of its name or its menu path) and the 12 quick jobs;
    Enter runs the one entry that fits, else asks the AI.
  - **Right-click in the 3D view** (a click, not a drag - a right drag still pans; not while a tool runs): Zoom here,
    Top view, **Cut out this area**, **Cut out by hand** (Leica's own Segment tool, the scan right-clicked selected),
    Measure, Outline the buildings, Ask the AI about this. "Cut out this area" finds the roof under the mouse (flat cells
    2 m+ above the ground, steps under 2.5 m; the grid 50 m round the click, 100 / 200 m when the roof runs off it),
    outlines it with `BuildingOutlines::Extract` (square, smoothing 2; over 40 corners: its hull), draws it red in the
    view and shows a card: Found, Size, Area, Height + Measure first (point picking, the card back when it closes),
    Keep inside, Keep outside, Bigger area (+2 m), Cancel. On the ground: a 20 m square. The cut is the AI op
    **`cut_area`** (`opCutArea`: entity, polygon, keep): kept part shown, the other hidden, the original hidden -
    undoable; a model is cut by whole triangles (textures kept). Leica's mesh copy clears the vertices' selection after
    each copy, so the selection is made again for the second part (the first version wrote into the cleared list).
  - Harness `--cut-area X,Y,Z [inside|outside]` (the scan's own coordinates). kch_cbd_1: 3 clicks on the long block give
    the same 6-corner outline (2,785 m2), 4 other buildings and the ground right; cut + Undo + Redo on it and on the
    textured model.obj (481,878 + 464,547 of 950,390 triangles). Routes 591 of 591.
  - The AI panel's **quick-job buttons** are on (style 1, chips with pictures drawn by `quickIcon`).
  - Found while recording Test 30 (the first video of it) and fixed: the 3D view filling the window put its own buttons
    in the menu bar's right corner, in place of the search and the switch (now beside them, `m_cornerRow`); the search
    looked in the menus only - Top View and the other views are only on a toolbar (toolbars searched too; harness
    `--test-search` with a Leica-like menu and toolbar in `--window`); Leica takes a new selection in through a queued
    signal, so "Cut out by hand" started the Segment tool before the scan was selected (`selectOnly( entity, then )`
    waits for it); "Zoom here" zooms 3x from the view, not to a fixed 40 m; a model in units of its own (the user's
    model.obj, 1 unit across) got a 20 m square over all of it - sizes scale to it under 20 units (`m_unit`).
- **28 Oct, Undo / Redo of a cut 3D model** (commit 171da001): Segment on a mesh cuts it in place; the record keeps a
  copy of the mesh and swaps it back (`MeshCopy` / `MeshSwap`), harness `--test-mesh-cut`.
- **28 Oct, "improve everything inside my AI Leica"** (20-scan test with 16 jobs, 320 runs: 0 crashes, Undo 320 of
  320; scratchpad run20.py = debug20.py + remove the trees, footprints, roof truss, 3D model):
  - **Outlines that went wrong on kch_cbd_1** (the 24 Oct list): the stepped tower (7) no longer goes back to an octagon
    - 6d pulls back the one wall that runs over a neighbour (`pullWallBack`, overlap under 8 % of the building, at most
    2 m deep) instead of the whole squared outline; a shape set aside later as not square is no neighbour (a 28 m2 one
    did that to the 800 m2 block). 6b's envelope is not taken on a dense scan from above (cells under 0.5 m) when it
    leaves out over 5 % of the roof as scanned: building 2's skewed shape, the hall's rectangle over its stepped roof,
    building 1's wing. A not-square shape with 15 %+ of its top green is traced again without its green cells
    (`retraceWithoutGreen`): building 18 lost the trees (727 -> 566 m2, squared). Scores against class 6 unchanged.
  - **Tall green crowns** (SAMPLE_DATA_DSM_DTM: 3 "buildings" 25-31 m high since the 26 Oct tree test) are set aside:
    slender and 50 %+ of the top green.
  - **More ways of asking** (casual, misspelt, Malay - 162 tried, 156 now; 120 added to routes.txt, 591 of 591):
    "make a section", "buat keratan"; "zoom in" / "zoom out" (new: 4 wheel notches), "reset view", "show in rgb";
    "make it 3d", "make a model", "buat model 3d" (the scan, not the photo job); "batal"; "separate ground", "ground
    vegetation"; "create dsm", "digital surface model", "make tif". Left to the AI: "cross section" / "profile" alone
    (the cross section tool), "cut a slice" (no height), "export geotiff" (saves the heights, which is right).
  - **Plain words when nothing is found** (no "90 roof cells, 20 rough cells"): open ground / a forest / how much m2.
  - **The DSM to DTM plugin links again** (27 Oct, `LcmAiSources.cmake`): one source list for both plugins.
- **Remove the trees: the ways of asking** (27 Oct, "try fixing removing trees prompts"): 39 of 95 wordings went to the
  AI or nowhere - the user's own "removinmg trees", "removing trees", "tree removal", "erase / hide / cut / clean up /
  take away the trees", "no trees", "i dont want trees", "remove the plants / greenery", "just the trees", "find the
  trees", "hapus pokok", "keluarkan pokok", "buang tumbuhan", "some trees are still there". localTreesAction now takes
  remove in any spelling (r[ae]?m[oe]?v\w*) and those words; "count the trees" / "colour the trees" stay with the AI.
  "undo remove trees", "put the trees back", "bring back the trees" undo (isTreesBackRequest) - only when the last
  change (view moves since skipped, taken back with it) is the tree removal; it ran the removal again before. Routes
  471 of 471. The result itself (kch_cbd_1): what is left green is lawns on slopes, green roofs, the pool and greenish
  facades - right to keep.
- **Remove the trees: buildings kept** (26 Oct, "can you fix the removing trees"): on a building cell a green point
  was a tree by its colour alone - a drone scan's greenish sheen took walls, parapets, arcade edges, pool shelters and
  covered walkways under the trees (kch_cbd_1 104,000 points, DUN 139,000, Sample-Layout's facades 1,000,000). Now
  (`Classifier::classify`, ccTerrainTools.cpp) a green point on a building cell is a tree only when its cube is
  crown-shaped (m_leafy) or its column holds 3+ crown cubes. Real trees unchanged (Zurich 95.5 % of medium/high veg
  taken, house site 99 %, as before); kch outlines 22 -> 23 buildings. Not done: hedges in planters on a podium or roof
  (building cells) stay.
- **Long jobs no longer slowed by the step panel** (commit 817c344f): each stage of a running job rebuilt every card of
  the day - 0.3 s a stage after 240 steps. Now only the running card. kch "divide by floor" 97 -> 25 s.
- **Floor plan on a room with two floor heights** (Sample-Filterbytime): main floor -0.96 m again (findLevelFloors).
- Found, not fixed yet (kch_cbd_1 outlines against the roofs, `scratchpad roof\kch_a/b/c.png`): building 2 a skewed
  4-sided shape off its true edge; 17 a rectangle over a stepped roof (envelope); 18 takes in the tree crowns beside
  it; 19 a long slant where a tree hangs over a corner; the DUN's golden roof is not outlined as its own level (the
  height split joins it to the podium through the louvred ring - the roof lines show its edge as steps).

## 23 Oct 2026: KMZ export for Google Earth ("can you add kmz export inside my leica")

- **KmzWriter** (ccGdbWriter.h / .cpp, through the delay-loaded GDAL: OSR to WGS 84 longitude / latitude, the KML zipped
  with `/vsizip/` as doc.kml; a .kml path writes the KML itself). Buildings: a 3D block each (extruded, relativeToGround,
  at the measured height; courtyards as inner rings; height, area, perimeter, storeys, floor area as ExtendedData), plus
  a "Footprints" folder (off at first, draped). Lines (contours, sections, outlines from a DXF): draped LineStrings /
  polygons. Leica red blocks with white edges, yellow lines.
- **Where it is on Earth** (`crsOf`): the epsg asked for ("save as kmz, epsg 2154", "utm 49n"), else the object's or its
  parents' "LCM.epsg" / LAS WKT record, else the **GeoTIFF keys of the LAS / LAZ file** it was opened from
  (`epsgInLasFile`, keys 3072 / 2048 - Leica's LAS reader keeps only WKT records; kch_cbd_1.las says EPSG 32649 in its
  keys), else the scan in the DB that covers it. Without any: a plain error naming "epsg 32649" (UTM 49N, Kuching); in
  File > Save a box asks for the EPSG code (the last one given is offered). **GDB now gets the same**: kch_cbd_1's GDB
  had no coordinate system, it now says WGS 84 / UTM zone 49N (EPSG:32649).
- Where: building_outlines save_as "kmz" / "kml" ("building outlines for google earth", "... and save as kmz", with gdb
  and others); dsm_to_dtm save_as "kmz" (the contour lines, every metre unless given: "contours every 1 m for google
  earth"); the save job and **File > Save As "Google Earth KMZ (*.kmz)"** (`KmzFilter`, registered with the GLB filter)
  for selected lines and groups - an outline named "Building N (A m², H m high)" becomes a block H high, its true edge, 3D
  frame and roof lines are left out. A selected group is saved as it is (not resolved to its clouds). "And save as kmz"
  after the outlines makes them again with the KMZ (the follow-up rule for drawing jobs). A file's group name no longer
  carries its folder into the suggested file name.
- Checked: kch_cbd_1 - 22 buildings at 110.3435-110.3461 E, 1.5554-1.5575 N, laid over the scan turned to longitude /
  latitude by an independent UTM formula: every outline on its building (`Documents\Leica Cloud Mapper\Test results\KMZ
  - Kuching`); 154 contour lines; the hilly public scan placed from its own NAD83(CSRS) / MTM; the IGN tile (no CRS in
  the copy) refused plainly, then placed in Lambert-93 with "epsg 2154". Routes 435 of 435 (a contour interval broken on
  the way - an else moved off its if - caught by routing the wordings by hand).

## 23 Oct 2026: accuracy measured and raised ("make it 90% accurate")

- **Building sizes measured on the photos** (photo to 3D, commit 81123eec): Gemini points at each wall's corners, the
  door and the top of the roof; Leica measures (storeys checked against a 2.1 m door, width and depth from each wall's
  proportions in its straightened photo, the roof from its top over the walls, a hip roof kept to 35 degrees). Three
  test buildings of known size, four photos each, live: about 95% (was about 78%).
- **Roof edges where they really are** (`SnapToWalls` with `edgeSpacing`, the outlines' step 6f): the edge went at the
  second outermost point of each half metre plus half the point spacing. Measured on real roofs cut along known lines
  (scratchpad edge_calib.py, 288 cuts on the five public scans with a building class) that put it 30 cm inside on a
  0.4 m scan (Autzen), 12 cm on IGN: small buildings a quarter too small. The second point out lies 1.5 spacing^2 / 0.5 m
  inside the edge on average (within 4 cm on all five), so the edge goes that far beyond it (at most 1.5 spacings).
  Outline check (outline_check.py, now with SPLIT: a group of joined buildings, or one with roofs at different heights,
  outlined in parts and scored on all of them): 77 buildings, OK 68 + split 2 = 91% (was 63 + 3 = 86%), rough 3 (was
  7), poor 2, missed 2, false 0; Autzen median IoU 0.89 -> 0.92. Every building that changed got better. Left: a
  20 m2 shed under the size limit, a thin strip and a building cut by the tile edge (both small), a 32 m2 L in Zurich.
- **Classify, scored against the makers' classes** (scratchpad cls_bench.ps1 + cls_score.py: the classes wiped,
  "classify the points and save as las", every point compared with the file's ground / vegetation / building):
  - **Ground on hills and under forest**: a point under the ground model with nothing within 0.5 m above it in 3 x 3 m
    was low noise (7). Where the ground was seen thinly (one ground point in 10 m2: a forest, a hillside) half the ground
    points lie just under the model with only branches around: a third of the ground went to noise. Now a low point
    must also be 0.5 m or more under the model (classify and "remove / mark the noise", `opCleanNoise`). Ground found:
    hilly terrain 67.5% -> 98.3%, forest megaplot 71.1% -> 99.8%, conifer forest 96.4% -> 100%, fractal 98.7 -> 99.1%.
  - **Reflections far below the ground** (`deepNoiseMask`, already kept out of the ground model) came out as ground
    (Zurich: 205 points 2-43 m under it, under glass roofs): now low noise in classify and in the noise job. Zurich's
    own noise class found: 91 -> 249 of 579 (the rest lie on the ground: the maker's own reasons); 2 ground points
    marked wrongly.
  - **Low roofs** (covered walkways, porches, annexes 2-2.5 m high: IGN's buildings had 7% of their points as
    "other"): the buildings are found again from 2 m (a second `Classifier`, add() and finish() only) and
    `Classifier::takeLowRoofs` adds those where the 2.5 m ones have none, each a shape of its own for the canopy test.
    From 2 m alone a house under a tree joined the tree's lowest branches and became a tree (IGN toy: 6.6% of its
    building to vegetation); together: IGN buildings 91.5% -> 98.0% found, IGN toy 92.3 -> 94.8%, steep house 80.9 ->
    86.0%, Zurich 95.7 -> 95.5%. Not with a building_min_height given or on a cloud with no ground (0.5 m there).
    The report counts only the low ones standing apart (kch_cbd_1: 36 -> 40 buildings, a canopy against a building is
    part of it). The 2 m pass costs one more add() per point (kch_cbd_1, 10.9 M points: classify 18.6 s).
    "Remove the trees" (treescore2.py on the wiped scans, this morning's build against this one): buildings taken
    with the trees IGN toy 4.3 -> 4.1%, IGN buildings 1.3 -> 0.8%, the rest the same.
  - Now (overall, of the points the file calls ground / vegetation / building): IGN toy 99.0%, IGN buildings 99.0%,
    Zurich 92.4% (its grass at 10 cm is ground for the AI: 12% of its "vegetation"), steep house 95.1% (a deck and a
    round tank the file calls building), fractal 99.3%, the forests and the hill 98.3-100%.
- **"Mark the noise and save as las"** (and "mark the points below the ground ...", "remove points below the ground
  ...", "remove the outliers and save as laz") only saved: `namesJob` did not know those words, so the save job took
  the request. Now the noise job runs and saves. "Mark the low points" goes to it (it went to Gemini). Routes 421 of 421.
- **Follow-ups after a built-in example**: a request matching one of the plugin's own examples word for word ("get the
  building outlines", the most used) ran without being remembered, so "include the windows also" after it went to
  Gemini. Now remembered like any request run here. **"Include roof also"** (the user, 21 Oct, after "do outline for me
  includes window, and poles"; it changed nothing, so it went to Gemini): after a flat outline the outline is made again
  in 3D (all sides, the roof lines on top); after a 3D one a local answer says where the roof is (the frame's top, the
  "roof lines" groups, none on a flat roof or one not seen from above). Harness: outlines, "include the windows also",
  "include roof also" (both), "and save it as dxf".
- **Two-step conversations** (the harness, a job then a follow-up, on the IGN toy tile; 12 pairs, all right now):
  - "get the building outlines" then "and save as dxf" saved the **scan's 116,147 points** as a DXF (the scan stays
    selected after the outlines); "and save as shp" was taken for footprint lines from the walls ("no walls found").
    After a job that draws or maps (outlines, sections, floor plan, DTM, terrain maps, rasters, compare, volume) a request
    that only saves in a drawing / picture / grid format is now that job made again with its own file (`savableAs`, the
    check opSave makes, also catches "and save as png" after a hillshade: "cannot be saved as PNG"). After "remove the
    trees", "and save it as las" still saves the cloud it left.
  - "make a dtm" then "with contours every 1 m" ran on the DTM just made ("is already a DTM"): a DTM made here now
    carries its cloud's id (`LCM.dtmSourceId`) and contours asked of it are made from that cloud.
  - Harness: `--save-dir` presses Save / Apply / OK on any format's options (the LAZ options waited for ever).
  - **Contour lines as DXF**: the DTM job could not write them (a DXF after "make contours" saved the DTM's grid
    points). save_as "dxf" on dsm_to_dtm now writes each grid's contour group as a DXF (3D polylines at their heights,
    real coordinates; 1 m contours when no spacing is given): "contours every 1 m for autocad", "make contours every 2 m
    and save as dxf", "make a dtm" then "and save as dxf".
  - "simpan laz", "save tif", "and export it dxf" (a save with the format right after the verb) went to Gemini; "buang
    semua pokok dan simpan laz" removed the trees without saving (`cloudSaveFormatIn` takes "... simpan laz" at the end);
    "klasifikasi dan simpan laz" and the DTM wordings take "simpan". Routes 426 of 426.
  - "mark the noise and save as las" saved "x.las.las" (a cloud changed in place keeps its file's name, and the save
    added the extension again): the known extension is taken off first, as opSave does.
  - Before / after pictures of the day's fixes (this morning's build against now, the same requests on the same scans):
    `Documents\Leica Cloud Mapper\Test results\What was fixed - 23 Oct 2026`.

## 20 Oct 2026: the 20-scan test again, and what it and the videos found

- The 20-scan test (`debug20.py`, 240 runs) on the installed build: 0 crashes, Undo 240 of 240, all jobs 4.2x faster than
  on 17 Oct (5,292 s > 1,262 s: the step report fix of 19 Oct); the only changed results are the five "divide the building
  by floor" on scans with no building (now "no building found", the 17 Oct fix). Workbook with a "Compared with 17 Oct"
  sheet: `Documents\Leica Cloud Mapper\Test results\Leica AI test - 20 scans - 2026-10-20.xlsx` (make_excel.py needs
  Anaconda's Python, which has openpyxl; scratchpad excel_compare.py adds the comparison).
- 80 everyday requests never tested before: 75 understood without Gemini, 80 after five new wordings (trees "gone", "sort
  the points into ground, trees and buildings", "light 3d model for ...", "the buildings as gdb", "look from the front");
  added to routes.txt (356 of 356).
- **After a job that hides the selected cloud and shows one new cloud, that cloud is selected** (runPending): "colour by
  height" after "remove the trees" coloured the hidden original. **Colour by height calls colorsHaveChanged()**: a cloud
  already drawn kept its old colours on the graphics card. Both found recording the report videos (Test 18, 19).
- Videos: Leica and the AI panel placed side by side (scratchpad rec_setup.ps1: SetWindowPos) so "3d view" fits the scan
  where it can be seen; prompts typed by the recording are logged as Where = "video" (LCM_PROMPT_SOURCE), not "app".
  The PowerShell mouse_event no longer reached Leica's 3D view on 20 Oct (computer-use clicks and scrolls did).
- **3D models without holes** ("make its looks perfect"): the model's shape was already good (straight walls, flat roofs);
  what showed were holes where the scanner saw nothing (465 under 8 m across in a 110 m square of kch_cbd_1: a tree's
  crown, ground under it, bits of wall) and loose specks. `ModelTools::FillSmallHoles` (after the colours, before the
  simplification) closes every loop of open edges up to 8 m across: rings drawn in from the edge to its middle, heights
  relaxed into a smooth surface, colours blended from the edge (ear clipping when the edge cannot all be seen from its
  middle; left open where two holes touch or the loop is a slit). TrimToScan also keeps the surface's own patch over
  holes up to 10 m2 (`restoreSmallHoles`; on a one-piece build it found none - the trimmed parts join the big outer
  sheet - so the fill does the work). Specks: pieces under max(100, min(3000, triangles / 2000)) triangles dropped
  (was 100). Same detail before / after on the hotel square: 465 > 8 small holes, 2-4 s more per model, the fit to the
  scan unchanged (97% within 2 cm). The report says "N small holes closed (up to 8 m across)". Before / after picture:
  `Documents\Leica Cloud Mapper\Test results\3D model - holes closed (kch_cbd_1) - 2026-10-20.png`. Scratchpad tools:
  render_mesh.py (a PLY drawn as the eye sees it, shade-only option), holes.py / holes_view.py (holes counted / marked),
  crop_las.py (a square of a LAS).
  Note: with little free memory (another program using 3 GB) the model is built coarser (fewer thinned points) - compare
  models only at the same "built from N points".
- **The AI panel docks on the right of Leica's window** (qAniqAI::doAction, QDockWidget "LeicaAIDock", 470 px): the 3D view
  makes room for it instead of the panel covering the scan. It can be pulled out to float and closed with its X; the
  AI button brings it back. Escape no longer hides the panel inside its dock (ccAniqAIDlg::reject). Harness
  `--window <png>`: a stand-in main window, the button pressed twice, the docks and sizes printed (1 dock, the panel
  open after Escape, view 1124 of 1600 px). Scratchpad rec_setup.ps1 now fills the screen with Leica when the panel is
  docked, and sets today's steps file aside (restore_steps.ps1 puts it back) instead of deleting it.
- **Bug hunt (20 Oct, "find bugs in my AI")** - two code reviews (agents) and tricky / unit requests through the
  harness; every finding checked on a real run before fixing:
  - sizes in cm / mm / "half a metre" were lost or wrong ("contours every 50cm" = 1 m, "dtm with 25cm cells" no size):
    `sizesInMetres` turns them into metres before the matchers read the request; "buildings taller than 5m" kept its 5 m;
  - the typing-slip fixer changed real words ("move it back to the original position" > "origin" > move_to_origin;
    isolate, build, selection...): a word Windows' English spell checker accepts is never changed (`ccSpellCheck`);
  - follow-ups: a question ("and why did it take so long?") re-ran the last job; "same but 10%" kept 50% and ran on the
    result; now a follow-up must change the job, a new amount replaces the old one, it runs on the cloud the job before
    used, and Clear / a request that is not recognised here forget it;
  - several jobs in one request ("remove the trees then classify") ran the first only: now each in turn
    (`m_queuedRequests`, `runNextQueued`), each its own step and Undo; a failed one stops the rest;
  - "keep the buildings and the trees" / "remove everything except the trees and buildings" kept the trees only or took
    them out: now filter_by_value 3, 4, 5, 6 (works on unclassified scans too);
  - the panel style (Settings > Style) never applied in Leica: its rules named the panel "LeicaAIPanel", renamed
    "LeicaAIAssistant" at start - now they match the class; the DSM to DTM menu showed nothing once the dock was closed
    (`showDocked`, used by the AI button and the menu); a step card stopped updating after 60 stages;
  - 3D models: the edge round a whole small open piece (a flat shed roof) was "filled" with a flickering second surface
    - skipped now (the middle of a hole is open); tiles no longer count the holes in their shared margins twice; out of
    memory while painting a light model's texture no longer throws the finished model away;
  - remove the trees: the file's low vegetation where the shape test sees ground (lawns) stays; with a height ("above
    10 m") the file's classes are not taken; the building columns' key no longer overflows past 4.2 M cubes; the
    selection swap after a job touches only the cloud the job hid.
- **The textured 3D model in a GDB** (user: "improve gdb and can load texture gdb texture"; chose the 3D model, made via
  ArcGIS Pro). A GDB keeps a texture only in ArcGIS's textured multipatch, which GDAL cannot write and ArcGIS Pro is not on
  this PC, so `writeModelForArcGis` saves, where the user picks the .gdb: the model as OBJ + MTL + texture (real-world
  coordinates; CloudCompare's OBJ for the light textured model, writeColouredObj for a model coloured per point), a .prj
  (the scan's WKT), `<name>_to_arcgis.py` (arcpy: CreateFileGDB when missing, Import3DFiles into layer model_3d, the EPSG
  or .prj) and `<name> - make the GDB in ArcGIS Pro.bat` (finds ArcGIS Pro's propy.bat in the registry; a double-click).
  Picking the outlines' .gdb adds the model to it. "make a 3d model and save as gdb" makes the light textured model (as
  for the web); "save the model as gdb" / "export the 3d model to a file geodatabase" / "save as gdb" with a model
  selected save the selected one. "epsg 2154" / "utm 49n" in the request set the coordinate system (LAS files with GeoTIFF
  keys and no WKT have none ArcGIS can read - the report says so) and the model keeps it for the next save. Tested on
  09_IGN_LidarHD_toy_tile: 150,000 triangles, a 4096 texture; the OBJ reloads with its texture. NOT tested in ArcGIS Pro
  (not on this PC): the user runs the .bat there. The examples text (BUILTIN_TEACHING) is now two raw strings - MSVC
  takes at most about 16 KB in one (C2026).
- **Pictures in the AI panel (21 Oct)**: an Image button under Send, pictures dragged onto the panel or pasted with Ctrl+V
  (a screenshot, or picture files copied in Explorer); thumbnails above the typing box with a x each. On Send: a photo,
  sketch, plan or screenshot goes to Gemini as inline_data (JPEG, at most 1,600 px, after the text; the history keeps
  its name only), and the system prompt says what to do with pictures; a DSM / DTM GeoTIFF or ASC grid is opened by
  Leica itself (open_raster, no key needed) when it is all that was attached or the request says open / show / 3d.
  No key: the answer says the key is needed (and that a GeoTIFF opens without it). The pictures are kept in
  Documents\Leica Cloud Mapper\AI runs\pictures and shown on the answer's step card (StepReport::View::pictures);
  Gemini's words on the cards lose their markdown marks (withoutMarks - cards showed **stars**). Harness: --attach
  <file>; LCM_HARNESS_REQUEST_FILE=<path> writes the Gemini request there instead of sending it (checked: text +
  inline_data image/jpeg). Not covered by a real Gemini call (no key in the harness): the user tries it in Leica.
  Qt in the installed app reads PNG, JPEG, BMP and GIF (no TIFF plugin): an RGB GeoTIFF orthophoto shows as a "GeoTIFF"
  tile and is not sent to Gemini.
- **Outline check (20-21 Oct)**: scratchpad outline_check.py scores every building against the file's class 6 (OK / rough
  / poor / merged / missed / false, IoU, edge distance) and draws it numbered; outline_live.ps1 runs it scan by scan.
  It found the squaring step accepting a 28% area change (a 4,400 m2 complex lost a 1,200 m2 wing): squaringTolerance
  30% small houses -> 10% from 1,000 m2 (commit db6d0d72). Still to do: the rest of the scans (Autzen, Toronto, Sample
  tile, France rural, Sample-Layout against the boss's 16 references - 12/16 found before the fix, kch_cbd_1/2,
  BUILDING_ROOF_3D) and the subsample study (subsample_live.ps1: kch files at full, 10, 15, 20, 30, 50, 100 cm spacing;
  roofs, walls, windows, doors, poles found at each - the user asked which spacing still finds all of them).
- **Roof outlines: stars, podiums, classified scans (21 Oct)** - the user's eight-pointed star tower came out as an octagon
  ("improve the roof outline"; the user then asked not to use their scan again, so everything after that was found and
  checked on made-up scans: scratchpad make_star.py / make_stars.py - stars of 6 to 16 m, a star half on a podium,
  turned rectangles, an L; classified, unclassified, 0.3 and 0.7 m spacing). Four places drew a star as an octagon or a
  box; each now checks that the outline keeps the building's **walls** (`LostWalls`: the long straight runs, 3 m or
  more, of the edge in straight runs - each needs a side within 0.75-1 m and 15 deg along its middle):
  - squaring (`shapeChanged`): rejected only when the squared outline is off by more than the size allows AND a third of
    the walls it could have drawn (square or at 45 deg) are lost. The first version (area of difference alone) cost
    Sample-Layout's 1,186 m2 block its squared corners (0.877 -> 0.855, corners 5 -> 2); a version on lost corners did
    too (a drone scan's ragged edge has 24 sharp corners); on walls it is back at 0.877, 5/20.
  - own shapes (`fitOwnShape`, step 6a): the fewest straight sides within 2 m picked the octagon (2 m was set for the
    ring of cone roofs; scalloped edges have no long walls and are still cut through). Now the fewest sides that lose at
    most 20 % of the walls; none: the edge in straight runs. Test stars: 8-12 -> 16 corners.
  - envelopes (6b): only round buildings that were squared (the envelope is a convex hull, it never goes into a notch);
    rejected when it takes in over 3 % of another building's roof or leaves out over 25 % of its own (`RingOverLabels`;
    Sample-Layout's awnings: up to 18 % - the first limit, 8 %, threw out good envelopes).
  - overlaps (6d): the outline that covers a neighbour now goes to its own straight-sided shape, not the traced edge
    (the test podium: 395 corners -> 12). Sparse rectangles (6c, `RectangulateSmall`): not when the rectangle loses
    a third of the walls (the sparse test star became a box 34 % too big).
  - classified scans from above (class 6) never had a ground model, so step 6f (sides onto the roof's edge points)
    never ran and every side stayed where the metre grid put it (up to a metre off). Now a ground model from class 2,
    for 6f only (`roofEdgeGround`; the other steps still see haveDtm false).
  Results, old (20 Oct) -> new: IGN 09 0.87 -> 0.89, IGN 10 0.91 -> 0.92, Zurich 0.90 -> 0.91 (median 0.85 -> 0.89),
  single house 0.88 -> 0.87, Autzen OK 34 -> 36 (median 0.85 -> 0.87; the few "worse" sheds are drawn on their
  outermost roof points now - outline_check's truth is padded by its gap closing), Toronto straight walls where 6d had
  left traced edges, Sample-Layout 0.877 / 5 of 20 corners (unchanged). Routes: 233 of 234 (as on 20 Oct: "convert to
  las" goes to save as LAS). Scripts: run_set.ps1 (Sample-Layout + the made-up scenes), regress.ps1 (public scans, old
  and new build side by side), shape_dump.py, zoom_pair.py.
- **Own shapes on the roof's points: small stars (21 Oct)** - after the entry above, the test stars of 12 and 16 m were
  still a square and an octagon. Not only the smoothing: at 0.4 m cells (two points a cell) the grid itself puts the
  edge up to a cell outside the roof, the opening cuts the points and the closing fills the notches - the 12 m star's
  notches (1 m deep) came out half as deep, and no fit could get them back. `fitOwnShape` (6a, also 6d) now fits on
  `Building::traced` (new: the traced cells' midpoint ring) moved every half metre onto the outermost roof points
  (`BuildingOutlines::EdgeOnPoints`, new; points within a metre of every building's edge, its own cells and empty ones
  next to them, above halfway up with a ground model, gathered once by `gatherEdgePoints`; 0.7 m spacing or less, as
  6f; two half metres crossing over at a notch: the median move of five). With that edge only (else the smooth line
  and the rules as before - Madison's sparse buildings took on staircases and zigzags without that limit): walls from a
  sixth of the size (2-3 m, `LostWalls` `shortest`), the fit within a fifteenth of the size (0.75-2 m: within 2 m the
  IGN 10 tile's small odd roofs came out as triangles) and, under 24 m across when no lambda >= 3 keeps the walls, a
  fine pass (lambda 1.5 to 0.2) judged on the long sides of the closest fit (a notch's cost goes with size cubed).
  Results (made-up scans, old -> new): stars.las 12 m 4 -> 15 corners (no roof point within 0.37 m of the 16th),
  16 m 8 -> 16, 24 m 14 -> 16; three more seeds of make_stars (21, 31, 41): every star 16/16 (old 12 m 4-6, 16 m 8);
  unclassified stars: podium star 12 -> 16; segmented cut-outs (seg_cut.py, no ground but a 2 m ring): 40 m tower 5 ->
  16/16 unclassified, 12 m 6 -> 16, 16 m 14 -> 16. Sample-Layout 0.877 / 5 of 20 (unchanged). Public scans: IGN 09,
  IGN 10, Zurich unchanged, single house 0.87 -> 0.88, Autzen OK 36 -> 37. The user's Downloads files (with their
  go-ahead, local only; none has class 6, judged by eye): Madison, 1PercentOnly, BUILDING_ROOF_3D unchanged, kch_cbd_1/2
  5 outlines and kch_cbd.1 7 slightly changed (the star tower 59 -> 63 corners on its edge). Seen, not fixed: a podium
  seen only in a tower's notches is never outlined (eight slivers under min area); sparse scans (0.7 m) keep the old
  fit; kch_cbd.1 Building 21 runs 5 m past the scan's end; stars.las' squared rectangle and L have stubs and tabs.
  Scripts (side session's scratchpad): run_stars.ps1, star_check.py, regress.ps1, downloads.ps1, seg_cut.py,
  make_stars_seed.py.
- **Squared outlines: stubs and tabs from the metre grid (21 Oct)** - the made-up 30 x 18 m rectangle came out with a
  13 x 2 m stub on one side (8 corners, +6 %) and the L with two tabs and a side 1.2 m out (12 corners, +11 %), with no
  roof under either. `regularize` counted the 0.4 m cells onto its metre grid by their centres: 4, 6 or 9 to a metre
  (shares up to 144 %), so along an edge the pattern, not the roof, decided which cells were half covered. Now two ways,
  the better kept (`Extract`): as before, and "aligned" - each cell counted by area (4 x 4 parts) on a raster a tenth of
  a step fine (an integral image, at most 4 million cells: coarser steps for a huge building), the grid slid by tenths to
  where the fewest cells are half covered. The aligned one is tried only when the old one squared the building (so which
  shapes are buildings does not change: tried alone, Madison's sparse tile gained five doubtful ones) and kept when it
  passes the same checks and is closer to the traced edge (`ringMismatch`; alone, Sample-Layout's ragged 1,186 m2 block
  came out 13 % small and lost its corners). Results: rectangle 4 corners 529 m2 (true 540), L 6 corners; Sample-Layout
  0.877 / 5 of 20 (unchanged); Autzen OK 36 -> 42, rough 12 -> 7, poor 1 -> 0 (overall 0.94 -> 0.95), single house
  0.88 -> 0.90, IGN 09 OK 5 -> 6, IGN 10 median 0.89 -> 0.90, Zurich unchanged; the user's files: same buildings,
  kch_cbd_1/2 9 and kch_cbd.1 17 outlines a little changed (judged by eye: equal or closer to the roofs), Madison
  unchanged. Still seen on kch_cbd.1: a raised road or walkway east of the star tower outlined as buildings 13/14/16/17,
  odd outlines along the scan's cut west edge (24-37).
- **Linked blocks split (21 Oct)** - kch_cbd_1 Building 17 was two 80 m blocks joined by a covered walkway 2 m wide,
  drawn as one 40-corner outline wrapped round both. `Extract` step 2b (`Params::splitNecks`, on in opBuildingOutlines
  for scans from above, "split_necks": false / "keep linked blocks together" to keep them): each building's cells taken
  in by 1.5 m; two or more cores of 100 m2 or more, and the cores grown back by 1.5 m 90 % of the building or more ->
  every cell to its nearest core, one building each (the link's halves are stubs squaring drops; report line "Split:").
  First version (cores of 25 m2, no 90 %, street scans too) cut Sample-Layout's ragged block in two and let a walled
  yard of trees, split from its neighbour, through as a building: 0.877 -> 0.555; with the limits it is 0.877.
  Results: kch_cbd_1/2 Building 17 -> two blocks (1,595 + 1,286 m2), the tower block's podium 4 -> 4 + 21; France rural:
  two pitched roofs joined at a corner -> one each; IGN 10's 4,400 m2 complex -> its two wings (0.931 -> 0.919 against
  the file's class 6, which counts the link: overall 0.92 -> 0.91); the rest of the public scans, Madison, kch_cbd.1,
  the made-up scenes unchanged.
- **Floor by floor with the furniture (22 Oct)** - the user, on TSS_Indoor_OutDoor.bin: "segmented floor by floor cut it
  one by one ... cut 1 and 2 floor and only ground floor left and then outline inside the building including chair ... do
  the same for floor 1 and 2". `opFloorPlan` now:
  - takes the floors of split_levels (`findLevelFloors`, the floors seen; `"floors": "surfaces"` for the old every-level-
    surface way): TSS 40.08 / 43.98 / 46.73 like "split into levels" (it drew 6 "floors" - a 1.25 m raised part and the roof
    among them); Office_TSS -0.24 / 3.66 / 6.91 (the roof's 10.21 and 11.81 gone; walls, doors, windows identical);
  - cuts each level's own points out of the scan ("Level k - its points": its floor to 2.5 m up - `see_in_height` - so the
    rooms show from above; `level_points: false` for none), shown with its plan, one level at a time;
  - outlines the furniture (`SurveyTools::FurnitureFinder`, `furniture: false` leaves it out): per 5 cm cell its 10 cm
    height bins; floor patches (smooth surfaces of 3 m2+ on 25 cm squares) give the floor under every spot (TSS: the
    corridor 15 cm up and the raised part were "furniture" the size of rooms); what stands 0.3-2.2 m tall, off the wall
    lines and not going on up, under a ceiling (a thin surface 2 m+ up over half of each metre square - not walls, not
    tree crowns), pulled apart where lumps touch narrowly (twice: 10 and 20 cm); no thin strips (sills), no sparse
    shapes, nothing reaching 2.05 m (plants), no 3 m2 lump over 1.3 m. Each piece its rectangle, named by a guess from
    size and height ("Chair 3 (0.55 x 0.50 m, 0.92 m high)"), DXF layer Lk_FURNITURE, CSV rows with height_m.
  - Requests: "outline inside the building including chairs", "cut it floor by floor and outline each floor", "only the
    ground floor left" (level 1; "floor by floor" / "do the same for..." wins: all), "floor plan without furniture";
    split_levels gives way when furniture / chairs / inside are asked. "table" no longer means CSV ("as a table" does).
  TSS: ground floor 40 pieces (8 chairs, 16 cabinets or shelves, 6 sofas or benches, 10 other), floor 1 none, floor 2 one
  (both only scanned from outside). Rough where the rooms were seen from the corridor: some boxes hold several things;
  kinds are guesses. Office's ground floor is a street scan: its pieces are what stands under the walkway roof.
  Picture: Documents\Leica Cloud Mapper\Test results\Floor by floor - TSS indoor outdoor.png. Scripts: level_views.py,
  level_zoom.py, floors_picture.py (scratchpad).
  Then (the user: "can you improve for the scan for floor plan"): the 1.2 m cut drew a box with "doors" round every
  parked car, and "rooms" in them. `FurnitureFinder::standAlone` (the grid is now made once in `prepare()`) marks the wall
  lines that are no walls of the building: under a third of the line goes on up past 2.2 m and four places in five have no
  ceiling a metre off on either side (a facade goes on up; a partition inside has the ceiling over it; floors scanned from
  outside keep their facades). They go to a hidden "Left out" group (dxf_skip: not in the DXF), with every door or window
  that ends at one (a "window" ran from the facade to a car). TSS ground floor: walls 155 -> 88 runs, doors 12 -> 3,
  rooms 12 -> 7 (the car "rooms" gone), 79 lines set aside; floors 1 and 2: facades kept, 5 and 3 stubs set aside.
  Office ground floor: 219 -> 93 runs, its 2 car "rooms" gone. A car under a tree keeps its box (the leaves go on up).
  "keep the cars" / "with the outside" = `keep_outside`. Script: plan_compare.py (before / after of one floor).
- **glTF / GLB open in Leica (22 Oct)** - the user's "Untitled building.glb" gave "Can't guess file format: unhandled
  file extension 'glb'". `GltfFilter` (ccGltfIO, registered by the plugin when it loads: File > Open, drag and drop, the
  AI's "open") reads .glb and .gltf (+ .bin and pictures, or data: URIs): every mesh with its texture, vertex colours and
  normals, point and line parts, each node's matrix / TRS; Y up turned to Z up; a GLB the AI saved goes back to its real
  coordinates (asset.extras.offset_xyz); large coordinates get the global shift; Draco / meshopt refused in plain words.
  The harness loads the plugin before --open (it adds readers). Commit 0c3d7c89.
- **Pictures made from words (22 Oct)** - the user's screenshot: "generate me an image for kuching waterfront" -> "I
  cannot generate images from text prompts". New job `generate_picture` (`opGeneratePicture`, ccPictureAI): the request
  goes to Google's picture model - the models of the user's key are listed (ListModels) and the best picture model is
  tried first (Gemini "...image..." models: newest version, Flash before Pro, released before preview; then Imagen
  `:predict`); one the key cannot use (404 / 403 / 429 / not supported) passes to the next; the one that worked is kept
  (setting qAniqAI/imageModel). The PNG goes to Documents\Leica Cloud Mapper\Pictures, shown large in the chat (a click
  opens it) and on the step card. `start_from`: "attached" (the photo sent with the message: "make this photo look like
  night"), "last" (the last picture made: "make it night instead"), or a file; `aspect` "16:9"... from "landscape format",
  "square"... The local recogniser `localPictureAction` (first in recogniseRequest) takes generate / create / make / draw
  / design + image / picture / photo / illustration / poster / render, "picture of ...", "draw a house", "buat gambar
  ..."; not a picture of the scan, the view or a result (dtm, floor plan, screenshot, "the building"...), not "draw a
  line / box", not a picture into a model, not "generate images?" (asked about). The system prompt tells Gemini it can
  make pictures. A Cancel button on the wait; a cancelled job is "Cancelled", not sent to Gemini as a failure.
  Tested offline only (the harness: LCM_HARNESS_REPLY_FILE is a stand-in answer, LCM_HARNESS_REQUEST_FILE what would be
  sent; nothing went to Google): routes 386 of 386 (14 new); the picture saved, shown, card and file link; "last" sends
  the last picture as a JPEG with the words. The live call with the user's key is not tested yet (the user tries it).
- **A 3D building from a photo, and its LAS (22 Oct)** - the user: "generate image to 3d model or to las file model for
  the building". New job `building_from_photo` (`opBuildingFromPhoto`; geometry in ccBuildingModel.cpp, declared in
  ccModelTools.h): Gemini (the user's chat model, `PictureAI::AskJson`, JSON answer) reads the building off the photo -
  width, depth, storeys, storey height, roof (flat / gable / hip / shed) and its height, windows per storey on the front
  and sides, door, shop front, colours, and the front wall's four corners in the picture. `StraightenPhoto` (a
  homography) cuts the front out and straightens it; `BuildingFromSpec` makes the walls (gable ends, a shed's high front,
  a flat roof's parapet), the roof, one texture with each face drawn on it (the front the photo; the other walls their
  colour with windows storey by storey, plinth, cornice; roof tiles in courses); `SampleTexturedMesh` puts a point every
  5 cm (spacing) on it, coloured from the texture (R2 sequence: even, nothing twice on shared edges). In the tree: a group
  with the textured model and the points (the points shown when LAS is asked). save_as las / laz / e57 / xyz (points),
  obj / glb / ply (model). photo: "attached", "last" (the last picture the AI made: "generate an image of a house" then
  "image to 3d model"), a file, "none" (sizes only: "make a 3d house 12 by 10 m with 2 storeys and a gable roof"); the
  user's sizes win over Gemini's. With a picture sent, "make a 3d model of this building" / "convert to las" go here
  without asking Gemini where; without one, "make a 3d model of this building" stays make_model (the scan).
  OBJ names have no dot ("3D building 12 x 10 m 2 storeys"): CloudCompare's OBJ writer cut the .mtl name at "12.0".
  Tested in the harness: sizes only (gable, flat + shop front, hip, shed, rendered with scratchpad render_big.py), and
  a round trip - a render of the gable house used as the photo, a stand-in Gemini answer with its corners: the model's
  front is the photo's front, straightened; 192,093 points at 5 cm. Routes 396 of 396 (10 new). Not tested with a real
  photo and the real Gemini yet; it is a simple box-and-roof model (one front from the photo, the rest drawn).
- **Four photos for a building: front, back, left, right (22 Oct)** - the user, after the first live test: "make sure the
  user send image front back left and right to make sure of accuracy". `building_from_photo` now takes up to four photos:
  Gemini gets them all in one request and says which wall each shows (`photos`: picture, side, corners) - the width is read
  off the front / back, the depth off the sides; each wall is straightened out of its own photo (`BuildingSpec::photos[4]`,
  `Face::side`). With fewer than four of the user's photos `askForBuildingSides` (in handleAction) asks for the others
  instead of building: the photos are kept (`m_buildingPhotos`), pictures sent next are added (any order, one by one or
  together) and the model is made when there are four, or on "build it anyway" (`isAnywayRequest`; save formats named
  then are kept). A picture the AI made shows one side: the picture model draws the back, left and right from it first
  (3 more picture calls, saved beside it, listed as "Side drawn"); "sides": "one" skips that. The report names the walls
  from photos and the ones drawn as guesses. Harness: four renders of the test house sent as right / back+front+left -
  asked for 3 more, then built with each wall on its photo (front photo 3, back 2, left 4, right 1). Live (before this
  change, with the user's key): "generate me an image for kuching waterfront" made a 1408 x 768 picture with
  gemini-3.1-flash-image in 12 s; a shophouse picture, then "image to 3d model": a 6.5 x 15 m two-storey shophouse.
- **"Make it 4 angle": four views from one picture (23 Oct)** - the user had typed in Leica (22 Oct, 11:29, the old build)
  "generate me an image using this image and make it 4 angle" and got a fly-around video. New job `picture_views`
  (`opPictureViews`, `localViewsAction`: "4 angle(s) / views / sides", "all sides", "front back left right", "the other
  sides", "4 sudut"; not with outline / scan / 3d words; first in recogniseRequest, and in onAsk for a picture sent): the
  picture model draws the back, left and right from the front (the picture sent, or the last one made), each saved, and the
  four side by side, named (a 2 x 2 sheet, shown in the chat and on the card). `m_lastViews` / `m_viewsNewer`: "image to 3d
  model" right after builds from the four with their sides known (no second drawing, no request for photos). The report
  is two lines (no Gemini summary to wait for); its second starts "Next:" and ends on the last path, so the card lists
  every file (a path followed by "." was not found). Live, in the background (harness `--key-from-app`, the shophouse
  front): the 4 views in 38 s, then a 12 x 14 m two-storey shophouse with a hip roof in 21 s, each wall on its view.
- **GIS files open in Leica, and the AI opens files by path (22 Oct)** - the user: "WHY MY leica cant load glb gdb
  extension", "i want everything can load inside my leica". `GisFilter` (ccGisIO, registered by the plugin when built
  with GDAL - the same delay-loaded GDAL in the "gdal" folder that saves GDB; `GdbWriter::Available` loads it) reads
  Esri File Geodatabase (.gdb - a folder: dropped on the 3D view, or any .gdbtable inside it chosen in File > Open),
  GeoPackage, GeoJSON, KML / KMZ, GML, FlatGeobuf, MapInfo TAB / MIF, GPX, and a zip holding one of them (a .gdb folder
  or a vector file found inside). Each layer a group: points one cloud (numeric attributes as scalar fields), lines and
  flat polygons polylines (holes too; the attributes as the polyline's metadata, up to 40; at most 200,000 a layer),
  features that stand up (multipatch walls, sloped roofs - with their flat roof and ground) one mesh (ear clipping in
  each face's plane). Longitude / latitude goes to the UTM zone of the layer's middle (Kuching: 49N, the test points at
  427,318 E / 172,328 N); large coordinates get the global shift. Curves linearised. New job `open_file`
  (`opOpenFile`, `localOpenFileAction` first in recogniseRequest, on the text as typed so the path keeps its
  backslashes): "open / load / import / buka <full path>", quoted or not, several; a path with spaces ends at the first
  extension that makes a file that exists; tif / asc go to open_raster. FileIOFilter::LoadFromFile with auto shift, added
  to the tree and zoomed to. Tested with files made by ogr2ogr in the scratchpad (gis\: a GDB of points / lines /
  polygons with a hole, a multipatch GDB, GPKG, KML, GeoJSON in CRS84, a zip of the GDB); harness: a junction
  h-img\gdal -> the installed gdal folder. Routes 403 of 403.
- **Elevation rasters of every kind GDAL reads (22 Oct)** - the last gap of "everything can load". `RasterIO::Read` (the
  own GeoTIFF / ASC reader) falls back on GDAL (`readGdal`: band 1, scale and offset, no-data to NaN, rows going north
  turned over, the EPSG code, the driver's name as the kind) for any other raster and for a TIFF it cannot decompress
  (JPEG, ZSTD, LERC...). `RasterCloud::Make` (ccRasterFilter, the conversion that was inside `opOpenRaster`) makes the
  cloud; `RasterFilter` (registered with GDAL) opens .img .vrt .hgt .dem .bil .flt .sdat .grd .nc from File > Open and
  drag and drop (not .tif / .asc: Leica's image and ASCII readers own those - the AI's "open the dsm" takes them). The AI's
  open_raster file dialog, pictures dropped on the panel and "open <path>" take the same kinds. Not in Leica's GDAL:
  JPEG 2000 and ECW (left out of the lists). Tested on a 200 x 200 hill made by gdal_translate as IMG, BIL, SAGA, VRT
  (39,900 points each, the 100 no-data cells left out, in place at 427,000 / 172,000) and a JPEG-compressed GeoTIFF
  (read by GDAL now; the own reader refused it). The harness's `--key-from-app` uses Leica's own Gemini key (never
  printed) for live tests in the background.
- **2.5D models for scans from the air** (the user, on the IGN tile's model: "can you see how ugly that is" - white gaps
  where the walls should be, roofs floating, ragged edges; I had called it correct after checking only that the colours
  landed in place - judge the picture, not just the numbers). `ModelTools::LookAtScan` (points per m2 of the ground
  plan; share of 3 m steps between 1 m cells with points on the wall: IGN 12 pts/m2 37 %, kch 140 pts/m2 59 %,
  SAMPLE_DATA_DSM_DTM 54 %) and `BuildSurface25D`: one height per 1.5-spacing cell (the average of the points near
  the top), lone spikes and stray cells removed, gaps filled along rows / columns / diagonals, peaks above the
  second-highest neighbour flattened, trees (the file's classes 3-5 when it has them, else layered cells + green) smoothed
  over 5x5 with rounded edges and green sides, roofs smoothed within 25 cm, the staircase along walls straightened,
  walls (steeper than ~65 deg) on their own vertices in one facade colour (BakeTexture plainWalls keeps them plain in
  the texture). opMakeModel picks it when density x stride < 60 pts/m2 and wall share < 50 % ("make a 2.5d model" /
  "city model" / "with walls" and "make a full 3d model" choose). kch still gets the fitted surface. Before / after:
  `Documents\Leica Cloud Mapper\Test results\3D model from an airborne scan - before and after (public IGN tile)`.
  Still not perfect: trees are 2.5D crowns (no trunks), low fences come out as thin grey strips.
- **The live test** (scratchpad live_test.ps1, run in a Terminal tab so the user can watch): 22 checks of the 20 Oct fixes
  on the installed plugin, all passed. It found the harness kept a deleted cloud selected after an Undo removed its
  group (crashed the harness, not Leica - Leica's tree deselects children): harness removeFromDB now deselects them.
- **Every built-in example on two scans** (sweep.py, 178 requests each, on 11_Zurich_city_block.laz and kch_cbd_1.las,
  the installed build): 0 crashes, 0 message boxes, every request to the right job. The failures (31 Zurich, 33 kch)
  are all jobs that need something not given - a DTM raster, a drawn polygon / centre line, two scans, a scan made
  inside for a floor plan, the 3D view for a video, classes on an unclassified scan - and each says what to do. One
  message made clearer: a value filter that matches nothing now says what the cloud has ("Every point in this cloud
  has Intensity 255", "Intensity in this cloud runs from 1 to 7669").

## Update 92: E57, File Geodatabase, light models, trees removed completely (19 Oct 2026)

- **E57**: `PLUGIN_IO_QE57=ON` with Xerces (static, `C:/cc-git/deps/xerces`). Saves, opens again, every job runs on it.
- **File Geodatabase** (`ccGdbWriter`): the user's friends' city builder and ArcGIS Pro take buildings as .gdb, which
  CloudCompare cannot write. GDAL 3.13 (conda-forge, `C:/cc-git/deps/gdal-env`, `LCM_GDAL_ROOT`) is delay-loaded from
  `<app>\gdal\gdal.dll` (60 DLLs + `proj\proj.db`, listed in `C:\cc-git\deps\gdal-dlls.txt`, installed by CMake).
  Layers `Buildings` (2D footprints at the ground) and `Buildings_3D` (multipatch blocks); EPSG from the request or the
  scan's WKT. "building outlines and save as gdb", "... as a file geodatabase for arcgis, epsg 3375".
- **Empty "Error" box after a good outline save** fixed (an empty error string was shown after every save).
- **Scans without classes**: "keep only the ground" finds the ground by shape; class-only jobs say "Classify it first".
- **Light 3D models**: `Simplify` takes a target triangle count; `BakeTexture` paints the scan's colours into a texture
  atlas (two triangles of similar area per power-of-two square, texel size searched to fit 4096). "make a light 3d model
  for the web and save as glb" (kch_cbd_1: 754k > 150k triangles, 4096 texture, GLB 22 MB, sharper than the heavy
  vertex-coloured model); "make the model lighter" / "reduce the model to 100000 triangles" lightens a model already
  open (painted from its scan when open, else from its own texture: a 5.6 M-triangle OBJ > 150k in 2 min). The model is
  a textured ccMesh (`meshFromModel`), so its texture is kept on save and reopen. The GLB writer un-mirrors CloudCompare's
  stored texture (it was upside down). A GLB of points says city builders need a mesh ("no mesh geometry to export" in
  the friends' app came from a GLB of the scan's points); a heavy model suggests "make the model lighter".
- **Trees removed completely** (`tidyTreeRemnants`, run at the end of `classifyCloud`, so classify and the outlines get
  it too; `"tidy_trees": false` turns it off). The crown test left bits of trees: the dark, shaded inside of a big crown
  was smooth and not green - a "building" - and stayed floating when the trees were removed (the user's screenshot);
  loose leaves and branches, trunks and bushes under trees stayed as "other". Now the other and the building points are
  put in cubes (0.4-1 m) and joined into pieces: an other piece off the ground by the trees, a thin trunk under a crown,
  a green bush touching the trees become vegetation; a building piece mostly (60%) by the trees with thick columns is a
  crown; and cube by cube, a building cube amid crown cubes (3 to 1 around it) or over leaves (the first thing under it,
  for most of the building cubes around it) is crown. A wall going down to a hedge has more wall under it and stays.
  `opFilterTrees` also takes what the file itself classes as vegetation (3, 4, 5; the trunks' feet within 0.5 m of the
  ground are ground by height) - but never a point the shape test calls a building (Madison's tile has its houses in
  class 4). Tested on 7 scans with classes from their makers, "remove the trees" with the old and the new build: tree
  points left with the file's classes used: fractal 0.2% > 0, IGN 0.7% > 0, Zurich 8.3% > 0, steep house 5.2% > 0,
  Autzen 10.6% > 0; with the classes wiped (a raw scan, the AI's own eyes): fractal 0.4% > 0.4%, IGN 0.7% > 0.2%,
  Zurich 8.0% > 5.4% (hedges against walls, taken for the wall), steep house 5.2% > 1.3%, Autzen 10.9% > 9.4%.
  Buildings taken with the trees: 0.0-0.6% more at most; ground: the same. kch_cbd_1: the big tree's floating inside
  gone (picture in `Documents\Leica Cloud Mapper\Test results`). **The building outlines on kch_cbd_1 now find 20
  buildings, not 23**: the three gone were trees (the big tree at the top, 19 m; the row of trees in the middle; part of
  the north-east tree), and the building by the north-east tree lost the crown it had (715 > 648 m²).
  Scripts in the session scratchpad (not kept): strip.py (wipes a LAS's classes), treescore2.py (scores a result against
  the classes it had, matching points by position), confusion.py. Tried and dropped: a "tangle" test (the spread of the building points round each cube) -
  on photogrammetry the roof edges are as rounded as a crown and went with the trees. `LCM_TIDY_DEBUG` prints the pieces.
  Left as it is: a thin smooth sheet under a crown joined to a wall (kch_cbd_1 at the north-east tree) may be a porch
  roof - no rule takes it without taking real roofs under trees.
- **Harness**: `--save-dir` also presses OK on a format's own options (the LAS save dialog blocked it); `--progress`
  prints each progress step with the time since the start.
- **Long jobs were held up by the step report** (the "slow on steep ground" left from update 91): while a job runs, the
  panel reads its progress window every 300 ms and adds the text to the step's stages (`StepReport::View::stage`), each
  time redrawing the panel. With two progress windows open - the job's and the ground filter's (CSF) inside it - the
  text went back and forth between them, the list grew by thousands and each redraw took longer, up to a second, which
  the job waited for (measured inside CSF: a cloth step 1.5 ms, the events after it up to 1,058 ms). Each stage is now
  added once (60 at most). SAMPLE_DATA_DSM_DTM (4.3 M points, 19% slope): separate ground and trees 706 s > 26 s,
  hillshade 537 > 30, classify 328 > 37, building outlines 298 > 42 (no building there, as before); kch_cbd_1: remove
  the trees 58 > 27 s, outlines 88 > 35 s, same results. Every job with CSF inside was hit (classify, outlines, trees,
  DTM, hillshade...), on any scan.
- **CSF threads** (`qCSF/src/CSF.cpp`, compiled into this plugin): about one per 50,000 cloth particles (at most the
  usual all-but-two). A small cloth on all the cores waits for the slowest at every step, which crawls when other
  programs (a game, Roblox) keep cores busy. The qCSF plugin's own DLL is not rebuilt by this (it keeps the old file).
- **Messages in plain words**: about 110 messages named settings as the program knows them (`"drop_thin": false`,
  `"storey": 3.5`, `min_height`, `class_threshold`, `"align": false`, a batch's JSON...). Each now says it in words, and
  where it says what to ask, the words work without a key: new wordings in the matchers - outlines: "keep the walls and
  fences", "keep the vehicles" (both vehicle tests), "straight walls", "the grid's outline", "keep the corners cut",
  "without roof lines", "without the 3d frame", "both lines", "check for trees", "at the top of the roof", "1.5 m or more
  high"; compare: "keep the offset", "\"site b\" is the before scan"; raster: "fill every cell". The hints with no such
  words left were dropped (the DTM's terrain_slope / blob_depth / source / cloth_resolution / steep, use_returns).
  `routes.txt` has the 35 wordings the messages give: 276 of 276. The Gemini prompt (its JSON keys) is unchanged.

## Update 91: the 20-scan test and its fixes (17 Oct 2026)

- The runner is `docs/dev/tests/debug20.py` (scans and jobs listed at its top; results.jsonl, one line a run; the tree
  after "undo" is compared with the tree of the scan just opened). The workbook is made by `make_excel.py`.
- **A job that fails takes back what it made on the way** (`runPending`): "divide the building by floor" on a scan with
  no real building drew the building outlines, then stopped ("Nothing to split") - the outlines stayed and Undo had
  nothing to undo (a failed job has no Undo step). New root entities, changed visibility and changed clouds are put
  back with an `UndoRecord` at once. Not after "Save cancelled." (results made before the save dialog stay).
- **"Divide the building by floor" no longer cuts a scan with no building into storeys** (`opSplitLevels`): on a scan
  from outside only, when the building outlines found nothing (`rings` empty), the whole scan was taken as one building
  and cut every 3.3 m - the two forests, the rock glacier, Sample_tile and SAMPLE_DATA_DSM_DTM "succeeded" that way in
  the 20-scan test, and 18_Hilly_terrain after "colour by height" (its outlines then found no building at all; without
  it they found one of 13 points). Now: "No building was found ..."; "split the whole scan into levels" / "as one
  building" sets `per_building: false` for the old whole-scan split on purpose. Scans with buildings: same levels.
- **"Colour by height" no longer changes what the tree tests find** (`hasScanColours`): it paints the cloud's RGB blue >
  red, and the outlines' green test, their side views and columns, the windows' lightness and classify / remove trees
  took those colours for the scan's own (France tile: 4 buildings alone, 6 smaller after "colour by height"; the hilly
  tile lost its building - which then sent "divide by floor" to cut the hill into storeys). opColorByHeight leaves
  `LCM.heightColours` = "axis lo hi"; hasScanColours treats colours as painted when 9 in 10 of ~400 sample points match
  the ramp, so after Undo the scan's own colours count again. kch_cbd_1 (real colours): same 23 buildings.
- **"Separate ground and trees" no longer depends on the job before it**: classify and the building outlines set
  `s_densifyGround = false` and left it; `opGroundVegetation` used whatever was left (France tile: 58,949 ground points
  alone, 58,767 after "building outlines"). It now sets its own (`resetBankSettings`, "banks" as in DSM to DTM).
- **Messages without program words**: the floor plan's `{"operation": "floor_plan", "floor_z": 12.3}` and
  `cut_height`, the outlines' `min_area` / `max_roughness` / `cell_size` - each now gives words that work: "floor plan
  with the floor at 12.3 m" and "floor height 4 m" (new: `floor_z`), "floor plan cut at 1.5 m", "building outlines of
  10 m2 or more", "at least 50 m2", "small buildings too" (8 m2), "the roofs are uneven" / "solar panels"
  (`max_roughness` 0.5), "footprints of 2 m2 or more". check_routes.py: 222 of 234 before and after, no other change.
- **Left for later - slow on steep ground**: SAMPLE_DATA_DSM_DTM (4.3 M points, 19% slope) - the cloth runs again at
  0.5 m; "separate ground and trees" 706 s (it calls `csfGround` on every point, not `cachedCsfGround` on a thinned
  copy as classify does), hillshade 537 s, classify 328 s, outlines 298 s. Using the cache there needs the off-ground
  cloud from the cached ground, and a check that its DTM stays as good.

## Update 90: see inside, fly-around, ways of asking, files in feet (16 Oct 2026)

- **Route tests** (`docs/dev/tests`): the harness's `--route` / `--routes` print where a request would go (its JSON, or
  GEMINI) without running it; `--with-key` as with a Gemini key. `check_routes.py` scores `routes.txt` (244 everyday
  wordings with the job expected): 159 of 224 right before, 221 of 234 now. `agree.py` checks the matchers against the
  built-in examples (each sent as "<example> please"); `diff_routes.py` compares two builds; `sweep.py` runs a list (or
  the 174 examples) for real, each in its own harness process with "undo" after it (on Zurich: no crash, no error; the
  43 not undone are jobs that need a line, two scans, a folder or colours, each with a clear message).
  **Run check_routes.py and diff_routes.py after any matcher change.**
- `recogniseRequest()` is the recogniser chain taken out of `onAsk` (same order). Polite words round a request are
  stripped first ("please ... for me", "can you ...?", "tolong"); "tell me / explain / what is ..." goes to Gemini.
- Wrong jobs fixed: "remove everything above 3 m" was a filter on a field called "everything" (now a slice; above
  20 m the high noise); "create a mesh and save as obj" saved the cloud (now the 3D model).
- **Files in feet** (was "still to do after 89", 1): `unitsPerMetre(cloud)` = global scale x the file's units per
  metre, from the LAS WKT ("LAS.projection") or its GeoTIFF keys (ProjLinearUnitsGeoKey 3076, read from the file named
  by its group "<name> (<folder>)"), kept in the metadata "LCM.fileUnitsPerMetre" (copies inherit it). 33 metre
  conversions use it; the coordinate conversions (writers) keep the global scale. `workInMetres()` (start of
  `runAction`): a cloud in feet is scaled to metres in place with its global scale, so its real coordinates do not
  change and every hard-coded metre in the jobs is a metre. Rasterize keeps its grid in the file's units (a cell asked
  in metres converted, reported in metres); outline heights (roofZ - baseZ, file units) go through
  `OutlineRecord::metresPerZ` in the report and the DXF / SHP / GeoJSON / CSV. Autzen: a true 1 m DTM (1045 x 1419,
  was 3426 x 4656 "1 m" = 1 ft cells), 63 buildings, 48,939 m2, stadium 24.3 m (was 178 pieces, "507,874 m2", 79.8 "m").
  Zurich (metres): all 174 example answers identical before and after. Madison's keys say feet for Z too, but its
  heights are metres (ground 315 in Madison, WI): a mislabelled file - followed as labelled.
- Still to do: reports print absolute elevations with "m" (a note says they are the file's own, in feet); an E57
  plugin is not in the install (no "save as e57"); subsample by spacing; LOD 3 (the user asked about it, 16 Oct).
- **The AI button** (16 Oct): the user wants the AI easier to find. Six options were drawn on a picture of their Leica
  (red "AI Assistant" button first in the top toolbar, a big button, a floating button, a red tab on the 3D view's
  edge, the menu bar, the panel docked); nothing chosen yet. A draft that put a button in the menu bar's right corner
  was set aside: a maximised 3D view puts its own minimise / close buttons there (MDI) and would cover it. The
  shortcut Ctrl+Shift+A is free in Leica.
- **Step report style (stage 1, 16 Oct)** - `ccStepReport.h/.cpp` (`StepReport::View`), chosen by the user from ten
  drawn chat styles. Each job is a card: what was asked, the settings (the action's keys), the result (the report's
  "Key: value" lines as a table, the first picture it saved as a thumbnail - a black-on-white drawing shrunk with the
  darkest pixel of each patch, else its points fade to white), the files (links), Show in 3D (selects what the step
  added, zooms), Undo (on the latest step, when it is the top of the Undo list), Copy text, the full report. A failed
  step says why, "nothing was changed", and what to try instead (Run buttons) plus Try again; a running step lists
  its stages (StepProgress::step through `s_stageListener`, and any visible QProgressDialog's text read every 300 ms
  while a job runs); a question answered in words is an Answer card (Gemini's words before a job go into the job's
  card). Grouped by scan; a summary row (steps done, not done, working time, prompts typed today from the prompt log).
  Kept in `Documents\Leica Cloud Mapper\AI runs\steps <date>.json` (reloaded after a restart; no Undo / Show in 3D
  for steps of an earlier session); **Report (PDF)** writes `Documents\Leica Cloud Mapper\Reports\AI report <date>.pdf`
  (totals, the day's prompt count, the steps table, up to two pictures, the files) and opens it. Harness runs write
  "(test)" files. **Settings > Chat style**: Step report (default) or Classic; the text chat is always written too, so
  switching loses nothing. Harness: `--grab-panel <png> [steps|classic]`, `--steps-pdf`, `--steps-png <png>` (offscreen
  needs `QT_QPA_FONTDIR=C:\Windows\Fonts` and `QT_QPA_PLATFORM=offscreen:fontengine=freetype`, or every letter is a box).
  Stages 2 and 3 still to do: the history of the days with "Copy for Telegram"; change and re-run; run again on another
  scan; saved workflows (pictures of all of them in the session of 16 Oct).


## Update 89: the white line on TSS, DSM to DTM tested and fixed, videos for Telegram

The user (15 Oct): "can you fix the white line ? also can you test dsm to dtm AI make sure its working perfectly fine",
then "try all prompt for dsm to dtm", videos of the outlines with windows and doors and of DSM to DTM on other files
than TSS, and "i dont want any GIF so I can send it in telegram".

- **White line** (commit 479c3551): a cut-out cloud (`groundless`, e.g. "....laz.segmented") skipped the wall fit, so
  TSS's outline stayed on the grid and its white "true edge" (`b.smooth`) wandered round the tree and lamp posts at its
  corners. The wall fit now runs on a cut-out cloud scanned from the street (`!groundless || fromStreet`): TSS's
  outline sits on the facades (8 edges, up to 0.4 m; the four splayed corners checked against the wall points) and, as
  on every building fitted to its facades, no white line is drawn (the report says so; `"both_lines": true` draws it).
  Columns on TSS 8 -> 6 (the six on the five-foot-way line).
- **DSM to DTM tested** by a sub-agent (harness only; report and 20 pictures in the session's scratchpad `dtm-test`):
  CSF on lidar is accurate (p95 0.05-0.29 m against class 2 on Zurich / IGN / forest crops), the GeoTIFF reader exact,
  the touch-ups work. Fixed here:
  - the glass-roof ghost hollow (update 82) came back from the **Extensions menu** (it always sent `cloth_resolution`
    1, skipping the dense-scan 2 m cloth: the box is now "auto" by default, key `clothResolutionAuto`), with the
    **filter** method (`filterDtmGrid` now runs `removeCoveredHollows` on photogrammetry) and in **any 5 m grid**;
  - **coarser grids** (DTM_5m, `cell_sizes [1, 5]`) take each cell from the finer DTM made before (`buildDtmGrid(...,
    finer)`, the median of its cells), and every cell of the robust statistic stays within its own points' heights (the
    slope centring put kch_cbd_2's DTM_5m 1.9 m under the lowest point of the scan) - kch spot 33.72 -> 39.19 m;
  - the **filter cut hill tops** (SAMPLE_DATA_DSM_DTM, a forest on a 24-34 % hillside: top 293 -> 268 m): with no
    terrain or slope given, `FilterDsm` measures the ground's median slope (10 m blocks' lowest points) and lets the
    terrain rise 1.35 x that (`autoSlope`, report "Steep ground") - top 285 m;
  - the filter's "0 things taken out (29,786 m2)" on flat / hilly_aggressive: the parts are counted on the final mask;
  - **class 12** (overlap) left out of the filter: Zurich's reflections 11 m under the street made 7 m craters;
  - **raster no-data holes**: filled before the filter only up to 20 m across (the reach was 20 m from each side, so
    40 m); a larger hole gets a floor (its lowest edge) for the filter and is filled from the terrain afterwards - the
    IGN DSM's 40 m hole: in the hole median +2.24 -> +0.18 m, cells over 1 m off outside it 822 -> 1;
  - a **touch-up after "separate ground and trees"** picked the coloured copy "ground points.raster(1)" and hid the
    whole trees group: it now edits DTM_1m, hides only the copy, and never hides a group holding other clouds;
  - the stale "Steep ground: cloth run again" line (reset at the start of each ground job);
  - **wordings**: "flatten the pond", "make a dem", "generate dem", "digital elevation model", "filter the dsm",
    "remove buildings from the dsm", "make dtm 1 m and 5 m" (both sizes), "dtm with ndsm", "remove buildings and
    trees to get dtm" (no forest scene). All 32 prompts checked through the harness `--prompt`.
- **Videos** for the boss (Telegram): 6 vehicles, 7 the white line, 8 outline with windows and doors (TSS), 9 DSM to
  DTM on the forest sample. A video with no sound track is a GIF on Telegram: every video is now H.264 with a silent
  AAC track (`docs/dev/tools/with_silence.ps1`, Windows MediaComposition - no ffmpeg; `subtitle_video.py` does it at
  the end) and they are copied to `Videos\Leica videos for Telegram`.

- **The CloudMapper "DSM2DTM Forest" look for "dsm to dtm"** (the user: "i want the result looks like this",
  youtube.com/watch?v=UOu3VWebg20, "dont change the prompt"): a point-cloud DTM is now laid out like "separate ground and
  trees" - "off-ground points_csf" with the off-ground points coloured by height, the ground points in blue and the
  finest DTM as "ground points.raster(1)" - shown as the DTM grid coloured green > yellow > red, perspective, iso, white
  fading to black (`video_look`, default on; a DSM raster is shown as before). The view prompts work on it ("show the
  trees on the dtm", "show the dtm in black", and new **"show the buildings"**: what stands on the ground coloured by
  height on the blue ground - no black, for a city). `ccAniqAIDlg.cpp` now needs `/bigobj` (MSVC C1128), set in both
  CMakeLists. Videos 10 (forest) and 11 (kch_cbd_2 buildings) in `Videos\Leica videos for Telegram`.

- **Prompt log** (the boss wants the number of prompts a day in the daily report): every request sent from the AI panel
  is appended to `Documents\Leica Cloud Mapper\AI prompts.csv` (date, time, app / test, cloud, prompt) by `logPrompt`
  in `onAsk`; `docs/dev/tools/prompt_count.py` (double-click `Documents\Leica Cloud Mapper\Count my prompts.cmd`)
  shows per day the prompts typed to Claude Code and to the Leica AI.

- **"See inside" and "fly-around"** (16 Oct; the user's CloudMapper tutorials "24 Automation" and "26 Creating
  Animation 2", told not to name prompts after the video titles): `opSeeInside` (`see_inside`: ground by
  `groundGridFor`, points 0.3-2.5 m up kept, black, `MediaTools::PlanPicture` - each point takes 70 % of a pixel's
  white - PNG + world file in `Documents\Leica Cloud Mapper\Pictures`, opened; zoom 5 = long side 8,000 px) and
  `opFlyAround` (`fly_around`: 4 `cc2DViewportObject` viewpoints in the tree, camera once round at 35 degrees,
  `renderToImage` per frame, `MediaTools::VideoWriter` = Media Foundation H.264 + silent AAC, in
  `Documents\Leica Cloud Mapper\Videos`, opened; selection unselected while rendering). In CloudCompare's
  object-centred view the camera centre is given AFTER the rotation round the pivot: pivot + (0, 0, distance), not
  pivot + direction x distance (the first try rendered only the background). Tested in Leica on kch_cbd.1 / kch_cbd_1.
  `docs/dev/tools/rec.ps1 ask "<prompt>"` types into the AI panel by UI Automation without the mouse.

### Still to do after 89 (from the DSM-to-DTM test)
1. (Done in 90.) **Files in feet** (Madison, Autzen): every report says "m"; a 1 ft cloth is 16-25 M particles (CSF did not finish in
   10 minutes); "object size 100 m" is 30 m (the Autzen stadium stayed in the filter's DTM). Read the LAS units (WKT /
   GeoTIFF keys) and convert the sizes.
2. Filter misjudgements on hillside towns: a 3.5 m low roof kept as ground (Zurich DSM), a 3 m plateau that is ground
   removed (IGN), +4 m at kch's pyramid-tower podium.
3. Small artefacts on the default path: 1.4-2.4 m pockmarks where two surfaces overlap (kch), unscanned concave
   corners filled (6 % of kch cells over 3 m from any point), a rough DTM under dense canopy.
4. Report text: ground_vegetation calls raster(5) "the 1 m DTM" when DTM_1m failed; a degrees raster runs without a
   warning; a TIFF without GDAL_NODATA reads -9999 as a height; "make a dtm and ndsm" makes the nDSM only when saving tif.
5. A DTM GeoTIFF from a LAS gets no EPSG (only from a raster or "epsg"); grid origins are the cloud's corner, so tiles
   do not line up.

## Update 88: vehicles out of the outlines, cut corners checked, steps in walls

The user (15 Oct, TSS screenshot): "also can fix the outline because it detect VEHICLE TOO PLEASE FIX IT"; and
"outline every corner" (yes to the handover's next job); and "HIDE THE AMBIENCE ... WHEN U TAKIN CONTROL MY LAPTOP"
(the red glow round the screen while computer-use runs, which the recordings caught).

- **Vehicles** (`opBuildingOutlines`, after 5. Classify): a cloud with almost no ground (`groundless`: cut out, under 5 %
  ground) counts everything 0.5 m up as building, so on TSS_Indoor_OutDoor the parked cars along two streets made a
  101 m² "Building 2" and sat in the block's front. Now, **on a scan from the ground** (`fromStreet`), a cell standing
  under 2.5 m above the ground model where the ground was **seen within 1.5 m on the same side of the walls** (a search
  spread from the ground-seen cells through everything under 2.5 m: walls, columns and walkway ceilings stop it, so the
  low things just inside a wall stay) is left out - as min_height 2.5 m does on any other scan. Report line "Vehicles:",
  `"leave_out_vehicles": false` / a given min_height turn it off. TSS: 3 buildings 547 m² -> **1 building 456 m²**, no
  cars, no notch. Not from the air: there the cars stand apart and went as small parts anyway, and taking them out
  moved the metre grid the outline is squared on - BUILDING_ROOF_3D lost its two ~25 m² courtyards.
- **Cut corners** (`BuildingOutlines::RestoreCorners`, two forms on one `restoreChamfers`): a short edge at ~45 deg
  between two edges square to each other is a chamfer; it is put back to a corner when the evidence says so:
  - by the **wall points** (in 6e right after `SnapToWalls`, street scans): the points within 0.3 m along the two sides
    near the corner vs along the cut, per metre - squared when the sides have >= 20 points and twice the cut's density;
  - by the **building's cells** (6g, scans from above only, `minCover` 0.5): the triangle cut off filled by its own cells
    (an inner corner: empty of any building). Not on street scans: there the cells at a corner hold the clutter on the
    pavement (Sample-Layout: a splayed corner was squared over it).
  Measured: on Sample-Layout, Office_TSS and TSS **every remaining cut corner is a real splayed corner** - the wall points
  follow the cut (e.g. 51,277 points along the cut against 562 along the sides) - so none is squared; from the air a
  few sub-cell chamfers (Madison, kch_cbd_2). `RT_CORNERDBG=1` prints each decision.
- **Steps in walls** (`BuildingOutlines::AddWallSteps`, in 6e after `SnapToWalls`): every half metre along each edge the
  wall's outer face (as SnapToWalls takes it, over +-2.5 m), split by dynamic programming into flat runs (squared error +
  a penalty a run); runs >= 2 m that stand >= `wall_steps` apart (**0.8 m** default) become their own pieces with a
  square step (placed where the step's side was scanned, else where one run's points give way to the next); corners
  slide along their other edge; a step that would cross the outline is dropped. `"wall_steps": false` / a size in m.
  At 0.4 m it found 3 steps on Sample-Layout and 2 on Office_TSS - all facade ledges, sunshades or cladding, not
  setbacks - so the default is 0.8 m, which adds none on the test scans. `RT_STEPDBG=1` prints each edge's runs.
- **What "every corner" came to**: the corners these scans show are in the outlines already. Against the boss's 16
  references on Sample-Layout the score stays IoU 0.877, 12/16 found, corners 5/20: the misses are the references
  drawn at the roof edge (the outline is on the walls, ~0.5-1 m inside, the eaves), corners the reference squares
  where the walls are splayed, the 4 small houses merged with trees, and refs 7 / 8 / 15 merged into one.
  `score_reference.py` and `zoom_changes.py` (docs/dev/tools) measure and show it.
- **Columns on windows** (commit 6005719d, between 87 and 88): `FindColumns` rejects a column that is a pier of a wall
  between windows (wall in the low band 0-0.7 m and the high band 2.1 m+ on 2 or more of 4 sides, 5 of 10 bins each,
  `ColumnStats::inWall`); overlapping posts are one. The real five-foot-way columns stay.
- **Videos**: 4 the full outline with the columns no longer on the windows (TSS), 5 why some outlines are incomplete
  (`coverage.py`: TSS block walls seen 75 / 23 / 2 %, roof 5 %; `reasons_slide.py`). All five re-made with
  `"crop": [46, 42, 46, 10]` (subtitle_video.py) - the computer-use glow cut off; the slide's red bar moved under its
  title (at the edge it looked like the glow).

### Still to do after 88
1. Steps under 0.8 m that are real (a 0.5 m setback) cannot be told from ledges by the upper-floor points alone; the
   ground-floor band (behind the columns of a five-foot way) or the roof edge from above might tell them.
2. The reference outlines on Sample-Layout are drawn at the roof edge: to score corners fairly, offset the outline by
   the eaves (or score against the walls).
3. Toronto's 90 x 10 m "Building 1", feet files read as metres, leaning towers unsquared (from 87).
4. Courtyards of about 25 m² come and go with the metre grid's position (regularize's grid starts at the building's
   own corner): anchoring the grid to whole metres of the world would steady them.

## Update 87: 3D outlines, outline fixes, videos

The user (after seeing the levels as coloured point bands): "fix the problem above and for the outline i want to add that
its can scanned pole for main building only not the inside the building only outside of the building make it 3D and
improve outline"; then "try test outline on any files open source u found in github or google".

- **8f frame** (`opBuildingOutlines`): each building's outline stood up from its base to its **main roof**
  (`frameTopOf`: the 75th percentile of its roof's cell tops, at least the drawn line, at most the top; at least its top
  floor + 2.2 m when floors were found) with an edge up each corner (`ringCorners`: turns of 30 deg+, at most 64) - one
  open line per building (`prismPath`), "Building N in 3D (x m from the ground to the roof)", DXF layer BUILDINGS_3D.
  `"frame": false` leaves it out. (The drawn outline's height - the middle of the edge's tops - sat on the walkway
  roof at 4.6 m on TSS, so it could not be the frame's top.)
- **Columns in 3D**: `FindColumns` measures `Column::top` - where the points spread out round the column above its
  band (a beam, the walkway's ceiling: a 0.3-1 m ring with 4x the band's count, 6+ points a 10 cm bin), else as high as
  its own points go without a 0.5 m gap (points reach 5.8 m: band 2.8 + 3) - and 8d draws each as one open 3D line
  (ground ring, top ring, edges; 4 edges on a round pole), name "column 3 (0.55 x 0.50 m, 3.4 m high)",
  `record.columns3d` -> 3D polylines on BUILDINGS_COLUMNS. Measured: mostly 3-4 m (walkway ceilings) on Sample-Layout,
  Office and TSS; pilasters reach the 5.8 m cap.
- **Levels as outlines**: 8e's level clouds are made but **hidden** (the scan stays shown); `split_levels` puts the
  level outlines straight in the building's group, adds the building in 3D (white, lowest floor to the roof or the
  top's 98th percentile), the level clouds hidden in "<piece> - points level by level" (`"show_points": true` or
  "... and show the points in colour" shows them, front view); the view is iso.
- **Views**: after outlines a scan from the ground opens in an iso view; "3d view" / "show it in 3d" (built-in
  examples, `"view": "3d"`); `fitView( app, 1.6 )`: an iso fit with room round it (the plain fit filled the width of the
  short 3D view and cut the top of a building off).
- **Outline fixes** (public scans, `docs/dev/tools/plot_outlines.py` scores against the file's class 6):
  - a building over a gap in the ground model took **the lowest point of the whole scan** as its base (Zurich
    "Building 1, 153 m², 65.6 m high" - really 17.9 m; its 3D frame went 45 m under the street): now the ground
    beside it (`GroundBeside`), else the lowest point of its own cells;
  - **class-6 shapes that cannot be squared** were kept only from 20 m² and "width" 3 (2 x area / traced perimeter,
    about half the real width, and the zigzag trace made it smaller): now the perimeter of the outline simplified to
    0.5 m, from 15 m² and 1.8 - the steep-site house 1/2 -> **2/2** buildings (IoU 0.83 -> 0.89), IGN 10/12 -> **11/12**,
    Autzen keeps 26 more;
  - a **tree crown taken for a small tall building** (no building class): under 150 m², taller than 2.5 x sqrt(area),
    at most 30 m, and changed over 25 % by the squaring -> "Not square (probably trees)" ("shape N (51 m², 23.9 m high -
    a tree crown?)"); the lidR forest sample 1 -> 0 buildings, Madison 416 -> 377.
  - The user's 5 scans (kch_cbd_2, BUILDING_ROOF_3D, Sample-Layout, Office_TSS, TSS_Indoor_OutDoor): the same buildings
    and areas before and after.
- **Videos** (Videos\Leica progress videos, with subtitles): 1 split into levels -> 3D outline (TSS), 2 building
  outlines with floors and 3D columns (Sample-Layout), 3 building outlines in 3D on the public Zurich scan. How:
  `docs/dev/tools/README.md`.

### Still to do after 87
1. **"Outline every corner"** - still the next job (below).
2. Toronto (public): Building 1, 90 x 10 m, 5.5 m high - the elevated expressway or the enclosed SkyWalk footbridge;
   a bridge test (long, narrow, a deck sloping along its length, no class 6) was not added - it could take long
   shophouse rows (the user's data) for bridges. Leaning towers come out unsquared.
3. Files in feet (Madison, Autzen) are treated as metres (see "Still to do on floors and levels" 5).
4. TSS_Indoor_OutDoor's "Building 2" strip with the parked cars (its 3D frame shows it plainly now).

## Update 86: the two update 85s merged

- **The floor finder** (`findLevelFloors`, now with the building outlines' helpers, before `opBuildingOutlines`): every
  surface of 10 m2 or more (`LevelFinder::surfaces`, Claude Code; the chat's `finish(..., false)` is the same and was
  dropped); of a slab's two faces < 1 m apart the upper counts only when it is at least 0.4 x the lower's area (chat:
  the ground with car roofs keeps the ground); then the slab-top fix (Claude Code: a weaker surface 0.25-0.65 m over a
  ceiling is the floor on it); the chat's roof rule (a roof needs little above it **and** the building ending there),
  estimated storeys above the last floor seen (`LevelSplit::seen`), `outsideOnly`, one level under 1000 points.
- **8e (floors in the outlines)** no longer adds the estimated storeys itself - the finder does; it uses `split.seen`.
- **The "street or air" gate** keeps all tests: holes (>= 10 %), unseen insides (`UnseenInsides`), dense terrestrial
  (>= 5,000 pts/m2 and >= 5 % holes), then the chat's `insideShare >= 0.045`, then `"scan_from"`. The report says why
  (`groundWhy`): "Scanned from: the ground (a terrestrial scan: 77,318 points a m2 with 6.4% unseen holes)".
- **split_levels** uses Claude Code's `levelsOf()` with the chat's changes (no levels when there are no points, estimated
  levels take the building's outline). When it runs "building outlines" first (scans of the outside only) it asks for
  them with `"floors": false` - the outlines' own floors would make every level twice.
- The building-ownership grid of split_levels gets coarser on huge scans instead of stopping ("too large to split"):
  Madison and Autzen are in **feet** (5,000 x 5,000 units) - 64 to 100 M cells at 0.5 units.
- `STLFilter.cpp` (qCoreIO): ASCII STL written with 12 significant digits (6143455 m became 6.14346e+06). The chat's
  patch expected another CloudCompare version; only this line of it matters.

**Measured (harness, before = update 85 Claude Code as installed yesterday, after = 86):**

| Scan | Building outlines | Split into levels |
|---|---|---|
| TSS_Indoor_OutDoor | same 3 buildings; the main block now has floors 41.35 / 44.00 / 47.15 (was "1 storey estimated"); "Scanned from" explains | 3 levels 40.08 / 43.98 / 46.73, roof 50.08 (was 1 level) |
| Office_TSS | same 4 buildings, same floors for both blocks; Building 2 (112 m2, 30.4 m tall) 7 levels, 2 seen (was 2) - the new roof rule | same (0.17 / 3.67 / 6.92 and -0.13 / 3.67 / 6.87) |
| Sample-Layout | identical (6 buildings, 56 columns, floors in 3) | the 6 outlined buildings, storeys estimated (was 4 "buildings by storeys" with street-scan "floors") |
| kch_cbd_2 (drone) | identical (23 buildings) | 23 buildings, estimated storeys (was 8 lumps with floors at 53 m...) |
| BUILDING_ROOF_3D | identical | 1 building, 3 estimated storeys |
| Madison, Autzen (airborne, feet) | identical | 121 / 99 buildings (was 1 "building" of 28 / 26 levels; without the grid fix: "too large") |
| Zurich, IGN (airborne) | identical | 9 / 18 buildings (was 5 lumps / 1 level) |

## Update 85 (Claude Code): floors in the building outlines

The user: "i want you improve my AI and i want my outline can detect floors too" (after update 84's split).

- `opBuildingOutlines` step **8e**: per building (buildings mode), the floors from its points when scanned from the
  ground (`findLevelFloors`, the split-levels finder); each level's outline = the building outline fitted to that level's
  walls (`SnapToWalls`), drawn at its floor (DXF `BUILDINGS_LEVEL_n`), level clouds "Building N - level k (floor at Z)"
  coloured by level (scan hidden under them); from the air storeys estimated from the height. Storeys / floor levels /
  gross floor area in SHP, GeoJSON, CSV; report lines "Floors:" and "Storeys:". Keys `floors`, `storey`, `min_storey`,
  `level_clouds`.
- Gate (step 4): also "from the ground" when unseen building insides add up (`BuildingOutlines::UnseenInsides`) or the
  scan is dense (>= 5,000 pts/m2) with >= 5 % holes. Report line "Scanned from:".
- Classified ground scans now get a ground model from class 2 so the outlines are fitted to the facades (6e).
- Office (Office_TSS.bin): long block 518 -> 1,138 m2, east block 191 -> 460 m2; floors 0.17 / 3.67 / 6.92 and 0.02 / 3.67 /
  6.87 (the user's picture: -0.35 / 3.70 / 7.05).

## Update 85 (chat): levels on any scan, outlines on scans made inside

The user ran "split the building into levels" on TSS_Indoor_OutDoor and got one level: "u didnt test any of that ...
I WANT IT WORKED ON ANY FILES". **Test every change on all the scan types** (see "Testing" in CLAUDE.md).

- `insideShare(cloud, scale)`: share of 0.5 m columns with a floor under its ceiling. >= 0.045 = a scan made inside
  (TLS indoor/outdoor); below = seen from outside only (drone, airborne, street). TSS_Indoor_OutDoor 0.20, Office_TSS
  0.055 (closest to the line), kch_cbd_2 0.035, Zurich 0.035, Sample-Layout 0.022. `"inside": true/false` overrides.
- Inside scans: floors from the points (roof only where the building ends; storeys above the last floor seen are
  estimated); buildings told apart by their upper storeys; existing outlines ignored (`"use_outlines": true` uses them).
- Outside-only scans: building outlines run first, each building gets estimated storeys (3.3 m) from foot to roof.
- `opBuildingOutlines`: inside scans count as ground scans (no tree test, walls-only fill, columns); `"scan_from":
  "street" / "air"` overrides.
- "cut and fill above base level 12.5 m" no longer goes to split_levels; split_levels sets stray points aside first.

### Still to do on floors and levels
1. Street (mobile) scans: a ledge or an awning can pass for a floor in the outlines' floors (Sample-Layout: one block has
   a level at 1.90 m). A check against the facade's window rows (`Openings` finds them) would help.
2. The ground floor's "floor" is the lowest large surface within the outline + 1 m (the walkway or the road outside on a
   street scan): fine for the levels, but the reported height can be the pavement's. Check on a hillside scan too.
3. Split-level buildings / mezzanines (a floor over part of the plan only): levels are cut at one height per building.
4. Office_TSS Building 2 (112 m2, 30.4 m tall - what is it?) now gets 7 levels, 2 seen: check it in the app.
5. **Files in feet** (Madison, Autzen: US survey / international feet) are treated as metres everywhere - areas,
   heights, the 3.3 m storey, the 0.5 m cells. A unit factor from the LAS header / EPSG would fix all of it.

## Update 84: split into levels (done, first version)

The user sent a side view of "building 2" of their office scan cut into coloured levels ("building 2 - level 1 (floor
at -0.35)", "level 2 (floor at 3.70)", "level 3 (floor at 7.05)", files in an "office_split" folder) and asked for that.

- `opSplitLevels` (end of `ccAniqAIDlg.cpp`); its helpers (`findLevelFloors`, `levelsOf`, `findBuildingsByStoreys`,
  `upperFootprint`, `ringMask`, `levelOutline`, `writeLevelsSideView`, `levelColour`, `insideShare`) are in the
  anonymous namespace just before `opBuildingOutlines`, which uses them too.
- Floors = large horizontal surfaces (`LevelFinder`, >= 10 m2) with a storey on them (points 0.3-1.8 m above); a top
  "level" with < 2.2 m headroom is a roof deck. No floors seen -> storeys of 3.3 m assumed ("estimated"; `storey`).
- Several buildings: along the building outlines, or `findBuildingsByStoreys` on inside scans (cells where something
  stands >= 1 m tall in the upper storeys - this drops overhead wires - grouped, >= 100 m2 with courtyards); the rest
  goes to a hidden "<cloud> - around the buildings".
- Each level: a cloud from its floor to the next (temp colour blue/orange/green/red...), its outline at the floor
  (DXF layer LEVEL_k); `save_as` -> "<cloud>_split" folder with a file per level and "<building> - levels side view.png".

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
- **Default:** on for a scan from the ground (`fromStreet`), **off for scans from the air** (drone / airborne): there it
  found lamp posts, bollards and people on the paving round the buildings (kch_cbd_2: 155 "columns", most not columns).
  "building outlines with the columns / poles" turns it on; "without the columns" turns it off (`"columns"`).
- Measured on Sample-Layout (street scan): the walkway columns of the north building (a regular row ~5.8 m apart) and
  the five-foot-way columns of the south shophouse row (11, ~6.1 m apart, at the party walls) are found.

### Still to do on columns
1. **Drone / airborne scans:** make it reliable enough to turn on: e.g. keep only columns that line up in a row (2+ at
   a similar distance from the same outline edge, roughly even spacing), require a roof over the column (top of the
   cloud there near the eaves height), and drop things on open paving (more than ~1 m from any facade point).
   Check on kch_cbd_2.las and kch_cbd.1.las (both in Downloads).
2. Columns hidden behind parked cars/motorbikes are missed (south row of Sample-Layout: the low band is blocked).
   Possible: accept a column that stands from 1.2 m up when the cells below are blocked by something in front.
3. Sizes come out ~0.1 m large when 3 faces are seen (the 3x3 neighbour test); trimming by half a cell each side
   would help.

## "Outline every corner" (done in update 88 as far as the scans show - see above; the notes before it)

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
   0.25 m from IGN / Zurich / House data gives the true corners. The harness (`--tree <file>` writes the polylines'
   vertices in global coordinates) makes this measurable without the app.
2. Then add corners where the points show them: along each fitted edge (6e/6f already sample the facade / roof edge
   every 0.5 m), find steps where the offset changes by >= 0.3-0.4 m and stays for >= 1 m -> split the edge into two
   parallel pieces joined by a perpendicular jog; lower `minJog` to about 0.75 m and the regularize grid to 0.5 m
   only when the scan is dense enough (cell <= 0.25 m); keep the rectangle fallback only for sparse scans.
3. Re-check the measurements and look at the outlines over the points (top view) on Sample-Layout, kch_cbd.1, the
   TSS indoor/outdoor scan and an airborne file. Watch for new zigzags on noisy roof edges (trees, AC units).

## Other known open points (from the history)

- TSS_Indoor_OutDoor outlines: fixed in 88 (one 456 m² building; the cars' strip and the 23 m² piece were cars).
- Office_TSS (the chat's run of its 85 without Claude Code's gate): the long block merged with the car-park trees; with
  both 85s merged the office's outlines are Claude Code's (1,138 + 460 m2) - check the long block's west side.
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
