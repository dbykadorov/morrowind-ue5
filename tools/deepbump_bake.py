"""Bakes learned normal maps for the probe of runtime step 33 with DeepBump (vendor/deepbump, GPL-3, run as a separate
tool, not linked into the game).

The game writes the colour of every texture it wanted a normal for to <cache>/materials/src/<key>.png; this tool writes
<cache>/materials/db/<key>.png (rgb = normal * 0.5 + 0.5, +Y to the top of the image, as DeepBump gives it), which the
game takes on its next run. Existing outputs are kept.

Run with the venv of vendor/deepbump (onnxruntime, numpy, pillow):
  vendor/deepbump/venv/Scripts/python.exe -I -X utf8 tools/deepbump_bake.py [--cache runtime/cache] [--limit N]
"""
import argparse
import contextlib
import io
import sys
import time
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
DEEPBUMP = ROOT / "vendor" / "deepbump" / "DeepBump-master"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache", type=Path, default=ROOT / "runtime" / "cache")
    parser.add_argument("--limit", type=int, default=0)
    args = parser.parse_args()
    sys.path.insert(0, str(DEEPBUMP))
    import module_color_to_normals  # noqa: E402

    src_dir = args.cache / "materials" / "src"
    out_dir = args.cache / "materials" / "db"
    out_dir.mkdir(parents=True, exist_ok=True)
    todo = [p for p in sorted(src_dir.glob("*.png")) if not (out_dir / p.name).exists()]
    if args.limit:
        todo = todo[:args.limit]
    start = time.time()
    done = failed = 0
    for path in todo:
        try:
            img = Image.open(path).convert("RGB")
            if min(img.size) < 16:
                raise ValueError(f"too small {img.size}")
            rgb = np.asarray(img).astype(np.float32) / 255.0
            with contextlib.redirect_stdout(io.StringIO()):
                pred = module_color_to_normals.apply(rgb.transpose(2, 0, 1), "SMALL", None)
            n = pred.transpose(1, 2, 0) * 2.0 - 1.0
            n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
            tmp = out_dir / (path.stem + ".tmp.png")
            Image.fromarray(np.clip((n * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)).save(tmp)
            tmp.replace(out_dir / path.name)
            done += 1
        except Exception as error:  # one bad texture does not stop the batch
            failed += 1
            print(f"failed {path.name}: {error}")
    print(f"deepbump: {done} baked, {failed} failed, {len(todo)} asked, {time.time() - start:.0f} s")


main()
