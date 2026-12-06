"""The reader of the openmw.cfg syntax of config/mods.cfg (runtime step 30, portion 1b)."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from mods_cfg import read_mods_cfg  # noqa: E402


def test_reader_keeps_the_order_of_the_lines(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text("data=a\ncontent=x.esm\ndata=b\ncontent=y.esp\n", encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert [d.name for d in got["data"]] == ["a", "b"]
    assert got["content"] == ["x.esm", "y.esp"]
    assert got["archives"] == []


def test_reader_uses_only_data_content_and_fallback_archive(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text("content=z.esp\nfallback-archive=Textures.bsa\ngraphics=opengl\nencoding=windows-1252\n"
                   "fallback=C:/Some/Other/Folder\n", encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got["data"] == []
    assert got["content"] == ["z.esp"]
    assert got["archives"] == ["Textures.bsa"]


def test_reader_skips_comments_and_blank_lines(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text("# a comment with data=x\n\n   \ncontent=a.esm\n#data=y\n", encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got["data"] == []
    assert got["content"] == ["a.esm"]


def test_reader_reads_a_quoted_value(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text('data="D:/Mods/MOP/00 Core"\ncontent="Patch for Purists.esm"\n', encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got["data"] == [Path("D:/Mods/MOP/00 Core")]
    assert got["content"] == ["Patch for Purists.esm"]


def test_reader_handles_the_openmw_ampersand_escapes_inside_quotes(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text('data="D:/Mods/A && B"\ncontent="One &" Two.esp"\n', encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got["data"] == [Path("D:/Mods/A & B")]
    assert got["content"] == ['One " Two.esp']


def test_reader_resolves_a_relative_data_path_against_the_cfg_folder(tmp_path):
    sub = tmp_path / "config"
    sub.mkdir()
    cfg = sub / "mods.cfg"
    cfg.write_text('data="../runtime/mods/MOP/00 Core"\n', encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got["data"] == [(tmp_path / "runtime" / "mods" / "MOP" / "00 Core").resolve()]


def test_reader_returns_none_when_the_file_does_not_exist(tmp_path):
    assert read_mods_cfg(tmp_path / "nope.cfg") is None


def test_reader_treats_an_empty_value_as_no_entry(tmp_path):
    cfg = tmp_path / "mods.cfg"
    cfg.write_text("data=\ncontent=\nfallback-archive=\n", encoding="utf-8")
    got = read_mods_cfg(cfg)
    assert got == {"data": [], "content": [], "groundcover": [], "archives": []}
