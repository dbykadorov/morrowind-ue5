# tes3tool

The scene pipeline (`tools/pipeline.py`) uses the modules in this folder: `extract_cell.py`,
`convert_meshes.py` with `blender_nif_to_glb.py`, `terrain.py`.
It reads BSA archives natively (`bsa_reader.py`); `bsa_list.py` and `bsa_extract.py` are standalone
utilities that call an external bsatool.

CLI for the Morrowind → cache pipeline (without UE). Currently: BSA commands (bridge via an external bsatool) + Python scripts (scan, extract_cell).

## BSA: Python scripts (recommended)

Listing and extracting from a BSA is done with **Python scripts** — no C++ build required. From the **repository root**:

- **List paths inside a BSA:**
  ```bash
  python tools/tes3tool/bsa_list.py <path_to_bsa> [--limit N] [--filter SUBSTR]
  ```
- **Extract a single file:**
  ```bash
  python tools/tes3tool/bsa_extract.py <path_to_bsa> "<path_inside_bsa>" --out <output_path>
  ```

Examples (BSA path: `runtime/mw/Morrowind.bsa` if `runtime/mw` exists, otherwise the full path from `morrowind_data_path` in `config/paths.json`, e.g. `"<Data Files>/Morrowind.bsa"`):
- `python tools/tes3tool/bsa_list.py runtime/mw/Morrowind.bsa --limit 20`
- `python tools/tes3tool/bsa_extract.py runtime/mw/Morrowind.bsa "meshes/f/furn_com_table_01.nif" --out runtime/captures/furn_com_table_01.nif`

bsatool path: the `TES3TOOL_BSATOOL` environment variable or `config/paths.json` (keys `openmw_bsatool_path` / `bsatool_path`), otherwise a search in PATH (`bsatool`, `bsatool_rs`). Details — [tools/openmw_bridge/README.md](../openmw_bridge/README.md).

**If you see "bsatool not found":** run `python scripts/setup_bsatool.py` once. The script looks for `cargo` in PATH or in `~/.cargo/bin` and installs bsatool_rs, then writes the path into `config/paths.json`. If Rust is not installed — install it from [rustup.rs](https://rustup.rs) and run the script again.

## CLI contract (M0.5)

### Exit codes

- `0` — success
- `1` — input data error / not found (BSA, entry, invalid path)
- `2` — parsing error or external tool error (bsatool not found / failed to start)

### bsa_list.py

```
python tools/tes3tool/bsa_list.py <path_to_bsa> [--limit N] [--filter SUBSTR]
```

Prints the paths inside the BSA (one per line). Options: `--limit N` — at most N lines; `--filter SUBSTR` — only paths containing the substring.

### bsa_extract.py

```
python tools/tes3tool/bsa_extract.py <path_to_bsa> "<path_inside_bsa>" --out <output_path>
```

Extracts a single file from the BSA to the specified path. The directory for `--out` is created if needed. Paths inside the BSA support both `\` and `/`; comparison is case-insensitive.

## Dependency: bsatool

The `bsa-list` and `bsa-extract` commands call the external **bsatool** utility (e.g. [bsatool_rs](https://github.com/arviceblot/bsatool_rs) or one from an OpenMW build). Path configuration — see [tools/openmw_bridge/README.md](../openmw_bridge/README.md).

## Manual integration run (M0.5)

After configuring bsatool (see above), from the **repository root** with `runtime/mw` → Data Files available:

1. List paths (first 20):
   ```bash
   python tools/tes3tool/bsa_list.py runtime/mw/Morrowind.bsa --limit 20
   ```
2. Extract a single file (path from the output of step 1):
   ```bash
   python tools/tes3tool/bsa_extract.py runtime/mw/Morrowind.bsa "meshes/f/furn_com_table_01.nif" --out runtime/captures/furn_com_table_01.nif
   ```

Success: a non-empty extracted file appears in `runtime/captures/` (or at the specified `--out`).

## Common errors

| Message | Cause | Fix |
|-----------|--------|--------|
| `bsatool not found` | The bsatool utility is not in PATH and not set in config / env | Install bsatool_rs (`cargo install bsatool_rs`) and add it to PATH, or set `openmw_bsatool_path` in `config/paths.json`, or `TES3TOOL_BSATOOL` in the environment |
| `BSA not found` | The .bsa path does not exist or is inaccessible | Check the BSA path; if needed run `python scripts/setup.py` for `runtime/mw`, or specify the full BSA path from `morrowind_data_path` |
| `bsatool list failed (exit N)` | bsatool exited with an error (corrupted BSA or incompatible format) | Make sure the BSA is from TES3 (Morrowind); other formats require a different tool |
| `Entry not found` / `extract failed` | The path inside the BSA was not found (case, slashes) | Use the path from the `bsa-list` output; inside the BSA it is often lowercase with backslashes |
| `output path invalid or file not created` | After extract the file did not appear at the expected path | Check write permissions for the `--out` directory; bsatool_rs writes to `<out_dir>/<entry_path>` (full path) |

## First commands (order)

1. **bsa_list.py** — print paths (verify BSA reading).
2. **bsa_extract.py** — extract a single file as a check.

After that, the ESM parser + model_path will have the answer to "where is the file?" — inside the BSA.

Before bsatool is configured, for manual inspection see [docs/formats/bsa-tools.md](../../docs/formats/bsa-tools.md).