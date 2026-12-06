import json

import pytest

import pipeline
import scene as scene_module
from paths import ProjectPaths

SCENE = {
    "name": "t",
    "level_name": "TestLevel",
    "cells": [[0, 0]],
    "player_start": {"x": 0.0, "y": 0.0, "z": 0.0, "rot_z": 0.0},
    "skip_models": [],
    "allowed_missing_models": ["x/optional.nif"],
}


def make_paths(tmp_path):
    """A project layout where the tools and the data files exist (as empty files)."""
    blender = tmp_path / "blender.exe"
    blender.write_bytes(b"")
    data = tmp_path / "data"
    data.mkdir(exist_ok=True)
    (data / "Morrowind.esm").write_bytes(b"")
    return ProjectPaths(tmp_path, data, tmp_path / "cache", blender, tmp_path / "ue")


def write_cell(paths, models):
    paths.cells_dir.mkdir(parents=True, exist_ok=True)
    refs = [
        {"id": str(i), "base_id": "b", "record_type": "STAT", "model_path": m,
         "pos": {"x": 0, "y": 0, "z": 0}, "rot": {"x": 0, "y": 0, "z": 0}, "scale": 1.0}
        for i, m in enumerate(models)
    ]
    doc = {"format_version": 3, "grid": {"x": 0, "y": 0}, "cell_name": "", "refs": refs, "land": None}
    (paths.cells_dir / "0_0.cell.json").write_text(json.dumps(doc), encoding="utf-8")


def test_load_cells_requires_extract_first(tmp_path):
    with pytest.raises(pipeline.PipelineError, match="run extract first"):
        pipeline.load_cells(SCENE, make_paths(tmp_path))


def test_convert_fails_on_unallowed_missing(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif", "x/optional.nif", "x/gone.nif"])
    report = {"converted": ["x/a.nif"], "skipped": [], "missing": ["x/optional.nif", "x/gone.nif"], "failed": {}}
    monkeypatch.setattr(pipeline, "convert_models", lambda keys, data, p, runner: report)
    monkeypatch.setattr(pipeline, "DataFiles", lambda data_dir: None)
    with pytest.raises(pipeline.PipelineError, match="x/gone.nif") as error:
        pipeline.stage_convert(SCENE, paths)
    assert "x/optional.nif" not in str(error.value)
    assert json.loads((paths.reports_dir / "convert.json").read_text(encoding="utf-8"))["missing"] == report["missing"]


def test_convert_passes_when_only_allowed_are_missing(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif", "x/optional.nif"])
    report = {"converted": ["x/a.nif"], "skipped": [], "missing": ["x/optional.nif"], "failed": {}}
    monkeypatch.setattr(pipeline, "convert_models", lambda keys, data, p, runner: report)
    monkeypatch.setattr(pipeline, "DataFiles", lambda data_dir: None)
    assert pipeline.stage_convert(SCENE, paths)["converted"] == ["x/a.nif"]


def test_main_reports_errors_with_exit_code_1(tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(pipeline, "load_paths", lambda: make_paths(tmp_path))
    monkeypatch.setattr(pipeline, "load_scene", lambda repo, name: (_ for _ in ()).throw(scene_module.SceneError("scene 'nope' not found")))
    assert pipeline.main(["extract", "--scene", "nope"]) == 1
    assert "scene 'nope' not found" in capsys.readouterr().err


def test_verify_demands_artifacts(tmp_path):
    import subprocess

    seen = {}

    def runner(cmd, **kwargs):
        seen.update(kwargs.get("env") or {})
        return subprocess.CompletedProcess(cmd, 0)

    pipeline.stage_verify(make_paths(tmp_path), runner)
    assert seen.get("MW_ARTIFACTS_REQUIRED") == "1"


import convert_meshes
from paths import ConfigError


def must_not_run(cmd, **kwargs):
    raise AssertionError(f"unexpected process: {cmd[0]}")


def test_missing_tools_are_config_errors(tmp_path):
    paths = make_paths(tmp_path)
    write_cell(paths, [])
    paths.blender_exe.unlink()
    with pytest.raises(ConfigError, match="blender_path"):
        pipeline.stage_convert(SCENE, paths, must_not_run)


def test_convert_requires_the_data_files(tmp_path):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif"])
    (paths.data_dir / "Morrowind.esm").unlink()
    with pytest.raises(ConfigError, match="Morrowind.esm"):
        pipeline.stage_convert(SCENE, paths, must_not_run)


def test_programming_errors_are_not_swallowed(tmp_path, monkeypatch):
    monkeypatch.setattr(pipeline, "load_paths", lambda: make_paths(tmp_path))

    def broken(repo, name):
        raise KeyError("asset")

    monkeypatch.setattr(pipeline, "load_scene", broken)
    with pytest.raises(KeyError):
        pipeline.main(["extract"])


@pytest.mark.data
def test_extract_report_lists_skip_reasons(project_paths, data_dir, tmp_path):
    paths = ProjectPaths(
        project_paths.repo, data_dir, tmp_path / "cache", project_paths.blender_exe, project_paths.ue_engine_dir
    )
    seyda_neen = scene_module.load_scene(project_paths.repo, "seyda_neen")
    report = pipeline.stage_extract(seyda_neen, paths)
    # the island (316 refs, 285 placed) plus the Census and Excise Office
    assert report["interiors"] == 1
    assert report["refs"] == 584 and report["placed"] == 549
    assert report["lights"] == 34 and report["doors"] == 23
    assert report["skipped"] == {"actor": 16, "marker": 16, "skip_list": 3}
    index = json.loads((tmp_path / "cache" / "scenes" / "seyda_neen.json").read_text(encoding="utf-8"))["index"]
    assert [e["name"] for e in index["interiors"]] == ["Seyda Neen, Census and Excise Office"]
    assert {"name": "Seyda Neen", "grid": [-2, -9]} in index["exterior_names"]
    assert (paths.cells_dir / index["interiors"][0]["file"]).is_file()
    assert (tmp_path / "cache" / "scenes" / "seyda_neen.json").is_file()
    assert report["scene_description"] == str(tmp_path / "cache" / "scenes" / "seyda_neen.json")


def test_old_cell_cache_format_is_rejected(tmp_path):
    paths = make_paths(tmp_path)
    write_cell(paths, [])
    stale = paths.cells_dir / "0_0.cell.json"
    doc = json.loads(stale.read_text(encoding="utf-8"))
    doc["format_version"] = 1
    stale.write_text(json.dumps(doc), encoding="utf-8")
    with pytest.raises(pipeline.PipelineError, match="run extract"):
        pipeline.load_cells(SCENE, paths)


import textures as textures_module
from PIL import Image


def converted_model(paths, key, slots):
    glb = convert_meshes.model_cache_paths(paths, key)[1]
    glb.parent.mkdir(parents=True, exist_ok=True)
    glb.write_bytes(b"GLB-" + key.encode())
    glb.with_suffix(".meta.json").write_text(
        json.dumps({"nif_sha1": "n", "converter_version": convert_meshes.CONVERTER_VERSION}), encoding="utf-8"
    )
    convert_meshes.sidecar_path(glb).write_text(json.dumps({"slots": slots}), encoding="utf-8")
    return glb


def slot(texture):
    return {"texture": texture, "alpha": "opaque", "alpha_threshold": None, "vertex_colors": False, "two_sided": False}


def loose_texture(paths, name):
    target = paths.data_dir / "textures" / name
    target.parent.mkdir(parents=True, exist_ok=True)
    Image.new("RGBA", (2, 2), (9, 9, 9, 255)).save(target, format="TGA")


def keep_models(monkeypatch):
    """The mesh part of convert is covered elsewhere: leave the prepared cache alone."""
    report = {"converted": [], "skipped": ["x/a.nif"], "missing": [], "failed": {}}
    monkeypatch.setattr(pipeline, "convert_models", lambda keys, data, p, runner: dict(report))


def test_convert_turns_scene_textures_into_png(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif"])
    converted_model(paths, "x/a.nif", {"mw_1": slot("textures/tx_wood.tga"), "mw_2": slot("")})
    loose_texture(paths, "tx_wood.tga")
    keep_models(monkeypatch)
    report = pipeline.stage_convert(SCENE, paths, must_not_run)
    assert report["textures"] == {"converted": ["tx_wood"], "skipped": [], "missing": [], "failed": {}}
    assert textures_module.png_path(paths, "tx_wood").is_file()


def test_convert_fails_on_missing_texture(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif"])
    converted_model(paths, "x/a.nif", {"mw_1": slot("textures/gone.tga"), "mw_2": slot("textures/optional.tga")})
    keep_models(monkeypatch)
    scene = dict(SCENE, allowed_missing_textures=["Optional.tga"])
    with pytest.raises(pipeline.PipelineError, match="textures not converted: gone") as error:
        pipeline.stage_convert(scene, paths, must_not_run)
    assert "optional" not in str(error.value)


def test_convert_opens_the_data_files_once(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, ["x/a.nif"])
    converted_model(paths, "x/a.nif", {"mw_1": slot("")})
    keep_models(monkeypatch)
    opened = []
    real = pipeline.DataFiles
    monkeypatch.setattr(pipeline, "DataFiles", lambda data_dir: opened.append(data_dir) or real(data_dir))
    pipeline.stage_convert(SCENE, paths, must_not_run)
    assert len(opened) == 1


def test_convert_gives_the_terrain_its_open_sides(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    write_cell(paths, [])
    cell_file = paths.cells_dir / "0_0.cell.json"
    doc = json.loads(cell_file.read_text(encoding="utf-8"))
    doc["land"] = {"heights": [], "colors": [], "normals": [], "textures": []}
    cell_file.write_text(json.dumps(doc), encoding="utf-8")
    seen = []

    def fake_write_terrain(cell_doc, cache_paths, sides):
        seen.append(sides)
        glb = pipeline.terrain_glb_path(cache_paths, 0, 0)
        glb.parent.mkdir(parents=True, exist_ok=True)
        glb.write_bytes(b"GLB")
        convert_meshes.sidecar_path(glb).write_text(json.dumps({"slots": {}}), encoding="utf-8")
        return True

    monkeypatch.setattr(pipeline, "write_terrain", fake_write_terrain)
    monkeypatch.setattr(pipeline, "convert_models", lambda keys, data, p, runner: {"converted": [], "skipped": [], "missing": [], "failed": {}})
    pipeline.stage_convert(SCENE, paths, must_not_run)
    # the test scene is a single cell: the sea is on every side
    assert seen == [frozenset("nesw")]




def test_all_exterior_cells_come_from_the_scene_description(tmp_path):
    paths = make_paths(tmp_path)
    scene = dict(SCENE, cells="all_exterior")
    with pytest.raises(pipeline.PipelineError, match="run extract first"):
        pipeline.scene_cells(scene, paths)
    scene_module.write_scene_description(dict(scene, cells=[[1, 2], [3, 4]]), paths.cache_dir)
    assert pipeline.scene_cells(scene, paths) == [[1, 2], [3, 4]]


def test_a_neighbour_without_land_leaves_the_side_open(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    scene = dict(SCENE, cells=[[0, 0], [1, 0]])
    paths.cells_dir.mkdir(parents=True, exist_ok=True)
    for x, land in ((0, {"heights": [], "colors": [], "normals": [], "textures": []}), (1, None)):
        doc = {"format_version": 3, "grid": {"x": x, "y": 0}, "cell_name": "", "refs": [], "land": land}
        (paths.cells_dir / f"{x}_0.cell.json").write_text(json.dumps(doc), encoding="utf-8")
    seen = []

    def fake_write_terrain(cell_doc, cache_paths, sides):
        seen.append(sides)
        glb = pipeline.terrain_glb_path(cache_paths, 0, 0)
        glb.parent.mkdir(parents=True, exist_ok=True)
        glb.write_bytes(b"GLB")
        convert_meshes.sidecar_path(glb).write_text(json.dumps({"slots": {}}), encoding="utf-8")
        return True

    monkeypatch.setattr(pipeline, "write_terrain", fake_write_terrain)
    monkeypatch.setattr(pipeline, "convert_models", lambda keys, data, p, runner: {"converted": [], "skipped": [], "missing": [], "failed": {}})
    pipeline.stage_convert(scene, paths, must_not_run)
    # cell 1,0 exists but has no land: the east side of 0,0 still slopes into the sea
    assert seen == [frozenset("nesw")]


def test_scene_description_has_an_index(tmp_path):
    paths = make_paths(tmp_path)
    scene = dict(SCENE, interiors=["Some, Room"])
    scene_module.write_scene_description(
        dict(scene, cells=[[0, 0]]), paths.cache_dir,
        index={"interiors": [{"name": "Some, Room", "file": scene_module.interior_file_name("Some, Room")}],
               "exterior_names": [{"name": "Town", "grid": [0, 0]}]})
    described = json.loads((paths.cache_dir / "scenes" / "t.json").read_text(encoding="utf-8"))
    assert described["format_version"] == 3
    assert described["index"]["interiors"][0]["file"].startswith("interior/")
    assert described["index"]["exterior_names"] == [{"name": "Town", "grid": [0, 0]}]


def test_iter_cells_reads_the_interiors_of_the_index(tmp_path):
    paths = make_paths(tmp_path)
    write_cell(paths, [])
    name = "Some, Room"
    scene = dict(SCENE, interiors=[name])
    scene_module.write_scene_description(
        dict(scene, cells=[[0, 0]]), paths.cache_dir,
        index={"interiors": [{"name": name, "file": scene_module.interior_file_name(name)}], "exterior_names": []})
    interior = {"format_version": 3, "grid": None, "cell_name": name, "interior": {"name": name}, "refs": [], "land": None}
    target = paths.cells_dir / scene_module.interior_file_name(name)
    target.parent.mkdir(parents=True)
    target.write_text(json.dumps(interior), encoding="utf-8")
    assert [doc["cell_name"] for doc in pipeline.iter_cells(scene, paths)] == ["", name]


def test_an_old_scene_description_asks_for_extract(tmp_path):
    paths = make_paths(tmp_path)
    write_cell(paths, [])
    scene = dict(SCENE, interiors=["Some, Room"])
    described = paths.cache_dir / "scenes" / "t.json"
    described.parent.mkdir(parents=True, exist_ok=True)
    # Format 1: no index, no format_version.
    described.write_text(json.dumps({"name": "t", "cells": [[0, 0]], "player_start": {}, "skip_models": []}), encoding="utf-8")
    with pytest.raises(pipeline.PipelineError, match="old format: run pipeline.py extract"):
        list(pipeline.iter_cells(scene, paths))


def test_stage_extract_interiors_all(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    scene = dict(SCENE, cells=[], interiors="all")
    captured = {}

    def fake_extract_interiors(esm, names):
        captured["names"] = names
        return iter([])

    monkeypatch.setattr(pipeline, "extract_interiors", fake_extract_interiors)
    pipeline.stage_extract(scene, paths)
    assert captured["names"] is None


def test_stage_extract_interiors_missing(tmp_path, monkeypatch):
    paths = make_paths(tmp_path)
    scene = dict(SCENE, cells=[], interiors=["NoSuchInterior"])

    def fake_extract_interiors(esm, names):
        return iter([])

    monkeypatch.setattr(pipeline, "extract_interiors", fake_extract_interiors)
    with pytest.raises(pipeline.ExtractError) as exc:
        pipeline.stage_extract(scene, paths)
    assert "NoSuchInterior" in str(exc.value)

def test_interior_entries():
    # two island docs, one interior doc, doors to same interior from two places
    island1 = {"refs": [{"door": {"cell": "Room", "pos": {"x": 1, "y": 2, "z": 3}, "rot": {"x": 0, "y": 0, "z": 0}}}] }
    island2 = {"refs": [{"door": {"cell": "Room", "pos": {"x": 9, "y": 9, "z": 9}, "rot": {"x": 0, "y": 0, "z": 0}}}] }
    interior = {"refs": []}
    doors = [d for doc in (island1, island2, interior) for d in pipeline.door_targets(doc)]
    entries = pipeline.interior_entries(doors, ["Room", "Empty"])
    assert entries["room"] == {"pos": {"x": 1, "y": 2, "z": 3}, "rot": {"x": 0, "y": 0, "z": 0}}
    assert entries["empty"] is None


def test_door_targets_skip_markers():
    door = {"cell": "Room", "pos": {"x": 1, "y": 2, "z": 3}, "rot": {"x": 0, "y": 0, "z": 0}}
    doc = {"refs": [{"model_path": "Marker_Prison.nif", "door": door},
                    {"model_path": "d\\Ex_nord_door_01.NIF", "door": door}]}
    assert [d["pos"]["x"] for _, d in pipeline.door_targets(doc)] == [1]
    assert len(pipeline.door_targets({"refs": [{"model_path": "x/marker_divine.nif", "door": door}]})) == 0
