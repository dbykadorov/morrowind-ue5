"""Bakes height maps for the parallax of the remaster (runtime step 34, M4a) from the learned normal maps of
<cache>/materials/pb (tools/pbrify_bake.py): the slopes of the normal are integrated into a height by FFT (the textures
tile, so the periodic solution is exact), a wide blur is taken away so the slow bowls of integration error and of
baked light go, and the result is stretched to 0..1 by its 1st and 99th percentiles. Writes <cache>/materials/ph/<key>.png,
8 bit grey: 0 low (joints, cracks), 255 high. Existing outputs are kept.

The PBRify Height model was tried first (probe 11.11.2026) and follows the brightness of the texture: light mortar came
out raised and baked light spots became bumps; the integrated normal keeps the shapes of stones.

Run with the venv of vendor/deepbump (numpy, pillow):
  vendor/deepbump/venv/Scripts/python.exe -I -X utf8 tools/height_bake.py [--cache runtime/cache] [--limit N] [--keys k1,k2]
"""
import argparse
import time
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
BLUR_DIV = 16     # the blur taken away is the height scaled down to 1/16 of its side and back
MIN_Z = 0.2       # the normal's z under which a slope is clipped (as in pbrify_bake.py)


def height_of(normal):
    """Height of an HxWx3 normal in -1..1 (OpenGL, +Y to the top of the image), 0..1."""
    z = np.maximum(normal[..., 2], MIN_Z)
    # n = (-dh/dx, -dh/dup, 1) normalised; +Y up means the slope per row (down) is +n.y / n.z.
    gx = -normal[..., 0] / z
    gy = normal[..., 1] / z
    h, w = gx.shape
    u = np.fft.fftfreq(w)[None, :] * 2.0 * np.pi
    v = np.fft.fftfreq(h)[:, None] * 2.0 * np.pi
    den = u * u + v * v
    den[0, 0] = 1.0
    spectrum = (-1j * u * np.fft.fft2(gx) - 1j * v * np.fft.fft2(gy)) / den
    spectrum[0, 0] = 0.0
    height = np.real(np.fft.ifft2(spectrum)).astype(np.float32)
    small = Image.fromarray(height, mode="F").resize((max(1, w // BLUR_DIV), max(1, h // BLUR_DIV)), Image.BILINEAR)
    height = height - np.asarray(small.resize((w, h), Image.BILINEAR))
    lo, hi = np.percentile(height, 1.0), np.percentile(height, 99.0)
    return np.clip((height - lo) / max(1e-6, hi - lo), 0.0, 1.0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache", type=Path, default=ROOT / "runtime" / "cache")
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--keys", default="", help="comma separated file stems of pb to bake, default all")
    args = parser.parse_args()
    src_dir = args.cache / "materials" / "pb"
    out_dir = args.cache / "materials" / "ph"
    out_dir.mkdir(parents=True, exist_ok=True)
    paths = sorted(p for p in src_dir.glob("*.png") if not p.name.endswith(".tmp.png"))
    if args.keys:
        wanted = set(args.keys.split(","))
        paths = [p for p in paths if p.stem in wanted]
    todo = [p for p in paths if not (out_dir / p.name).exists()]
    if args.limit:
        todo = todo[:args.limit]
    start = time.time()
    done = failed = 0
    for path in todo:
        try:
            normal = np.asarray(Image.open(path).convert("RGB")).astype(np.float32) / 127.5 - 1.0
            height = height_of(normal)
            tmp = out_dir / (path.stem + ".tmp.png")
            Image.fromarray((height * 255.0 + 0.5).astype(np.uint8), mode="L").save(tmp)
            tmp.replace(out_dir / path.name)
            done += 1
            if done % 500 == 0:
                print(f"height: {done}/{len(todo)} {time.time() - start:.0f} s", flush=True)
        except Exception as error:  # one bad texture does not stop the batch
            failed += 1
            print(f"failed {path.name}: {error}", flush=True)
    print(f"height: {done} baked, {failed} failed, {len(todo)} asked, {time.time() - start:.0f} s", flush=True)


main()
