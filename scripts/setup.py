#!/usr/bin/env python3
"""
Cross-platform setup: create runtime dirs and runtime/mw link to Morrowind Data Files.
Run from repo root: python scripts/setup.py
Requires: config/paths.json (copy from paths.example.json and set morrowind_data path).
"""
import json
import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path


def repo_root() -> Path:
    root = Path(__file__).resolve().parent.parent
    return root


def main() -> int:
    root = repo_root()
    os.chdir(root)

    paths_example = root / "config" / "paths.example.json"
    paths_config = root / "config" / "paths.json"

    if not paths_config.exists():
        if paths_example.exists():
            shutil.copy(paths_example, paths_config)
            print("Created config/paths.json from paths.example.json. Edit it and set morrowind_data path.")
        else:
            print("ERROR: config/paths.example.json not found.", file=sys.stderr)
            return 1
    else:
        print("config/paths.json exists.")

    with open(paths_config, encoding="utf-8") as f:
        paths = json.load(f)

    mw_path = paths.get("morrowind_data") or paths.get("morrowind_data_path") or ""
    runtime_root = root / paths.get("runtime_root", "runtime")
    runtime_mw = runtime_root / "mw"
    cache_dir = root / paths.get("cache_dir", "runtime/cache")
    logs_dir = root / paths.get("logs_dir", "runtime/logs")
    captures_dir = root / paths.get("captures_dir", "runtime/captures")

    for d in (runtime_root, cache_dir, logs_dir, captures_dir):
        d.mkdir(parents=True, exist_ok=True)
        print(f"Ensured: {d}")

    if runtime_mw.exists():
        try:
            target = runtime_mw.resolve()
            print(f"runtime/mw already exists -> {target}")
        except OSError:
            print("runtime/mw already exists")
        return 0

    if not mw_path or not Path(mw_path).is_dir():
        print(f"WARNING: Morrowind Data path missing or not a directory: {mw_path}", file=sys.stderr)
        if platform.system() == "Windows":
            print(f'Create junction manually: cmd /c mklink /J "{runtime_mw}" "{mw_path}"', file=sys.stderr)
        else:
            print(f'Create symlink: ln -snf "{mw_path}" "{runtime_mw}"', file=sys.stderr)
        return 1

    if platform.system() == "Windows":
        # Directory junction (works without admin)
        try:
            subprocess.run(
                ["cmd", "/c", "mklink", "/J", str(runtime_mw), str(Path(mw_path).resolve())],
                check=True,
                capture_output=True,
            )
            print(f"Created junction: runtime/mw -> {mw_path}")
        except subprocess.CalledProcessError:
            print("Junction failed (may need elevated prompt).", file=sys.stderr)
            print(f'Try: cmd /c mklink /J "{runtime_mw}" "{mw_path}"', file=sys.stderr)
            return 1
    else:
        try:
            runtime_mw.symlink_to(Path(mw_path).resolve())
            print(f"Created symlink: runtime/mw -> {mw_path}")
        except OSError as e:
            print(f"Symlink failed: {e}", file=sys.stderr)
            return 1

    print("Setup done. runtime/mw, cache, logs, captures ready.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
