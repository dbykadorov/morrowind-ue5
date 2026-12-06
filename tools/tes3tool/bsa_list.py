#!/usr/bin/env python3
"""
List paths inside a Morrowind BSA via external bsatool (bsatool_rs or OpenMW bsatool).
Run from repo root: python tools/tes3tool/bsa_list.py <path_to_bsa> [--limit N] [--filter SUBSTR]
Exit: 0 success, 1 input/not found, 2 tool error.
"""
import argparse
import subprocess
import sys
from pathlib import Path

# Allow importing bsa_common when run from repo root or from this directory
sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_common import BSATOOL_NOT_FOUND_MSG, find_bsatool, is_bsatool_rs


def normalize_path(s: str) -> str:
    return s.replace("\\", "/").lower()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="List paths inside a BSA (via bsatool).",
        epilog="Exit: 0 success, 1 BSA not found, 2 bsatool error.",
    )
    parser.add_argument("path_to_bsa", help="Path to .bsa file")
    parser.add_argument("--limit", type=int, default=0, help="Max number of lines to output")
    parser.add_argument("--filter", default="", help="Only show paths containing this substring")
    args = parser.parse_args()

    bsa_path = Path(args.path_to_bsa)
    if not bsa_path.is_file():
        print(f"tes3tool: BSA not found: {bsa_path}", file=sys.stderr)
        return 1

    bsatool = find_bsatool()
    if not bsatool:
        print(f"tes3tool: {BSATOOL_NOT_FOUND_MSG}", file=sys.stderr)
        return 2

    if is_bsatool_rs(bsatool):
        cmd = [bsatool, str(bsa_path), "list", "--long"]
    else:
        cmd = [bsatool, "list", "-l", str(bsa_path)]

    try:
        result = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            check=False,
        )
    except OSError as e:
        print(f"tes3tool: bsatool failed: {e}", file=sys.stderr)
        return 2

    if result.returncode != 0:
        print(
            f"tes3tool: bsatool list failed (exit {result.returncode}). Check bsatool and BSA path.",
            file=sys.stderr,
        )
        return 2

    filter_str = normalize_path(args.filter) if args.filter else ""
    limit = max(0, args.limit)
    n = 0
    for line in result.stdout.splitlines():
        line = line.rstrip("\r\n")
        if not line:
            continue
        if filter_str and filter_str not in normalize_path(line):
            continue
        print(line)
        n += 1
        if limit and n >= limit:
            break
    return 0


if __name__ == "__main__":
    sys.exit(main())
