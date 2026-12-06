import struct

import esm_reader as er


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def record(kind, data):
    """One record on disk: type, data size, 8 zero header bytes, data."""
    return kind.encode("ascii") + struct.pack("<I", len(data)) + b"\x00" * 8 + data


def test_parse_glob_reads_short_type():
    data = (
        sub("NAME", b"Timescale\x00")
        + sub("FNAM", b"s\x00")
        + sub("FLTV", struct.pack("<f", 30.0))
    )
    assert er.parse_glob(data) == {"id": "Timescale", "type": "s", "value": 30.0}


def test_parse_glob_without_fnam_defaults_to_float():
    data = sub("NAME", b"GameHour\x00") + sub("FLTV", struct.pack("<f", 6.0))
    assert er.parse_glob(data) == {"id": "GameHour", "type": "f", "value": 6.0}


def test_parse_glob_empty_fnam_keeps_default_type():
    data = sub("NAME", b"Day\x00") + sub("FNAM", b"") + sub("FLTV", struct.pack("<f", 1.0))
    assert er.parse_glob(data) == {"id": "Day", "type": "f", "value": 1.0}


def test_parse_glob_ignores_short_fltv():
    data = sub("NAME", b"Month\x00") + sub("FNAM", b"l\x00") + sub("FLTV", bytes([1, 2]))
    assert er.parse_glob(data) == {"id": "Month", "type": "l", "value": 0.0}


def test_read_globals_merges_files_by_lowercased_id(tmp_path):
    first = tmp_path / "first.esm"
    second = tmp_path / "second.esm"
    first.write_bytes(
        record("GLOB", sub("NAME", b"GameHour\x00") + sub("FNAM", b"f\x00") + sub("FLTV", struct.pack("<f", 6.0)))
        # not a GLOB: skipped
        + record("GMST", sub("NAME", b"GameHour\x00") + sub("FLTV", struct.pack("<f", 99.0)))
        + record("GLOB", sub("NAME", b"Timescale\x00") + sub("FNAM", b"s\x00") + sub("FLTV", struct.pack("<f", 30.0)))
    )
    second.write_bytes(
        # same id in another letter case: it replaces the GLOB of the first file
        record("GLOB", sub("NAME", b"GAMEHOUR\x00") + sub("FNAM", b"f\x00") + sub("FLTV", struct.pack("<f", 18.0)))
    )
    result = er.read_globals([first, second])
    assert sorted(result) == ["gamehour", "timescale"]
    assert result["gamehour"] == {"id": "GAMEHOUR", "type": "f", "value": 18.0}
    assert result["timescale"] == {"id": "Timescale", "type": "s", "value": 30.0}


def test_get_cell_region_reads_rgnn_before_frmr():
    data = (
        sub("NAME", b"Vvthrul\x00")
        + sub("DATA", struct.pack("<I", 1) + struct.pack("<hh", 3, 4))
        + sub("RGNN", b"Bitter Coast Region\x00")
    )
    assert er.get_cell_region(data) == "Bitter Coast Region"


def test_get_cell_region_without_rgnn_returns_empty():
    data = sub("NAME", b"Semisis\x00") + sub("DATA", struct.pack("<I", 0))
    assert er.get_cell_region(data) == ""


def test_get_cell_region_ignores_rgnn_after_frmr():
    data = (
        sub("NAME", b"Anudini\x00")
        + sub("DATA", struct.pack("<I", 0))
        + sub("FRMR", struct.pack("<H", 1))
        + sub("RGNN", b"Bitter Coast Region\x00")
    )
    assert er.get_cell_region(data) == ""
