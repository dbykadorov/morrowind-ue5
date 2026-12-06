"""
Audio and weather records of the Morrowind ESM: SOUN (sound file), SNDG (sound of a creature) and REGN (region).

Strings are cut at the first NUL and decoded as latin-1. Run from repo root:
  python tools/tes3tool/audio_records.py
"""
from pathlib import Path
import json
import struct
import sys

from esm_reader import read_record, iter_subrecords

# REGN WEAT: Morrowind.esm stores 8 bytes, the weather list is read as 10 entries.
WEATHER_LENGTH = 10
# REGN SNAM: 32 bytes of sound name plus 1 unsigned byte chance.
SNAM_NAME_LENGTH = 32
SNAM_LENGTH = 33


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL-terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace")


def parse_soun(data: bytes) -> dict:
    """Parse a SOUN record: id, sound file and volume/min range/max range (one unsigned byte each)."""
    rec = {"id": "", "file": "", "volume": 0, "min_range": 0, "max_range": 0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["file"] = _string(payload)
        elif sub_type == "DATA" and len(payload) >= 3:
            rec["volume"] = payload[0]
            rec["min_range"] = payload[1]
            rec["max_range"] = payload[2]
    return rec


def parse_sndg(data: bytes) -> dict:
    """Parse a SNDG record: id, type (uint32), creature and sound."""
    rec = {"id": "", "type": -1, "creature": "", "sound": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "DATA" and len(payload) >= 4:
            rec["type"] = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "CNAM":
            rec["creature"] = _string(payload)
        elif sub_type == "SNAM":
            rec["sound"] = _string(payload)
    return rec


def parse_regn(data: bytes) -> dict:
    """Parse a REGN record: id, name, weather (10 bytes), sleep creature and the sound list in file order."""
    rec = {
        "id": "",
        "name": "",
        "weather": [0] * WEATHER_LENGTH,
        "sleep_creature": "",
        "sounds": [],
    }
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "WEAT":
            weather = [b for b in payload[:WEATHER_LENGTH]]
            weather += [0] * (WEATHER_LENGTH - len(weather))  # an 8 byte WEAT is padded to 10
            rec["weather"] = weather
        elif sub_type == "BNAM":
            rec["sleep_creature"] = _string(payload)
        elif sub_type == "SNAM" and len(payload) >= SNAM_LENGTH:
            rec["sounds"].append({
                "sound": _string(payload[:SNAM_NAME_LENGTH]),
                "chance": payload[SNAM_NAME_LENGTH],
            })
    return rec


def survey(esm_paths) -> dict:
    """Read the files in load order; a later file replaces a record with the same lower-cased id."""
    soun = {}
    sndg = {}
    regn = {}
    for path in esm_paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "SOUN":
                    parsed = parse_soun(data)
                    soun[parsed["id"].lower()] = parsed
                elif rec_type == "SNDG":
                    parsed = parse_sndg(data)
                    sndg[parsed["id"].lower()] = parsed
                elif rec_type == "REGN":
                    parsed = parse_regn(data)
                    regn[parsed["id"].lower()] = parsed
    sound_files = sorted({r["file"].lower() for r in soun.values() if r["file"]})
    return {
        "soun": len(soun),
        "sndg": len(sndg),
        "regn": len(regn),
        "sound_files": sound_files,
        "regions": sorted(regn.values(), key=lambda r: r["id"].lower()),
    }


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_path = Path(paths.get("morrowind_data_path", ""))
    esm_paths = [data_path / name for name in paths.get("source_esms", [])]
    print(json.dumps(survey(esm_paths), indent=1, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
