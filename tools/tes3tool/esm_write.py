"""
Tiny TES3 writer for fixtures.

write_esm(path, records)
records is a list of (type: str, flags: int, subrecords: list[tuple[str, bytes]]).
Record header 16 bytes: type (4 ASCII), data size (uint32 LE), header1 (uint32, 0), flags (uint32 LE);
data = subrecords, each type (4) + size (uint32 LE) + payload.
"""
import struct
from pathlib import Path


def write_esm(path: Path | str, records):
    """
    records: iterable of (type, flags, subrecords)
    subrecords: iterable of (type, payload_bytes)
    """
    out = bytearray()
    for rec_type, flags, subrecords in records:
        # Build data
        data = bytearray()
        for sub_type, payload in subrecords:
            if isinstance(payload, str):
                payload_bytes = payload.encode("latin-1")
            else:
                payload_bytes = payload
            # subrecord header
            data += sub_type.encode("ascii")
            data += struct.pack("<I", len(payload_bytes))
            data += payload_bytes
        data_size = len(data)
        # record header 16 bytes
        header = bytearray()
        header += rec_type.encode("ascii")[:4].ljust(4, b"\x00")
        header += struct.pack("<I", data_size)
        header += struct.pack("<I", 0)
        header += struct.pack("<I", flags)
        out += header
        out += data
    Path(path).write_bytes(out)
