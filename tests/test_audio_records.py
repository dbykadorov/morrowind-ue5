import struct

import audio_records as ar


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def record(kind, data):
    """One record on disk: type, data size, 8 zero header bytes, data."""
    return kind.encode("ascii") + struct.pack("<I", len(data)) + b"\x00" * 8 + data


def test_parse_soun_reads_all_subrecords():
    data = (
        sub("NAME", b"sfx_exclusive_Fight\x00")
        + sub("FNAM", b"sound/sfx_exclusive_Fight.wav\x00")
        + sub("DATA", bytes([64, 0, 12]))
    )
    assert ar.parse_soun(data) == {
        "id": "sfx_exclusive_Fight",
        "file": "sound/sfx_exclusive_Fight.wav",
        "volume": 64,
        "min_range": 0,
        "max_range": 12,
    }


def test_parse_soun_short_data_keeps_zeros():
    data = sub("NAME", b"sfx_short\x00") + sub("DATA", bytes([7, 9]))
    assert ar.parse_soun(data) == {
        "id": "sfx_short",
        "file": "",
        "volume": 0,
        "min_range": 0,
        "max_range": 0,
    }


def test_parse_sndg_reads_all_subrecords():
    data = (
        sub("NAME", b"snd_ahac_c3_1\x00")
        + sub("DATA", struct.pack("<I", 3))
        + sub("CNAM", b"Akayful\x00")
        + sub("SNAM", b"sfx_exclusive_Fight\x00")
    )
    assert ar.parse_sndg(data) == {
        "id": "snd_ahac_c3_1",
        "type": 3,
        "creature": "Akayful",
        "sound": "sfx_exclusive_Fight",
    }


def test_parse_sndg_without_data_keeps_type_minus_one():
    data = sub("NAME", b"snd_rat_1\x00") + sub("CNAM", b"Rat\x00") + sub("SNAM", b"sfx_rat_attack\x00")
    assert ar.parse_sndg(data) == {
        "id": "snd_rat_1",
        "type": -1,
        "creature": "Rat",
        "sound": "sfx_rat_attack",
    }


def test_parse_regn_pads_eight_byte_weather_to_ten():
    data = (
        sub("NAME", b"Vias\x00")
        + sub("FNAM", b"Vias Forest\x00")
        + sub("WEAT", bytes([0, 1, 2, 3, 4, 5, 6, 7]))
        + sub("BNAM", b"sleep\x00")
        + sub("SNAM", b"sfx_weather_rain" + b"\x00" * 16 + bytes([50]))
        + sub("SNAM", b"sfx_weather_wind" + b"\x00" * 16 + bytes([25]))
    )
    rec = ar.parse_regn(data)
    assert rec["id"] == "Vias"
    assert rec["name"] == "Vias Forest"
    assert rec["weather"] == [0, 1, 2, 3, 4, 5, 6, 7, 0, 0]
    assert rec["sleep_creature"] == "sleep"
    assert rec["sounds"] == [
        {"sound": "sfx_weather_rain", "chance": 50},
        {"sound": "sfx_weather_wind", "chance": 25},
    ]


def test_parse_regn_reads_ten_byte_weather():
    data = sub("NAME", b"Aether\x00") + sub("WEAT", bytes([9, 8, 7, 6, 5, 4, 3, 2, 1, 0]))
    rec = ar.parse_regn(data)
    assert rec["id"] == "Aether"
    assert rec["name"] == ""
    assert rec["weather"] == [9, 8, 7, 6, 5, 4, 3, 2, 1, 0]
    assert rec["sleep_creature"] == ""
    assert rec["sounds"] == []


def test_parse_regn_ignores_short_snam():
    data = (
        sub("SNAM", b"sfx_weather_rain" + b"\x00" * 16 + bytes([50]))
        + sub("SNAM", b"sfx_short" + b"\x00" * 20 + bytes([10]))  # 30 bytes, not 33
    )
    assert ar.parse_regn(data)["sounds"] == [{"sound": "sfx_weather_rain", "chance": 50}]


def test_survey_merges_files_by_lowercased_id(tmp_path):
    first = tmp_path / "first.esm"
    second = tmp_path / "second.esm"
    first.write_bytes(
        record("TES3", sub("HEDF", b"Morrowind.esm\x00"))
        + record("SOUN", sub("NAME", b"sfx_a\x00") + sub("FNAM", b"sound/a.wav\x00") + sub("DATA", bytes([64, 0, 12])))
        + record("SOUN", sub("NAME", b"sfx_b\x00") + sub("FNAM", b"sound/b.wav\x00"))
        + record("SNDG", sub("NAME", b"snd_a\x00") + sub("DATA", struct.pack("<I", 3)) + sub("CNAM", b"Rat\x00"))
        + record("REGN", sub("NAME", b"Vias\x00") + sub("WEAT", bytes([0, 1, 2, 3, 4, 5, 6, 7])))
    )
    second.write_bytes(
        # same id in another letter case: it replaces the SOUN of the first file
        record("SOUN", sub("NAME", b"SFX_A\x00") + sub("FNAM", b"sound/c.wav\x00") + sub("DATA", bytes([10, 2, 8])))
        + record("REGN", sub("NAME", b"Aether\x00") + sub("WEAT", bytes([9, 8, 7, 6, 5, 4, 3, 2, 1, 0])))
    )
    result = ar.survey([first, second])
    assert result["soun"] == 2
    assert result["sndg"] == 1
    assert result["regn"] == 2
    assert result["sound_files"] == ["sound/b.wav", "sound/c.wav"]
    assert [r["id"] for r in result["regions"]] == ["Aether", "Vias"]
    assert result["regions"][0]["weather"] == [9, 8, 7, 6, 5, 4, 3, 2, 1, 0]
    assert result["regions"][1]["weather"] == [0, 1, 2, 3, 4, 5, 6, 7, 0, 0]
    assert result["regions"][1]["sounds"] == []
