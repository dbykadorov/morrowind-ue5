# Shared helpers for bsa_list.py and bsa_extract.py (find bsatool, CLI detection).
# Not intended to be run directly.

from __future__ import annotations

import json
import os
import shutil
from pathlib import Path
from typing import Optional


def find_repo_root() -> Path:
    """Repo root = directory containing config/paths.json."""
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


def find_bsatool() -> Optional[str]:
    """Return path to bsatool executable, or None if not found.
    Order: TES3TOOL_BSATOOL env -> config (openmw_bsatool_path, bsatool_path) ->
    config openmw_install_path (openbsa/bsatool) -> vendor/OpenMW* -> PATH.
    """
    env = os.environ.get("TES3TOOL_BSATOOL", "").strip()
    if env and Path(env).is_file():
        return env

    root = find_repo_root()
    paths_file = root / "config" / "paths.json"
    if paths_file.exists():
        with open(paths_file, encoding="utf-8") as f:
            paths = json.load(f)
        for key in ("openmw_bsatool_path", "bsatool_path"):
            p = paths.get(key, "").strip()
            if p and Path(p).is_file():
                return p
        # OpenMW install dir (e.g. vendor/OpenMW 0.50.0 or Program Files)
        install = paths.get("openmw_install_path", "").strip()
        if install:
            install_path = (root / install) if not Path(install).is_absolute() else Path(install)
            for name in ("openbsa.exe", "bsatool.exe", "openbsa", "bsatool"):
                exe = install_path / name
                if exe.is_file():
                    return str(exe.resolve())

    # vendor/OpenMW* (e.g. vendor/OpenMW 0.50.0)
    vendor = root / "vendor"
    if vendor.is_dir():
        for d in vendor.iterdir():
            if d.is_dir() and "openmw" in d.name.lower():
                for name in ("openbsa.exe", "bsatool.exe", "openbsa", "bsatool"):
                    exe = d / name
                    if exe.is_file():
                        return str(exe.resolve())

    for name in ("bsatool", "bsatool_rs"):
        exe = shutil.which(name)
        if exe:
            return exe
    return None


def is_bsatool_rs(bsatool_path: str) -> bool:
    """True if executable is bsatool_rs (different CLI from OpenMW bsatool)."""
    return "bsatool_rs" in bsatool_path.lower()


BSATOOL_NOT_FOUND_MSG = (
    "bsatool not found. Set TES3TOOL_BSATOOL or openmw_bsatool_path in config/paths.json, "
    "or openmw_install_path (dir with openbsa/bsatool), or install bsatool_rs (cargo install bsatool_rs).\n"
    "See tools/openmw_bridge/README.md for setup."
)
