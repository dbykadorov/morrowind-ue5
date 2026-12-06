"""The load order of the quest tools (step 29 portion 2): merging records of several ESMs.

The rules are those of `ESMStore::load` of vendor/OpenMW-src/esmstore.cpp: a record of a later file
replaces the record of the same id (case-insensitive), a deleted record drops it, and the INFOs of a
topic written by several files follow the `readInfo` chain of dialogue.py. The fixtures are tiny
synthetic ESMs, so these tests run without the Morrowind data files.
"""
import struct

import dialogue
import esm_reader as er
import mwinterp
from esm_write import write_esm


def schd(name: str, locals_table: str) -> bytes:
    """One SCHD subrecord: the 32 byte script id and the five counts."""
    return name.encode("latin-1").ljust(32, b"\x00") + struct.pack("<5i", 0, 0, 0, 0, len(locals_table))


def scpt(name: str, source: str, locals_table: str = "", flags: int = 0) -> tuple:
    return ("SCPT", flags, [("SCHD", schd(name, locals_table)),
                            ("SCVR", locals_table.encode("latin-1")),
                            ("SCTX", source.encode("latin-1"))])


def npc(name: str, model: str, flags: int = 0) -> tuple:
    return ("NPC_", flags, [("NAME", name + "\x00"), ("MODL", model + "\x00")])


def dial(topic: str) -> tuple:
    return ("DIAL", 0, [("NAME", topic + "\x00"), ("DATA", bytes([4]))])  # 4 = journal


def info(info_id: str, prev: str, index: int, script: str) -> tuple:
    data = [("INAM", info_id + "\x00")]
    if prev:
        data.append(("PNAM", prev + "\x00"))
    data.append(("DATA", struct.pack("<ii4b", 0, index, -1, -1, -1, 0)))
    if script:
        data.append(("BNAM", script + "\x00"))
    return ("INFO", 0, data)


# --------------------------------------------------------------------------- records with an id


def test_object_index_of_a_load_order_replaces_and_deletes(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [npc("Alien", "alien.nif"), npc("Gone", "gone.nif")])
    write_esm(plugin, [npc("alien", "alien_tr.nif"), npc("Gone", "", flags=0x800)])

    one = er.build_object_index(base)
    assert one == {"alien": ("NPC_", "alien.nif"), "gone": ("NPC_", "gone.nif")}

    merged = er.build_object_index([base, plugin])
    assert merged == {"alien": ("NPC_", "alien_tr.nif")}, "the later file wins and a deleted record drops the id"
    assert er.build_object_index(plugin) == {"alien": ("NPC_", "alien_tr.nif")}, "one file still works"


def test_scpt_records_of_a_load_order_replace_the_same_id(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [scpt("Main", "if 1\n    journal quest 1\nendif\n"),
                     scpt("Extra", "if 1\nendif\n", "counter\x00")])
    write_esm(plugin, [scpt("main", "if 1\n    journal quest 2\nendif\n"),
                       scpt("Extra", "if 1\nendif\n", flags=0x800),
                       scpt("TribunalMain", "if 1\n    journal trib 1\nendif\n")])

    only_base = mwinterp.scpt_records(base)
    assert [s["id"] for s in only_base] == ["Main", "Extra"]

    scripts = mwinterp.scpt_records([base, plugin])
    ids = [s["id"].lower() for s in scripts]
    assert ids == ["main", "tribunalmain"], "the later file replaces the id it repeats, a deleted SCPT drops it"
    assert "journal quest 2" in scripts[0]["text"], "the script of the later file is the one that counts"


def test_scpt_attachments_of_a_load_order_use_the_last_record(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [scpt("OldScript", "if 1\nendif\n"),
                     ("NPC_", 0, [("NAME", "Saddha\x00"), ("SCRI", "OldScript\x00")])])
    write_esm(plugin, [scpt("OldScript", "if 1\nendif\n"),
                       ("NPC_", 0, [("NAME", "saddha\x00"), ("SCRI", "NewScript\x00")])])

    one = mwinterp.scpt_attachments(base)
    assert one["oldscript"]["objects"] == 1
    merged = mwinterp.scpt_attachments([base, plugin])
    assert "oldscript" not in merged, "the record of the later file names the script that counts"
    assert merged["newscript"]["objects"] == 1


def test_globals_of_a_load_order_replace_the_same_id(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [("GLOB", 0, [("NAME", "FreedSlavesCounter\x00"),
                                  ("FNAM", b"f\x00"), ("FLTV", struct.pack("<f", 1.0))])])
    write_esm(plugin, [("GLOB", 0, [("NAME", "freedslavescounter\x00"),
                                    ("FNAM", b"f\x00"), ("FLTV", struct.pack("<f", 42.0))])])

    assert er.read_globals([base])["freedslavescounter"]["value"] == 1.0
    assert er.read_globals([base, plugin])["freedslavescounter"]["value"] == 42.0


# --------------------------------------------------------------------------- dialogue across two files


def test_dialogue_chain_of_two_files_keeps_both_files(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [dial("Twin Lamps"),
                     info("a", "", 10, "Journal TwinLamps 10"),
                     info("b", "a", 50, "Journal TwinLamps 50")])
    write_esm(plugin, [dial("Twin Lamps"),
                       info("c", "b", 100, "Journal TwinLamps 100")])

    one = dialogue.DialogueStore.from_esm(base)
    assert [i["id"] for i in one.infos_of("Twin Lamps")] == ["a", "b"]

    store = dialogue.DialogueStore.from_esms([base, plugin])
    assert [i["id"] for i in store.infos_of("Twin Lamps")] == ["a", "b", "c"]
    assert store.counts["dial"] == 2, "the topic is written by both files but stored once"
    assert store.merges["twin lamps"] == [False, False, True], "readInfo gets merge=esm.getIndex()!=0"


def test_a_later_file_replaces_an_info_of_the_same_id(tmp_path):
    base = tmp_path / "base.esm"
    plugin = tmp_path / "plugin.esm"
    write_esm(base, [dial("Mournhold"), info("x", "", 10, "Journal Mournhold 10")])
    write_esm(plugin, [dial("Mournhold"), info("x", "", 20, "Journal Mournhold 20")])

    store = dialogue.DialogueStore.from_esms([base, plugin])
    infos = store.infos_of("Mournhold")
    assert len(infos) == 1 and infos[0]["journal_index"] == 20


# --------------------------------------------------------------------------- the CLI and the report field


def test_survey_report_esm_is_the_list_of_the_load_order(tmp_path):
    import quest_survey

    paths = quest_survey._load_order(tmp_path / "base.esm")
    assert paths == [tmp_path / "base.esm"], "one path still gives a one file load order"
    names = quest_survey._load_order([tmp_path / "a.esm", tmp_path / "b.esm"])
    assert [p.name for p in names] == ["a.esm", "b.esm"]


def test_cli_default_reads_every_source_esm(tmp_path, monkeypatch):
    """The default of both tools is the whole config source_esms list, not the first file."""
    import json
    import quest_routes
    import quest_survey

    names = ["Base.esm", "Second.esm", "Third.esm"]
    (tmp_path / "config").mkdir()
    (tmp_path / "runtime" / "mw").mkdir(parents=True)
    for name in names:
        (tmp_path / "runtime" / "mw" / name).touch()
    (tmp_path / "config" / "paths.json").write_text(json.dumps({"source_esms": names}), encoding="utf-8")
    monkeypatch.setattr(quest_survey, "REPO", tmp_path)
    monkeypatch.setattr(quest_routes, "REPO", tmp_path)

    seen = {}

    def fake_survey(esms, prefix=None):
        seen["survey"] = [p.name for p in esms]
        return {"totals": {}, "quests": [], "unsupported_names": {}}

    def fake_build(planner, only=None, limit=0):
        seen["routes"] = [p.name for p in planner.esms]
        return {"totals": {}, "quests": [], "esm": [p.name for p in planner.esms]}

    monkeypatch.setattr(quest_survey, "survey", fake_survey)
    monkeypatch.setattr(quest_survey, "report_text", lambda out: "")
    monkeypatch.setattr(quest_routes, "build", fake_build)
    monkeypatch.setattr(quest_routes, "first_set", lambda quests: [])
    monkeypatch.setattr(quest_routes, "report_text", lambda out, first: "")
    monkeypatch.setattr(quest_routes, "write_reports", lambda out, first, prefix, set_path: None)
    monkeypatch.setattr(quest_routes, "Planner", lambda esms, report, **kwargs: type("P", (), {"esms": esms})())

    survey_path = tmp_path / "survey.json"
    survey_path.write_text(json.dumps({"esm": names, "quests": []}), encoding="utf-8")

    assert quest_survey.main(["quest_survey.py", "--out", str(tmp_path / "s")]) == 0
    assert quest_routes.main(["quest_routes.py", "--survey", str(survey_path),
                             "--out", str(tmp_path / "r")]) == 0
    assert seen["survey"] == names
    assert seen["routes"] == names
