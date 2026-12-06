"""The collision box of an actor (runtime step 15): the rule of OpenMW's bulletnifloader.cpp and actor.cpp.

The synthetic cases are the ones tests/runtime_fixtures.py puts in tests/fixtures/runtime/actor_boxes.json,
which the C++ test (Data/MwActorBox.cpp) is checked against too.
"""
import pytest

import actor_box as ab
import creature_survey as cs
import runtime_fixtures as rf
from bodies import BASE_ANIM_FEMALE_MODEL, BASE_ANIM_KNA_MODEL, BASE_ANIM_MODEL

IDENTITY9 = rf.IDENTITY9
FLAG = ab.BBOX_COLLISION_FLAG


# --------------------------------------------------------------------------- the rule itself


def test_pick_shape_takes_the_setting_only_for_a_centred_square_box():
    assert ab.pick_shape([0.0, 0.0, 66.5], [29.28, 28.48, 66.5]) == {
        "shape": ab.SHAPE_AABB, "rotationally_invariant": True, "shape_rule": "setting"}
    assert ab.pick_shape([0.0, 0.0, 66.5], [29.28, 28.48, 66.5], ab.SHAPE_CYLINDER)["shape"] == ab.SHAPE_CYLINDER
    assert ab.pick_shape([0.0, 0.0, 66.5], [29.28, 28.48, 66.5], ab.SHAPE_ROTATING_BOX) == {
        "shape": ab.SHAPE_ROTATING_BOX, "rotationally_invariant": False, "shape_rule": "setting"}


def test_pick_shape_forces_a_rotating_box_off_the_centre_or_out_of_the_tolerance():
    # actor.cpp:62 wants an exact 0 on x and y: a hair of a mesh offset is enough to force the rotating box.
    assert ab.pick_shape([0.001, 0.0, 66.5], [30.0, 30.0, 66.5])["shape"] == ab.SHAPE_ROTATING_BOX
    assert ab.pick_shape([0.0, 0.0, 66.5], [30.0, 30.0, 66.5])["shape"] == ab.SHAPE_AABB
    # 2.2 is not included.
    assert ab.pick_shape([0.0, 0.0, 66.5], [30.0, 32.2, 66.5])["shape"] == ab.SHAPE_ROTATING_BOX
    assert ab.pick_shape([0.0, 0.0, 66.5], [30.0, 32.19, 66.5])["shape"] == ab.SHAPE_AABB


def test_pick_shape_rejects_a_shape_it_does_not_know():
    try:
        ab.pick_shape([0.0, 0.0, 0.0], [1.0, 1.0, 1.0], "capsule")
    except ab.BoxError:
        return
    assert False, "an unknown CollisionShapeType must not pass"


def test_to_ue_turns_morrowind_units_into_cm_and_mirrors_y():
    ue = ab.to_ue([10.0, -20.0, 30.0], [5.0, 6.0, 7.0])
    assert ue["center"] == [10.0 * 1.42875, 20.0 * 1.42875, 30.0 * 1.42875]
    assert ue["half"] == [5.0 * 1.42875, 6.0 * 1.42875, 7.0 * 1.42875]


def test_scaled_box_multiplies_the_centre_and_the_half_extents():
    scaled = ab.scaled_box({"center": [0.0, 0.0, 66.5], "half": [29.28, 28.48, 66.5]}, 2.0)
    assert scaled["center"] == [0.0, 0.0, 133.0]
    assert scaled["half"] == [58.56, 56.96, 133.0]


# --------------------------------------------------------------------------- the box of a NIF


def one_box_nif(center, extents, translation=(0.0, 0.0, 0.0), scale=1.0, flags=FLAG, root=None, name="Box"):
    return rf.nif_file([
        root or rf.nif_node("Root", children=(1,)),
        rf.nif_node(name, translation=translation, scale=scale, flags=flags, bound=rf.nif_box(center, extents)),
    ])


def test_actor_box_reads_the_box_as_the_file_stores_it():
    # bulletnifloader.cpp:269-271: the centre and the extents of the NiBoxBV, nothing else.
    blob = one_box_nif((0.0, 0.0, 66.5), (29.28, 28.48, 66.5), translation=(0.0, 0.0, 12.0))
    box = ab.actor_box(cs.scan_nif(blob), is_npc=True)
    assert box["source"] == ab.SOURCE_BOX and box["node"] == "Box"
    assert box["box_nodes"] == 1 and box["axes_identity"] and box["parent_is_root"]
    assert [round(c, 3) for c in box["center"]] == [0.0, 0.0, 66.5]
    # A NIF float is 32 bit: 29.28 comes back as 29.2800007.
    assert [round(h, 3) for h in box["half"]] == [29.28, 28.48, 66.5]
    # The node hangs somewhere else, and that is only reported, never applied.
    assert [round(c, 3) for c in box["node_translation"]] == [0.0, 0.0, 12.0]
    assert box["walk_stopped"] and box["bbox_collision"] and box["flags"] == FLAG
    # The bottom of the box is at the actor's feet.
    assert box["min_z"] == pytest.approx(0.0) and box["stands_on_the_ground"]
    assert box["shape"] == ab.SHAPE_AABB and box["rotationally_invariant"]


def test_actor_box_ignores_the_transform_of_the_box_node_and_of_its_parents():
    root = rf.nif_node("Root", children=(1,), translation=(100.0, -200.0, 50.0),
                       rotation=rf._rot("z", 90), scale=2.0)
    blob = one_box_nif((0.0, 0.0, 30.0), (20.0, 20.0, 30.0), translation=(0.0, 0.0, 30.0),
                       scale=3.0, root=root)
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["center"] == [0.0, 0.0, 30.0]
    assert box["half"] == [20.0, 20.0, 30.0]
    assert box["node_scale"] == 3.0
    # The centre is exactly on x and y, so the setting decides: a centred square box does not turn.
    assert box["shape"] == ab.SHAPE_AABB and box["rotationally_invariant"]


def test_actor_box_stops_at_the_first_node_that_carries_the_flag():
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1, 2)),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 20.0), (10.0, 10.0, 20.0))),
        rf.nif_node("Bounding Box", flags=FLAG, bound=rf.nif_box((0.0, 0.0, 60.0), (30.0, 30.0, 60.0))),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["box_nodes"] == 2 and box["walk_stopped"] and box["source"] == ab.SOURCE_BOX
    assert box["center"] == [0.0, 0.0, 60.0] and box["half"] == [30.0, 30.0, 60.0]


def test_actor_box_without_the_flag_keeps_the_last_box_of_the_walk():
    # bulletnifloader.cpp stores every BOX_BV it passes and only returns at a flagged node: with none, the
    # loader builds its shape from the meshes, but mCollisionBox keeps the last box and actor.cpp reads it.
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1, 2)),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 20.0), (10.0, 10.0, 20.0))),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 60.0), (30.0, 30.0, 60.0))),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["walk_stopped"] is False and box["source"] == ab.SOURCE_BOX_UNFLAGGED
    assert box["center"] == [0.0, 0.0, 60.0] and box["half"] == [30.0, 30.0, 60.0]


def test_actor_box_a_flagged_sphere_keeps_the_box_of_the_node_before_it():
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1, 2)),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 45.0), (18.0, 18.0, 45.0))),
        rf.nif_node("Guard", flags=FLAG, bound=rf.nif_sphere((0.0, 0.0, 45.0), 50.0)),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["walk_stopped"] and box["source"] == ab.SOURCE_BOX and box["sphere_nodes"] == 1
    assert box["center"] == [0.0, 0.0, 45.0] and box["half"] == [18.0, 18.0, 45.0]


def test_actor_box_a_flag_without_a_bound_does_not_stop_the_walk():
    # The flag test sits inside `if (node.hasBounds)` of bulletnifloader.cpp:264-283.
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1,), flags=FLAG),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 25.0), (12.0, 12.0, 25.0))),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["walk_stopped"] is False and box["source"] == ab.SOURCE_BOX_UNFLAGGED
    assert box["half"] == [12.0, 12.0, 25.0]


def test_actor_box_the_name_of_the_node_does_not_matter():
    blob = one_box_nif((0.0, 0.0, 25.0), (12.0, 12.0, 25.0), name="Loot Box")
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["source"] == ab.SOURCE_BOX and box["node"] == "Loot Box"
    assert box["half"] == [12.0, 12.0, 25.0]


def test_actor_box_walks_the_roots_in_the_order_of_the_root_table():
    # Two roots: the loader asks each one in turn and stops with the first that answers yes.
    blob = rf.nif_file([
        rf.nif_node("Root A", children=(1,)),
        rf.nif_node("Bounding Box", bound=rf.nif_box((0.0, 0.0, 20.0), (10.0, 10.0, 20.0))),
        rf.nif_node("Root B", children=(3,)),
        rf.nif_node("Bounding Box", flags=FLAG, bound=rf.nif_box((0.0, 0.0, 90.0), (40.0, 40.0, 90.0))),
    ], roots=(0, 2))
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["walk_stopped"] and box["center"] == [0.0, 0.0, 90.0] and box["half"] == [40.0, 40.0, 90.0]


def test_actor_box_falls_back_to_the_mesh_bounds_for_a_creature():
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1,)),
        rf.nif_shape("Body", 2, translation=(0.0, -10.0, 0.0)),
        rf.nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["source"] == ab.SOURCE_MESH and box["node"] == ""
    assert box["mesh_bounds"]["vertices"] == 3
    assert box["half"] == [20.0, 10.0, 45.0]
    # actor.cpp:47: the fallback box stands on the actor, so its centre is (0, 0, half z).
    assert box["center"] == [0.0, 0.0, 45.0]
    assert box["min_z"] == 0.0 and box["stands_on_the_ground"]


def test_actor_box_gives_a_npc_without_a_box_nothing():
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1,)),
        rf.nif_shape("Body", 2, translation=(0.0, -10.0, 0.0)),
        rf.nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ])
    box = ab.actor_box(cs.scan_nif(blob), is_npc=True)
    assert box["source"] == ab.SOURCE_NONE
    assert box["center"] == [0.0, 0.0, 0.0] and box["half"] == [0.0, 0.0, 0.0]
    # actor.cpp still runs the switch over the zero box: the setting decides, and it does not turn.
    assert box["shape"] == ab.DEFAULT_COLLISION_SHAPE_TYPE and box["rotationally_invariant"]
    assert box["mesh_bounds"]["vertices"] == 3


def test_actor_box_counts_a_sphere_bound_without_taking_it():
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1,), bound=rf.nif_sphere((0.0, 0.0, 40.0), 50.0)),
        rf.nif_shape("Body", 2),
        rf.nif_shape_data([(0, 0, 0), (40, 0, 0), (0, 20, 90)], [(0, 1, 2)]),
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["sphere_nodes"] == 1 and box["box_nodes"] == 0
    assert box["source"] == ab.SOURCE_MESH


def test_actor_box_counts_a_root_collision_node():
    collision = (rf.nif_str_block("RootCollisionNode")
                 + rf.nif_av_object("Collision", (0.0, 0.0, 0.0), IDENTITY9, 1.0, None)
                 + rf._nlinks([]) + rf._nlinks([]))
    blob = rf.nif_file([
        rf.nif_node("Root", children=(1, 2)),
        rf.nif_node("Bounding Box", flags=FLAG, bound=rf.nif_box((0, 0, 0), (5, 5, 10))),
        collision,
    ])
    box = ab.actor_box(cs.scan_nif(blob))
    assert box["root_collision_nodes"] == 1
    assert box["source"] == ab.SOURCE_BOX and box["half"] == [5.0, 5.0, 10.0]


def test_ground_counts_sort_the_boxes_by_their_bottom():
    boxes = [{"source": ab.SOURCE_BOX, "min_z": 0.0, "stands_on_the_ground": True},
             {"source": ab.SOURCE_BOX_UNFLAGGED, "min_z": ab.MIN_Z_TOLERANCE + 1.0,
              "stands_on_the_ground": False},
             {"source": ab.SOURCE_BOX, "min_z": -ab.MIN_Z_TOLERANCE - 1.0, "stands_on_the_ground": False},
             {"source": ab.SOURCE_MESH, "min_z": 0.0, "stands_on_the_ground": True},
             {"error": "not found"}]
    assert ab.ground_counts(boxes) == {"with_a_box": 3, "on_the_ground": 1,
                                       "in_the_ground": 1, "above_the_ground": 1}


# --------------------------------------------------------------------------- the fixture the C++ reads


def test_the_fixture_matches_the_python_rule():
    import json
    from pathlib import Path

    path = Path(__file__).resolve().parent / "fixtures" / "runtime" / "actor_boxes.json"
    fixture = json.loads(path.read_text(encoding="utf-8"))
    assert fixture["tolerance"] == ab.SHAPE_XY_TOLERANCE
    assert fixture["default_shape"] == ab.DEFAULT_COLLISION_SHAPE_TYPE
    assert fixture["bbox_collision_flag"] == ab.BBOX_COLLISION_FLAG
    assert len(fixture["cases"]) >= 12
    for case in fixture["cases"]:
        blob = bytes.fromhex(case["hex"])
        box = ab.actor_box(cs.scan_nif(blob), case["is_npc"], case["configured"])
        assert box["source"] == case["source"], case["name"]
        assert box["node"] == case["node"], case["name"]
        assert [round(c, 9) for c in box["center"]] == case["center"], case["name"]
        assert [round(h, 9) for h in box["half"]] == case["half"], case["name"]
        assert round(box["min_z"], 6) == case["min_z"], case["name"]
        assert box["shape"] == case["shape"], case["name"]
        assert box["rotationally_invariant"] == case["rotationally_invariant"], case["name"]
        assert [round(c, 9) for c in box["ue"]["center"]] == case["ue_center"], case["name"]
        assert [round(h, 9) for h in box["ue"]["half"]] == case["ue_half"], case["name"]
        assert box["box_nodes"] == case["box_nodes"], case["name"]
        assert box["mesh_bounds"]["vertices"] == case["mesh_vertices"], case["name"]
        assert box["walk_stopped"] == case["walk_stopped"], case["name"]
        assert box["flags"] == case["flags"], case["name"]


# --------------------------------------------------------------------------- the game's models


def _boxes(data_dir):
    from datafiles import DataFiles

    models = ab.creature_models(data_dir, "Morrowind.esm")
    files = DataFiles(data_dir)
    creature_boxes = [ab.model_box(files, model) for model in models]
    npc_boxes = [ab.model_box(files, model, is_npc=True)
                 for model in (BASE_ANIM_MODEL, BASE_ANIM_FEMALE_MODEL, BASE_ANIM_KNA_MODEL)]
    return creature_boxes, npc_boxes


# The 12 models whose NiBoxBV does not put its bottom at the actor's feet (min z outside +/-0.1 units): the
# box is what the file stores, so these meshes really do carry a box that floats or sinks.
NOT_ON_THE_GROUND = [
    ("meshes/r/ashvampire.nif", 0.404),
    ("meshes/r/babelfish.nif", -14.572),
    ("meshes/r/cavemudcrab.nif", 0.116),
    ("meshes/r/cliffracer.nif", 144.354),
    ("meshes/r/dagothr.nif", 0.404),
    ("meshes/r/dreugh.nif", -40.034),
    ("meshes/r/heart_akulakhan.nif", -0.210),
    ("meshes/r/kwama queen.nif", -1.151),
    ("meshes/r/minescrib.nif", -0.123),
    ("meshes/r/netch_betty.nif", 144.558),
    ("meshes/r/netch_bull.nif", 347.914),
    ("meshes/r/nixhound.nif", -0.169),
]


@pytest.mark.data
def test_morrowind_creature_models_all_have_one_box_node(data_dir):
    creature_boxes, _ = _boxes(data_dir)
    assert len(creature_boxes) == 51
    assert not [box for box in creature_boxes if "error" in box]
    # No box node of Morrowind.esm carries the BBox collision bit: the walk runs to the end of the file and
    # leaves the single NiBoxBV in mCollisionBox, which is what actor.cpp reads.
    assert all(box["source"] == ab.SOURCE_BOX_UNFLAGGED for box in creature_boxes)
    assert all(box["walk_stopped"] is False for box in creature_boxes)
    assert all(box["box_nodes"] == 1 and box["sphere_nodes"] == 0 for box in creature_boxes)
    assert all(box["root_collision_nodes"] == 0 for box in creature_boxes)
    assert all(box["axes_identity"] and box["parent_is_root"] and box["node_scale"] == 1.0
               for box in creature_boxes)
    assert all(box["node"] == "Bounding Box" for box in creature_boxes)
    assert all(box["flags"] in (0x0002, 0x0004) for box in creature_boxes)
    assert all(box["half"][2] > 0.0 and box["half"][0] > 0.0 and box["half"][1] > 0.0 for box in creature_boxes)
    assert all(box["shape"] in ab.COLLISION_SHAPES for box in creature_boxes)


@pytest.mark.data
def test_morrowind_creature_boxes_stand_on_the_ground(data_dir):
    creature_boxes, npc_boxes = _boxes(data_dir)
    all_boxes = creature_boxes + npc_boxes
    ground = ab.ground_counts(all_boxes)
    assert ground["with_a_box"] == 54
    assert ground["on_the_ground"] == 54 - len(NOT_ON_THE_GROUND)
    off = [(box["model"], round(box["min_z"], 3)) for box in all_boxes
           if box["source"] in (ab.SOURCE_BOX, ab.SOURCE_BOX_UNFLAGGED) and not box["stands_on_the_ground"]]
    assert off == NOT_ON_THE_GROUND


@pytest.mark.data
def test_morrowind_npc_skeletons_share_one_box(data_dir):
    _, npc_boxes = _boxes(data_dir)
    assert not [box for box in npc_boxes if "error" in box]
    for box in npc_boxes:
        # meshes/base_anim.nif stores a box of half the height of a race height 1.0 (133 units) at (0, 0, 66.5):
        # the box stands on the actor's feet, exactly as the NiBoxBV says.
        assert box["source"] == ab.SOURCE_BOX_UNFLAGGED and box["node"] == "Bounding Box"
        assert [round(c, 3) for c in box["center"]] == [0.0, 0.0, 66.5]
        assert [round(h, 3) for h in box["half"]] == [29.28, 28.48, 66.5]
        assert round(box["ue"]["half"][2], 2) == 95.01
        assert box["min_z"] == pytest.approx(0.0, abs=ab.MIN_Z_TOLERANCE)
        # The centre the file stores is exactly 0 on x and y (unlike the translation of the node, which is not),
        # and 29.28 and 28.48 are within 2.2: the skeleton takes the setting and does not turn its collider.
        assert box["center"][0] == 0.0 and box["center"][1] == 0.0
        assert box["shape"] == ab.SHAPE_AABB and box["rotationally_invariant"]


@pytest.mark.data
def test_morrowind_mudcrab_box(data_dir):
    from datafiles import DataFiles

    box = ab.model_box(DataFiles(data_dir), "meshes/r/cavemudcrab.nif")
    assert "error" not in box
    # The crab carries its offset in the NiBoxBV, where the loader reads it: the box is off y, and its bottom
    # sits 0.12 units above the ground.
    assert [round(c, 2) for c in box["center"]] == [0.0, 25.69, 40.73]
    assert [round(h, 2) for h in box["half"]] == [67.26, 81.4, 40.61]
    assert round(box["min_z"], 3) == 0.116 and not box["stands_on_the_ground"]
    assert box["shape"] == ab.SHAPE_ROTATING_BOX and not box["rotationally_invariant"]
