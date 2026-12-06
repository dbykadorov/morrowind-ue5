import struct

import bodies
import actor_survey


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    """A subrecord payload: the bytes of the string with its terminating NUL."""
    return value.encode("latin-1") + b"\x00"


def body(rec_id, part, race="Dark Elf", female=False, type_=0, vampire=False, not_playable=False, model=None):
    """A BODY record: the id, the model (by default one made from the id) and the four BYDT bytes."""
    flags = (1 if female else 0) | (2 if not_playable else 0)
    return (sub("NAME", text(rec_id))
            + sub("MODL", text((rec_id if model is None else model) + ".nif"))
            + sub("FNAM", text(race))
            + sub("BYDT", bytes([part, 1 if vampire else 0, flags, type_])))


def npc(rec_id, race, female=False, head="", hair=""):
    """A NPC_ record: the id, the race, the sex and the ids of the head and the hair."""
    return (sub("NAME", text(rec_id)) + sub("RNAM", text(race))
            + sub("BNAM", text(head)) + sub("KNAM", text(hair))
            + sub("FLAG", struct.pack("<I", 0x0001 if female else 0x0000)))


def record(data):
    """The parsed form bodies works on."""
    return bodies.body_record(data)


def npc_of(data):
    return actor_survey.parse_npc(data)


def test_parts_list_covers_every_part_reference_type():
    assert [part["type"] for part in bodies.PARTS] == [
        "Head", "Hair", "Neck", "Cuirass", "Groin", "Skirt", "RHand", "LHand", "RWrist", "LWrist", "Shield",
        "RForearm", "LForearm", "RUpperarm", "LUpperarm", "RFoot", "LFoot", "RAnkle", "LAnkle", "RKnee", "LKnee",
        "RLeg", "LLeg", "RPauldron", "LPauldron", "Weapon", "Tail"]
    assert bodies.PARTS[0] == {"type": "Head", "bone": "Head", "filter": "Head"}
    # The filter of a part is its attach bone, except for the hair.
    assert bodies.PARTS[1] == {"type": "Hair", "bone": "Head", "filter": "hair"}
    assert all(part["filter"] == part["bone"] for part in bodies.PARTS if part["type"] != "Hair")


def test_body_record_adds_the_not_playable_flag():
    rec = record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST))
    assert rec == {"id": "b_m_dark elf_m_cu_00", "model": "b_m_dark elf_m_cu_00.nif", "race": "Dark Elf",
                   "part": 3, "vampire": False, "female": False, "type": 0, "not_playable": False}
    assert record(body("x", 3, not_playable=True))["not_playable"] is True
    assert record(body("x", 3, female=True))["female"] is True
    # A BYDT shorter than its four bytes leaves every default in place.
    assert record(sub("NAME", text("x")) + sub("BYDT", bytes([3, 0, 3])))["not_playable"] is False


def test_parse_body_flags_reads_both_bits_of_the_bydt_flags():
    assert bodies.parse_body_flags(sub("BYDT", bytes([3, 0, 0x02, 0]))) == {"female": False, "not_playable": True}
    assert bodies.parse_body_flags(sub("BYDT", bytes([3, 0, 0x03, 0]))) == {"female": True, "not_playable": True}
    assert bodies.parse_body_flags(b"") == {"female": False, "not_playable": False}


def test_male_npc_takes_the_male_parts():
    bodies_ = [record(body("b_m_dark elf_m_ne_00", bodies.BODY_PART_NECK)),
               record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {"Neck": "b_m_dark elf_m_ne_00",
                                                               "Cuirass": "b_m_dark elf_m_cu_00"}


def test_female_npc_takes_the_female_parts():
    bodies_ = [record(body("b_m_dark elf_f_cu_00", bodies.BODY_PART_CHEST, female=True)),
               record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST))]
    assert bodies.choose_parts(bodies_, "Dark Elf", True) == {"Cuirass": "b_m_dark elf_f_cu_00"}


def test_female_npc_falls_back_to_a_male_part_only_in_an_empty_slot():
    # The male hand record comes first in id order and fills both hands; the female one only replaces them.
    male_first = [record(body("a_male_hand", bodies.BODY_PART_HAND)),
                  record(body("b_female_hand", bodies.BODY_PART_HAND, female=True))]
    assert bodies.choose_parts(male_first, "Dark Elf", True) == {"RHand": "b_female_hand", "LHand": "b_female_hand"}
    # A slot the female records leave empty keeps the male part; a female part is never taken by a male NPC.
    female_wrist = [record(body("a_male_hand", bodies.BODY_PART_HAND)),
                    record(body("z_female_wrist", bodies.BODY_PART_WRIST, female=True))]
    assert bodies.choose_parts(female_wrist, "Dark Elf", True) == {"RHand": "a_male_hand", "LHand": "a_male_hand",
                                                                   "RWrist": "z_female_wrist",
                                                                   "LWrist": "z_female_wrist"}
    # A male NPC takes no female part at all.
    assert bodies.choose_parts(female_wrist, "Dark Elf", False) == {"RHand": "a_male_hand", "LHand": "a_male_hand"}


def test_female_part_never_dresses_a_male_npc():
    bodies_ = [record(body("b_m_dark elf_f_cu_00", bodies.BODY_PART_CHEST, female=True))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}


def test_not_playable_record_is_skipped():
    bodies_ = [record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST, not_playable=True))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}


def test_first_person_record_is_skipped():
    bodies_ = [record(body("b_m_dark elf_m_cu_00_1st", bodies.BODY_PART_CHEST))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}
    # The suffix decides, whatever its case.
    assert bodies.choose_parts([record(body("cu_1ST", bodies.BODY_PART_CHEST))], "Dark Elf", False) == {}


def test_last_record_in_id_order_wins_for_the_same_sex():
    bodies_ = [record(body("b_belt", bodies.BODY_PART_GROIN)),
               record(body("a_belt", bodies.BODY_PART_GROIN)),
               record(body("c_belt", bodies.BODY_PART_GROIN))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {"Groin": "c_belt"}
    # The order of the ids is the order of the lower-cased ids.
    mixed = [record(body("Belt", bodies.BODY_PART_GROIN)), record(body("a_belt", bodies.BODY_PART_GROIN))]
    assert bodies.choose_parts(mixed, "Dark Elf", False) == {"Groin": "Belt"}


def test_record_of_another_race_is_skipped():
    bodies_ = [record(body("b_m_imperial_m_cu_00", bodies.BODY_PART_CHEST, race="Imperial"))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}
    # The race is compared without regard to case.
    other = [record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST, race="DARK ELF"))]
    assert bodies.choose_parts(other, "Dark Elf", False) == {"Cuirass": "b_m_dark elf_m_cu_00"}


def test_record_of_clothing_or_armour_is_skipped():
    for type_ in (1, 2, 3):
        bodies_ = [record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST, type_=type_))]
        assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}
    # A record without a BYDT has no type at all.
    assert bodies.choose_parts([{"id": "no_bydt", "model": "", "race": "Dark Elf", "part": 3,
                                 "vampire": False, "female": False, "type": -1, "not_playable": False}],
                               "Dark Elf", False) == {}


def test_head_and_hair_records_are_not_chosen_by_part():
    bodies_ = [record(body("n_head_01", bodies.BODY_PART_HEAD)), record(body("n_hair_01", bodies.BODY_PART_HAIR))]
    assert bodies.choose_parts(bodies_, "Dark Elf", False) == {}


def test_a_part_of_the_body_fills_every_part_reference_type_it_covers():
    bodies_ = [record(body("hand", bodies.BODY_PART_HAND)), record(body("upperleg", bodies.BODY_PART_UPPERLEG)),
               record(body("tail", bodies.BODY_PART_TAIL))]
    chosen = bodies.choose_parts(bodies_, "Dark Elf", False)
    assert chosen == {"RHand": "hand", "LHand": "hand", "RLeg": "upperleg", "LLeg": "upperleg", "Tail": "tail"}


def test_npc_parts_adds_the_head_and_the_hair_of_the_npc_record():
    bodies_ = [record(body("b_n_dark elf_m_head_01", bodies.BODY_PART_HEAD)),
               record(body("b_n_dark elf_m_hair_01", bodies.BODY_PART_HAIR)),
               record(body("b_m_dark elf_m_ne_00", bodies.BODY_PART_NECK)),
               record(body("b_m_dark elf_m_hands_00", bodies.BODY_PART_HAND))]
    parts = bodies.npc_parts(npc_of(npc("someone", "Dark Elf", head="B_N_Dark Elf_M_Head_01",
                                        hair="b_n_dark elf_m_hair_01")), bodies_)
    assert [(part["type"], part["body"]) for part in parts] == [("Head", "b_n_dark elf_m_head_01"),
                                                                ("Hair", "b_n_dark elf_m_hair_01"),
                                                                ("Neck", "b_m_dark elf_m_ne_00"),
                                                                ("RHand", "b_m_dark elf_m_hands_00"),
                                                                ("LHand", "b_m_dark elf_m_hands_00")]
    assert parts[0] == {"type": "Head", "body": "b_n_dark elf_m_head_01", "model": "meshes/b_n_dark elf_m_head_01.nif",
                        "bone": "Head", "filter": "Head"}
    assert parts[1]["filter"] == "hair"
    assert parts[3]["bone"] == "Right Hand"


def test_npc_parts_keeps_the_order_of_parts():
    bodies_ = [record(body("tail", bodies.BODY_PART_TAIL)), record(body("cu", bodies.BODY_PART_CHEST)),
               record(body("head", bodies.BODY_PART_HEAD))]
    parts = bodies.npc_parts(npc_of(npc("someone", "Dark Elf", head="head")), bodies_)
    assert [part["type"] for part in parts] == ["Head", "Cuirass", "Tail"]


def test_npc_parts_leaves_out_a_head_or_hair_without_a_body_record():
    bodies_ = [record(body("b_m_dark elf_m_cu_00", bodies.BODY_PART_CHEST))]
    parts = bodies.npc_parts(npc_of(npc("someone", "Dark Elf", head="missing_head", hair="missing_hair")), bodies_)
    assert [part["type"] for part in parts] == ["Cuirass"]


def test_npc_parts_without_a_body_record_gives_nothing():
    assert bodies.npc_parts(npc_of(npc("someone", "Dark Elf")), []) == []


def race(race_id, beast=False, heights=(1.0, 1.0), weights=(1.0, 1.0)):
    """A RACE record as actor_survey.parse_race gives it."""
    return {"id": race_id, "name": race_id, "playable": True, "beast": beast,
            "height": {"male": heights[0], "female": heights[1]},
            "weight": {"male": weights[0], "female": weights[1]}, "parts": []}


def test_a_beast_race_is_skinned_to_the_beast_skeleton_whatever_its_sex():
    beast = race("Khajiit", beast=True)
    assert bodies.race_skeleton(beast, False) == "meshes/base_animkna.nif"
    assert bodies.race_skeleton(beast, True) == "meshes/base_animkna.nif"
    assert bodies.race_skeleton(race("Imperial"), False) == "meshes/base_anim.nif"
    assert bodies.race_skeleton(race("Imperial"), True) == "meshes/base_anim_female.nif"


def test_an_npc_with_a_model_of_its_own_is_skinned_to_that_model():
    """A record with MODL (Vivec, every beast NPC of Morrowind.esm) keeps it as its skeleton."""
    npc_rec = {"id": "vivec", "race": "Dark Elf", "female": False, "model": r"Characters\V\V0\Vivec.NIF"}
    assert bodies.npc_skeleton(npc_rec, race("Dark Elf")) == "meshes/characters/v/v0/vivec.nif"
    beast_npc = {"id": "meer", "race": "Argonian", "female": False, "model": "base_animKnA.nif"}
    assert bodies.npc_skeleton(beast_npc, race("Argonian", beast=True)) == "meshes/base_animkna.nif"
    # Without a model the race decides.
    assert bodies.npc_skeleton({"id": "fargoth", "race": "Wood Elf", "female": True},
                               race("Wood Elf")) == "meshes/base_anim_female.nif"


# --- the animation sources of an actor (npcanimation.cpp updateNpcBase:515-524, runtime step 18) -----------

def test_a_man_takes_one_animation_source_and_a_woman_two():
    """The xbaseanim KF first, then the KF of the skeleton the actor is skinned to. A woman's own KF has idle4,
    idle5 and walkforward and no idle, so her idle comes from the base skeleton - the last layer that has a group
    wins it (animation.cpp:815 play, "Look in reverse; last-inserted source has priority")."""
    man = {"id": "fargoth", "race": "Wood Elf", "female": False}
    woman = {"id": "als", "race": "Wood Elf", "female": True}
    assert bodies.npc_anim_sources(man, race("Wood Elf")) == ["meshes/xbase_anim.kf"]
    assert bodies.npc_anim_sources(woman, race("Wood Elf")) == ["meshes/xbase_anim.kf",
                                                                "meshes/xbase_anim_female.kf"]


def test_a_beast_npc_and_an_argonian_get_the_sources_of_the_game():
    """A beast race NPC has a model of its own (base_animKnA.nif) and an Argonian one more source."""
    meer = {"id": "meer", "race": "Khajiit", "female": False, "model": "base_animKnA.nif"}
    assert bodies.npc_anim_sources(meer, race("Khajiit", beast=True)) == ["meshes/xbase_anim.kf",
                                                                          "meshes/xbase_animkna.kf"]
    shaleez = {"id": "shaleez", "race": "Argonian", "female": True, "model": "base_animKnA.nif"}
    assert bodies.npc_anim_sources(shaleez, race("Argonian", beast=True)) == [
        "meshes/xbase_anim.kf", "meshes/xbase_animkna.kf", "meshes/xargonian_swimkna.kf"]
    # A model that is not the skeleton of the race keeps that skeleton as a layer between the base and itself.
    vivec = {"id": "vivec", "race": "Dark Elf", "female": False, "model": r"Characters\V\V0\Vivec.NIF"}
    assert bodies.npc_anim_sources(vivec, race("Dark Elf")) == ["meshes/xbase_anim.kf",
                                                                "meshes/characters/v/v0/xvivec.kf"]
    viveca = {"id": "vivec", "race": "Argonian", "female": False, "model": r"Characters\V\V0\Vivec.NIF"}
    assert bodies.npc_anim_sources(viveca, race("Argonian", beast=True)) == [
        "meshes/xbase_anim.kf", "meshes/xbase_animkna.kf", "meshes/characters/v/v0/xvivec.kf",
        "meshes/xargonian_swimkna.kf"]


def test_a_source_the_files_do_not_have_is_no_source():
    """addSingleAnimSource returns when the archives have no such KF (animation.cpp:628 addSingleAnimSource)."""
    vivec = {"id": "vivec", "race": "Dark Elf", "female": False, "model": r"Characters\V\V0\Vivec.NIF"}
    only_base = {"meshes/xbase_anim.kf"}
    assert bodies.npc_anim_sources(vivec, race("Dark Elf"), exists=only_base.__contains__) == [
        "meshes/xbase_anim.kf"]
    assert bodies.npc_anim_sources(vivec, race("Dark Elf"),
                                   exists={"meshes/characters/v/v0/xvivec.kf"}.__contains__) == [
        "meshes/characters/v/v0/xvivec.kf"]


def test_a_creature_is_animated_by_its_own_kf():
    """creatureanimation.cpp:39: the model of the record is its own skeleton and its own animation source."""
    assert bodies.creature_anim_sources("meshes/r/cavemudcrab.nif") == ["meshes/r/xcavemudcrab.kf"]
    assert bodies.creature_anim_sources("meshes/r/cavemudcrab.nif", exists=set().__contains__) == []


def test_the_height_of_a_race_scales_z_and_its_weight_scales_x_and_y():
    scale = bodies.npc_scale(race("Orc", heights=(1.05, 1.05), weights=(1.35, 1.1)), False)
    assert scale == {"x": 1.35, "y": 1.35, "z": 1.05}
    female = bodies.npc_scale(race("Orc", heights=(1.05, 1.05), weights=(1.35, 1.1)), True)
    assert female == {"x": 1.1, "y": 1.1, "z": 1.05}
    # The scale of the reference multiplies all three (World::scaleObject, then Npc::adjustScale).
    assert bodies.npc_scale(race("Orc", heights=(1.05, 1.05), weights=(1.35, 1.1)), False, 2.0) == {"x": 2.7,
                                                                                                   "y": 2.7,
                                                                                                   "z": 2.1}


def test_a_race_with_no_record_scales_nothing_and_is_not_a_beast():
    assert bodies.find_race({"khajiit": race("Khajiit", beast=True)}, "Khajiit")["beast"] is True
    missing = bodies.find_race({}, "Khajiit")
    assert bodies.npc_scale(missing, True) == {"x": 1.0, "y": 1.0, "z": 1.0}
    assert bodies.race_skeleton(missing, True) == "meshes/base_anim_female.nif"


def test_a_beast_race_dresses_its_feet_and_its_tail_from_its_own_body_records():
    """The feet and the tail of a beast race are BODY records of its race (npcanimation.cpp sBodyPartMap)."""
    beast_bodies = [record(body("bf_m_chest", bodies.BODY_PART_CHEST, race="Beast Folk")),
                    record(body("bf_m_feet", bodies.BODY_PART_FOOT, race="Beast Folk")),
                    record(body("bf_m_tail", bodies.BODY_PART_TAIL, race="Beast Folk"))]
    parts = bodies.npc_parts(npc_of(npc("someone", "Beast Folk")), beast_bodies)
    assert [(part["type"], part["bone"]) for part in parts] == [("Cuirass", "Chest"), ("RFoot", "Right Foot"),
                                                                ("LFoot", "Left Foot"), ("Tail", "Tail")]
