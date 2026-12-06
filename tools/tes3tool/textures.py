"""Stage convert, textures: game texture files -> PNG in the cache, with alpha statistics.

Unreal 5.8 cannot import Morrowind DDS files (DXT3 is unsupported and partial mip chains
are rejected), so every texture goes through Pillow.
"""
from __future__ import annotations

import hashlib
import io
import json
import re
from pathlib import Path

from PIL import Image

from paths import ProjectPaths

# Bump when the PNG or its statistics are produced differently.
TEXTURE_VERSION = 1
# The engine looks for the named file first and then for the same name as .dds.
FALLBACK_EXTENSIONS = ("dds", "tga", "bmp")
# Alpha at or below / at or above these levels counts as fully clear / fully opaque.
CLEAR_MAX = 5
OPAQUE_MIN = 250


def texture_key(name: str) -> str:
    """'textures\\Tx_BC_Bark_02.tga' -> 'tx_bc_bark_02'; sub-folders are kept: 'a/b'."""
    path = name.replace("\\", "/").strip().lower()
    if path.startswith("textures/"):
        path = path[len("textures/") :]
    folder, _, file_name = path.rpartition("/")
    stem = file_name.rsplit(".", 1)[0] if "." in file_name else file_name
    return re.sub(r"[^a-z0-9_/]", "_", f"{folder}/{stem}" if folder else stem)


def read_texture(datafiles, name: str) -> bytes | None:
    path = name.replace("\\", "/").strip()
    if not path.lower().startswith("textures/"):
        path = "textures/" + path
    folder, _, file_name = path.rpartition("/")
    stem, dot, extension = file_name.rpartition(".")
    if not dot:
        stem, extension = file_name, ""
    for candidate in dict.fromkeys((extension.lower(),) + FALLBACK_EXTENSIONS):
        if candidate:
            data = datafiles.read(f"{folder}/{stem}.{candidate}")
            if data is not None:
                return data
    return None


def png_path(paths: ProjectPaths, key: str) -> Path:
    return paths.textures_dir / f"{key}.png"


def _info_path(paths: ProjectPaths, key: str) -> Path:
    return paths.textures_dir / f"{key}.json"


def _read_info(paths: ProjectPaths, key: str) -> dict | None:
    try:
        with open(_info_path(paths, key), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def texture_info(paths: ProjectPaths, key: str) -> dict | None:
    """Description of a converted texture, only if its PNG is in place."""
    info = _read_info(paths, key)
    if info is None or info.get("version") != TEXTURE_VERSION or not png_path(paths, key).is_file():
        return None
    return info


def _alpha_statistics(image: Image.Image) -> dict:
    histogram = image.getchannel("A").histogram()
    total = sum(histogram)
    clear = sum(histogram[: CLEAR_MAX + 1])
    opaque = sum(histogram[OPAQUE_MIN:])
    return {"opaque": opaque / total, "clear": clear / total, "partial": (total - opaque - clear) / total}


def convert_textures(names, datafiles, paths: ProjectPaths) -> dict:
    report: dict = {"converted": [], "skipped": [], "missing": [], "failed": {}}
    seen: set[str] = set()
    for name in names:
        key = texture_key(name)
        if key in seen:
            continue
        seen.add(key)
        data = read_texture(datafiles, name)
        png = png_path(paths, key)
        if data is None:
            # A PNG of a texture that is gone must not be used as if it were current.
            png.unlink(missing_ok=True)
            _info_path(paths, key).unlink(missing_ok=True)
            report["missing"].append(key)
            continue
        sha1 = hashlib.sha1(data).hexdigest()
        known = texture_info(paths, key)
        if known is not None and known.get("src_sha1") == sha1:
            report["skipped"].append(key)
            continue
        # Whatever happens next, an older PNG must not outlive this attempt.
        png.unlink(missing_ok=True)
        _info_path(paths, key).unlink(missing_ok=True)
        try:
            image = Image.open(io.BytesIO(data)).convert("RGBA")
        except Exception as error:  # noqa: BLE001 - Pillow raises many types for bad files
            report["failed"][key] = str(error)
            continue
        png.parent.mkdir(parents=True, exist_ok=True)
        image.save(png, format="PNG")
        info = {
            "src_sha1": sha1,
            "version": TEXTURE_VERSION,
            "source": name,
            "width": image.width,
            "height": image.height,
            "alpha": _alpha_statistics(image),
        }
        _info_path(paths, key).write_text(json.dumps(info), encoding="utf-8")
        report["converted"].append(key)
    return report
