"""Makes the three repeating noise textures of the volumetric clouds (runtime step 32 portion 0, task 1).

Run with the Blender Python, it has numpy and the venv one does not:
  vendor/blender/3.6/python/bin/python.exe tools/ue/cloud_noise.py

No arguments, fixed seed 3200. Writes uncompressed 8 bit grey TGA to runtime/cache/cloud/ and the seam report
to runtime/cache/cloud/seam.json:
  cloud_shape.tga   2048 x 1024 sheet, 16 x 8 tiles of 128: the 128 cube of the volume texture T_MW_CloudShape.
                    Slice z sits at column z % 16, row z // 16, which is exactly how UVolumeTexture cuts a
                    volume out of a 2D sheet (VolumeTexture.cpp, UpdateSourceFromSourceTexture).
                    value = remap(perlin_fbm, worley_fbm_inverted - 1, 1, 0, 1), clamped 0..1
  cloud_detail.tga  256 x 128 sheet, 8 x 4 tiles of 32: the 32 cube of T_MW_CloudDetail, worley only
  cloud_cover.tga   1024 x 1024, 2D perlin for the weather cover

Everything repeats: the perlin gradients are indexed modulo the number of lattice cells, and the worley feature
points sit on a grid that wraps over the period. The script prints the seam ratio of every texture along every
axis: the mean absolute step across the period seam (the last slice or pixel to the first one) divided by the
mean absolute step between all neighbours. Acceptance: ratio <= 1.5, min near 0, max near 1, mean 0.2..0.8.

How the lattices are read, since the plan gives periods in voxels:
  perlin base period 4 means a lattice cell of 4 voxels, the octaves halve it: 4, 2, 1, 0.5 voxel cells, each
  with amplitude 0.5. The fbm is scaled so that its 1st and 99th percentile become 0 and 1.
  worley W(n) uses a grid of round(period / n) cells, so an n voxel cell, and the distance is in cells.
"""
import json
import struct
import time
from pathlib import Path

import numpy as np

SEED = 3200
REPO = Path(__file__).resolve().parents[2]
OUT_DIR = REPO / "runtime" / "cache" / "cloud"

# Shape: 128 cube, sheet of 16 x 8 tiles. perlin of 4 cells across the cube, 4 octaves, each half the amplitude.
SHAPE_SIZE = 128
SHAPE_TILES_X = 16
SHAPE_BASE_CELLS = 4  # cells across the period, doubling per octave
SHAPE_OCTAVES = 4
SHAPE_WORLEY = (6, 12, 24)

# Detail: 32 cube, sheet of 8 x 4 tiles, worley of 4, 8 and 16 cells across the cube.
DETAIL_SIZE = 32
DETAIL_TILES_X = 8
DETAIL_WORLEY = (4, 8, 16)

# Cover: 1024 x 1024, perlin of 6 cells across, 4 octaves, each half the amplitude, stretched by percentiles.
COVER_SIZE = 1024
COVER_BASE_CELLS = 6  # cells across the period, doubling per octave
COVER_OCTAVES = 4

WEIGHTS = (0.625, 0.25, 0.125)
CHUNK = 1 << 15  # voxels per chunk, keeps the temporaries small


def corners(ndim):
    """The 2**ndim corner offsets of a cell."""
    return [tuple((mask >> axis) & 1 for axis in range(ndim)) for mask in range(1 << ndim)]


def neighbour_cells(ndim):
    """The 3**ndim cells around a cell, the cell itself included."""
    out = []
    for mask in range(3 ** ndim):
        cell = []
        rest = mask
        for _ in range(ndim):
            cell.append(rest % 3 - 1)
            rest //= 3
        out.append(tuple(cell))
    return out


def smoothstep(f):
    """Perlin's quintic curve: 0 at 0, 1 at 1, flat at both ends."""
    return f * f * f * (6.0 * f * f - 15.0 * f + 10.0)


def perlin_lattices(ndim, base_cells, octaves, rng):
    """One random gradient lattice per octave. Octave k has base_cells * 2**k cells, so its features are half
    the size of the octave before."""
    lattices = []
    for octave in range(octaves):
        cells = base_cells * (2 ** octave)
        lattices.append((cells, rng.random((cells,) * ndim + (ndim,), dtype=np.float32) * 2.0 - 1.0))
    return lattices


def perlin_fbm(coords, period, lattices):
    """Sum of the octaves, each with half the amplitude of the one before. coords is (ndim, count) in voxels. The lattice repeats every
    period voxels because the gradient index is taken modulo the number of cells. The noise is computed in unit
    lattice coordinates (one cell is one unit), so every octave has the same amplitude before the 0.5 factor."""
    ndim = coords.shape[0]
    count = coords.shape[1]
    total = np.zeros(count, dtype=np.float64)
    for octave, (cells, grads) in enumerate(lattices):
        cell = period / cells
        unit = coords / cell  # lattice coordinates: one cell is one unit
        base = np.floor(unit).astype(np.int64)
        frac = unit - base
        u = smoothstep(frac)
        acc = np.zeros(count, dtype=np.float64)
        for corner in corners(ndim):
            index = tuple((base[axis] + corner[axis]) % cells for axis in range(ndim))
            delta = unit - (base + np.array(corner)[:, None])
            weight = np.ones(count, dtype=np.float64)
            for axis in range(ndim):
                weight *= u[axis] if corner[axis] else 1.0 - u[axis]
            acc += weight * np.sum(grads[index].T.astype(np.float64) * delta, axis=0)
        total += 0.5 ** (octave + 1) * acc
    return total


def worley_lattices(ndim, period, sizes, rng):
    """One feature point grid per cell size. The grid has n cells per axis and wraps over the
    period, so the noise repeats exactly; the points jitter +-0.4 of a cell around the cell centre."""
    out = []
    for n in sizes:
        cells = n
        jitter = (rng.random((cells,) * ndim + (ndim,)) - 0.5) * 0.8
        out.append((cells, period / cells, jitter))
    return out


def worley(coords, period, lattice):
    """1 - distance to the nearest feature point in cells, clamped 0..1. Every voxel looks at the 27 neighbour
    cells and the distance is the shortest one on the torus."""
    ndim = coords.shape[0]
    count = coords.shape[1]
    cells, cell, jitter = lattice
    base = np.floor(coords / cell).astype(np.int64)
    best = np.full(count, np.inf, dtype=np.float64)
    for offset in neighbour_cells(ndim):
        index = tuple((base[axis] + offset[axis]) % cells for axis in range(ndim))
        center = (np.stack(index, axis=0) + 0.5 + jitter[index].T) * cell  # (ndim, count)
        delta = (center - coords + period * 0.5) % period - period * 0.5
        np.minimum(best, np.sum(delta * delta, axis=0), out=best)
    return np.clip(1.0 - np.sqrt(best) / cell, 0.0, 1.0)


def lattice_coords(size, z=None):
    """The (x, y[, z]) coordinates of every voxel of a size cube, or of a size x size plane for the 2D cover."""
    axes = np.arange(size, dtype=np.float64)
    grid = np.meshgrid(axes, axes, indexing="ij")
    x = grid[0].ravel()
    y = grid[1].ravel()
    if z is None:
        return np.stack([x, y])
    return np.stack([x, y, np.full(x.shape, float(z))])


def chunked(coords, worker):
    """Run worker over the coordinates in chunks of CHUNK voxels."""
    count = coords.shape[1]
    out = np.empty(count, dtype=np.float64)
    for start in range(0, count, CHUNK):
        stop = min(start + CHUNK, count)
        out[start:stop] = worker(coords[:, start:stop])
    return out


def write_tga(path, values):
    """Uncompressed 8 bit grey TGA. The header is the 18 byte one UE reads in ImageWrapper/Public/TgaImageSupport.h:
    0 id length, 1 colour map type, 2 image type, 3-4 colour map origin, 5-6 colour map length, 7 colour map entry
    size, 8-9 x origin, 10-11 y origin, 12-13 width, 14-15 height, 16 bits per pixel, 17 image descriptor. Then the
    rows from bottom to top, one byte per pixel."""
    height, width = values.shape
    if values.dtype != np.uint8:  # a 0..1 float lattice becomes 8 bit
        values = np.clip(np.round(values * 255.0), 0.0, 255.0).astype(np.uint8)
    header = bytearray(18)
    header[2] = 3  # uncompressed grayscale
    header[12] = width & 0xFF
    header[13] = (width >> 8) & 0xFF
    header[14] = height & 0xFF
    header[15] = (height >> 8) & 0xFF
    header[16] = 8  # bits per pixel
    header[17] = 0  # descriptor 0: the rows go from bottom to top
    with open(path, "wb") as handle:
        handle.write(header)
        handle.write(values[::-1].tobytes())
    return path


def lay_out_sheet(slices, tiles_x, tile):
    """Put the slices of the cube on the sheet: slice z at column z % tiles_x, row z // tiles_x. The slices are
    0..1 floats, the sheet is 8 bit."""
    tiles_y = (len(slices) + tiles_x - 1) // tiles_x
    sheet = np.zeros((tiles_y * tile, tiles_x * tile), dtype=np.uint8)
    for z, plane in enumerate(slices):
        col = z % tiles_x
        row = z // tiles_x
        sheet[row * tile:(row + 1) * tile, col * tile:(col + 1) * tile] = np.round(plane * 255.0).astype(np.uint8)
    return sheet


def ratio(seam, mean_step):
    if mean_step <= 1e-9:
        return float("inf")
    return round(float(seam / mean_step), 4)


def seam_ratio(values, axis, period):
    """axis 0 is x of the cube (the rows of a slice), axis 2 the slices. The seam is the step from the last value
    of a period to the first value of the next one, averaged over every line of the axis; the denominator is the
    mean absolute step of every neighbour pair of the axis, the seam pair included."""
    values = values.astype(np.float64)
    seam = np.take(values, period - 1, axis) - np.take(values, 0, axis)
    every = np.roll(values, -1, axis=axis) - values
    return ratio(np.abs(seam).mean(), np.abs(every).mean())


def stats(values):
    return {"min": round(float(values.min()), 4), "max": round(float(values.max()), 4),
            "mean": round(float(values.mean()), 4)}


def main():
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(SEED)
    started = time.time()
    report_files = {}

    # --- the 128 cube of the shape: perlin fbm remapped by the inverted worley fbm ---
    shape_lattices = perlin_lattices(3, SHAPE_BASE_CELLS, SHAPE_OCTAVES, rng)
    shape_worley = worley_lattices(3, SHAPE_SIZE, SHAPE_WORLEY, rng)
    perlin = np.empty((SHAPE_SIZE, SHAPE_SIZE, SHAPE_SIZE), dtype=np.float32)
    worley_grid = np.empty((SHAPE_SIZE, SHAPE_SIZE, SHAPE_SIZE), dtype=np.float32)
    for z in range(SHAPE_SIZE):
        coords = lattice_coords(SHAPE_SIZE, z)
        perlin[:, :, z] = chunked(coords, lambda c: perlin_fbm(c, SHAPE_SIZE, shape_lattices)).reshape(SHAPE_SIZE, SHAPE_SIZE)
        fbm = np.zeros(SHAPE_SIZE * SHAPE_SIZE, dtype=np.float64)
        for weight, lattice in zip(WEIGHTS, shape_worley):
            fbm += weight * chunked(coords, lambda c, lattice=lattice: worley(c, SHAPE_SIZE, lattice))
        worley_grid[:, :, z] = fbm.reshape(SHAPE_SIZE, SHAPE_SIZE)
    shape_seconds = time.time() - started

    low = np.percentile(perlin, 1.0)
    high = np.percentile(perlin, 99.0)
    perlin = np.clip((perlin - low) / (high - low), 0.0, 1.0)  # the perlin fbm scaled to 0..1
    floor = worley_grid - 1.0  # the lower bound of the remap, -1..0
    shape = np.clip((perlin - floor) / (1.0 - floor), 0.0, 1.0)

    # --- the 32 cube of the detail: worley fbm only ---
    detail_lattices = worley_lattices(3, DETAIL_SIZE, DETAIL_WORLEY, rng)
    detail = np.empty((DETAIL_SIZE, DETAIL_SIZE, DETAIL_SIZE), dtype=np.float32)
    for z in range(DETAIL_SIZE):
        coords = lattice_coords(DETAIL_SIZE, z)
        fbm = np.zeros(DETAIL_SIZE * DETAIL_SIZE, dtype=np.float64)
        for weight, lattice in zip(WEIGHTS, detail_lattices):
            fbm += weight * chunked(coords, lambda c, lattice=lattice: worley(c, DETAIL_SIZE, lattice))
        detail[:, :, z] = np.clip(fbm, 0.0, 1.0).reshape(DETAIL_SIZE, DETAIL_SIZE)

    # --- the 1024 x 1024 cover: perlin fbm stretched by its 1st and 99th percentile ---
    cover_lattices = perlin_lattices(2, COVER_BASE_CELLS, COVER_OCTAVES, rng)
    coords = lattice_coords(COVER_SIZE)
    cover = chunked(coords, lambda c: perlin_fbm(c, COVER_SIZE, cover_lattices))
    low = np.percentile(cover, 1.0)
    high = np.percentile(cover, 99.0)
    cover = np.clip((cover - low) / (high - low), 0.0, 1.0).reshape(COVER_SIZE, COVER_SIZE)

    shape_sheet = lay_out_sheet([shape[:, :, z] for z in range(SHAPE_SIZE)], SHAPE_TILES_X, SHAPE_SIZE)
    detail_sheet = lay_out_sheet([detail[:, :, z] for z in range(DETAIL_SIZE)], DETAIL_TILES_X, DETAIL_SIZE)

    for name, values in (("cloud_shape.tga", shape_sheet), ("cloud_detail.tga", detail_sheet), ("cloud_cover.tga", cover)):
        path = write_tga(OUT_DIR / name, values)
        raw = path.read_bytes()
        back = np.frombuffer(raw[18:], dtype=np.uint8).reshape(values.shape[0], values.shape[1])[::-1]
        report_files[name] = {"bytes": len(raw), "header_ok": raw[2] == 3 and raw[16] == 8,
                             "read_back_max": int(back.max()), "read_back_min": int(back.min())}

    report = {
        "seed": SEED,
        "textures": {
            "cloud_shape.tga": {
                "sheet": list(shape_sheet.shape),
                "cube": [SHAPE_SIZE, SHAPE_SIZE, SHAPE_SIZE],
                "tile": SHAPE_SIZE,
                **stats(shape),
                "seam_ratio": {"x": seam_ratio(shape, 0, SHAPE_SIZE),
                               "y": seam_ratio(shape, 1, SHAPE_SIZE),
                               "z": seam_ratio(shape, 2, SHAPE_SIZE)},
            },
            "cloud_detail.tga": {
                "sheet": list(detail_sheet.shape),
                "cube": [DETAIL_SIZE, DETAIL_SIZE, DETAIL_SIZE],
                "tile": DETAIL_SIZE,
                **stats(detail),
                "seam_ratio": {"x": seam_ratio(detail, 0, DETAIL_SIZE),
                               "y": seam_ratio(detail, 1, DETAIL_SIZE),
                               "z": seam_ratio(detail, 2, DETAIL_SIZE)},
            },
            "cloud_cover.tga": {
                "sheet": list(cover.shape),
                "cube": None,
                "tile": COVER_SIZE,
                **stats(cover),
                "seam_ratio": {"x": seam_ratio(cover, 0, COVER_SIZE),
                               "y": seam_ratio(cover, 1, COVER_SIZE)},
            },
        },
    }
    for item in report["textures"].values():
        item["worst_seam_ratio"] = max(item["seam_ratio"].values())
        item["ok"] = all(ratio_value <= 1.5 for ratio_value in item["seam_ratio"].values())
        item["mean_ok"] = 0.2 <= item["mean"] <= 0.8
    for name, checked in report_files.items():
        report["textures"][name].update(checked)
    report["acceptance"] = "every seam ratio <= 1.5"
    report["passed"] = all(item["ok"] for item in report["textures"].values())
    report["shape_seconds"] = round(shape_seconds, 2)
    report["total_seconds"] = round(time.time() - started, 2)

    with open(OUT_DIR / "seam.json", "w", encoding="utf-8") as handle:
        json.dump(report, handle, indent=1)

    print("seed", SEED, "| shape run", round(shape_seconds, 2), "s | total", round(time.time() - started, 2), "s")
    for name, item in report["textures"].items():
        print(name, item["sheet"], "min", item["min"], "max", item["max"], "mean", item["mean"])
        for axis, ratio_value in item["seam_ratio"].items():
            print("  ", axis, "seam ratio", ratio_value)
    print("acceptance seam ratio <= 1.5:", "PASS" if report["passed"] else "FAIL")
    print("wrote", OUT_DIR / "seam.json")


main()
