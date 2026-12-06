# Pipeline cache: materials and textures

Everything listed here lives in `runtime/cache/` (not in git) and is recreated by the
`tools/pipeline.py build` command. The cell cache format is described separately: [cell-cache-v3.md](cell-cache-v3.md).

## Scene description

File `config/scenes/<name>.json`.

| Field | Description |
|---|---|
| `name`, `level_name` | scene name; `level_name` is no longer used by the game (the key still remains in the config and is required) |
| `cells` | list of exterior cells `[x, y]` or the string `"all_exterior"`: all exterior cells of `Morrowind.esm`. In the scene description in the cache there is always an explicit list |
| `exterior_files` | optional key (step 29): list of file names in load order. With `cells: "all_exterior"` only those exterior cells are taken that defines one of these files (the first file that created the cell). Without the key - all exteriors, as before. `vvardenfell.json` specifies `["Morrowind.esm"]`, so the Solstheim cells from Bloodmoon.esm do not enter the scene; a later file that modified a Vvardenfell cell still modifies it |
| `interiors` | optional key: `"all"` (all interiors of `Morrowind.esm`) or a list of interior names; default `[]`. Any other value is a scene error |
| `player_start` | start point in Morrowind units: `x`, `y`, `z`, `rot_z` |
| `skip_models` | models that are not placed into the scene |
| `no_collision_models` | models for which walking collision is disabled |
| `allowed_missing_models` | models whose absence does not stop the pipeline checks; the game drops references to such models and counts them in the final load line (`dropped`) |
| `allowed_missing_textures` | optional key: textures whose absence does not stop the build (the slot stays with a neutral material) |
| `water` | not read: the sea is part of the map `/Game/World/Exterior` |

## Scene description: `scenes/`

`scenes/<name>.json` is written by the `extract` stage; it is read by the game.

```json
{
 "format_version": 2,
 "name": "seyda_neen",
 "cells": [[-2, -9]],
 "player_start": {"x": 1.0, "y": 2.0, "z": 3.0, "rot_z": 300.0},
 "skip_models": ["chimney_smoke02.nif"],
 "no_collision_models": ["f/flora_grass_01.nif"],
 "index": {
  "interiors": [{"name": "Seyda Neen, Census and Excise Office",
                 "file": "interior/seyda_neen_census_and_excise_office_aefcae0a.cell.json"}],
  "exterior_names": [{"name": "Seyda Neen", "grid": [-2, -9]}]
 }
}
```

- `format_version` - 2.
- `cells` - exterior grid pairs.
- `player_start` - a point in Morrowind units, `rot_z` in degrees.
  The player angle in UE: `player_yaw_ue(rot_z) = rot_z - 90` (`coords.py`, `MwCoords`); at `rot_z = 0` the player looks
  along the Morrowind Y axis. This is the current rule: it has not been visually verified yet and awaits acceptance by the owner.
- `skip_models` - model keys in lowercase (sorted).
- `no_collision_models` - model keys without walking collision, in lowercase (sorted). The game
  splits the cell's mesh groups by these and by record type (`MwHasCollision`); without the field all
  `STAT`, `DOOR`, `ACTI`, `CONT` get collision.
- `index.interiors` - the scene's interiors by name: `name`, `file` (path relative to `cells/`) and `entry` - `pos` and `rot`
  of the destination point of the first door into this interior, except for `Marker_*.nif` markers (island cells by grid, then interiors by name) or `null`
  (scene description format 3).
- `index.exterior_names` - named island cells: `name` and `grid` `[x, y]`; for a name spanning several
  cells the first grid by sorting of the `(x, y)` pairs is taken.

## Model: `meshes/<key>.glb` and neighboring files

The model key is the NIF path relative to `meshes/` in lowercase, for example
`x/ex_de_ship.nif`. The terrain key is `terrain/terrain_<x>_<y>.glb`.

- `<name>.glb` - one mesh in the cache coordinate system (see `tools/tes3tool/coords.py`).
- `<name>.meta.json` - a marker of successful conversion: the source hash and the converter version.
  A model without this file is considered unconverted.
- `<name>.materials.json` - material description:

```json
{"slots": {"mw_ccde5bc67c60": {
  "texture": "textures/tx_wood_brown_posts_02.tga",
  "alpha": "opaque",
  "alpha_threshold": null,
  "vertex_colors": false,
  "two_sided": false}}}
```

The slot name matches the material name in the GLB and the material slot in the UE asset.
For a model it is `mw_<12 hexadecimal characters of the description hash>`: identical materials
get one name and are merged into one slot. For terrain it is `land_<texture key>`.
`texture` - the texture file name as the game looks it up (an empty string means there is no texture);
`alpha` - `opaque`, `test`, or `blend`.

## Texture: `textures/<key>.png` and `<key>.json`

The texture key is the path relative to `textures/` without the extension, in lowercase,
with characters outside `a-z0-9_/` replaced by `_`. The texture is looked up under the named extension,
then as `.dds`, `.tga`, `.bmp`.

```json
{"src_sha1": "...", "version": 1, "source": "textures/tx_bc_leaves_02.tga",
 "width": 256, "height": 256,
 "alpha": {"opaque": 0.27, "clear": 0.42, "partial": 0.31}}
```

`alpha` - pixel fractions: opaque, fully transparent, and the rest. They are used to
choose the material kind (`tools/tes3tool/materials.py`): a semi-transparent NIF material
whose texture has at least 5% fully transparent pixels becomes masked.

## Reports: `reports/`

`extract.json`, `convert.json` - the stage result. `convert_meshes.blender.log` - the Blender log.
The game logs (build, packaging, tests, launch) live in `reports/game/`.