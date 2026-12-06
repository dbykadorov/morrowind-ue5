import json
import subprocess
from pathlib import Path

import pytest

import convert_meshes
import coords
import glb_info
from datafiles import DataFiles
from paths import ProjectPaths


class FakeData:
    def __init__(self, files):
        self.files = files

    def read(self, rel_path):
        return self.files.get(rel_path.lower())


def make_paths(tmp_path):
    return ProjectPaths(
        repo=tmp_path,
        data_dir=tmp_path / "data",
        cache_dir=tmp_path / "cache",
        blender_exe=Path("blender.exe"),
        ue_engine_dir=Path("ue"),
    )


def fake_blender(fail=(), sidecar=True):
    calls = []

    def runner(cmd, **kwargs):
        calls.append(cmd)
        job = json.loads(Path(cmd[-2]).read_text(encoding="utf-8"))
        results = {}
        for item in job:
            if item["key"] in fail:
                results[item["key"]] = "error: boom"
                continue
            Path(item["glb"]).parent.mkdir(parents=True, exist_ok=True)
            Path(item["glb"]).write_bytes(b"GLB")
            if sidecar:
                Path(item["materials"]).write_text(json.dumps({"slots": {}}), encoding="utf-8")
            results[item["key"]] = "ok"
        Path(cmd[-1]).write_text(json.dumps(results), encoding="utf-8")
        return subprocess.CompletedProcess(cmd, 0, stdout="log", stderr="")

    runner.calls = calls
    return runner


def test_converts_and_writes_cache_layout(tmp_path):
    paths = make_paths(tmp_path)
    runner = fake_blender()
    report = convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"NIF-A"}), paths, runner)
    assert report == {"converted": ["x/a.nif"], "skipped": [], "missing": [], "failed": {}}
    assert (paths.nif_dir / "x" / "a.nif").read_bytes() == b"NIF-A"
    assert (paths.meshes_dir / "x" / "a.glb").is_file()
    assert runner.calls[0][:4] == ["blender.exe", "--background", "--factory-startup", "-P"]


def test_second_run_skips_unchanged(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"meshes/x/a.nif": b"NIF-A"})
    convert_meshes.convert_models(["x/a.nif"], data, paths, fake_blender())
    runner = fake_blender()
    report = convert_meshes.convert_models(["x/a.nif"], data, paths, runner)
    assert report["skipped"] == ["x/a.nif"] and report["converted"] == []
    assert runner.calls == []


def test_changed_source_is_reconverted(tmp_path):
    paths = make_paths(tmp_path)
    convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"OLD"}), paths, fake_blender())
    report = convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"NEW"}), paths, fake_blender())
    assert report["converted"] == ["x/a.nif"]


def test_missing_and_failed_are_reported(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"meshes/x/a.nif": b"A", "meshes/x/bad.nif": b"B"})
    report = convert_meshes.convert_models(
        ["x/a.nif", "x/bad.nif", "x/absent.nif"], data, paths, fake_blender(fail={"x/bad.nif"})
    )
    assert report["converted"] == ["x/a.nif"]
    assert report["missing"] == ["x/absent.nif"]
    assert report["failed"] == {"x/bad.nif": "error: boom"}
    assert not (paths.meshes_dir / "x" / "bad.meta.json").exists()


def test_blender_crash_marks_everything_failed(tmp_path):
    paths = make_paths(tmp_path)

    def crashing(cmd, **kwargs):
        return subprocess.CompletedProcess(cmd, 1, stdout="", stderr="crash")

    report = convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"A"}), paths, crashing)
    assert report["failed"] == {"x/a.nif": "error: no result from Blender"}


def test_failed_reconversion_does_not_leave_a_stale_glb(tmp_path):
    paths = make_paths(tmp_path)
    convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"OLD"}), paths, fake_blender())
    assert convert_meshes.converted_glb(paths, "x/a.nif") == paths.meshes_dir / "x" / "a.glb"
    report = convert_meshes.convert_models(
        ["x/a.nif"], FakeData({"meshes/x/a.nif": b"NEW"}), paths, fake_blender(fail={"x/a.nif"})
    )
    assert report["failed"] == {"x/a.nif": "error: boom"}
    assert not (paths.meshes_dir / "x" / "a.glb").exists()
    assert convert_meshes.converted_glb(paths, "x/a.nif") is None


def test_converted_glb_requires_the_success_marker(tmp_path):
    paths = make_paths(tmp_path)
    glb = paths.meshes_dir / "x" / "a.glb"
    glb.parent.mkdir(parents=True)
    glb.write_bytes(b"LEFTOVER")
    assert convert_meshes.converted_glb(paths, "x/a.nif") is None
    assert convert_meshes.converted_glb(paths, "x/never.nif") is None


def test_model_without_material_description_is_a_failure(tmp_path):
    paths = make_paths(tmp_path)
    report = convert_meshes.convert_models(
        ["x/a.nif"], FakeData({"meshes/x/a.nif": b"A"}), paths, fake_blender(sidecar=False)
    )
    assert report["failed"] == {"x/a.nif": "error: no material description written"}
    assert convert_meshes.converted_glb(paths, "x/a.nif") is None


def test_sidecar_is_loaded_next_to_the_glb(tmp_path):
    paths = make_paths(tmp_path)
    convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"A"}), paths, fake_blender())
    glb = convert_meshes.converted_glb(paths, "x/a.nif")
    assert convert_meshes.sidecar_path(glb) == paths.meshes_dir / "x" / "a.materials.json"
    assert convert_meshes.load_sidecar(glb) == {"slots": {}}


def test_blender_timeout_marks_models_failed(tmp_path):
    paths = make_paths(tmp_path)

    def hangs(cmd, **kwargs):
        assert kwargs["timeout"] == convert_meshes.BLENDER_TIMEOUT_S
        raise subprocess.TimeoutExpired(cmd, kwargs["timeout"])

    report = convert_meshes.convert_models(["x/a.nif"], FakeData({"meshes/x/a.nif": b"A"}), paths, hangs)
    assert report["failed"] == {"x/a.nif": "error: Blender timed out"}


def test_models_are_converted_in_batches(tmp_path, monkeypatch):
    monkeypatch.setattr(convert_meshes, "BATCH_SIZE", 2)
    paths = make_paths(tmp_path)
    keys = ["x/a.nif", "x/b.nif", "x/c.nif"]
    datafiles = FakeData({"meshes/" + k: b"nif" + k.encode() for k in keys})
    jobs = []

    def runner(cmd, **kwargs):
        job = json.loads(Path(cmd[-2]).read_text(encoding="utf-8"))
        jobs.append([item["key"] for item in job])
        results = {}
        for item in job:
            Path(item["glb"]).parent.mkdir(parents=True, exist_ok=True)
            Path(item["glb"]).write_bytes(b"glb")
            Path(item["materials"]).write_text("{}", encoding="utf-8")
            results[item["key"]] = "ok"
        Path(cmd[-1]).write_text(json.dumps(results), encoding="utf-8")
        return subprocess.CompletedProcess(cmd, 0, "", "")

    report = convert_meshes.convert_models(keys, datafiles, paths, runner)
    assert jobs == [["x/a.nif", "x/b.nif"], ["x/c.nif"]]
    assert sorted(report["converted"]) == keys


def test_partial_results_keep_finished_models(tmp_path):
    """Blender died after the first model: that model stays converted, the rest are failures."""
    paths = make_paths(tmp_path)
    data = FakeData({"meshes/x/a.nif": b"A", "meshes/x/b.nif": b"B"})

    def dies_after_first(cmd, **kwargs):
        job = json.loads(Path(cmd[-2]).read_text(encoding="utf-8"))
        Path(job[0]["glb"]).parent.mkdir(parents=True, exist_ok=True)
        Path(job[0]["glb"]).write_bytes(b"GLB")
        Path(job[0]["materials"]).write_text(json.dumps({"slots": {}}), encoding="utf-8")
        Path(cmd[-1]).write_text(json.dumps({job[0]["key"]: "ok"}), encoding="utf-8")
        return subprocess.CompletedProcess(cmd, -11, stdout="", stderr="segfault")

    report = convert_meshes.convert_models(["x/a.nif", "x/b.nif"], data, paths, dies_after_first)
    assert report["converted"] == ["x/a.nif"]
    assert report["failed"] == {"x/b.nif": "error: no result from Blender"}
    again = convert_meshes.convert_models(["x/a.nif"], data, paths, fake_blender())
    assert again["skipped"] == ["x/a.nif"]


@pytest.fixture(scope="module")
def real_conversion(project_paths, data_dir, tmp_path_factory):
    """Converts a few real models once: (paths, report)."""
    if not project_paths.blender_exe.is_file():
        pytest.skip("vendor Blender not available")
    paths = ProjectPaths(
        repo=project_paths.repo,
        data_dir=data_dir,
        cache_dir=tmp_path_factory.mktemp("convert") / "cache",
        blender_exe=project_paths.blender_exe,
        ue_engine_dir=project_paths.ue_engine_dir,
    )
    keys = [
        "x/ex_de_ship.nif", "r/siltstrider.nif", "l/light_com_lantern_02.nif", "f/flora_bc_tree_02.nif",
        "f/flora_bc_knee_02.nif", "f/flora_bc_knee_03.nif",
    ]
    return paths, convert_meshes.convert_models(keys, DataFiles(data_dir), paths)


def mw_bounds(glb):
    lo, hi = glb_info.glb_world_bounds(glb)
    a, b = coords.glb_to_mw(tuple(lo)), coords.glb_to_mw(tuple(hi))
    return [min(a[i], b[i]) for i in range(3)], [max(a[i], b[i]) for i in range(3)]


@pytest.mark.data
@pytest.mark.blender
def test_skinned_parts_are_exported_in_pose(real_conversion):
    paths, report = real_conversion
    assert "r/siltstrider.nif" in report["converted"], report
    lo, hi = mw_bounds(paths.meshes_dir / "r" / "siltstrider.glb")
    # The arms are skinned: in bind pose they hang 695 units below the feet.
    assert lo[2] > -50.0
    assert 1300.0 < hi[2] < 1450.0


@pytest.mark.data
@pytest.mark.blender
def test_hidden_shadow_geometry_is_not_exported(real_conversion):
    paths, report = real_conversion
    assert "l/light_com_lantern_02.nif" in report["converted"], report
    # 229 visible triangles; the hidden Tri ShadowBox adds 76 more if it leaks in.
    assert glb_info.triangle_count(paths.meshes_dir / "l" / "light_com_lantern_02.glb") == 229


@pytest.mark.data
@pytest.mark.blender
def test_real_ship_conversion(real_conversion):
    paths, report = real_conversion
    assert "x/ex_de_ship.nif" in report["converted"], report
    glb = paths.meshes_dir / "x" / "ex_de_ship.glb"
    assert glb_info.mesh_count(glb) == 1
    assert "Collision" not in glb_info.node_names(glb)
    assert not glb_info.has_rotated_mesh_node(glb)
    lo, hi = glb_info.glb_world_bounds(glb)
    ue_lo, ue_hi = coords.glb_to_ue(tuple(lo)), coords.glb_to_ue(tuple(hi))
    # Per-axis bounds of an asymmetric model pin the axis mapping and rule out mirroring.
    assert [min(ue_lo[i], ue_hi[i]) for i in range(3)] == pytest.approx([-460.0, -1871.0, -687.0], abs=3.0)
    assert [max(ue_lo[i], ue_hi[i]) for i in range(3)] == pytest.approx([492.0, 1619.0, 2066.0], abs=3.0)


@pytest.mark.data
@pytest.mark.blender
def test_tree_materials_are_described(real_conversion):
    paths, report = real_conversion
    assert "f/flora_bc_tree_02.nif" in report["converted"], report
    glb = paths.meshes_dir / "f" / "flora_bc_tree_02.glb"
    slots = convert_meshes.load_sidecar(glb)["slots"]
    assert len(slots) == 5
    assert all(name.startswith("mw_") and len(name) == 15 for name in slots)
    assert sorted(m["name"] for m in glb_info.read_glb_json(glb)["materials"]) == sorted(slots)
    by_texture = {record["texture"]: record for record in slots.values()}
    assert set(by_texture) == {
        "textures/tx_bc_bark_02.tga", "textures/tx_bc_bark_04.tga", "textures/tx_bc_leaves_02.tga",
        "textures/tx_bc_moss_01.tga", "textures/tx_bc_moss_02.tga",
    }
    leaves = by_texture["textures/tx_bc_leaves_02.tga"]
    assert leaves == {
        "texture": "textures/tx_bc_leaves_02.tga", "alpha": "blend", "alpha_threshold": None,
        "vertex_colors": False, "two_sided": False,
    }
    assert by_texture["textures/tx_bc_bark_02.tga"]["alpha"] == "opaque"
    assert by_texture["textures/tx_bc_bark_02.tga"]["vertex_colors"] is True


@pytest.mark.data
@pytest.mark.blender
def test_identical_materials_share_one_slot(real_conversion):
    paths, _report = real_conversion
    glb = paths.meshes_dir / "x" / "ex_de_ship.glb"
    slots = convert_meshes.load_sidecar(glb)["slots"]
    # the NIF has 50 materials; many differ only by name
    assert 10 <= len(slots) <= 30
    assert len(glb_info.read_glb_json(glb)["materials"]) == len(slots)


@pytest.mark.data
@pytest.mark.blender
def test_models_sharing_a_material_keep_its_name(real_conversion):
    """Two models of one batch use the same material: neither may get a '.001' suffix."""
    paths, report = real_conversion
    described = {}
    for key in report["converted"]:
        glb = convert_meshes.model_cache_paths(paths, key)[1]
        described[key] = sorted(convert_meshes.load_sidecar(glb)["slots"])
        assert sorted(m["name"] for m in glb_info.read_glb_json(glb)["materials"]) == described[key], key
    assert described["f/flora_bc_knee_02.nif"] == described["f/flora_bc_knee_03.nif"]
