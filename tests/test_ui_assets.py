"""Tests for tools/tes3tool/ui_assets.py: the inventory of the Morrowind interface assets.

The header fixtures are synthetic: a 128 byte DDS, an 18 byte TGA and a 26 byte BMP header,
laid out the way the containers store them. The data tests read the real Data Files and pin the
group counts, so a change in the grouping rules shows up as a failing count.
"""
from __future__ import annotations

import json
import struct

import pytest

import ui_assets as ua


def dds_bytes(width: int = 64, height: int = 32, fourcc: bytes = b"DXT3", mips: int = 0,
              rgb_bits: int = 0, header_size: int = 124) -> bytes:
    """A DDS header: 'DDS ', size 124, height, width, mips, then the pixel format at 76."""
    pixel_flags = 0x4 if rgb_bits == 0 else 0x40
    return (b"DDS " + struct.pack("<IIIIII", header_size, 0x100F, height, width, 0, mips)
            + bytes(48) + struct.pack("<II", 32, pixel_flags) + fourcc
            + struct.pack("<I", rgb_bits) + bytes(36))


def tga_bytes(width: int = 1024, height: int = 512, depth: int = 24, image_type: int = 2,
              alpha_bits: int = 0) -> bytes:
    """A TGA header: type at 2, width and height as uint16 at 12 and 14, depth at 16."""
    return struct.pack("<BBB5sHHHHBB", 0, 0, image_type, bytes(5), 0, 0, width, height, depth,
                       alpha_bits << 4)


def bmp_bytes(width: int = 8, height: int = 8, depth: int = 24) -> bytes:
    """A BMP header: 'BM', the 14 byte file header, then the DIB size, width, height, planes, depth."""
    return b"BM" + bytes(16) + struct.pack("<iiHH", width, height, 1, depth) + bytes(28)


# --- headers -----------------------------------------------------------------------------

def test_dds_header_reads_the_shape_and_the_codec():
    header = ua.dds_header(dds_bytes(width=512, height=4, fourcc=b"DXT5", mips=3))
    assert header == {"format": "DDS", "codec": "DXT5", "width": 512, "height": 4,
                      "bits": 0, "mips": 3}


def test_dds_header_reads_an_uncompressed_format():
    header = ua.dds_header(dds_bytes(width=128, height=64, fourcc=b"\x00\x00\x00\x00",
                                     rgb_bits=32))
    assert header["codec"] == "RGB"
    assert header["bits"] == 32


def test_dds_header_rejects_a_wrong_header_size():
    assert ua.dds_header(dds_bytes(header_size=123)) is None


def test_dds_header_rejects_a_short_file():
    assert ua.dds_header(dds_bytes()[:64]) is None
    assert ua.dds_header(b"") is None


def test_tga_header_reads_the_shape_at_its_real_offsets():
    header = ua.tga_header(tga_bytes(width=1024, height=1024, depth=32, image_type=10,
                                     alpha_bits=8))
    assert (header["format"], header["codec"], header["width"], header["height"]) == \
        ("TGA", "RLE", 1024, 1024)
    assert header["bits"] == 32
    assert header["alpha_bits"] == 8


def test_tga_header_rejects_a_bogus_image_type():
    assert ua.tga_header(tga_bytes(image_type=7)) is None


def test_tga_header_rejects_an_absurd_size():
    assert ua.tga_header(tga_bytes(width=9000)) is None


def test_bmp_header_reads_a_top_down_image():
    header = ua.bmp_header(bmp_bytes(width=8, height=-8, depth=8))
    assert (header["format"], header["width"], header["height"], header["bits"]) == \
        ("BMP", 8, 8, 8)
    assert header["top_down"] is True


def test_bmp_header_rejects_a_non_bitmap():
    assert ua.bmp_header(b"BA" + bytes(24)) is None


def test_image_header_dispatches_on_the_content_not_the_name():
    assert ua.image_header(dds_bytes(width=32, height=32), "textures/tx_cursor.tga")["format"] \
        == "DDS"
    assert ua.image_header(tga_bytes(width=16, height=16), "splash/x.tga")["width"] == 16


def test_image_header_says_when_the_named_container_is_not_there():
    with pytest.raises(ua.HeaderError, match="not a readable DDS"):
        ua.image_header(b"NetImmerse File Format" + bytes(120), "textures/menu_x.dds")


def test_image_header_returns_none_for_a_blob_without_an_image_name():
    assert ua.image_header(b"\x00" * 200) is None
    assert ua.image_header(b"\x00" * 200, "fonts/daedric_font.fnt") is None


# --- scope and grouping -------------------------------------------------------------------

@pytest.mark.parametrize("path", [
    "textures/menu_thick_border_top.dds", "textures/tx_menubook.dds", "textures/tx_book_01.dds",
    "textures/tx_cursor.dds", "textures/cursor_drop.dds", "textures/tx_scroll.dds",
    "textures/menu_compass_large.dds", "textures/splash_screen.dds",
    "icons/a/a_boots_apostle.dds", "icons/s/b_tx_s_ab_health.dds", "icons/k/combat_block.dds",
    "bookart/moragtong.dds", "fonts/daedric_font.fnt",
])
def test_in_scope_accepts_the_interface_families(path):
    assert ua.in_scope(path)


@pytest.mark.parametrize("path", [
    "textures/tx_wood_bark_02.dds", "meshes/x/ex_de_ship.nif", "sound/foottread00.wav",
    "video/login.bik", "startup/winmm.dll",
])
def test_in_scope_leaves_the_world_alone(path):
    assert not ua.in_scope(path)


@pytest.mark.parametrize("path,group", [
    ("textures/menu_thick_border_bottom_left_corner.dds", "window frames and borders"),
    ("textures/menu_button_frame_top.dds", "window frames and borders"),
    ("textures/menu_head_block_middle.dds", "window frames and borders"),
    ("textures/menu_rightbuttonup_center.dds", "window frames and borders"),
    ("textures/menu_icon_frame_left.dds", "window frames and borders"),
    ("textures/tx_border_metal_gold_03.dds", "window frames and borders"),
    ("textures/tx_menu_8x8black.dds", "window frames and borders"),
    ("textures/tx_menubook_close_over.dds", "buttons"),
    ("textures/menu_scroll_arrow.dds", "buttons"),
    ("icons/menu_number_inc.dds", "buttons"),
    ("textures/menu_bar_green.dds", "bars"),
    ("textures/menu_scroll_vertbar_vert.dds", "bars"),
    ("textures/menu_small_energy_bar_top.dds", "bars"),
    ("textures/menu_scroll_elevator.dds", "bars"),
    ("icons/menu_scrollbar.dds", "bars"),
    ("textures/menu_icon_barter.dds", "other"),  # 'bar' inside 'barter' is not a bar
    ("textures/tx_cursor.dds", "cursors"),
    ("textures/cursor_drop_ground.dds", "cursors"),
    ("textures/menu_compass_large.dds", "compass and map"),
    ("textures/menu_map_dkey.dds", "compass and map"),
    ("icons/map_marker_red.dds", "compass and map"),
    ("textures/tx_menubook.dds", "journal and books"),
    ("textures/tx_book_pages_daedric_01.dds", "journal and books"),
    ("textures/tx_scroll_fleur.dds", "journal and books"),
    ("bookart/secret_of_dwemer1.dds", "journal and books"),
    ("textures/menu_newgame_pressed.dds", "main menu and splash"),
    ("textures/menu_morrowind.dds", "main menu and splash"),
    ("splash/splash_netch.tga", "main menu and splash"),
    ("icons/w/tx_arrow_glass.dds", "item icons"),
    ("icons/n/ingred_6th_corpusmeat_01.dds", "item icons"),
    ("icons/default icon.dds", "item icons"),
    ("icons/s/b_tx_s_ab_health.dds", "magic icons"),
    ("icons/k/combat_block.dds", "skill icons"),
    ("icons/k/attribute_agility.dds", "skill icons"),
    ("fonts/daedric_font.fnt", "fonts"),
    ("textures/menu_icon_magic.dds", "other"),
])
def test_classify_groups_the_interface(path, group):
    assert ua.classify(path) == group


def test_every_group_the_survey_uses_is_named_once():
    assert len(set(ua.GROUPS)) == len(ua.GROUPS)
    assert "other" in ua.GROUPS


def test_mygui_references_read_the_texture_names(tmp_path):
    (tmp_path / "openmw_box.skin.xml").write_text(
        '<Property key="Texture" value="textures\\menu_thick_border_top.dds"/>\n'
        '<Property key="Texture" value="Textures/Compass.DDS"/>\n', encoding="utf-8")
    (tmp_path / "openmw_hud.layout").write_text(
        '<Property key="ImageName" value="textures\\target.dds"/>', encoding="utf-8")
    found = ua.mygui_texture_references(tmp_path)
    assert found == {"textures/menu_thick_border_top.dds": ["openmw_box.skin.xml"],
                     "textures/compass.dds": ["openmw_box.skin.xml"],
                     "textures/target.dds": ["openmw_hud.layout"]}


def test_mygui_references_of_a_missing_folder_are_empty(tmp_path):
    assert ua.mygui_texture_references(tmp_path / "nope") == {}


# --- the real Data Files -------------------------------------------------------------------

EXPECTED_GROUPS = {
    "item icons": 1092, "magic icons": 288, "buttons": 79, "journal and books": 73,
    "window frames and borders": 59, "skill icons": 39, "main menu and splash": 33,
    "bars": 23, "compass and map": 16, "other": 11, "fonts": 8, "cursors": 4,
}


@pytest.fixture(scope="module")
def survey_result(project_paths, data_dir):
    return ua.survey(data_dir, ua.find_mygui_dir(project_paths))


@pytest.mark.data
def test_the_shipped_interface_groups_have_their_counts(survey_result):
    assert survey_result["totals"]["by_group"] == EXPECTED_GROUPS
    assert survey_result["totals"]["assets"] == sum(EXPECTED_GROUPS.values())


@pytest.mark.data
def test_the_shipped_interface_is_all_dds_apart_from_the_fonts_and_the_screens(survey_result):
    formats = survey_result["totals"]["by_format"]
    assert sum(count for name, count in formats.items() if name.startswith("DDS")) == 1706
    assert formats["TGA raw"] == 11  # the loose Splash screens
    assert formats["FNT"] == formats["TEX"] == 4
    assert survey_result["totals"]["with_mipmaps"] == 0  # no DDS carries a mip chain


@pytest.mark.data
def test_each_archive_is_counted_apart(survey_result):
    by_archive = survey_result["totals"]["by_archive"]
    assert by_archive["Morrowind.bsa"]["count"] == 1475
    assert by_archive["Tribunal.bsa"]["count"] == 95
    assert by_archive["Bloodmoon.bsa"]["count"] == 136
    assert by_archive["loose"]["count"] == 19  # 8 font files + 11 splash screens
    # Tribunal and Bloodmoon replace 14 journal buttons and a few icons of Morrowind.bsa
    assert survey_result["totals"]["in_several_archives"] == 20
    assert "textures/tx_menubook_quests_over.dds" in survey_result["in_several_archives"]


@pytest.mark.data
def test_the_headers_are_read_from_the_real_files(survey_result):
    by_path = {asset["path"]: asset for asset in survey_result["assets"]}
    border = by_path["textures/menu_thick_border_top.dds"]
    assert (border["format"], border["fourcc"], border["width"], border["height"]) == \
        ("DDS", "RGB", 512, 4)
    assert border["size"] == 8320  # 128 header + 512*4*4 pixels, no mips
    icon = by_path["icons/k/combat_block.dds"]
    assert (icon["format"], icon["fourcc"], icon["width"], icon["height"]) == ("DDS", "DXT1", 32, 32)
    splash = by_path["splash/splash_netch.tga"]
    assert (splash["format"], splash["width"], splash["height"], splash["bits"]) == \
        ("TGA", 1024, 1024, 24)
    assert by_path["fonts/daedric_font.fnt"]["format"] == "FNT"
    assert by_path["fonts/daedric_font.fnt"]["size"] == 14632  # fonts.FNT_BYTES
    assert survey_result["unreadable_headers"] == []


@pytest.mark.data
def test_the_mygui_reference_adds_the_textures_no_prefix_would_find(survey_result):
    added = survey_result["mygui"]["added_by_mygui"]
    assert added == ["textures/compass.dds", "textures/door_icon.dds", "textures/target.dds"]
    # OpenMW's own scroll parts: named by its skins, not shipped by the game
    missing = survey_result["mygui"]["missing_from_data_files"]
    assert len(missing) == 6 and all("omw_menu_scroll" in path for path in missing)
    assert survey_result["mygui"]["referenced_count"] == 87
    by_path = {asset["path"]: asset for asset in survey_result["assets"]}
    assert by_path["textures/compass.dds"]["named_by"] == "mygui"
    assert by_path["textures/tx_cursor.dds"]["named_by"] == "prefix+mygui"
    assert by_path["textures/menu_compass_large.dds"]["named_by"] == "prefix"


@pytest.mark.data
def test_the_fonts_are_counted_not_parsed(survey_result):
    fonts = survey_result["fonts"]
    assert fonts["fnt"]["count"] == 4 and fonts["tex"]["count"] == 4
    assert "century_gothic_font_regular.fnt" in fonts["fnt"]["names"]
    assert survey_result["groups"]["fonts"]["count"] == 8


@pytest.mark.data
def test_the_reports_render_from_the_survey(survey_result):
    text = ua.render_text(survey_result)
    assert "## window frames and borders: 59 assets" in text
    assert "## The OpenMW mygui reference" in text
    assert json.loads(json.dumps(survey_result))["totals"]["assets"] == 1725
