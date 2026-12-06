"""The check of every NPC_ of the load order (tools/tes3tool/npc_bodies.py) over synthetic records."""

import struct

import actor_survey
import bodies
import esm_write
import npc_bodies
import pytest


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    return value.encode("latin-1") + b"\x00"


def body_record(rec_id, part, race, female=False, model=None):
    return (sub("NAME", text(rec_id)) + sub("MODL", text((rec_id if model is None else model) + ".nif"))
            + sub("FNAM", text(race)) + sub("BYDT", bytes([part, 0, 1 if female else 0, 0])))


def npc_record(rec_id, race, female=False, model="", head="", hair=""):
    data = sub("NAME", text(rec_id)) + sub("RNAM", text(race))
    if model:
        data += sub("MODL", text(model))
    if head:
        data += sub("BNAM", text(head))
    if hair:
        data += sub("KNAM", text(hair))
    return data + sub("FLAG", b"\x01\x00\x00\x00" if female else b"\x00\x00\x00\x00")


def radt_payload(flags=0, heights=(1.0, 1.0), weights=(1.0, 1.0)):
    """The RADT of a RACE record: only its measures and flags matter here."""
    data = bytearray(140)
    struct.pack_into("<4f", data, 120, heights[0], heights[1], weights[0], weights[1])
    struct.pack_into("<I", data, 136, flags)
    return bytes(data)


def race_record(race_id, flags=1, heights=(1.0, 1.0), weights=(1.0, 1.0)):
    return (sub("NAME", text(race_id)) + sub("FNAM", text(race_id))
            + sub("RADT", radt_payload(flags, heights, weights)))


def race_subs(race_id, flags=1, heights=(1.0, 1.0), weights=(1.0, 1.0)):
    return [("NAME", text(race_id)), ("FNAM", text(race_id)), ("RADT", radt_payload(flags, heights, weights))]


def esm(tmp_path, name, records):
    """A file of records, as esm_write writes them."""
    path = tmp_path / name
    esm_write.write_esm(path, records)
    return path


def test_merged_records_merge_by_lower_cased_id_with_the_later_file_winning(tmp_path):
    master = esm(tmp_path, "M.esm", [
        ("NPC_", 0, [("NAME", text("fargoth")), ("RNAM", text("Wood Elf"))]),
        ("RACE", 0, race_subs("Wood Elf")),
        ("BODY", 0, [("NAME", text("cu")), ("MODL", text("a.nif")), ("FNAM", text("Wood Elf")),
                     ("BYDT", bytes([3, 0, 0, 0]))]),
    ])
    plugin = esm(tmp_path, "P.esp", [
        ("NPC_", 0, [("NAME", text("Fargoth")), ("RNAM", text("Wood Elf")), ("FLAG", b"\x01\x00\x00\x00")]),
        ("RACE", 0, race_subs("wood elf", flags=3)),
    ])
    merged = npc_bodies.merged_records([master, plugin])
    assert list(merged["npcs"]) == ["fargoth"]
    assert merged["npcs"]["fargoth"]["female"] is True
    assert list(merged["races"]) == ["wood elf"]
    assert merged["races"]["wood elf"]["beast"] is True
    assert list(merged["bodies"]) == ["cu"]


def test_check_all_counts_the_npc_it_resolves():
    npc = actor_survey.parse_npc(npc_record("meer", "Argonian", head="a_head", hair="a_hair",
                                            model="base_animKnA.nif"))
    part_list = [bodies.body_record(body_record("a_head", 0, "Argonian")),
                 bodies.body_record(body_record("a_hair", 1, "Argonian")),
                 bodies.body_record(body_record("a_chest", 3, "Argonian")),
                 bodies.body_record(body_record("a_feet", 9, "Argonian")),
                 bodies.body_record(body_record("a_tail", 14, "Argonian"))]
    race = actor_survey.parse_race(race_record("Argonian", flags=3, heights=(1.03, 1.0), weights=(1.1, 1.0)))
    records = {"npcs": {"meer": npc}, "bodies": {b["id"].lower(): b for b in part_list},
               "races": {"argonian": race}}
    have = {"meshes/base_animkna.nif", "meshes/a_head.nif", "meshes/a_hair.nif", "meshes/a_chest.nif",
            "meshes/a_feet.nif", "meshes/a_tail.nif"}
    summary = npc_bodies.check_all(records, lambda path: path in have)
    assert summary["npcs"] == 1 and summary["failed"] == 0 and summary["built"] == 1
    # Head, Hair, Cuirass, both feet and the tail: the feet and the tail of a beast race are its own parts.
    assert summary["parts"] == 6
    assert summary["models"] == 6
    assert npc_bodies.report_lines(summary) == [
        "npcs=1 built=1 failed=0 races=1 bodies=5 parts=6 models=6"]


def test_check_all_reports_the_part_and_the_skeleton_the_files_do_not_have():
    npc = actor_survey.parse_npc(npc_record("someone", "Nowhere", head="missing_head"))
    records = {"npcs": {"someone": npc}, "bodies": {}, "races": {}}
    summary = npc_bodies.check_all(records, lambda path: path == "meshes/base_anim.nif")
    assert summary["npcs"] == 1 and summary["failed"] == 1 and summary["built"] == 0
    failure = summary["failures"][0]
    assert failure["id"] == "someone"
    assert failure["reasons"] == ["no race Nowhere", "no parts"]
    # A record with a model of its own that the files do not have fails on its skeleton.
    other = actor_survey.parse_npc(npc_record("beast", "Khajiit", model="x/gone.nif"))
    race = actor_survey.parse_race(race_record("Khajiit", flags=3))
    second = npc_bodies.check_all({"npcs": {"beast": other}, "bodies": {}, "races": {"khajiit": race}},
                                  lambda path: False)
    assert second["failures"][0]["skeleton"] == "meshes/x/gone.nif"
    assert second["failures"][0]["reasons"] == ["no parts", "no skeleton meshes/x/gone.nif"]


def test_check_npc_gives_the_scale_of_the_race_and_the_models_of_its_parts():
    npc = actor_survey.parse_npc(npc_record("someone", "Orc"))
    part_list = [bodies.body_record(body_record("o_chest", 3, "Orc"))]
    race = actor_survey.parse_race(race_record("Orc", heights=(1.05, 1.05), weights=(1.35, 1.1)))
    result = npc_bodies.check_npc(npc, part_list, race, lambda path: True)
    assert result["scale"]["x"] == pytest.approx(1.35)
    assert result["scale"]["y"] == pytest.approx(1.35)
    assert result["scale"]["z"] == pytest.approx(1.05)
    assert result["skeleton"] == "meshes/base_anim.nif"
    assert result["models"] == ["meshes/o_chest.nif"]
    assert result["failures"] == []
