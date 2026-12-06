"""
Survey of the sounds of Morrowind: SOUN records and their files on disk, the sounds used by DOOR and
LIGH records and the sound list of REGN records.

Strings are cut at the first NUL and decoded as latin-1. Run from repo root:
  python tools/tes3tool/sound_survey.py
"""
from __future__ import annotations

import json
import os
import struct
import sys
from pathlib import Path

from audio_records import parse_soun, parse_regn
from esm_reader import iter_subrecords, read_record

# The sound files live under <data_dir>/Sound/, the record names are relative to that folder.
SOUND_DIR = "Sound"
# Format tags of the WAV fmt chunk: 1 PCM, 2 MS ADPCM, 17 IMA ADPCM, 85 MP3 in a WAV.
# When the name of a SOUN record is not on disk, the same name with these extensions is tried.
FALLBACK_EXTENSIONS = (".mp3", ".wav")


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL-terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace")


def wav_format(data: bytes) -> dict | None:
    """Header of a WAV file: format tag, channels, samples per second and bits per sample."""
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        return None
    off = 12
    while off + 8 <= len(data):
        chunk_id = data[off : off + 4]
        size = struct.unpack("<I", data[off + 4 : off + 8])[0]
        body = data[off + 8 : off + 8 + size]
        if chunk_id == b"fmt " and size >= 16:
            fmt_tag, channels, rate, _, _, bits = struct.unpack("<HHIIHH", body[:16])
            return {"format": fmt_tag, "channels": channels, "rate": rate, "bits": bits}
        off += 8 + size
        if size % 2:
            off += 1  # an odd chunk size is followed by one pad byte
    return None


def door_sounds(data: bytes) -> dict:
    """Parse a DOOR record: id, the sound played when it opens (SNAM) and when it closes (ANAM)."""
    rec = {"id": "", "open": "", "close": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "SNAM":
            rec["open"] = _string(payload)
        elif sub_type == "ANAM":
            rec["close"] = _string(payload)
    return rec


def light_sound(data: bytes) -> dict:
    """Parse a LIGH record: id and the sound it plays (SNAM)."""
    rec = {"id": "", "sound": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "SNAM":
            rec["sound"] = _string(payload)
    return rec


def _names(folder: Path) -> dict[str, str]:
    """Lower-cased name to the name as it is on disk; empty when the folder cannot be read."""
    try:
        entries = os.listdir(folder)
    except OSError:
        return {}
    return {name.lower(): name for name in entries}


def resolve_sound_file(data_dir, file: str) -> Path | None:
    """Where the file of a SOUN record is on disk, with the path parts compared without letter case."""
    if not file:
        return None
    parts = [part for part in file.replace("\\", "/").split("/") if part]
    if not parts:
        return None
    folder = Path(data_dir) / SOUND_DIR
    for part in parts[:-1]:
        name = _names(folder).get(part.lower())
        if name is None:
            return None
        folder = folder / name
    names = _names(folder)
    wanted = parts[-1].lower()
    stem = wanted.rsplit(".", 1)[0] if "." in wanted else wanted
    for candidate in (wanted,) + tuple(stem + ext for ext in FALLBACK_EXTENSIONS):
        name = names.get(candidate)
        if name and (folder / name).is_file():
            return folder / name
    return None


def survey(data_dir, esm_names) -> dict:
    """Read the files in load order; a later file replaces a record with the same lower-cased id."""
    soun = {}
    door = {}
    light = {}
    regn = {}
    for name in esm_names:
        path = Path(data_dir) / name
        if not path.is_file():
            continue
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "SOUN":
                    parsed = parse_soun(data)
                    soun[parsed["id"].lower()] = parsed
                elif rec_type == "DOOR":
                    parsed = door_sounds(data)
                    door[parsed["id"].lower()] = parsed
                elif rec_type == "LIGH":
                    parsed = light_sound(data)
                    light[parsed["id"].lower()] = parsed
                elif rec_type == "REGN":
                    parsed = parse_regn(data)
                    regn[parsed["id"].lower()] = parsed

    found = 0
    missing = []
    extensions = {}
    wav_formats = {}
    wav_unreadable = []
    for rec in soun.values():
        path = resolve_sound_file(data_dir, rec["file"])
        if path is None:
            missing.append(f"{rec['id']}: {rec['file']}")
            continue
        found += 1
        extension = path.suffix.lower()
        extensions[extension] = extensions.get(extension, 0) + 1
        if extension != ".wav":
            continue  # only the WAV files have a header to read
        fmt = wav_format(path.read_bytes())
        if fmt is None:
            wav_unreadable.append(rec["id"])
            continue
        key = f"{fmt['format']}/{fmt['channels']}ch/{fmt['rate']}Hz/{fmt['bits']}bit"
        wav_formats[key] = wav_formats.get(key, 0) + 1

    door_ids = set()
    for rec in door.values():
        for sound in (rec["open"], rec["close"]):
            if sound:
                door_ids.add(sound.lower())
    light_ids = set()
    for rec in light.values():
        if rec["sound"]:
            light_ids.add(rec["sound"].lower())
    region_ids = set()
    for rec in regn.values():
        for sound in rec["sounds"]:
            if sound["sound"]:
                region_ids.add(sound["sound"].lower())
    used = door_ids | light_ids | region_ids

    return {
        "soun": len(soun),
        "soun_files_found": found,
        "soun_files_missing": sorted(missing),
        "extensions": extensions,
        "wav_formats": wav_formats,
        "wav_unreadable": sorted(wav_unreadable),
        "doors": len(door),
        "doors_with_open": sum(1 for r in door.values() if r["open"]),
        "doors_with_close": sum(1 for r in door.values() if r["close"]),
        "lights": len(light),
        "lights_with_sound": sum(1 for r in light.values() if r["sound"]),
        "unknown_sound_ids": sorted(used - set(soun)),
        "region_sounds": len(region_ids),
    }


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    print(json.dumps(survey(data_dir, paths.get("source_esms", [])), indent=1, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
