import struct

import sound_survey as ss


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def record(kind, data):
    """One record on disk: type, data size, 8 zero header bytes, data."""
    return kind.encode("ascii") + struct.pack("<I", len(data)) + b"\x00" * 8 + data


def pcm_wav(channels=2, rate=44100, bits=16):
    """A 44 byte PCM WAV header: RIFF header, fmt chunk and the header of an empty data chunk."""
    body = struct.pack("<HHIIHH", 1, channels, rate, channels * rate * bits // 8, channels * bits // 8, bits)
    fmt = b"fmt " + struct.pack("<I", len(body)) + body
    data = b"data" + struct.pack("<I", 0)
    return b"RIFF" + struct.pack("<I", 4 + len(fmt) + len(data)) + b"WAVE" + fmt + data


def test_wav_format_reads_a_pcm_header():
    data = pcm_wav()
    assert len(data) == 44
    assert ss.wav_format(data) == {"format": 1, "channels": 2, "rate": 44100, "bits": 16}


def test_wav_format_finds_fmt_after_an_odd_chunk():
    chunk = b"LIST" + struct.pack("<I", 5) + b"info\x00" + b"\x00"  # odd size plus its pad byte
    fmt = b"fmt " + struct.pack("<I", 16) + struct.pack("<HHIIHH", 2, 1, 22050, 8820, 1, 4)
    data = b"RIFF" + struct.pack("<I", 4 + len(chunk) + len(fmt)) + b"WAVE" + chunk + fmt
    assert ss.wav_format(data) == {"format": 2, "channels": 1, "rate": 22050, "bits": 4}


def test_wav_format_rejects_a_non_wave_riff():
    assert ss.wav_format(b"RIFFxxxxAVI ") is None


def test_wav_format_rejects_empty_bytes():
    assert ss.wav_format(b"") is None


def test_wav_format_rejects_a_short_fmt_chunk():
    fmt = b"fmt " + struct.pack("<I", 10) + b"\x01\x00\x02\x00\x00\x00\x10\x00\x00\x00"
    data = b"RIFF" + struct.pack("<I", 4 + len(fmt)) + b"WAVE" + fmt
    assert ss.wav_format(data) is None


def test_door_sounds_reads_both_sounds():
    data = sub("NAME", b"door_stone_01\x00") + sub("SNAM", b"Stone Door Open 1\x00") + sub("ANAM", b"Stone Door Close\x00")
    assert ss.door_sounds(data) == {"id": "door_stone_01", "open": "Stone Door Open 1", "close": "Stone Door Close"}


def test_door_sounds_without_sounds_keeps_empty_strings():
    data = sub("NAME", b"door_plain\x00") + sub("DATA", b"\x01\x00\x00\x00")
    assert ss.door_sounds(data) == {"id": "door_plain", "open": "", "close": ""}


def test_light_sound_reads_the_sound():
    data = sub("NAME", b"light_01\x00") + sub("SNAM", b"Fire Large\x00")
    assert ss.light_sound(data) == {"id": "light_01", "sound": "Fire Large"}


def test_light_sound_without_sound_keeps_empty_string():
    assert ss.light_sound(sub("NAME", b"light_02\x00")) == {"id": "light_02", "sound": ""}


def test_resolve_sound_file(tmp_path):
    sound = tmp_path / "Sound"
    (sound / "Fx").mkdir(parents=True)
    (sound / "Vo").mkdir(parents=True)
    (sound / "Fx" / "Door.WAV").write_bytes(pcm_wav())
    (sound / "Vo" / "hello.mp3").write_bytes(b"ID3")
    assert ss.resolve_sound_file(tmp_path, "fx\\door.wav") == sound / "Fx" / "Door.WAV"
    assert ss.resolve_sound_file(tmp_path, "Vo\\hello.wav") == sound / "Vo" / "hello.mp3"
    assert ss.resolve_sound_file(tmp_path, "Fx\\none.wav") is None
    assert ss.resolve_sound_file(tmp_path, "") is None


def test_survey_counts_files_and_unknown_sounds(tmp_path):
    sound = tmp_path / "Sound"
    (sound / "Fx").mkdir(parents=True)
    (sound / "Fx" / "found.wav").write_bytes(pcm_wav())
    data = b""
    data += record("SOUN", sub("NAME", b"sfx_one\x00") + sub("FNAM", b"Fx\\found.wav\x00"))
    data += record("SOUN", sub("NAME", b"sfx_two\x00") + sub("FNAM", b"Fx\\missing.wav\x00"))
    data += record(
        "DOOR",
        sub("NAME", b"door_01\x00") + sub("SNAM", b"sfx_one\x00") + sub("ANAM", b"sfx_unknown\x00"),
    )
    data += record("LIGH", sub("NAME", b"light_01\x00"))
    data += record("REGN", sub("NAME", b"region_01\x00") + sub("SNAM", b"sfx_two" + b"\x00" * 25 + bytes([50])))
    (tmp_path / "Test.esm").write_bytes(data)
    assert ss.survey(tmp_path, ["Test.esm"]) == {
        "soun": 2,
        "soun_files_found": 1,
        "soun_files_missing": ["sfx_two: Fx\\missing.wav"],
        "extensions": {".wav": 1},
        "wav_formats": {"1/2ch/44100Hz/16bit": 1},
        "wav_unreadable": [],
        "doors": 1,
        "doors_with_open": 1,
        "doors_with_close": 1,
        "lights": 1,
        "lights_with_sound": 0,
        "unknown_sound_ids": ["sfx_unknown"],
        "region_sounds": 1,
    }


def test_survey_replaces_records_with_the_later_file(tmp_path):
    sound = tmp_path / "Sound"
    (sound / "Fx").mkdir(parents=True)
    (sound / "Fx" / "bad.wav").write_bytes(b"not a wav file")
    first = record("SOUN", sub("NAME", b"sfx_bad\x00") + sub("FNAM", b"Fx\\bad.wav\x00"))
    second = record("SOUN", sub("NAME", b"sfx_bad\x00") + sub("FNAM", b"Fx\\gone.wav\x00"))
    door = record("DOOR", sub("NAME", b"door_01\x00") + sub("SNAM", b"sfx_bad\x00") + sub("ANAM", b"sfx_unknown\x00"))
    light = record("LIGH", sub("NAME", b"light_01\x00") + sub("SNAM", b"sfx_bad\x00"))
    regn = record("REGN", sub("NAME", b"region_01\x00") + sub("SNAM", b"sfx_bad" + b"\x00" * 26 + bytes([10])))
    (tmp_path / "A.esm").write_bytes(first + door + light + regn)
    (tmp_path / "B.esm").write_bytes(second)
    assert ss.survey(tmp_path, ["A.esm", "B.esm"]) == {
        "soun": 1,
        "soun_files_found": 0,
        "soun_files_missing": ["sfx_bad: Fx\\gone.wav"],
        "extensions": {},
        "wav_formats": {},
        "wav_unreadable": [],
        "doors": 1,
        "doors_with_open": 1,
        "doors_with_close": 1,
        "lights": 1,
        "lights_with_sound": 1,
        "unknown_sound_ids": ["sfx_unknown"],
        "region_sounds": 1,
    }


def test_survey_counts_an_unreadable_wav_of_a_sound_that_is_on_disk(tmp_path):
    sound = tmp_path / "Sound"
    (sound / "Fx").mkdir(parents=True)
    (sound / "Fx" / "bad.wav").write_bytes(b"not a wav file")
    (tmp_path / "A.esm").write_bytes(record("SOUN", sub("NAME", b"sfx_bad\x00") + sub("FNAM", b"Fx\\bad.wav\x00")))
    assert ss.survey(tmp_path, ["A.esm"])["wav_unreadable"] == ["sfx_bad"]
