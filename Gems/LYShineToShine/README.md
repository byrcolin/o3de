# LYShineToShine: LyShine to Shine upgrader

This Gem migrates UI content authored with the slice-based **LyShine** UI system to the prefab-based
**Shine** UI system. It is a transitional tool: enable it, convert your content, verify, then disable it.

## What it converts

| Input | Output |
|---|---|
| `.slice` files containing UI entities | a `.uiprefab` next to each one (JSON, see `Shine/UiPrefabFile.h`) |
| `.uicanvas` files saved by LyShine (canvas format 1-2) | `.uicanvas` in the Shine canvas format 4, in place |

Non-UI slices are skipped. Canvases already in format 4 are left untouched.

## LyShine and Shine are mutually exclusive

Shine started as a copy of LyShine and keeps LyShine's type ids, so that existing component data loads
unchanged. As a result **a project can enable LyShine or Shine, never both**. Convert a project by switching it
from LyShine to Shine and enabling this Gem; do not enable LyShine at the same time.

Shine refuses to load a canvas that was saved by LyShine. The error names the canvas and points here.

## Prerequisites

- The project enables **Shine** and this Gem, and not LyShine.
- The original LyShine `.slice` files **still exist on disk** and have been processed by the Asset Processor.
  The canvas upgrade instantiates the slice references in each canvas to flatten them into it, so keep the
  slices until the upgrade is done.
- Run the commands in the Editor.

## Upgrade workflow

Run the two console commands from the Editor console, **in this order**:

1. **Convert slices to UI prefabs**:

   ```
   convert_slices <directory_path>
   ```

   Recursively scans `<directory_path>` for `.slice` files containing UI entities and writes a `.uiprefab` next
   to each one, with the same name. Non-UI slices are skipped and reported.

2. **Upgrade canvases**:

   ```
   upgrade_canvases <directory_path>
   ```

   Recursively scans `<directory_path>` for `.uicanvas` files and upgrades the ones saved by LyShine. The elements
   of slice instances in a canvas become plain elements of the canvas. Each instance is also recorded in the
   canvas (as `PrefabInstances`) with the path of the `.uiprefab` that `convert_slices` wrote for its slice; Shine
   keeps that record but does not use it yet.

   Each command prints a report (files scanned / converted / skipped / failed) with per-file failure details.

3. **Verify**: open the upgraded canvases in the UI Editor and check that they load and look right. Let the
   Asset Processor finish processing the changed assets.

4. **Clean up**: once everything is verified, delete the converted `.slice` files and disable this Gem.

## UiSpawner components

A LyShine `UiSpawnerComponent` referenced a dynamic slice. A Shine spawner references a spawnable, and every
`.uiprefab` builds one, named after it (`Foo.uiprefab` builds `Foo.spawnable`). When an old spawner is loaded, its
slice reference is converted to the path of the spawnable built from the `.uiprefab` that `convert_slices` wrote
for that slice, and a warning names both paths. The spawnable is looked up by that path at runtime. Reassign it
in the UI Editor to store its asset id, which also works if you moved or renamed the `.uiprefab`.

## Notes

- Both commands modify or create files **in place**. Use source control (or a backup) so you can diff and
  revert.
- Paths passed to the commands are absolute paths or paths relative to the current working directory of the
  Editor process.
- C++ and Lua code that used LyShine needs to move to Shine as well: `#include <LyShine/...>` becomes
  `#include <Shine/...>`, the `LyShine::` namespace becomes `Shine::`, `Gem::LyShine*` CMake targets become
  `Gem::Shine*`, the UiSpawner `SpawnSlice*` calls become `SpawnSpawnable*`, and spawner tickets are
  `AzFramework::EntitySpawnTicket::Id` values instead of `AzFramework::SliceInstantiationTicket`.
