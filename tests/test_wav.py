import struct

import pytest

import wav


def chunk(kind, payload):
    """One chunk: id, uint32 size, payload, plus the pad byte of an odd size."""
    out = kind.encode("ascii") + struct.pack("<I", len(payload)) + payload
    if len(payload) % 2:
        out += b"\x00"
    return out


def riff(chunks):
    """A RIFF WAVE file made of the given chunks."""
    body = b"WAVE" + b"".join(chunks)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def fmt_chunk(channels=1, rate=22050, bits=16, tag=1):
    body = struct.pack("<HHIIHH", tag, channels, rate, channels * rate * bits // 8, channels * bits // 8, bits)
    return chunk("fmt ", body)


def data_chunk(payload):
    return chunk("data", payload)


def test_parse_mono_16_bit():
    samples = [0, 1000, -1000, 32767, -32768]
    payload = struct.pack("<5h", *samples)
    data = riff([fmt_chunk(channels=1, rate=22050, bits=16), data_chunk(payload)])
    parsed = wav.parse_wav(data)
    assert parsed == {"channels": 1, "rate": 22050, "frames": 5, "samples": samples}
    assert wav.duration_seconds(parsed) == 5 / 22050
    assert wav.peak(parsed) == 32768


def test_parse_stereo_16_bit():
    samples = [10, -20, 30, -40, 50, -60]  # 3 frames, interleaved by channel
    payload = struct.pack("<6h", *samples)
    parsed = wav.parse_wav(riff([fmt_chunk(channels=2, rate=44100), data_chunk(payload)]))
    assert parsed["channels"] == 2
    assert parsed["frames"] == 3
    assert parsed["samples"] == samples


def test_parse_8_bit_mono():
    payload = bytes([128, 255, 0, 129])
    parsed = wav.parse_wav(riff([fmt_chunk(channels=1, rate=11025, bits=8), data_chunk(payload)]))
    assert parsed["frames"] == 4
    assert parsed["samples"] == [0, 32512, -32768, 256]


def test_parse_wav_skips_an_odd_chunk_before_fmt():
    list_chunk = chunk("LIST", b"abc")  # odd size plus its pad byte
    data = riff([list_chunk, fmt_chunk(), data_chunk(struct.pack("<2h", 5, -5))])
    parsed = wav.parse_wav(data)
    assert parsed["frames"] == 2
    assert parsed["samples"] == [5, -5]


def test_parse_wav_accepts_data_before_fmt():
    data = riff([data_chunk(struct.pack("<3h", 1, 2, 3)), fmt_chunk()])
    parsed = wav.parse_wav(data)
    assert parsed["rate"] == 22050
    assert parsed["samples"] == [1, 2, 3]


def test_parse_wav_cuts_a_data_chunk_with_a_wrong_size():
    data = riff([fmt_chunk(), b"data" + struct.pack("<I", 1000) + struct.pack("<2h", 7, -7)])
    parsed = wav.parse_wav(data)
    assert parsed["frames"] == 2
    assert parsed["samples"] == [7, -7]


def test_parse_wav_drops_an_incomplete_frame():
    parsed = wav.parse_wav(riff([fmt_chunk(channels=2), data_chunk(b"\x01\x00\x02\x00\x03")]))
    assert parsed["frames"] == 1
    assert parsed["samples"] == [1, 2]


def test_parse_wav_rejects_a_non_wave_riff():
    with pytest.raises(wav.WavError, match="not a RIFF WAVE file"):
        wav.parse_wav(b"RIFF\x24\x00\x00\x00AVI ")


def test_parse_wav_rejects_a_missing_fmt():
    with pytest.raises(wav.WavError, match="no fmt chunk"):
        wav.parse_wav(riff([data_chunk(b"\x00\x01")]))


def test_parse_wav_rejects_a_short_fmt():
    with pytest.raises(wav.WavError, match="no fmt chunk"):
        wav.parse_wav(riff([chunk("fmt ", b"\x01\x00"), data_chunk(b"\x00\x01")]))


def test_parse_wav_rejects_a_non_pcm_format():
    with pytest.raises(wav.WavError, match="format 2 is not PCM"):
        wav.parse_wav(riff([fmt_chunk(tag=2), data_chunk(b"\x00\x01")]))


def test_parse_wav_rejects_three_channels():
    with pytest.raises(wav.WavError, match="3 channels"):
        wav.parse_wav(riff([fmt_chunk(channels=3), data_chunk(b"\x00\x01")]))


def test_parse_wav_rejects_24_bits():
    with pytest.raises(wav.WavError, match="24 bits per sample"):
        wav.parse_wav(riff([fmt_chunk(bits=24), data_chunk(b"\x00\x01")]))


def test_parse_wav_rejects_a_missing_data_chunk():
    with pytest.raises(wav.WavError, match="no data chunk"):
        wav.parse_wav(riff([fmt_chunk()]))


def test_parse_wav_rejects_rate_zero():
    with pytest.raises(wav.WavError, match="rate 0"):
        wav.parse_wav(riff([fmt_chunk(rate=0), data_chunk(b"\x00\x01")]))


def test_peak_of_no_samples_is_zero():
    parsed = wav.parse_wav(riff([fmt_chunk(), data_chunk(b"")]))
    assert parsed["frames"] == 0
    assert wav.peak(parsed) == 0
