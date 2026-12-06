"""Golden files for the C++ data layer (tests/fixtures/runtime), produced by the Python rules.

Synthetic inputs only: no game data. Run after changing coords.py, scene.py, textures.py or materials.py:
  venv/Scripts/python.exe tests/runtime_fixtures.py
"""
from __future__ import annotations

import json
import math
import random
import struct
import sys
from functools import cmp_to_key
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "tes3tool"), str(ROOT / "tools")]

from PIL import Image  # noqa: E402

import coords  # noqa: E402
import lights  # noqa: E402
from esm_reader import LIGHT_FLAGS  # noqa: E402
from esm_reader import read_record, iter_subrecords  # noqa: E402
from glb_write import write_glb  # noqa: E402
from materials import alpha_mode, instance_name  # noqa: E402
from scene import interior_file_name, model_key, skip_reason, has_collision  # noqa: E402
from textures import texture_key  # noqa: E402
import walk_rules  # noqa: E402
import anim  # noqa: E402
import fallback  # noqa: E402
import audio_records  # noqa: E402
import weather  # noqa: E402
import sky_rules  # noqa: E402
import sound_survey  # noqa: E402
import wav  # noqa: E402
import sound_rules  # noqa: E402
import actor_survey  # noqa: E402
import actor_box  # noqa: E402
import bodies  # noqa: E402
import creature_survey  # noqa: E402
import leveled  # noqa: E402
import npc_bodies  # noqa: E402
import equipment  # noqa: E402
import items  # noqa: E402
import tooltips  # noqa: E402
import dialogue  # noqa: E402
import dialogue  # noqa: E402
import hypertext  # noqa: E402
import skinning  # noqa: E402
import weather_dump  # noqa: E402
import esm_reader  # noqa: E402
import esm_write  # noqa: E402
import bsa_write  # noqa: E402
from bsa_reader import BsaArchive  # noqa: E402

OUT = Path(__file__).resolve().parent / "fixtures" / "runtime"
ROTATIONS = [(0, 0, 0), (90, 0, 0), (0, 90, 0), (0, 0, 90), (30, -45, 120), (180, 10, -170),
             (359, 1, 2), (90, 90, 0), (-30, 200, -170), (0.5, 0.25, 359.75)]
POSITIONS = [(0.0, 0.0, 0.0), (-9295.8, -72851.8, 250.0), (1234.5, -678.25, -91.0)]
SCALES = [0.3, 1.0, 1.22, 2.5]


def _round(values):
    return [round(float(v), 9) for v in values]


def _dump(path: Path, data) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=1, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    return path


def _ue_transform(pos, rot, scale) -> dict:
    return {"loc": _round(coords.mw_to_ue_position(pos)), "quat": _round(coords.mw_to_ue_quat(rot)),
            "scale": coords.clamp_scale(scale)}


def coords_cases() -> dict:
    cases = []
    for i, rot in enumerate(ROTATIONS):
        pos = POSITIONS[i % len(POSITIONS)]
        scale = SCALES[i % len(SCALES)]
        t = _ue_transform(pos, rot, scale)
        cases.append({"pos": list(pos), "rot": list(rot), "scale": scale,
                      "loc": t["loc"], "quat": t["quat"], "ue_scale": t["scale"]})
    cells = [{"grid": [x, y], "origin": _round(coords.cell_origin_ue(x, y))} for x, y in [(0, 0), (-2, -9), (5, 3)]]
    yaw = [{"rot_z": r, "yaw": coords.player_yaw_ue(r)} for r in (0.0, 90.0, 300.0, -45.0)]
    inverse = []
    for ue in [(0.0, 0.0, 0.0), (-13281.0, 104087.0, 500.0), (11703.9, -11704.1, -50.0), (-0.01, 0.01, 0.0)]:
        mw = coords.ue_to_mw_position(ue)
        inverse.append({"ue": list(ue), "mw": _round(mw), "grid": list(coords.grid_of(mw))})
    return {"cases": cases, "cells": cells, "yaw": yaw, "inverse": inverse}


SCENE_RULES = [
    ("STAT", "x/Ex_De_Ship.NIF", []), ("STAT", "x\\ex_ship_plank.nif", []), ("NPC_", "b/b_n_dark elf_m_head_01.nif", []),
    ("CREA", "r/siltstrider.nif", []), ("LEVC", "", []), ("", "x/a.nif", []), ("STAT", "", []),
    ("STAT", "Marker_Arrow.nif", []), ("DOOR", "editormarker_box.nif", []), ("LIGH", "l/light_com_lantern_02.nif", []),
    ("ACTI", "x/chimney_smoke02.nif", ["Chimney_Smoke02.NIF"]), ("ACTI", "chimney_smoke02.nif", ["chimney_smoke02.nif"]),
    ("STAT", " f/Flora_BC_Tree_02.nif ", []), ("STAT", "x/no_extension", []),
    ("LIGH", "", []), ("DOOR", "", []),
    ("CONT", "o/contain_barrel_01.nif", []),
    ("MISC", "m/misc_com_bottle_01.nif", []),
    ("STAT", "f/Flora_Grass_01.NIF", [], ["f\\flora_grass_01.nif"]),
]


def scene_rule_cases() -> dict:
    cases = []
    for item in SCENE_RULES:
        if len(item) == 4:
            record_type, model, skip, no_coll = item
        else:
            record_type, model, skip = item
            no_coll = []
        skip_keys = frozenset(model_key(m) for m in skip)
        no_collision_keys = frozenset(model_key(m) for m in no_coll)
        key = model_key(model)
        ref = {"record_type": record_type, "model_path": model}
        reason = skip_reason(ref, skip_keys)
        collision = has_collision(ref, no_collision_keys)
        cases.append({"record_type": record_type, "model_path": model, "skip_models": sorted(skip_keys),
                      "no_collision_models": sorted(no_collision_keys), "key": key,
                      "glb": str(Path(key).with_suffix(".glb")).replace("\\", "/") if key else "",
                      "reason": reason, "collision": collision})
    return {"cases": cases}


TEXTURE_NAMES = ["textures\\Tx_BC_Bark_02.tga", "Tx_Sail.dds", "textures/a/B c.TGA", "tx.with.dots.bmp",
                 "TEXTURES\\tx_window_pane", "  tx_padded.tga  "]


def texture_cases() -> dict:
    return {"cases": [{"name": n, "key": texture_key(n)} for n in TEXTURE_NAMES]}


MATERIAL_INPUTS = [
    ("opaque", {"opaque": 1.0, "clear": 0.0, "partial": 0.0}, "textures\\tx_bark.tga", True),
    ("test", {"opaque": 0.4, "clear": 0.6, "partial": 0.0}, "tx_leaves.dds", False),
    ("blend", {"opaque": 0.44, "clear": 0.455, "partial": 0.1}, "tx_bc_fern_01.tga", True),
    ("blend", {"opaque": 0.95, "clear": 0.0499, "partial": 0.0001}, "tx_sail.tga", False),
    ("blend", {"opaque": 1.0, "clear": 0.0, "partial": 0.0}, "tx_glass_opaque.tga", False),
    ("blend", {"opaque": 0.2, "clear": 0.05, "partial": 0.75}, "a/tx_edge.tga", True),
]


def material_cases() -> dict:
    cases = []
    for alpha, info, texture, vc in MATERIAL_INPUTS:
        mode = alpha_mode({"alpha": alpha}, {"alpha": info})
        cases.append({"alpha": alpha, "info": info, "texture": texture, "vertex_colors": vc, "mode": mode,
                      "instance": instance_name(texture_key(texture), mode, vc)})
    return {"cases": cases}


LIGHT_RADII = [16, 128, 256, 512, 1024]
LIGHT_DISTANCE_FACTORS = [0.0, 0.1, 0.5, 1.0, 1.3, 1.65, 1.99, 2.0, 2.5]
LIGHT_BRIGHTNESS_CASES = [
    ("steady", 0, 0.0, 7.0, 1.0),
    ("negative", LIGHT_FLAGS["negative"], 0.0, 7.0, 1.0),
    ("pulse", LIGHT_FLAGS["pulse"], 0.0, 0.0, 1.0),
    ("pulse", LIGHT_FLAGS["pulse"], 0.0, 0.25, 0.8),
    ("pulse", LIGHT_FLAGS["pulse"], 0.0, 0.5, 0.6),
    ("pulse", LIGHT_FLAGS["pulse"], 0.0, 1.0, 1.0),
    ("pulse", LIGHT_FLAGS["pulse"], 0.25, 0.0, 0.8),
    ("pulse_slow", LIGHT_FLAGS["pulse_slow"], 0.0, 1.0, 0.6),
    ("pulse_slow", LIGHT_FLAGS["pulse_slow"], 0.0, 2.0, 1.0),
    ("flicker+pulse_slow", LIGHT_FLAGS["flicker"] | LIGHT_FLAGS["pulse_slow"], 0.0, 1.0, 0.6),
    ("flicker", LIGHT_FLAGS["flicker"], 0.13, 0.7, 0.858020997772),
    ("flicker_slow", LIGHT_FLAGS["flicker_slow"], 0.13, 1.4, 0.858020997772),
    ("flicker", LIGHT_FLAGS["flicker"], 0.4, 0.7, 0.665715899604),
]


def light_cases() -> dict:
    """Unrounded: C++ compares with 1e-9 (attenuation, intensity) and 1e-6 (brightness)."""
    attenuation = [{"radius": r, "values": list(lights.attenuation(float(r)))} for r in LIGHT_RADII]
    intensity = [{"radius": r, "distance": r * f, "value": lights.intensity_at(float(r), r * f)}
                 for r in LIGHT_RADII for f in LIGHT_DISTANCE_FACTORS]
    brightness = [{"name": name, "flags": flags, "phase": phase, "time": t, "value": value}
                  for name, flags, phase, t, value in LIGHT_BRIGHTNESS_CASES]
    return {"attenuation": attenuation, "intensity": intensity, "brightness": brightness}


FALLBACK_CFG = "\n".join([
    "# a comment",
    "fallback=Weather_Clear_Sky_Day_Color,095,135,203",
    "  fallback=Weather_Sunrise_Time,6  ",
    "fallback=NoComma",
    "fallback=,EmptyKey",
    "content=Morrowind.esm",
    "fallback=Weather_Sky_Pre-Sunrise_Time,.5",
    "fallback=Weather_Clear_Cloud_Texture, Tx_Sky_Clear.dds",
    "fallback=Bad_Number,abc",
    "fallback=Two_Parts,1,2",
    "fallback=Bad_Part,1,x,3",
    "fallback=Spaced, 95 , 135 , 203 ",
    "fallback=Weather_Sunrise_Time,7",
    "",
])
FALLBACK_INI = "\r\n".join([
    "; a comment",
    "Before Any Section=ignored",
    "[Weather Clear]",
    "Sky Day Color=100,140,210",
    "  Cloud Speed = 1.25 ",
    "[General]",
    "No equals sign",
    "=EmptyKey",
    "Test Value=a=b",
    "[ Weather ]",
    "Sunrise Time=5",
])
FALLBACK_FLOATS = [("WEATHER_SUNRISE_TIME", 0.0), ("Weather_Sky_Pre-Sunrise_Time", 0.0), ("Missing", 0.0),
                   ("Bad_Number", 1.5), ("Weather_Clear_Cloud_Speed", -1.0)]
FALLBACK_COLORS = [("Weather_Clear_Sky_Day_Color", (0, 0, 0)), ("Spaced", (0, 0, 0)), ("Two_Parts", (0, 0, 0)),
                   ("Bad_Part", (1, 2, 3)), ("Missing", (4, 5, 6)), ("Weather_Sunrise_Time", (7, 8, 9))]


def fallback_cases() -> dict:
    """Settings of Morrowind: the cfg and ini texts, their dicts, the merged dict and typed lookups in it."""
    cfg = fallback.parse_fallback_cfg(FALLBACK_CFG)
    ini = fallback.parse_morrowind_ini(FALLBACK_INI)
    both = fallback.merged(cfg, ini)
    return {
        "cfg_text": FALLBACK_CFG, "cfg": cfg, "ini_text": FALLBACK_INI, "ini": ini, "merged": both,
        "floats": [{"key": key, "default": default, "value": fallback.get_float(both, key, default)}
                   for key, default in FALLBACK_FLOATS],
        "colors": [{"key": key, "default": list(default), "value": list(fallback.get_color(both, key, default))}
                   for key, default in FALLBACK_COLORS],
    }


def _sub(kind: str, payload: bytes) -> bytes:
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def _snam(name: str, chance: int) -> bytes:
    return _sub("SNAM", name.encode("latin-1").ljust(32, b"\x00") + bytes([chance]))


def esm_weather_cases() -> dict:
    """GLOB, REGN and the region of a CELL: record data in hex and what the Python readers make of it."""
    f32 = lambda v: struct.pack("<f", v)  # noqa: E731
    globs = [
        _sub("NAME", b"Timescale\x00") + _sub("FNAM", b"s\x00") + _sub("FLTV", f32(30.0)),
        _sub("NAME", b"GameHour\x00") + _sub("FNAM", b"f") + _sub("FLTV", f32(9.25)),
        _sub("NAME", b"DaysPassed\x00") + _sub("FNAM", b"l\x00") + _sub("FLTV", f32(1234.0)),
        _sub("NAME", b"NoType\x00") + _sub("FLTV", f32(-2.5)),
        _sub("NAME", b"EmptyType\x00") + _sub("FNAM", b"") + _sub("FLTV", f32(1.0)),
        _sub("NAME", b"ShortValue\x00") + _sub("FNAM", b"l\x00") + _sub("FLTV", b"\x01\x02"),
        _sub("FNAM", b"s\x00"),
    ]
    regions = [
        _sub("NAME", b"Bitter Coast Region\x00") + _sub("FNAM", b"Bitter Coast\x00")
        + _sub("WEAT", bytes([10, 60, 10, 0, 10, 10, 0, 0])) + _sub("BNAM", b"ex_bittercoast_sleep\x00")
        + _sub("CNAM", bytes([35, 255, 15, 0])) + _snam("Swamp 1", 15) + _snam("Swamp 2", 20),
        _sub("NAME", b"Felsaad Coast Region\x00") + _sub("FNAM", b"Felsaad Coast\x00")
        + _sub("WEAT", bytes([30, 10, 15, 15, 0, 0, 0, 0, 20, 10])) + _snam("x" * 32, 255)
        + _sub("SNAM", b"short\x00" + bytes([9])),
        _sub("NAME", b"No Weather\x00"),
        _sub("WEAT", bytes([1, 2, 3])),
    ]
    frmr = _sub("FRMR", struct.pack("<I", 1)) + _sub("NAME", b"barrel_01\x00")
    cells = [
        _sub("NAME", b"\x00") + _sub("DATA", struct.pack("<Iii", 0, -2, -9)) + _sub("RGNN", b"Bitter Coast Region\x00")
        + frmr,
        _sub("NAME", b"Seyda Neen\x00") + _sub("DATA", struct.pack("<Iii", 0, -2, -9)) + frmr,
        _sub("NAME", b"\x00") + _sub("DATA", struct.pack("<Iii", 0, 1, 1)) + frmr + _sub("RGNN", b"After Frmr\x00"),
        _sub("NAME", b"\x00") + _sub("RGNN", b"NoTerminator"),
    ]
    region_keys = ("id", "name", "weather", "sleep_creature", "sounds")
    return {
        "globals": [{"hex": data.hex(), **esm_reader.parse_glob(data)} for data in globs],
        "regions": [{"hex": data.hex(), **{k: audio_records.parse_regn(data)[k] for k in region_keys}}
                    for data in regions],
        "cells": [{"hex": data.hex(), "region": esm_reader.get_cell_region(data)} for data in cells],
    }


WEATHER_HOURS = [0.0, 5.75, 6.0, 6.5, 7.25, 8.5, 12.0, 16.2, 17.5, 18.0, 18.9, 19.6, 20.0, 20.7, 23.0]
WEATHER_RESULT_KEYS = ("sky", "fog", "ambient", "sun", "sun_disc", "sun_disc_alpha", "fog_depth", "night_fade",
                       "night", "cloud_texture", "next_cloud_texture", "cloud_blend_factor", "cloud_speed",
                       "glare_view", "wind_speed", "distant_fog_factor", "distant_fog_offset")
WEATHER_TRANSITIONS = [(0, 4, 0.0, 12.0), (0, 4, 0.25, 12.0), (4, 5, 0.5, 19.0), (9, 0, 0.9, 6.5), (7, 6, 1.0, 23.0)]
# (operation, argument): "add" a weather id or "step" real seconds, applied in order to a state that starts clear.
WEATHER_STEPS = [("step", 5.0), ("add", 0), ("add", 4), ("step", 10.0), ("add", 4), ("add", 9), ("add", 2),
                 ("step", 50.0), ("step", 20.0), ("step", 1.0), ("step", 200.0), ("add", 0), ("step", 70.0)]
MOON_DAYS = [0, 1, 2, 5, 17, 40, 365]
MOON_HOURS = [0.0, 3.0, 7.5, 9.0, 14.5, 16.0, 20.0, 23.0]
TIME_STEPS = [((9.0, 16, 7, 427, 0), 120.0, 30.0), ((23.5, 16, 7, 427, 0), 60.0, 30.0),
              ((23.5, 31, 7, 427, 14), 3600.0, 30.0), ((12.0, 31, 11, 427, 100), 3600.0, 60.0),
              ((0.0, 28, 1, 428, 3), 2880.0, 30.0), ((5.0, 1, 0, 427, 0), 0.0, 30.0), ((5.0, 1, 0, 427, 0), 10.0, 0.0)]


def _plain(value):
    return list(value) if isinstance(value, tuple) else value


def weather_cases() -> dict:
    """Weather, sun, moons and game time on config/fallback.cfg (tools/tes3tool/weather.py). Unrounded."""
    settings = fallback.load(ROOT / "config" / "fallback.cfg")
    times = weather.time_settings(settings)
    table = weather.weather_table(settings)

    def pick(res):
        return {key: _plain(res[key]) for key in WEATHER_RESULT_KEYS}

    state = weather.new_transition_state(0)
    steps = []
    for op, arg in WEATHER_STEPS:
        state = weather.add_transition(state, arg) if op == "add" else weather.step_transition(state, table, arg)
        steps.append({"op": op, "arg": arg, "state": dict(state),
                      "result": pick(weather.state_result(table, times, state, 12.0))})
    rolls = [1, 10, 11, 70, 71, 80, 81, 90, 91, 100]
    chance_sets = [[10, 60, 10, 0, 10, 10, 0, 0, 0, 0], [0, 0, 0, 0, 0, 0, 0, 100, 0, 0],
                   [30, 10, 15, 15, 0, 0, 0, 0, 20, 10], [20, 20, 0, 0, 0, 0, 0, 0, 0, 0]]
    return {
        "times": times,
        "weathers": [{"name": w["name"], "transition_delta": w["transition_delta"],
                      "clouds_maximum_percent": w["clouds_maximum_percent"]} for w in table],
        "results": [{"weather": i, "hour": h, **pick(weather.result(table, times, i, h))}
                    for i in range(len(table)) for h in WEATHER_HOURS],
        "transitions": [{"current": c, "next": n, "factor": f, "hour": h,
                         **pick(weather.transition_result(table, times, c, n, f, h))}
                        for c, n, f, h in WEATHER_TRANSITIONS],
        "sun": [{"hour": h, **{k: _plain(v) for k, v in weather.sun_state(times, h).items()}}
                for h in WEATHER_HOURS + [13.0]],
        "choose": [{"chances": chances, "roll": roll, "weather": weather.choose_weather(chances, roll)}
                   for chances in chance_sets for roll in rolls],
        "steps": steps,
        "moons": [{"moon": name, "days_passed": d, "hour": h,
                   **weather.moon_state(weather.moon_settings(settings, name), d, h)}
                  for name in ("Masser", "Secunda") for d in MOON_DAYS for h in MOON_HOURS],
        "time": [{"start": weather.new_game_time(*start), "real_seconds": seconds, "timescale": scale,
                  "end": weather.advance_time(weather.new_game_time(*start), seconds, scale)}
                 for start, seconds, scale in TIME_STEPS],
    }


def sky_rule_cases() -> dict:
    """Rules of the sky geometry (tools/tes3tool/sky_rules.py). Unrounded."""
    alpha = [{"kind": kind, "index": i, "alpha": sky_rules.vertex_alpha(kind, i)}
             for kind in ("atmosphere", "clouds") for i in (0, 1, 2, 17, 32, 33, 48, 49, 64, 65, 200)]
    alpha += [{"kind": "stars", "index": 5, "alpha": sky_rules.vertex_alpha("stars", 5)}]
    alpha += [{"kind": "stars", "index": 5, "original_red": red, "alpha": sky_rules.vertex_alpha("stars", 5, red)}
              for red in (1.0, 0.5, 0.0)]
    angles = [(0.0, 0.0), (90.0, 0.0), (0.0, 90.0), (45.0, 35.0), (30.0, 50.0), (179.0, 35.0), (112.5, 50.0)]
    return {
        "vertex_alpha": alpha,
        "moon_textures": [{"moon": moon, "phase": phase, "texture": sky_rules.moon_texture(moon, phase)}
                          for moon in ("Masser", "Secunda", "masser") for phase in range(8)],
        # What the C++ port answers with an empty string.
        "bad_moon_textures": [{"moon": "Masser", "phase": 8}, {"moon": "Masser", "phase": -1},
                              {"moon": "Sun", "phase": 0}],
        "moon_circles": [{"moon": moon, "texture": sky_rules.moon_circle_texture(moon)}
                         for moon in ("Masser", "Secunda", "SECUNDA")],
        "moon_directions": [{"angle": a, "axis_offset": b, "direction": list(sky_rules.moon_direction(a, b))}
                            for a, b in angles],
        "moon_sizes": [{"setting": s, "size": sky_rules.moon_size(s)} for s in (55.0, 20.0, 0.0, 125.0)],
        "angular_sizes": [{"size": s, "degrees": sky_rules.body_angular_size_deg(s)} for s in (450.0, 198.0, 72.0)],
        "cloud_scrolls": [{"timer": t, "real_seconds": s, "cloud_speed": c, "value": sky_rules.cloud_scroll(t, s, c)}
                          for t, s, c in ((1.0, 10.0, 1.25), (0.0, 0.016, 3.0), (5.5, 2.0, 0.0))],
        "stars_rolls": [{"roll": r, "real_seconds": s, "timescale": x, "value": sky_rules.stars_roll(r, s, x)}
                        for r, s, x in ((0.0, 11520.0, 30.0), (1.0, 0.016, 30.0), (2.0, 5.0, 0.0))],
        "cloud_colors": [{"fog": list(fog), "color": list(sky_rules.cloud_color(fog))}
                         for fog in ((0.5, 0.25, 0.9), (0.0, 0.0, 0.0))],
    }


def esm_sound_cases() -> dict:
    """SOUN and the sounds of DOOR and LIGH: record data in hex and what the Python readers make of it."""
    souns = [
        _sub("NAME", b"Door Latched One Open\x00") + _sub("FNAM", b"Fx\\envrn\\latch.wav\x00")
        + _sub("DATA", bytes([255, 5, 40])),
        _sub("NAME", b"rain\x00") + _sub("FNAM", b"Fx\\envrn\\rainmed.wav\x00") + _sub("DATA", bytes([128, 0, 0])),
        _sub("NAME", b"NoFile\x00") + _sub("DATA", bytes([1, 2, 3])),
        _sub("NAME", b"ShortData\x00") + _sub("FNAM", b"Fx\\a.wav\x00") + _sub("DATA", bytes([9, 9])),
        _sub("NAME", b"NoData\x00") + _sub("FNAM", b"Fx\\b.wav\x00"),
        _sub("FNAM", b"Fx\\noname.wav\x00") + _sub("DATA", bytes([0, 0, 255])),
    ]
    doors = [
        _sub("NAME", b"in_hlaalu_door\x00") + _sub("MODL", b"d\\in_hlaalu_door.nif\x00") + _sub("FNAM", b"Door\x00")
        + _sub("SNAM", b"Door Latched One Open\x00") + _sub("ANAM", b"Door Latched One Close\x00"),
        _sub("NAME", b"open_only\x00") + _sub("SNAM", b"Door Stone Open\x00"),
        _sub("NAME", b"close_only\x00") + _sub("ANAM", b"Door Stone Close\x00"),
        _sub("NAME", b"silent_door\x00") + _sub("MODL", b"d\\door.nif\x00"),
        _sub("NAME", b"no_terminator") + _sub("SNAM", b"Open") + _sub("ANAM", b"Close"),
    ]
    lights = [
        _sub("NAME", b"light_fire\x00") + _sub("MODL", b"l\\light_fire.nif\x00")
        + _sub("LHDT", struct.pack("<fIiiBBBBi", 1.0, 0, -1, 256, 255, 128, 0, 0, 8)) + _sub("SNAM", b"Fire\x00"),
        _sub("NAME", b"light_quiet\x00") + _sub("LHDT", struct.pack("<fIiiBBBBi", 0.0, 0, 0, 64, 1, 2, 3, 0, 0)),
        _sub("NAME", b"light_empty_sound\x00") + _sub("SNAM", b"\x00"),
    ]
    return {
        "sounds": [{"hex": data.hex(), **audio_records.parse_soun(data)} for data in souns],
        "doors": [{"hex": data.hex(), **sound_survey.door_sounds(data)} for data in doors],
        "lights": [{"hex": data.hex(), **sound_survey.light_sound(data)} for data in lights],
    }


def _wav(fmt_tag, channels, rate, bits, payload, before=b"", data_size=None, fmt=True, data=True, order="fd"):
    block = channels * bits // 8
    fmt_chunk = _sub("fmt ", struct.pack("<HHIIHH", fmt_tag, channels, rate, rate * block, block, bits)) if fmt else b""
    size = len(payload) if data_size is None else data_size
    data_chunk = (b"data" + struct.pack("<I", size) + payload) if data else b""
    body = before + (fmt_chunk + data_chunk if order == "fd" else data_chunk + fmt_chunk)
    return b"RIFF" + struct.pack("<I", 4 + len(body)) + b"WAVE" + body


def wav_cases() -> dict:
    """WAV files in hex and what tools/tes3tool/wav.py makes of them: the samples, or the error text."""
    s16 = lambda *values: struct.pack("<%dh" % len(values), *values)  # noqa: E731
    files = {
        "mono16": _wav(1, 1, 22050, 16, s16(0, 1000, -1000, 32767, -32768)),
        "stereo16": _wav(1, 2, 44100, 16, s16(1, -1, 2, -2, 3, -3)),
        "mono8": _wav(1, 1, 11025, 8, bytes([128, 255, 0, 129])),
        "stereo8": _wav(1, 2, 11025, 8, bytes([0, 255, 128, 64, 200])),
        "list_before_fmt": _wav(1, 1, 22050, 16, s16(7, 8), before=b"LIST" + struct.pack("<I", 3) + b"abc\x00"),
        "data_before_fmt": _wav(1, 1, 22050, 16, s16(5, 6, 7), order="df"),
        "data_size_too_big": _wav(1, 1, 22050, 16, s16(11, 12), data_size=1000),
        "odd_bytes": _wav(1, 2, 22050, 16, s16(1, 2) + b"\x09"),
        "incomplete_frame": _wav(1, 2, 22050, 16, s16(1, 2, 3)),
        "empty_data": _wav(1, 1, 22050, 16, b""),
        "not_riff": b"RIFX" + b"\x00" * 40,
        "not_wave": b"RIFF" + struct.pack("<I", 4) + b"AVI ",
        "too_short": b"RIFF",
        "no_fmt": _wav(1, 1, 22050, 16, s16(1), fmt=False),
        "adpcm": _wav(2, 1, 22050, 16, s16(1)),
        "three_channels": _wav(1, 3, 22050, 16, s16(1, 2, 3)),
        "bits24": _wav(1, 1, 22050, 24, b"\x00" * 6),
        "no_data": _wav(1, 1, 22050, 16, b"", data=False),
        "rate0": _wav(1, 1, 0, 16, s16(1)),
    }
    cases = []
    for name, data in files.items():
        case = {"name": name, "hex": data.hex()}
        try:
            parsed = wav.parse_wav(data)
            case.update(parsed, peak=wav.peak(parsed))
        except wav.WavError as error:
            case["error"] = str(error)
        cases.append(case)
    return {"files": cases}


def sound_rule_cases() -> dict:
    """Rules of the sound (tools/tes3tool/sound_rules.py). Unrounded."""
    settings = fallback.load(ROOT / "config" / "fallback.cfg")
    region = [("a", 15), ("b", 20)]
    heavy = [("a", 80), ("b", 60)]
    ticks, state = [], {"time_passed": 0.0, "time_to_next": 0.0}
    for seconds, roll in ((0.5, 0.25), (1.9, 0.5), (0.1, 1.0), (4.0, 0.0), (0.5, 0.0), (0.6, 0.75)):
        state, due = sound_rules.region_sound_tick(state, seconds, 1.0, 5.0, roll)
        ticks.append({"seconds": seconds, "roll": roll, "due": due, "state": dict(state)})
    tracks, tracklist, last = [], [], -1
    for roll in (1, 0, 5, 2, 7, 3, 0, 0):
        last_before = last
        last, tracklist = sound_rules.next_track(tracklist, 3, last, roll)
        tracks.append({"roll": roll, "last_played": last_before, "track": last, "tracklist": list(tracklist)})
    thunder = [(1.0, 1.0, 0.1, 0.4, 0.6, 4.0, 0.9, 2), (1.0, 1.0, 0.1, 0.4, 0.6, 4.0, 0.001, 2),
               (0.2, 1.0, 0.1, 0.4, 0.6, 4.0, 0.9, 0), (1.0, 0.5, 0.1, 0.4, 0.6, 4.0, 0.0, 1),
               (1.0, 1.0, 0.1, 0.0, 0.6, 4.0, 0.0, 1), (0.0, 0.8, 0.016, 0.4, 0.6, 4.0, 0.0, 3),
               (0.5, 0.6, 0.016, 0.4, 0.6, 4.0, 0.0, 0)]
    steps = []
    for args in thunder:
        flash, index = sound_rules.thunder_step(*args)
        steps.append({"args": list(args), "flash": flash, "sound": -1 if index is None else index})
    flags = [(left, flying, swimming, water, ground) for left in (True, False) for flying in (False, True)
             for swimming in (False, True) for water in (False, True) for ground in (False, True)]
    return {
        "params": [{"bytes": list(b), **sound_rules.sound_params(*b)}
                   for b in ((255, 5, 40), (128, 0, 0), (0, 0, 255), (255, 10, 1), (64, 0, 1), (200, 3, 0))],
        "attenuation": [{"distance": d, "min": 100.0, "max": 2000.0, "gain": sound_rules.attenuation(d, 100.0, 2000.0)}
                        for d in (0.0, 50.0, 100.0, 200.0, 1999.0, 2000.0, 2001.0)],
        "region_ticks": ticks,
        "region_picks": [{"sounds": [list(s) for s in sounds], "roll": roll, "dice": sound_rules.region_sound_dice(sounds),
                          "sound": sound_rules.region_sound_pick(sounds, roll)}
                         for sounds, rolls in ((region, (0, 14, 15, 34, 35, 99)), (heavy, (79, 80, 139)), ([], (0,)))
                         for roll in rolls],
        "weather_loops": [{"weather": name, "sound": sound_rules.weather_loop_sound(settings, name)}
                          for name in weather.WEATHERS],
        "loop_volumes": [{"factor": f, "threshold": t, "which": which, "volume": volume}
                         for f, t in ((0.0, 0.0), (0.25, 0.0), (0.5, 0.0), (0.75, 0.0), (1.0, 0.0), (0.3, 0.6),
                                      (0.6, 0.6), (0.8, 0.6))
                         for which, volume in [sound_rules.weather_loop_volume(f, t)]],
        "thunder_steps": steps,
        "footsteps": [{"left": f[0], "flying": f[1], "swimming": f[2], "in_water": f[3], "on_ground": f[4],
                       "sound": sound_rules.footstep_sound(*f)} for f in flags],
        "steps_due": [{"before": a, "after": b, "stride": s, "steps": sound_rules.steps_due(a, b, s)}
                      for a, b, s in ((0.0, 99.0, 100.0), (99.0, 100.0, 100.0), (50.0, 350.0, 100.0),
                                      (0.0, 10.0, 0.0), (199.5, 200.5, 100.0))],
        "tracks": tracks,
        "door_offsets": [{"opening": o, "angle": a, "offset": sound_rules.door_sound_offset(o, a)}
                         for o, a in ((True, 0.0), (True, 45.0), (True, 90.0), (False, 90.0), (False, 30.0),
                                      (False, 120.0))],
        "underwater": [{"gain": g, "pitch": p, "result": list(sound_rules.underwater(g, p))}
                       for g, p in ((1.0, 1.0), (0.5, 2.0))],
    }


def _npco(count: int, item: str) -> bytes:
    return _sub("NPCO", struct.pack("<i", count) + item.encode("latin-1").ljust(32, b"\x00"))


def _radt(flags: int = 0, skills=(), attributes=(), heights=(1.0, 1.0), weights=(1.0, 1.0)) -> bytes:
    """A RADT subrecord: 7 (skill, bonus) int32 pairs, the 8 attributes of each sex as int32 pairs, the height
    and the weight of the male and of the female as floats, then the flags (bit 1 playable, bit 2 beast)."""
    data = bytearray(140)
    for i, (skill, bonus) in enumerate(skills[:7]):
        struct.pack_into("<ii", data, i * 8, skill, bonus)
    for i, value in enumerate(attributes[:16]):
        struct.pack_into("<i", data, 56 + i * 4, value)
    struct.pack_into("<4f", data, 120, heights[0], heights[1], weights[0], weights[1])
    struct.pack_into("<I", data, 136, flags)
    return bytes(data)


def esm_actor_cases() -> dict:
    """NPC_, CREA, BODY and RACE: record data in hex and what tools/tes3tool/actor_survey.py makes of it."""
    npcs = [
        _sub("NAME", b"fargoth\x00") + _sub("FNAM", b"Fargoth\x00") + _sub("MODL", b"\x00")
        + _sub("RNAM", b"Wood Elf\x00") + _sub("CNAM", b"Commoner\x00") + _sub("BNAM", b"b_n_wood elf_m_head_02\x00")
        + _sub("KNAM", b"b_n_wood elf_m_hair_03\x00") + _sub("FLAG", struct.pack("<I", 0x18))
        + _npco(1, "common_shirt_01") + _npco(2, "gold_001"),
        _sub("NAME", b"indrele rathryon\x00") + _sub("FNAM", b"Indrele Rathryon\x00") + _sub("RNAM", b"Dark Elf\x00")
        + _sub("BNAM", b"b_n_dark elf_f_head_08\x00") + _sub("KNAM", b"b_n_dark elf_f_hair_01\x00")
        + _sub("FLAG", struct.pack("<I", 0x19)),
        _sub("NAME", b"with_model\x00") + _sub("MODL", b"r\\Golden Saint.NIF\x00") + _sub("FLAG", b"\x01"),
        _sub("NAME", b"bare\x00"),
    ]
    creatures = [
        _sub("NAME", b"mudcrab\x00") + _sub("MODL", b"r\\CaveMudcrab.NIF\x00") + _sub("FNAM", b"Mudcrab\x00"),
        _sub("NAME", b"no_model\x00") + _sub("FNAM", b"Nothing\x00"),
    ]
    bodies = [
        _sub("NAME", b"b_n_wood elf_m_head_02\x00") + _sub("MODL", b"b\\B_N_Wood Elf_M_Head_02.nif\x00")
        + _sub("FNAM", b"Wood Elf\x00") + _sub("BYDT", bytes([0, 0, 0, 0])),
        _sub("NAME", b"b_n_dark elf_f_hair_01\x00") + _sub("MODL", b"b\\B_N_Dark Elf_F_Hair_01.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([1, 0, 1, 0])),
        _sub("NAME", b"b_v_dark elf_m_head_01\x00") + _sub("BYDT", bytes([0, 1, 2, 0])),
        _sub("NAME", b"a_armor_part\x00") + _sub("BYDT", bytes([10, 0, 0, 2])),
        _sub("NAME", b"short_bydt\x00") + _sub("BYDT", bytes([3, 1])),
    ]
    races = [
        # A playable race of the island: the height and the weight of each sex, seven skills, eight attributes.
        _sub("NAME", b"Redguard\x00") + _sub("FNAM", b"Redguard\x00")
        + _sub("RADT", _radt(flags=1, skills=[(8, 5), (6, 5), (4, 5), (3, 5), (5, 15), (2, 5), (22, 5)],
                            attributes=[50, 40, 30, 30, 30, 30, 40, 40, 40, 40, 50, 50, 30, 40, 40, 40],
                            heights=(1.02, 1.0), weights=(1.1, 1.0))),
        # A beast race: bit 2 of the flags, the skeleton of a beast.
        _sub("NAME", b"Khajiit\x00") + _sub("FNAM", b"Khajiit\x00")
        + _sub("RADT", _radt(flags=3, skills=[(20, 15), (8, 5)], heights=(1.0, 0.95), weights=(1.0, 0.95))),
        # A race no player takes: only the beast bit.
        _sub("NAME", b"Dremora\x00") + _sub("RADT", _radt(flags=2, heights=(1.2, 1.15))),
        # A RADT that is too short, and no RADT at all: the neutral height and weight of 1.0.
        _sub("NAME", b"short_radt\x00") + _sub("RADT", _radt(flags=3)[:139]),
        _sub("NAME", b"no_radt\x00") + _sub("FNAM", b"No Data\x00"),
    ]
    return {
        "npcs": [{"hex": data.hex(), **actor_survey.parse_npc(data)} for data in npcs],
        "creatures": [{"hex": data.hex(), **actor_survey.parse_creature(data)} for data in creatures],
        "bodies": [{"hex": data.hex(), **actor_survey.parse_body_part(data)} for data in bodies],
        "races": [{"hex": data.hex(), **actor_survey.parse_race(data)} for data in races],
    }


def bodies_cases() -> dict:
    """BODY records and NPCs in hex, and the body parts tools/tes3tool/bodies.py dresses an NPC with.

    Synthetic dark elf parts: skin of both sexes, a first person part, a not playable part, a part of another
    race, an armour part, a record with a short BYDT, and two chest records of the same sex (the last id wins).
    """
    body_data = [
        _sub("NAME", b"b_n_dark elf_m_head_01\x00") + _sub("MODL", b"b\\B_N_Dark Elf_M_Head_01.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([0, 0, 0, 0])),
        _sub("NAME", b"b_n_dark elf_m_hair_01\x00") + _sub("MODL", b"b\\B_N_Dark Elf_M_Hair_01.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([1, 0, 0, 0])),
        _sub("NAME", b"b_n_dark elf_f_head_01\x00") + _sub("MODL", b"b\\B_N_Dark Elf_F_Head_01.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([0, 0, 1, 0])),
        _sub("NAME", b"b_m_dark elf_m_ne_00\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Ne_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([2, 0, 0, 0])),
        _sub("NAME", b"b_m_dark elf_m_cu_00\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Cu_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 0, 0, 0])),
        _sub("NAME", b"b_m_dark elf_m_cu_00_b\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Cu_00_B.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 0, 0, 0])),
        _sub("NAME", b"b_m_dark elf_f_cu_00\x00") + _sub("MODL", b"b\\B_M_Dark Elf_F_Cu_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 0, 1, 0])),
        _sub("NAME", b"b_m_dark elf_m_hands_00\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Hands_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([5, 0, 0, 0])),
        _sub("NAME", b"b_m_dark elf_m_hands_00_1st\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Hands_00_1st.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([5, 0, 0, 0])),
        _sub("NAME", b"b_m_dark elf_m_cu_00_npc\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Cu_00_Npc.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 0, 0x02, 0])),
        _sub("NAME", b"b_m_dark elf_m_tail_00\x00") + _sub("MODL", b"b\\B_M_Dark Elf_M_Tail_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([14, 0, 0, 0])),
        _sub("NAME", b"b_v_dark elf_m_cu_00\x00") + _sub("MODL", b"b\\B_V_Dark Elf_M_Cu_00.NIF\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 1, 0, 0])),
        _sub("NAME", b"b_m_imperial_m_cu_00\x00") + _sub("MODL", b"b\\B_M_Imperial_M_Cu_00.NIF\x00")
        + _sub("FNAM", b"Imperial\x00") + _sub("BYDT", bytes([3, 0, 0, 0])),
        _sub("NAME", b"a_chitin_cuirass\x00") + _sub("MODL", b"a\\Chitin_cuirass.nif\x00")
        + _sub("FNAM", b"Dark Elf\x00") + _sub("BYDT", bytes([3, 0, 0, 2])),
        _sub("NAME", b"short_bydt\x00") + _sub("BYDT", bytes([3, 1])),
    ]
    npc_data = [
        _sub("NAME", b"test_male\x00") + _sub("RNAM", b"Dark Elf\x00")
        + _sub("BNAM", b"b_n_dark elf_m_head_01\x00") + _sub("KNAM", b"b_n_dark elf_m_hair_01\x00")
        + _sub("FLAG", struct.pack("<I", 0x00)),
        _sub("NAME", b"test_female\x00") + _sub("RNAM", b"Dark Elf\x00")
        + _sub("BNAM", b"b_n_dark elf_f_head_01\x00") + _sub("KNAM", b"missing_hair\x00")
        + _sub("FLAG", struct.pack("<I", 0x01)),
        _sub("NAME", b"test_imperial\x00") + _sub("RNAM", b"Imperial\x00")
        + _sub("BNAM", b"b_n_dark elf_m_head_01\x00") + _sub("FLAG", struct.pack("<I", 0x00)),
        _sub("NAME", b"test_bare\x00") + _sub("RNAM", b"Dark Elf\x00") + _sub("FLAG", struct.pack("<I", 0x00)),
    ]
    body_records = [bodies.body_record(data) for data in body_data]
    npc_records = [actor_survey.parse_npc(data) for data in npc_data]
    return {
        "bodies": [{"hex": data.hex(), **rec} for data, rec in zip(body_data, body_records)],
        "npcs": [{"hex": data.hex(), **rec} for data, rec in zip(npc_data, npc_records)],
        "cases": [{"npc": rec["id"], "race": rec["race"], "female": rec["female"],
                   "parts": bodies.npc_parts(rec, body_records)} for rec in npc_records],
    }


def npc_rules_cases() -> dict:
    """The rules of bodies.py over synthetic races: the skeleton, the scale and the parts of a beast race.

    A beast race (its own feet and tail, the beast skeleton base_animkna.nif for both sexes), a humanoid race
    (the skeleton of the sex), an NPC with a model of its own, and an NPC whose race has no record at all.
    """
    def body_part(rec_id: str, part: int, race: str, female: bool = False) -> bytes:
        return (_sub("NAME", rec_id.encode("latin-1") + b"\x00")
                + _sub("MODL", (rec_id + ".NIF").encode("latin-1") + b"\x00")
                + _sub("FNAM", race.encode("latin-1") + b"\x00")
                + _sub("BYDT", bytes([part, 0, 1 if female else 0, 0])))

    def npc_rec(rec_id: str, race: str, female: bool = False, model: str = "",
                head: str = "", hair: str = "") -> bytes:
        data = _sub("NAME", rec_id.encode("latin-1") + b"\x00") + _sub("RNAM", race.encode("latin-1") + b"\x00")
        if model:
            data += _sub("MODL", model.encode("latin-1") + b"\x00")
        if head:
            data += _sub("BNAM", head.encode("latin-1") + b"\x00")
        if hair:
            data += _sub("KNAM", hair.encode("latin-1") + b"\x00")
        return data + _sub("FLAG", struct.pack("<I", 1 if female else 0))

    race_data = [
        # A beast race: bit 1 playable and bit 2 beast, its own height and weight for each sex.
        _sub("NAME", b"Beast Folk\x00") + _sub("FNAM", b"Beast Folk\x00")
        + _sub("RADT", _radt(flags=3, heights=(1.03, 1.0), weights=(1.1, 1.0))),
        _sub("NAME", b"Sun People\x00") + _sub("FNAM", b"Sun People\x00")
        + _sub("RADT", _radt(flags=1, heights=(0.9, 1.0), weights=(0.95, 0.9))),
        # A beast race whose id carries the name npcanimation.cpp looks for its swim KF in.
        _sub("NAME", b"Argonian Folk\x00") + _sub("FNAM", b"Argonian Folk\x00")
        + _sub("RADT", _radt(flags=3, heights=(1.0, 1.0), weights=(1.0, 1.0))),
    ]
    body_data = [
        body_part("bf_m_head_01", bodies.BODY_PART_HEAD, "Beast Folk"),
        body_part("bf_m_hair_01", bodies.BODY_PART_HAIR, "Beast Folk"),
        body_part("bf_m_chest", bodies.BODY_PART_CHEST, "Beast Folk"),
        body_part("bf_m_feet", bodies.BODY_PART_FOOT, "Beast Folk"),
        body_part("bf_m_tail", bodies.BODY_PART_TAIL, "Beast Folk"),
        body_part("bf_f_head_01", bodies.BODY_PART_HEAD, "Beast Folk", female=True),
        body_part("bf_f_chest", bodies.BODY_PART_CHEST, "Beast Folk", female=True),
        body_part("bf_f_feet", bodies.BODY_PART_FOOT, "Beast Folk", female=True),
        body_part("bf_f_tail", bodies.BODY_PART_TAIL, "Beast Folk", female=True),
        body_part("sp_m_chest", bodies.BODY_PART_CHEST, "Sun People"),
        body_part("sp_m_foot", bodies.BODY_PART_FOOT, "Sun People"),
        body_part("sp_f_chest", bodies.BODY_PART_CHEST, "Sun People", female=True),
        body_part("sp_f_foot", bodies.BODY_PART_FOOT, "Sun People", female=True),
    ]
    npc_data = [
        # A beast with a model of its own, as every beast NPC of Morrowind.esm has: the beast skeleton.
        npc_rec("beast_man", "Beast Folk", model="base_animKnA.nif", head="bf_m_head_01", hair="bf_m_hair_01"),
        # A beast without one: the rule of the race gives the same skeleton.
        npc_rec("beast_woman", "Beast Folk", female=True, head="bf_f_head_01"),
        # A person of a humanoid race: the skeleton of the sex, and the scale of the race.
        npc_rec("sun_woman", "Sun People", female=True),
        npc_rec("sun_man", "Sun People"),
        # A record with a model of its own that is not a skeleton of the race (Vivec).
        npc_rec("idol", "Sun People", model="x\\Idol.NIF"),
        # A race with no record: no scale, and the humanoid skeleton of the sex.
        npc_rec("nowhere_man", "Nowhere"),
        # An Argonian: the swim KF of npcanimation.cpp:522 on top of the sources of a beast.
        npc_rec("swim_man", "Argonian Folk", model="base_animKnA.nif", head="bf_m_head_01", hair="bf_m_hair_01"),
    ]
    body_records = [bodies.body_record(data) for data in body_data]
    race_records = {actor_survey.parse_race(data)["id"].lower(): actor_survey.parse_race(data) for data in race_data}
    npc_records = [actor_survey.parse_npc(data) for data in npc_data]
    cases = []
    for rec in npc_records:
        race = bodies.find_race(race_records, rec["race"])
        cases.append({
            "npc": rec["id"], "race": rec["race"], "female": rec["female"],
            "skeleton": bodies.npc_skeleton(rec, race),
            # The KF files the actor is animated by, in the order npcanimation.cpp adds them (step 18).
            "anim": bodies.npc_anim_sources(rec, race),
            "parts": [{"type": part["type"], "body": part["body"], "model": part["model"], "bone": part["bone"]}
                      for part in bodies.npc_parts(rec, body_records)],
            # The scale of the race, and the same with the scale of a reference of 2.0 on top.
            "scale": bodies.npc_scale(race, rec["female"]),
            "scale_ref2": bodies.npc_scale(race, rec["female"], 2.0),
        })
    return {
        "races": [{"hex": data.hex(), **rec} for data, rec in zip(race_data, race_records.values())],
        "bodies": [{"hex": data.hex(), **rec} for data, rec in zip(body_data, body_records)],
        "npcs": [{"hex": data.hex(), **rec} for data, rec in zip(npc_data, npc_records)],
        "cases": cases,
    }


def equipment_cases() -> dict:
    """CLOT, ARMO, BODY and NPC_ records in hex, and what tools/tes3tool/equipment.py dresses an NPC with.

    Synthetic records in the style of Morrowind.esm: the skin of a race of both sexes (female only for the chest
    and the groin, so the rest of a woman falls back to the male part), clothing with the BNAM male and CNAM
    female ids of its parts, armour with an armor rating, an enchantment, a shield, a bracer that offers the
    wrist slot again, part references with no id at all (boots have no ankle mesh), a part reference whose BODY
    record is missing, and NPCs whose inventory puts two rings, two shirts, a robe over a shirt and a full set of
    armour to the test of autoEquip and updateParts of OpenMW 0.48.
    """
    def clot(rec_id: str, item_type: int, value: int, parts, weight: float = 2.0, enchant: str = "") -> bytes:
        """A CLOT record: EDID, MODL, FNAM, CTDT, ITEX, the enchantment, then the part references."""
        data = (_sub("NAME", rec_id.encode("latin-1") + b"\x00")
                + _sub("MODL", (rec_id + ".NIF").encode("latin-1") + b"\x00")
                + _sub("FNAM", rec_id.encode("latin-1") + b"\x00")
                + _sub("CTDT", struct.pack("<IfHH", item_type, weight, value, 100))
                + _sub("ITEX", (rec_id + ".tga").encode("latin-1") + b"\x00"))
        if enchant:
            data += _sub("ENAM", enchant.encode("latin-1") + b"\x00")
        return data + _part_refs(parts)

    def armo(rec_id: str, item_type: int, value: int, armor: int, parts, weight: float = 6.0,
             health: int = 300, enchant: str = "") -> bytes:
        """An ARMO record: the same, with the AODT of loadarmo.hpp instead of the CTDT."""
        data = (_sub("NAME", rec_id.encode("latin-1") + b"\x00")
                + _sub("MODL", (rec_id + ".NIF").encode("latin-1") + b"\x00")
                + _sub("FNAM", rec_id.encode("latin-1") + b"\x00")
                + _sub("AODT", struct.pack("<Ifiiii", item_type, weight, value, health, 100, armor))
                + _sub("ITEX", (rec_id + ".tga").encode("latin-1") + b"\x00"))
        if enchant:
            data += _sub("ENAM", enchant.encode("latin-1") + b"\x00")
        return data + _part_refs(parts)

    def _part_refs(parts) -> bytes:
        """Part references as Morrowind.esm writes them: INDX byte, BNAM male id, CNAM female id."""
        data = b""
        for part in parts:
            part_type, male, female = (list(part) + ["", ""])[:3]
            data += _sub("INDX", bytes([part_type]))
            if male:
                data += _sub("BNAM", male.encode("latin-1"))
            if female:
                data += _sub("CNAM", female.encode("latin-1"))
        return data

    def body_part(rec_id: str, part: int, race: str, female: bool = False, kind: int = 0) -> bytes:
        """A BODY record: kind 0 skin, 2 armour or clothing of the race."""
        return (_sub("NAME", rec_id.encode("latin-1") + b"\x00")
                + _sub("MODL", (rec_id + ".NIF").encode("latin-1") + b"\x00")
                + _sub("FNAM", race.encode("latin-1") + b"\x00")
                + _sub("BYDT", bytes([part, 0, 1 if female else 0, kind])))

    def npc(rec_id: str, race: str, items, female: bool = False, head: str = "de_m_head",
            hair: str = "de_m_hair") -> bytes:
        data = (_sub("NAME", rec_id.encode("latin-1") + b"\x00") + _sub("RNAM", race.encode("latin-1") + b"\x00")
                + _sub("BNAM", head.encode("latin-1") + b"\x00") + _sub("KNAM", hair.encode("latin-1") + b"\x00"))
        for count, item in items:
            data += _npco(count, item)
        return data + _sub("FLAG", struct.pack("<I", 1 if female else 0))

    # The parts of the body, by the part number of loadarmo.hpp and bodies.BODY_PART_*.
    skin_parts = [(2, "ne"), (3, "cu"), (4, "gr"), (5, "ha"), (6, "wr"), (7, "fa"), (8, "ua"),
                  (9, "fo"), (10, "an"), (11, "kn"), (12, "ul")]
    body_data = [body_part("de_m_head", 0, "Dark Elf"), body_part("de_m_hair", 1, "Dark Elf"),
                 body_part("de_m_chitin_helmet", 0, "Dark Elf", kind=2)]
    for part, name in skin_parts:
        body_data.append(body_part(f"de_m_{name}", part, "Dark Elf"))
        if name in ("cu", "gr"):
            body_data.append(body_part(f"de_f_{name}", part, "Dark Elf", female=True))
    body_data += [body_part("a_m_chitin_chest", 3, "Dark Elf", kind=2),
                  body_part("a_m_chitin_greaves", 4, "Dark Elf", kind=2),
                  body_part("a_m_chitin_ul", 12, "Dark Elf", kind=2),
                  body_part("a_m_chitin_kn", 11, "Dark Elf", kind=2),
                  body_part("a_m_chitin_fo", 9, "Dark Elf", kind=2),
                  body_part("a_m_chitin_gauntlet", 6, "Dark Elf", kind=2),
                  body_part("a_m_chitin_bracer", 6, "Dark Elf", kind=2),
                  body_part("shield_chitin", 6, "Dark Elf", kind=2),
                  body_part("c_m_shirt_c", 3, "Dark Elf", kind=2),
                  body_part("c_f_shirt_c", 3, "Dark Elf", female=True, kind=2),
                  body_part("c_m_shirt_ua", 8, "Dark Elf", kind=2),
                  body_part("c_m_shirt_fa", 7, "Dark Elf", kind=2),
                  body_part("c_m_shirt_wr", 6, "Dark Elf", kind=2),
                  body_part("c_m_cheap_c", 3, "Dark Elf", kind=2),
                  body_part("c_m_robe", 3, "Dark Elf", kind=2),
                  body_part("c_m_skirt", 5, "Dark Elf", kind=2),
                  body_part("c_m_pants_gr", 4, "Dark Elf", kind=2),
                  body_part("c_m_pants_an", 10, "Dark Elf", kind=2),
                  body_part("c_m_pants_kn", 11, "Dark Elf", kind=2),
                  body_part("c_m_pants_ul", 12, "Dark Elf", kind=2),
                  body_part("c_m_shoes_fo", 9, "Dark Elf", kind=2),
                  body_part("c_m_gauntlet_wr", 6, "Dark Elf", kind=2)]
    body_data = [data for data in body_data if data]

    shirt_parts = [(3, "c_m_shirt_c", "c_f_shirt_c"), (13, "c_m_shirt_ua"), (14, "c_m_shirt_ua"),
                   (11, "c_m_shirt_fa"), (12, "c_m_shirt_fa"), (8, "c_m_shirt_wr"), (9, "c_m_shirt_wr")]
    pants_parts = [(4, "c_m_pants_gr"), (17, "c_m_pants_an"), (18, "c_m_pants_an"),
                   (21, "c_m_pants_ul"), (22, "c_m_pants_ul"), (19, "c_m_pants_kn"), (20, "c_m_pants_kn")]
    boots_parts = [(15, "c_m_shoes_fo"), (16, "c_m_shoes_fo")]
    clothing_data = [
        clot("test_shirt", 2, 10, shirt_parts),
        clot("test_shirt_cheap", 2, 4, [(3, "c_m_cheap_c")]),
        clot("test_robe", 4, 20, [(3, "c_m_robe"), (17, ""), (18, "")]),
        clot("test_skirt", 7, 5, [(5, "c_m_skirt")]),
        clot("test_pants", 0, 6, pants_parts),
        clot("test_shoes", 1, 7, boots_parts),
        clot("test_glove_left", 6, 8, [(9, "c_m_gauntlet_wr"), (12, "")]),
        clot("test_ring_a", 8, 100, []), clot("test_ring_b", 8, 50, []), clot("test_ring_c", 8, 200, []),
        clot("test_amulet", 9, 30, []),
        clot("test_broken_shirt", 2, 90, [(3, "c_m_missing")]),
    ]
    armor_data = [
        armo("chitin_cuirass", 1, 45, 10, [(3, "a_m_chitin_chest")]),
        armo("iron_cuirass", 1, 20, 5, [(3, "a_m_chitin_chest")]),
        armo("ebony_cuirass", 1, 200, 25, [(3, "a_m_chitin_chest")], enchant="fire_en"),
        armo("zero_cuirass", 1, 1, 0, [(3, "a_m_chitin_chest")]),
        armo("chitin_greaves", 4, 30, 8, [(4, "a_m_chitin_greaves"), (21, "a_m_chitin_ul"),
                                          (22, "a_m_chitin_ul")]),
        armo("chitin_boots", 5, 25, 6, [(15, "a_m_chitin_fo"), (16, "a_m_chitin_fo"), (19, "a_m_chitin_kn"),
                                        (20, "a_m_chitin_kn"), (17, ""), (18, "")]),
        armo("chitin_helmet", 0, 20, 7, [(0, "de_m_chitin_helmet")]),
        armo("chitin_gauntlet_left", 6, 15, 5, [(9, "a_m_chitin_gauntlet"), (12, "")]),
        armo("chitin_bracer_left", 9, 8, 3, [(9, "a_m_chitin_bracer")]),
        armo("chitin_shield", 8, 18, 9, [(10, "shield_chitin")], health=350),
    ]
    npc_data = [
        npc("bare_elf", "Dark Elf", []),
        npc("shirt_elf", "Dark Elf", [(1, "test_shirt_cheap"), (1, "test_shirt")]),
        npc("robe_elf", "Dark Elf", [(1, "test_robe"), (1, "test_shirt")]),
        npc("armour_elf", "Dark Elf", [(1, "test_shirt"), (1, "iron_cuirass"), (1, "chitin_cuirass"),
                                       (1, "chitin_greaves"), (1, "chitin_boots"), (1, "chitin_helmet"),
                                       (1, "chitin_bracer_left"), (1, "chitin_gauntlet_left"),
                                       (1, "chitin_shield"), (1, "zero_cuirass"), (2, "test_ring_a")]),
        npc("rings_elf", "Dark Elf", [(1, "test_ring_a"), (1, "test_ring_b"), (1, "test_ring_c"),
                                      (1, "test_amulet")]),
        npc("woman_elf", "Dark Elf", [(1, "test_shirt"), (1, "test_pants")], female=True),
        npc("broken_elf", "Dark Elf", [(1, "test_broken_shirt")]),
        npc("skirt_elf", "Dark Elf", [(1, "test_skirt"), (1, "test_pants"), (1, "test_shoes")]),
    ]

    items = {}
    for data in clothing_data:
        parsed = equipment.parse_clothing(data)
        items[parsed["id"].lower()] = parsed
    for data in armor_data:
        parsed = equipment.parse_armor(data)
        items[parsed["id"].lower()] = parsed
    body_records = [bodies.body_record(data) for data in body_data]
    bodies_by_id = {rec["id"].lower(): rec for rec in body_records}
    npc_records = [actor_survey.parse_npc(data) for data in npc_data]

    cases = []
    for rec in npc_records:
        inventory = equipment.parse_npc_inventory(npc_data[npc_records.index(rec)])
        equipped = equipment.auto_equip(inventory, items)
        result = equipment.update_parts(rec, equipped, bodies_by_id, body_records)
        cases.append({
            "npc": rec["id"], "race": rec["race"], "female": rec["female"],
            "inventory": equipment.merge_inventory(inventory),
            "worn": [{"slot": slot, "id": entry["id"], "kind": entry["item"]["kind"],
                      "type": entry["item"]["type_name"], "value": entry["item"]["value"],
                      "armor": entry["item"]["armor"], "enchanted": bool(entry["item"]["enchant"])}
                     for slot, entry in sorted(equipped.items())],
            "parts": [{"type": part["type"], "priority": part["priority"], "group": part["group"],
                       "source": part["source"], "item": part["item"], "body": part["body"],
                       "model": part["model"], "reserved": part["reserved"], "enchanted": part["enchanted"]}
                      for part in result["parts"]],
            "missing": result["missing"], "warnings": result["warnings"],
        })
    return {
        "clothing": [{"hex": data.hex(), **equipment.parse_clothing(data)} for data in clothing_data],
        "armor": [{"hex": data.hex(), **equipment.parse_armor(data)} for data in armor_data],
        "bodies": [{"hex": data.hex(), **rec} for data, rec in zip(body_data, body_records)],
        "npcs": [{"hex": data.hex(), **actor_survey.parse_npc(data)} for data in npc_data],
        "slots": {"clothing": {str(key): value for key, value in equipment.CLOTHING_SLOTS.items()},
                  "armor": {str(key): value for key, value in equipment.ARMOR_SLOTS.items()}},
        "slot_order": equipment.SLOT_ORDER,
        "slot_priority_base": equipment.SLOT_PRIORITY_BASE,
        "part_types": equipment.PART_TYPES,
        "cases": cases,
    }


def leveled_creature_cases() -> dict:
    """CREA flags, LEVC records and the leveled rule of leveled.py over them (runtime step 15).

    Synthetic records, chosen to cover every branch of getLevelledItem of OpenMW 0.48
    (vendor/OpenMW-src/levelledlist.hpp): the chance to spawn nothing, the entries the level of the player
    reaches, only the highest of those levels, the all levels flag (DATA bit 0x01, CreatureLevList::AllLevels
    of vendor/OpenMW-src/loadlevlist.hpp; ex_all_lev+0 and ex_low_lev+0 are the same three entries with and
    without it, and at level 6 the two rules give different candidates), the 0x02 that means AllLevels in an
    item list and nothing in a creature list, an entry of level 0 (OpenMW starts the highest level it found at
    0 and never moves it down, so an entry of level 0 stays a candidate), a nested list, an entry that names a
    NPC_ record (the cattle of the creature lists of Morrowind.esm), an entry that names no record, and a list
    that names itself. Every case is resolved twice with the same seed, and the state of the generator after
    the pick is kept: Data/MwLeveledTest.cpp checks the C++ rule, the C++ seed and the C++ generator stream
    against these numbers.
    """
    def crea(rec_id: str, model: str = "", flags: int | None = 0x0008, name: str = "") -> bytes:
        data = _sub("NAME", rec_id.encode("latin-1") + b"\x00")
        if model:
            data += _sub("MODL", model.encode("latin-1") + b"\x00")
        if name:
            data += _sub("FNAM", name.encode("latin-1") + b"\x00")
        if flags is not None:
            data += _sub("FLAG", struct.pack("<I", flags))
        return data

    def lev(rec_id: str, entries, flags: int = 0x0000, chance_none: int = 0) -> bytes:
        """A LEVC record: the DATA flags, the NNAM chance to spawn nothing, then (CNAM id, INTV level) pairs.

        The default is no flag at all (the DATA value of the 15 creature lists of Morrowind.esm that do not
        carry AllLevels); 0x0001 is CreatureLevList::AllLevels, the DATA value of the other 101.
        """
        data = (_sub("NAME", rec_id.encode("latin-1") + b"\x00") + _sub("DATA", struct.pack("<I", flags))
                + _sub("NNAM", bytes([chance_none])) + _sub("INDX", struct.pack("<i", len(entries))))
        for entry_id, level in entries:
            data += _sub("CNAM", entry_id.encode("latin-1") + b"\x00") + _sub("INTV", struct.pack("<h", level))
        return data

    creature_data = [
        # The flags of loadcrea.hpp: walks 0x40 and the Base bit 0x08 every actor of a Bethesda file sets.
        crea("mudcrab", r"r\CaveMudcrab.NIF", 0x0048, "Mudcrab"),
        # flies 0x20: a cliff racer walks nowhere.
        crea("cliff racer", r"r\CliffRacer.NIF", 0x0028, "Cliff Racer"),
        crea("guar", r"r\Guar.NIF", 0x0048, "Guar"),
        crea("scamp", r"r\Scamp_Fetch.NIF", 0x0048, "Scamp"),
        # swims 0x10 and Base: what a slaughterfish carries, and not Essential (0x80).
        crea("slaughterfish", r"r\Slaughterfish.NIF", 0x0018, "Slaughterfish"),
        # essential 0x80, the bit only two records of Morrowind.esm set.
        crea("yagrum bagarn", r"r\Guar.NIF", 0x00C8, "Yagrum Bagarn"),
        # bipedal 0x01, respawn 0x02, weapon 0x04, and no FLAG subrecord at all.
        crea("armed man", r"r\Armed.NIF", 0x0007, "Armed Man"),
        crea("bare creature", r"r\Bare.NIF", None),
    ]
    npc_data = [_sub("NAME", b"cattle_red_m01\x00") + _sub("FNAM", b"Cow\x00") + _sub("FLAG", struct.pack("<I", 0x18))]
    list_data = [
        # Two entries of the level the player reaches: both are candidates.
        lev("ex_crab_lev+0", [("mudcrab", 1), ("cliff racer", 1)]),
        # A list that always spawns nothing (NNAM 100), and one that spawns nothing by its chance a quarter
        # of the time.
        lev("ex_none_lev+0", [("mudcrab", 1)], chance_none=100),
        lev("ex_quarter_lev+0", [("guar", 1)], chance_none=25),
        # Nothing of the list reaches level 1, but all of it reaches level 6.
        lev("ex_high_lev+2", [("scamp", 5), ("guar", 7)]),
        # The all levels flag of a creature list, DATA bit 0x01 (CreatureLevList::AllLevels of loadlevlist.hpp,
        # the DATA value 101 of the 116 lists of Morrowind.esm carry): every entry the player reaches is a
        # candidate, not only the highest one; an entry above the player is out either way.
        lev("ex_all_lev+0", [("mudcrab", 1), ("guar", 1), ("scamp", 5)], flags=0x0001),
        # The same three entries without the flag: only the highest level the player reaches is a candidate, so
        # at level 1 the two lists agree and at level 6 they do not. That is the pair the flag is tested on.
        lev("ex_low_lev+0", [("mudcrab", 1), ("guar", 1), ("scamp", 5)]),
        # The 0x02 that is AllLevels in an ITEM list (ItemLevList::AllLevels) means nothing in a creature list:
        # the same three entries again, and the rule of a creature list reads it as no flag at all.
        lev("ex_item_flag_lev+0", [("mudcrab", 1), ("guar", 1), ("scamp", 5)], flags=0x0002),
        # An entry of level 0: OpenMW never moves its highest level below 0, so the entry of level 0 is the
        # candidate at every level below the other entry.
        lev("ex_zero_lev+0", [("slaughterfish", 0), ("scamp", 5)]),
        # A nested list: one entry names another list, which is resolved with the same generator. At level 1
        # the other entry stands above the player, so the nested list is the only candidate; the all levels
        # flag keeps it a candidate at level 6 as well, where guar is reached too.
        lev("ex_nested_lev+0", [("ex_crab_lev+0", 1), ("guar", 5)], flags=0x0001),
        # A nested list that itself spawns nothing: the none of the inner list is the answer of the outer one.
        lev("ex_nested_none_lev+0", [("ex_none_lev+0", 1)]),
        # A list entry that names a NPC_ record: the cattle of the vampire lairs of Morrowind.esm.
        lev("in_vamp_cattle_aun", [("cattle_red_m01", 1)]),
        # A list entry that names no record of the file.
        lev("ex_broken_lev+0", [("no_such_creature", 1)]),
        # A list that names itself: the rule of OpenMW would recurse for ever, this one stops.
        lev("ex_cycle_lev+0", [("ex_cycle_lev+0", 1)]),
        # An empty list: no candidate at all.
        lev("ex_empty_lev+0", []),
    ]

    creature_records = {creature_survey.parse_creature_record(data)["id"].lower():
                        creature_survey.parse_creature_record(data) for data in creature_data}
    list_records = {leveled.parse_leveled_creature(data)["id"].lower(): leveled.parse_leveled_creature(data)
                    for data in list_data}
    npc_records = {actor_survey.parse_npc(data)["id"].lower(): actor_survey.parse_npc(data) for data in npc_data}
    store = leveled.Store(creatures=creature_records, lists=list_records, npcs=npc_records)

    cells = ["-2,-9", "-1,-8", "Test Room"]
    bases = [rec["id"] for rec in list_records.values()] + ["mudcrab", "cattle_red_m01", "no_such_record"]
    cases = []

    def add_case(cell: str, ref: str, base: str, level: int) -> None:
        """One reference through the rule, twice: the second run is the "same seed again" of the case."""
        pick = leveled.resolve_cell_reference(cell, ref, base, store, level)
        again = leveled.resolve_cell_reference(cell, ref, base, store, level)
        cases.append({"cell": cell, "ref": ref, "base_id": base, "level": level,
                      "kind": pick["kind"], "id": pick["id"], "why": pick["why"],
                      "depth": pick["depth"], "state": str(pick["state"]),
                      "again_kind": again["kind"], "again_id": again["id"],
                      "again_state": str(again["state"])})

    for base in bases:
        for index, cell in enumerate(cells):
            for level in (1, 6):
                add_case(cell, str(1000 + index * 7), base, level)

    # The all levels pair over twelve references of one cell, at the level where the two rules differ: the
    # flagged list spreads over every entry the player reaches, while the unflagged list and the list carrying
    # the 0x02 of an item list know only the entry of level 5. Data/MwLeveledTest.cpp runs the same loop over
    # the same seeds, so the spread itself is what the two languages are checked against.
    for base in ("ex_all_lev+0", "ex_low_lev+0", "ex_item_flag_lev+0"):
        for index in range(12):
            add_case("-2,-9", str(2000 + index), base, 6)

    rng_cases = []
    for cell, ref in [("-2,-9", "1000"), ("-1,-8", "1007"), ("Test Room", "1014")]:
        seed = leveled.reference_seed(cell, ref)
        gen = leveled.Rng(seed)
        rng_cases.append({"cell": cell, "ref": ref, "seed": str(seed),
                          "next": [str(gen.next_u64()) for _ in range(4)],
                          "roll0to99": [gen.roll0to99() for _ in range(4)],
                          "roll_dice": [{"count": n, "value": gen.roll_dice(n)} for n in (1, 2, 3, 6, 100)]})

    return {
        "creatures": [{"hex": data.hex(), **rec, "flags_named": creature_survey.creature_flags(rec["flags"])}
                      for data, rec in zip(creature_data, creature_records.values())],
        "npcs": [{"hex": data.hex(), **rec} for data, rec in zip(npc_data, npc_records.values())],
        "lists": [{"hex": data.hex(), **rec, "flags_named": leveled.leveled_flags(rec["flags"])}
                  for data, rec in zip(list_data, list_records.values())],
        "rng": rng_cases,
        "cases": cases,
    }


def leveled_item_cases() -> dict:
    """LEVI records and the leveled item rule of leveled.py over them (runtime step 19).

    Synthetic records, chosen to cover every branch of getLevelledItem of OpenMW 0.48
    (vendor/OpenMW-src/levelledlist.hpp) read with creature=false: the chance to name nothing (NNAM), the
    entries the level of the player reaches, only the highest of those levels, the all levels flag of an ITEM
    list (DATA bit 0x02, ItemLevList::AllLevels of vendor/OpenMW-src/loadlevlist.hpp; ex_item_all and
    ex_item_low are the same three entries with and without it, and at level 6 the two rules give different
    candidates), the 0x01 that is AllLevels in a creature list and Each in an item list ("For levelled
    creatures, the flags are swapped" - ex_item_each keeps the 0x01 and knows one candidate at level 6 where
    ex_item_all knows three), an entry of level 0, a nested list, an entry that names no record, a list that
    names itself, an empty list, and the way one line of an inventory is rolled over its count
    (addInitialItemImp of vendor/OpenMW-src/containerstore.cpp): one roll for the whole count, abs(count)
    rolls of one unit each when the list carries Each and the count names more than one unit, a count below 0
    kept with its sign, and a count of 0 dropping the line. Every pick carries the state of the generator it
    left behind, and every inventory carries the state after its last roll: that is what
    Data/MwLeveledItemsTest.cpp checks the C++ rule, the C++ seed and the C++ generator stream against.
    """
    def lev(rec_id: str, entries, flags: int = 0x0000, chance_none: int = 0) -> bytes:
        """A LEVI record: the DATA flags, the NNAM chance, then (INAM id, INTV level) pairs.

        The entry subrecord of an item list is INAM (ItemLevList::sRecName of loadlevlist.hpp), where a
        creature list writes CNAM. The default DATA is 0; Morrowind.esm uses 1 (136 lists, Each), 3 (67,
        Each and AllLevels), 0 (13) and 2 (11, AllLevels alone).
        """
        data = (_sub("NAME", rec_id.encode("latin-1") + b"\x00") + _sub("DATA", struct.pack("<I", flags))
                + _sub("NNAM", bytes([chance_none])) + _sub("INDX", struct.pack("<i", len(entries))))
        for entry_id, level in entries:
            data += _sub("INAM", entry_id.encode("latin-1") + b"\x00") + _sub("INTV", struct.pack("<h", level))
        return data

    # The items the lists name. The rule of a list only asks whether an id names an item at all, so the
    # records are kept by their id and their type; the C++ side gets the same set of ids.
    item_records = [
        ("iron helmet", "ARMO"), ("fur boots", "CLOT"), ("chitin greaves", "ARMO"),
        ("common_shirt", "CLOT"), ("common_ring_04", "CLOT"), ("iron longsword", "WEAP"),
        ("Gold_001", "MISC"), ("welding soap", "MISC"), ("a book", "BOOK"),
    ]
    list_data = [
        # Two entries of a level the player reaches: both are candidates either way.
        lev("ex_i_two", [("iron helmet", 1), ("fur boots", 1)]),
        # A list that always names nothing (NNAM 100), and one that names nothing a quarter of the time.
        lev("ex_i_none", [("iron helmet", 1)], chance_none=100),
        lev("ex_i_quarter", [("fur boots", 1)], chance_none=25),
        # Nothing of the list reaches level 1, all of it reaches level 6.
        lev("ex_i_high", [("chitin greaves", 5), ("common_ring_04", 7)]),
        # The all levels flag of an ITEM list, DATA bit 0x02 (ItemLevList::AllLevels): every entry the player
        # reaches is a candidate, not only the highest one.
        lev("ex_i_all", [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)], flags=0x0002),
        # The same three entries without the flag: only the highest level the player reaches is a candidate,
        # so at level 1 the two agree and at level 6 they do not. That is the pair the flag is tested on.
        lev("ex_i_low", [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)]),
        # The 0x01 that is AllLevels in a creature list is Each in an item list, and no all levels flag at all:
        # the same three entries again, and at level 6 the rule knows one candidate as the unflagged list does.
        lev("ex_i_each", [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)], flags=0x0001),
        # Each and AllLevels together (the DATA value of 67 of the 227 lists of Morrowind.esm).
        lev("ex_i_each_all", [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)], flags=0x0003),
        # An entry of level 0: OpenMW never moves its highest level below 0, so the entry of level 0 is the
        # candidate at every level below the other entry.
        lev("ex_i_zero", [("welding soap", 0), ("chitin greaves", 5)]),
        # A nested list: one entry names another list, which is resolved with the same generator. At level 1
        # the other entry stands above the player, so the nested list is the only candidate.
        lev("ex_i_nested", [("ex_i_two", 1), ("chitin greaves", 5)], flags=0x0002),
        # A nested list that itself names nothing: the none of the inner list is the answer of the outer one.
        lev("ex_i_nested_none", [("ex_i_none", 1)]),
        # A list entry that names no record of the file.
        lev("ex_i_broken", [("no_such_item", 1)]),
        # A list that names itself: the rule of OpenMW would recurse for ever, this one stops.
        lev("ex_i_cycle", [("ex_i_cycle", 1)]),
        # An empty list: no candidate at all.
        lev("ex_i_empty", []),
        # A gold list with Each: the count of the line is a roll of its own per unit (Morrowind.esm uses that
        # shape for the purses of its NPCs, over counts of 20, 30, 50 and 100).
        lev("ex_i_gold", [("Gold_001", 1)], flags=0x0001),
        # The same list without Each: one roll for the whole count.
        lev("ex_i_gold_once", [("Gold_001", 1)]),
        # A list without Each whose entry names the list with it: the count of the line is not spread by the
        # Each of the inner list, because addInitialItemImp re-adds the item it rolled with topLevel false.
        lev("ex_i_nested_each", [("ex_i_gold", 1)]),
    ]
    list_records = {leveled.parse_leveled_item(data)["id"].lower(): leveled.parse_leveled_item(data)
                    for data in list_data}
    items = {rec_id.lower(): {"id": rec_id, "record": rec_type} for rec_id, rec_type in item_records}
    store = leveled.ItemStore(items=items, lists=list_records)

    # One pick per list and per level, with the generator of one of the NPCs of the inventories below: the
    # seed is the seed of a NPC record, so the C++ test checks RecordSeed on the way.
    npcs = [f"ex_levi_npc_{index:02d}" for index in range(11)]
    picks = []
    for list_rec in list_records.values():
        for level in (1, 6):
            for index, npc in enumerate(npcs):
                rng = leveled.Rng(leveled.record_seed(npc))
                pick = leveled.pick_item_from_list(list_rec, store, level, rng)
                picks.append({"list": list_rec["id"], "npc": npc, "level": level,
                              "seed": str(leveled.record_seed(npc)), "kind": pick["kind"], "id": pick["id"],
                              "why": pick["why"], "depth": pick["depth"], "state": str(rng.state)})

    # The inventories: a line that names no list is the line itself with its count, a line of count 0 is no
    # line at all, a line of a list is one roll for its whole count or - with Each and more than one unit -
    # abs(count) rolls of one unit of the same sign, and the items of one id are stacked the way a
    # ContainerStore stacks them.
    inventories = [
        # A plain bag: no list at all.
        ("ex_levi_npc_00", [("common_shirt", 1), ("iron longsword", 1), ("common_shirt", 2)]),
        # One line of a list without Each: one roll, the whole count goes to the item it names.
        ("ex_levi_npc_01", [("ex_i_two", 3), ("common_ring_04", 1)]),
        # One line of a list with Each: every unit is a roll of its own and may name another item.
        ("ex_levi_npc_02", [("ex_i_gold", 6), ("welding soap", 1)]),
        # A list that names nothing at all, and one whose entries stand above the player.
        ("ex_levi_npc_03", [("ex_i_none", 2), ("ex_i_high", 1)]),
        # A nested list, a broken entry and a line that names no record of the file.
        ("ex_levi_npc_04", [("ex_i_nested", 1), ("ex_i_broken", 1), ("no_such_item", 4)]),
        # The shape of a Morrowind purse: gold with Each over a big count, and the armor of a soldier.
        ("ex_levi_npc_05", [("ex_i_gold", 20), ("ex_i_each_all", 1), ("ex_i_low", 2)]),
        # A count of zero names nothing at all, of a list and of a plain item alike ("Don't restock with
        # nothing" - addInitialItem of containerstore.cpp).
        ("ex_levi_npc_06", [("ex_i_two", 0), ("ex_i_gold", 0), ("common_shirt", 0), ("fur boots", 1)]),
        # The same bag twice over: the seed is the record, so the two NPCs name the same items.
        ("ex_levi_npc_07", [("ex_i_each", 4), ("a book", 1)]),
        # A count below 0 is a real count and keeps its sign: the line of a list without Each is one roll that
        # takes the whole count out of the bag, and the line of a list with Each is abs(count) rolls of -1.
        # Morrowind.esm writes 1429 such lines (the guard who carries none of a weapon, the merchant with no
        # gold).
        ("ex_levi_npc_08", [("ex_i_gold_once", -4), ("common_ring_04", 6), ("common_ring_04", -2)]),
        # The same over a list with Each and a negative count, and a line of one unit, which is one roll and
        # one unit either way.
        ("ex_levi_npc_09", [("ex_i_gold", -3), ("ex_i_two", -1), ("iron longsword", 2)]),
        # A line of a list without Each whose entry names a list with Each: the count of the line is one roll,
        # not one per unit, because the inner list is resolved inside that roll (topLevel false).
        ("ex_levi_npc_10", [("ex_i_nested_each", 5)]),
    ]
    inventory_cases = []
    for npc, lines in inventories:
        rng = leveled.Rng(leveled.record_seed(npc))
        resolved, rows = leveled.expand_inventory([{"id": rec_id, "count": count} for rec_id, count in lines],
                                                  store, 1, rng)
        inventory_cases.append({
            "npc": npc, "seed": str(leveled.record_seed(npc)),
            "inventory": [{"id": rec_id, "count": count} for rec_id, count in lines],
            "resolved": resolved,
            "picks": [{"id": row["id"], "count": row["count"], "kind": row["kind"], "why": row["why"],
                       "depth": row["depth"], "list": row["list"]} for row in rows],
            "state": str(rng.state),
        })

    rng_cases = []
    for npc in npcs[:3]:
        seed = leveled.record_seed(npc)
        gen = leveled.Rng(seed)
        rng_cases.append({"npc": npc, "seed": str(seed), "next": [str(gen.next_u64()) for _ in range(4)],
                          "roll0to99": [gen.roll0to99() for _ in range(4)],
                          "roll_dice": [{"count": n, "value": gen.roll_dice(n)} for n in (1, 2, 3, 6, 100)]})

    return {
        "items": [{"id": rec_id, "record": rec_type} for rec_id, rec_type in item_records],
        "lists": [{"hex": data.hex(), **rec, "flags_named": leveled.item_flags(rec["flags"])}
                  for data, rec in zip(list_data, list_records.values())],
        "rng": rng_cases,
        "picks": picks,
        "inventories": inventory_cases,
    }


def _rot(axis: str, degrees: float) -> list:
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    if axis == "x":
        return [1, 0, 0, 0, c, -s, 0, s, c]
    if axis == "y":
        return [c, 0, s, 0, 1, 0, -s, 0, c]
    return [c, -s, 0, s, c, 0, 0, 0, 1]


def skinning_cases() -> dict:
    """The rules of skinning (tools/tes3tool/skinning.py) on synthetic transforms, nodes and bones. Unrounded."""
    t = lambda rot, tr, sc: {"rotation": rot, "translation": list(tr), "scale": sc}  # noqa: E731
    transforms = [skinning.IDENTITY, t(_rot("z", 90), (10, 0, 0), 2.0), t(_rot("x", 30), (1, -2, 3), 0.5),
                  t(_rot("y", -45), (0, 0, 76.06), 1.0), t(_rot("z", 123.4), (-11.7, 1.1, 112.1), 1.3)]
    points = [(0.0, 0.0, 0.0), (1.0, 2.0, 3.0), (-5.5, 0.25, 100.0)]
    nodes = [{"parent": -1, "transform": transforms[3]}, {"parent": 0, "transform": transforms[1]},
             {"parent": 1, "transform": transforms[2]}, {"parent": 0, "transform": transforms[4]},
             {"parent": 3, "transform": skinning.IDENTITY}]
    bones = [{"node": 2, "inv_bind": transforms[4], "weights": [[0, 1.0], [1, 0.25], [3, 0.6]]},
             {"node": 4, "inv_bind": transforms[2], "weights": [[1, 0.75], [3, 0.4]]},
             {"node": 0, "inv_bind": transforms[1], "weights": [[2, 0.5]]}]
    shape_points = [(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (3.0, -4.0, 5.0), (7.0, 7.0, 7.0)]
    bone_inputs = [{"world": skinning.node_world(nodes, b["node"]), "inv_bind": b["inv_bind"], "weights": b["weights"]}
                   for b in bones]
    return {
        "transforms": transforms,
        "applies": [{"transform": i, "point": list(p), "result": list(skinning.apply(transforms[i], p))}
                    for i in range(len(transforms)) for p in points],
        "composes": [{"outer": o, "inner": i, "result": skinning.compose(transforms[o], transforms[i])}
                     for o in range(len(transforms)) for i in range(len(transforms))],
        "nodes": nodes,
        "worlds": [skinning.node_world(nodes, i) for i in range(len(nodes))],
        "bones": bones,
        "shape_points": [list(p) for p in shape_points],
        "skinned": [list(p) for p in skinning.skin_points(shape_points, bone_inputs)],
        "weight_totals": skinning.weight_totals(len(shape_points), bone_inputs),
    }


# --------------------------------------------------------------------------- a NIF of a synthetic actor


NIF_HEADER = b"NetImmerse File Format, Version 4.0.0.2\n"
NIF_VERSION = 0x04000002
IDENTITY9 = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


def _nstr(value: str) -> bytes:
    """A NIF string: a uint32 length and the bytes, no terminating NUL."""
    raw = value.encode("latin-1")
    return struct.pack("<I", len(raw)) + raw


def _nfloats(values) -> bytes:
    return struct.pack(f"<{len(values)}f", *[float(v) for v in values])


def _nlinks(items) -> bytes:
    return struct.pack("<I", len(items)) + b"".join(struct.pack("<i", int(i)) for i in items)


def _nbool(value: bool) -> bytes:
    """A NIF bool: a whole uint32, as es3 reads it."""
    return struct.pack("<I", 1 if value else 0)


def nif_av_object(name: str, translation, rotation, scale: float, bound, flags: int = 0) -> bytes:
    """The NiObjectNET and NiAVObject fields, and the bounding volume the block stores (None: none)."""
    body = _nstr(name) + struct.pack("<ii", -1, -1) + struct.pack("<H", flags)
    body += _nfloats(translation) + _nfloats(rotation) + _nfloats([scale]) + _nfloats((0.0, 0.0, 0.0))
    body += _nlinks([])
    if bound is None:
        body += _nbool(False)
    else:
        kind, payload = bound
        body += _nbool(True) + struct.pack("<i", kind) + payload
    return body


def nif_box(center, extents, axes=IDENTITY9) -> tuple:
    """A NiBoxBV: kind 1, then its centre, its axes and its half sizes."""
    return 1, _nfloats(center) + _nfloats(axes) + _nfloats(extents)


def nif_sphere(center, radius: float) -> tuple:
    """A NiSphereBV: kind 0, then its centre and its radius."""
    return 0, _nfloats(center) + _nfloats([radius])


def nif_node(name: str, children=(), translation=(0.0, 0.0, 0.0), rotation=IDENTITY9, scale: float = 1.0,
             bound=None, flags: int = 0) -> bytes:
    return (nif_str_block("NiNode") + nif_av_object(name, translation, rotation, scale, bound, flags)
            + _nlinks(children) + _nlinks([]))


def nif_str_block(type_name: str) -> bytes:
    """The class name of a block, which is where every block starts."""
    return _nstr(type_name)


def nif_shape(name: str, data: int, translation=(0.0, 0.0, 0.0), rotation=IDENTITY9, scale: float = 1.0) -> bytes:
    """A NiTriShape: the node fields, then the link to its data and no skin."""
    return (nif_str_block("NiTriShape") + nif_av_object(name, translation, rotation, scale, None)
            + struct.pack("<ii", data, -1))


def nif_shape_data(vertices, triangles) -> bytes:
    """A NiTriShapeData: the vertices, no normals, colours or uv set, and the triangle indices."""
    body = struct.pack("<H", len(vertices)) + _nbool(bool(vertices)) + _nfloats([c for p in vertices for c in p])
    body += _nbool(False)
    body += _nfloats((0.0, 0.0, 0.0)) + _nfloats([0.0])
    body += _nbool(False)
    body += struct.pack("<H", 0) + _nbool(False)
    body += struct.pack("<H", len(triangles)) + struct.pack("<I", 3 * len(triangles))
    body += b"".join(struct.pack("<3H", *tri) for tri in triangles)
    body += struct.pack("<H", 0)
    return nif_str_block("NiTriShapeData") + body


def nif_file(blocks, roots=(0,)) -> bytes:
    """A whole NetImmerse 4.0.0.2 file: the header, the block count, the blocks and the root link table."""
    return NIF_HEADER + struct.pack("<II", NIF_VERSION, len(blocks)) + b"".join(blocks) + _nlinks(roots)


def actor_box_cases() -> dict:
    """The collision box of a synthetic actor mesh: a NIF, and the box and shape of OpenMW's actor.cpp.

    The expected values are what tools/tes3tool/actor_box.py reads from the same bytes; the C++ rule
    (Data/MwActorBox.cpp) is checked against them. Morrowind units and axes, and Unreal cm and axes.

    The box is what bulletnifloader.cpp:262-286 stores: the centre and the extents of the NiBoxBV as the file
    has them, no node transform applied, and the walk stops at a node that carries the BBox collision flag.
    """
    cases = []
    flag = actor_box.BBOX_COLLISION_FLAG

    def add(name, blocks, roots=(0,), is_npc=False, configured=actor_box.DEFAULT_COLLISION_SHAPE_TYPE):
        blob = nif_file(blocks, roots)
        box = actor_box.actor_box(actor_box.cs.scan_nif(blob), is_npc, configured)
        cases.append({
            "name": name,
            "hex": blob.hex(),
            "is_npc": is_npc,
            "configured": configured,
            "source": box["source"],
            "node": box["node"],
            "center": _round(box["center"]),
            "half": _round(box["half"]),
            "min_z": round(box["min_z"], 6),
            "shape": box["shape"],
            "rotationally_invariant": box["rotationally_invariant"],
            "ue_center": _round(box["ue"]["center"]),
            "ue_half": _round(box["ue"]["half"]),
            "box_nodes": box["box_nodes"],
            "sphere_nodes": box["sphere_nodes"],
            "root_collision_nodes": box["root_collision_nodes"],
            "mesh_vertices": box["mesh_bounds"]["vertices"],
            "walk_stopped": box["walk_stopped"],
            "flags": box["flags"],
        })

    # A NPC skeleton: meshes/base_anim.nif stores a box of half the height of a race height 1.0 at (0, 0, 66.5),
    # so the box stands on the actor's feet and reaches 133 units up.
    add("npc_skeleton_box", [
        nif_node("base_anim.NIF", children=(1, 2)),
        nif_node("Bounding Box", translation=(0.0, 0.0, 66.5), flags=flag,
                 bound=nif_box((0.0, 0.0, 66.5), (29.28, 28.48, 66.5))),
        nif_shape("tri head", 3),
        nif_shape_data([(0, 0, 0), (30, 0, 0), (0, 28, 180)], [(0, 1, 2)]),
    ], is_npc=True)
    # The same box on a node without the flag (0x0002, what every Morrowind creature mesh carries): the walk
    # runs to the end of the file, and the box it left in mCollisionBox is still the one actor.cpp reads.
    add("creature_box_without_the_flag", [
        nif_node("AshGhoul.NIF", children=(1,)),
        nif_node("Bounding Box", translation=(4.41, -14.14, 71.93), flags=0x0002,
                 bound=nif_box((0.0, 0.0, 71.93), (27.11, 30.45, 71.93))),
    ])
    # The box node under a root that is moved, turned and scaled: bulletnifloader.cpp applies none of that, so
    # the box stays exactly where the NiBoxBV puts it.
    add("box_under_a_moved_root", [
        nif_node("Root", children=(1,), translation=(100.0, -200.0, 50.0), rotation=_rot("z", 90), scale=2.0),
        nif_node("Bounding Box", translation=(0.0, 0.0, 30.0), flags=flag,
                 bound=nif_box((0.0, 0.0, 30.0), (20.0, 20.0, 30.0))),
    ])
    # The box node has a scale of its own: it changes nothing either.
    add("box_node_scaled", [
        nif_node("Root", children=(1,)),
        nif_node("Bounding Box", translation=(0.0, 0.0, 20.0), scale=2.0, flags=flag,
                 bound=nif_box((0.0, 0.0, 20.0), (10.0, 10.5, 20.0))),
    ])
    # Two boxes, the second one flagged: the walk stops there and keeps the box of the flagged node.
    add("two_boxes_the_second_flagged", [
        nif_node("Root", children=(1, 2)),
        nif_node("Bounding Box", bound=nif_box((0.0, 0.0, 20.0), (10.0, 10.0, 20.0))),
        nif_node("Bounding Box", flags=flag, bound=nif_box((0.0, 0.0, 60.0), (30.0, 30.0, 60.0))),
    ])
    # Two boxes, none flagged: the walk never stops, and the box that stands is the last one it saw.
    add("two_boxes_none_flagged", [
        nif_node("Root", children=(1, 2)),
        nif_node("Bounding Box", bound=nif_box((0.0, 0.0, 20.0), (10.0, 10.0, 20.0))),
        nif_node("Bounding Box", bound=nif_box((0.0, 0.0, 60.0), (30.0, 30.0, 60.0))),
    ])
    # A flagged node whose bound is a sphere: the walk stops, with the box of the node before it (OpenMW only
    # logs "Unsupported NiBoundingVolume type" for the sphere).
    add("flagged_node_with_a_sphere_bound", [
        nif_node("Root", children=(1, 2)),
        nif_node("Bounding Box", bound=nif_box((0.0, 0.0, 45.0), (18.0, 18.0, 45.0))),
        nif_node("Guard", flags=flag, bound=nif_sphere((0.0, 0.0, 45.0), 50.0)),
    ])
    # The name of the node means nothing to the loader: a box on any node is taken.
    add("box_on_another_node", [
        nif_node("Root", children=(1,)),
        nif_node("Loot Box", flags=flag, bound=nif_box((0.0, 0.0, 25.0), (12.0, 12.0, 25.0))),
    ])
    # Half extents x and y 2.5 apart: outside the tolerance of actor.cpp, so a rotating box.
    add("box_outside_the_tolerance", [
        nif_node("Root", children=(1,)),
        nif_node("Bounding Box", flags=flag, bound=nif_box((0.0, 0.0, 60.0), (30.0, 32.5, 60.0))),
    ])
    # The same with the setting on cylinder: the shape of the setting, and the collider does not turn.
    add("box_with_the_cylinder_setting", [
        nif_node("Root", children=(1,)),
        nif_node("Bounding Box", flags=flag, bound=nif_box((0.0, 0.0, 50.0), (30.0, 30.5, 50.0))),
    ], configured=actor_box.SHAPE_CYLINDER)
    # A box whose centre is off x and y: a rotating box, and its bottom sits in the ground.
    add("box_off_centre_and_in_the_ground", [
        nif_node("Root", children=(1,)),
        nif_node("Bounding Box", flags=flag, bound=nif_box((6.0, -3.0, 2.968), (43.0, 43.0, 43.002))),
    ])
    # No NiBoxBV: a creature takes the bounds of its mesh, and the box stands on the actor (actor.cpp:47).
    add("no_box_takes_the_mesh_bounds", [
        nif_node("Root", children=(1,)),
        nif_shape("Body", 2, translation=(0.0, -10.0, 0.0)),
        nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ])
    # The same mesh for a NPC: actor.cpp:34 gives the fallback to a creature only.
    add("npc_without_a_box_gets_nothing", [
        nif_node("Root", children=(1,)),
        nif_shape("Body", 2, translation=(0.0, -10.0, 0.0)),
        nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ], is_npc=True)
    # A NiSphereBV is not a box, and unflagged: the mesh bounds again, and the sphere is only counted.
    add("sphere_bound_is_not_a_box", [
        nif_node("Root", children=(1,), bound=nif_sphere((0.0, 0.0, 40.0), 50.0)),
        nif_shape("Body", 2),
        nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ])
    # A RootCollisionNode is counted (the shape OpenMW's fallback reads bounds from); the box still wins.
    add("root_collision_node_is_counted", [
        nif_node("Root", children=(1, 2)),
        nif_node("Bounding Box", flags=flag, bound=nif_box((0.0, 0.0, 10.0), (5.0, 5.0, 10.0))),
        nif_str_block("RootCollisionNode")
        + nif_av_object("Collision", (0.0, 0.0, 0.0), IDENTITY9, 1.0, None) + _nlinks([]) + _nlinks([]),
    ])
    return {
        "tolerance": actor_box.SHAPE_XY_TOLERANCE,
        "default_shape": actor_box.DEFAULT_COLLISION_SHAPE_TYPE,
        "bbox_collision_flag": actor_box.BBOX_COLLISION_FLAG,
        "min_z_tolerance": actor_box.MIN_Z_TOLERANCE,
        "cases": cases,
    }


def walk_cases() -> dict:
    GMST = {
        "fMinWalkSpeed": 100.0,
        "fMaxWalkSpeed": 200.0,
        "fEncumberedMoveEffect": 0.3,
        "fSneakSpeedMultiplier": 0.75,
        "fAthleticsRunBonus": 1.0,
        "fBaseRunMultiplier": 1.75,
        "fSwimRunBase": 0.5,
        "fSwimRunAthleticsMult": 0.1,
        "fJumpEncumbranceBase": 0.5,
        "fJumpEncumbranceMultiplier": 1.0,
        "fJumpAcrobaticsBase": 128.0,
        "fJumpAcroMultiplier": 4.0,
        "fJumpRunMultiplier": 1.0,
        "fJumpMoveBase": 0.5,
        "fJumpMoveMult": 0.5,
        "fFatigueBase": 1.25,
        "fFatigueMult": 0.5,
    }
    dp = walk_rules.default_player(GMST)
    inputs = {"speed": 50, "athletics": 30, "acrobatics": 30, "encumbrance": 0.0, "fatigue_cur": 100.0, "fatigue_max": 100.0, "sneaking": False, "swift_swim": 0.0}
    return {"inputs": inputs, "gmst": GMST, "results": dp}


# Two sections in glTF axes (Blender export: Y up, one unit = 100 Morrowind units).
SECTIONS = [
    {"material": "mw_aaaaaaaaaaaa",
     "positions": [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, -1.0)],
     "normals": [(0.0, 1.0, 0.0)] * 4, "uvs": [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (0.5, 0.5)],
     "colors": [(1.0, 0.0, 0.0, 1.0), (0.0, 1.0, 0.0, 1.0), (0.0, 0.0, 1.0, 1.0), (0.5, 0.5, 0.5, 0.25)],
     "indices": [0, 1, 2, 0, 2, 3]},
    {"material": "mw_bbbbbbbbbbbb",
     "positions": [(2.0, 0.5, -0.25), (3.0, 0.5, -0.25), (2.0, 1.5, -0.25)],
     "normals": [(0.0, 0.0, 1.0)] * 3, "uvs": [(0.0, 0.0), (2.0, 0.0), (0.0, 2.0)],
     "colors": [(1.0, 1.0, 1.0, 1.0)] * 3, "indices": [0, 1, 2]},
]

# A flat floor for the terrain of the fixture cell (glTF y is up): a square of 200 x 200 around the origin, facing up
# (counter-clockwise seen from above), so a ray down hits it.
_FLOOR_CORNERS = [(-100.0, 0.0, -100.0), (100.0, 0.0, -100.0), (100.0, 0.0, 100.0), (-100.0, 0.0, 100.0)]
FLOOR = [
    {"material": "mw_aaaaaaaaaaaa", "positions": _FLOOR_CORNERS,
     "normals": [(0.0, 1.0, 0.0)] * 4, "uvs": [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)],
     "colors": [(1.0, 1.0, 1.0, 1.0)] * 4,
     "indices": [0, 2, 1, 0, 3, 2]},
]


def _write_glb_ushort(path: Path, sections) -> Path:
    """Like Blender's export: normalized unsigned short colours, unsigned short indices."""
    binary, views, accessors, prims, materials = bytearray(), [], [], [], []

    def add(data, target, component, kind, count, normalized=False):
        while len(binary) % 4:
            binary.append(0)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), "target": target})
        binary.extend(data)
        accessor = {"bufferView": len(views) - 1, "componentType": component, "count": count, "type": kind}
        if normalized:
            accessor["normalized"] = True
        accessors.append(accessor)
        return len(accessors) - 1

    for s in sections:
        n = len(s["positions"])
        flat = lambda rows: [c for row in rows for c in row]  # noqa: E731
        colors = [round(c * 65535) for c in flat(s["colors"])]
        prims.append({"attributes": {
            "COLOR_0": add(struct.pack(f"<{len(colors)}H", *colors), 34962, 5123, "VEC4", n, True),
            "POSITION": add(struct.pack(f"<{3 * n}f", *flat(s["positions"])), 34962, 5126, "VEC3", n),
            "NORMAL": add(struct.pack(f"<{3 * n}f", *flat(s["normals"])), 34962, 5126, "VEC3", n),
            "TEXCOORD_0": add(struct.pack(f"<{2 * n}f", *flat(s["uvs"])), 34962, 5126, "VEC2", n)},
            "indices": add(struct.pack(f"<{len(s['indices'])}H", *s["indices"]), 34963, 5123, "SCALAR", len(s["indices"])),
            "material": len(materials)})
        materials.append({"name": s["material"], "pbrMetallicRoughness": {}})
    while len(binary) % 4:
        binary.append(0)
    doc = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
           "meshes": [{"primitives": prims}], "materials": materials, "accessors": accessors, "bufferViews": views,
           "buffers": [{"byteLength": len(binary)}]}
    text = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    total = 12 + 8 + len(text) + 8 + len(binary)
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, total) + struct.pack("<I4s", len(text), b"JSON") + text
                     + struct.pack("<I4s", len(binary), b"BIN\x00") + bytes(binary))
    return path


def _expected_sections(sections, ushort: bool) -> dict:
    out = []
    for s in sections:
        colors = [[round(c * 65535) / 65535.0 for c in row] if ushort else list(row) for row in s["colors"]]
        out.append({"slot": s["material"],
                    "positions": [_round(coords.glb_to_ue(p)) for p in s["positions"]],
                    # directions: the same axis swap without the scale
                    "normals": [[n[0], n[2], n[1]] for n in s["normals"]],
                    "uvs": [list(uv) for uv in s["uvs"]], "colors": [_round(c) for c in colors],
                    "indices": list(s["indices"])})
    return {"sections": out}


def _glb_primitives(sections):
    return [{"material": s["material"], "positions": s["positions"], "normals": s["normals"], "uvs": s["uvs"],
             "colors": s["colors"], "indices": s["indices"]} for s in sections]


IMAGE_RGBA = [(x * 80 % 256, y * 60 % 256, (x + y) * 30 % 256, 255 if (x + y) % 2 else 0) for y in range(5) for x in range(3)]


def _mips(width: int, height: int, bgra: list[int]) -> list[dict]:
    """Box filter 2x2 with edge clamping and integer division: the C++ MwImage does the same."""
    mips = [{"width": width, "height": height, "bgra": bgra}]
    while width > 1 or height > 1:
        w, h = max(1, width // 2), max(1, height // 2)
        out = []
        for y in range(h):
            for x in range(w):
                for c in range(4):
                    total = 0
                    for dy in (0, 1):
                        for dx in (0, 1):
                            sx, sy = min(x * 2 + dx, width - 1), min(y * 2 + dy, height - 1)
                            total += bgra[(sy * width + sx) * 4 + c]
                    out.append(total // 4)
        mips.append({"width": w, "height": h, "bgra": out})
        width, height, bgra = w, h, out
    return mips


def _png(path: Path, width: int, height: int, rgba) -> Path:
    image = Image.new("RGBA", (width, height))
    image.putdata(list(rgba))
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path, format="PNG")
    return path


def _light_flags(flags: dict) -> int:
    return sum(LIGHT_FLAGS[name] for name, on in flags.items() if on)


def _plan(doc: dict, skip: frozenset, no_collision: frozenset) -> dict:
    """What a cell puts into the world, by the Python rules: the reference for MwPlanCell. Mesh groups are split by
    the collision rule: "meshes" collide, "meshes_no_collision" do not, and "meshes_no_shadow" is the model of a
    light, which is drawn without shadows so that it does not shadow its own light. The actors of the cell are
    neither: an NPC_ reference is a person of its own (runtime step 14) and a CREA or LEVC reference a creature
    (runtime step 15), so
    only the actors no record of the content stands behind are skipped. The scale of the race comes with the record,
    so the plan carries the scale of the reference alone."""
    plan = {"meshes": {}, "meshes_no_collision": {}, "meshes_no_shadow": {}, "skipped": {}, "terrain": None,
            "lights": [], "doors": [],
            "swing_doors": [], "npcs": [], "creatures": [], "interior": doc["interior"]}
    if doc.get("land") is not None:
        x, y = doc["grid"]["x"], doc["grid"]["y"]
        plan["terrain"] = {"key": f"terrain/terrain_{x}_{y}.glb", "loc": _round(coords.cell_origin_ue(x, y))}
    actor_ids = {npc["id"] for npc in doc.get("npcs", [])} | {c["id"] for c in doc.get("creatures", [])}
    for ref in doc["refs"]:
        reason = skip_reason(ref, skip)
        if reason:
            if reason != "actor" or ref["id"] not in actor_ids:
                plan["skipped"][reason] = plan["skipped"].get(reason, 0) + 1
            continue
        pos, rot = tuple(ref["pos"].values()), tuple(ref["rot"].values())
        transform = _ue_transform(pos, rot, ref["scale"])
        key = str(Path(model_key(ref["model_path"])).with_suffix(".glb")).replace("\\", "/") if ref["model_path"] else ""
        light = ref.get("light")
        b_light_model = False
        if light and not light["flags"].get("off_by_default"):
            b_light_model = True
            plan["lights"].append({**transform, "radius": light["radius"],
                                   "radius_cm": light["radius"] * coords.UNITS_TO_CM,
                                   "color": list(light["color"]), "flags": _light_flags(light["flags"])})
        door = ref.get("door")
        if door:
            plan["doors"].append({**transform, "key": key, "cell": door["cell"],
                                  "pos": list(door["pos"].values()), "rot": list(door["rot"].values())})
        elif key:
            # A door without a teleport opens in the game; until doors open it does not collide (else it walls a room off).
            if ref.get("record_type") == "DOOR":
                collides = has_collision(ref, no_collision)
                if collides:
                    plan["swing_doors"].append({"key": key, "loc": transform["loc"], "quat": transform["quat"], "scale": transform["scale"], "id": ref["id"]})
                else:
                    plan["meshes_no_collision"].setdefault(key, []).append(transform)
            else:
                collides = has_collision(ref, no_collision)
                # The model of a light stands inside its own light source: it is drawn without shadows (MwCellPlan.h).
                group = "meshes_no_shadow" if b_light_model else ("meshes" if collides else "meshes_no_collision")
                plan[group].setdefault(key, []).append(transform)
    for npc in doc.get("npcs", []):
        t = _ue_transform(tuple(npc["pos"].values()), tuple(npc["rot"].values()), 1.0)
        plan["npcs"].append({"id": npc["id"], "base_id": npc["base_id"], "ref_scale": npc["scale"], **t})
    # The creatures of the cell (runtime step 15): the plan carries the reference, not the creature - a LEVC
    # reference names a list, and what it draws is known only when the records are read (Data/MwLeveled.h).
    for creature in doc.get("creatures", []):
        t = _ue_transform(tuple(creature["pos"].values()), tuple(creature["rot"].values()), 1.0)
        plan["creatures"].append({"id": creature["id"], "base_id": creature["base_id"],
                                  "ref_scale": creature["scale"], **t})
    return plan


def _ref(i, base, rtype, model, pos, rot, scale, **extra) -> dict:
    return {"id": i, "base_id": base, "record_type": rtype, "model_path": model,
            "pos": dict(zip("xyz", pos)), "rot": dict(zip("xyz", rot)), "scale": scale, **extra}


def _flags(**on) -> dict:
    return {name: on.get(name, False) for name in ("negative", "flicker", "flicker_slow", "pulse", "pulse_slow", "off_by_default")}


INTERIOR_NAME = "Test Room"


def _cache(out: Path) -> list[Path]:
    root = out / "cache"
    written = []
    written.append(_dump(root / "scenes" / "fixture.json", {
        "format_version": 3, "name": "fixture", "cells": [[0, 0]],
        "player_start": {"x": 100.0, "y": 200.0, "z": 50.0, "rot_z": 90.0}, "skip_models": ["x/skipped.nif"],
        "no_collision_models": ["x/grass.nif"],
        "index": {"interiors": [{"name": INTERIOR_NAME, "file": interior_file_name(INTERIOR_NAME), "entry": {"pos": {"x": 100.0, "y": 200.0, "z": 50.0}, "rot": {"x": 0.0, "y": 0.0, "z": 90.0}}}],
                  "exterior_names": [{"name": "Fixture", "grid": [0, 0]}]}}))
    origin = (0.0, 0.0, 0.0)
    refs = [
        _ref("1", "box_a", "STAT", "x/Box.NIF", (10.0, 20.0, 30.0), (0.0, 0.0, 45.0), 1.0),
        _ref("2", "box_b", "STAT", "x/box.nif", (-100.0, 50.0, 0.0), (90.0, 0.0, 0.0), 3.0),
        _ref("3", "gone", "STAT", "x/missing.nif", origin, origin, 1.0),
        _ref("4", "npc", "NPC_", "b/head.nif", origin, origin, 1.0),
        _ref("5", "mark", "STAT", "marker_arrow.nif", origin, origin, 1.0),
        _ref("6", "who", "", "", origin, origin, 1.0),
        _ref("7", "smoke", "ACTI", "x/skipped.nif", origin, origin, 1.0),
        # a lantern is a mesh and a light
        _ref("8", "lantern", "LIGH", "x/box.nif", (300.0, -400.0, 120.0), (0.0, 0.0, 90.0), 1.0,
             light={"radius": 256.0, "color": [1.0, 0.5, 0.25], "flags": _flags(flicker=True)}),
        _ref("9", "door_to_room", "DOOR", "x/box.nif", (500.0, 0.0, 0.0), (0.0, 0.0, 0.0), 1.0,
             door={"pos": {"x": 100.0, "y": 200.0, "z": 50.0}, "rot": {"x": 0.0, "y": 0.0, "z": 90.0}, "cell": INTERIOR_NAME}),
        # The creatures of the cell (runtime step 15): one of its own, and one reference to a leveled list.
        _ref("10", "crab", "CREA", "r/crab.nif", (700.0, 0.0, 0.0), (0.0, 0.0, 90.0), 1.5),
        _ref("11", "ex_crab_lev+0", "LEVC", "", (-700.0, 0.0, 0.0), origin, 1.0),
    ]
    doc = {"format_version": 3, "source_esms": ["Fixture.esm"], "cell_name": "Fixture", "grid": {"x": 0, "y": 0},
           "interior": None, "refs": refs,
           # The people of the cell: the one NPC_ reference of the list above (runtime step 14).
           "npcs": [{"id": "4", "base_id": "npc", "pos": {"x": 0.0, "y": 0.0, "z": 0.0},
                     "rot": {"x": 0.0, "y": 0.0, "z": 0.0}, "scale": 1.0}],
           # The creatures of the cell: the CREA reference and the leveled list of the list above (step 15).
           "creatures": [{"id": "10", "base_id": "crab", "pos": {"x": 700.0, "y": 0.0, "z": 0.0},
                          "rot": {"x": 0.0, "y": 0.0, "z": 90.0}, "scale": 1.5},
                         {"id": "11", "base_id": "ex_crab_lev+0", "pos": {"x": -700.0, "y": 0.0, "z": 0.0},
                          "rot": {"x": 0.0, "y": 0.0, "z": 0.0}, "scale": 1.0}],
           "land": {"heights": [[0.0]], "colors": [[1.0, 1.0, 1.0]], "normals": [[[0, 0, 127]]], "textures": [["tx_fixture.tga"]]}}
    written.append(_dump(root / "cells" / "0_0.cell.json", doc))
    interior_refs = [
        # a light without a model: only a light
        _ref("i1", "lamp", "LIGH", "", (0.0, 0.0, 200.0), origin, 1.0,
             light={"radius": 512.0, "color": [0.9, 0.8, 0.7], "flags": _flags(pulse_slow=True, negative=True)}),
        # off by default: the mesh stays, the light is not made
        _ref("i2", "candle_off", "LIGH", "x/box.nif", (50.0, 60.0, 70.0), origin, 1.0,
             light={"radius": 128.0, "color": [1.0, 1.0, 1.0], "flags": _flags(off_by_default=True)}),
        _ref("i3", "door_out", "DOOR", "x/box.nif", (-300.0, 0.0, 0.0), (0.0, 0.0, 180.0), 1.0,
             door={"pos": {"x": 4096.0, "y": 4096.0, "z": 100.0}, "rot": {"x": 0.0, "y": 0.0, "z": 90.0}, "cell": None}),
        _ref("i4", "door_far", "DOOR", "x/box.nif", (300.0, 0.0, 0.0), (0.0, 0.0, 0.0), 1.0,
             door={"pos": {"x": 1.0, "y": 2.0, "z": 3.0}, "rot": {"x": 0.0, "y": 0.0, "z": 45.0}, "cell": "Nowhere Cell"}),
        _ref("i5", "chair", "STAT", "x/box.nif", (0.0, 100.0, 0.0), origin, 1.0),
        _ref("i9", "door_no_collide", "DOOR", "x/grass.nif", (0.0, 200.0, 0.0), origin, 1.0),
        # a steady light without a model: a light the engine shows
        _ref("i6", "torch", "LIGH", "", (0.0, -100.0, 150.0), origin, 1.0,
             light={"radius": 128.0, "color": [1.0, 0.75, 0.5], "flags": _flags()}),
        # a door whose GLB is not in the cache
        _ref("i7", "door_broken", "DOOR", "x/missing_door.nif", (0.0, 300.0, 0.0), origin, 1.0,
             door={"pos": {"x": 0.0, "y": 0.0, "z": 0.0}, "rot": {"x": 0.0, "y": 0.0, "z": 0.0}, "cell": "Nowhere Cell"}),
        # a door without a teleport: a mesh that does not collide
        _ref("i8", "door_inner", "DOOR", "x/box.nif", (0.0, -300.0, 0.0), origin, 1.0),
    ]
    interior_doc = {"format_version": 3, "source_esms": ["Fixture.esm"], "cell_name": INTERIOR_NAME, "grid": None,
                    "interior": {"name": INTERIOR_NAME, "ambient": [0.1, 0.2, 0.3], "sunlight": [0.4, 0.5, 0.6],
                                 "fog_color": [0.7, 0.8, 0.9], "fog_density": 1.09, "water_height": 48.0},
                    "refs": interior_refs, "npcs": [], "creatures": [], "land": None}
    written.append(_dump(root / "cells" / interior_file_name(INTERIOR_NAME), interior_doc))
    box = root / "meshes" / "x" / "box.glb"
    box.parent.mkdir(parents=True, exist_ok=True)
    written.append(write_glb(box, _glb_primitives(SECTIONS)))
    written.append(_dump(box.with_suffix(".materials.json"), {"slots": {
        "mw_aaaaaaaaaaaa": {"alpha": "opaque", "alpha_threshold": None, "texture": "textures/tx_fixture.tga",
                            "two_sided": False, "vertex_colors": True},
        "mw_bbbbbbbbbbbb": {"alpha": "blend", "alpha_threshold": None, "texture": "textures/tx_absent.tga",
                            "two_sided": False, "vertex_colors": False}}}))
    grass = root / "meshes" / "x" / "grass.glb"
    written.append(write_glb(grass, _glb_primitives(SECTIONS)))
    written.append(_dump(grass.with_suffix(".materials.json"), {"slots": {
        "mw_aaaaaaaaaaaa": {"alpha": "opaque", "alpha_threshold": None, "texture": "textures/tx_fixture.tga",
                            "two_sided": False, "vertex_colors": True},
        "mw_bbbbbbbbbbbb": {"alpha": "blend", "alpha_threshold": None, "texture": "textures/tx_absent.tga",
                            "two_sided": False, "vertex_colors": False}}}))
    terrain = root / "meshes" / "terrain" / "terrain_0_0.glb"
    terrain.parent.mkdir(parents=True, exist_ok=True)
    written.append(write_glb(terrain, _glb_primitives(FLOOR)))
    written.append(_dump(terrain.with_suffix(".materials.json"), {"slots": {
        "mw_aaaaaaaaaaaa": {"alpha": "opaque", "alpha_threshold": None, "texture": "tx_fixture.tga",
                            "two_sided": False, "vertex_colors": True}}}))
    written.append(_png(root / "textures" / "tx_fixture.png", 3, 5, IMAGE_RGBA))
    written.append(_dump(root / "textures" / "tx_fixture.json", {
        "version": 1, "source": "textures/tx_fixture.tga", "width": 3, "height": 5,
        "alpha": {"opaque": 0.4667, "clear": 0.5333, "partial": 0.0}}))
    skip = frozenset({"x/skipped.nif"})
    no_collision = frozenset({"x/grass.nif"})
    written.append(_dump(out / "cell_plan.json", _plan(doc, skip, no_collision)))
    written.append(_dump(out / "interior_plan.json", _plan(interior_doc, skip, no_collision)))
    return written


# --------------------------------------------------------------------------- the keys of a synthetic KF


def _kf_values(kind: str, values) -> bytes:
    """One value of a key channel: a quaternion is (x, y, z, w) in the cases and (w, x, y, z) in the file."""
    if kind == "rot":
        x, y, z, w = values
        return _nfloats((w, x, y, z))
    if kind == "pos":
        return _nfloats(values)
    return _nfloats([values[0]])


def _kf_channel(kind: str, channel: dict) -> bytes:
    """One key channel of a NiKeyframeData as the file writes it (nifkey.hpp KeyMapT::read). A TCB key carries
    tension, continuity and bias, which OpenMW 0.48 reads and drops; a quadratic quaternion key has no tangent."""
    key_type = int(channel["type"])
    if not channel["times"]:
        return struct.pack("<I", 0)  # es3 writes no key type when there is no key
    out = struct.pack("<Ii", len(channel["times"]), key_type)
    for i, time in enumerate(channel["times"]):
        out += struct.pack("<f", float(time)) + _kf_values(kind, channel["values"][i])
        if key_type == anim.KEY_QUADRATIC and kind != "rot":
            out += _kf_values(kind, channel["in_tans"][i]) + _kf_values(kind, channel["out_tans"][i])
        elif key_type == anim.KEY_TCB:
            out += _nfloats((0.5, 0.25, 0.75))
    return out


def _kf_rotations(bone: dict) -> bytes:
    """The rotation channel: quaternions, or type 4 with the axis order and three float tracks."""
    rotations = bone["rotations"]
    if int(rotations["type"]) != anim.KEY_XYZ:
        return _kf_channel("rot", rotations)
    out = struct.pack("<Ii", max(1, len(bone["euler"][0]["times"])), anim.KEY_XYZ)
    out += struct.pack("<i", int(bone["axis_order"]))
    for channel in bone["euler"]:
        out += _kf_channel("float", channel)
    return out


def kf_bytes(bones: list, text_keys: list) -> bytes:
    """A KF: the NiSequenceStreamHelper root, the text keys, and a NiStringExtraData, a NiKeyframeController and
    a NiKeyframeData per bone - the chain nifloader.cpp:248 loadKf pairs by walking both lists."""
    num = len(bones)
    first_string, first_controller, first_data = 2, 2 + num, 2 + 2 * num
    blocks = [_nstr("NiSequenceStreamHelper") + _nstr("") + struct.pack("<ii", 1, first_controller)]
    body = struct.pack("<iI", first_string, 0) + struct.pack("<I", len(text_keys))
    for time, text in text_keys:
        body += struct.pack("<f", float(time)) + _nstr(text)
    blocks.append(_nstr("NiTextKeyExtraData") + body)
    for i, b in enumerate(bones):
        nxt = first_string + i + 1 if i + 1 < num else -1
        blocks.append(_nstr("NiStringExtraData") + struct.pack("<iI", nxt, 0) + _nstr(b["name"]))
    for i, b in enumerate(bones):
        nxt = first_controller + i + 1 if i + 1 < num else -1
        c = b["controller"]
        blocks.append(_nstr("NiKeyframeController") + struct.pack("<iH", nxt, int(c["flags"]))
                      + _nfloats((c["frequency"], c["phase"], c["start"], c["stop"]))
                      + struct.pack("<ii", -1, first_data + i))
    for i, b in enumerate(bones):
        blocks.append(_nstr("NiKeyframeData") + _kf_rotations(b) + _kf_channel("pos", b["translations"])
                      + _kf_channel("float", b["scales"]))
    return (NIF_HEADER + struct.pack("<I", NIF_VERSION) + struct.pack("<I", len(blocks)) + b"".join(blocks)
            + struct.pack("<I", 1) + struct.pack("<i", 0))


def anim_fixture() -> tuple:
    """The bones and the text keys of the synthetic KF: every key type (linear, quadratic, TCB, XYZ, constant),
    every extrapolation of a controller (cycle, reverse, constant) and the oddities of the text keys."""
    q = lambda x, y, z, w: [x, y, z, w]  # noqa: E731
    linear = anim.bone(
        "Bone Linear",
        anim.controller(0x000C, 1.0, 0.0, 0.0, 20.0),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0, 2.0],
                   [q(0, 0, 0, 1), q(0, 0, 0.7071068, 0.7071068), q(0, 0, 1.0, 0.0)]),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0, 2.0], [[0, 0, 0], [10, -5, 2.5], [20, 5, -2.5]]),
        anim.track(anim.KEY_LINEAR, [0.0, 2.0], [[1.0], [2.0]]))
    quadratic = anim.bone(
        "Bone Quadratic",
        anim.controller(0x0000, 2.0, 0.25, 1.0, 4.0),  # cycle: the sampled time wraps
        anim.track(anim.KEY_QUADRATIC, [0.0, 1.0, 2.0],
                   [q(0, 0, 0, 1), q(0, 0.7071068, 0, 0.7071068), q(0, 0, 0.7071068, 0.7071068)]),
        anim.track(anim.KEY_QUADRATIC, [0.0, 1.0, 2.0], [[0, 0, 0], [5, 5, 5], [10, 0, 0]],
                   [[0, 3, 0], [0, 0, 0], [-3, 0, 0]], [[1, 1, 1], [0, 0, 0], [0, 0, 0]]),
        anim.track(anim.KEY_QUADRATIC, [0.0, 2.0], [[1.0], [3.0]], [[0.0], [0.0]], [[2.0], [0.0]]))
    tcb = anim.bone(
        "Bone Tcb",
        anim.controller(0x0002, 1.0, 0.0, 0.0, 3.0),  # reverse
        anim.track(anim.KEY_TCB, [0.0, 1.0, 2.0],
                   [q(0, 0, 0, 1), q(0, 0, 0.7071068, 0.7071068), q(0, 0, 1.0, 0.0)]),
        anim.track(anim.KEY_TCB, [0.0, 1.0, 2.0], [[0, 0, 0], [1, 2, 3], [-1, -2, -3]]),
        anim.track(anim.KEY_TCB, [0.0, 1.0, 2.0], [[1.0], [0.5], [1.5]]))
    xyz = anim.bone(
        "Bone Xyz",
        anim.controller(0x000C, 0.5, 1.0, 0.0, 10.0),
        anim.track(anim.KEY_XYZ),
        anim.track(anim.KEY_LINEAR, [0.0, 2.0], [[1, 2, 3], [3, 4, 5]]),
        anim.track(anim.KEY_LINEAR),
        euler=[anim.track(anim.KEY_LINEAR, [0.0, 1.0, 2.0], [[0.0], [1.5707963], [0.0]]),
               anim.track(anim.KEY_LINEAR, [0.0, 2.0], [[0.3], [-0.3]]),
               anim.track(anim.KEY_LINEAR, [0.0, 1.0, 2.0], [[0.1], [-0.2], [0.4]])],
        axis_order=2)  # YZX
    constant = anim.bone(
        "Bone Constant",
        anim.controller(0x0008, 1.0, 0.0, 0.0, 2.0),  # active, and cycle: flags & 6 is 0
        anim.track(anim.KEY_CONSTANT, [0.0, 1.0, 2.0],
                   [q(0, 0, 0, 1), q(0, 0, 0.7071068, 0.7071068), q(0, 0, 1.0, 0.0)]),
        anim.track(anim.KEY_CONSTANT, [0.0, 1.0, 2.0], [[0, 0, 0], [10, 0, 0], [20, 0, 0]]),
        anim.track(anim.KEY_CONSTANT, [0.0, 1.0], [[1.0], [2.0]]))
    bones = [linear, quadratic, tcb, xyz, constant]
    text_keys = [(0.5, "Idle: Start"), (1.0, "Idle: Loop Start"), (3.0, "Idle: Loop Stop"),
                 (4.0, "Idle: Stop\r\n"), (5.0, "Walk Forward: Start"), (8.0, "Walk Forward: Stop"),
                 (9.0, "Idle3: Start\r\nSoundGen: Roar"), (10.0, "Idle3: Stop."),
                 (11.0, "Twice: Start"), (12.0, "Twice: Start"), (13.0, "Twice: Stop")]
    return bones, text_keys


def anim_layers_fixture() -> tuple:
    """The second layer of one model: the KF of its own skeleton, over the base KF of anim_fixture().

    The real case of runtime step 18 is a female NPC: meshes/xbase_anim.kf (the xbaseanim setting) first, then
    meshes/xbase_anim_female.kf, whose only groups are idle4, idle5 and walkforward - so idle comes from the
    first layer and walkforward from the second. Here the group the second layer takes over is "walk forward"
    (the base KF has it at 5.0..8.0, the layer at 0.0..6.0) and the group only the layer has is "idle4"; the
    layer drives "Bone Linear", which the base KF drives too, with other keys, and one bone no mesh of the test
    has, which is what addAnimSource warns about (animation.cpp:648).
    """
    q = lambda x, y, z, w: [x, y, z, w]  # noqa: E731
    linear = anim.bone(
        "Bone Linear",
        anim.controller(0x000C, 1.0, 0.0, 0.0, 20.0),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0], [q(0, 0, 0, 1), q(0, 0, 0.7071068, 0.7071068)]),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[-1, -2, -3], [-4, -5, -6]]),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[3.0], [3.0]]))
    extra = anim.bone(
        "Bone Only Layer",
        anim.controller(0x000C, 1.0, 0.0, 0.0, 20.0),
        anim.track(anim.KEY_CONSTANT, [0.0, 1.0], [q(0, 0, 0.7071068, 0.7071068), q(0, 0, 1.0, 0.0)]),
        anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[7, 8, 9], [10, 11, 12]]),
        anim.track(anim.KEY_LINEAR))
    text_keys = [(0.0, "Walk Forward: Start"), (1.0, "Walk Forward: Loop Start"), (5.0, "Walk Forward: Loop Stop"),
                 (6.0, "Walk Forward: Stop"), (7.0, "Idle4: Start"), (9.0, "Idle4: Stop")]
    return [linear, extra], text_keys


def _pose_rows(bones: list, times: list) -> list:
    """The pose of every bone at every time, the shape anim.json holds."""
    return [{"time": round(t, 6),
             "bones": {b["name"]: {"time": round(p["time"], 9),
                                   "rotation": None if p["rotation"] is None else _round(p["rotation"]),
                                   "translation": None if p["translation"] is None else _round(p["translation"]),
                                   "scale": None if p["scale"] is None else round(p["scale"], 9)}
                       for b in bones for p in [anim.bone_pose(b, t)]}}
            for t in times]


def anim_cases() -> dict:
    """What Data/MwAnim.cpp must produce for the synthetic KF of anim_fixture() and for the second layer of
    anim_layers_fixture(); the files themselves are tests/fixtures/runtime/anim/keys.kf and anim/layers.kf."""
    bones, text_keys = anim_fixture()
    layer_bones, layer_text_keys = anim_layers_fixture()
    found = anim.groups(text_keys)
    layer_found = anim.groups(layer_text_keys)
    samples = anim.group_samples(found["idle"], 8) + [-2.0, 0.0, 4.5, 7.25, 13.0]
    # Which layer a group of the two-layer model comes from, and the numbers of that layer's group.
    resolved = {}
    for name in sorted(set(found) | set(layer_found)):
        index, group = anim.resolve_group([found, layer_found], name)
        resolved[name] = {"layer": index, **{key: round(value, 6) for key, value in group.items()}}
    layer_samples = anim.group_samples(resolved["walk forward"], 4)
    return {
        "rule": {"key_types": {"linear": anim.KEY_LINEAR, "quadratic": anim.KEY_QUADRATIC, "tcb": anim.KEY_TCB,
                               "xyz": anim.KEY_XYZ, "constant": anim.KEY_CONSTANT},
                 "extrapolation": {"cycle": anim.EXTRAPOLATION_CYCLE, "reverse": anim.EXTRAPOLATION_REVERSE,
                                   "constant": anim.EXTRAPOLATION_CONSTANT},
                 "axis_orders": list(anim.AXIS_ORDERS)},
        "kf": "anim/keys.kf",
        "kf_es3": "anim/keys_es3.kf",
        "bones": [{"name": b["name"], "controller": b["controller"],
                   "rotations": b["rotations"]["type"] if b["rotations"]["times"] or b["axis_order"] or b["euler"]
                   else anim.KEY_UNKNOWN,
                   "translations": b["translations"]["type"] if b["translations"]["times"] else anim.KEY_UNKNOWN,
                   "scales": b["scales"]["type"] if b["scales"]["times"] else anim.KEY_UNKNOWN,
                   "axis_order": b["axis_order"]} for b in bones],
        "text_keys": [[round(t, 6), text] for t, text in text_keys],
        "groups": {name: {key: round(value, 6) for key, value in group.items()}
                   for name, group in sorted(found.items())},
        "samples": [round(t, 6) for t in samples],
        "poses": _pose_rows(bones, samples),
        # The second layer of the same model, and the group each name ends up with.
        "layers": {"kf": "anim/layers.kf",
                   "bones": [b["name"] for b in layer_bones],
                   "text_keys": [[round(t, 6), text] for t, text in layer_text_keys],
                   "groups": {name: {key: round(value, 6) for key, value in group.items()}
                              for name, group in sorted(layer_found.items())},
                   "samples": [round(t, 6) for t in layer_samples],
                   "poses": _pose_rows(layer_bones, layer_samples)},
        "resolved": resolved,
    }


def items_cases() -> dict:
    """The item, container and cell reference records of roadmap stage 3 (tools/tes3tool/items.py).

    Synthetic records in the style of Morrowind.esm, one per branch of the loaders items.py follows: the MCDT
    isKey of loadmisc.hpp, the 32 byte WPDT of loadweap.hpp with its damage pairs and its Magical 0x01 and
    Silver 0x02 flags, the BKDT of loadbook.hpp with the skill of loadskil.hpp and the TEXT page, the IRDT of
    loadingr.hpp whose effects the "horrible hack to fix broken data in record" cuts down, the ALDT of
    loadalch.hpp with its ENAM effects of effectlist.hpp and its icon read from TEXT, the LHDT of loadligh.hpp
    where only the Carry flag (0x002) makes a light an item at all, the AADT of loadappa.hpp, and the
    quality/uses pair that LKDT and PBDT write one way and RIDT the other. A data subrecord that is too short
    leaves the fields of the record at their default, which is what the loaders of OpenMW do too, and a type
    number out of range has no name.

    The CONT records carry the NPCO lines loadcont.cpp reads (not CNTO), the CNDT capacity and the FLAG bits of
    loadcont.hpp; one of them is the barrel of the ring of Fargoth, a plain line and a line naming a LEVI list
    with Each. The CELL records carry one reference per field cellref.cpp reads - ANAM owner, BNAM global
    variable, XSOL soul, CNAM faction and INDX rank, INTV charge, XCHG enchantment charge, NAM9 gold value,
    FLTV lock level, KNAM key, TNAM trap, UNAM blocked, XSCL scale, DODT and DNAM door, DELE deleted - with the
    rule of cellref.cpp that turns a lock level of 0 with a key into UnbreakableLock and drops the trap, and
    the scale clamped to 0.5..2.0.

    The last section resolves the contents of every container with the leveled rule of leveled.py
    (expand_entry over the NPCO lines) and the seed of the reference (leveled.reference_seed of the key of the
    cell and the number of the reference), and adds up the weight of what the barrel holds: that is what
    Data/MwItems.h and Tests/MwItemsTest.cpp compare against.
    """
    def txt(value: str) -> bytes:
        return value.encode("latin-1") + b"\x00"

    def misc(rec_id, weight, value, is_key=0, name="", icon="", script="", mcdt=None):
        """A MISC record: MCDT is float weight, int value, int isKey (loadmisc.hpp)."""
        data = (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("MCDT", struct.pack("<fii", weight, value, is_key) if mcdt is None else mcdt)
                + _sub("ITEX", txt(icon)))
        if script:
            data += _sub("SCRI", txt(script))
        return data

    def weap(rec_id, weapon_type, value, health, speed, reach, enchant_points, damage, flags=0,
             weight=5.0, name="", enchant="", icon=""):
        """A WEAP record: the 32 byte WPDT of loadweap.hpp and the ENAM enchantment id."""
        chop, slash, thrust = damage
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("WPDT", struct.pack("<fihhffHBBBBBBi", weight, value, weapon_type, health, speed, reach,
                                           enchant_points, chop[0], chop[1], slash[0], slash[1], thrust[0],
                                           thrust[1], flags))
                + _sub("ITEX", txt(icon)) + (_sub("ENAM", txt(enchant)) if enchant else b""))

    def book(rec_id, weight, value, is_scroll, skill, enchant_points, page, name="", icon=""):
        """A BOOK record: BKDT of loadbook.hpp, the page as TEXT and the enchantment as ENAM."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("BKDT", struct.pack("<fiiii", weight, value, is_scroll, skill, enchant_points))
                + _sub("ITEX", txt(icon)) + _sub("TEXT", txt(page)) + _sub("ENAM", txt("fire_en")))

    def ingr(rec_id, weight, value, effects, skills, attributes, name="", icon="", irdt=None):
        """An INGR record: IRDT of loadingr.hpp, 56 bytes of weight, value and four effects."""
        payload = irdt
        if payload is None:
            payload = (struct.pack("<f", weight) + struct.pack("<i", value) + struct.pack("<4i", *effects)
                       + struct.pack("<4i", *skills) + struct.pack("<4i", *attributes))
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("IRDT", payload) + _sub("ITEX", txt(icon)))

    def alch(rec_id, weight, value, auto_calc, effects, icon="", itex_only=False, name=""):
        """An ALCH record: ALDT, one ENAM per effect of effectlist.hpp, and the icon in TEXT (loadalch.cpp)."""
        data = (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("ALDT", struct.pack("<fii", weight, value, auto_calc)))
        for effect in effects:
            data += _sub("ENAM", struct.pack("<hbbiiiii", *effect))
        return (data + _sub("ITEX", txt(icon)) if itex_only else data + _sub("TEXT", txt(icon)))

    def ligh(rec_id, weight, value, time, radius, color, flags, sound="", name="", icon=""):
        """A LIGH record: LHDT of loadligh.hpp, and SNAM for the sound."""
        lhdt = (struct.pack("<fiii", weight, value, time, radius)
                + bytes([color[0], color[1], color[2], 0]) + struct.pack("<i", flags))
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("LHDT", lhdt) + _sub("ITEX", txt(icon))
                + (_sub("SNAM", txt(sound)) if sound else b""))

    def appa(rec_id, appa_type, quality, weight, value, name=""):
        """An APPA record: AADT of loadappa.hpp is type, quality, weight, value."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("AADT", struct.pack("<iffi", appa_type, quality, weight, value)))

    def tool(rec_id, sub_name, weight, value, quality, uses, name=""):
        """A LOCK, PROB or REPA record: weight, value and a quality/uses pair in the order of its header."""
        pair = struct.pack("<fi", quality, uses) if sub_name != "RIDT" else struct.pack("<if", uses, quality)
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub(sub_name, struct.pack("<fi", weight, value) + pair))

    def clot(rec_id, weight, name=""):
        """A CLOT record: the CTDT of loadclot.hpp, read by equipment.py and so by items.py too."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("CTDT", struct.pack("<IfHH", 8, weight, 100, 0)) + _sub("ITEX", txt(rec_id + ".tga")))

    def armo(rec_id, weight, name=""):
        """An ARMO record: the AODT of loadarmo.hpp, with its health and its armor rating."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("AODT", struct.pack("<Ifiiii", 5, weight, 50, 150, 0, 6))
                + _sub("ITEX", txt(rec_id + ".tga")))

    def cont(rec_id, contents, capacity=0.0, flags=0x08, name="", script=""):
        """A CONT record: CNDT, FLAG and the NPCO lines loadcont.cpp reads (not CNTO)."""
        data = (_sub("NAME", txt(rec_id)) + _sub("FNAM", txt(name)) + _sub("MODL", txt(rec_id + ".NIF"))
                + _sub("CNDT", struct.pack("<f", capacity)))
        if flags:
            data += _sub("FLAG", struct.pack("<i", flags))
        for count, item in contents:
            data += _npco(count, item)
        if script:
            data += _sub("SCRI", txt(script))
        return data

    def levi(rec_id, entries, flags=0, chance_none=0):
        """A LEVI record: the DATA flags, the NNAM chance, then (INAM id, INTV level) pairs."""
        data = (_sub("NAME", txt(rec_id)) + _sub("DATA", struct.pack("<I", flags))
                + _sub("NNAM", bytes([chance_none])) + _sub("INDX", struct.pack("<i", len(entries))))
        for entry_id, level in entries:
            data += _sub("INAM", txt(entry_id)) + _sub("INTV", struct.pack("<h", level))
        return data

    def refr(frmr, base, subs=(), pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0)):
        """One FRMR reference: the number, the base id, the place, then the subrecords of cellref.cpp."""
        return (_sub("FRMR", struct.pack("<I", frmr)) + _sub("NAME", txt(base))
                + _sub("DATA", struct.pack("<6f", *pos, *rot))
                + b"".join(_sub(kind, payload) for kind, payload in subs))

    def cell(name, grid, refs):
        """A CELL record: the NAME, the DATA header (flags, and the grid outside), then the references."""
        header = struct.pack("<Iii", 1 if grid is None else 0, 0 if grid is None else grid[0],
                             0 if grid is None else grid[1])
        return _sub("NAME", txt(name)) + _sub("DATA", header) + b"".join(refs)

    # The ten carryable record types, with the record type items.py parses each of them as.
    item_data = [
        ("MISC", misc("ex_key_ramsaybe", 0.0, 100, is_key=1, name="Ramsaybe Bar Home Key",
                      icon=r"i\k\key_c_01.tga", script="ex_key_script")),
        ("MISC", misc("ex_misc_wood_cup", 1.0, 2, name="Wood Cup")),
        # A MCDT of eight bytes: the loader of OpenMW reads twelve, so weight, value and isKey stay at their
        # default.
        ("MISC", misc("ex_misc_short_mcdt", 3.0, 7, mcdt=struct.pack("<fi", 3.0, 7))),
        ("WEAP", weap("ex_iron_longsword", 1, 100, 200, 1.0, 1.5, 0, ((5, 8), (6, 9), (4, 7)),
                      name="Iron Longsword", icon=r"i\l\iron_longsword.tga")),
        ("WEAP", weap("ex_ebony_dagger_of_fire", 0, 950, 150, 0.9, 1.0, 100, ((3, 5), (4, 6), (2, 4)),
                      flags=0x01, weight=1.5, name="Ebony Dagger of Fire", enchant="fire_en")),
        ("WEAP", weap("ex_silver_dagger", 0, 220, 150, 0.9, 1.0, 0, ((3, 5), (4, 6), (2, 4)), flags=0x02)),
        # A WPDT of 31 bytes and no type at all: every field of the record keeps its default.
        ("WEAP", _sub("NAME", txt("ex_weap_short_wpdt"))
         + _sub("WPDT", struct.pack("<fihhffHBBBBBB", 2.0, 5, 3, 10, 1.0, 1.0, 0, 1, 2, 3, 4, 5, 6)[:31])),
        ("BOOK", book("ex_book_lor_01_02_01", 1.0, 50, 0, 12, 0, "The Anticipations, part II\nof the Elder Scrolls.",
                       name="The Anticipations, Part II", icon=r"i\b\book_01.tga")),
        ("BOOK", book("ex_scroll_of_flight", 0.0, 25, 1, -1, 0, "Fly, mortal.", name="Scroll of Flight")),
        # A skill number out of range of the SkillEnum of loadskil.hpp: no name for it.
        ("BOOK", book("ex_book_bad_skill", 1.0, 1, 0, 99, 0, "Nothing.", name="Bad skill")),
        # The four effects of an INGR: 85 and 17 keep their attribute, 26 keeps its skill, 999 keeps neither.
        ("INGR", ingr("ex_ing_red_ear", 0.5, 25, (85, 26, 17, 999), (0, 1, 2, 3), (0, 1, 2, 3),
                      name="Red Ear", icon=r"i\i\ing_red_ear.tga")),
        ("INGR", ingr("ex_ing_keeps_both", 1.0, 5, (89, 22, 83, 74), (4, 5, 6, 7), (1, 2, 3, 4),
                      name="Keep both")),
        # An IRDT of 40 bytes: no effects at all, only the weight and the value.
        ("INGR", ingr("ex_ing_short_irdt", 2.0, 3, (), (), (), irdt=struct.pack("<fii", 2.0, 3, 0))),
        ("ALCH", alch("ex_potion_cure_common", 0.5, 25, 1,
                      [(17, 4, 8, 0, 0, 60, 1, 1), (22, 3, 7, 0, 0, 120, 2, 3)],
                      name="Cure Common Disease", icon=r"i\p\potion_cure.tga")),
        # The icon of an ALCH is TEXT; when the record has no TEXT, the ITEX the Construction Set wrote counts.
        ("ALCH", alch("ex_potion_itex_only", 0.2, 5, 0, [(1, -1, -1, 0, 0, 1, 0, 0)], icon=r"i\p\itex.tga",
                      itex_only=True)),
        ("LIGH", ligh("ex_light_c_01", 0.5, 25, 600, 256, (255, 240, 200), 0x002 | 0x008,
                      sound="flame torch", name="Candle", icon=r"i\l\light_c_01.tga")),
        # A light without the Carry flag is one of the lamps of a cell, not an item.
        ("LIGH", ligh("ex_lamp_of_the_watch", 0.0, 0, -1, 512, (255, 255, 255), 0x020, name="Wall lamp")),
        ("LIGH", ligh("ex_light_all_flags", 1.0, 10, 1, 1, (1, 2, 3), 0x1FF, name="Every flag")),
        ("APPA", appa("ex_mortar_pestle", 0, 30.0, 2.0, 5, name="Mortar and Pestle")),
        ("APPA", appa("ex_retort_ash", 3, 100.0, 12.0, 300, name="Ash Retort")),
        # A type number out of range of the AppaType enum of loadappa.hpp.
        ("APPA", appa("ex_appa_bad_type", 7, 1.0, 1.0, 1)),
        ("LOCK", tool("ex_lockpick_b", "LKDT", 0.2, 20, 20.0, 10, name="Silver Lockpick")),
        ("PROB", tool("ex_probe_b", "PBDT", 0.4, 30, 25.0, 12, name="Silver Probe")),
        ("REPA", tool("ex_repair_b", "RIDT", 1.5, 30, 40.0, 15, name="Adamite Repair")),
    ]
    # A CLOT and an ARMO record: items.py reuses the parse of equipment.py for those two, and a container can
    # hold them, so their weight comes from the same record the dressing rule of an NPC uses.
    clot_data = [clot("ex_cloth_shirt", 1.0, name="Common Shirt"), clot("ex_ring_keley", 0.1,
                                                                       name="Engraved Ring of Healing")]
    armo_data = [armo("ex_iron_boots", 3.0, name="Iron Boots")]
    # The LEVI lists a container line can name: Each over a count, one roll for the whole count, a list that
    # always names nothing, and a list whose entry stands above the level of a new game.
    list_data = [
        levi("ex_list_cups", [("ex_misc_wood_cup", 1)], flags=0x0001),
        levi("ex_list_gold", [("ex_key_ramsaybe", 1)], flags=0x0001),
        levi("ex_list_once", [("ex_misc_wood_cup", 1), ("ex_cloth_shirt", 1)]),
        levi("ex_list_none", [("ex_misc_wood_cup", 1)], chance_none=100),
        levi("ex_list_high", [("ex_iron_boots", 5)]),
        levi("ex_list_nested", [("ex_list_once", 1)]),
        levi("ex_list_broken", [("no_such_item", 1)]),
    ]
    container_data = [
        # The barrel of the ring of Fargoth: one plain line and one line of a LEVI list with Each, over a
        # capacity of 25 and with the script of the chargen barrel.
        cont("ex_barrel_ring", [(1, "ex_ring_keley"), (2, "ex_list_cups")], capacity=25.0, flags=0x08,
             name="Barrel", script="CharGenFatigueBarrel"),
        # Plain lines, a stack of 250, a wearable, and a line of a negative count (1429 of the NPCO lines of
        # Morrowind.esm are such lines).
        cont("ex_barrel_plain", [(250, "ex_iron_arrow"), (2, "ex_cloth_shirt"), (-1, "ex_iron_boots")],
             capacity=50.0, name="Barrel"),
        # A list with Each over six units: six rolls of one item each.
        cont("ex_sack_gold", [(6, "ex_list_gold"), (1, "ex_list_none")], capacity=10.0, name="Sack"),
        # One roll for the whole count of a list without Each, a nested list, a broken entry, an entry above
        # the level of the player, and a line of count 0, which adds nothing.
        cont("ex_sack_mixed", [(3, "ex_list_once"), (1, "ex_list_nested"), (1, "ex_list_broken"),
                               (2, "ex_list_high"), (0, "ex_misc_wood_cup")], capacity=5.0, name="Sack"),
        # An empty container, and an organic one that respawns.
        cont("ex_chest_empty", [], capacity=0.0, name="Chest"),
        cont("ex_organic_basket", [(1, "ex_misc_wood_cup")], capacity=2.0, flags=0x01 | 0x02 | 0x08,
             name="Basket"),
    ]
    # The references of two cells: one per field of cellref.cpp, and one per branch of its own rules.
    cell_data = [
        ("Seyda Neen", (-2, -9), [
            refr(0x0002a333, "ex_barrel_ring", pos=(-10781.1, -71863.1, 185.4)),
            refr(0x00000002, "ex_barrel_plain", pos=(10.0, 20.0, 30.0),
                 subs=[("ANAM", txt("Imperial Guard")), ("XSCL", struct.pack("<f", 1.25))]),
            # The gold of a cell: INTV with the count and NAM9 with the value of one piece.
            refr(0x00000003, "ex_key_ramsaybe", subs=[("INTV", struct.pack("<i", 5)),
                                                      ("NAM9", struct.pack("<i", 5))]),
            # A door with a key and no lock level: UnbreakableLock, and the trap is dropped.
            refr(0x00000004, "ex_barrel_plain", subs=[("FLTV", struct.pack("<i", 0)),
                                                      ("KNAM", txt("ex_key_ramsaybe")),
                                                      ("TNAM", txt("ex_trap_01"))]),
            # A lock level of its own keeps the trap.
            refr(0x00000005, "ex_barrel_plain", subs=[("FLTV", struct.pack("<i", 50)),
                                                      ("KNAM", txt("ex_key_ramsaybe")),
                                                      ("TNAM", txt("ex_trap_01"))]),
            # A scale out of range is clamped to 0.5..2.0 (cellref.cpp), and stays as the file has it too.
            refr(0x00000006, "ex_misc_wood_cup", subs=[("XSCL", struct.pack("<f", 0.1))]),
            refr(0x00000007, "ex_misc_wood_cup", subs=[("XSCL", struct.pack("<f", 3.0))]),
            # A deleted reference is not part of the cell at all.
            refr(0x00000008, "ex_misc_wood_cup", subs=[("DELE", struct.pack("<I", 0))]),
            # A reference owned by a faction at a rank, with a global, a soul and both charges.
            refr(0x00000009, "ex_ebony_dagger_of_fire",
                 subs=[("ANAM", txt("Thieves Guild")), ("CNAM", txt("Thieves Guild")),
                       ("INDX", struct.pack("<i", 3)), ("BNAM", txt("ex_glob_daylight")),
                       ("XSOL", txt("ex_soul_01")), ("XCHG", struct.pack("<f", 12.5)),
                       ("INTV", struct.pack("<i", -4)), ("UNAM", b"\x01")]),
            # A door reference: DODT the destination and DNAM the cell of it.
            refr(0x0000000a, "ex_barrel_plain",
                 subs=[("DODT", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 90.0)),
                       ("DNAM", txt("Seyda Neen, Census and Excise Warehouse"))]),
            # A reference with no base id at all: items.py drops it.
            refr(0x0000000b, ""),
        ]),
        ("ex_items_cell", None, [
            refr(0x00000001, "ex_sack_gold", pos=(1.0, 2.0, 3.0)),
            refr(0x00000002, "ex_sack_mixed"),
            refr(0x00000003, "ex_chest_empty"),
            refr(0x00000004, "ex_organic_basket", subs=[("XSCL", struct.pack("<f", 2.0))]),
        ]),
    ]

    # The records of the load order of the fixture, in the maps items.py keeps.
    parsed_items = {}
    for rec_type, data in item_data:
        parsed = items.parse_item(data, rec_type)
        parsed_items[parsed["id"].lower()] = parsed
    for data in clot_data:
        parsed = items.parse_clothing(data)
        parsed_items[parsed["id"].lower()] = parsed
    for data in armo_data:
        parsed = items.parse_armor(data)
        parsed_items[parsed["id"].lower()] = parsed
    lists = {leveled.parse_leveled_item(data)["id"].lower(): leveled.parse_leveled_item(data)
             for data in list_data}
    containers = {items.parse_container(data)["id"].lower(): items.parse_container(data)
                  for data in container_data}
    store = leveled.ItemStore(items=parsed_items, lists=lists)

    # The contents of every container of the two cells, with the generator of its reference: the seed of
    # leveled.reference_seed over the key of the cell and the number of the reference.
    contents_cases = []
    for name, grid, refs in cell_data:
        key = leveled.cell_key(grid, name)
        for raw in refs:
            subs = list(iter_subrecords(raw))
            refnum = struct.unpack("<I", subs[0][1][:4])[0]
            base = subs[1][1].split(b"\x00")[0].decode("latin-1")
            if base.lower() not in containers:
                continue
            container = containers[base.lower()]
            seed = leveled.reference_seed(key, str(refnum))
            rng = leveled.Rng(seed)
            merged, picks = items.container_contents(container, store, rng=rng)
            weight = items.container_weight(container, parsed_items, store, rng=leveled.Rng(seed))
            contents_cases.append({
                "cell": key, "refnum": refnum, "container": base,
                "seed": str(seed), "weight": weight, "state": str(rng.state),
                "contents": merged,
                "picks": [{"id": pick["id"], "count": pick["count"], "kind": pick["kind"],
                           "why": pick["why"], "depth": pick["depth"], "list": pick["list"]}
                          for pick in picks],
            })

    return {
        "items": [{"hex": data.hex(), **items.parse_item(data, rec_type)} for rec_type, data in item_data],
        "clothing": [{"hex": data.hex(), **items.parse_clothing(data)} for data in clot_data],
        "armor": [{"hex": data.hex(), **items.parse_armor(data)} for data in armo_data],
        "lists": [{"hex": data.hex(), **leveled.parse_leveled_item(data)} for data in list_data],
        "containers": [{"hex": data.hex(), **items.parse_container(data)} for data in container_data],
        "cells": [{"hex": data.hex(), "name": name, "grid": list(grid) if grid else None,
                   "refs": items.parse_cell_references(data)}
                  for name, grid, refs in cell_data for data in [cell(name, grid, refs)]],
        "contents": contents_cases,
        "names": {"weapon_types": {str(key): value for key, value in items.WEAPON_TYPES.items()},
                  "apparatus_types": items.APPARATUS_TYPES, "skills": items.SKILL_NAMES,
                  "kinds": items.RECORD_KINDS},
    }


def tooltip_cases() -> dict:
    """The look label and the item tooltip of tools/tes3tool/tooltips.py over synthetic records (step 22).

    One case per class of vendor/OpenMW-src/mwclass and per branch of the helpers of tooltips.cpp that the label
    under the crosshair and the tooltip of an inventory slot show: the name and the " (n)" of a stack, the
    weight and the value that answer nothing at all when they are 0, the condition of a weapon and of a piece of
    armour (the INTV charge of the reference over the health of the record), the uses of a lockpick, the quality
    of an apparatus, the armour rating with the Light/Medium/Heavy cut of Armor::getEquipmentSkill, the weapon
    type of weapontype.hpp with its damage lines - melee, ranged, thrown with the doubled chop, and the ammo
    that shows nothing until "show projectile damage" is on - the magic effects by id, the enchantment line and
    the charge bar of the two types that wear out, the lock level of a container and of a door with "Unlocked"
    and "Trapped", the destination of a teleporting door, the owner block of the full help, and the three
    classes that answer without a label at all: a static, a lamp without the Carry flag and an activator
    without a name.

    The GMST records are part of the fixture, because every prefix of a tooltip is a #{sName} token that MyGUI's
    setCaptionWithReplacing replaces with the string of that record: the tokens are resolved case-insensitively,
    a token the store does not have is left standing (sfeet is left out on purpose, so the missing list is
    compared too) and a later record of the same name replaces an earlier one. Data/MwTooltip.h and
    Tests/MwTooltipTest.cpp are checked against this.
    """
    def txt(value: str) -> bytes:
        return value.encode("latin-1") + b"\x00"

    def gmst(name, value):
        """A GMST record: NAME and one of STRV, INTV or FLTV (esm_reader.read_gmsts)."""
        if isinstance(value, str):
            return _sub("NAME", txt(name)) + _sub("STRV", txt(value))
        if isinstance(value, int):
            return _sub("NAME", txt(name)) + _sub("INTV", struct.pack("<i", value))
        return _sub("NAME", txt(name)) + _sub("FLTV", struct.pack("<f", value))

    def misc(rec_id, weight, value, is_key=0, name="", icon="", script=""):
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("MCDT", struct.pack("<fii", weight, value, is_key)) + _sub("ITEX", txt(icon))
                + (_sub("SCRI", txt(script)) if script else b""))

    def weap(rec_id, weapon_type, value, health, speed, reach, enchant_points, damage, flags=0,
             weight=5.0, name="", enchant="", icon=""):
        chop, slash, thrust = damage
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("WPDT", struct.pack("<fihhffHBBBBBBi", weight, value, weapon_type, health, speed, reach,
                                           enchant_points, chop[0], chop[1], slash[0], slash[1], thrust[0],
                                           thrust[1], flags))
                + _sub("ITEX", txt(icon)) + (_sub("ENAM", txt(enchant)) if enchant else b""))

    def armo(rec_id, slot, weight, value, health, armor, name="", icon="", enchant=""):
        """An ARMO record: AODT of loadarmo.hpp is type, weight, value, health, enchant, armor."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("AODT", struct.pack("<Ifiiii", slot, weight, value, health, 0, armor))
                + _sub("ITEX", txt(icon)) + (_sub("ENAM", txt(enchant)) if enchant else b""))

    def clot(rec_id, weight, value, name="", icon="", enchant=""):
        """A CLOT record: CTDT of loadclot.hpp is type, weight, value, enchantment charge."""
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("CTDT", struct.pack("<IfHH", 8, weight, value, 0)) + _sub("ITEX", txt(icon))
                + (_sub("ENAM", txt(enchant)) if enchant else b""))

    def book(rec_id, weight, value, is_scroll, skill, page, name="", icon="", enchant=""):
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("BKDT", struct.pack("<fiiii", weight, value, is_scroll, skill, 0))
                + _sub("ITEX", txt(icon)) + _sub("TEXT", txt(page))
                + (_sub("ENAM", txt(enchant)) if enchant else b""))

    def ingr(rec_id, weight, value, effects, skills, attributes, name="", icon=""):
        payload = (struct.pack("<f", weight) + struct.pack("<i", value) + struct.pack("<4i", *effects)
                   + struct.pack("<4i", *skills) + struct.pack("<4i", *attributes))
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("IRDT", payload) + _sub("ITEX", txt(icon)))

    def alch(rec_id, weight, value, effects, name="", icon=""):
        data = (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("ALDT", struct.pack("<fii", weight, value, 0)))
        for effect in effects:
            data += _sub("ENAM", struct.pack("<hbbiiiii", *effect))
        return data + _sub("TEXT", txt(icon))

    def ligh(rec_id, weight, value, time, radius, color, flags, name="", icon=""):
        lhdt = (struct.pack("<fiii", weight, value, time, radius)
                + bytes([color[0], color[1], color[2], 0]) + struct.pack("<i", flags))
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("LHDT", lhdt) + _sub("ITEX", txt(icon)))

    def appa(rec_id, appa_type, quality, weight, value, name=""):
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub("AADT", struct.pack("<iffi", appa_type, quality, weight, value)))

    def tool(rec_id, sub_name, weight, value, quality, uses, name=""):
        pair = struct.pack("<fi", quality, uses) if sub_name != "RIDT" else struct.pack("<if", uses, quality)
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF")) + _sub("FNAM", txt(name))
                + _sub(sub_name, struct.pack("<fi", weight, value) + pair))

    def cont(rec_id, name="", script=""):
        """A CONT record: the tooltip reads only its name (the contents are Data/MwItems.h)."""
        data = (_sub("NAME", txt(rec_id)) + _sub("FNAM", txt(name)) + _sub("MODL", txt(rec_id + ".NIF"))
                + _sub("CNDT", struct.pack("<f", 25.0)))
        data += _sub("FLAG", struct.pack("<i", 0x08))
        if script:
            data += _sub("SCRI", txt(script))
        return data

    def door(rec_id, name="", script=""):
        """A DOOR record (tooltips.py parse_door): the same four subrecords loadacti.hpp reads."""
        return (_sub("NAME", txt(rec_id)) + _sub("FNAM", txt(name)) + _sub("MODL", txt(rec_id + ".NIF"))
                + (_sub("SCRI", txt(script)) if script else b""))

    def acti(rec_id, name="", script=""):
        return (_sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF"))
                + (_sub("FNAM", txt(name)) if name else b"")
                + (_sub("SCRI", txt(script)) if script else b""))

    def stat(rec_id):
        return _sub("NAME", txt(rec_id)) + _sub("MODL", txt(rec_id + ".NIF"))

    def npc(rec_id, name=""):
        return (_sub("NAME", txt(rec_id)) + _sub("FNAM", txt(name)) + _sub("MODL", txt(rec_id + ".NIF"))
                + _sub("SCRI", txt("ex_npc_script")))

    def crea(rec_id, name="", soul=0):
        """A CREA record: NPDT of loadcrea.hpp is 24 ints and mSoul is the fourteenth of them."""
        npdt = [0] * 24
        npdt[13] = soul
        return (_sub("NAME", txt(rec_id)) + _sub("FNAM", txt(name)) + _sub("MODL", txt(rec_id + ".NIF"))
                + _sub("NPDT", struct.pack("<24i", *npdt)) + _sub("FLAG", struct.pack("<i", 0x08)))

    def ench(rec_id, ench_type, charge, effects=()):
        """An ENCH record: ENDT of loadench.hpp is type, cost, charge, flags, then one ENAM per effect."""
        data = (_sub("NAME", txt(rec_id))
                + _sub("ENDT", struct.pack("<iiii", ench_type, 100, charge, 0)))
        for effect in effects:
            data += _sub("ENAM", struct.pack("<hbbiiiii", *effect))
        return data

    def refr(frmr, base, subs=(), pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0)):
        return (_sub("FRMR", struct.pack("<I", frmr)) + _sub("NAME", txt(base))
                + _sub("DATA", struct.pack("<6f", *pos, *rot))
                + b"".join(_sub(kind, payload) for kind, payload in subs))

    def cell(name, grid, refs):
        header = struct.pack("<Iii", 1 if grid is None else 0, 0 if grid is None else grid[0],
                             0 if grid is None else grid[1])
        return _sub("NAME", txt(name)) + _sub("DATA", header) + b"".join(refs)

    # The GMST records of the fixture, in the order of a load order: sUnlocked comes twice, and the later
    # record is the one the store answers with.
    gmst_data = [
        gmst("sWeight", "Weight"), gmst("sValue", "Value"), gmst("sCondition", "Condition"),
        gmst("sArmorRating", "Armor Rating"), gmst("sLockLevel", "Lock Level"),
        gmst("sUnlocked", "Unlocked (first)"), gmst("sTrapped", "Trapped"), gmst("sTo", "To"),
        gmst("sType", "Type"), gmst("sOneHanded", "One Handed"), gmst("sTwoHanded", "Two Handed"),
        gmst("sChop", "Chop"), gmst("sSlash", "Slash"), gmst("sThrust", "Thrust"),
        gmst("sAttack", "Attack"), gmst("sUses", "Uses"), gmst("sQuality", "Quality"),
        gmst("sRange", "Range"), gmst("sAttributeSpeed", "Speed"), gmst("sDuration", "Duration"),
        gmst("sLight", "Light"), gmst("sMedium", "Medium"), gmst("sHeavy", "Heavy"),
        gmst("sItemCastOnce", "Cast Once"), gmst("sItemCastWhenStrikes", "Cast When Strikes"),
        gmst("sItemCastWhenUsed", "Cast When Used"), gmst("sItemCastConstant", "Constant Effect"),
        gmst("sSkillShortblade", "Short Blade"), gmst("sSkillLongblade", "Long Blade"),
        gmst("sSkillAxe", "Axe"), gmst("sSkillMarksman", "Marksman"),
        gmst("sSkillBluntweapon", "Blunt Weapon"), gmst("sSkillHandtohand", "Hand to Hand"),
        gmst("sSkillSecurity", "Security"),
        gmst("iBaseArmorSkill", 30), gmst("iHelmWeight", 3), gmst("iCuirassWeight", 10),
        gmst("iPauldronWeight", 8), gmst("iGreavesWeight", 8), gmst("iBootsWeight", 5),
        gmst("iGauntletWeight", 5), gmst("iShieldWeight", 7),
        gmst("fLightMaxMod", 0.6), gmst("fMedMaxMod", 0.9), gmst("fCombatDistance", 128.0),
        # The later record of the same name wins, the way the store of OpenMW and load_gmsts merge the files.
        gmst("sUnlocked", "Unlocked"),
        # sfeet is deliberately missing: the melee info line keeps its token and says what is missing.
    ]
    gmsts = {}
    for data in gmst_data:
        for sub_type, payload in iter_subrecords(data):
            if sub_type == "NAME":
                name = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
            elif sub_type == "FLTV":
                gmsts[name.lower()] = struct.unpack("<f", payload[:4])[0]
            elif sub_type == "INTV":
                gmsts[name.lower()] = struct.unpack("<i", payload[:4])[0]
            elif sub_type == "STRV":
                gmsts[name.lower()] = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()

    # The records of the fixture: every class a tooltip is built for, and the two the tooltip only looks a
    # reference up in (a CREA for the soul of a gem and an ENCH for the line and the bar of an item).
    record_data = [
        ("MISC", misc("ex_misc_wood_cup", 1.0, 2, name="Wood Cup", icon=r"i\m\cup.tga")),
        ("MISC", misc("ex_key_ramsaybe", 0.0, 100, is_key=1, name="Ramsaybe Bar Home Key")),
        ("MISC", misc("gold_005", 0.0, 1)),
        ("MISC", misc("ex_misc_soul_gem", 0.1, 25, name="Greater Soul Gem")),
        ("WEAP", weap("ex_iron_longsword", 1, 100, 200, 1.0, 1.5, 0, ((5, 8), (6, 9), (4, 7)),
                       name="Iron Longsword", icon=r"i\l\iron_longsword.tga")),
        ("WEAP", weap("ex_war_axe", 8, 450, 400, 1.0, 2.0, 0, ((11, 16), (12, 18), (9, 13)),
                       weight=12.0, name="War Axe")),
        ("WEAP", weap("ex_bow", 9, 300, 150, 1.0, 1.0, 0, ((7, 12), (0, 0), (0, 0)), weight=6.0,
                       name="Hunting Bow")),
        ("WEAP", weap("ex_iron_arrow", 12, 1, 0, 0.0, 0.0, 0, ((1, 2), (0, 0), (0, 0)), weight=0.3)),
        ("WEAP", weap("ex_dagger_thrown", 11, 200, 0, 0.0, 0.0, 0, ((3, 5), (0, 0), (0, 0)), weight=1.5,
                       name="Throwing Dagger")),
        ("WEAP", weap("ex_ebony_dagger_of_fire", 0, 950, 150, 0.9, 1.0, 100, ((3, 5), (4, 6), (2, 4)),
                       flags=0x01, weight=1.5, name="Ebony Dagger of Fire", enchant="ex_en_fire")),
        ("ARMO", armo("ex_newtscale_cuirass", 1, 25.0, 300, 200, 10, name="Newtscale Cuirass",
                        icon=r"i\a\cuirass.tga")),
        ("ARMO", armo("ex_iron_boots", 5, 3.0, 25, 150, 3, name="Iron Boots")),
        ("ARMO", armo("ex_amulet_no_weight", 9, 0.0, 50, 0, 0, name="Amulet")),
        ("CLOT", clot("ex_cloth_shirt", 1.0, 10, name="Common Shirt", icon=r"i\c\shirt.tga")),
        ("CLOT", clot("ex_ring_keley", 0.1, 200, name="Engraved Ring of Healing", icon=r"i\r\ring.tga",
                       enchant="ex_en_heal")),
        ("CLOT", clot("ex_gloves_no_weight", 0.0, 5, name="Gloves")),
        ("BOOK", book("ex_book_lor", 1.0, 50, 0, 12, "The Anticipations, part II.",
                       name="The Anticipations, Part II", icon=r"i\b\book.tga")),
        ("BOOK", book("ex_scroll_enchanted", 0.0, 25, 1, -1, "Fly, mortal.", name="Scroll of Flight",
                       enchant="ex_en_fire")),
        ("INGR", ingr("ex_ing_red_ear", 0.5, 25, (85, 26, 17, 999), (0, 1, 2, 3), (0, 1, 2, 3),
                       name="Red Ear", icon=r"i\i\red_ear.tga")),
        ("ALCH", alch("ex_potion_cure", 0.5, 25, [(17, 4, 8, 0, 0, 60, 1, 1), (22, 3, 7, 0, 0, 120, 2, 3)],
                       name="Cure Common Disease", icon=r"i\p\cure.tga")),
        ("ALCH", alch("ex_potion_free", 0.0, 0, [(1, -1, -1, 0, 0, 1, 0, 0)], name="Potion of Nothing")),
        ("LIGH", ligh("ex_light_candle", 0.5, 25, 600, 256, (255, 240, 200), 0x002 | 0x008,
                        name="Candle", icon=r"i\l\candle.tga")),
        ("LIGH", ligh("ex_lamp_of_the_watch", 0.0, 0, -1, 512, (255, 255, 255), 0x020, name="Wall lamp")),
        ("LIGH", ligh("ex_light_infinite", 1.0, 10, -1, 128, (255, 255, 255), 0x002, name="Everlight")),
        ("APPA", appa("ex_mortar_pestle", 0, 30.0, 2.0, 5, name="Mortar and Pestle")),
        ("LOCK", tool("ex_lockpick_b", "LKDT", 0.2, 20, 20.0, 10, name="Silver Lockpick")),
        ("PROB", tool("ex_probe_b", "PBDT", 0.4, 30, 25.0, 12, name="Silver Probe")),
        ("REPA", tool("ex_repair_b", "RIDT", 1.5, 30, 40.0, 15, name="Adamite Repair")),
        ("CONT", cont("ex_barrel_ring", name="Barrel", script="CharGenFatigueBarrel")),
        ("CONT", cont("ex_barrel_nameless")),
        ("DOOR", door("ex_door_office", name="Door to the Warehouse", script="ex_door_script")),
        ("DOOR", door("ex_door_nameless")),
        ("ACTI", acti("ex_lever", name="Lever", script="ex_lever_script")),
        ("ACTI", acti("ex_lever_nameless")),
        ("STAT", stat("ex_vase_01")),
        ("NPC_", npc("ex_fargoth", name="Fargoth")),
        ("CREA", crea("ex_crea_rat", name="Rat", soul=500)),
        ("ENCH", ench("ex_en_fire", 1, 100, [(20, -1, -1, 0, 0, 5, 5, 10)])),
        ("ENCH", ench("ex_en_heal", 3, 0, [(16, -1, -1, 0, 0, 0, 3, 5)])),
    ]
    records = {}
    raw = {}
    for rec_type, data in record_data:
        parsed = tooltips.parse_record(data, rec_type) if rec_type != "ENCH" \
            else tooltips.parse_enchantment(data)
        records[parsed["id"].lower()] = parsed
        raw[(rec_type, parsed["id"].lower())] = data

    def expected_of(info):
        """The part of the ToolTipInfo of tooltips.py the C++ side reports."""
        return {"kind": info["kind"], "record": info["record"], "id": info["id"],
                "has_tool_tip": info["has_tool_tip"], "caption": info["caption_resolved"],
                "text": info["text_resolved"], "lines": info["lines"], "icon": info["icon"],
                "enchant": info["enchant"], "enchant_type": info["enchant_type"],
                "effect_ids": info.get("effect_ids", []), "missing_gmst": info.get("missing_gmst", []),
                "charge": info.get("charge"), "armor_rating": info.get("armor_rating"),
                "duration": info.get("duration"), "weapon_class": info.get("weapon_class"),
                "gold": info.get("gold"), "value": info.get("value")}

    cases = []

    def case(name, rec_type, rec_id, ref_subs=None, count=1, settings=None):
        record = records[rec_id.lower()]
        data = raw[(rec_type, rec_id.lower())]
        ref = None
        cell_hex = ""
        if ref_subs is not None:
            cell_data = cell("ex_tooltip_cell", None, [refr(0x00000007, rec_id, ref_subs)])
            refs = items.parse_cell_references(cell_data)
            ref = refs[0] if refs else None
            cell_hex = cell_data.hex()
        info = tooltips.tool_tip_info(record, ref, count, records, gmsts,
                                      tooltips.settings_with(**(settings or {})))
        cases.append({"name": name, "record": rec_type, "id": rec_id, "hex": data.hex(), "count": count,
                      "settings": settings or {}, "cell_hex": cell_hex,
                      "owned": bool(ref and ref.get("owner")), "expected": expected_of(info)})

    def sub(kind, payload):
        return (kind, payload)

    f32 = lambda v: struct.pack("<f", v)  # noqa: E731
    i32 = lambda v: struct.pack("<i", v)  # noqa: E731

    # Miscellaneous: the name, the count of a stack, a key without a value, gold, and a soul gem.
    case("misc_cup", "MISC", "ex_misc_wood_cup")
    case("misc_cup_five", "MISC", "ex_misc_wood_cup", count=5)
    case("misc_key", "MISC", "ex_key_ramsaybe")
    case("misc_gold", "MISC", "gold_005", ref_subs=[sub("INTV", i32(1)), sub("NAM9", i32(5))])
    case("misc_gold_stack", "MISC", "gold_005", ref_subs=[sub("INTV", i32(30))], count=30)
    case("misc_soul_gem", "MISC", "ex_misc_soul_gem", ref_subs=[sub("XSOL", txt("ex_crea_rat"))])
    case("misc_soul_gem_rebalanced", "MISC", "ex_misc_soul_gem",
         ref_subs=[sub("XSOL", txt("ex_crea_rat"))], settings={"rebalance_soul_gem_values": True})
    # Weapon: the type of weapontype.hpp, the three damage lines, the ranged and the thrown attack, the ammo
    # that says nothing by default, the condition, and the melee info behind its setting.
    case("weap_longsword", "WEAP", "ex_iron_longsword")
    case("weap_war_axe", "WEAP", "ex_war_axe")
    case("weap_bow", "WEAP", "ex_bow")
    case("weap_arrow", "WEAP", "ex_iron_arrow", count=12)
    case("weap_arrow_projectile_damage", "WEAP", "ex_iron_arrow",
         settings={"show_projectile_damage": True})
    case("weap_thrown", "WEAP", "ex_dagger_thrown")
    case("weap_melee_info", "WEAP", "ex_iron_longsword", settings={"show_melee_info": True})
    case("weap_intv", "WEAP", "ex_iron_longsword", ref_subs=[sub("INTV", i32(50))])
    case("weap_enchanted", "WEAP", "ex_ebony_dagger_of_fire", ref_subs=[sub("XCHG", f32(12.5))])
    # Armor: the rating, the condition, and the weight with the armour type of getEquipmentSkill.
    case("armo_cuirass", "ARMO", "ex_newtscale_cuirass")
    case("armo_iron_boots", "ARMO", "ex_iron_boots")
    case("armo_no_weight", "ARMO", "ex_amulet_no_weight")
    case("armo_intv", "ARMO", "ex_iron_boots", ref_subs=[sub("INTV", i32(40))])
    # Clothing and books: weight, value, and the enchantment - a book never shows a remaining charge.
    case("clot_shirt", "CLOT", "ex_cloth_shirt")
    case("clot_ring", "CLOT", "ex_ring_keley", count=2)
    case("clot_no_weight", "CLOT", "ex_gloves_no_weight")
    case("book_lor", "BOOK", "ex_book_lor")
    case("book_enchanted", "BOOK", "ex_scroll_enchanted")
    # Ingredients and potions: the weight (a potion always shows it), the value and the effects by id.
    case("ingr_red_ear", "INGR", "ex_ing_red_ear")
    case("alch_cure", "ALCH", "ex_potion_cure")
    case("alch_zero_weight", "ALCH", "ex_potion_free")
    # Lights: no label without the Carry flag, and the duration behind its setting.
    case("ligh_candle", "LIGH", "ex_light_candle")
    case("ligh_candle_duration", "LIGH", "ex_light_candle", settings={"show_effect_duration": True})
    case("ligh_infinite_duration", "LIGH", "ex_light_infinite", settings={"show_effect_duration": True})
    case("ligh_lamp", "LIGH", "ex_lamp_of_the_watch")
    # Apparatus and the three tools: quality, and the uses of the reference over the uses of the record.
    case("appa_mortar", "APPA", "ex_mortar_pestle")
    case("lock_pick", "LOCK", "ex_lockpick_b")
    case("lock_intv", "LOCK", "ex_lockpick_b", ref_subs=[sub("INTV", i32(3))])
    case("prob", "PROB", "ex_probe_b")
    case("repa", "REPA", "ex_repair_b")
    # Containers: the name or the id, the lock level, "Unlocked", "Trapped", and the key that locks for good.
    case("cont_barrel", "CONT", "ex_barrel_ring", ref_subs=[sub("FLTV", i32(50)), sub("TNAM", txt("ex_trap"))])
    case("cont_nameless", "CONT", "ex_barrel_nameless")
    case("cont_unlocked", "CONT", "ex_barrel_ring", ref_subs=[sub("FLTV", i32(-1))])
    case("cont_key", "CONT", "ex_barrel_ring",
         ref_subs=[sub("FLTV", i32(0)), sub("KNAM", txt("ex_key_ramsaybe")), sub("TNAM", txt("ex_trap"))])
    case("cont_no_trapped", "CONT", "ex_barrel_ring",
         ref_subs=[sub("FLTV", i32(50)), sub("TNAM", txt("ex_trap"))], settings={"show_trapped": False})
    # Doors: the destination of a teleporting one, then the same lock and trap lines as a container.
    case("door_exit", "DOOR", "ex_door_office",
         ref_subs=[sub("DODT", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 90.0)),
                   sub("DNAM", txt("Seyda Neen, Census and Excise Warehouse"))])
    case("door_nameless_exit", "DOOR", "ex_door_nameless",
         ref_subs=[sub("DODT", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 90.0))])
    case("door_locked", "DOOR", "ex_door_office", ref_subs=[sub("FLTV", i32(20))])
    # Activators: the name and nothing else, and no label at all without a name.
    case("acti_lever", "ACTI", "ex_lever")
    case("acti_nameless", "ACTI", "ex_lever_nameless")
    # The people, the creatures and the statics.
    case("npc_fargoth", "NPC_", "ex_fargoth")
    case("crea_rat", "CREA", "ex_crea_rat")
    case("stat_vase", "STAT", "ex_vase_01")
    # The full help of the Ctrl+T of the HUD: the owner block of cellref.cpp and the script of the record.
    case("misc_full_help", "MISC", "ex_misc_wood_cup",
         ref_subs=[sub("ANAM", txt("Imperial Guard")), sub("CNAM", txt("Thieves Guild")),
                   sub("INDX", i32(3)), sub("BNAM", txt("ex_glob_daylight"))],
         settings={"full_help": True})
    case("misc_full_help_rank_zero", "MISC", "ex_misc_wood_cup",
         ref_subs=[sub("CNAM", txt("Thieves Guild")), sub("INDX", i32(0))], settings={"full_help": True})
    case("cont_full_help", "CONT", "ex_barrel_ring", ref_subs=[sub("ANAM", txt("Fargoth"))],
         settings={"full_help": True})

    return {
        "gmsts": [{"hex": data.hex()} for data in gmst_data],
        "records": [{"record": rec_type, "hex": data.hex()} for rec_type, data in record_data],
        "cases": cases,
    }


# The synthetic bitmap font of the UI text tests (runtime step 21): Data/MwBitmapFont.cpp reads the .fnt
# and the .tex written here, and the layout of the cases below is what fonts.py layout_text made.
FONT_SIZE = 16.0
FONT_TEX_NAME = "fixture_font_tex"
FONT_TEX_W = 256
FONT_TEX_H = 256
# Slots with an image: the printable ASCII of the sample strings, and a few of the upper half so the
# cp437 reading of the slots is tested too. Slot 32 (space) has none, as in the shipped fonts.
FONT_INK_SLOTS = tuple(range(33, 127)) + tuple(range(128, 134))
FONT_CASES = (
    {"name": "office", "text": "Seyda Neen, Census and Excise Office", "wrap": 0.0, "align": "left",
     "scale": 1},
    {"name": "office_x2", "text": "Seyda Neen, Census and Excise Office", "wrap": 0.0, "align": "left",
     "scale": 2},
    {"name": "office_wrap_left", "text": "Seyda Neen, Census and Excise Office", "wrap": 120.0,
     "align": "left", "scale": 1},
    {"name": "office_wrap_center", "text": "Seyda Neen, Census and Excise Office", "wrap": 120.0,
     "align": "center", "scale": 1},
    {"name": "office_wrap_right", "text": "Seyda Neen, Census and Excise Office", "wrap": 120.0,
     "align": "right", "scale": 1},
    {"name": "digits", "text": "Morrowind 0123456789 !?.,:;'", "wrap": 0.0, "align": "left", "scale": 1},
    # cp437 slots (e-acute is slot 130 here), a FALLBACK_CODES sign (em dash -> slot 45) and a code point
    # the font has no slot for (Cyrillic A -> the NotDefined marker of slot 63).
    {"name": "codes", "text": "\u00e9\u2014\u0410", "wrap": 0.0, "align": "left", "scale": 1},
    # A word wider than the box keeps its own line and overflows it.
    {"name": "long_word", "text": "immortal ink", "wrap": 20.0, "align": "left", "scale": 1},
    {"name": "empty", "text": "", "wrap": 0.0, "align": "left", "scale": 1},
    {"name": "two_rows", "text": "line one\nline two", "wrap": 0.0, "align": "left", "scale": 1},
    {"name": "two_rows_wrap", "text": "line one\nline two", "wrap": 40.0, "align": "center", "scale": 3},
)


def font_glyph_metrics(slot: int) -> dict:
    """The 14 floats of one slot. The corners are stored as fractions of the texture, and the rect they
    make is the grid cell of the slot, `advance` by `height` big; bottom_left.x and bottom_right are
    deliberately wrong, because the shipped fonts are and only three corners make the rect."""
    x = (slot % 16) * 16
    y = (slot // 16) * 16
    advance = 3 + slot % 7
    height = 10 + slot % 4
    ascent = 8 + slot % 3
    kerning = -1 if slot % 3 else 0
    return {"x": x, "y": y, "w": advance, "h": height, "ascent": ascent, "kerning": kerning,
            "advance": advance}


def font_fixture(out: Path) -> list[Path]:
    """Writes the .fnt, the .tex it names and the layout of FONT_CASES over them."""
    import fonts

    d = out / "font"
    d.mkdir(parents=True, exist_ok=True)
    written: list[Path] = []

    # The .tex: int width, int height, then RGBA with the ink in the alpha channel.
    pixels = bytearray(FONT_TEX_W * FONT_TEX_H * 4)
    for slot in FONT_INK_SLOTS:
        m = font_glyph_metrics(slot)
        for y in range(m["y"], m["y"] + m["h"]):
            for x in range(m["x"], m["x"] + m["w"]):
                at = (y * FONT_TEX_W + x) * 4
                pixels[at:at + 4] = b"\xff\xff\xff\xff"
    tex_path = d / f"{FONT_TEX_NAME}.tex"
    tex_path.write_bytes(struct.pack("<ii", FONT_TEX_W, FONT_TEX_H) + bytes(pixels))
    written.append(tex_path)

    # The .fnt: the header and 256 records of 14 floats.
    body = struct.pack("<fii", FONT_SIZE, 1, 1) + FONT_TEX_NAME.encode("latin-1") + b"\x00" * (
        fonts.NAME_BYTES - len(FONT_TEX_NAME))
    for slot in range(fonts.GLYPH_COUNT):
        if slot not in FONT_INK_SLOTS:
            # No image: the pen width of the space sits in kerning, as in the shipped fonts.
            kerning = 6 if slot == 32 else 0
            floats = [0.0] * 9 + [0.0, 0.0, 0.0, float(kerning), 0.0]
        else:
            m = font_glyph_metrics(slot)
            left, top = m["x"] / FONT_TEX_W, m["y"] / FONT_TEX_H
            right, bottom = (m["x"] + m["w"]) / FONT_TEX_W, (m["y"] + m["h"]) / FONT_TEX_H
            floats = [1.0, left, top, right, top, right + 3.0 / FONT_TEX_W, bottom, right + 7.0 / FONT_TEX_W,
                      bottom + 5.0 / FONT_TEX_H, float(m["advance"]), float(m["h"]), 0.0, float(m["kerning"]),
                      float(m["ascent"])]
        body += struct.pack(f"<{fonts.GLYPH_FLOATS}f", *floats)
    fnt_path = d / "fixture.fnt"
    assert len(body) == fonts.FNT_BYTES, len(body)
    fnt_path.write_bytes(body)
    written.append(fnt_path)

    # The layout of the cases, read back from the files by fonts.py itself.
    face = fonts.load_font(fnt_path)
    cases = [{"name": case["name"], **fonts.layout_text(face, case["text"], wrap=case["wrap"],
                                                        align=case["align"], scale=case["scale"])}
             for case in FONT_CASES]
    for case in cases:
        for key in ("font_size", "line_height", "width", "height", "text_width", "wrap"):
            case[key] = round(float(case[key]), 6)
        case["line_widths"] = [round(float(w), 6) for w in case["line_widths"]]
        for glyph in case["glyphs"]:
            for key in ("x", "y", "w", "h"):
                glyph[key] = round(float(glyph[key]), 6)

    # The slot map the C++ has to agree with: the code point of every slot, and the slot a code point
    # is drawn with (its own slot, a FALLBACK_CODES slot, or the NotDefined marker).
    table = fonts.code_table()
    written.append(_dump(d / "layout.json", {
        "font": "fixture",
        "texture": {"name": FONT_TEX_NAME, "width": FONT_TEX_W, "height": FONT_TEX_H},
        "size": FONT_SIZE,
        "slots": [{"slot": slot, "code": fonts.slot_code(slot)} for slot in range(fonts.GLYPH_COUNT)],
        "codes": sorted(table),
        "slot_for_code": {str(code): table[code][0] for code in sorted(table)},
        "not_defined_slot": fonts.NOT_DEFINED_SLOT,
        "cases": cases,
    }))
    return written


# --------------------------------------------------------------------------- the dialogue of the first scene

def _z(text: str) -> bytes:
    """The latin-1 NUL terminated string of a subrecord."""
    return text.encode("latin-1") + b"\x00"


def dial_record(rec_id: str, dial_type: int | None = None, deleted: bool = False):
    """A DIAL record: the NAME id and the one byte DATA type, or a DELE for a deleted topic."""
    subs = [("NAME", _z(rec_id))]
    if deleted:
        subs.append(("DELE", struct.pack("<I", 0)))
    elif dial_type is not None:
        subs.append(("DATA", bytes([dial_type])))
    return ("DIAL", 0, subs)

def info_record(rec_id: str, prev: str = "", next_: str = "", text: str = "", actor: str = "", race: str = "",
         cls: str = "", faction: str = "", cell: str = "", pc_faction: str = "", sound: str = "",
         script: str = "", disposition: int = 0, rank: int = -1, gender: int = -1, pc_rank: int = -1,
         unknown1: int = 0, unknown2: int = 0, conditions=(), quest: str = "", deleted: bool = False):
    """An INFO record: the chain, the 12 byte DATA, the speaker and player filters, the SCVR conditions with
    the INTV or FLTV value behind each of them, the NAME text, the BNAM result script and a quest flag."""
    subs = [("INAM", _z(rec_id))]
    if prev:
        subs.append(("PNAM", _z(prev)))
    if next_:
        subs.append(("NNAM", _z(next_)))
    subs.append(("DATA", struct.pack("<ii4b", unknown1, disposition, rank, gender, pc_rank, unknown2)))
    if actor:
        subs.append(("ONAM", _z(actor)))
    if race:
        subs.append(("RNAM", _z(race)))
    if cls:
        subs.append(("CNAM", _z(cls)))
    if faction:
        subs.append(("FNAM", _z(faction)))
    if cell:
        subs.append(("ANAM", _z(cell)))
    if pc_faction:
        subs.append(("DNAM", _z(pc_faction)))
    if sound:
        subs.append(("SNAM", _z(sound)))
    if text:
        subs.append(("NAME", _z(text)))
    for rule, kind, value in conditions:
        subs.append(("SCVR", _z(rule)))
        subs.append((kind, struct.pack("<i" if kind == "INTV" else "<f", value)))
    if script:
        subs.append(("BNAM", _z(script)))
    if quest:
        subs.append((quest, b""))
    if deleted:
        subs.append(("DELE", struct.pack("<I", 0)))
    return ("INFO", 0, subs)

def npc_record(rec_id: str, name: str, race: str, cls: str, faction: str = "", script: str = "", female: bool = False,
        level: int = 1, disposition: int = 0, reputation: int = 0, rank: int = 0, gold: int = 0,
        long_npdt: bool = False):
    """A NPC_ record: what testActor and the actor conditions ask about (loadnpc.cpp)."""
    subs = [("NAME", _z(rec_id)), ("FNAM", _z(name)), ("RNAM", _z(race)), ("CNAM", _z(cls))]
    if faction:
        subs.append(("ANAM", _z(faction)))
    if script:
        subs.append(("SCRI", _z(script)))
    if long_npdt:
        # 52 bytes: the attributes and the skills in front, the four numbers at 44, 45, 46 and the gold at 48.
        payload = bytearray(52)
        struct.pack_into("<h", payload, 0, level)
        payload[44], payload[45], payload[46] = disposition, reputation, rank
        struct.pack_into("<i", payload, 48, gold)
        subs.append(("NPDT", bytes(payload)))
    else:
        payload = bytearray(12)
        struct.pack_into("<h", payload, 0, level)
        payload[2], payload[3], payload[4] = disposition, reputation, rank
        struct.pack_into("<i", payload, 8, gold)
        subs.append(("NPDT", bytes(payload)))
    subs.append(("FLAG", struct.pack("<I", 0x0001 if female else 0x0000)))
    return ("NPC_", 0, subs)




def scpt_record(rec_id: str, source: str):
    """A SCPT record: the id of a script and its source (loadscpt.cpp). The locals it declares - the short, long
    and float lines of that source, which is what Compiler::DeclarationParser reads - are what the dialogue filter
    asks for with Function_Local and Function_NotLocal (ScriptManager::getLocals)."""
    return ("SCPT", 0, [("SCHD", _z(rec_id) + b"\x00" * 28 + b"\x00" * 20), ("SCTX", _z(source))])


def dialogue_records() -> tuple:
    """The records of the two ESMs of the dialogue fixture: (the base file, the plugin that adds to it).

    Synthetic DIAL, INFO and NPC_ records in the style of Morrowind.esm: greeting topics whose ids sort the way
    `Store<ESM::Dialogue>::setUp` sorts them, the ring topic of Fargoth with its choice and item conditions and
    its result scripts, the journal topic MS_FargothRing with its two indexes and its quest flags, INFOs that name
    a race, a class, a faction, the factionless marker FFFF, a cell, a PC faction with its rank, a sex and a rank,
    a deleted INFO, a topic a later record deletes, and the people the filter speaks to. The plugin adds an INFO to
    the ring topic and a topic of its own, which is what a store keyed by the lower-cased topic id has to merge.
    """
    def z(text: str) -> bytes:
        return text.encode("latin-1") + b"\x00"

    dial, info, npc = dial_record, info_record, npc_record

    base = [
        ("TES3", 0, [("HEDR", b"\x00" * 300)]),
        # A greeting topic, and the two INFOs of its chain. The lower-case id of the store and the id the store
        # sorts by are not the same thing, so one topic of the fixture is spelled in lower case on purpose.
        dial("greeting 0", 2),
        info("g0a", next_="g0b", text="Speak, if you have something to say.", sound="Greeting0"),
        info("g0b", prev="g0a", actor="fargoth", text="A fine day for walking, is it not?", disposition=10,
             conditions=[("01630", "INTV", 1)]),
        dial("Greeting 1", 2),
        # The town greeting with the global this filter cannot answer, and Fargoth's greeting of the first scene.
        info("g1a", next_="g1b", text="Who's there?", script="goodbye\r\nmoddisposition -5",
             conditions=[("02sX0Random100", "INTV", 0), ("0CsX0nolore", "INTV", 0)]),
        info("g1b", prev="g1a", next_="g1c", actor="fargoth", text="Good to meet another traveler.",
             conditions=[("04JX0MS_FargothRing", "INTV", 0)]),
        # An INFO that names the sex it does not want (filter.cpp rejects the speaker of the other one).
        info("g1c", prev="g1b", actor="svalk", text="Need something, outworlder?", gender=1,
             conditions=[("01440", "INTV", 1)]),
        dial("Greeting 5", 2),
        info("g5a", next_="g5b", text="The fog rolled in without warning.",
             conditions=[("04JX0MS_FargothRing", "INTV", 0)], unknown1=3),
        info("g5b", prev="g5a", next_="g5c", text="So the road brought you here again.", disposition=50),
        info("g5c", prev="g5b", actor="fargoth", text="I knew you'd come back.", disposition=30,
             conditions=[("01610", "INTV", 2), ("01030", "INTV", 0)]),
        # A greeting id that sorts between "Greeting 1" and "Greeting 5".
        dial("Greeting 10", 2),
        info("g10a", text="A greeting of the topic that sorts between the others.", disposition=20),
        # The ring topic of Fargoth: the choice of its first response decides which of the two follows.
        dial("ring", 0),
        info("ring1", next_="ring2", text="My ring is missing. Have you come across it?",
             script="Journal MS_FargothRing 10\r\nchoice \"No, sorry.\" 1 \"Yes, here take it.\" 2",
             conditions=[("01020", "INTV", 0)]),
        info("ring2", prev="ring1", next_="ring3", text="You found it!",
             conditions=[("01500", "INTV", 2), ("05IX2ring_keley", "INTV", 0)],
             script="Journal MS_FargothRing 100\r\nmoddisposition 5"),
        info("ring3", prev="ring2", text="You don't have it after all.",
             conditions=[("01500", "INTV", 2), ("05IX1ring_keley", "INTV", 0)], script="moddisposition -5"),
        info("ring4", prev="ring3", text="A response the CS deleted.", deleted=True),
        # The journal topic of the same quest: the DATA union holds the journal index here.
        dial("MS_FargothRing", 4),
        info("jr10", next_="jr100", disposition=10, text="A villager asked me to find a missing ring.", quest="QSTN"),
        info("jr100", prev="jr10", disposition=100, text="The ring is back with its owner.",
             quest="QSTF"),
        # A topic that names a race, a cell, and the factionless marker.
        dial("bitter coast region", 0),
        info("bc1", next_="bc2", race="Wood Elf", cell="Seyda Neen", text="The Bitter Coast is west of here.",
             conditions=[("0BLX0Gnisis", "INTV", 0), ("0ARX0Argonian", "INTV", 1)]),
        info("bc2", prev="bc1", faction="FFFF", text="The factionless answer.",
             conditions=[("08FX0Thieves Ref Guild", "INTV", 1), ("09CX0Thief", "INTV", 1)]),
        # A topic a later record deletes: the store keeps the topic and leaves it with no INFO.
        dial("gone topic", 0),
        info("gone1", text="An INFO of a topic a later record deletes."),
        dial("gone topic", deleted=True),
        # The other DIAL types.
        dial("voice", 1),
        info("voice1", text="Grunt.", actor="mudcrab"),
        dial("persuasion", 3),
        info("pers1", text="You seem friendly.", disposition=40,
             conditions=[("01470", "INTV", 0), ("01050", "INTV", 0)]),
        # A topic that names a class, a faction with its rank, a PC faction with its rank and a rank of its own.
        dial("class topic", 0),
        info("cls1", next_="cls2", cls="Commoner", pc_faction="Thieves Ref Guild", pc_rank=1, rank=2,
             text="Only a ranked commoner of the guild may hear this.",
             conditions=[("01460", "INTV", 1), ("01100", "INTV", 30), ("01110", "INTV", 10)]),
        info("cls2", prev="cls1", faction="Thieves Ref Guild", rank=2, text="Guild talk.",
             conditions=[("01000", "INTV", 0), ("01010", "INTV", 5), ("01060", "INTV", 5),
                         ("01380", "INTV", 0), ("01430", "INTV", 10), ("01450", "INTV", 1)]),
        # Every condition this filter leaves passing, and one rule with a tag that is not a function index.
        dial("odd topic", 0),
        info("odd1", text="A response of the script variables and the parts of the world.",
             conditions=[("03sX0nolore", "INTV", 0), ("02fX3Random100", "FLTV", 0.5),
                         ("01040", "INTV", 50), ("01990", "INTV", 0), ("01JX0", "INTV", 0)]),
        info("odd2", prev="odd1", text="Weather, deaths and the dead.",
             conditions=[("01590", "INTV", 3), ("06DX0nalcariil", "INTV", 1), ("07XX0svalk", "INTV", 1)]),
        # The people of the fixture.
        npc("fargoth", "Fargoth", "Wood Elf", "Commoner", level=2, disposition=50, reputation=0, gold=25),
        npc("svalk", "Svalk Anceano", "Imperial", "Thief", faction="Thieves Ref Guild", rank=3, level=6,
            disposition=20, reputation=4, script="svalk_topic", female=True),
        npc("seyda", "Sey Neen", "Dark Elf", "Merchant", faction="Thieves Ref Guild", rank=1, level=9,
            disposition=65, reputation=2, gold=900, long_npdt=True),
        # The script of Svalk: the locals its source declares are what Function_Local and Function_NotLocal look
        # for in the script of the actor (the SCPT record is the only place they are written).
        scpt_record("svalk_topic", "short nolore\r\nshort state\r\nfloat timer\r\nbegin svalk_topic\r\nend"),
        ("CREA", 0, [("NAME", z("mudcrab")), ("FNAM", z("Mudcrab")), ("MODL", z("r\\crab.nif")),
                     ("FLAG", struct.pack("<I", 0x0048))]),
    ]

    plugin = [
        # The plugin adds an INFO to the ring topic of the base file and a topic of its own. Its first record is a
        # DIAL, and readInfo gets merge=true for every INFO of this file, so ring5 - it has no PNAM - goes to the
        # front of the ring topic, which is what the joined file does not do.
        dial("ring", 0),
        info("ring5", text="A response the plugin adds.", actor="fargoth",
             conditions=[("01630", "INTV", 1)]),
        dial("seyda's news", 0),
        info("sn1", text="A topic only the plugin has.", cell="Seyda Neen"),
        npc("fargoth", "Fargoth", "Wood Elf", "Commoner", level=3, disposition=55, reputation=1, gold=30),
    ]
    return base, plugin


def dialogue_esm_files(out: Path) -> list:
    """The two ESMs of the dialogue fixture, and the same records joined into one file.

    Data/MwDialogue.cpp AddEsms reads the two files into one store, and tools/tes3tool/dialogue.py does the same
    with DialogueStore.from_esms: the INFOs of the first file keep the order of that file and the INFOs of the
    plugin are placed by the merge rules of readInfo, so the plugin's ring5 - it has no PNAM - comes to the front
    of the ring topic (loaddial.cpp 116-117). The joined file is one file, so readInfo gets merge=false for every
    record of it (esmstore.cpp:176 `esm.getIndex() != 0`) and its INFOs keep the order of the file: reading two
    files is not the same as reading them joined.
    """
    base, plugin = dialogue_records()
    esm_dir = out / "esm"
    esm_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for name, records in (("dialogue.esm", base), ("dialogue_plugin.esm", plugin),
                          ("dialogue_both.esm", base + plugin)):
        path = esm_dir / name
        esm_write.write_esm(path, records)
        written.append(path)
    return written


def dialogue_cases(esm_path: Path, plugin_path: Path, both_path: Path) -> dict:
    """The DIAL, INFO and NPC_ records of the fixture ESMs and what tools/tes3tool/dialogue.py makes of them.

    The rows are the parse of every record, the store of one file, of the two files read one after the other and
    of the same records joined into one file, and the filter: for every speaker, player and state the INFOs of
    every topic that pass `list_infos` (all of them and the first one), in permissive and in strict mode, and the
    greetings `startDialogue` would give. The conditions the filter cannot answer are counted by function, which
    is what Data/MwDialogue.cpp reports too.
    """
    def z(text: str) -> bytes:
        return text.encode("latin-1") + b"\x00"

    def raw(record) -> bytes:
        """The data of one fixture record, as the "hex" field of its row."""
        return b"".join(_sub(sub_type, payload) for sub_type, payload in record[2])

    def condition_row(condition: dict) -> dict:
        return {"rule": condition["rule"], "unknown": condition["unknown"], "type": condition["type"],
                "tag": condition["tag"], "compare": condition["compare"], "name": condition["name"],
                "function": condition["function"], "index": condition["index"], "argument": condition["argument"],
                "select_type": condition["select_type"], "value_type": condition["value_type"],
                "value": condition["value"]}

    def info_row(rec: dict) -> dict:
        row = dialogue.info_row(rec)
        row["deleted"] = rec["deleted"]
        row["unknown1"] = rec["unknown1"]
        row["unknown2"] = rec["unknown2"]
        row["conditions"] = [condition_row(c) for c in rec["conditions"]]
        return row

    def store_row(store: dialogue.DialogueStore) -> dict:
        return {"order": store.order, "counts": dict(sorted(store.counts.items())),
                "topics": [{"key": key, "id": store.dialogues[key]["id"], "type": store.dialogues[key]["type"],
                            "type_name": store.dialogues[key]["type_name"],
                            "deleted": store.dialogues[key]["deleted"],
                            "infos": [info_row(info) for info in store.dialogues[key]["infos"]]}
                           for key in store.order]}

    base, plugin = dialogue_records()
    dial_rows = [{"hex": raw(rec).hex(), **dialogue.parse_dialogue(raw(rec))} for rec in base + plugin
                 if rec[0] == "DIAL"]
    info_rows = [{"hex": raw(rec).hex(), **info_row(dialogue.parse_info(raw(rec)))} for rec in base + plugin
                 if rec[0] == "INFO"]
    npc_rows = [{"hex": raw(rec).hex(), **dialogue.parse_npc_brief(raw(rec))} for rec in base + plugin
                if rec[0] == "NPC_"]

    store = dialogue.DialogueStore.from_esm(esm_path)
    # The two files of one load order: readInfo gets merge=false for the first of them and merge=true for the
    # plugin, which is esmstore.cpp:176 `esm.getIndex() != 0`.
    merged = dialogue.DialogueStore.from_esms([esm_path, plugin_path])
    # The same records joined into one file: one file, so merge=false for every INFO and the order of the file.
    both = dialogue.DialogueStore.from_esm(both_path)

    # The speakers: a person of the fixture, built from its NPC_ record the way Speaker.from_npc does, and a
    # creature, which is what isNpcOnly and the "no actor" rule of testActor are about.
    speakers = []
    for rec_id, cell, disposition in (("fargoth", "Seyda Neen, Census Office", -1),
                                      ("svalk", "Seyda Neen, Census & Excise Office", -1),
                                      ("seyda", "Gnisis, the Block", 15)):
        brief = next(row for row in npc_rows if row["id"] == rec_id)
        speaker = dialogue.Speaker.from_npc(brief, cell=cell,
                                            disposition=None if disposition < 0 else disposition)
        speakers.append({"key": rec_id, "cell": cell, "disposition": disposition,
                         "npc_hex": next(row["hex"] for row in npc_rows if row["id"] == rec_id),
                         "speaker": vars(speaker)})
    creature = dialogue.Speaker(rec_id="mudcrab", race="Crab", class_name="", faction="", rank=-1,
                                cell="Seyda Neen, Census Office", disposition=30, level=3, is_npc=False)
    speakers.append({"key": "mudcrab", "cell": creature.cell, "disposition": -1, "npc_hex": "",
                     "speaker": vars(creature)})

    # The players: the fixed character of the first scene, a guild member with a journal and an inventory, and a
    # Nord of another cell.
    players = [
        {"key": "first_scene",
         "player": vars(dialogue.Player(race="Dark Elf", class_name="Sorcerer", female=False,
                                        cell="Seyda Neen, Census Office", level=1))},
        {"key": "thief",
         "player": vars(dialogue.Player(race="Dark Elf", class_name="Thief", female=True,
                                        cell="Seyda Neen, Census & Excise Office", level=8,
                                        faction_ranks={"thieves ref guild": 2}, journal={"ms_fargothring": 100},
                                        items={"ring_keley": 1}, deaths={"nalcariil": 1}, reputation=3,
                                        crime_level=5, attributes={0: 40}, skills={0: 15}))},
        {"key": "north",
         "player": vars(dialogue.Player(race="Nord", class_name="Warrior", female=False, cell="Gnisis, the Block",
                                        level=12, faction_ranks={"thieves ref guild": 0}, reputation=7))},
    ]
    # The states of the filter. The globals and the locals are given in every one of them: the world of OpenMW
    # always knows the GLOB records of the load order and the script of the actor, and a State that knows them
    # answers Function_Global, Function_Local and Function_NotLocal (runtime step 23 portion 3). "svalk_topic"
    # is the script of the fixture, and its SCPT record declares those three locals.
    svalk_locals = {"nolore": "s", "state": "s", "timer": "f"}
    states = [
        {"key": "plain", "state": vars(dialogue.State(globals={}, local_types=svalk_locals))},
        {"key": "choice2", "state": vars(dialogue.State(choice=2, talked_to_pc=True, exterior=False, weather=3,
                                                       globals={"random100": 42, "day": 3},
                                                       local_types=svalk_locals, locals={"nolore": 1}))},
        {"key": "storm", "state": vars(dialogue.State(choice=1, talked_to_pc=True, exterior=True, weather=4,
                                                     globals={"random100": 7}, local_types=svalk_locals))},
    ]

    def topic_case(topic: dict, speaker, player, state) -> dict:
        out = {"topic": topic["id"]}
        for strict in (False, True):
            infos, skipped = dialogue.list_infos(topic, speaker, player, state, strict=strict)
            out["all" if not strict else "all_strict"] = [info["id"] for info in infos]
            out["unsupported" if not strict else "unsupported_strict"] = dict(sorted(skipped.items()))
            first = dialogue.search(topic, speaker, player, state, strict=strict)
            out["first" if not strict else "first_strict"] = first["id"] if first else ""
        return out

    def greeting_rows(store_: dialogue.DialogueStore, speaker, player, state, strict: bool) -> tuple:
        found, skipped = dialogue.greetings(store_, speaker, player, state, search_all=True, strict=strict)
        first, _ = dialogue.greetings(store_, speaker, player, state, search_all=False, strict=strict)
        return ([[topic_id, info["id"]] for topic_id, info in found],
                [first[0][0], first[0][1]["id"]] if first else [],
                dict(sorted(skipped.items())))

    cases = []
    for speaker_row in speakers:
        speaker = dialogue.Speaker(**speaker_row["speaker"])
        for player_row in players:
            player = dialogue.Player(**player_row["player"])
            for state_row in states:
                state = dialogue.State(**state_row["state"])
                name = f"{speaker_row['key']}/{player_row['key']}/{state_row['key']}"
                found = greeting_rows(store, speaker, player, state, False)
                found_strict = greeting_rows(store, speaker, player, state, True)
                merged_row = greeting_rows(merged, speaker, player, state, False)
                cases.append({
                    "name": name,
                    "speaker": speaker_row["key"], "player": player_row["key"], "state": state_row["key"],
                    "topics": [topic_case(store.dialogues[key], speaker, player, state) for key in store.order],
                    "greetings": {"all": found[0], "first": found[1], "unsupported": found[2],
                                  "all_strict": found_strict[0], "first_strict": found_strict[1],
                                  "unsupported_strict": found_strict[2]},
                    "merged_greetings": {"all": merged_row[0], "unsupported": merged_row[2]},
                })

    return {
        "dial_types": {str(key): value for key, value in dialogue.DIAL_TYPE_NAMES.items()},
        "greeting_topic": dialogue.GREETING_PREFIX,
        "compares": dialogue.COMPARE_NAMES,
        "functions": {str(key): value for key, value in dialogue.FUNCTION_NAMES.items()},
        "type_functions": dialogue.SELECT_TYPE_FUNCTIONS,
        "select_types": {"integer": sorted(dialogue.SELECT_TYPE_INTEGER),
                         "numeric": sorted(dialogue.SELECT_TYPE_NUMERIC),
                         "boolean": sorted(dialogue.SELECT_TYPE_BOOLEAN),
                         "inverted": sorted(dialogue.SELECT_TYPE_INVERTED)},
        "unsupported": sorted(dialogue.UNSUPPORTED_FUNCTIONS),
        "npc_only": sorted(dialogue.NPC_ONLY_FUNCTIONS),
        "factionless": dialogue.FACTIONLESS_ID,
        "rules": [dialogue.parse_select_rule(rule)
                  for rule in ("01060", "04JX0MS_FargothRing", "05IX2ring_keley", "02sX0Random100",
                               "01JX0", "01990", "0106", "01110", "01640", "01700", "01510", "01100")],
        "dialogues": dial_rows,
        "infos": info_rows,
        "npcs": npc_rows,
        "esm": "esm/dialogue.esm",
        "esm_plugin": "esm/dialogue_plugin.esm",
        "esm_both": "esm/dialogue_both.esm",
        "store": store_row(store),
        "store_merged": store_row(merged),
        "store_both": store_row(both),
        "speakers": speakers,
        "players": players,
        "states": states,
        "cases": cases,
    }


# --------------------------------------------------------------------------- the conversation of the first scene

# Synthetic greeting for the dialogue session and topic-link fixtures.
SESSION_GREETING = "My silver ring is missing. Could you help me find it?"
SESSION_ACTOR = "fargoth"
SESSION_CELL = "Seyda Neen, Census Office"
# The fixed character of the first scene, the same one config/player.json describes.
SESSION_PLAYER = {"name": "Terun Marbrus", "race": "Dark Elf", "female": False, "class": "Battlemage", "level": 1,
                  "factions": []}


def dialogue_session_records() -> list:
    """The records the conversation with Fargoth needs on top of the dialogue fixture.

    A plugin of the same load order, so readInfo gets merge=true for every INFO of it: its greeting goes to the
    front of the "Greeting 1" topic of the base file (no PNAM, loaddial.cpp:116-117), and its three INFOs of the
    ring topic go to the front of that topic too, chained by their PNAM. The two answers of choice 2 come before
    the answer that asks, which is how the chain of the ring topic of Morrowind.esm is ordered: Filter::search
    walks the chain and rejects every INFO with a Function_Choice condition while no choice was made, so the
    answer with the Choice is the one it finds first, and the answer of choice 2 is the one it finds after.
    """
    dial, info = dial_record, info_record
    return [
        # The greeting of the first scene, with the AddTopic of the region the player can ask about next.
        dial("Greeting 1", 2),
        info("sg1", actor=SESSION_ACTOR, text=SESSION_GREETING, script='AddTopic "bitter coast region"',
             conditions=[("04JX0MS_FargothRing", "INTV", 0)]),
        # The ring topic: the two answers of choice 2, then the answer that asks and offers the Choice.
        dial("ring", 0),
        info("sr1", next_="sr2", actor=SESSION_ACTOR, text="You found it! Thank you, %PCName.",
             conditions=[("01500", "INTV", 2), ("05IX2ring_keley", "INTV", 0)], script="moddisposition 5"),
        info("sr2", prev="sr1", next_="sr3", actor=SESSION_ACTOR, text="You don't have my ring, %PCName.",
             conditions=[("01500", "INTV", 2), ("05IX0ring_keley", "INTV", 0)], script="moddisposition -5"),
        info("sr3", prev="sr2", actor=SESSION_ACTOR, text="My ring is missing. Have you come across it, %PCName?",
             script="Journal MS_FargothRing 10\r\nchoice \"No, sorry.\" 1 \"Yes, here take it.\" 2"),
    ]


def dialogue_session_esm_files(out: Path) -> list:
    """The plugin ESM of the conversation, next to the two ESMs of the dialogue fixture."""
    esm_dir = out / "esm"
    esm_dir.mkdir(parents=True, exist_ok=True)
    path = esm_dir / "dialogue_session.esm"
    esm_write.write_esm(path, [("TES3", 0, [("HEDR", b"\x00" * 300)])] + dialogue_session_records())
    return [path]


def scan_script_line(line: str) -> list:
    """The words of one line of a result script the way the scanner of OpenMW cuts them.

    White space and the comma separate words, and a `"quoted string"` is one word of its own; an unterminated
    quote takes the rest of the line. A semicolon outside a string starts a comment to the end of the line
    (scanner.cpp).
    """
    words = []
    index = 0
    while index < len(line):
        ch = line[index]
        if ch.isspace() or ch == ",":
            index += 1
            continue
        if ch == ";":
            return words
        if ch == "\"":
            end = line.find("\"", index + 1)
            if end < 0:
                words.append(line[index + 1:])
                return words
            words.append(line[index + 1:end])
            index = end + 1
            continue
        end = index
        while end < len(line) and not line[end].isspace() and line[end] not in ",;":
            end += 1
        words.append(line[index:end])
        index = end
    return words


def read_result_script(script: str) -> dict:
    """The three dialogue instructions of a result script, line by line.

    `Choice "text" n ["text" n ...]` gives the buttons, `Goodbye` ends the conversation, `AddTopic "topic"` makes
    a topic known; a trailing text without a number gets 1, as OpChoice of the interpreter does. Every other
    line is left to stage 5 and reported as it was written.
    """
    out = {"choices": [], "add_topics": [], "goodbye": False, "not_done": []}
    for line in script.replace("\r\n", "\n").replace("\r", "\n").split("\n"):
        words = scan_script_line(line)
        if not words:
            continue
        name = words[0].lower()
        rest = words[1:]
        if name == "choice":
            index = 0
            while index < len(rest):
                text = rest[index]
                number = 1
                if index + 1 < len(rest) and rest[index + 1].isdigit():
                    number = int(rest[index + 1])
                    index += 2
                else:
                    index += 1
                out["choices"].append({"text": text, "number": number})
        elif name == "goodbye":
            out["goodbye"] = True
        elif name == "addtopic":
            if rest:
                out["add_topics"].append(rest[0])
        else:
            out["not_done"].append(line)
    return out


def dialogue_session_cases(esm_path: Path, session_path: Path) -> dict:
    """The conversation with Fargoth, step by step, as dialogue.py and hypertext.py give it.

    The store is the load order of the fixture: the dialogue ESM of the first scene and the plugin that adds the
    greeting and the ring topic of the scene. The steps are the four things the player can do - open the
    conversation, ask a topic, answer a Choice, say goodbye - and every step records what the window shows after
    it: the history entry the NPC added, the topics of the list, the buttons of a Choice and the lines of the
    result script this reader leaves to stage 5. Tests/MwDialogueSessionTest.cpp drives World/MwDialogueSession
    through IMwDialogueController and compares it with these rows.
    """
    store = dialogue.DialogueStore.from_esms([esm_path, session_path])
    brief = dialogue.read_npc_brief([esm_path, session_path], SESSION_ACTOR)
    speaker = dialogue.Speaker.from_npc(brief, cell=SESSION_CELL)
    player = dialogue.first_scene_player(cell=SESSION_CELL)
    state = dialogue.State()

    all_topics = hypertext.store_keyword_search(store)
    actor_known = hypertext.actor_known_topics(store, speaker, player, state)

    variables = hypertext.TextVariables(
        pcname=SESSION_PLAYER["name"], pcrace=SESSION_PLAYER["race"], pcclass=SESSION_PLAYER["class"],
        cell=SESSION_CELL, name=brief["name"], race=brief["race"], class_name=brief["class"])

    known: set = set()

    def ci_cmp(left: str, right: str) -> int:
        if hypertext.ci_less(left, right):
            return -1
        return 1 if hypertext.ci_less(right, left) else 0

    def available() -> list:
        """DialogueManager::getAvailableTopics: what this actor answers and the player knows, ciLess sorted."""
        return sorted((actor_known[key] for key in actor_known if key in known), key=cmp_to_key(ci_cmp))

    def learn(text: str) -> list:
        """DialogueManager::addTopicsFromText over the raw text of a reply."""
        learnt = []
        for topic_id in hypertext.topic_ids_from_text(text, all_topics):
            if topic_id in actor_known and topic_id not in known:
                known.add(topic_id)
                learnt.append(actor_known[topic_id])
        return learnt

    def runs(text: str) -> list:
        return [{"text": run.text, "kind": run.kind, "topic": run.topic}
                for run in hypertext.dialogue_runs(text, available())]

    def entry(kind: str, text: str) -> dict:
        return {"kind": kind, "text": text, "substituted": hypertext.fix_defines(text, variables),
                "runs": runs(hypertext.fix_defines(text, variables))}

    steps = []

    def record(action: dict, notes: dict, learnt: list) -> None:
        action.update({"topics": available(), "learnt": learnt, "notes": notes,
                       "choices": [{"text": c["text"], "number": c["number"]} for c in notes["choices"]]})
        steps.append(action)

    # startDialogue: the greeting, its result script, and the topics its text mentions.
    found, _skipped = dialogue.greetings(store, speaker, player, state, search_all=False, strict=True)
    greeting_topic, greeting = found[0]
    notes = read_result_script(greeting["result_script"])
    for topic in notes["add_topics"]:
        known.add(hypertext.lower_case(topic))
    learnt = learn(greeting["text"])
    record({"action": "start", "npc": brief["name"], "disposition": speaker.disposition,
            "greeting_topic": greeting_topic, "greeting_info": greeting["id"],
            "entry": entry("Greeting", greeting["text"])}, notes, learnt)

    def ask(topic: str) -> None:
        """keywordSelected and executeTopic: the title, the answer, its script and the topics it mentions."""
        dialogue_topic = store.topic(topic)
        info_ = dialogue.search(dialogue_topic, speaker, player, state, strict=True)
        step = {"action": "ask", "topic": topic, "title": dialogue_topic["id"],
                # The heading of the topic is the id of the topic and nothing else: the window draws it as a
                # title, so no keyword of it is turned into a link.
                "heading": {"kind": "Topic", "text": dialogue_topic["id"], "substituted": dialogue_topic["id"],
                            "runs": [{"text": dialogue_topic["id"], "kind": "plain", "topic": None}]}}
        if info_ is None:
            record(step, read_result_script(""), [])
            return
        step["info"] = info_["id"]
        step["entry"] = entry("Answer", info_["text"])
        notes = read_result_script(info_["result_script"])
        for added in notes["add_topics"]:
            known.add(hypertext.lower_case(added))
        if notes["goodbye"]:
            step["goodbye"] = True
        learnt = learn(info_["text"])
        record(step, notes, learnt)

    ask("bitter coast region")
    ask("ring")

    # questionAnswered: the INFO of the ring topic whose Function_Choice is 2, the one for a player who does not
    # have the ring.
    state.choice = 2
    ring = store.topic("ring")
    info_ = dialogue.search(ring, speaker, player, state, strict=True)
    state.choice = -1
    notes = read_result_script(info_["result_script"])
    learnt = learn(info_["text"])
    record({"action": "choose", "number": 2, "topic": ring["id"], "info": info_["id"],
            "entry": entry("Choice", info_["text"])}, notes, learnt)

    steps.append({"action": "goodbye", "topics": available(), "choices": [], "learnt": [],
                  "notes": read_result_script("")})

    return {
        "esm": "esm/dialogue.esm",
        "esm_session": "esm/dialogue_session.esm",
        "actor": SESSION_ACTOR,
        "cell": SESSION_CELL,
        "npc": {key: brief[key] for key in ("id", "name", "race", "class", "faction", "level", "disposition")},
        "player": SESSION_PLAYER,
        "variables": {name: variables.value(name) for name in hypertext.variable_names()},
        "actor_topics": sorted(actor_known.values(), key=cmp_to_key(ci_cmp)),
        "steps": steps,
        "greeting_text": SESSION_GREETING,
    }


# --------------------------------------------------------------------------- the topic links of a text

HYPERTEXT_GREETING_INFO = "31191105114705102"
HYPERTEXT_GREETING = SESSION_GREETING
HYPERTEXT_JOURNAL = {10: "A villager has lost a ring and asked me to look for it.", 100: "I returned the ring to its owner."}


def hypertext_cases() -> dict:
    """The plain runs and the topic links of a reply and of a journal entry (roadmap stages 4 and 6).

    The synthetic cases of tests/test_hypertext.py over the KeywordSearch of keywordsearch.hpp (seed, the
    containsKeyword walk, the longest-match and overlap rules of highlightKeywords), the @...# markup loop of
    mwgui/dialogue.cpp and mwgui/journalviewmodel.cpp, the runs of the dialogue and the journal window, and the
    text variables of components/interpreter/defines.cpp - plus the first scene of Morrowind.esm: the greeting
    the filter of dialogue.py picks first for Fargoth and the two MS_FargothRing journal entries, split the way
    hypertext.py splits them. Data/MwHypertext.cpp is compared with this in Tests/MwHypertextTest.cpp.
    """

    def search_case(name: str, seed, text: str, contains=()) -> dict:
        """One KeywordSearch: the keywords seeded in the order given, then one text and one containsKeyword."""
        search_ = hypertext.KeywordSearch()
        error = ""
        for keyword, value in seed:
            try:
                search_.seed(keyword, value)
            except hypertext.KeywordError as exc:
                error = str(exc)
                break
        return {
            "name": name,
            "seed": [[keyword, value] for keyword, value in seed],
            "text": text,
            "error": error,
            "matches": [{"begin": m.begin, "end": m.end, "text": text[m.begin:m.end], "value": m.value}
                        for m in search_.highlight(text)],
            "contains": [{"keyword": keyword, "found": found, "value": value}
                         for keyword, (found, value) in ((k, search_.contains_keyword(k)) for k in contains)],
        }

    def lower(keyword: str) -> list:
        """A keyword seeded the way the store seeds its ids: the lower-cased id, and itself as the value."""
        key = hypertext.lower_case(keyword)
        return [key, key]

    def markup_case(text: str) -> dict:
        stripped, spans = hypertext.strip_topic_markup(text)
        return {"text": text, "stripped": stripped,
                "spans": [{"display": s.display, "begin": s.begin, "end": s.end, "topic": s.topic}
                          for s in spans]}

    def runs(text) -> list:
        return [{"text": run.text, "kind": run.kind, "topic": run.topic} for run in text]

    def runs_case(name: str, text: str, topics, translation: bool, journal: bool = False) -> dict:
        split = (hypertext.journal_runs if journal else hypertext.dialogue_runs)(text, topics,
                                                                                has_translation=translation)
        return {"name": name, "text": text, "topics": list(topics), "translation": translation,
                "journal": journal, "runs": runs(split)}

    default_values = {name: hypertext.DEFAULT_VARIABLES.value(name) for name in hypertext.variable_names()}

    def defines_case(name: str, text: str, dialogue_text: bool = True, values: dict | None = None,
                     globals_: dict | None = None) -> dict:
        """One fixDefinesReal: the text, the sample values (null is the getter that throws) and the globals.

        `values` names the names of the if-chain, an action binding among them; the fixture always carries the
        full map, so the C++ starts from the same values the Python case used.
        """
        merged = None if values is None else {**default_values, **values}
        if values is not None:
            # TextVariables keeps one value for the two spellings of the next rank; the map of the fixture is
            # keyed by the names of the if-chain, so both spellings get it.
            merged["nextpcrank"] = merged["pcnextrank"] = values.get("nextpcrank", values.get("pcnextrank"))
        variables = None
        if values is not None:
            actions = {key: value for key, value in values.items() if key.startswith("action")}
            rest = {("class_name" if key == "class" else key): value
                    for key, value in values.items() if not key.startswith("action")}
            variables = hypertext.TextVariables(**rest, actions=actions or None)
        return {"name": name, "text": text, "dialogue": dialogue_text, "globals": globals_ or {},
                "values": merged,
                "out": hypertext.fix_defines(text, variables, dialogue_text=dialogue_text, globals_=globals_)}

    pseudo = hypertext.PSEUDO_ASTERISK
    searches = [
        search_case("a topic is found wherever it appears", [lower("ring")], "my ring.",
                    ["ring", "RING", "rin", "rings", ""]),
        search_case("the longer topic wins an overlap", [lower(k) for k in sorted(["door", "door handle"])],
                    "open the door handle"),
        search_case("the longer topic wins even when it starts later",
                    [lower(k) for k in sorted(["ate", "gate"])], "the gate"),
        search_case("a topic inside a word is a match too", [lower("ring")], "wringing"),
        search_case("the compare ignores case, but only for A-Z", [["Ring", "Ring"]], "a RING and a ring"),
        search_case("toLower leaves anything outside A-Z alone", [["\u00e9lf", "\u00e9lf"]], "an \u00c9lf"),
        search_case("a keyword that is a prefix of another is still found",
                    [lower(k) for k in sorted(["argonian", "argonians"])],
                    "the argonian and the argonians", ["Argonian", "Argonians", "argonian", "argoni"]),
        search_case("seeding the same keyword twice throws", [["ring", "ring"], ["ring", "ring"]], "ring"),
        search_case("normalized duplicate keeps the first value and matches at the end",
                    [["x", "first"], ["X", "second"]], "before x", ["X", "x"]),
        search_case("the store search holds every dialogue id lower-cased",
                    [lower(k) for k in sorted(["Bitter Coast region", "ring"])],
                    "my RING and the Bitter Coast region", ["ring", "Ring", "bitter coast region"]),
    ]

    markup = [markup_case(text) for text in (
        "take @ring# please",
        "@ring" + pseudo + "#",
        "@ring" + pseudo + pseudo + "#",
        "@a*b#",
        "a @b c",
        "a#b@c#",
        "@a#@b#",
        "@a@b# tail#",
        "no markup here",
    )]

    dialog_runs = [
        runs_case("links only the offered topics", "my ring and my sword", ["ring"], False),
        runs_case("the link keeps the case the topic was offered with", "my RING", ["Ring"], False),
        runs_case("nothing to link is one plain run", "hello there", ["ring"], False),
        runs_case("the markup goes away even when the topic is not offered", "take @secret# please", ["ring"],
                  False),
        runs_case("the text of a span is searched for topics again", "take @my ring# please", ["ring"], False),
        runs_case("an explicit span is a link only with a translation", "take @ring# please", ["ring"], True),
        runs_case("an explicit span of an unoffered topic is no link", "take @secret# please", ["ring"], True),
        runs_case("the pseudo asterisks of a span go away", "@ring" + pseudo + pseudo + "#", ["ring**"], True),
        runs_case("a starred span of a plain topic is searched as text", "@ring" + pseudo + "#", ["ring"], True),
        runs_case("the topics of the first scene", hypertext.fix_defines(HYPERTEXT_GREETING), ["ring"], False),
    ]
    journal_runs = [
        runs_case("a logged topic found in the markup", "found @Ring# today", ["ring"], True, journal=True),
        runs_case("markup that names no logged topic stays text", "found @secret# today", ["ring"], True,
                  journal=True),
        runs_case("a logged topic found in the text", "I want my ring back", ["ring"], False, journal=True),
    ]

    defines = [
        defines_case("the player variables", "Hello %PCName"),
        defines_case("race and cell", "%PCRace from %Cell"),
        defines_case("the bounty", "%PcCrimeLevel gold"),
        defines_case("the actor variables in a reply", "%name the %race %class"),
        defines_case("outside a reply the actor variables name the player", "%name the %race %class",
                     dialogue_text=False),
        defines_case("outside a reply the ranks name nothing", "rank %Rank and %PCRank", dialogue_text=False),
        defines_case("a getter that throws drops the name", "rank %Rank of %PCRank here"),
        defines_case("an unknown variable stays in the text", "100% done"),
        defines_case("an unknown name stays in the text", "%foo bar"),
        defines_case("a variable name matches by prefix", "%racecar"),
        defines_case("the longer name wins", "%NextPcRank %PcRank %PcRanks",
                     values={"pcrank": "Initiate", "pcnextrank": "Adept"}),
        defines_case("a double percent is not a variable", "%%pcname"),
        defines_case("a caret escapes a variable too", "^pcname"),
        defines_case("a global name is matched against the lower-cased text", "%myglob here",
                     globals_={"myglob": "42"}),
        defines_case("a global with a capital does not match", "%MyGlob here", globals_={"MyGlob": "42"}),
        defines_case("a builtin wins over a global of the same name", "%cell", globals_={"cell": "elsewhere"}),
        defines_case("an action binding", "%ActionJump and %ActionRestMenu",
                     values={"actionjump": "W", "actionrestmenu": "R"}),
    ]

    known_topics = ["ring"]  # what a fresh player knows after the greetings of Fargoth (hypertext.first_scene)
    greeting = hypertext.fix_defines(HYPERTEXT_GREETING)
    scene = {
        "actor": "fargoth",
        "greeting_topic": "Greeting 5",
        "greeting_info": HYPERTEXT_GREETING_INFO,
        "greeting_text": HYPERTEXT_GREETING,
        "greeting_substituted": greeting,
        "actor_topics": ["Bitter Coast region", "ring"],
        "known_topics": known_topics,
        "greeting_runs": runs(hypertext.dialogue_runs(greeting, known_topics)),
        "journal_topic": "MS_FargothRing",
        "entries": [{"info": "", "index": index, "text": text,
                     "runs_no_logged_topic": runs(hypertext.journal_runs(text, [])),
                     "runs_known_topics": runs(hypertext.journal_runs(text, known_topics))}
                    for index, text in sorted(HYPERTEXT_JOURNAL.items())],
    }
    scene["entries"][0]["info"] = "107293085298027187"
    scene["entries"][1]["info"] = "28408258022762328016"

    return {
        "pseudo_asterisk": ord(pseudo),
        "variable_names": list(hypertext.variable_names()),
        "default_values": default_values,
        "searches": searches,
        "markup": markup,
        "runs": dialog_runs + journal_runs,
        "defines": defines,
        "scene": scene,
    }


def generate(out: Path = OUT) -> list[Path]:
    out = Path(out)
    # The ESMs of the dialogue fixture: Data/MwDialogue.cpp reads the two files one after the
    # other, tools/tes3tool/dialogue.py reads the same records joined into one file.
    dialogue_esms = dialogue_esm_files(out)
    session_esm = dialogue_session_esm_files(out)
    written = [
        _dump(out / "coords.json", coords_cases()),
        _dump(out / "scene_rules.json", scene_rule_cases()),
        _dump(out / "textures.json", texture_cases()),
        _dump(out / "materials.json", material_cases()),
        _dump(out / "lights.json", light_cases()),
        _dump(out / "walk.json", walk_cases()),
        _dump(out / "fallback.json", fallback_cases()),
        _dump(out / "esm_weather.json", esm_weather_cases()),
        _dump(out / "weather.json", weather_cases()),
        _dump(out / "sky_rules.json", sky_rule_cases()),
        _dump(out / "esm_sounds.json", esm_sound_cases()),
        _dump(out / "wav.json", wav_cases()),
        _dump(out / "sound_rules.json", sound_rule_cases()),
        _dump(out / "esm_actors.json", esm_actor_cases()),
        _dump(out / "bodies.json", bodies_cases()),
        _dump(out / "npc_rules.json", npc_rules_cases()),
        # Runtime step 19: what an NPC puts on and what it draws (inventorystore.cpp, npcanimation.cpp).
        _dump(out / "equipment.json", equipment_cases()),
        _dump(out / "leveled_creatures.json", leveled_creature_cases()),
        # Runtime step 19: the leveled item lists of an NPC inventory (levelledlist.hpp, loadlevlist.hpp).
        _dump(out / "leveled_items.json", leveled_item_cases()),
        # Roadmap stage 3: the item, container and cell reference records (loadmisc.hpp .. loadcont.hpp,
        # cellref.cpp) and the contents of a container rolled by the leveled rule (Data/MwItems.h).
        _dump(out / "items.json", items_cases()),
        # Runtime step 22: the lines of the look label and of the item tooltip (tooltips.py over the classes of
        # mwclass), the GMST records the #{sName} tokens resolve from, and the reference of each case.
        _dump(out / "tooltips.json", tooltip_cases()),
        # Roadmap stage 4: the DIAL and INFO records and the speaker filter of OpenMW 0.48 (loaddial.cpp,
        # loadinfo.cpp, filter.cpp, selectwrapper.cpp) over the synthetic records of esm/dialogue.esm.
        _dump(out / "dialogue.json", dialogue_cases(*dialogue_esms)),
        # Runtime step 23 portion 1: the conversation with Fargoth of the first scene - the
        # greeting, the topics, the answer with its Choice and the answer of choice 2 (World/
        # MwDialogueSession.cpp, dialoguemanagerimp.cpp).
        _dump(out / "dialogue_session.json", dialogue_session_cases(dialogue_esms[0], session_esm[0])),
        _dump(out / "skinning.json", skinning_cases()),
        _dump(out / "actor_boxes.json", actor_box_cases()),
        # Runtime step 17: the keys of a KF, its groups and the pose of a bone at a time (Data/MwAnim.cpp).
        _dump(out / "anim.json", anim_cases()),
        # Roadmap stages 4 and 6: the keyword search, the @...# markup, the runs of a reply and of a journal
        # entry and the text variables (Data/MwHypertext.h/.cpp, keywordsearch.hpp, dialogue.cpp,
        # journalviewmodel.cpp and components/interpreter/defines.cpp).
        _dump(out / "hypertext.json", hypertext_cases()),
        # What mw.verify_weather writes: the C++ dump must equal the Python one on the settings of the repository.
        _dump(out / "weather_dump.json", weather_dump.dump(fallback.load(ROOT / "config" / "fallback.cfg"))),
    ]
    # Runtime step 21: the bitmap font of the interface and the layout of the text widget (Data/MwBitmapFont).
    written += font_fixture(out)
    written += dialogue_esms
    written += session_esm
    out.mkdir(parents=True, exist_ok=True)
    anim_dir = out / "anim"
    anim_dir.mkdir(parents=True, exist_ok=True)
    anim_kf = anim_dir / "keys.kf"
    bones, text_keys = anim_fixture()
    anim_kf.write_bytes(kf_bytes(bones, text_keys))
    written.append(anim_kf)
    # es3, the reader behind the reference of the game's files, does not know the constant key type: the same KF
    # without that bone is what the two readers of a KF are compared on.
    anim_es3 = anim_dir / "keys_es3.kf"
    anim_es3.write_bytes(kf_bytes([b for b in bones if b["name"] != "Bone Constant"], text_keys))
    written.append(anim_es3)
    # Runtime step 18: the second layer of the same model, which takes one group of the first.
    anim_layers = anim_dir / "layers.kf"
    anim_layers.write_bytes(kf_bytes(*anim_layers_fixture()))
    written.append(anim_layers)
    written.append(write_glb(out / "glb_float.glb", _glb_primitives(SECTIONS)))
    written.append(_write_glb_ushort(out / "glb_ushort.glb", SECTIONS))
    written.append(_dump(out / "glb_expected.json", {"glb_float.glb": _expected_sections(SECTIONS, False),
                                                      "glb_ushort.glb": _expected_sections(SECTIONS, True)}))
    rgba = IMAGE_RGBA
    bgra = [v for r, g, b, a in rgba for v in (b, g, r, a)]
    written.append(_png(out / "image.png", 3, 5, rgba))
    written.append(_dump(out / "image_expected.json", {"mips": _mips(3, 5, bgra)}))
    written += _cache(out)
    # content fixtures
    content_dir = out / "content"
    content_dir.mkdir(parents=True, exist_ok=True)

    def z(text):
        return text.encode('latin-1') + b'\x00'

    def tes3(masters=()):
        subs = [('HEDR', b'\x00'*300)]
        for master in masters:
            subs += [('MAST', z(master)), ('DATA', struct.pack('<Q', 0))]
        return ('TES3', 0, subs)

    def obj(rec_type, name, model, deleted=False):
        subs = [('NAME', z(name)), ('MODL', z(model))]
        if deleted:
            subs.append(('DELE', struct.pack('<I', 0)))
        return (rec_type, 0, subs)

    def light(name, radius):
        lhdt = struct.pack('<fiii', 1.0, 0, -1, radius) + bytes([255, 128, 0, 0]) + struct.pack('<i', 0)
        return ('LIGH', 0, [('NAME', z(name)), ('MODL', z('l/lamp.nif')), ('LHDT', lhdt)])

    def ltex(index, texture):
        return ('LTEX', 0, [('NAME', z(f'tex{index}')), ('INTV', struct.pack('<i', index)), ('DATA', z(texture))])

    def land(x, y, marker):
        return ('LAND', 0, [('INTV', struct.pack('<ii', x, y)), ('DATA', struct.pack('<I', marker))])

    def ref(frmr, base, pos=(0.0, 0.0, 0.0), deleted=False):
        subs = [('FRMR', struct.pack('<I', frmr)), ('NAME', z(base)), ('DATA', struct.pack('<6f', *pos, 0.0, 0.0, 0.0))]
        if deleted:
            subs.append(('DELE', struct.pack('<I', 0)))
        return subs

    def exterior(x, y, subs, name=''):
        return ('CELL', 0, [('NAME', z(name)), ('DATA', struct.pack('<Iii', 0, x, y))] + subs)

    def interior(name, subs, ambient=(1, 2, 3)):
        ambi = bytes([*ambient, 0]) * 3 + struct.pack('<f', 0.5)
        return ('CELL', 0, [('NAME', z(name)), ('DATA', struct.pack('<Iii', 1, 0, 0)), ('AMBI', ambi)] + subs)

    MASTER = [
        tes3(),
        obj('STAT', 'rock', 'x\\rock.nif'),
        obj('STAT', 'Tree', 'x\\tree.nif'),
        light('lamp', 128),
        # A person, a creature and a part of a body: the actor records of the content.
        ('NPC_', 0, [('NAME', z('fargoth')), ('FNAM', z('Fargoth')), ('RNAM', z('Wood Elf')),
                     ('BNAM', z('b_n_wood elf_m_head_02')), ('KNAM', z('b_n_wood elf_m_hair_03')),
                     ('FLAG', struct.pack('<I', 0x18))]),
        ('CREA', 0, [('NAME', z('mudcrab')), ('FNAM', z('Mudcrab')), ('MODL', z('r\\crab.nif')),
                     ('FLAG', struct.pack('<I', 0x0048))]),
        # A leveled creature list (runtime step 15): the DATA flags, the NNAM chance to spawn nothing, then
        # (CNAM id, INTV level) pairs. DATA 0x0001 is CreatureLevList::AllLevels (loadlevlist.hpp), the value
        # most of the creature lists of Morrowind.esm carry. One entry names a creature of the file, the other
        # names none.
        ('LEVC', 0, [('NAME', z('ex_crab_lev+0')), ('DATA', struct.pack('<I', 0x0001)), ('NNAM', b'\x19'),
                     ('INDX', struct.pack('<i', 2)),
                     ('CNAM', z('mudcrab')), ('INTV', struct.pack('<h', 1)),
                     ('CNAM', z('guar')), ('INTV', struct.pack('<h', 5))]),
        ('BODY', 0, [('NAME', z('b_n_wood elf_m_head_02')), ('MODL', z('b\\head.nif')),
                     ('FNAM', z('Wood Elf')), ('BYDT', bytes([0, 0, 0, 0]))]),
        # A race: its flags, the height and the weight of each sex (the RADT of runtime step 14).
        ('RACE', 0, [('NAME', z('Wood Elf')), ('FNAM', z('Wood Elf')),
                     ('RADT', _radt(flags=1, skills=[(20, 5), (21, 10)], heights=(0.9, 1.0), weights=(0.95, 0.9)))]),
        ltex(0, 'a.tga'),
        land(0, 0, 1),
        exterior(0, 0, ref(1, 'rock', (1, 1, 1)) + ref(2, 'tree') + ref(3, 'rock', (3, 3, 3)), name='Town'),
        exterior(1, 0, ref(4, 'rock', (4, 4, 4))),
        # A cell of its own for the actors: a person, a creature of its own and a leveled creature list, with
        # a rotation and a scale (runtime steps 14 and 15).
        exterior(2, 0, [('FRMR', struct.pack('<I', 6)), ('NAME', z('fargoth')),
                        ('DATA', struct.pack('<6f', 6.0, 7.0, 8.0, 0.0, 0.0, 1.5)), ('XSCL', struct.pack('<f', 1.25)),
                        ('FRMR', struct.pack('<I', 7)), ('NAME', z('mudcrab')),
                        ('DATA', struct.pack('<6f', 9.0, 9.0, 9.0, 0.0, 0.0, 0.0)), ('XSCL', struct.pack('<f', 2.0)),
                        ('FRMR', struct.pack('<I', 8)), ('NAME', z('ex_crab_lev+0')),
                        ('DATA', struct.pack('<6f', 11.0, 12.0, 13.0, 0.0, 0.0, 0.7853981633974483))]),
        interior('Room', ref(5, 'lamp')),
    ]

    PLUGIN = [
        tes3(['M.esm']),
        obj('STAT', 'ROCK', 'x\\rock2.nif'),
        obj('STAT', 'tree', 'x\\tree.nif', deleted=True),
        light('Lamp', 256),
        # The same actor records again: a later file replaces them, whatever the case of the id.
        ('NPC_', 0, [('NAME', z('Fargoth')), ('FNAM', z('Fargoth the Elder')), ('RNAM', z('Wood Elf')),
                     ('FLAG', struct.pack('<I', 0x19))]),
        ('BODY', 0, [('NAME', z('B_N_Wood Elf_M_Head_02')), ('MODL', z('b\\head2.nif')),
                     ('FNAM', z('Wood Elf')), ('BYDT', bytes([3, 0, 0x02, 0]))]),
        # The same race again: a later file replaces it, and a beast race is playable and beast.
        ('RACE', 0, [('NAME', z('wood elf')), ('FNAM', z('Wood Elf the Beast')),
                     ('RADT', _radt(flags=3, heights=(1.1, 1.05), weights=(1.2, 1.1)))]),
        ltex(0, 'b.tga'),
        land(0, 0, 2),
        exterior(0, 0,
                 ref((1 << 24) | 1, 'rock', (10, 10, 10)) +
                 ref((1 << 24) | 2, 'tree', deleted=True) +
                 [('MVRF', struct.pack('<I', (1 << 24) | 3)), ('CNDT', struct.pack('<ii', 1, 0))] +
                 ref((1 << 24) | 3, 'rock', (30, 30, 30)) +
                 ref(1, 'rock', (7, 7, 7)),
                 name='Town Plugin'),
        interior('room', ref(2, 'lamp'), ambient=(9, 9, 9)),
    ]

    import content
    master_path = content_dir / 'M.esm'
    plugin_path = content_dir / 'P.esp'
    esm_write.write_esm(master_path, MASTER)
    esm_write.write_esm(plugin_path, PLUGIN)
    written.append(master_path)
    written.append(plugin_path)
    c = content.load_content([master_path, plugin_path])
    expected = {
        'files': c.files,
        'objects': {k: {'type': v[0], 'model': v[1]} for k, v in c.objects.items()},
        'lights': {k: {'radius': v['radius'], 'color': v['color'], 'flags': v['flags']} for k, v in c.lights.items()},
        'lands': {f"{gx},{gy}": {'file': v[0]} for (gx, gy), v in c.lands.items()},
        'land_textures': {},
        'exteriors': {},
        'interiors': {},
        # The races of the content, merged by lower-cased id: the same rule as the Races map of MwContent.
        'races': {k: v for k, v in npc_bodies.merged_records([master_path, plugin_path])['races'].items()},
    }
    for idx in range(len(c.files)):
        tex_map = {}
        for i, tex in c._land_textures.get(idx, {}).items():
            tex_map[str(i)] = tex
        expected['land_textures'][str(idx)] = tex_map
    for k, cell in c.exteriors.items():
        gx, gy = k
        key = f"{gx},{gy}"
        refs = []
        for r in cell.refs:
            ref_info = {
                'key_file': r['key'][0],
                'key_ref': r['key'][1],
                'pos': {'x': r['pos']['x'], 'y': r['pos']['y'], 'z': r['pos']['z']}
            }
            refs.append(ref_info)
        expected['exteriors'][key] = {
            'name': cell.name,
            'header_file': cell.header_file,
            'refs': refs
        }
    for name, cell in c.interiors.items():
        refs = []
        for r in cell.refs:
            ref_info = {
                'key_file': r['key'][0],
                'key_ref': r['key'][1]
            }
            refs.append(ref_info)
        expected['interiors'][name] = {
            'name': cell.name,
            'header_file': cell.header_file,
            'refs': refs
        }
    written.append(_dump(content_dir / 'expected.json', expected))
    # ESM fixtures
    esm_dir = out / "esm"
    esm_dir.mkdir(parents=True, exist_ok=True)
    records = [
        ("TES3", 0, [("HEDR", b"\x00"*300)]),
        ("STAT", 0, [("NAME", b"StatName\x00"), ("MODL", b"meshes/stat.nif")]),
        ("LIGH", 0x2000, [("NAME", b"Light\x00")]),
        ("CELL", 0, [
            ("NAME", b"CellName\x00"),
            ("DATA", struct.pack("<Iii", 0, 0, 0)),
            ("FRMR", struct.pack("<I", 1)),
            ("NAME", b"Base1\x00"),
            ("DATA", b"\x00"*24),
            ("FRMR", struct.pack("<I", 2)),
            ("NAME", b"Base2\x00"),
            ("DATA", b"\x00"*24),
        ]),
        ("EMPT", 0, []),
        ("ZREC", 0, [("ZERO", b"")]),
        ("MISC", 0, [("NAME", b"Caf\xe9\x00")]),
    ]
    mini_path = esm_dir / "mini.esm"
    esm_write.write_esm(mini_path, records)
    # Append oversized record with a subrecord whose declared size exceeds remaining data
    rec_type = b"OVR "
    sub1 = b"AAAA" + struct.pack("<I", 4) + b"test"
    sub2_header = b"BBBB" + struct.pack("<I", 100)
    sub2_payload = b"xyz"
    data = sub1 + sub2_header + sub2_payload
    data_size = len(data)
    header = rec_type + struct.pack("<I", data_size) + struct.pack("<I", 0) + struct.pack("<I", 0)
    oversized = header + data
    existing = mini_path.read_bytes()
    mini_path.write_bytes(existing + oversized)
    # Build expected JSON by reading back
    expected = []
    with open(mini_path, "rb") as f:
        while True:
            rec = read_record(f)
            if rec is None:
                break
            rec_type, flags, data = rec
            subs = []
            name = None
            for sub_type, payload in iter_subrecords(data):
                subs.append({"type": sub_type, "size": len(payload), "hex": payload.hex()})
                if rec_type == "MISC" and sub_type == "NAME":
                    # decode latin-1, stop at null
                    raw = payload.split(b"\x00")[0]
                    name = raw.decode("latin-1")
            entry = {"type": rec_type, "flags": flags, "subs": subs}
            if rec_type == "MISC" and name is not None:
                entry["name"] = name
            expected.append(entry)
    written.append(_dump(esm_dir / "mini_expected.json", expected))
    written.append(mini_path)
    # Truncated file
    data_bytes = mini_path.read_bytes()
    # Cut in the middle of the last record's data: its header promises more than is left.
    cut_len = len(existing) + 16 + data_size // 2
    truncated_path = esm_dir / "truncated.esm"
    truncated_path.write_bytes(data_bytes[:cut_len])
    written.append(truncated_path)
    # BSA fixtures
    bsa_dir = out / "bsa"
    bsa_dir.mkdir(parents=True, exist_ok=True)
    # a.bsa
    a_files = {
        "meshes\\x\\box.nif": b"BOX1",
        "textures\\Tx_A.dds": b"TXA1",
        "Meshes\\Upper.NIF": b"UPPER1",
    }
    a_path = bsa_dir / "a.bsa"
    bsa_write.write_bsa(a_path, a_files)
    written.append(a_path)
    # b.bsa
    b_files = {
        "textures\\tx_a.dds": b"TXA2",
        "icons\\i.tga": b"ICON",
    }
    b_path = bsa_dir / "b.bsa"
    bsa_write.write_bsa(b_path, b_files)
    written.append(b_path)
    # loose file
    loose_dir = bsa_dir / "data" / "textures"
    loose_dir.mkdir(parents=True, exist_ok=True)
    loose_path = loose_dir / "tx_a.dds"
    loose_path.write_bytes(b"LOOSE")
    written.append(loose_path)
    # bad.bsa
    bad_path = bsa_dir / "bad.bsa"
    bad_path.write_bytes(b"\x00\x01\x02\x03\x04\x05\x06\x07")
    written.append(bad_path)
    # an archive without files is valid
    empty_path = bsa_dir / "empty.bsa"
    bsa_write.write_bsa(empty_path, {})
    written.append(empty_path)
    # build expected.json from archives
    def normalize_name(name: str) -> str:
        return name.replace("/", "\\").lower()
    a_arch = BsaArchive(a_path)
    b_arch = BsaArchive(b_path)
    # per archive names and hex
    def archive_info(arch):
        names = arch.names()
        info = {"names": names, "files": {}}
        for n in names:
            data = arch.read(n)
            info["files"][n] = data.hex() if data else ""
        return info
    expected = {
        "a.bsa": archive_info(a_arch),
        "b.bsa": archive_info(b_arch),
    }
    # lookup
    lookup = {}
    # collect all names
    all_names = set(a_arch.names()) | set(b_arch.names())
    # check loose first
    for name in sorted(all_names):
        norm = normalize_name(name)
        # loose path
        loose_file = bsa_dir / "data" / norm.replace("\\", "/")
        if loose_file.is_file():
            data = loose_file.read_bytes()
            lookup[name] = {"source": "loose", "hex": data.hex()}
            continue
        # b then a (later beats earlier)
        if b_arch.read(name) is not None:
            data = b_arch.read(name)
            lookup[name] = {"source": "b.bsa", "hex": data.hex()}
            continue
        if a_arch.read(name) is not None:
            data = a_arch.read(name)
            lookup[name] = {"source": "a.bsa", "hex": data.hex()}
            continue
        lookup[name] = {"source": "", "hex": ""}
    expected["lookup"] = lookup
    written.append(_dump(bsa_dir / "expected.json", expected))

    # Parse fixtures
    import random
    parse_path = esm_dir / "parse.esm"
    def z(s):
        return s.encode("latin-1") + b"\x00"
    # Records
    obj1 = ("STAT", 0, [("NAME", z("ObjBackslash")), ("MODL", z("meshes\\model.nif"))])
    obj2 = ("MISC", 0, [("NAME", z("MiscNoModl"))])
    lhdt = struct.pack("<fiii", 1.0, 0, -1, 256) + bytes([255, 128, 0, 0]) + struct.pack("<i", 0)
    light_rec = ("LIGH", 0, [("NAME", z("Light1")), ("LHDT", lhdt)])
    cell_subs = [
        ("NAME", z("TestCell")),
        ("DATA", struct.pack("<Iii", 0, 0, 0)),
        ("FRMR", struct.pack("<I", 1)),
        ("NAME", z("Base1")),
        ("DATA", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 0.0)),
    ]
    cell_rec = ("CELL", 0, cell_subs)
    # LAND minimal
    vhgt_payload = struct.pack("<f", 0.0) + b"\x00" * (65*65) + b"\x00\x00\x00"
    land_subs = [
        ("INTV", struct.pack("<ii", 0, 0)),
        ("DATA", struct.pack("<I", 1)),
        ("VHGT", vhgt_payload),
    ]
    land_rec = ("LAND", 0, land_subs)
    ltex_subs = [
        ("INTV", struct.pack("<i", 5)),
        ("DATA", z("textures/tx_test.tga")),
    ]
    ltex_rec = ("LTEX", 0, ltex_subs)
    records_parse = [obj1, obj2, light_rec, cell_rec, land_rec, ltex_rec]
    esm_write.write_esm(parse_path, records_parse)
    # Expected JSON
    expected_parse = [
        {"type": "STAT", "object_id_lower": "objbackslash", "object_model": "meshes/model.nif"},
        {"type": "MISC", "object_id_lower": "miscnomodl", "object_model": ""},
        {"type": "LIGH", "light_id_lower": "light1", "light_radius": 256, "light_color": [255, 128, 0], "light_flags": 0},
        {"type": "CELL", "cell_header_valid": True, "cell_header_flags": 0, "cell_header_grid": [0, 0], "cell_header_name": "TestCell", "cell_refs": [{"frmr":1,"base_id":"Base1","pos_x":1.0,"pos_y":2.0,"pos_z":3.0,"rot_x":0.0,"rot_y":0.0,"rot_z":0.0,"scale":1.0,"has_door":False,"deleted":False}]},
        {"type": "LAND", "land_grid": [0, 0], "land_exists": True},
        {"type": "LTEX", "land_texture_index": 5, "land_texture": "textures/tx_test.tga"},
    ]
    written.append(_dump(esm_dir / "parse_expected.json", expected_parse))
    written.append(parse_path)
    # Cell source fixtures
    import extract_cell
    cellsource_dir = out / "cellsource"
    cellsource_dir.mkdir(parents=True, exist_ok=True)
    def _write_cells(esm_path, subdir):
        local = []
        target = cellsource_dir / subdir
        target.mkdir(parents=True, exist_ok=True)
        for doc in extract_cell.extract_exterior(esm_path):
            p = extract_cell.write_cell(doc, target)
            local.append(p)
        for doc in extract_cell.extract_interiors(esm_path):
            p = extract_cell.write_cell(doc, target)
            local.append(p)
        return local
    parse_esm = esm_dir / "parse.esm"
    for p in _write_cells(parse_esm, "parse"):
        written.append(p)
    m_esm = content_dir / "M.esm"
    for p in _write_cells(m_esm, "M"):
        written.append(p)
    # index
    index_files = []
    for p in written:
        try:
            if cellsource_dir in p.parents:
                index_files.append(str(p.relative_to(out)))
        except Exception:
            pass
    _dump(cellsource_dir / "index.json", {"files": index_files})
    # legacy fixtures
    legacy_dir = out / "legacy"
    legacy_dir.mkdir(parents=True, exist_ok=True)
    import random
    rnd = random.Random(5)
    width = 7
    height = 5
    rgba = []
    for _ in range(width * height):
        r = rnd.randint(0, 255)
        g = rnd.randint(0, 255)
        b = rnd.randint(0, 255)
        a = rnd.randint(0, 255)
        rgba.append((r, g, b, a))
    from PIL import Image
    def make_image(mode, size):
        im = Image.new(mode, (width, height))
        # put pixels row-major top to bottom
        pixels = []
        idx = 0
        for y in range(height):
            for x in range(width):
                pixels.append(rgba[idx])
                idx += 1
        im.putdata(pixels)
        return im
    files_info = []
    # TGA 24 uncompressed
    im_rgb = make_image('RGB', (width, height))
    path = legacy_dir / 'tga_24_uncompressed.tga'
    im_rgb.save(path, format='TGA')
    files_info.append({'filename': 'tga_24_uncompressed.tga', 'width': width, 'height': height, 'mode': 'RGB', 'compression': None, 'fail': False})
    written.append(path)
    # TGA 24 RLE
    im_rgb_rle = make_image('RGB', (width, height))
    path = legacy_dir / 'tga_24_rle.tga'
    im_rgb_rle.save(path, format='TGA', compression='tga_rle')
    files_info.append({'filename': 'tga_24_rle.tga', 'width': width, 'height': height, 'mode': 'RGB', 'compression': 'tga_rle', 'fail': False})
    written.append(path)
    # TGA 32 uncompressed
    im_rgba = make_image('RGBA', (width, height))
    path = legacy_dir / 'tga_32_uncompressed.tga'
    im_rgba.save(path, format='TGA')
    files_info.append({'filename': 'tga_32_uncompressed.tga', 'width': width, 'height': height, 'mode': 'RGBA', 'compression': None, 'fail': False})
    written.append(path)
    # TGA 32 RLE
    im_rgba_rle = make_image('RGBA', (width, height))
    path = legacy_dir / 'tga_32_rle.tga'
    im_rgba_rle.save(path, format='TGA', compression='tga_rle')
    files_info.append({'filename': 'tga_32_rle.tga', 'width': width, 'height': height, 'mode': 'RGBA', 'compression': 'tga_rle', 'fail': False})
    written.append(path)
    # TGA top-left origin
    im_tl = make_image('RGBA', (width, height))
    path = legacy_dir / 'tga_top_left.tga'
    im_tl.save(path, format='TGA', orientation=1)
    files_info.append({'filename': 'tga_top_left.tga', 'width': width, 'height': height, 'mode': 'RGBA', 'compression': None, 'fail': False})
    written.append(path)
    # BMP 24
    im_bmp_rgb = make_image('RGB', (width, height))
    path = legacy_dir / 'bmp_24.bmp'
    im_bmp_rgb.save(path, format='BMP')
    files_info.append({'filename': 'bmp_24.bmp', 'width': width, 'height': height, 'mode': 'RGB', 'compression': None, 'fail': False})
    written.append(path)
    # BMP 32
    im_bmp_rgba = make_image('RGBA', (width, height))
    path = legacy_dir / 'bmp_32.bmp'
    im_bmp_rgba.save(path, format='BMP')
    files_info.append({'filename': 'bmp_32.bmp', 'width': width, 'height': height, 'mode': 'RGBA', 'compression': None, 'fail': False})
    written.append(path)
    # truncated TGA
    # copy a valid TGA and truncate
    src = legacy_dir / 'tga_24_uncompressed.tga'
    data = src.read_bytes()
    trunc = data[:len(data)//2]
    path = legacy_dir / 'tga_truncated.tga'
    path.write_bytes(trunc)
    files_info.append({'filename': 'tga_truncated.tga', 'width': width, 'height': height, 'mode': 'RGB', 'compression': None, 'fail': True})
    written.append(path)
    # build expected.json
    expected_files = []
    for info in files_info:
        fname = info['filename']
        if info['fail']:
            expected_files.append({
                'filename': fname,
                'width': width,
                'height': height,
                'bgra': [],
                'fail': True
            })
            continue
        # compute expected BGRA from Pillow
        fpath = legacy_dir / fname
        img = Image.open(fpath).convert('RGBA')
        pixels = list(img.getdata())
        bgra = []
        for r,g,b,a in pixels:
            bgra.extend([b,g,r,a])
        expected_files.append({
            'filename': fname,
            'width': width,
            'height': height,
            'bgra': bgra,
            'fail': False
        })
    _dump(legacy_dir / 'expected.json', {'files': expected_files})
    # DDS fixtures
    dds_dir = out / "dds"
    dds_dir.mkdir(parents=True, exist_ok=True)

    def _make_image(w, h):
        rnd = random.Random(3)
        pixels = []
        for y in range(h):
            for x in range(w):
                r = (x * 80) % 256
                g = (y * 60) % 256
                b = ((x + y) * 30) % 256
                if (x + y) % 3 == 0:
                    a = 0
                elif (x + y) % 3 == 1:
                    a = 128
                else:
                    a = 255
                r = (r + rnd.randint(-10, 10)) % 256
                g = (g + rnd.randint(-10, 10)) % 256
                b = (b + rnd.randint(-10, 10)) % 256
                pixels.append((r, g, b, a))
        img = Image.new('RGBA', (w, h))
        img.putdata(pixels)
        return img

    def _save_dds(img, path, pixel_format=None):
        if pixel_format:
            img.save(path, 'DDS', pixel_format=pixel_format)
        else:
            img.save(path, 'DDS')

    # 12x8 compressed
    for fmt in ['DXT1', 'DXT3', 'DXT5']:
        img = _make_image(12, 8)
        p = dds_dir / f'{fmt.lower()}_12x8.dds'
        _save_dds(img, p, fmt)
        written.append(p)
    # uncompressed RGBA
    img = _make_image(12, 8)
    p = dds_dir / 'rgba_uncompressed.dds'
    _save_dds(img, p, None)
    written.append(p)
    # 5x3 DXT1
    img = _make_image(5, 3)
    p = dds_dir / 'dxt1_5x3.dds'
    _save_dds(img, p, 'DXT1')
    written.append(p)
    # truncated file
    src = dds_dir / 'dxt1_12x8.dds'
    data = src.read_bytes()
    # keep header + 20 bytes (less than top mip)
    trunc = dds_dir / 'truncated.dds'
    trunc.write_bytes(data[:128 + 20])
    written.append(trunc)
    # DX10 header
    dx10 = dds_dir / 'dx10.dds'
    # minimal DDS header with FourCC DX10
    magic = b'DDS '
    # dwSize, flags, height, width, pitch, depth, mipmaps, etc
    hdr = struct.pack('<III', 124, 0x1007, 4)
    hdr += struct.pack('<I', 4)  # width
    hdr += struct.pack('<I', 4)  # height? Actually order: height, width? Wait we packed? Let's use correct order.
    # Rebuild properly
    # Simpler: write minimal header bytes manually
    # We'll just write a 128 byte header with DX10 FourCC
    # For simplicity, reuse valid header and patch FourCC
    dx10.write_bytes(src.read_bytes())
    # patch FourCC at offset 84? Actually pixel format offset 76+8 =84
    with open(dx10, 'r+b') as f:
        f.seek(84)
        f.write(b'\x44\x58\x31\x30')  # 'DX10' little endian
    written.append(dx10)

    # Build expected.json
    def _parse_dds_header(path):
        with open(path, 'rb') as f:
            data = f.read(128)
        if len(data) < 128:
            return None
        if data[:4] != b'DDS ':
            return None
        import struct
        # dwSize at 4, dwFlags 8, dwHeight 12, dwWidth 16, dwPitch 20, dwDepth 24, dwMips 28
        dwMipMapCount = struct.unpack_from('<I', data, 28)[0]
        # pixel format at offset 76
        pfFlags = struct.unpack_from('<I', data, 80)[0]
        pfFourCC = struct.unpack_from('<I', data, 84)[0]
        pfRGBBitCount = struct.unpack_from('<I', data, 88)[0]
        pfRMask = struct.unpack_from('<I', data, 92)[0]
        pfGMask = struct.unpack_from('<I', data, 96)[0]
        pfBMask = struct.unpack_from('<I', data, 100)[0]
        pfAMask = struct.unpack_from('<I', data, 104)[0]
        # format detection
        fmt = 'Unsupported'
        if pfFourCC == 0x31545844:
            fmt = 'BC1'
        elif pfFourCC == 0x33545844:
            fmt = 'BC2'
        elif pfFourCC == 0x35545844:
            fmt = 'BC3'
        elif pfFlags & 0x40:
            if pfRGBBitCount == 32:
                if pfRMask == 0x00FF0000 and pfGMask == 0x0000FF00 and pfBMask == 0x000000FF and pfAMask == 0xFF000000:
                    fmt = 'BGRA8'
                elif pfRMask == 0x000000FF and pfGMask == 0x0000FF00 and pfBMask == 0x00FF0000 and pfAMask == 0xFF000000:
                    fmt = 'RGBA8'
                else:
                    fmt = 'RGBA8'
            elif pfRGBBitCount == 24:
                fmt = 'BGR8'
        # mip sizes
        width = struct.unpack_from('<I', data, 16)[0]
        height = struct.unpack_from('<I', data, 12)[0]
        mip_count = dwMipMapCount if dwMipMapCount > 0 else 1
        mips = []
        w = width
        h = height
        for _ in range(mip_count):
            mips.append({'width': w, 'height': h})
            w = max(1, w // 2)
            h = max(1, h // 2)
        return {'format': fmt, 'mips': mips}

    expected = {}
    for name in ['dxt1_12x8.dds', 'dxt3_12x8.dds', 'dxt5_12x8.dds', 'rgba_uncompressed.dds', 'dxt1_5x3.dds']:
        p = dds_dir / name
        hdr = _parse_dds_header(p)
        img = Image.open(p).convert('RGBA')
        pixels = list(img.getdata())
        bgra = []
        for r, g, b, a in pixels:
            bgra.extend([b, g, r, a])
        hex_bytes = ''.join(f'{v:02x}' for v in bgra)
        expected[name] = {'format': hdr['format'] if hdr else 'Unsupported', 'mips': hdr['mips'] if hdr else [], 'top_mip_hex': hex_bytes}
    # bad files
    expected['truncated.dds'] = {'error': True}
    expected['dx10.dds'] = {'error': True}
    _dump(dds_dir / 'expected.json', expected)
    written.append(dds_dir / 'expected.json')

    # texsource fixtures
    texsource_dir = out / 'texsource'
    data_dir = texsource_dir / 'data' / 'textures'
    data_dir.mkdir(parents=True, exist_ok=True)
    # a.dds DXT5
    img_a = Image.new('RGBA', (32, 32), (255, 0, 0, 255))
    a_path = data_dir / 'a.dds'
    img_a.save(a_path, 'DDS')
    written.append(a_path)

    # b.dds with mips BC1
    src_dds_path = Path('tests/fixtures/runtime/dds/dxt1_12x8.dds')
    with open(src_dds_path, 'rb') as f:
        base_hdr = bytearray(f.read(128))
    struct.pack_into('<I', base_hdr, 8, 0x8a1007)
    struct.pack_into('<I', base_hdr, 12, 16)
    struct.pack_into('<I', base_hdr, 16, 16)
    struct.pack_into('<I', base_hdr, 28, 5)
    b_path = texsource_dir / 'b.dds'
    with open(b_path, 'wb') as out:
        out.write(base_hdr)
        cur_w, cur_h = 16, 16
        for _ in range(5):
            blocks_x = (cur_w + 3)//4
            blocks_y = (cur_h + 3)//4
            block_bytes = blocks_x * blocks_y * 8
            out.write(b'\x00' * block_bytes)
            cur_w = max(1, cur_w // 2)
            cur_h = max(1, cur_h // 2)
    written.append(b_path)

    # c.tga and d.bmp
    c_path = texsource_dir / 'c.tga'
    img_c = Image.new('RGB', (16, 16), (0, 255, 0))
    img_c.save(c_path, 'TGA')
    written.append(c_path)
    d_path = texsource_dir / 'd.bmp'
    img_d = Image.new('RGB', (16, 16), (0, 0, 255))
    img_d.save(d_path, 'BMP')
    written.append(d_path)

    # bsa archive
    bsa_path = texsource_dir / 't.bsa'
    bsa_files = {
        'textures\\b.dds': b_path.read_bytes(),
        'textures\\c.tga': c_path.read_bytes(),
        'textures\\d.bmp': d_path.read_bytes(),
    }
    bsa_write.write_bsa(bsa_path, bsa_files)
    written.append(bsa_path)

    # expected.json
    def alpha_stats(img):
        CLEAR_MAX = 5
        OPAQUE_MIN = 250
        a = img.getchannel('A')
        hist = a.histogram()
        total = sum(hist)
        clear = sum(hist[:CLEAR_MAX+1])
        opaque = sum(hist[OPAQUE_MIN:])
        return {'opaque': opaque/total if total else 0,
                'clear': clear/total if total else 0,
                'partial': (total-opaque-clear)/total if total else 0}

    expected_tex = {}
    img_a_decoded = Image.open(a_path).convert('RGBA')
    stats_a = alpha_stats(img_a_decoded)
    expected_tex['a.tga'] = {'found': True, 'source': 'textures/a.dds', 'kind': 'unpacked', 'mip_count': 6, 'top_mip_size': [32, 32], 'alpha': stats_a}
    img_b = Image.open(b_path).convert('RGBA')
    stats_b = alpha_stats(img_b)
    expected_tex['b'] = {'found': True, 'source': 'textures/b.dds', 'kind': 'bc', 'mip_count': 5, 'top_mip_size': [16, 16], 'alpha': stats_b}
    img_c_decoded = Image.open(c_path).convert('RGBA')
    stats_c = alpha_stats(img_c_decoded)
    expected_tex['textures\\c.tga'] = {'found': True, 'source': 'textures/c.tga', 'kind': 'rgba', 'mip_count': 5, 'top_mip_size': [16, 16], 'alpha': stats_c}
    img_d_decoded = Image.open(d_path).convert('RGBA')
    stats_d = alpha_stats(img_d_decoded)
    expected_tex['d.bmp'] = {'found': True, 'source': 'textures/d.bmp', 'kind': 'rgba', 'mip_count': 5, 'top_mip_size': [16, 16], 'alpha': stats_d}
    expected_tex['missing.dds'] = {'found': False, 'source': '', 'kind': 'error', 'mip_count': 0, 'top_mip_size': [0, 0], 'alpha': {'opaque':0,'clear':0,'partial':0}}
    _dump(texsource_dir / 'expected.json', expected_tex)
    written.append(texsource_dir / 'expected.json')

    return written


if __name__ == "__main__":
    for path in generate():
        print(path)
