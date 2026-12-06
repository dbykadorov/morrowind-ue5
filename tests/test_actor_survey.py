import struct

import pytest

import actor_survey as acs


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    """A subrecord payload: the bytes of the string with its terminating NUL."""
    return value.encode("latin-1") + b"\x00"


def npco(count, item):
    """An NPCO payload: an int32 count and a 32 byte item id."""
    return struct.pack("<i", count) + text(item).ljust(32, b"\x00")


class FakeContent:
    """Only the two cell tables seyda_neen_cells looks at."""

    def __init__(self, exteriors, interiors):
        self.exteriors = exteriors
        self.interiors = interiors


def test_parse_npc_reads_every_subrecord():
    data = (sub("NAME", text("nord01"))
            + sub("FNAM", text("Aduri Desoille"))
            + sub("RNAM", text("Imperial"))
            + sub("CNAM", text("Fighter"))
            + sub("BNAM", text("n_head_imperial_01"))
            + sub("KNAM", text("n_hair_03"))
            + sub("MODL", text("characters\\N\\N0\\nord.nif"))
            + sub("FLAG", struct.pack("<I", 0x0001))
            + sub("NPCO", npco(1, "chitin_boots"))
            + sub("NPCO", npco(5, "gold_05")))
    assert acs.parse_npc(data) == {
        "id": "nord01",
        "name": "Aduri Desoille",
        "race": "Imperial",
        "class": "Fighter",
        "head": "n_head_imperial_01",
        "hair": "n_hair_03",
        "model": "characters\\N\\N0\\nord.nif",
        "female": True,
        "items": ["chitin_boots", "gold_05"],
    }


def test_parse_npc_without_subrecords_gives_defaults():
    assert acs.parse_npc(b"") == {
        "id": "",
        "name": "",
        "race": "",
        "class": "",
        "head": "",
        "hair": "",
        "model": "",
        "female": False,
        "items": [],
    }


def test_parse_npc_female_only_from_bit_0x0001():
    male = sub("NAME", text("nord02")) + sub("FLAG", struct.pack("<I", 0x0002))
    assert acs.parse_npc(male)["female"] is False
    female = sub("NAME", text("nord03")) + sub("FLAG", struct.pack("<I", 0x0003))
    assert acs.parse_npc(female)["female"] is True


def test_parse_creature_reads_name_and_model():
    data = (sub("NAME", text("rat"))
            + sub("FNAM", text("rat"))
            + sub("MODL", text("characters\\R\\R0\\rat.nif")))
    assert acs.parse_creature(data) == {"id": "rat", "name": "rat", "model": "characters\\R\\R0\\rat.nif"}


def radt(flags=0, skills=(), attributes=(), heights=(1.0, 1.0), weights=(1.0, 1.0)):
    """A RADT payload: 7 (skill, bonus) int32 pairs, the 8 attributes of each sex as int32 pairs, the height
    and the weight of the male and of the female, then the flags."""
    data = bytearray(140)
    for i, (skill, bonus) in enumerate(skills[:7]):
        struct.pack_into("<ii", data, i * 8, skill, bonus)
    for i, value in enumerate(attributes[:16]):
        struct.pack_into("<i", data, 56 + i * 4, value)
    struct.pack_into("<4f", data, 120, heights[0], heights[1], weights[0], weights[1])
    struct.pack_into("<I", data, 136, flags)
    return bytes(data)


def test_parse_race_reads_the_flags_and_the_measures_of_each_sex():
    data = (sub("NAME", text("Khajiit")) + sub("FNAM", text("Khajiit"))
            + sub("RADT", radt(flags=3, skills=[(20, 15), (8, 5)],
                              attributes=[40, 30, 40, 40, 30, 30, 50, 50, 40, 40, 30, 40, 40, 40, 40, 40],
                              heights=(1.0, 0.95), weights=(1.0, 0.95))))
    rec = acs.parse_race(data)
    assert rec["id"] == "Khajiit" and rec["name"] == "Khajiit"
    assert rec["playable"] is True and rec["beast"] is True
    assert rec["height"]["male"] == pytest.approx(1.0) and rec["height"]["female"] == pytest.approx(0.95)
    assert rec["weight"]["male"] == pytest.approx(1.0) and rec["weight"]["female"] == pytest.approx(0.95)
    # Morrowind knows no list of body parts in a RACE record: its parts are its BODY records.
    assert rec["parts"] == []


def test_parse_race_tells_a_beast_from_a_playable_race():
    def flags(value):
        return acs.parse_race(sub("NAME", text("x")) + sub("RADT", radt(flags=value)))

    assert (flags(1)["playable"], flags(1)["beast"]) == (True, False)
    assert (flags(2)["playable"], flags(2)["beast"]) == (False, True)
    assert (flags(3)["playable"], flags(3)["beast"]) == (True, True)
    assert (flags(0)["playable"], flags(0)["beast"]) == (False, False)


def test_parse_race_without_a_complete_radt_keeps_a_neutral_scale():
    for data in (sub("NAME", text("x")), sub("NAME", text("x")) + sub("RADT", radt(flags=3)[:139])):
        rec = acs.parse_race(data)
        assert rec["playable"] is False and rec["beast"] is False
        assert rec["height"] == {"male": 1.0, "female": 1.0}
        assert rec["weight"] == {"male": 1.0, "female": 1.0}


def test_parse_body_part_reads_a_full_bydt():
    data = (sub("NAME", text("n_head_imperial_01"))
            + sub("MODL", text("characters\\N\\N0\\Head_Imperial_M.nif"))
            + sub("FNAM", text("Imperial"))
            + sub("BYDT", bytes([0, 0, 1, 0])))
    assert acs.parse_body_part(data) == {
        "id": "n_head_imperial_01",
        "model": "characters\\N\\N0\\Head_Imperial_M.nif",
        "race": "Imperial",
        "part": 0,
        "vampire": False,
        "female": True,
        "type": 0,
    }


def test_parse_body_part_with_a_short_bydt_keeps_the_defaults():
    data = sub("NAME", text("n_head_01")) + sub("BYDT", bytes([3, 1]))
    assert acs.parse_body_part(data) == {
        "id": "n_head_01",
        "model": "",
        "race": "",
        "part": -1,
        "vampire": False,
        "female": False,
        "type": -1,
    }


def test_seyda_neen_cells_keeps_the_town_grids_and_its_interiors():
    content = FakeContent(exteriors={(-2, -9): None, (0, 0): None, (-3, -10): None},
                          interiors={"seyda neen, census and excise office": None, "balmora": None})
    assert acs.seyda_neen_cells(content) == ["-3,-10", "-2,-9", "seyda neen, census and excise office"]
