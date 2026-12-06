"""Tests for tools/tes3tool/fonts.py: the .fnt/.tex reader of the Morrowind bitmap fonts.

The fixture is synthetic: a 32x16 texture and a handful of slots, with the byte layout of
FontLoader::loadBitmapFont (vendor/OpenMW-src/fontloader.cpp).
"""
from __future__ import annotations

import struct

import pytest

import fonts as font_reader

TEX_W, TEX_H = 64, 24
PADDING = 6  # the default padding of render_line


def glyph_bytes(index: int, box=(0.0, 0.0, 0.0, 0.0), advance=0.0, height=0.0, kerning=0.0,
                ascent=0.0) -> bytes:
    """One GlyphInfo: 14 floats, the box given as left, top, right, bottom in texture fractions."""
    left, top, right, bottom = box
    return struct.pack("<14f", 0.0, left, top, right, top, left, bottom, right, bottom,
                       advance, height, 0.0, kerning, ascent)


def fnt_bytes(size: float = 16.0, texture_name: str = "Fixture_Font_0_Lod_A", glyphs=None) -> bytes:
    """A whole .fnt: the header and 256 slots, `glyphs` overriding slot numbers."""
    table = [glyph_bytes(index) for index in range(256)]
    for index, values in (glyphs or {}).items():
        table[index] = glyph_bytes(index, **values)
    name = texture_name.encode("latin-1")[:284].ljust(284, b"\x00")
    return struct.pack("<fii", size, 1, 1) + name + b"".join(table)


def tex_bytes(width: int = TEX_W, height: int = TEX_H, ink=()) -> bytes:
    """A .tex: the two sizes, then width*height RGBA pixels; `ink` paints alpha rectangles."""
    pixels = bytearray(b"\xff\xff\xff\x00" * width * height)
    for x, y, w, h, alpha in ink:
        for row in range(y, y + h):
            for column in range(x, x + w):
                pixels[(row * width + column) * 4 + 3] = alpha
    return struct.pack("<ii", width, height) + bytes(pixels)


def box(left: int, top: int, right: int, bottom: int) -> tuple:
    """A texture rect as the fractions fontloader.cpp stores."""
    return left / TEX_W, top / TEX_H, right / TEX_W, bottom / TEX_H


# slot: (texture rect, advance, height, kerning, ascent)
FIXTURE_GLYPHS = {
    32: dict(box=(0, 0, 0, 0), advance=0.0, kerning=4.0),  # the space: no image, a width in kerning
    63: dict(box=box(20, 2, 26, 12), advance=6.0, height=10.0, kerning=0.0, ascent=10.0),  # '?'
    65: dict(box=box(4, 1, 12, 11), advance=8.0, height=10.0, kerning=-1.0, ascent=10.0),  # 'A'
    66: dict(box=box(12, 1, 20, 11), advance=8.0, height=10.0, kerning=0.0, ascent=10.0),  # 'B'
    124: dict(box=box(26, 1, 29, 11), advance=3.0, height=10.0, kerning=1.0, ascent=10.0),  # '|'
    130: dict(box=box(32, 1, 40, 11), advance=8.0, height=10.0, kerning=0.0, ascent=10.0),  # e-acute
}
FIXTURE_INK = [(4, 1, 8, 10, 255), (12, 1, 8, 10, 255), (20, 2, 6, 10, 255), (26, 1, 3, 10, 255),
               (32, 1, 8, 10, 255)]


@pytest.fixture()
def fixture_font(tmp_path):
    """Fonts/Fixture.fnt plus Fonts/fixture_font_0_Lod_A.tex: the .fnt names the texture in mixed
    case, the way daedric_font.fnt does, so the lookup has to ignore case."""
    (tmp_path / "Fixture.fnt").write_bytes(fnt_bytes(glyphs=FIXTURE_GLYPHS))
    (tmp_path / "fixture_font_0_Lod_A.tex").write_bytes(tex_bytes(ink=FIXTURE_INK))
    return tmp_path


def test_a_fnt_record_is_always_the_same_size():
    assert font_reader.FNT_BYTES == 296 + 256 * 56 == 14632
    assert len(fnt_bytes()) == font_reader.FNT_BYTES


def test_read_fnt_reads_the_header_and_all_256_slots():
    face = font_reader.read_fnt(fnt_bytes(size=20.0, glyphs=FIXTURE_GLYPHS), source="Fonts/Fixture.fnt")
    assert face.size == 20.0
    assert face.texture_name == "Fixture_Font_0_Lod_A"
    assert len(face.glyphs) == 256
    assert face.glyphs[65].advance == 8.0 and face.glyphs[65].ascent == 10.0
    assert face.glyphs[65].kerning == -1.0
    assert face.trailing_bytes == 0


def test_read_fnt_rejects_a_bad_marker_and_a_short_record():
    broken = bytearray(fnt_bytes())
    broken[8:12] = struct.pack("<i", 2)
    with pytest.raises(font_reader.FontError, match="Unexpected value at offset 8"):
        font_reader.read_fnt(bytes(broken))
    with pytest.raises(font_reader.FontError, match="too small"):
        font_reader.read_fnt(fnt_bytes()[:100])
    with pytest.raises(font_reader.FontError, match="too small"):
        font_reader.read_fnt(fnt_bytes()[:-1])


def test_the_texture_rect_uses_only_the_corners_openmw_reads():
    """fontloader.cpp:388-391 takes x from top_left, y from top_left, w from top_right.x and h from
    bottom_left.y; bottom_left.x and bottom_right are stored but ignored."""
    values = struct.unpack("<14f", struct.pack(
        "<14f", 0.0, 4 / TEX_W, 1 / TEX_H, 12 / TEX_W, 9 / TEX_H,
        2 / TEX_W, 11 / TEX_H, 30 / TEX_W, 30 / TEX_H, 9.0, 10.0, 0.0, -1.0, 10.0))
    glyph = font_reader.Glyph.from_floats(65, values)
    assert font_reader.glyph_box(glyph, TEX_W, TEX_H) == pytest.approx((4.0, 1.0, 8.0, 10.0))
    assert font_reader.pixel_box(font_reader.glyph_box(glyph, TEX_W, TEX_H)) == (4, 1, 12, 11)
    assert font_reader.has_ink(glyph, TEX_W, TEX_H)
    assert not font_reader.has_ink(font_reader.Glyph.from_floats(
        32, struct.unpack("<14f", glyph_bytes(32))), TEX_W, TEX_H)


def test_read_tex_reads_the_size_and_the_rgba_body():
    texture = font_reader.read_tex(tex_bytes(width=8, height=4), source="Fonts/a_0_Lod_A.tex")
    assert (texture.width, texture.height) == (8, 4)
    assert texture.format == "R8G8B8A8"
    assert len(texture.pixels) == 8 * 4 * 4
    assert texture.image().size == (8, 4)


def test_read_tex_rejects_a_bad_size_or_a_short_body():
    with pytest.raises(font_reader.FontError, match="too small"):
        font_reader.read_tex(b"\x00\x00")
    with pytest.raises(font_reader.FontError, match="must be positive"):
        font_reader.read_tex(struct.pack("<ii", 0, 16) + b"\x00" * 64)
    with pytest.raises(font_reader.FontError, match="too small"):
        font_reader.read_tex(struct.pack("<ii", 8, 8) + b"\x00" * 16)


def test_load_font_resolves_the_texture_name_case_insensitively(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    assert face.name == "Fixture"
    assert face.texture is not None
    assert face.texture.path.name == "fixture_font_0_Lod_A.tex"
    assert face.texture.width == TEX_W and face.texture.height == TEX_H


def test_load_font_keeps_going_when_the_texture_is_missing(tmp_path):
    (tmp_path / "Alone.fnt").write_bytes(fnt_bytes(glyphs=FIXTURE_GLYPHS))
    face = font_reader.load_font(tmp_path / "Alone.fnt", tmp_path)
    assert face.texture is None
    assert font_reader.find_tex(tmp_path, "Fixture_Font_0_Lod_A") is None
    assert font_reader.glyph_image(face, face.glyphs[65]) is None


def test_a_windows_1252_game_reads_its_font_slots_as_cp437():
    assert font_reader.font_encoding("WINDOWS-1252") == "cp437"
    assert font_reader.font_encoding("windows-1251") == "windows-1251"


def test_slot_codes_are_the_code_page_of_the_game():
    assert font_reader.slot_code(65, "cp437") == 0x41  # 'A'
    assert font_reader.slot_code(128, "cp437") == 0x00C7  # C-cedilla, not the euro sign
    assert font_reader.slot_code(130, "cp437") == 0x00E9  # e-acute, not a low quote
    assert font_reader.slot_code(156, "cp437") == 0x00A3  # pound sign
    assert font_reader.slot_code(225, "cp437") == 0x00DF  # sharp s, the shape of a Greek beta
    assert font_reader.slot_code(227, "cp437") == 0x03C0  # pi
    assert font_reader.slot_code(245, "cp437") == 0x2321  # "bottom half integral", a sign of its own
    assert font_reader.slot_code(224, "cp1251") == 0x0430  # Cyrillic a, in a Russian font
    assert font_reader.slot_code(128, "cp1252") == 0x20AC  # the euro sign, which no game font has
    assert font_reader.slot_code(0x81, "cp1252") is None  # CP1252 leaves five bytes undefined


def test_the_polish_hack_remaps_the_slot_before_the_decode():
    assert font_reader.POLISH_SLOT_MAP[0x80] == 0xC6
    assert font_reader.slot_code(0x80, "cp1250") == 0x0106  # mapUtf8Char to 0xC6, then CP1250 (C-acute)
    assert font_reader.slot_code(0x80, "cp437") == 0x00C7  # without the hack it is C-cedilla


def test_missing_signs_fall_back_to_a_similar_glyph():
    assert font_reader.extra_codes(156) == [0x00A2]  # the pound glyph also stands for the cent sign
    assert font_reader.extra_codes(89) == [0x00A5, 0x0178]  # 'Y' stands for the yen sign and Y-diaeresis
    assert font_reader.extra_codes(64) == []
    table = font_reader.code_table("cp437")
    assert table[0x00A6] == (221, "fallback")  # no broken bar in the game fonts: slot 221 stands in
    assert table[0x00A2] == (155, "slot")  # CP437 does have a cent sign, in slot 155
    assert table[ord("A")] == (65, "slot")
    assert table[0x0401] == (69, "fallback")  # Cyrillic io falls back to 'E'


def test_the_markers_mygui_needs_come_from_fixed_slots():
    assert font_reader.CURSOR_SLOT == 124  # '|' is the text cursor
    assert font_reader.NOT_DEFINED_SLOT == 63  # '?' is the not-defined marker
    assert set(font_reader.MARKER_CODES) == {"Cursor", "NotDefined", "Selected", "SelectedBack"}


def test_glyph_image_crops_the_alpha_of_the_texture(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    image = font_reader.glyph_image(face, face.glyphs[65])
    assert image.size == (8, 10)
    assert image.getpixel((0, 0)) == (255, 255, 255, 255)
    assert font_reader.glyph_image(face, face.glyphs[32]) is None  # the space has no rect


def test_the_space_advances_by_its_kerning_not_its_width():
    """The shipped fonts store 0 as the advance of every slot without an image and keep the width
    in the kerning field (6 px for the space in all four of them)."""
    space = font_reader.Glyph.from_floats(32, struct.unpack("<14f", glyph_bytes(32, kerning=6.0)))
    assert space.advance == 0.0 and space.kerning == 6.0
    assert font_reader.pen_advance(space) == 6.0
    letter = font_reader.Glyph.from_floats(65, struct.unpack(
        "<14f", glyph_bytes(65, box=box(4, 1, 12, 11), advance=8.0, height=10.0)))
    assert font_reader.pen_advance(letter) == 8.0


def test_render_line_places_the_glyph_on_the_baseline(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    image = font_reader.render_line(face, "A", padding=PADDING)
    # advance 9 plus the padding on both sides; one line box of fontSize plus the slack below it
    assert image.size == (PADDING + 8 + PADDING, PADDING * 2 + 16 + 8)
    # pen at the padding, kerning -1, image top at fontSize - ascent below the top of the line box
    assert image.getpixel((PADDING - 1, PADDING + 6)) == (255, 255, 255, 255)
    assert image.getpixel((0, 0)) == (26, 24, 22, 255)


def test_render_line_keeps_the_space_between_words(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    # 'A' 8 + the space 4 (its kerning) + 'A' 8, plus the padding on both sides
    assert font_reader.render_line(face, "A A", padding=PADDING).size[0] == PADDING + 8 + 4 + 8 + PADDING


def test_render_line_draws_the_not_defined_marker_for_a_glyph_the_font_lacks(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    table = font_reader.code_table("cp437")
    assert font_reader.glyph_for(face, 0x0410, table).index == 63  # Cyrillic A: no slot for it
    assert font_reader.glyph_for(face, ord("?"), table).index == 63


def test_ink_masks_measure_the_shape_of_a_glyph(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    mask = font_reader.ink_mask(face, face.glyphs[65])
    assert len(mask) == 10 and len(mask[0]) == 8
    assert sum(sum(row) for row in mask) == 80
    assert font_reader.mask_iou(mask, mask) == 1.0
    assert font_reader.mask_iou(mask, font_reader.ink_mask(face, face.glyphs[32])) == 0.0


def test_survey_counts_the_slots_and_the_line_height(fixture_font):
    face = font_reader.load_font(fixture_font / "Fixture.fnt", fixture_font)
    result = font_reader.survey_font(face, probes=False)
    assert result["size"] == 16.0
    assert result["line_height"]["openmw_height_line"] == 18
    assert result["texture"]["width"] == TEX_W and result["texture"]["format"] == "R8G8B8A8"
    assert result["texture"]["ink_pixels"] == sum(w * h for _, _, w, h, _ in FIXTURE_INK)
    assert result["slots"]["with_ink"] == len(FIXTURE_GLYPHS) - 1  # the space has no ink
    assert result["slots"]["no_ink_but_a_pen_width"] == 1  # the space
    assert result["slots"]["nothing_at_all"] == 256 - len(FIXTURE_GLYPHS)
    assert result["slots"]["inked_with_a_zero_advance"] == []
    assert result["slots"]["space_slot"] == {"advance": 0.0, "kerning": 4.0, "pen_advance": 4.0}
    assert result["slots"]["ranges"] == [[63, 63], [65, 66], [124, 124], [130, 130]]
    assert result["slots"]["cyrillic_slots_192_255"] == 0
    assert result["code_pages"]["ascii_printable"] == 4  # '?', 'A', 'B' and '|'
    assert result["code_pages"]["latin_1_a1_ff"] == 1  # slot 130 is e-acute under cp437
    assert result["metrics"]["advance_min"] == 3.0  # the '|'
    assert result["metrics"]["descent_max"] == 0.0
    assert result["metrics"]["rect_size_differs_from_stored_size"] == []


def test_openmw_clamps_the_font_size_of_the_widgets():
    assert font_reader.openmw_height_line(16.0) == 18
    assert font_reader.openmw_height_line(11.0) == 14  # clamped up to 12
    assert font_reader.openmw_height_line(20.0) == 20  # clamped down to 18


def test_sample_png_writes_one_image_per_font(fixture_font):
    written = font_reader.sample_png(fixture_font, fixture_font / "out")
    assert len(written) == 1
    assert written[0]["font"] == "Fixture"
    assert (fixture_font / "out" / "Fixture.png").is_file()
    assert written[0]["width"] > 0 and written[0]["height"] > 0


@pytest.mark.data
def test_every_shipped_font_reads_and_has_its_texture(project_paths):
    fonts_dir = project_paths.data_dir / "Fonts"
    if not fonts_dir.is_dir():
        pytest.skip("no Fonts folder in the Data Files")
    faces = font_reader.load_fonts(fonts_dir)
    assert len(faces) >= 4
    for face in faces:
        assert face.path.stat().st_size == font_reader.FNT_BYTES
        assert face.trailing_bytes == 0
        assert face.size in (16.0, 20.0)
        assert face.texture is not None, f"{face.name} names {face.texture_name}.tex"
        assert face.texture.width == face.texture.height in (128, 256)
        assert len(face.texture.pixels) == face.texture.width * face.texture.height * 4


@pytest.mark.data
def test_the_shipped_fonts_put_the_width_of_a_space_in_the_kerning_field(project_paths):
    fonts_dir = project_paths.data_dir / "Fonts"
    if not fonts_dir.is_dir():
        pytest.skip("no Fonts folder in the Data Files")
    for face in font_reader.load_fonts(fonts_dir):
        result = font_reader.survey_font(face, probes=False)
        assert result["slots"]["space_slot"]["advance"] == 0.0
        assert result["slots"]["space_slot"]["pen_advance"] == 6.0
        assert result["slots"]["inked_with_a_zero_advance"] == []


@pytest.mark.data
def test_the_shipped_fonts_are_ascii_plus_cp437_upper_half_without_cyrillic(project_paths):
    fonts_dir = project_paths.data_dir / "Fonts"
    if not fonts_dir.is_dir():
        pytest.skip("no Fonts folder in the Data Files")
    for face in font_reader.load_fonts(fonts_dir):
        result = font_reader.survey_font(face)
        assert result["code_pages"]["encoding"] == "cp437"
        assert result["code_pages"]["cyrillic_400_4ff"] == 0
        assert result["metrics"]["rect_size_differs_from_stored_size"] == []
        if face.name != "daedric_font":  # the scroll font is letters only
            assert result["slots"]["ascii_printable"] == 94  # slots 33-126
            assert result["slots"]["upper_half"] > 20
        if "probes" in result:
            # the upper half is ordered as CP437: an accented slot looks like its plain letter
            assert result["probes"]["cp437 reading"]["mean_iou"] > \
                result["probes"]["cp1252 reading"]["mean_iou"]
        else:  # the Daedric scroll font: too few glyphs to compare
            assert result["slots"]["with_ink"] < 60
