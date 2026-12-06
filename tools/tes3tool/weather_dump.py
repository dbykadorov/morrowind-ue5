#!/usr/bin/env python3
"""Dump what the weather reference computes and compare it with the JSON the game writes.

The game writes a JSON file with what its C++ weather code computes on the owner's settings; this tool writes the
same JSON from the Python reference (weather.py) and compares the two.

Usage (from repo root):
  venv/Scripts/python.exe tools/tes3tool/weather_dump.py --out weather_ref.json
  venv/Scripts/python.exe tools/tes3tool/weather_dump.py --compare game_weather.json [--ini Morrowind.ini]
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import fallback  # noqa: E402
import weather  # noqa: E402

# Two folders above this file's folder: tools/tes3tool -> tools -> repo root.
REPO = Path(__file__).resolve().parents[2]

HOURS = [0.0, 3.0, 5.75, 6.5, 7.25, 8.5, 12.0, 16.2, 17.5, 18.9, 19.6, 20.7, 23.0]
MOON_DAYS = [0, 1, 2, 5, 17, 40]
RESULT_KEYS = ("sky", "fog", "ambient", "sun", "sun_disc", "sun_disc_alpha", "fog_depth", "night_fade", "night",
               "cloud_texture", "cloud_speed", "glare_view", "wind_speed")
# A comparison prints at most this many difference lines, the count itself is always printed.
MAX_PRINTED = 40


def plain(value):
    """Tuples become lists so the dump survives json.dumps / json.loads unchanged."""
    if isinstance(value, tuple):
        return [plain(v) for v in value]
    return value


def dump(settings: dict) -> dict:
    """The reference JSON: the weathers, one result per weather and hour, the sun and the two moons."""
    times = weather.time_settings(settings)
    table = weather.weather_table(settings)

    results = []
    for index in range(len(table)):
        for hour in HOURS:
            computed = weather.result(table, times, index, hour)
            row = {"weather": index, "hour": hour}
            for key in RESULT_KEYS:
                row[key] = plain(computed[key])
            results.append(row)

    sun = []
    for hour in HOURS:
        state = weather.sun_state(times, hour)
        sun.append({"hour": hour, "position": plain(state["position"]), "is_night": bool(state["is_night"]),
                    "disc_visible": bool(state["disc_visible"]), "glare_fade": state["glare_fade"]})

    moons = []
    for name in ("Masser", "Secunda"):
        moon = weather.moon_settings(settings, name)
        for days_passed in MOON_DAYS:
            for hour in HOURS:
                state = weather.moon_state(moon, days_passed, hour)
                moons.append({"moon": name, "days_passed": days_passed, "hour": hour, "angle": state["angle"],
                              "axis_offset": state["axis_offset"], "phase": state["phase"],
                              "shadow_blend": state["shadow_blend"], "alpha": state["alpha"]})

    return {
        "weathers": [{"name": w["name"],
                      "transition_delta": w["transition_delta"]} for w in table],
        "results": results,
        "sun": sun,
        "moons": moons,
    }


def compare(reference, actual, tolerance: float = 1e-6, path: str = "") -> list:
    """Difference lines between the reference dump and the game's JSON; empty when the two agree.

    Dicts are walked in sorted key order, lists item by item, numbers within tolerance. bool is checked before
    numbers, because in Python True == 1.
    """
    if isinstance(reference, dict) and isinstance(actual, dict):
        lines = []
        for key in sorted(set(reference) | set(actual)):
            if key not in actual:
                lines.append("%s.%s: missing in actual" % (path, key))
            elif key not in reference:
                lines.append("%s.%s: missing in reference" % (path, key))
            else:
                lines.extend(compare(reference[key], actual[key], tolerance, "%s.%s" % (path, key)))
        return lines
    if isinstance(reference, list) and isinstance(actual, list):
        if len(reference) != len(actual):
            return ["%s: length %d != %d" % (path, len(reference), len(actual))]
        lines = []
        for index, (ref, act) in enumerate(zip(reference, actual)):
            lines.extend(compare(ref, act, tolerance, "%s[%d]" % (path, index)))
        return lines
    if isinstance(reference, bool) or isinstance(actual, bool):
        if isinstance(reference, bool) and isinstance(actual, bool) and reference == actual:
            return []
        return ["%s: %s != %s" % (path, reference, actual)]
    if isinstance(reference, (int, float)) and isinstance(actual, (int, float)):
        if abs(reference - actual) > tolerance:
            return ["%s: %s != %s" % (path, reference, actual)]
        return []
    if reference != actual:
        return ["%s: %s != %s" % (path, reference, actual)]
    return []


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Write the weather reference JSON and compare it with the game's")
    parser.add_argument("--out", metavar="FILE", help="write the reference dump as JSON")
    parser.add_argument("--compare", metavar="FILE", help="read the game's JSON and compare it with the dump")
    parser.add_argument("--ini", metavar="FILE", help="a Morrowind.ini put on top of config/fallback.cfg")
    args = parser.parse_args(argv)
    if not args.out and not args.compare:
        parser.print_usage()
        return 2

    settings = fallback.load(REPO / "config" / "fallback.cfg", args.ini)
    reference = dump(settings)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(reference, f, indent=1, sort_keys=True)
        return 0

    actual = json.loads(Path(args.compare).read_text(encoding="utf-8"))
    lines = compare(reference, actual)
    for line in lines[:MAX_PRINTED]:
        print(line)
    print("weather dump: %d differences" % len(lines))
    return 1 if lines else 0


if __name__ == "__main__":
    sys.exit(main())
