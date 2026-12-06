import io
from pathlib import Path

import pytest
from PIL import Image

import textures
from datafiles import DataFiles
from paths import ProjectPaths


class FakeData:
    def __init__(self, files):
        self.files = {name.lower(): data for name, data in files.items()}

    def read(self, rel_path):
        return self.files.get(rel_path.replace("\\", "/").lower())


def make_paths(tmp_path):
    return ProjectPaths(tmp_path, tmp_path / "data", tmp_path / "cache", Path("blender.exe"), Path("ue"))


def image_bytes(image, fmt):
    buffer = io.BytesIO()
    image.save(buffer, format=fmt)
    return buffer.getvalue()


def half_clear():
    image = Image.new("RGBA", (4, 4), (200, 100, 50, 255))
    for x in range(4):
        for y in range(2):
            image.putpixel((x, y), (0, 0, 0, 0))
    return image


def test_key_ignores_case_prefix_and_extension():
    assert textures.texture_key("Tx_BC_Bark_02.tga") == "tx_bc_bark_02"
    assert textures.texture_key("textures\\tx_bc_bark_02.dds") == "tx_bc_bark_02"
    assert textures.texture_key("Textures/Sub Dir/My-Tex.TGA") == "sub_dir/my_tex"
    assert textures.texture_key("_land_default.tga") == "_land_default"


def test_read_falls_back_to_dds():
    data = FakeData({"textures/tx_a.dds": b"DDS-A", "textures/tx_b.tga": b"TGA-B", "textures/tx_b.dds": b"DDS-B"})
    assert textures.read_texture(data, "Tx_A.tga") == b"DDS-A"
    assert textures.read_texture(data, "textures\\tx_a.tga") == b"DDS-A"
    assert textures.read_texture(data, "tx_b.tga") == b"TGA-B"
    assert textures.read_texture(data, "tx_none.tga") is None


def test_converts_to_png_with_alpha_statistics(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"textures/leaf.tga": image_bytes(half_clear(), "TGA")})
    report = textures.convert_textures(["Leaf.tga"], data, paths)
    assert report == {"converted": ["leaf"], "skipped": [], "missing": [], "failed": {}}
    png = textures.png_path(paths, "leaf")
    assert png == tmp_path / "cache" / "textures" / "leaf.png"
    assert Image.open(png).size == (4, 4)
    info = textures.texture_info(paths, "leaf")
    assert info["width"] == 4 and info["height"] == 4
    assert info["alpha"] == {"opaque": 0.5, "clear": 0.5, "partial": 0.0}
    assert info["source"] == "Leaf.tga"


def test_same_texture_under_two_names_is_converted_once(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"textures/leaf.tga": image_bytes(half_clear(), "TGA")})
    report = textures.convert_textures(["Leaf.tga", "textures\\leaf.dds", "LEAF.TGA"], data, paths)
    assert report["converted"] == ["leaf"]


def test_second_run_skips_unchanged(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"textures/leaf.tga": image_bytes(half_clear(), "TGA")})
    textures.convert_textures(["leaf.tga"], data, paths)
    stamp = textures.png_path(paths, "leaf").stat().st_mtime_ns
    report = textures.convert_textures(["leaf.tga"], data, paths)
    assert report["skipped"] == ["leaf"] and report["converted"] == []
    assert textures.png_path(paths, "leaf").stat().st_mtime_ns == stamp


def test_changed_source_is_converted_again(tmp_path):
    paths = make_paths(tmp_path)
    textures.convert_textures(["a.tga"], FakeData({"textures/a.tga": image_bytes(half_clear(), "TGA")}), paths)
    opaque = Image.new("RGBA", (2, 2), (1, 2, 3, 255))
    report = textures.convert_textures(["a.tga"], FakeData({"textures/a.tga": image_bytes(opaque, "TGA")}), paths)
    assert report["converted"] == ["a"]
    assert textures.texture_info(paths, "a")["alpha"]["opaque"] == 1.0


def test_missing_and_undecodable_are_reported(tmp_path):
    paths = make_paths(tmp_path)
    data = FakeData({"textures/ok.tga": image_bytes(half_clear(), "TGA"), "textures/bad.dds": b"not an image"})
    report = textures.convert_textures(["ok.tga", "bad.tga", "absent.tga"], data, paths)
    assert report["converted"] == ["ok"]
    assert report["missing"] == ["absent"]
    assert list(report["failed"]) == ["bad"]
    assert textures.texture_info(paths, "bad") is None
    assert textures.texture_info(paths, "absent") is None


def test_failed_conversion_removes_an_earlier_png(tmp_path):
    paths = make_paths(tmp_path)
    textures.convert_textures(["a.tga"], FakeData({"textures/a.tga": image_bytes(half_clear(), "TGA")}), paths)
    textures.convert_textures(["a.tga"], FakeData({"textures/a.tga": b"garbage"}), paths)
    assert not textures.png_path(paths, "a").exists()
    assert textures.texture_info(paths, "a") is None


@pytest.mark.data
def test_real_textures(project_paths, data_dir, tmp_path):
    paths = ProjectPaths(project_paths.repo, data_dir, tmp_path / "cache", Path("b"), Path("u"))
    names = ["tx_bc_bark_02.tga", "tx_bc_leaves_02.tga", "tx_window_pane.tga", "_land_default.tga"]
    report = textures.convert_textures(names, DataFiles(data_dir), paths)
    assert report["converted"] == ["tx_bc_bark_02", "tx_bc_leaves_02", "tx_window_pane", "_land_default"]
    assert textures.texture_info(paths, "tx_bc_bark_02")["alpha"]["opaque"] == 1.0
    leaves = textures.texture_info(paths, "tx_bc_leaves_02")
    assert (leaves["width"], leaves["height"]) == (256, 256)
    assert 0.35 < leaves["alpha"]["clear"] < 0.5
    assert textures.texture_info(paths, "tx_window_pane")["alpha"]["clear"] == 0.0
    assert textures.texture_info(paths, "tx_window_pane")["alpha"]["partial"] == 1.0


def test_missing_source_removes_an_earlier_png(tmp_path):
    paths = make_paths(tmp_path)
    textures.convert_textures(["a.tga"], FakeData({"textures/a.tga": image_bytes(half_clear(), "TGA")}), paths)
    report = textures.convert_textures(["a.tga"], FakeData({}), paths)
    assert report["missing"] == ["a"]
    assert not textures.png_path(paths, "a").exists()
    assert textures.texture_info(paths, "a") is None
