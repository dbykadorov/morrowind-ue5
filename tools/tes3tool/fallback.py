"""Morrowind default settings: the reader of config/fallback.cfg and of Morrowind.ini.

config/fallback.cfg holds the "fallback=" lines of OpenMW's openmw.cfg (the defaults of Morrowind.ini). Both
readers return the same shape: a dict of lower-cased key -> value text.
"""
from __future__ import annotations

from pathlib import Path

PREFIX = "fallback="


def parse_fallback_cfg(text: str) -> dict:
    """One settings dict from the text of a fallback.cfg file.

    Only "fallback=key,value" lines count; the value keeps its commas. A later line replaces an earlier
    line with the same key.
    """
    settings = {}
    for line in text.splitlines():
        line = line.strip()
        if not line.startswith(PREFIX):
            continue
        rest = line[len(PREFIX):]
        if "," not in rest:
            continue
        key, value = rest.split(",", 1)
        key = key.strip().lower()
        if not key:
            continue
        settings[key] = value.strip()
    return settings


def parse_morrowind_ini(text: str) -> dict:
    """One settings dict from the text of Morrowind.ini: "<section>_<key>", spaces become underscores.

    Comments (";") and lines before the first "[Section]" are ignored. The value is the text after the
    first "=", so a value may itself contain "=".
    """
    settings = {}
    section = ""
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        if line.startswith("[") and line.endswith("]"):
            section = line[1:-1].strip()
            continue
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.strip()
        if not key:
            continue
        if not section:
            continue
        settings["{}_{}".format(section, key).replace(" ", "_").lower()] = value.strip()
    return settings


def merged(base: dict, override: dict) -> dict:
    """New dict: base, then override on top. Neither input is changed."""
    settings = dict(base)
    settings.update(override)
    return settings


def get_float(settings: dict, key: str, default: float = 0.0) -> float:
    """Number for a key; the key is lower-cased first. Missing or unparsable gives default."""
    value = settings.get(key.lower())
    if value is None:
        return default
    try:
        return float(value)
    except ValueError:
        return default


def get_color(settings: dict, key: str, default: tuple = (0, 0, 0)) -> tuple:
    """Decimal "r,g,b" as an int tuple; spaces around the numbers are allowed.

    Missing key, not exactly three parts or a part int() rejects gives default.
    """
    value = settings.get(key.lower())
    if value is None:
        return default
    parts = value.split(",")
    if len(parts) != 3:
        return default
    try:
        return tuple(int(part.strip()) for part in parts)
    except ValueError:
        return default


def load(repo_cfg_path, ini_path=None) -> dict:
    """Read the repo config/fallback.cfg, then the game Morrowind.ini on top when it is there."""
    settings = parse_fallback_cfg(Path(repo_cfg_path).read_text(encoding="utf-8"))
    if ini_path is None:
        return settings
    ini = Path(ini_path)
    if not ini.is_file():
        return settings
    # Morrowind.ini is a legacy ANSI file; latin-1 never fails on a byte.
    return merged(settings, parse_morrowind_ini(ini.read_text(encoding="latin-1")))
