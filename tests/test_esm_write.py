"""
Test esm_write.py against esm_reader.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "tes3tool")]

from esm_write import write_esm
from esm_reader import read_record, iter_subrecords

def test_esm_write(tmp_path):
    tmp = tmp_path / "test_esm.esm"
    records = [
        ("TES3", 0, [("HEDR", b"\x00"*10)]),
        ("STAT", 1, [("NAME", b"Test\x00"), ("MODL", b"model.nif")]),
        ("LIGH", 0x2000, [("NAME", b"Light\x00")]),
    ]
    write_esm(tmp, records)
    # Read back
    with open(tmp, "rb") as f:
        for expected_type, expected_flags, expected_subs in records:
            rec = read_record(f)
            assert rec is not None
            rec_type, flags, data = rec
            assert rec_type == expected_type
            assert flags == expected_flags
            subs = iter_subrecords(data)
            assert len(subs) == len(expected_subs)
            for (st, payload), (exp_st, exp_payload) in zip(subs, expected_subs):
                assert st == exp_st
                assert payload == (exp_payload if isinstance(exp_payload, bytes) else exp_payload.encode("latin-1"))
