# Leica Cloud Mapper — notes for Claude Code (whole source tree)

**Leica Cloud Mapper** is CloudCompare 2.14 built from source on Windows, renamed and restyled, plus plugins written
for it. The user (Aniq, PhD student) uses it for drone, airborne and street scans. Leica Geosystems gave the company
permission to use its name and logo. CloudCompare is GPL: the "Based on CloudCompare · GNU GPL" line on the splash /
About banner must stay, and if the installer is given to anyone the modified source must be offered too.

More notes:
- `plugins/core/Standard/qAniqAI/CLAUDE.md` + `HANDOVER.md`: the AI assistant plugin (most of the work), what is in progress.
- `doc/leica/handover-2026-09-28.md`: the rebranding (menus, icons, theme), every own plugin, updates 1-36, the
  installer, gotchas. Older than the code in places (e.g. its "full reconfigure" command - see Build).

## Git

- `origin` is the public CloudCompare repository. **Never push.** Everything stays local.
- `master` = upstream CloudCompare at fe5a0187, untouched. Branch **`leica`** = all our changes on top of it.
  Commit new work on `leica` (or a branch from it). `git diff master` shows everything we changed.
- Four submodules carry our icon changes on their own local `leica` branch: `qColorimetricSegmenter`, `qMPlane`,
  `qTreeIso` (also `include/knncpp.h`: `#include <cassert>` so it compiles with MSVC), `qVoxFall`. Running
  `git submodule update` puts them back on upstream commits (detached) - `git -C <submodule> switch leica` returns.
- Line endings: `core.autocrlf=true`; the warnings about LF -> CRLF are harmless.
- An `install_updateNN.cmd` made in a Claude chat copies its whole zip over `plugins/core/Standard/qAniqAI` (sources,
  CMakeLists, docs, CLAUDE.md), so one made from older sources silently undoes later work. Check `git status` at the
  start of a session; commit what is there before changing anything, so it can always be recovered.

## Paths on this PC

| What | Where |
|---|---|
| Source (this folder) | `C:\cc-git\CloudCompare` |
| Build folder (Visual Studio 17 2022, x64, Release) | `C:\cc-git\CloudCompare\build` |
| Installed app (install prefix `C:/CloudCompare`) | `C:\CloudCompare\CloudCompare\LeicaCloudMapper.exe`, plugins in `...\plugins` |
| Second installed copy (full setup, Program Files) | registry uninstall key `{246546F3-5864-4C15-87E9-CA3B8B872C4A}_is1`, InstallLocation |
| Qt | `C:\Qt\6.11.2\msvc2022_64` |
| vcpkg (laszip3, eigen3) | `C:\vcpkg` |
| User settings, Gemini API key | registry (QSettings, under the app name) |
| AI teaching file / run logs | `Documents\Leica Cloud Mapper\` |
| The user's scans | `C:\Users\User\Downloads` (kch_cbd.1.las, kch_cbd_2.las, Sample-Layout.bin, ...) |
| Blender build (ANIQBLENDER) - separate project | `C:\blender-git\blender` |

## Build and install

From a "x64 Native Tools Command Prompt for VS 2022" (cmake is also on the PATH of a normal shell):

```
cd /d C:\cc-git\CloudCompare
cmake --build build --config Release --parallel                                   (everything)
cmake --build build --config Release --target QANIQAI_PLUGIN QDSMTODTM_PLUGIN --parallel   (just the AI plugins)
cmake --install build --config Release
```

- **Close LeicaCloudMapper.exe first.** `LNK1104` or "Permission denied" during build/install is always this.
- The exe in `build\qCC\Release\` does not start ("no Qt platform plugin"): always run the installed one.
- Re-configure with `cmake -S . -B build` (keeps the cache) after adding a source file, a plugin, or a file in a
  `.qrc`. **Do not** paste the long "full reconfigure" command from the 28 Sep handover: it switches PoissonRecon
  off, which is now on (the AI's "make a 3D model" needs it).
- Switching a plugin OFF does not remove it: `cmake --install` never deletes, so delete its DLL from
  `C:\CloudCompare\CloudCompare\plugins` by hand.
- Stale objects: if an edit is in the source but not in the app, delete that file's `.obj` under `build\` (or the
  plugin's `*.dir` / `*_autogen` folders) and rebuild. It has happened several times.
- After installing, copy changed DLLs over the Program Files copy too if the user runs that one (needs admin).
- Windows caches exe icons: a changed icon can look unchanged (`ie4uinit.exe -show`).

## What we changed in CloudCompare itself

| Change | Where |
|---|---|
| Name / exe `LeicaCloudMapper.exe` | `project( LeicaCloudMapper ... )` in `qCC/CMakeLists.txt`; strings in `qCC/mainwindow.cpp`, `ccApplication.cpp`, `ccAboutDialog.cpp`, `ui_templates/*.ui`, `pluginManager/*`, `libs/qCC_io/*/BinFilter.*` ("Leica Cloud Mapper entities (*.bin)"), LAS `generating_software` |
| Theme "Leica Dark" (default): Fusion + graphite palette + Leica red | `setAppStyle` in `libs/CCAppCommon/src/ccApplicationBase.cpp`, stylesheet `qCC/leica/leica_dark.qss`. A `leica_dark.qss` next to the exe overrides the built-in one (for tweaking; delete it afterwards) |
| 3D view background red fading to black | `defaultBkgColor` in `libs/qCC_db/include/ccColorTypes.h` |
| ~190 icons redrawn (light grey + Leica red), same file names | `qCC/images`, plugin `images/` folders. `git checkout master -- qCC/images` restores the originals |
| Menus: Display renamed View; Plugins renamed Extensions; Help trimmed (no Help / About plugins) | `qCC/ui_templates/mainWindow.ui`, `qCC/pluginManager/ccPluginUIManager.cpp` |
| "Leica Cloud Mapper" in file headers written by the app (PLY, MTL) and in messages | `PlyFilter.cpp`, `ccMaterialSet.cpp`, `ccTranslationManager.cpp`, `ccPluginInfoDlg.cpp` |
| LAS save: extended point formats (6-10) default to LAS 1.4 (was falling back to 1.2 format 0: no colours, no classes) | `plugins/core/IO/qLASIO/src/LasDetails.cpp` |
| CSF plugin got an icon | `plugins/core/Standard/qCSF/info.json`, `qCSF.qrc` |

## Our own plugins (`plugins/core/Standard/`, each added by a line in that folder's `CMakeLists.txt`)

| Plugin | What it does |
|---|---|
| `qAniqAI` (ON) | "Gemini AI Assistant" chat panel: most features. Has its own CLAUDE.md / HANDOVER.md |
| `qDsmToDtm` (ON) | Extensions menu "DSM to DTM" with a settings dialog; runs the same code as qAniqAI |
| `qBatch` (ON) | Batch processor: same SOR filter / subsample / format conversion on every cloud in a folder |
| `qLayout` (ON) | Slice at a height, trace outlines, Douglas-Peucker, polylines + DXF |
| `qDTM` (OFF) | Grid a ground cloud to Arc ASCII / Surfer / XYZ, hillshade. Superseded by the AI's DTM tools |

Other plugins in the build: CSF, CANUPO, Cloud Layers, Colorimetric Segmenter, MPlane, TreeIso, VoxFall,
PoissonRecon, EDL + SSAO, IO: Core, Additional, CSV matrix, LAS. Switched OFF at the boss's request (Task 2) - do not
turn back on without asking: Animation, Broom, Compass, Facets, Hough Normals, HPR, M3C2, PCV, RANSAC_SD, SRA.
`CCCORELIB_USE_CGAL` is OFF (no 2.5D Delaunay; the AI falls back to nearest). Adding CGAL makes the binary GPL v3
(see the 28 Sep handover).

## Two editions: user (licence dongle) and developer (4 Nov 2026)

| | User edition (given to users) | Developer edition (the user's own, never given out) |
|---|---|---|
| CMake | `LCM_EDITION=user`, build folder **`build_user`** (made with `-C leica/licence/user-edition.cmake`) | `LCM_EDITION=dev` (default), build folder `build` |
| Dongle | ROCKEY4ND with its "DLIC" licence required at the start (command line too); unplugged = every window locked under a "SOFTWARE LOCKED" box (Retry with it back: unlocked, work kept; Cancel / x: closed) | none |
| Tripo | not compiled in (`LCM_WITH_TRIPO=0`: no button, key, settings, AI instructions; `ccTripo.cpp` left out) | in |
| Credits and tokens | not compiled in (`LCM_WITH_USAGE=0`: no button, window, "credits" operation, token count; `ccAiUsage.cpp` left out) | in |
| Installed to | `C:\CloudCompare\UserEdition\CloudCompare` (only `LeicaCloudMapper.exe` + `Rockey4ND_X64.dll`) | `C:\CloudCompare\CloudCompare` |
| Setup | `C:\Leica Installer\LeicaCloudMapper-User.iss`, AppId `{246546F3-...}` (the old one) | `LeicaCloudMapper-Developer.iss`, own AppId `{4838B227-...}` |

- Both setups: `leica\licence\make_setups.ps1` (builds + installs both trees, checks the hashes, that the user folder
  has no other exe and its AI DLLs no "tripo", then compiles both). Output `C:\installer-output\LeicaCloudMapper-2.14-{User,Developer}-Setup.exe`.
- Licence code: `leica/licence/` - `DongleGuard.*` + `DongleGuardConfig.h` copied from the developer kit
  (`Downloads\Telegram Desktop\software-2-developer-kit`; the config holds the dongle's read passwords: never print
  it), `LcmLicence.*` (start check with Try again / Exit; a watch thread: Windows' device-removal message + a look
  every second for `VID_096E&PID_0006`, the full licence every minute; failure = the windows locked with Retry / Cancel
  - the friend's DongleGuard.hpp behaviour, chosen by the user; Cancel = `TerminateProcess` + a note for the next start).
  The public key is the one from `software-2-developer-kit (2)` (4 Nov 09:55): the friend made a new key; a licence
  signed with another key fails as BadSignature, and each new key needs a rebuild. `Rockey4ND_X64.dll` is loaded only if its SHA-256 is Feitian's signed one (a new DLL needs its hash
  in `LcmLicence.cpp`). Called from `qCC/main.cpp` and the two AI plugins' `getActions` (`LcmLicence::ForPlugin`).
- Every new Tripo line in the AI goes inside `#if LCM_WITH_TRIPO`. Build both trees after AI changes.
- `C:\CloudCompare\CloudCompare` also holds `LeicaCloudMapper_Core.exe`, `LeicaCloudMapperLauncher.exe`,
  `DongleChecker.exe` from an earlier dongle attempt (3 Nov): not used, left out of both setups.

## Installer

Kept outside the source tree, in **`C:\Leica Installer`**: `LeicaCloudMapper.iss`, `THIRD-PARTY-NOTICES.txt`,
`GPL-2.0.txt`, `vc_redist.x64.exe` (the .iss expects the other three next to it). Compiler: Inno Setup 7
(`C:\Program Files\Inno Setup 7\ISCC.exe`). Output: `C:\installer-output\LeicaCloudMapper-2.14-Setup.exe`.

- It packs everything in `C:\CloudCompare\CloudCompare` (so build + install first), minus debug files and a
  leftover `leica_dark.qss`. AppId `{246546F3-5864-4C15-87E9-CA3B8B872C4A}` must never change (upgrades rely on it).
- Build it: `"C:\Program Files\Inno Setup 7\ISCC.exe" "C:\Leica Installer\LeicaCloudMapper.iss"`.
- No licence page in the wizard (boss's request); the notices and GPL text ship in the app folder instead.
  `THIRD-PARTY-NOTICES.txt` offers the source on request from the publisher (Philoentree IT Digital Sdn. Bhd.).

## Conventions

- Upstream code style: `.clang-format` / `.editorconfig` (tabs). Match the file being edited; the own plugins have
  their own style (see qAniqAI's CLAUDE.md).
- Qt 6 with `QStringBuilder`: wrap ternaries mixing `QString` / `QStringLiteral` sums in `QString(...)`.
- No automated tests for the app. Test by building, installing and running on the user's scans; check the console
  and the DB tree. Plain-C++ modules (qAniqAI's `ccBuildingOutlines`, `ccTerrainTools`, ...) can be tested alone.

## The user

- Short informal messages ("can you improve the outline?"). Answer in plain words, say the exact steps or prompt
  to type, show before / after pictures when something visual changed.
- Tests by opening their own scans in the app and reports problems with screenshots.
- Their scans are their own data: never upload or share them or pictures of them.
