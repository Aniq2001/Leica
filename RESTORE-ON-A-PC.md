# Getting this project back on a PC

This private repository holds Leica Cloud Mapper (built on CloudCompare), moved from `C:\cc-git\Leica` on 2026-12-17.

In Git Bash:

```bash
git clone -c core.longpaths=true https://github.com/Aniq2001/Leica.git
cd Leica
git submodule update --init --recursive      # stops at a sub-project changed by us: expected
for p in plugins/core/IO/MeshIO plugins/core/Standard/qColorimetricSegmenter plugins/core/Standard/qMPlane plugins/core/Standard/qTreeIso plugins/core/Standard/qVoxFall; do
  git submodule update --init "$p" || true
  git -C "$p" fetch https://github.com/Aniq2001/Leica.git extras
done
git submodule update --init --recursive --force      # now it finishes
```

Then build it as BUILD.md says.

Branches:
- `leica`: the newest work. `leica-ai`, `chat-updates`: the other two lines of work.
- `extras`: keeps our changes to the five sub-projects and nine older commits that were on no branch. Its files are the
  VS Code settings of the old folder and `qaniqai_build.txt`.

A commit message with `[skip ci]` keeps GitHub from starting the CloudCompare builds in `.github/workflows`.
