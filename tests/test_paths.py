import json

import pytest

import paths


def write_config(repo, **values):
    (repo / "config").mkdir(parents=True, exist_ok=True)
    (repo / "config" / "paths.json").write_text(json.dumps(values), encoding="utf-8")


def test_prefers_runtime_mw_when_present(tmp_path):
    (tmp_path / "runtime" / "mw").mkdir(parents=True)
    write_config(tmp_path, morrowind_data_path="C:/elsewhere", cache_dir="runtime/cache")
    result = paths.load_paths(tmp_path)
    assert result.data_dir == tmp_path / "runtime" / "mw"
    assert result.cells_dir == tmp_path / "runtime" / "cache" / "cells"


def test_falls_back_to_configured_data_path(tmp_path):
    elsewhere = tmp_path / "game" / "Data Files"
    elsewhere.mkdir(parents=True)
    write_config(tmp_path, morrowind_data_path=str(elsewhere))
    assert paths.load_paths(tmp_path).data_dir == elsewhere


def test_relative_tool_paths_resolve_against_repo(tmp_path):
    write_config(tmp_path, blender_path="vendor/blender/blender.exe", unreal_engine_dir="C:/UE_5.8")
    result = paths.load_paths(tmp_path)
    assert result.blender_exe == tmp_path / "vendor" / "blender" / "blender.exe"
    assert str(result.ue_engine_dir).replace("\\", "/") == "C:/UE_5.8"
    assert result.uproject == tmp_path / "unreal" / "MorrowindUE.uproject"


def test_missing_config_is_a_clear_error(tmp_path):
    with pytest.raises(paths.ConfigError, match="paths.example.json"):
        paths.load_paths(tmp_path)


def test_require_data_dir_reports_missing_esm(tmp_path):
    write_config(tmp_path, morrowind_data_path=str(tmp_path / "nothing"))
    with pytest.raises(paths.ConfigError, match="Morrowind.esm"):
        paths.require_data_dir(paths.load_paths(tmp_path))
