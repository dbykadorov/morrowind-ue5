#!/usr/bin/env python3
"""
Extract one file from a Morrowind BSA via external bsatool (bsatool_rs or OpenMW bsatool).
Run from repo root: python tools/tes3tool/bsa_extract.py <path_to_bsa> <path_inside_bsa> --out <output_path>
Exit: 0 success, 1 input/not found, 2 tool error.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_common import BSATOOL_NOT_FOUND_MSG, find_bsatool, is_bsatool_rs


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Extract one file from a BSA (via bsatool).",
        epilog="Exit: 0 success, 1 BSA/out invalid, 2 bsatool error.",
    )
    parser.add_argument("path_to_bsa", help="Path to .bsa file")
    parser.add_argument("path_inside_bsa", help="Path of the file inside the BSA")
    parser.add_argument("--out", required=True, help="Output file path")
    args = parser.parse_args()

    bsa_path = Path(args.path_to_bsa)
    if not bsa_path.is_file():
        print(f"tes3tool: BSA not found: {bsa_path}", file=sys.stderr)
        return 1

    out_path = Path(args.out)
    out_dir = out_path.parent
    if out_dir != Path(".") and not out_dir.exists():
        out_dir.mkdir(parents=True, exist_ok=True)

    bsatool = find_bsatool()
    if not bsatool:
        print(f"tes3tool: {BSATOOL_NOT_FOUND_MSG}", file=sys.stderr)
        return 2

    out_dir_str = str(out_dir) if out_dir != Path(".") else "."
    if is_bsatool_rs(bsatool):
        cmd = [bsatool, str(bsa_path), "extract", "-o", out_dir_str, "-e", args.path_inside_bsa]
    else:
        cmd = [bsatool, "extract", str(bsa_path), args.path_inside_bsa, out_dir_str]

    try:
        result = subprocess.run(cmd, capture_output=True, text=True, check=False)
    except OSError as e:
        print(f"tes3tool: bsatool failed: {e}", file=sys.stderr)
        return 2

    if result.returncode != 0:
        print(
            "tes3tool: bsatool extract failed (exit {}). Entry not found or invalid?".format(
                result.returncode
            ),
            file=sys.stderr,
        )
        return 2

    # Both tools may write to out_dir/basename or out_dir/entry_path
    entry_basename = Path(args.path_inside_bsa).name
    candidates = [
        out_path,
        out_dir / entry_basename,
        out_dir / args.path_inside_bsa.replace("\\", "/"),
    ]
    written = None
    for c in candidates:
        if c.is_file() and c.stat().st_size > 0:
            written = c
            break
    if not written:
        print(f"tes3tool: output path invalid or file not created: {out_path}", file=sys.stderr)
        return 1
    print(f"Extracted to {written}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
