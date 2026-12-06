"""weather_dump.py against values worked out by hand from config/fallback.cfg."""
import json
from pathlib import Path

import pytest

import fallback
import weather_dump

SETTINGS = fallback.load(Path(__file__).resolve().parent.parent / "config" / "fallback.cfg")
DUMP = weather_dump.dump(SETTINGS)


def test_dump_sizes():
    assert len(DUMP["weathers"]) == 10
    assert len(DUMP["results"]) == 10 * len(weather_dump.HOURS)
    assert len(DUMP["sun"]) == len(weather_dump.HOURS)
    assert len(DUMP["moons"]) == 2 * len(weather_dump.MOON_DAYS) * len(weather_dump.HOURS)
    # Clear at noon: the day sky colour 80, 125, 200.
    row = DUMP["results"][weather_dump.HOURS.index(12.0)]
    assert (row["weather"], row["hour"]) == (0, 12.0)
    assert row["sky"] == pytest.approx([80 / 255, 125 / 255, 200 / 255])
    assert row["cloud_texture"] == "Tx_Sky_Clear.dds"


def test_dump_survives_json_round_trip():
    assert json.loads(json.dumps(DUMP)) == DUMP


def test_compare_equal_structures():
    reference = {"sun": [{"hour": 12.0, "position": [0.1, -0.268, 0.9], "is_night": False}],
                 "moons": [{"moon": "Masser", "phase": 5}]}
    assert weather_dump.compare(reference, json.loads(json.dumps(reference))) == []


def test_compare_number_paths_and_tolerance():
    reference = {"sun": [{"hour": 12.0}]}
    far = {"sun": [{"hour": 12.0 + 1e-3}]}
    assert weather_dump.compare(reference, far) == [".sun[0].hour: 12.0 != 12.001"]
    near = {"sun": [{"hour": 12.0 + 1e-9}]}
    assert weather_dump.compare(reference, near) == []


def test_compare_bool_is_not_a_number():
    assert weather_dump.compare({"night": True}, {"night": 1}) == [".night: True != 1"]
    assert weather_dump.compare({"night": False}, {"night": False}) == []


def test_compare_missing_keys():
    assert weather_dump.compare({"a": 1}, {}) == [".a: missing in actual"]
    assert weather_dump.compare({}, {"a": 1}) == [".a: missing in reference"]


def test_compare_list_lengths_and_strings():
    assert weather_dump.compare({"sun": [1, 2]}, {"sun": [1, 2, 3]}) == [".sun: length 2 != 3"]
    assert weather_dump.compare({"w": {"name": "Clear"}}, {"w": {"name": "Rain"}}) == [".w.name: Clear != Rain"]


def test_main_out_and_compare(tmp_path):
    path = tmp_path / "ref.json"
    assert weather_dump.main(["--out", str(path)]) == 0
    assert json.loads(path.read_text(encoding="utf-8")) == DUMP
    assert weather_dump.main(["--compare", str(path)]) == 0
    data = json.loads(path.read_text(encoding="utf-8"))
    data["sun"][2]["hour"] += 0.5
    path.write_text(json.dumps(data), encoding="utf-8")
    assert weather_dump.main(["--compare", str(path)]) == 1


def test_main_without_out_or_compare():
    assert weather_dump.main([]) == 2
