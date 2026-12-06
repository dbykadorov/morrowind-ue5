"""
Reader for the sound files of the game: the RIFF chunk walk, the fmt header and the sample data.

All sound files are PCM WAV: format tag 1, 16 bit, 1 or 2 channels, 11025 / 22050 / 44100 Hz.
8 bit PCM is accepted too and converted to 16 bit. Only the standard library is used, this file is
the reference of a C++ port and spells the rules out.
"""
from __future__ import annotations

import struct


class WavError(Exception):
    """A file that is not a PCM WAV this reader understands; the message says why."""


def _chunks(data: bytes) -> list[tuple[bytes, bytes]]:
    """All chunks of the file in file order: id and body, a body cut at the end of the file."""
    out = []
    off = 12
    while off + 8 <= len(data):
        chunk_id = data[off : off + 4]
        size = struct.unpack("<I", data[off + 4 : off + 8])[0]
        # Some files of the game have a wrong size in the header: the body is cut at the end of the file.
        body = data[off + 8 : off + 8 + size]
        out.append((chunk_id, body))
        off += 8 + size
        if size % 2:
            off += 1  # an odd chunk size is followed by one pad byte
    return out


def parse_wav(data: bytes) -> dict:
    """Parse a PCM WAV file: channels, rate, frames and the interleaved signed 16 bit samples."""
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise WavError("not a RIFF WAVE file")

    chunks = _chunks(data)

    fmt = None
    for chunk_id, body in chunks:
        if chunk_id == b"fmt ":
            fmt = body
            break
    if fmt is None or len(fmt) < 16:
        raise WavError("no fmt chunk")
    fmt_tag, channels, rate, _, _, bits = struct.unpack("<HHIIHH", fmt[:16])
    if fmt_tag != 1:
        raise WavError(f"format {fmt_tag} is not PCM")
    if channels not in (1, 2):
        raise WavError(f"{channels} channels")
    if bits not in (8, 16):
        raise WavError(f"{bits} bits per sample")
    if rate <= 0:
        raise WavError("rate 0")

    # The data chunk may come before fmt, so all chunks are walked first and the data is decoded after.
    payload = None
    for chunk_id, body in chunks:
        if chunk_id == b"data":
            payload = body
            break
    if payload is None:
        raise WavError("no data chunk")

    if bits == 16:
        whole = len(payload) // 2 * 2  # a trailing odd byte is not a sample and is dropped
        samples = list(struct.unpack("<%dh" % (whole // 2), payload[:whole]))
    else:
        samples = [(b - 128) * 256 for b in payload]
    samples = samples[:len(samples) // channels * channels]  # an incomplete last frame is dropped

    return {
        "channels": channels,
        "rate": rate,
        "frames": len(samples) // channels,
        "samples": samples,
    }


def duration_seconds(wav: dict) -> float:
    """Length of the sound in seconds."""
    return wav["frames"] / wav["rate"]


def peak(wav: dict) -> int:
    """Largest absolute sample value, 0 when there is no sample."""
    return max((abs(s) for s in wav["samples"]), default=0)
