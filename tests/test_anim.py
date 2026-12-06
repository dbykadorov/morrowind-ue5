"""The KF rules of tools/tes3tool/anim.py: the keys of every type, the time of a controller, the groups of the
text keys and the pose of a bone at a time. The synthetic KF of tests/runtime_fixtures.py (anim/keys.kf) is what
Data/MwAnim.cpp is checked against, so these tests keep the Python side of that reference honest."""
import json
import math
import subprocess
import sys
from pathlib import Path

import pytest

import anim
import runtime_fixtures as rf

FIXTURES = Path(__file__).resolve().parent / "fixtures" / "runtime"
REPO = Path(__file__).resolve().parents[1]
TOL = 1e-6


def _close(a, b, tol=1e-6):
    assert len(a) == len(b), (a, b)
    for x, y in zip(a, b):
        assert abs(x - y) < tol, (a, b)


# --- the keys ------------------------------------------------------------------------------------------

def test_interp_linear_and_the_ends():
    keys = anim.track(anim.KEY_LINEAR, [1.0, 3.0], [[10.0], [20.0]])
    assert anim.interp(keys, 2.0) == [15.0]
    assert anim.interp(keys, 0.0) == [10.0]     # at or before the first key: the first value
    assert anim.interp(keys, 1.0) == [10.0]
    assert anim.interp(keys, 3.0) == [20.0]     # the key itself
    assert anim.interp(keys, 9.0) == [20.0]     # past the last key: the last value
    assert anim.interp(anim.track(anim.KEY_LINEAR), 1.0) is None  # no keys: the node keeps its own value


def test_interp_constant_steps_at_the_half():
    keys = anim.track(anim.KEY_CONSTANT, [0.0, 2.0], [[1.0], [3.0]])
    assert anim.interp(keys, 0.9) == [1.0]      # interpolate(): fraction > 0.5 ? b : a
    assert anim.interp(keys, 1.0) == [1.0]
    assert anim.interp(keys, 1.1) == [3.0]


def test_interp_quadratic_is_the_hermite_of_controller_hpp():
    # f(t) = a*b1 + b*b2 + a.outTan*b3 + b.inTan*b4 with b1..b4 the four cubic bases.
    keys = anim.track(anim.KEY_QUADRATIC, [0.0, 1.0], [[0.0], [6.0]], [[0.0], [0.0]], [[3.0], [0.0]])
    t, t2, t3 = 0.25, 0.0625, 0.015625
    b1, b2 = 2 * t3 - 3 * t2 + 1, -2 * t3 + 3 * t2
    b3, b4 = t3 - 2 * t2 + t, t3 - t2
    assert anim.interp(keys, t) == [0.0 * b1 + 6.0 * b2 + 3.0 * b3 + 0.0 * b4]
    assert anim.interp(keys, 0.5) == [3.375]    # 6*0.5 from the end value plus 3*0.125 from the out tangent


def test_interp_tcb_falls_back_to_the_lerp():
    # nifkey.hpp reads tension, continuity and bias and drops them ("FIXME: Implement TBC interpolation").
    keys = anim.track(anim.KEY_TCB, [0.0, 4.0], [[0.0], [8.0]])
    assert anim.interp(keys, 1.0) == [2.0]


def test_interp_quaternion_slerps():
    keys = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[0.0, 0.0, 0.0, 1.0], [0.0, 0.0, math.sin(math.pi / 4),
                                                                            math.cos(math.pi / 4)]])
    _close(anim.interp_quat(keys, 0.5), [0.0, 0.0, math.sin(math.pi / 8), math.cos(math.pi / 8)])
    # The same keys with the second quaternion negated: slerp takes the short way round.
    negated = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[0.0, 0.0, 0.0, 1.0],
                                                       [0.0, 0.0, -math.sin(math.pi / 4), -math.cos(math.pi / 4)]])
    _close(anim.interp_quat(negated, 0.5), anim.interp_quat(keys, 0.5))
    # Two quaternions very close (cos omega > 0.9995) take the linear path of osg::Quat::slerp.
    close = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[0.0, 0.0, 0.0, 1.0], [0.0, 0.0, 1e-4, math.sqrt(1 - 1e-8)]])
    _close(anim.interp_quat(close, 0.5), [0.0, 0.0, 5e-5, math.sqrt(1 - 2.5e-9)])


def test_xyz_rotation_multiplies_in_the_axis_order():
    x = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[0.0], [math.pi / 2]])
    y = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[math.pi / 4], [math.pi / 4]])
    z = anim.track(anim.KEY_LINEAR, [0.0, 1.0], [[0.0], [0.0]])
    # Order XYZ (0): xr * yr * zr; getXYZRotation multiplies the three in the order of the file.
    xyz = anim.xyz_rotation([x, y, z], 0, 1.0)
    yzx = anim.xyz_rotation([x, y, z], 2, 1.0)
    xr = anim.quat_from_angle_axis(math.pi / 2, (1, 0, 0))
    yr = anim.quat_from_angle_axis(math.pi / 4, (0, 1, 0))
    zr = anim.quat_identity()
    _close(xyz, anim.quat_mul(anim.quat_mul(xr, yr), zr))
    _close(yzx, anim.quat_mul(anim.quat_mul(yr, zr), xr))
    assert xyz != yzx


def test_controller_time_extrapolation():
    def time_of(ctrl, value):
        return anim.controller_time(ctrl, value)

    inside = anim.controller(0x000C, 1.0, 0.0, 0.0, 10.0)
    assert time_of(inside, 4.0) == 4.0
    assert time_of(anim.controller(0x000C, 0.5, 1.0, 0.0, 10.0), 4.0) == 3.0
    # constant (flags & 6 == 4): clamped
    assert time_of(inside, -3.0) == 0.0
    assert time_of(inside, 30.0) == 10.0
    # cycle (0): the time wraps from the start
    cycle = anim.controller(0x0000, 1.0, 0.0, 1.0, 4.0)
    assert time_of(cycle, 2.0) == 2.0
    assert abs(time_of(cycle, 5.0) - 2.0) < 1e-9      # 5 = start + one full cycle + 1
    assert abs(time_of(cycle, 0.0) - 3.0) < 1e-9      # the wrap of a time before the start
    assert abs(time_of(cycle, -1.0) - 2.0) < 1e-9
    # reverse (2): odd cycles run back
    reverse = anim.controller(0x0002, 1.0, 0.0, 0.0, 3.0)
    assert time_of(reverse, 1.0) == 1.0
    assert abs(time_of(reverse, 4.0) - 2.0) < 1e-9    # one full cycle: back from 3
    assert abs(time_of(reverse, 7.0) - 1.0) < 1e-9
    # a controller that never runs keeps the animation at its start
    assert time_of(anim.controller(0x0000, 1.0, 0.0, 2.0, 2.0), 9.0) == 2.0


# --- the text keys and the groups ------------------------------------------------------------------------

def test_text_key_lines_are_split_trimmed_and_lower_cased():
    assert anim.text_key_lines("Idle: Start\r\n") == ["idle: start"]
    assert anim.text_key_lines("Idle3: Start\r\nSoundGen: Roar\r\n") == ["idle3: start", "soundgen: roar"]
    assert anim.text_key_lines("\r\n \r\n") == []


def test_groups_of_the_fixture():
    _bones, text_keys = rf.anim_fixture()
    found = anim.groups(text_keys)
    assert found["idle"] == {"start": 0.5, "stop": 4.0, "loop_start": 1.0, "loop_stop": 3.0}
    # "Idle3: Stop." counts: reset compares the stop tag as a prefix (the Scrib's Idle3).
    assert found["idle3"] == {"start": 9.0, "stop": 10.0, "loop_start": 9.0, "loop_stop": 10.0}
    # a group without loop keys repeats over its whole range; the last start wins, as the reverse search does
    assert found["twice"] == {"start": 12.0, "stop": 13.0, "loop_start": 12.0, "loop_stop": 13.0}
    assert found["walk forward"] == {"start": 5.0, "stop": 8.0, "loop_start": 5.0, "loop_stop": 8.0}
    # a name with no stop key is no group at all
    assert "soundgen" not in found


def test_group_samples_are_evenly_spaced():
    samples = anim.group_samples({"start": 0.5, "stop": 4.0}, 8)
    assert len(samples) == 8 and samples[0] == 0.5
    assert abs(samples[1] - 0.9375) < TOL and abs(samples[7] - 3.5625) < TOL


# --- the synthetic KF ------------------------------------------------------------------------------------

def test_the_fixture_file_holds_every_key_type():
    kf = anim.read_kf_bytes((FIXTURES / "anim" / "keys.kf").read_bytes())
    by_name = {b["name"]: b for b in kf["bones"]}
    assert list(by_name) == ["Bone Linear", "Bone Quadratic", "Bone Tcb", "Bone Xyz", "Bone Constant"]
    assert by_name["Bone Linear"]["rotations"]["type"] == anim.KEY_LINEAR
    assert by_name["Bone Quadratic"]["rotations"]["type"] == anim.KEY_QUADRATIC
    assert not by_name["Bone Quadratic"]["rotations"]["in_tans"]  # a quaternion key has no tangents
    assert by_name["Bone Quadratic"]["translations"]["in_tans"]  # a position key has them
    assert by_name["Bone Tcb"]["scales"]["type"] == anim.KEY_TCB
    assert by_name["Bone Xyz"]["rotations"]["type"] == anim.KEY_XYZ
    assert by_name["Bone Xyz"]["axis_order"] == 2 and len(by_name["Bone Xyz"]["euler"]) == 3
    assert by_name["Bone Constant"]["translations"]["type"] == anim.KEY_CONSTANT
    assert by_name["Bone Xyz"]["scales"]["times"] == []  # no keys: the node keeps its own scale
    assert len(kf["text_keys"]) == 11


def test_the_fixture_poses_come_from_the_file():
    """The poses of anim.json are what the bytes of anim/keys.kf give: the writer and the reader of the fixture
    describe the same keys the C++ MwNif reads."""
    cases = json.loads((FIXTURES / "anim.json").read_text(encoding="utf-8"))
    kf = anim.read_kf_bytes((FIXTURES / cases["kf"]).read_bytes())
    assert [b["name"] for b in kf["bones"]] == [b["name"] for b in cases["bones"]]
    assert cases["groups"] == {name: {key: round(value, 6) for key, value in group.items()}
                               for name, group in anim.groups(kf["text_keys"]).items()}
    for pose_set in cases["poses"]:
        for bone in kf["bones"]:
            pose = anim.bone_pose(bone, pose_set["time"])
            expected = pose_set["bones"][bone["name"]]
            assert abs(pose["time"] - expected["time"]) < 1e-5
            for channel in ("rotation", "translation"):
                assert (pose[channel] is None) == (expected[channel] is None), (pose_set["time"], bone["name"])
                if pose[channel] is not None:
                    _close(pose[channel], expected[channel], 1e-5)
            assert (pose["scale"] is None) == (expected["scale"] is None)
            if pose["scale"] is not None:
                assert abs(pose["scale"] - expected["scale"]) < 1e-5


def test_the_rule_constants_of_the_fixture_are_the_ones_of_the_file():
    cases = json.loads((FIXTURES / "anim.json").read_text(encoding="utf-8"))
    assert cases["rule"]["key_types"] == {"linear": 1, "quadratic": 2, "tcb": 3, "xyz": 4, "constant": 5}
    assert cases["rule"]["extrapolation"] == {"cycle": 0, "reverse": 2, "constant": 4}
    assert cases["rule"]["axis_orders"] == ["XYZ", "XZY", "YZX", "YXZ", "ZXY", "ZYX", "XYX", "YZY", "ZXZ"]


# --- the layers of one model ----------------------------------------------------------------------------

def test_kf_file_of_names_the_kf_the_game_looks_for():
    """addAnimSource changes the suffix to .kf; the actor KFs of Morrowind are named after the x-prefixed model."""
    assert anim.kf_file_of("meshes/base_anim.nif") == "meshes/xbase_anim.kf"
    assert anim.kf_file_of("meshes/xbase_anim_female.nif") == "meshes/xbase_anim_female.kf"
    assert anim.kf_file_of("meshes\\r\\CaveMudcrab.NIF") == "meshes/r/xcavemudcrab.kf"
    assert anim.kf_file_of("meshes/x/idol.nif") == "meshes/x/xidol.kf"
    assert anim.kf_file_of("") == ""


def test_resolve_group_takes_the_last_layer_that_has_it():
    base = {"idle": {"start": 0.5, "stop": 4.0, "loop_start": 1.0, "loop_stop": 3.0},
            "walk forward": {"start": 5.0, "stop": 8.0, "loop_start": 5.0, "loop_stop": 8.0}}
    layer = {"walk forward": {"start": 0.0, "stop": 6.0, "loop_start": 1.0, "loop_stop": 5.0},
             "idle4": {"start": 7.0, "stop": 9.0, "loop_start": 7.0, "loop_stop": 9.0}}
    # a group two layers have comes from the last of them, one only the first has stays with the first
    index, group = anim.resolve_group([base, layer], "walk forward")
    assert (index, group["start"]) == (1, 0.0)
    assert anim.resolve_group([base, layer], "idle")[0] == 0
    assert anim.resolve_group([base, layer], "Idle4")[0] == 1
    assert anim.resolve_group([base, {}], "idle")[0] == 0
    assert anim.resolve_group([base, layer], "nothing") == (None, None)


def test_the_second_layer_of_the_fixture_overrides_a_group():
    """anim/keys.kf and anim/layers.kf are the two layers of one model: the second takes "walk forward" and
    brings "idle4", and leaves "idle" to the first. That is the case of a female NPC - xbase_anim.kf, then
    xbase_anim_female.kf, which has idle4, idle5 and walkforward and no idle - so her idle comes from the base
    skeleton and her walkforward from her own KF."""
    cases = json.loads((FIXTURES / "anim.json").read_text(encoding="utf-8"))
    base = anim.read_kf_bytes((FIXTURES / cases["kf"]).read_bytes())
    layer = anim.read_kf_bytes((FIXTURES / cases["layers"]["kf"]).read_bytes())
    assert [b["name"] for b in layer["bones"]] == cases["layers"]["bones"]
    groups = [anim.groups(base["text_keys"]), anim.groups(layer["text_keys"])]
    assert cases["layers"]["groups"] == {name: {key: round(value, 6) for key, value in group.items()}
                                         for name, group in groups[1].items()}
    # the layer of every group of the two-layer model, as the reference of the fixture gives it
    names = sorted(set(groups[0]) | set(groups[1]))
    assert cases["resolved"] == {name: dict({"layer": anim.resolve_group(groups, name)[0]},
                                            **{key: round(value, 6) for key, value in
                                               anim.resolve_group(groups, name)[1].items()})
                                 for name in names}
    assert cases["resolved"]["idle"]["layer"] == 0 and cases["resolved"]["idle"]["start"] == 0.5
    assert cases["resolved"]["idle4"]["layer"] == 1
    # the overridden group keeps the numbers of the layer that won, not those of the base KF
    assert groups[0]["walk forward"]["start"] == 5.0 and cases["resolved"]["walk forward"]["start"] == 0.0
    assert cases["resolved"]["walk forward"]["loop_stop"] == 5.0


def test_the_winning_layer_gives_the_pose_of_its_group():
    """The poses of the second layer are those of its own keys at times of the group it took over: the bones of
    the base KF do not drive an actor while a group of another layer plays (Animation::resetActiveGroups)."""
    cases = json.loads((FIXTURES / "anim.json").read_text(encoding="utf-8"))
    layer = anim.read_kf_bytes((FIXTURES / cases["layers"]["kf"]).read_bytes())
    base = anim.read_kf_bytes((FIXTURES / cases["kf"]).read_bytes())
    by_name = {b["name"]: b for b in layer["bones"]}
    for pose_set in cases["layers"]["poses"]:
        for name, expected in pose_set["bones"].items():
            pose = anim.bone_pose(by_name[name], pose_set["time"])
            assert abs(pose["time"] - expected["time"]) < 1e-5
            for channel in ("rotation", "translation"):
                assert pose[channel] is not None and expected[channel] is not None
                _close(pose[channel], expected[channel], 1e-5)
    # the same bone in the base KF holds other keys: the two layers are not the same animation
    base_linear = next(b for b in base["bones"] if b["name"] == "Bone Linear")
    assert base_linear["translations"]["values"][0] == [0, 0, 0]
    assert by_name["Bone Linear"]["translations"]["values"][0] == [-1, -2, -3]
    assert by_name["Bone Only Layer"]["name"] not in [b["name"] for b in base["bones"]]


# --- the two readers of a KF agree on a real one ---------------------------------------------------------

def _blender_python(project_paths):
    root = project_paths.blender_exe.parent
    for name in (("3.6", "python", "bin", "python.exe"), ("3.6", "python", "bin", "python")):
        candidate = root.joinpath(*name)
        if candidate.is_file():
            return candidate
    return None


@pytest.mark.data
@pytest.mark.blender
def test_es3_and_the_reader_of_anim_agree_on_a_real_kf(project_paths, data_dir, tmp_path):
    """The reference of the game's files is made with the es3 library of io_scene_mw (Blender's interpreter);
    anim.py's own reader must see the same keys, or the fixture and the reference would not be the same thing."""
    python = _blender_python(project_paths)
    if python is None:
        pytest.skip("Blender's python not available")
    out = tmp_path / "anim_reference.json"
    cmd = [str(python), str(REPO / "tools" / "tes3tool" / "anim.py"), str(data_dir), str(out),
           "meshes\\xbase_anim.kf", "meshes\\r\\xcavemudcrab.kf", "--samples", "2"]
    subprocess.run(cmd, check=True, cwd=REPO)
    reference = json.loads(out.read_text(encoding="utf-8"))
    from datafiles import DataFiles

    files = DataFiles(data_dir)
    for key, record in reference.items():
        assert "error" not in record, record
        own = anim.read_kf_bytes(files.read(key.replace("/", "\\")))
        assert [b["name"] for b in own["bones"]] == list(record["bones"]), key
        for bone in own["bones"]:
            expected = record["bones"][bone["name"]]
            for channel in ("rotations", "translations", "scales"):
                keys, want = bone[channel], expected[channel]
                assert keys["type"] == want["type"], (key, bone["name"], channel)
                assert len(keys["times"]) == want["count"], (key, bone["name"], channel)
                if not keys["times"]:
                    assert want["count"] == 0 and want["first"] is None and want["value_sum"] == [], (key, channel)
                    continue
                assert abs(keys["times"][0] - want["first"]) < 1e-5 and abs(keys["times"][-1] - want["last"]) < 1e-5, key
                assert abs(sum(keys["times"]) - want["time_sum"]) < 0.01, (key, bone["name"], channel)
                assert [round(sum(v[c] for v in keys["values"]), 3) for c in range(len(keys["values"][0]))] == \
                    want["value_sum"], (key, bone["name"], channel)
            assert {name: round(float(value), 6) if name != "flags" else int(value)
                    for name, value in bone["controller"].items()} == expected["controller"], key
        assert record["groups"], key


@pytest.mark.data
@pytest.mark.blender
def test_es3_reads_the_synthetic_kf_the_same_way(project_paths, tmp_path):
    """The synthetic KF is a KF: es3, the reader behind the reference, sees the same keys and poses as the reader
    of anim.py, which is the one Data/MwNif.cpp mirrors. A fixture that only one of them can read is no fixture."""
    python = _blender_python(project_paths)
    out_es3, out_own = tmp_path / "es3.json", tmp_path / "own.json"
    tool = str(REPO / "tools" / "tes3tool" / "anim.py")
    kf = json.loads((FIXTURES / "anim.json").read_text(encoding="utf-8"))["kf_es3"]
    own = [sys.executable, tool, str(FIXTURES), str(out_own), kf, "--group", "idle", "--samples", "4",
           "--bytes"]
    subprocess.run(own, check=True, cwd=REPO)
    if python is None:
        pytest.skip("Blender's python not available")
    es3 = [str(python), tool, str(FIXTURES), str(out_es3), kf, "--group", "idle", "--samples", "4"]
    subprocess.run(es3, check=True, cwd=REPO)
    assert json.loads(out_own.read_text(encoding="utf-8")) == json.loads(out_es3.read_text(encoding="utf-8"))
