# Cell cache, version 3

File `runtime/cache/cells/<grid_x>_<grid_y>.cell.json` for island cells and
`runtime/cache/cells/interior/<key>.cell.json` for interiors. Written by the `extract`
stage (`tools/tes3tool/extract_cell.py`), read by the `convert` stage and the game.
Version 3 adds interiors, lights and doors on top of version 2; the version 2 fields
are unchanged.

Interior key (`scene.interior_key`): the cell name in lowercase, runs of characters
outside `[a-z0-9]` replaced by a single `_`, plus `_` and the first 8 characters of the
SHA-1 of the original name (UTF-8). Names that collide after the replacement
(`Ald'ruhn` and `Ald-ruhn`) get different keys. The list of interiors and their files
is in the `index` field of the scene description ([pipeline-cache.md](pipeline-cache.md)).

| Field | Type | Description |
|---|---|---|
| `format_version` | number | 3 |
| `source_esms` | strings | files actually read during extraction |
| `cell_name` | string | cell name from the ESM, may be empty |
| `grid` | `{x, y}` or `null` | cell coordinates in the exterior grid; `null` for interiors |
| `interior` | object or `null` | `null` for island cells; for interiors the environment (below) |
| `refs` | list | references to objects |
| `npcs` | list | references to `NPC_` (step 14): the cell's people |
| `creatures` | list | references to `CREA` and `LEVC` (step 15): the cell's creatures |
| `land` | object or `null` | cell landscape; `null` for interiors |

Reference: `id`, `base_id`, `record_type` (object record type: STAT, DOOR, CONT, ACTI,
LIGH, NPC_, and so on; empty string if the object was not found), `model_path`
(NIF path relative to `meshes`, may be empty), `pos` (`{x, y, z}` in Morrowind
units), `rot` (`{x, y, z}` in degrees), `scale`. Optional fields:

| Field | Where | Description |
|---|---|---|
| `light` | only on a reference to a `LIGH` whose record was found | `radius` (Morrowind units), `color` (RGB 0..1, the record's alpha is not used), `flags`: `negative`, `flicker`, `flicker_slow`, `pulse`, `pulse_slow`, `off_by_default` (booleans, from `LHDT`) |
| `door` | only on a reference with a destination point | `pos` (`{x, y, z}`), `rot` (`{x, y, z}` in degrees, same as the reference), `cell` - destination interior name or `null` if the door leads to the island |

A reference to a `LIGH` without a model is not skipped: it provides light only.

People and creatures are actors, not geometry, so they have their own list next to
`refs` (same order as in `refs`). List entry: `id`, `base_id`, `pos`,
`rot`, `scale` - without `record_type` and `model_path`: a person's model is
assembled from race parts, while a creature's model is given by its `CREA` record
(or the `CREA` record chosen by a `LEVC` list). A `LEVC` reference names a leveled
list, not a creature: the record selection rule is OpenMW's `getLevelledItem`
(`vendor/OpenMW-src/levelledlist.hpp`), `tools/tes3tool/leveled.py` and
`Data/MwLeveled.h`. A cache written before step 14 or 15 lacks the corresponding
field; the game warns and takes the actors from the ESM.

Interior environment `interior`: `name`, `ambient`, `sunlight`, `fog_color` (RGB 0..1),
`fog_density`, `water_height` (Morrowind units) or `null` if the cell has no water.

Landscape: `heights` - 65 rows of 65 heights in Morrowind units, `heights[y][x]`,
grid step 128 units; `colors` - 4225 RGB triples in the range 0..1 in the same order;
`normals` - 65 rows of 65 normals, each a triple of signed bytes `[nx, ny, nz]`;
`textures` - 16 rows of 16 texture file names, `textures[y][x]`, one cell
covers a 4x4 block of the height grid (512 units), the texture repeats once per cell.

Coordinates and angles are stored in the Morrowind system. Conversion to the Unreal
system is done only by `tools/tes3tool/coords.py`.
