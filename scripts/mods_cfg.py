"""Reader of the openmw.cfg syntax used for the mod setup of a run (runtime step 30, portion 1b).

Lines are `key=value`. Only `data`, `content`, `groundcover` and `fallback-archive` are used; every other key is
ignored. `groundcover=` is the plugin of groundcover of OpenMW 0.48 (Remiros' Groundcover): its references are
plants that are drawn without collision and fade with distance, not objects of the world.
`#` starts a comment line. A value may be in double quotes, and inside quotes OpenMW's `&` escapes work:
`&&` is `&`, `&"` is a quote. A relative `data` path resolves against the folder of the cfg file. The order
of the lines is kept.

    cfg = read_mods_cfg(Path("config/mods.cfg"))   # None when the file does not exist
    cfg["data"]      -> [Path, ...] data folders, absolute, in the order of the file
    cfg["content"]   -> [str, ...] plugin names
    cfg["groundcover"] -> [str, ...] groundcover plugin names, after the content in the load order
    cfg["archives"]  -> [str, ...] archive names
"""
from __future__ import annotations

from pathlib import Path

KEYS = ("data", "content", "groundcover", "fallback-archive")


def _value(raw: str) -> str:
    """The value of a line: unquoted up to the end of the line, or the quoted text with & escapes."""
    raw = raw.strip()
    if len(raw) >= 2 and raw[0] == '"' and raw[-1] == '"':
        inner = raw[1:-1]
        out = []
        i = 0
        while i < len(inner):
            ch = inner[i]
            if ch == "&" and i + 1 < len(inner) and inner[i + 1] in "&\"":
                out.append(inner[i + 1])
                i += 2
            else:
                out.append(ch)
                i += 1
        return "".join(out)
    return raw


def read_mods_cfg(path) -> dict | None:
    """The data folders, plugins and archives of an openmw.cfg style file, or None when there is no such file."""
    path = Path(path)
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    data: list[Path] = []
    content: list[str] = []
    groundcover: list[str] = []
    archives: list[str] = []
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            continue
        key, raw = line.split("=", 1)
        key = key.strip().lower()
        if key not in KEYS:
            continue
        value = _value(raw)
        if not value:
            continue
        if key == "data":
            p = Path(value)
            if not p.is_absolute():
                p = path.parent / p
            data.append(p.resolve())
        elif key == "content":
            content.append(value)
        elif key == "groundcover":
            groundcover.append(value)
        else:
            archives.append(value)
    return {"data": data, "content": content, "groundcover": groundcover, "archives": archives}
