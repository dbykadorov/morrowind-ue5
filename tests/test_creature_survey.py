import struct

import pytest

import creature_survey as cs

IDENTITY9 = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def nstr(value):
    """A NIF string: a uint32 length and the bytes, with no terminating NUL."""
    raw = value.encode("latin-1")
    return struct.pack("<I", len(raw)) + raw


def floats(values):
    return struct.pack(f"<{len(values)}f", *values)


def link(index):
    return struct.pack("<i", index)


def links(items):
    return struct.pack("<I", len(items)) + b"".join(link(item) for item in items)


def flag(value):
    """A NIF bool: a whole uint32, as es3 reads it."""
    return struct.pack("<I", 1 if value else 0)


def node_block(name, children=(), translation=(0.0, 0.0, 0.0), scale=1.0, rotation=IDENTITY9, box=None):
    """A NiNode block: class name, the NiObjectNET and NiAVObject fields, then children and effects."""
    body = nstr(name) + link(-1) + link(-1) + struct.pack("<H", 0)
    body += floats(translation) + floats(rotation) + floats([scale]) + floats((0.0, 0.0, 0.0))
    body += links([])
    if box is None:
        body += flag(False)
    else:
        center, extents = box
        body += flag(True) + struct.pack("<i", cs.NIF_BOUND_BOX)
        body += floats(center) + floats(IDENTITY9) + floats(extents)
    return nstr("NiNode") + body + links(children) + links([])


def shape_block(name, data, skin=-1, translation=(0.0, 0.0, 0.0), scale=1.0):
    """A NiTriShape block: the node fields and then the data and skin links."""
    body = nstr(name) + link(-1) + link(-1) + struct.pack("<H", 0)
    body += floats(translation) + floats(IDENTITY9) + floats([scale]) + floats((0.0, 0.0, 0.0))
    body += links([]) + flag(False)
    return nstr("NiTriShape") + body + link(data) + link(skin)


def shape_data_block(vertices, triangles, center=(0.0, 0.0, 0.0), radius=0.0):
    """A NiTriShapeData block: the vertex array, the stored bounding sphere and the triangle indices."""
    body = struct.pack("<H", len(vertices)) + flag(bool(vertices)) + floats([c for p in vertices for c in p])
    body += flag(False)
    body += floats(center) + floats([radius])
    body += flag(False)
    body += struct.pack("<H", 0) + flag(False)
    body += struct.pack("<H", len(triangles)) + struct.pack("<I", 3 * len(triangles))
    body += b"".join(struct.pack("<3H", *tri) for tri in triangles)
    body += struct.pack("<H", 0)
    return nstr("NiTriShapeData") + body


def skin_instance_block(data, root, bones):
    return nstr("NiSkinInstance") + link(data) + link(root) + links(bones)


def skin_data_block(bones):
    """A NiSkinData block: the skin transform, then one entry per bone (transform, bound, weights)."""
    body = floats(IDENTITY9) + floats((0.0, 0.0, 0.0)) + floats([1.0])
    body += struct.pack("<I", len(bones)) + link(-1)
    for transform, weights in bones:
        body += floats(transform.get("rotation", IDENTITY9))
        body += floats(transform.get("translation", (0.0, 0.0, 0.0)))
        body += floats([transform.get("scale", 1.0)])
        body += floats((0.0, 0.0, 0.0)) + floats([0.0])
        body += struct.pack("<H", len(weights))
        body += b"".join(struct.pack("<Hf", vertex, weight) for vertex, weight in weights)
    return nstr("NiSkinData") + body


def nif(blocks, roots=(0,)):
    """A whole NetImmerse 4.0.0.2 file: header, block count, blocks and the root link table."""
    return (cs.NIF_HEADER + struct.pack("<II", cs.NIF_VERSION, len(blocks)) + b"".join(blocks)
            + links(roots))


CREATURE_BYTES = (sub("NAME", b"mudcrab\x00")
                  + sub("MODL", b"r\\CaveMudcrab.NIF\x00")
                  + sub("CNAM", b"crab\x00")
                  + sub("FNAM", b"Mudcrab\x00")
                  + sub("SCRI", b"swimrunattack\x00")
                  + sub("NPDT", struct.pack("<24i", *([7] + [0] * 23)))
                  + sub("FLAG", struct.pack("<I", 0x0028))
                  + sub("NPCS", struct.pack("<i", 0) + b"spell\x00".ljust(32, b"\x00"))
                  + sub("NPCO", struct.pack("<i", 1) + b"crab_meat\x00".ljust(32, b"\x00"))
                  + sub("AI_W", b"\x00" * 14))

LEVELED_BYTES = (sub("NAME", b"ex_shore_all_lev+0\x00")
                 + sub("DATA", struct.pack("<I", 1))
                 + sub("NNAM", b"\x19")
                 + sub("INDX", struct.pack("<i", 2))
                 + sub("CNAM", b"mudcrab\x00") + sub("INTV", struct.pack("<h", 3))
                 + sub("CNAM", b"cliff racer\x00") + sub("INTV", struct.pack("<h", 7)))


# --------------------------------------------------------------------------- records


def test_parse_creature_record_reads_the_crea_subrecords():
    assert cs.parse_creature_record(CREATURE_BYTES) == {
        "id": "mudcrab",
        "name": "Mudcrab",
        "model": "r\\CaveMudcrab.NIF",
        "race": "crab",
        "script": "swimrunattack",
        "flags": 0x0028,
        "npdt": [7] + [0] * 23,
        "scale": 1.0,
        "has_scale": False,
        "spells": 1,
        "items": ["crab_meat"],
        "packages": 1,
    }


def test_parse_creature_record_without_subrecords_gives_defaults():
    assert cs.parse_creature_record(b"") == {
        "id": "", "name": "", "model": "", "race": "", "script": "", "flags": 0, "npdt": [],
        "scale": 1.0, "has_scale": False, "spells": 0, "items": [], "packages": 0,
    }


def test_parse_creature_record_keeps_a_scale_of_its_own():
    data = CREATURE_BYTES + sub("XSCL", struct.pack("<f", 1.5))
    rec = cs.parse_creature_record(data)
    assert (rec["scale"], rec["has_scale"]) == (1.5, True)


def test_creature_flags_names_the_bits_of_loadcrea():
    """The FLAG int32 of a CREA record by the Flags enum of vendor/OpenMW-src/loadcrea.hpp."""
    assert cs.creature_flags(0x0028) == {
        "bipedal": False, "respawn": False, "weapon": False, "base": True, "swims": False, "flies": True,
        "walks": False, "essential": False, "other": [],
    }
    # 0x18 is what a slaughterfish of Morrowind.esm carries: swims, and the Base bit every actor of a Bethesda
    # file sets - not Essential, which sits at 0x80.
    assert cs.creature_flags(0x0018)["swims"] and cs.creature_flags(0x0018)["base"]
    assert not cs.creature_flags(0x0018)["essential"]
    assert cs.creature_flags(0x0080)["essential"]
    assert cs.creature_flags(0x0040)["walks"]


def test_creature_flags_keeps_the_bits_above_the_eight_of_loadcrea():
    assert cs.creature_flags(0x0C08)["other"] == ["0x0400", "0x0800"]
    assert not any(cs.creature_flags(bit)["other"] for bit in (0x0001, 0x0002, 0x0004, 0x0008,
                                                               0x0010, 0x0020, 0x0040, 0x0080))


def test_parse_leveled_list_pairs_each_cnam_with_the_intv_after_it():
    assert cs.parse_leveled_list(LEVELED_BYTES) == {
        "id": "ex_shore_all_lev+0",
        "flags": 1,
        "chance_none": 25,
        "entries": [(3, "mudcrab"), (7, "cliff racer")],
    }


def test_parse_leveled_list_ignores_an_entry_without_a_level():
    assert cs.parse_leveled_list(sub("NAME", b"l\x00") + sub("CNAM", b"x\x00"))["entries"] == []


# --------------------------------------------------------------------------- NIF


def test_scan_nif_walks_every_block_and_skips_the_types_it_does_not_parse():
    blob = nif([
        node_block("Root", children=(1, 3)),
        shape_block("Tri 0", data=2),
        shape_data_block([(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (0.0, 20.0, 0.0)], [(0, 1, 2)]),
        nstr("NiStringExtraData") + nstr("TCTB") + nstr("some text") + b"\x00\x00\x00\x00",
    ])
    scan = cs.scan_nif(blob)
    assert [block["type"] for block in scan["blocks"]] == [
        "NiNode", "NiTriShape", "NiTriShapeData", "NiStringExtraData"]
    assert scan["roots"] == [0]
    assert scan["blocks"][0]["record"]["children"] == [1, 3]
    assert scan["blocks"][3]["record"] is None


def test_scan_nif_rejects_a_file_that_is_not_netimmerse_4():
    with pytest.raises(cs.NifError):
        cs.scan_nif(b"NETIMFV0101\x00" + struct.pack("<II", cs.NIF_VERSION, 0))


def test_scan_nif_rejects_another_version():
    with pytest.raises(cs.NifError):
        cs.scan_nif(cs.NIF_HEADER + struct.pack("<II", 0x0A010000, 0) + links([0]))


def test_scan_nif_rejects_a_walk_that_misses_a_block():
    # The file holds one block and a tail that is not the root table: the walk ends before the table.
    blob = cs.NIF_HEADER + struct.pack("<II", cs.NIF_VERSION, 1) + node_block("Root") + b"\x00" * 8 + links([0])
    with pytest.raises(cs.NifError):
        cs.scan_nif(blob)


def test_model_facts_measures_the_bind_pose_of_a_shape_without_a_skin():
    blob = nif([
        node_block("Root", children=(1,)),
        shape_block("Tri 0", data=2, translation=(0.0, 0.0, 50.0)),
        shape_data_block([(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (0.0, 20.0, 30.0)], [(0, 1, 2), (0, 1, 2)]),
    ])
    facts = cs.model_facts(cs.scan_nif(blob))
    assert facts["shapes"] == 1
    assert facts["skinned_shapes"] == 0
    assert facts["vertices"] == 3
    assert facts["triangles"] == 2
    assert facts["size"] == [10.0, 20.0, 30.0]
    assert facts["height"] == 30.0
    assert facts["root_collision_nodes"] == 0


def test_model_facts_places_a_skinned_shape_by_its_bone():
    blob = nif([
        node_block("Root", children=(1, 5)),
        shape_block("Tri 0", data=2, skin=3),
        shape_data_block([(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (0.0, 20.0, 30.0)], [(0, 1, 2)]),
        skin_instance_block(data=4, root=0, bones=[5]),
        skin_data_block([({"translation": (0.0, 0.0, 100.0)}, [(0, 1.0), (1, 1.0), (2, 1.0)])]),
        node_block("Bip01", children=(), translation=(0.0, 0.0, 100.0)),
    ])
    facts = cs.model_facts(cs.scan_nif(blob))
    assert facts["skinned_shapes"] == 1
    assert facts["bones"] == 1
    # The bone sits 100 up, so the bind pose of the shape is 100 up as well: its own node transform is not used.
    assert facts["size"] == [10.0, 20.0, 30.0]


def test_model_facts_counts_a_root_collision_node_and_its_shapes():
    blob = nif([
        nstr("RootCollisionNode") + nstr("") + link(-1) + link(-1) + struct.pack("<H", 0)
        + floats((0.0, 0.0, 0.0)) + floats(IDENTITY9) + floats([1.0]) + floats((0.0, 0.0, 0.0))
        + links([]) + flag(False) + links([1]) + links([]),
        shape_block("CollisionTri 0", data=-1),
    ])
    facts = cs.model_facts(cs.scan_nif(blob))
    assert facts["root_collision_nodes"] == 1
    assert facts["collision_shapes"] == 1


def test_model_facts_moves_a_stored_box_bound_with_its_node():
    blob = nif([
        node_block("Root", children=(1,), translation=(0.0, 0.0, 10.0), scale=2.0),
        node_block("Bounding Box", box=((0.0, 0.0, 50.0), (10.0, 20.0, 30.0))),
    ])
    facts = cs.model_facts(cs.scan_nif(blob))
    assert facts["box_bounds"] == 1
    assert facts["bounds"] == [{"node": "Bounding Box", "scale": 2.0, "center": [0.0, 0.0, 110.0],
                                "half": [20.0, 40.0, 60.0]}]
    assert facts["bound_box"] == {"center": [0.0, 0.0, 110.0], "half": [20.0, 40.0, 60.0],
                                  "size": [40.0, 80.0, 120.0]}


def test_union_box_of_no_box_is_empty():
    assert cs._union_box([]) == {}


def test_compare_with_reference_agrees_on_the_bind_pose_box():
    models = {"meshes/x.nif": {"shapes": 1, "vertices": 3, "size": [10.0, 20.0, 30.0]}}
    reference = {"meshes/x.nif": {"shapes": [{"points": [[0.0, 0.0, 0.0], [10.0, 0.0, 0.0], [0.0, 20.0, 30.0]]}]}}
    assert cs.compare_with_reference(models, reference) == {"checked": 1, "same": 1, "differences": []}


def test_compare_with_reference_reports_a_box_that_does_not_match():
    models = {"meshes/x.nif": {"shapes": 1, "vertices": 3, "size": [10.0, 20.0, 30.0]},
              "meshes/y.nif": {"shapes": 2, "vertices": 6, "size": [1.0, 1.0, 1.0]}}
    reference = {"meshes/x.nif": {"shapes": [{"points": [[0.0, 0.0, 0.0], [10.0, 0.0, 0.0]]}]},
                 "meshes/z.nif": {"error": "not found"}}
    check = cs.compare_with_reference(models, reference)
    assert check["checked"] == 1 and check["same"] == 0
    assert [item["model"] for item in check["differences"]] == ["meshes/x.nif", "meshes/y.nif"]


def test_roots_table_finds_the_table_by_its_own_count():
    blob = nif([node_block("Root")], roots=(0,))
    table = cs._roots_table(blob, 1)
    assert table is not None and table[1] == [0]
    assert table[0] + 4 + 4 == len(blob)


# --------------------------------------------------------------------------- the game's ESM


@pytest.fixture(scope="module")
def result(data_dir):
    return cs.survey(data_dir, "Morrowind.esm")


@pytest.mark.data
def test_morrowind_creature_counts(result):
    counts = result["counts"]
    assert counts["creature_records"] == 260
    assert counts["leveled_records"] == 116
    assert counts["exterior_cells"] == 1404
    assert counts["interior_cells"] == 1134
    assert counts["creature_refs"] == 7215
    assert counts["creature_refs_exterior"] + counts["creature_refs_interior"] == counts["creature_refs"]
    assert counts["leveled_refs"] == 6352
    assert counts["refs_per_cell_max"] == 20
    assert counts["cells_with_creatures"] == 1444
    assert counts["creatures_with_a_scale_of_their_own"] == 0
    assert counts["seyda_neen_island_refs"] == 58


@pytest.mark.data
def test_morrowind_creature_models_all_read(result):
    models = result["models"]
    assert len(models) == 51
    assert not [model for model, facts in models.items() if "error" in facts]
    assert all(facts["root_collision_nodes"] == 0 for facts in models.values())
    assert all(facts["box_bounds"] == 1 for facts in models.values())


@pytest.mark.data
def test_morrowind_mudcrab_mesh(result):
    crab = result["models"]["meshes/r/cavemudcrab.nif"]
    assert crab["shapes"] == 6
    assert crab["skinned_shapes"] == 6
    assert crab["vertices"] == 1507
    assert crab["size"] == [152.0, 160.3, 87.1]
    assert crab["bound_box"]["half"] == [67.3, 81.4, 40.6]
    assert crab["bound_box"]["center"] == [0.0, 25.7, 40.7]


@pytest.mark.data
def test_morrowind_base_bit_is_set_on_every_creature_and_essential_is_rare(result):
    """loadcrea.hpp: 0x08 is Base ("set for every actor in Bethesda ESMs"), Essential is 0x80."""
    assert all(rec["flags"] & 0x0008 for rec in result["creatures"].values())
    essential = sorted(cid for cid, rec in result["creatures"].items() if rec["flags"] & 0x0080)
    assert essential == ["vivec_god", "yagrum bagarn"]
    assert not any(rec["flags"] & 0x0100 or rec["flags"] & 0x0200 for rec in result["creatures"].values())


@pytest.mark.data
def test_morrowind_slaughterfish_swims_and_is_not_essential(result):
    """The creature the old flag table got wrong: a slaughterfish is not an essential actor."""
    flags = result["creatures"]["slaughterfish"]["flags"]
    named = cs.creature_flags(flags)
    assert named["swims"] and named["base"]
    assert not named["essential"]


@pytest.mark.data
def test_morrowind_most_creature_lists_set_the_all_levels_flag(result):
    """loadlevlist.hpp: CreatureLevList::AllLevels is 0x01, and 101 of the 116 LEVC records of the file set it."""
    values = {rec["flags"] for rec in result["leveled"].values()}
    assert values == {0, 1}
    assert len(result["leveled"]) == 116
    assert sum(1 for rec in result["leveled"].values() if rec["flags"] & 0x01) == 101
    # The 0x02 that is AllLevels in an item list is set by no creature list of the file.
    assert not any(rec["flags"] & 0x02 for rec in result["leveled"].values())
    # At the level of a new game the flag changes nothing here: no entry of the file stands below level 1, so
    # every entry the player reaches has the same level and both rules pick out of the same set.
    assert min(level for rec in result["leveled"].values() for level, _ in rec["entries"]) == 1


@pytest.mark.data
def test_morrowind_leveled_lists_name_creatures_and_cattle(result):
    counts = result["counts"]
    assert counts["leveled_entries"] == 1030
    # Cattle are NPC_ records, not CREA: a leveled creature list can name them.
    assert counts["leveled_entries_naming_npc"] == 28
    assert counts["leveled_entries_naming_nothing"] == 0
    assert counts["lists_inside_lists"] == 0


@pytest.mark.data
def test_render_markdown_reports_the_three_sections(result):
    text = cs.render_markdown(result)
    for heading in ("## 1. Records and references", "## 2. The mesh of every creature model",
                    "## 3. Actor collision", "## 4. What the survey could not settle"):
        assert heading in text
    assert "meshes/r/cavemudcrab.nif" in text
