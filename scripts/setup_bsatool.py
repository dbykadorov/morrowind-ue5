#!/usr/bin/env python3
"""
Ensure bsatool is available for bsa_list.py / bsa_extract.py.
Uses Rust (cargo install bsatool_rs) if available; finds cargo in PATH or ~/.cargo/bin.
Run from repo root: python scripts/setup_bsatool.py
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path


def find_repo_root() -> Path:
    cur = Path(__file__).resolve().parent
    for _ in range(5):
        if (cur / "config" / "paths.json").exists():
            return cur
        if (cur / "config" / "paths.example.json").exists():
            return cur
        parent = cur.parent
        if parent == cur:
            break
        cur = parent
    return cur


def find_cargo() -> str | None:
    """Cargo from PATH or standard install path (~/.cargo/bin)."""
    exe = shutil.which("cargo")
    if exe:
        return exe
    cargo_home = Path(os.environ.get("CARGO_HOME", Path.home() / ".cargo"))
    for name in ("cargo.exe", "cargo"):
        p = cargo_home / "bin" / name
        if p.is_file():
            return str(p)
    return None


def main() -> int:
    repo_root = find_repo_root()
    config_path = repo_root / "config" / "paths.json"
    print(f"Repo root: {repo_root}")

    # Already configured and file exists?
    if config_path.exists():
        with open(config_path, encoding="utf-8") as f:
            config = json.load(f)
        for key in ("openmw_bsatool_path", "bsatool_path"):
            path = (config.get(key) or "").strip()
            if path and Path(path).is_file():
                print(f"bsatool already set: {path}")
                return 0

    # Need to get bsatool via cargo install bsatool_rs
    cargo = find_cargo()
    if not cargo:
        print("Cargo not found (PATH or ~/.cargo/bin).")
        print("Install Rust: https://rustup.rs — then run this script again.")
        return 1

    print("Installing bsatool_rs (cargo install)...")
    r = subprocess.run([cargo, "install", "bsatool_rs"], capture_output=True, text=True)
    if r.returncode != 0:
        print("cargo install failed:", r.stderr or r.stdout)
        return 1

    cargo_bin = Path(cargo).parent
    exe_name = "bsatool_rs.exe" if sys.platform == "win32" else "bsatool_rs"
    bsatool_path = cargo_bin / exe_name
    if not bsatool_path.is_file():
        print(f"Expected {bsatool_path} not found.")
        return 1

    bsatool_path_str = str(bsatool_path.resolve())
    print(f"Found: {bsatool_path_str}")

    if not config_path.exists():
        print("config/paths.json not found; create from config/paths.example.json first.")
        return 1

    with open(config_path, encoding="utf-8") as f:
        config = json.load(f)
    config["openmw_bsatool_path"] = bsatool_path_str
    with open(config_path, "w", encoding="utf-8") as f:
        json.dump(config, f, indent=2, ensure_ascii=False)
    print("Wrote openmw_bsatool_path to config/paths.json.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
