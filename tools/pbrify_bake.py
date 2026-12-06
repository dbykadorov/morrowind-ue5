"""Bakes learned normal maps with PBRify_Remix (runtime step 33, M1): the CC0 SPAN models of Kim2091/PBRify_Remix as
ONNX (re-exported by fernandotonon/QtMeshEditor-models, CC0) in vendor/pbrify/models.

Reads the colour of every texture from <cache>/materials/src/<key>.png (the game and mw.materials_bake write them) and
writes <cache>/materials/pb/<key>.png: rgb = normal * 0.5 + 0.5 with +Y to the top of the image (OpenGL, as the
material and DeepBump; the model gives DirectX, so its green is flipped). Existing outputs are kept.

The model sees detail of a few texels; the mods give 1024 texels where Morrowind had 256, so the shape of bricks and
stones comes from a second pass on a quarter of the size, added to the fine one as slopes. Edges wrap, as the
textures tile.

Run with the venv of vendor/deepbump (onnxruntime, numpy, pillow):
  vendor/deepbump/venv/Scripts/python.exe -I -X utf8 tools/pbrify_bake.py [--cache runtime/cache] [--limit N]
      [--keys k1,k2] [--fine 1.5] [--coarse 2.0]
"""
import argparse
import time
from pathlib import Path

import numpy as np
import onnxruntime as ort
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "vendor" / "pbrify" / "models" / "1x-PBRify_NormalV3.onnx"
PAD = 16          # texels of wrapped border around each pass
MAX_SIDE = 1024   # larger textures are scaled down for the fine pass
COARSE_MIN = 256  # the coarse pass needs this many texels on the short side


def slopes(session, rgb):
    """The model's normal of an HxWx3 float image as slopes (x, y) with +Y up; edges wrapped."""
    h, w = rgb.shape[:2]
    pad = min(PAD, h, w)
    x = np.pad(rgb, ((pad, pad), (pad, pad), (0, 0)), mode="wrap").transpose(2, 0, 1)[None].astype(np.float32)
    y = session.run(None, {"input": x})[0][0].transpose(1, 2, 0)[pad:pad + h, pad:pad + w]
    n = np.clip(y, 0.0, 1.0) * 2.0 - 1.0
    n[..., 1] = -n[..., 1]
    z = np.maximum(n[..., 2:3], 0.2)
    return n[..., :2] / z


def resized(rgb, w, h):
    img = Image.fromarray(np.clip(rgb * 255.0 + 0.5, 0, 255).astype(np.uint8))
    return np.asarray(img.resize((w, h), Image.LANCZOS)).astype(np.float32) / 255.0


def upsampled(xy, w, h):
    out = []
    for c in range(2):
        out.append(np.asarray(Image.fromarray(xy[..., c].astype(np.float32), mode="F").resize((w, h), Image.BILINEAR)))
    return np.stack(out, axis=-1)


def normal_of(session, rgb, fine, coarse):
    h, w = rgb.shape[:2]
    scale = min(1.0, MAX_SIDE / max(w, h))
    fw, fh = max(16, round(w * scale)), max(16, round(h * scale))
    base = rgb if (fw, fh) == (w, h) else resized(rgb, fw, fh)
    xy = slopes(session, base) * fine
    if min(fw, fh) >= COARSE_MIN:
        small = resized(base, fw // 4, fh // 4)
        xy = xy + upsampled(slopes(session, small), fw, fh) * coarse
    n = np.concatenate([xy, np.ones_like(xy[..., :1])], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cache", type=Path, default=ROOT / "runtime" / "cache")
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--keys", default="", help="comma separated file stems of src to bake, default all")
    parser.add_argument("--out", default="pb", help="folder under <cache>/materials")
    parser.add_argument("--fine", type=float, default=1.5)
    parser.add_argument("--coarse", type=float, default=2.0)
    args = parser.parse_args()
    session = ort.InferenceSession(str(MODEL), providers=["CPUExecutionProvider"])
    src_dir = args.cache / "materials" / "src"
    out_dir = args.cache / "materials" / args.out
    out_dir.mkdir(parents=True, exist_ok=True)
    paths = sorted(src_dir.glob("*.png"))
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
            rgb = np.asarray(Image.open(path).convert("RGB")).astype(np.float32) / 255.0
            if min(rgb.shape[:2]) < 16:
                raise ValueError(f"too small {rgb.shape[1]}x{rgb.shape[0]}")
            n = normal_of(session, rgb, args.fine, args.coarse)
            tmp = out_dir / (path.stem + ".tmp.png")
            Image.fromarray(np.clip((n * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)).save(tmp)
            tmp.replace(out_dir / path.name)
            done += 1
            if done % 200 == 0:
                print(f"pbrify: {done}/{len(todo)} {time.time() - start:.0f} s", flush=True)
        except Exception as error:  # one bad texture does not stop the batch
            failed += 1
            print(f"failed {path.name}: {error}", flush=True)
    print(f"pbrify: {done} baked, {failed} failed, {len(todo)} asked, {time.time() - start:.0f} s", flush=True)


main()
