import json
import re

import pytest

import scene


def make_ref(model, record_type="STAT"):
    return {"id": "1", "base_id": "x", "record_type": record_type, "model_path": model}


def test_model_key_normalizes_case_and_slashes():
    assert scene.model_key("x\\Ex_DE_ship.NIF") == "x/ex_de_ship.nif"


def test_markers_are_detected():
    assert scene.is_marker_model("EditorMarker.NIF")
    assert scene.is_marker_model("EditorMarker_box_01.NIF")
    assert scene.is_marker_model("Marker_Prison.nif")
    assert not scene.is_marker_model("x/Ex_DE_ship.NIF")


def test_unknown_base_is_not_spawnable():
    assert not scene.is_spawnable(make_ref("x/a.nif", record_type=""))


def test_actors_and_modelless_refs_are_not_spawnable():
    assert not scene.is_spawnable(make_ref("r/CaveMudcrab.NIF", record_type="CREA"))
    assert not scene.is_spawnable(make_ref("base_anim.nif", record_type="NPC_"))
    assert not scene.is_spawnable(make_ref("", record_type="ACTI"))
    assert scene.is_spawnable(make_ref("", record_type="LIGH"))
    assert not scene.is_spawnable(make_ref("EditorMarker.NIF", record_type="ACTI"))
    assert scene.is_spawnable(make_ref("r/Siltstrider.NIF", record_type="ACTI"))


def test_skip_models_are_not_spawnable():
    skip = frozenset({"chimney_smoke02.nif"})
    assert not scene.is_spawnable(make_ref("Chimney_Smoke02.NIF", record_type="ACTI"), skip)


def test_scene_models_dedupes_case_and_slashes():
    docs = [
        {"refs": [make_ref("x\\Ex_DE_ship.NIF"), make_ref("x/ex_de_ship.nif"), make_ref("d/Door.nif", "DOOR")]},
        {"refs": [make_ref("EditorMarker.NIF", "ACTI"), make_ref("r/Crab.nif", "CREA")]},
    ]
    assert scene.scene_models(docs) == ["d/door.nif", "x/ex_de_ship.nif"]


def test_cell_file_name():
    assert scene.cell_file_name(-2, -9) == "-2_-9.cell.json"


def test_load_scene_validates_required_keys(tmp_path):
    (tmp_path / "config" / "scenes").mkdir(parents=True)
    (tmp_path / "config" / "scenes" / "broken.json").write_text(json.dumps({"name": "broken"}), encoding="utf-8")
    with pytest.raises(scene.SceneError, match="level_name"):
        scene.load_scene(tmp_path, "broken")
    with pytest.raises(scene.SceneError, match="not found"):
        scene.load_scene(tmp_path, "absent")


def test_seyda_neen_scene_file(project_paths):
    loaded = scene.load_scene(project_paths.repo, "seyda_neen")
    assert loaded["cells"] == [[-2, -9]]
    assert loaded["level_name"] == "SeydaNeen"
    assert scene.skip_set(loaded) == frozenset()


def test_skip_reasons():
    skip = frozenset({"smoke.nif"})
    assert scene.skip_reason(make_ref("x/a.nif", record_type=""), skip) == "unknown_object"
    assert scene.skip_reason(make_ref("r/Crab.nif", record_type="CREA"), skip) == "actor"
    assert scene.skip_reason(make_ref("", record_type="NPC_"), skip) == "actor"
    assert scene.skip_reason(make_ref("", record_type="ACTI"), skip) == "no_model"
    assert scene.skip_reason(make_ref("EditorMarker.NIF", record_type="ACTI"), skip) == "marker"
    assert scene.skip_reason(make_ref("Smoke.NIF", record_type="ACTI"), skip) == "skip_list"
    assert scene.skip_reason(make_ref("x/a.nif"), skip) is None


def test_scene_description_keeps_what_the_game_needs():
    data = {"name": "s", "level_name": "S", "cells": [[-2, -9]],
            "player_start": {"x": 1.0, "y": 2.0, "z": 3.0, "rot_z": 300.0},
            "skip_models": ["Chimney_Smoke02.NIF"], "no_collision_models": ["F\\Flora_Grass_01.NIF"],
            "allowed_missing_models": [], "water": "ocean"}
    assert scene.scene_description(data) == {
        "format_version": 3, "name": "s", "cells": [[-2, -9]],
        "player_start": {"x": 1.0, "y": 2.0, "z": 3.0, "rot_z": 300.0},
        "skip_models": ["chimney_smoke02.nif"],
        "no_collision_models": ["f/flora_grass_01.nif"],
        "index": {"interiors": [], "exterior_names": []},
    }


def test_write_scene_description(tmp_path):
    data = {"name": "s", "level_name": "S", "cells": [[0, 0]], "player_start": {"x": 0, "y": 0, "z": 0, "rot_z": 0},
            "skip_models": [], "allowed_missing_models": []}
    out = scene.write_scene_description(data, tmp_path)
    assert out == tmp_path / "scenes" / "s.json"
    assert json.loads(out.read_text(encoding="utf-8"))["cells"] == [[0, 0]]


def write_scene(repo, **overrides):
    data = {"name": "t", "level_name": "T", "cells": [[0, 0]],
            "player_start": {"x": 0, "y": 0, "z": 0, "rot_z": 0}, "skip_models": [], "allowed_missing_models": []}
    data.update(overrides)
    path = repo / "config" / "scenes" / "t.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data), encoding="utf-8")


def test_cells_may_be_all_exterior(tmp_path):
    write_scene(tmp_path, cells="all_exterior")
    assert scene.load_scene(tmp_path, "t")["cells"] == "all_exterior"


@pytest.mark.parametrize("cells", ["everything", [[1]], [["a", "b"]], 5])
def test_bad_cells_are_a_scene_error(tmp_path, cells):
    write_scene(tmp_path, cells=cells)
    with pytest.raises(scene.SceneError, match="cells"):
        scene.load_scene(tmp_path, "t")


@pytest.mark.parametrize("name", ["Vivec, Arena", "Ald'ruhn, Manor District", "Caldera, Ghorak Manor",
                                  "Gnisis, Arvs-Drelen", "Ald-ruhn"])
def test_interior_key_is_safe_and_unique(name):
    key = scene.interior_key(name)
    assert re.fullmatch(r"[a-z0-9_]+_[0-9a-f]{8}", key)
    assert scene.interior_file_name(name) == f"interior/{key}.cell.json"


def test_interior_keys_differ_for_names_that_flatten_alike():
    assert scene.interior_key("Ald'ruhn") != scene.interior_key("Ald-ruhn")


def test_a_light_without_a_model_is_placed():
    assert scene.skip_reason({"record_type": "LIGH", "model_path": ""}) is None
    assert scene.scene_models([{"refs": [{"record_type": "LIGH", "model_path": ""}]}]) == []


@pytest.mark.parametrize("interiors", ["some", [1], [["a"]], 5])
def test_bad_interiors_are_a_scene_error(tmp_path, interiors):
    write_scene(tmp_path, interiors=interiors)
    with pytest.raises(scene.SceneError, match="interiors"):
        scene.load_scene(tmp_path, "t")


@pytest.mark.parametrize("interiors", ["all", ["A, B"], []])
def test_good_interiors_load(tmp_path, interiors):
    write_scene(tmp_path, interiors=interiors)
    assert scene.load_scene(tmp_path, "t")["interiors"] == interiors


def test_has_collision():
    no_coll = frozenset()
    assert scene.has_collision(make_ref("x/a.nif", "STAT"), no_coll) is True
    assert scene.has_collision(make_ref("x/a.nif", "DOOR"), no_coll) is True
    assert scene.has_collision(make_ref("x/a.nif", "ACTI"), no_coll) is True
    assert scene.has_collision(make_ref("x/a.nif", "CONT"), no_coll) is True
    assert scene.has_collision(make_ref("x/a.nif", "MISC"), no_coll) is False
    assert scene.has_collision(make_ref("x/a.nif", "LIGH"), no_coll) is False
    assert scene.has_collision(make_ref("x/a.nif", "WEAP"), no_coll) is False
    # model in no-collision list, case and backslash normalization
    no_coll_list = frozenset({"f/flora_grass_01.nif"})
    assert scene.has_collision(make_ref("F\\Flora_Grass_01.NIF", "STAT"), no_coll_list) is False


def test_load_scene_rejects_bad_no_collision_models(tmp_path):
    write_scene(tmp_path, no_collision_models="bad")
    with pytest.raises(scene.SceneError, match="no_collision_models"):
        scene.load_scene(tmp_path, "t")


def test_real_configs_have_no_collision_models(project_paths):
    for name in ("seyda_neen", "vvardenfell"):
        loaded = scene.load_scene(project_paths.repo, name)
        models = scene.no_collision_models(loaded)
        assert len(models) == 13
        assert "f/flora_grass_01.nif" in models
