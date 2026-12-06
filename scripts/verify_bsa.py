#!/usr/bin/env python3
"""
Verify BSA archive against the C++ FMwBsa implementation.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Tuple

# Allow importing bsa_common from tools
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools" / "tes3tool"))
from bsa_common import find_bsatool, is_bsatool_rs


def normalize_name(name: str) -> str:
    return name.lower().replace("/", "\\")


def sha1_hex(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def run_game_verify(bsa_path: Path, out_path: Path, game_script: Path) -> int:
    # Check packaged game exists
    # Determine stage dir from game.py logic: REPO/runtime/game_build/Windows/MorrowindUE.exe
    repo_root = Path(__file__).resolve().parent.parent
    stage_exe = repo_root / "runtime" / "game_build" / "Windows" / "MorrowindUE.exe"
    if not stage_exe.is_file():
        print("game.py package is needed")
        return 2
    # Run scripts/game.py run "mw.verify_bsa path=... out=... quit"
    cmd = [
        sys.executable,
        str(game_script),
        "run",
        f"mw.verify_bsa path={bsa_path.resolve()} out={out_path.resolve()} quit",
    ]
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    # game.py returns exit code of the game; we just continue
    return result.returncode


def list_bsa_names(bsa_path: Path, bsatool: str) -> List[str]:
    """The archive's names as bsatool lists them (one name per line, no sizes), normalised like FMwBsa."""
    if is_bsatool_rs(bsatool):
        cmd = [bsatool, str(bsa_path), "list"]
    else:
        cmd = [bsatool, "list", str(bsa_path)]
    result = subprocess.run(cmd, capture_output=True, text=True, encoding="latin-1")
    if result.returncode != 0:
        raise RuntimeError(f"bsatool list failed (exit {result.returncode})")
    # Names may contain spaces: a whole line is one name.
    return [normalize_name(line.strip()) for line in result.stdout.splitlines() if line.strip()]


def extract_and_hash(bsa_path: Path, bsatool: str, name: str, out_dir: Path) -> str | None:
    # bsatool extract
    if is_bsatool_rs(bsatool):
        cmd = [bsatool, str(bsa_path), "extract", "-o", str(out_dir), "-e", name]
    else:
        cmd = [bsatool, "extract", str(bsa_path), name, str(out_dir)]
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode != 0:
        return None
    # find extracted file
    # bsatool may create file with name inside out_dir
    # Try to locate file
    # Search for file with same basename
    candidates = list(out_dir.rglob("*"))
    # Find file that matches name basename
    basename = Path(name).name
    for f in candidates:
        if f.is_file() and f.name.lower() == basename.lower():
            data = f.read_bytes()
            return sha1_hex(data)
    # Fallback: first file
    if candidates:
        f = candidates[0]
        if f.is_file():
            return sha1_hex(f.read_bytes())
    return None


def compare_name_lists(game_names: List[str], bsatool_names: List[str], game_hashes: Dict[str, str], sample_hashes: Dict[str, str]) -> Tuple[int, int, int]:
    missing = [n for n in bsatool_names if n not in game_names]
    extra = [n for n in game_names if n not in bsatool_names]
    differ = 0
    for name, h in sample_hashes.items():
        if name in game_hashes:
            if game_hashes[name] != h:
                differ += 1
    return len(missing), len(extra), differ


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("bsa", type=Path)
    parser.add_argument("--sample", type=int, default=100)
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()

    bsa_path = args.bsa.resolve()
    if not bsa_path.is_file():
        print(f"BSA not found: {bsa_path}", file=sys.stderr)
        return 1

    repo_root = Path(__file__).resolve().parent.parent
    game_script = repo_root / "scripts" / "game.py"

    # Temporary JSON output
    tmp_json = Path(tempfile.mkdtemp()) / "verify.json"
    # Run game verify
    code = run_game_verify(bsa_path, tmp_json, game_script)
    if code != 0:
        # game may exit with non-zero; we still try to read JSON if exists
        pass

    if not tmp_json.is_file():
        print("game.py package is needed")
        return 2

    with open(tmp_json, "r", encoding="utf-8") as f:
        game_data = json.load(f)

    game_names = [normalize_name(n) for n in game_data.get("names", [])]
    game_hashes = {normalize_name(k): v for k, v in game_data.get("sha1", {}).items()}

    bsatool = find_bsatool()
    if not bsatool:
        print("bsatool not found", file=sys.stderr)
        return 2

    bsatool_names = list_bsa_names(bsa_path, bsatool)

    missing = [n for n in bsatool_names if n not in game_names]
    extra = [n for n in game_names if n not in bsatool_names]

    # Sample
    sample_count = min(args.sample, len(bsatool_names))
    rnd = random.Random(args.seed)
    sample_names = rnd.sample(bsatool_names, sample_count)

    temp_dir = Path(tempfile.mkdtemp())
    sample_hashes = {}
    for name in sample_names:
        h = extract_and_hash(bsa_path, bsatool, name, temp_dir)
        if h:
            sample_hashes[name] = h

    # Compare
    differ = 0
    diff_names = []
    for name, h in sample_hashes.items():
        if name in game_hashes:
            if game_hashes[name] != h:
                differ += 1
                diff_names.append(name)
        else:
            differ += 1
            diff_names.append(name)

    print(f"names: game={len(game_names)} bsatool={len(bsatool_names)} missing_in_game={len(missing)} extra_in_game={len(extra)}")
    print(f"sample: {len(sample_hashes)} compared, {differ} differ")
    for n in diff_names:
        print(f"diff: {n}")

    # Cleanup
    try:
        shutil.rmtree(temp_dir, ignore_errors=True)
        tmp_json.unlink(missing_ok=True)
    except Exception:
        pass

    if len(missing) == 0 and len(extra) == 0 and differ == 0:
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
