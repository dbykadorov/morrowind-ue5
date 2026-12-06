# OpenMW Bridge

Optional adapter/wrapper around OpenMW utilities. OpenMW (or compatible tools) is used **only as an external tool** (run as a separate process), not linked into any UE plugin, to avoid GPL and technical coupling.

## bsatool (M0.5 BSA list/extract)

From repo root, run **Python scripts** (no C++ build needed): `python tools/tes3tool/bsa_list.py` and `python tools/tes3tool/bsa_extract.py` — see [tools/tes3tool/README.md](../tes3tool/README.md). Supported options:

### Option 1: bsatool_rs (recommended, cross‑platform)

[Rust implementation](https://github.com/arviceblot/bsatool_rs) of OpenMW's bsatool (TES3/Morrowind BSA only).

**Install (requires [Rust](https://rustup.rs/)):**

```bash
cargo install bsatool_rs
```

The binary is `bsatool_rs` (or `bsatool_rs.exe` on Windows). Add the Cargo bin directory to your PATH, or set the path explicitly (see below).

### Option 2: OpenMW 0.50.0 install (openbsa / bsatool)

If you have **OpenMW 0.50.0** (or similar) installed and it includes **openbsa** or **bsatool** in its folder:

- Put the OpenMW install directory in `config/paths.json` as **`openmw_install_path`** (e.g. `"vendor/OpenMW 0.50.0"` or an absolute path). The scripts look for `openbsa.exe` / `bsatool.exe` (or unix `openbsa` / `bsatool`) in that directory.
- Or place the OpenMW folder under `vendor/` with "openmw" in the name (e.g. `vendor/OpenMW 0.50.0`). The tools automatically search such directories for `openbsa` / `bsatool`.

### Option 3: Path from config

In `config/paths.json` (repo root), set the full path to the bsatool executable:

```json
"openmw_bsatool_path": "C:\\Users\\You\\.cargo\\bin\\bsatool_rs.exe"
```

(Use forward slashes or escaped backslashes; leave empty to rely on PATH.)

### Option 4: Environment variable

Set `TES3TOOL_BSATOOL` to the full path of the bsatool (or bsatool_rs) executable. This overrides config.

### If bsatool is not found

When you run the Python BSA scripts without a configured bsatool, you'll see:

```
tes3tool: bsatool not found. Set TES3TOOL_BSATOOL or openmw_bsatool_path in config/paths.json, ...
```

Fix by installing bsatool_rs and adding it to PATH, or by setting one of the options above.

---

Do **not** link OpenMW code into TES3Runtime or other UE plugins.
