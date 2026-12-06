# Cell cache, version 2

File `runtime/cache/cells/<grid_x>_<grid_y>.cell.json`. Written by the `extract` stage
(`tools/tes3tool/extract_cell.py`), read by the `convert` and `assemble` stages.

| Field | Type | Description |
|---|---|---|
| `format_version` | number | 2 |
| `source_esms` | strings | files actually read during extraction |
| `cell_name` | string | cell name from the ESM, may be empty |
| `grid` | `{x, y}` | cell coordinates in the exterior grid |
| `refs` | list | references to objects |
| `land` | object or `null` | cell landscape |

Reference: `id`, `base_id`, `record_type` (object record type: STAT, DOOR, CONT, ACTI,
LIGH, NPC_, and so on; empty string if the object was not found), `model_path`
(NIF path relative to `meshes`, may be empty), `pos` (`{x, y, z}` in Morrowind
units), `rot` (`{x, y, z}` in degrees), `scale`.

Landscape: `heights` - 65 rows of 65 heights in Morrowind units, `heights[y][x]`,
grid step 128 units; `colors` - 4225 RGB triples in the range 0..1 in the same order;
`normals` - 65 rows of 65 normals, each a triple of signed bytes `[nx, ny, nz]`;
`textures` - 16 rows of 16 texture file names, `textures[y][x]`, one cell
covers a 4x4 block of the height grid (512 units), the texture repeats once per cell.

Coordinates and angles are stored in the Morrowind system. Conversion to the Unreal
system is done only by `tools/tes3tool/coords.py`.
