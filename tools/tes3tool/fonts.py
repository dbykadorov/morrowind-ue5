"""Morrowind bitmap fonts: the .fnt and .tex of Data Files/Fonts, read the way OpenMW reads them.

Reference: `FontLoader::loadBitmapFont` in `components/myguiplatform/fontloader.cpp` (vendored in
`vendor/OpenMW-src/fontloader.cpp`). The layout it reads:

    float  fontSize                  the design height of a line, in pixels
    int    1                         a marker, must be 1
    int    1                         a second marker, must be 1
    char   name[284]                 the .tex to load, without extension
    GlyphInfo glyphs[256]            14 floats each: 56 bytes, 14336 bytes in all

so a .fnt is 296 + 14336 = 14632 bytes. GlyphInfo is (unused, top_left, top_right, bottom_left,
bottom_right, width, height, unused, kerning, ascent); the texture rect OpenMW builds uses only
top_left.x, top_left.y, top_right.x and bottom_left.y. A .tex is int width, int height and then
width*height*4 bytes of RGBA; the ink of the glyphs is in the alpha channel.

Run from the repo root:
  python tools/tes3tool/fonts.py                 # survey every .fnt, write the report and the PNGs
  python tools/tes3tool/fonts.py --fonts <dir>   # another Fonts folder
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

from PIL import Image

from paths import ProjectPaths, load_paths

# fontloader.cpp:283-320: the header, then 256 records of 14 floats.
NAME_BYTES = 284
GLYPH_FLOATS = 14
GLYPH_BYTES = GLYPH_FLOATS * 4
GLYPH_COUNT = 256
HEADER_BYTES = 4 + 4 + 4 + NAME_BYTES
FNT_BYTES = HEADER_BYTES + GLYPH_COUNT * GLYPH_BYTES

# The pixel format OpenMW uploads the .tex body with (fontloader.cpp:364).
TEXTURE_FORMAT = "R8G8B8A8"
# Alpha at or above this counts as ink when measuring the shape of a glyph.
OPAQUE_MIN = 128

# fontloader.cpp:126-160: the "hack for Polish font" byte remap, applied before the CP1250 decode.
POLISH_SLOT_MAP = {
    0x80: 0xC6, 0x81: 0x9C, 0x82: 0xE6, 0x83: 0xB3, 0x84: 0xF1, 0x85: 0xB9, 0x86: 0xBF,
    0x87: 0x9F, 0x88: 0xEA, 0x89: 0xEA, 0x8A: 0x00, 0x8B: 0x00, 0x8C: 0x8F, 0x8D: 0xAF,
    0x8E: 0xA5, 0x8F: 0x8C, 0x90: 0xCA, 0x93: 0xA3, 0x94: 0xF6, 0x95: 0xF3, 0x96: 0xAF,
    0x97: 0x8F, 0x99: 0xD3, 0x9A: 0xD1, 0x9C: 0x00, 0xA0: 0xB9, 0xA1: 0xAF, 0xA2: 0xF3,
    0xA3: 0xBF, 0xA4: 0x00, 0xE1: 0x8C, 0xE3: 0x00, 0xF5: 0x00,
}

# fontloader.cpp:400-459: "fall back from unavailable Windows-1252 encoding symbols to similar
# characters available in the game fonts": the glyph of the first column is also registered for the
# code point of the second column.
FALLBACK_CODES: tuple[tuple[int, int], ...] = (
    (156, 0x00A2), (89, 0x00A5), (221, 0x00A6), (99, 0x00A9), (97, 0x00AA), (60, 0x00AB),
    (45, 0x00AD), (114, 0x00AE), (45, 0x00AF), (241, 0x00B1), (50, 0x00B2), (51, 0x00B3),
    (44, 0x00B8), (49, 0x00B9), (111, 0x00BA), (62, 0x00BB), (63, 0x00BF), (65, 0x00C6),
    (79, 0x00D8), (97, 0x00E6), (111, 0x00F8), (79, 0x0152), (111, 0x0153), (83, 0x015A),
    (115, 0x015B), (89, 0x0178), (90, 0x017D), (122, 0x017E), (102, 0x0192), (94, 0x02C6),
    (126, 0x02DC), (69, 0x0401), (137, 0x0451), (45, 0x2012), (45, 0x2013), (45, 0x2014),
    (39, 0x2018), (39, 0x2019), (44, 0x201A), (39, 0x201B), (34, 0x201C), (34, 0x201D),
    (44, 0x201E), (34, 0x201F), (43, 0x2020), (216, 0x2021), (46, 0x2026), (37, 0x2030),
    (60, 0x2039), (62, 0x203A), (101, 0x20AC), (84, 0x2122), (45, 0x2212),
)

# fontloader.cpp:474-497 and 500-511: the markers MyGUI needs and the fonts do not provide.
CURSOR_SLOT = 124  # the ASCII vertical bar is reused as the text cursor
NOT_DEFINED_SLOT = 63  # the question mark marks a glyph the font does not have
# fontloader.cpp:500-511 adds these two as empty rects: "required as well, but the fonts don't
# provide them".
MARKER_CODES = ("Cursor", "NotDefined", "Selected", "SelectedBack")

# Slot pairs whose ink says which code page the upper half of the slots follows: under CP437 an
# accented letter sits next to the plain letter, under CP1252 the same slots are punctuation.
PROBE_PAIRS: tuple[tuple[str, tuple[tuple[int, int, str], ...]], ...] = (
    ("cp437 reading", (
        (128, 67, "slot 128 = C-cedilla vs C"), (129, 117, "slot 129 = u-diaeresis vs u"),
        (130, 101, "slot 130 = e-acute vs e"), (131, 97, "slot 131 = a-circumflex vs a"),
        (142, 65, "slot 142 = A-diaeresis vs A"), (144, 69, "slot 144 = E-acute vs E"),
        (148, 111, "slot 148 = o-diaeresis vs o"), (164, 110, "slot 164 = n-tilde vs n"),
    )),
    ("cp1252 reading", (
        (130, 39, "slot 130 = low quote vs apostrophe"),
        (132, 34, "slot 132 = double low quote vs quote"),
        (133, 46, "slot 133 = ellipsis vs period"),
        (147, 34, "slot 147 = left double quote vs quote"),
        (150, 45, "slot 150 = en dash vs hyphen"), (151, 45, "slot 151 = em dash vs hyphen"),
    )),
)

SAMPLE_LINES = (
    "Morrowind Seyda Neen 0123456789",
    "!?.,:;'\"%+-*/=()[]<>#&@{|}~",
)


class FontError(Exception):
    """A .fnt or .tex that does not have the shape fontloader.cpp expects."""


@dataclass(frozen=True)
class Glyph:
    """One GlyphInfo record of fontloader.cpp:272-285, in the order the floats are stored."""

    index: int
    unused_a: float
    top_left: tuple[float, float]
    top_right: tuple[float, float]
    bottom_left: tuple[float, float]
    bottom_right: tuple[float, float]
    advance: float  # "width" in the file: the pen advance and the width of the image
    height: float
    unused_b: float
    kerning: float  # x bearing: pen position -> left edge of the image
    ascent: float  # pixels from the baseline to the top of the image

    @staticmethod
    def from_floats(index: int, values: tuple[float, ...]) -> "Glyph":
        return Glyph(index, values[0], (values[1], values[2]), (values[3], values[4]),
                     (values[5], values[6]), (values[7], values[8]), values[9], values[10],
                     values[11], values[12], values[13])


@dataclass
class FontTexture:
    """The body of a .tex: a size plus width*height*4 bytes, uploaded as R8G8B8A8."""

    name: str
    width: int
    height: int
    pixels: bytes
    path: Path | None = None
    format: str = TEXTURE_FORMAT
    _image: Image.Image | None = field(default=None, repr=False, compare=False)

    def image(self) -> Image.Image:
        """The raw body as an RGBA Pillow image."""
        if self._image is None:
            self._image = Image.frombytes("RGBA", (self.width, self.height), self.pixels,
                                          "raw", "RGBA", 0, 1)
        return self._image


@dataclass
class FontFace:
    """One .fnt: its header, its 256 slots and the texture the header names."""

    name: str
    path: Path
    size: float
    texture_name: str
    glyphs: list[Glyph]
    texture: FontTexture | None = None
    trailing_bytes: int = 0


def read_fnt(data: bytes, source: str = "") -> FontFace:
    """Parse a .fnt the way loadBitmapFont does; the texture it names is not touched here."""
    where = f" ({source})" if source else ""
    if len(data) < HEADER_BYTES:
        raise FontError(f"File too small to be a valid font{where}")
    size, = struct.unpack_from("<f", data, 0)
    for offset in (4, 8):
        if struct.unpack_from("<i", data, offset)[0] != 1:
            raise FontError(f"Unexpected value at offset {offset}{where}")
    texture_name = data[12:12 + NAME_BYTES].split(b"\x00")[0].decode("latin-1")
    if len(data) < FNT_BYTES:
        raise FontError(f"File too small to be a valid font{where}")
    glyphs = [Glyph.from_floats(i, struct.unpack_from(f"<{GLYPH_FLOATS}f", data,
                                                     HEADER_BYTES + i * GLYPH_BYTES))
              for i in range(GLYPH_COUNT)]
    path = Path(source)
    return FontFace(name=path.stem if source else "", path=path, size=size,
                    texture_name=texture_name, glyphs=glyphs, trailing_bytes=len(data) - FNT_BYTES)


def read_tex(data: bytes, source: str = "") -> FontTexture:
    """Parse a .tex body: two int32 sizes, then width*height*4 bytes of RGBA."""
    where = f" ({source})" if source else ""
    if len(data) < 8:
        raise FontError(f"File too small to be a valid bitmap{where}")
    width, height = struct.unpack_from("<ii", data, 0)
    if width <= 0 or height <= 0:
        raise FontError(f"Width and height must be positive{where}")
    need = width * height * 4
    if len(data) < 8 + need:
        raise FontError(f"File too small to be a valid bitmap{where}")
    return FontTexture(name=Path(source).name if source else "", width=width, height=height,
                       pixels=data[8:8 + need], path=Path(source) if source else None)


def find_tex(fonts_dir: Path, texture_name: str) -> Path | None:
    """The .tex a .fnt asks for. The OpenMW VFS is case-insensitive and so are these files:
    daedric_font.fnt names "Daedric_font_0_Lod_A" while the file on disk is lower case."""
    wanted = f"{texture_name.lower()}.tex"
    for candidate in sorted(fonts_dir.iterdir()):
        if candidate.is_file() and candidate.name.lower() == wanted:
            return candidate
    exact = fonts_dir / f"{texture_name}.tex"
    return exact if exact.is_file() else None


def load_font(path: Path, fonts_dir: Path | None = None) -> FontFace:
    """One .fnt plus the .tex it names; a missing texture leaves FontFace.texture None."""
    path = Path(path)
    fonts_dir = Path(fonts_dir) if fonts_dir is not None else path.parent
    face = read_fnt(path.read_bytes(), source=str(path))
    tex_path = find_tex(fonts_dir, face.texture_name)
    if tex_path is not None:
        face.texture = read_tex(tex_path.read_bytes(), source=str(tex_path))
    return face


def load_fonts(fonts_dir: Path) -> list[FontFace]:
    """Every .fnt of a Fonts folder, in file-name order."""
    fonts_dir = Path(fonts_dir)
    return [load_font(fnt, fonts_dir) for fnt in sorted(fonts_dir.glob("*.fnt"))]


def glyph_box(glyph: Glyph, width: int, height: int) -> tuple[float, float, float, float]:
    """The "coord" rect of fontloader.cpp:388-391: x, y, w, h in texture pixels.

    Only top_left.x, top_left.y, top_right.x and bottom_left.y are used: the two other corners are
    stored but ignored, and in the shipped fonts bottom_left.x is not equal to top_left.x.
    """
    x = glyph.top_left[0] * width
    y = glyph.top_left[1] * height
    w = glyph.top_right[0] * width - x
    h = glyph.bottom_left[1] * height - y
    return x, y, w, h


def pixel_box(box: tuple[float, float, float, float]) -> tuple[int, int, int, int]:
    """The same rect as left, top, right, bottom in whole texture pixels. The shipped fonts land on
    exact integers; the rounding only matters for hand-made fixtures."""
    x, y, w, h = box
    left, top = int(round(x)), int(round(y))
    return left, top, left + int(round(w)), top + int(round(h))


def has_ink(glyph: Glyph, width: int, height: int) -> bool:
    """A slot with a real texture rect. OpenMW registers a Code for every slot, empty or not."""
    _, _, w, h = glyph_box(glyph, width, height)
    return w > 0 and h > 0


def pen_advance(glyph: Glyph) -> float:
    """How far the pen moves for a glyph.

    In the shipped fonts every slot that has an image stores its advance in the "width" field (it
    is exactly the width of the rect) and every slot without one stores 0 there; the space (slot
    32) then carries its width in the "kerning" field - 6 px in all four fonts. OpenMW hands both
    numbers to MyGUI (as `advance` and as `bearing.x`), and what MyGUI makes of a zero advance
    cannot be checked here without running it; the sample renders use the kerning value when the
    slot has no image, otherwise words come out glued together.
    """
    return glyph.advance if glyph.advance > 0 else glyph.kerning


def font_encoding(from_type: str) -> str:
    """The code page of the slots: fontloader.cpp:206-210 maps a WINDOWS-1252 game onto CP437."""
    name = from_type.strip().lower().replace("-", "").replace("_", "")
    if name in ("windows1252", "cp1252", "1252"):
        return "cp437"
    return from_type.strip()


def slot_code(index: int, encoding: str = "cp437") -> int | None:
    """The code point of a slot: getUnicode() of fontloader.cpp:170-181.

    None when the byte has no character in that code page (CP1252 leaves five slots undefined).
    """
    if encoding.lower().replace("-", "").replace("_", "") in ("cp1250", "windows1250"):
        index = POLISH_SLOT_MAP.get(index, index)
    try:
        return ord(bytes([index & 0xFF]).decode(encoding))
    except (UnicodeDecodeError, LookupError):
        return None


def extra_codes(index: int) -> list[int]:
    """Code points registered for this slot besides its own (FALLBACK_CODES)."""
    return [code for slot, code in FALLBACK_CODES if slot == index]


def code_table(encoding: str = "cp437") -> dict[int, tuple[int, str]]:
    """Code point -> (slot, how it got there): its own slot first, then the fallbacks."""
    table: dict[int, tuple[int, str]] = {}
    for index in range(GLYPH_COUNT):
        code = slot_code(index, encoding)
        if code is not None:
            table.setdefault(code, (index, "slot"))
    for slot, code in FALLBACK_CODES:
        table.setdefault(code, (slot, "fallback"))
    return table


def glyph_for(face: FontFace, code: int, table: dict[int, tuple[int, str]] | None = None) -> Glyph:
    """The glyph a code point is drawn with; unknown code points get the NotDefined marker."""
    table = table if table is not None else code_table()
    return face.glyphs[table.get(code, (NOT_DEFINED_SLOT,))[0]]


def glyph_image(face: FontFace, glyph: Glyph) -> Image.Image | None:
    """The glyph as a white RGBA image whose alpha is the coverage in the font texture."""
    if face.texture is None:
        return None
    left, top, right, bottom = pixel_box(glyph_box(glyph, face.texture.width, face.texture.height))
    if right <= left or bottom <= top:
        return None
    crop = face.texture.image().crop((left, top, right, bottom))
    white = Image.new("L", crop.size, 255)
    return Image.merge("RGBA", (white, white, white, crop.getchannel("A")))


def render_line(face: FontFace, text: str, encoding: str = "cp437", scale: int = 1,
                padding: int = 6) -> Image.Image:
    """Lay a line out the way MyGUI::ResourceManualFont does and draw it with Pillow.

    The pen advances by `advance`; the image top sits `size - ascent` below the top of the line box,
    so the baseline is the bottom of the line box and descenders fall out of it. A code point with
    no glyph is drawn with the NotDefined marker (the '?' of slot 63) that fontloader.cpp:490-497
    registers for exactly that case.
    """
    table = code_table(encoding)
    line_height = int(round(face.size))
    rows = text.split("\n")
    pens = []
    for row in rows:
        pen = padding
        for char in row:
            pen += pen_advance(glyph_for(face, ord(char), table))
        pens.append(pen)
    width = int(round(max(pens) + padding))
    height = padding * 2 + line_height * len(rows) + 8
    canvas = Image.new("RGBA", (width, height), (26, 24, 22, 255))
    for row_index, row in enumerate(rows):
        top = padding + row_index * line_height
        for guide, colour in ((top, (96, 120, 96, 255)), (top + line_height, (150, 70, 70, 255))):
            if 0 <= guide < height:
                for x in range(padding, max(padding, width - padding)):
                    canvas.putpixel((x, guide), colour)
        pen = float(padding)
        for char in row:
            glyph = glyph_for(face, ord(char), table)
            image = glyph_image(face, glyph)
            if image is not None:
                x = pen + glyph.kerning
                y = top + (face.size - glyph.ascent)
                canvas.alpha_composite(image, (int(round(x)), int(round(y))))
            pen += pen_advance(glyph)
    if scale != 1:
        canvas = canvas.resize((width * scale, height * scale), Image.NEAREST)
    return canvas


# The three ways a line sits in the box it is wrapped to (the align of MyGUI::TextBox and of the UE
# widget of runtime step 21).
ALIGNMENTS = ("left", "center", "right")


def measure_line(face: FontFace, text: str, table: dict[int, tuple[int, str]] | None = None) -> float:
    """Where the pen ends after a line: the sum of the pen advances, spaces and empty slots included."""
    table = table if table is not None else code_table()
    return sum(pen_advance(glyph_for(face, ord(char), table)) for char in text)


def wrap_lines(face: FontFace, text: str, wrap: float = 0.0, encoding: str = "cp437") -> list[str]:
    """The lines a text is drawn as: the newlines of the text first, then a greedy word wrap to `wrap`
    pixels (0 or less: no wrap). Words are split on spaces; a word wider than the box keeps its own
    line and overflows it, as MyGUI does - there is no hyphenation in a bitmap font."""
    table = code_table(encoding)
    space = pen_advance(glyph_for(face, 32, table))
    rows: list[str] = []
    for row in text.split("\n"):
        if wrap <= 0:
            rows.append(row)
            continue
        words = row.split(" ")
        line: list[str] = []
        pen = 0.0
        for word in words:
            width = measure_line(face, word, table)
            if line and pen + space + width > wrap:
                rows.append(" ".join(line))
                line, pen = [word], width
            else:
                pen += (space if line else 0.0) + width
                line.append(word)
        rows.append(" ".join(line))
    return rows


def layout_text(face: FontFace, text: str, wrap: float = 0.0, align: str = "left", scale: int = 1,
                encoding: str = "cp437") -> dict:
    """Lay a text out the way SMwText does, and return it as data a test can compare against.

    The rules are the ones of `render_line` above, without the padding of the sample pictures: the line
    box is `fontSize` tall (`line_height`, the decision of the step 21 spec), the pen moves by
    `pen_advance`, the image of a glyph sits `kerning` right of the pen and `fontSize - ascent` below the
    top of its line box, and its size is the texture rect of the slot (so a bitmap is drawn 1:1 and
    `scale` is a whole-number zoom). A slot with no image moves the pen and draws nothing.

    `wrap` > 0 breaks the lines to that width and aligns them in a box of it; `width` is that box, and
    `text_width` the widest line, which is what a widget asks for when it is not wrapped.
    """
    if align not in ALIGNMENTS:
        raise FontError(f"Unknown alignment {align!r}: expected one of {ALIGNMENTS}")
    table = code_table(encoding)
    line_height = face.size
    lines = wrap_lines(face, text, wrap, encoding=encoding)
    widths = [measure_line(face, line, table) for line in lines]
    box = wrap if wrap > 0 else (max(widths) if widths else 0.0)
    tex_w = face.texture.width if face.texture else 0
    tex_h = face.texture.height if face.texture else 0
    glyphs = []
    for row, line in enumerate(lines):
        slack = box - widths[row]
        offset = 0.0 if align == "left" else (slack / 2.0 if align == "center" else slack)
        offset = max(0.0, offset)
        pen = 0.0
        for char in line:
            glyph = glyph_for(face, ord(char), table)
            left, top, right, bottom = pixel_box(glyph_box(glyph, tex_w, tex_h))
            if right > left and bottom > top:
                glyphs.append({
                    "code": ord(char),
                    "slot": glyph.index,
                    "line": row,
                    "src": [left, top, right, bottom],
                    "x": (offset + pen + glyph.kerning) * scale,
                    "y": (row * line_height + (face.size - glyph.ascent)) * scale,
                    "w": (right - left) * scale,
                    "h": (bottom - top) * scale,
                })
            pen += pen_advance(glyph)
    return {
        "text": text,
        "wrap": wrap,
        "align": align,
        "scale": scale,
        "font_size": face.size,
        "lines": len(lines),
        "line_height": line_height * scale,
        "line_widths": [width * scale for width in widths],
        "text_width": (max(widths) if widths else 0.0) * scale,
        "width": box * scale,
        "height": len(lines) * line_height * scale,
        "glyphs": glyphs,
    }


def ink_mask(face: FontFace, glyph: Glyph) -> list[list[int]]:
    """The ink of a glyph as rows of 0/1 over its texture rect (alpha >= OPAQUE_MIN)."""
    if face.texture is None:
        return []
    left, top, right, bottom = pixel_box(glyph_box(glyph, face.texture.width, face.texture.height))
    if right <= left or bottom <= top:
        return []
    alpha = face.texture.image().getchannel("A")
    data = alpha.tobytes()
    stride = face.texture.width
    return [[1 if data[(top + y) * stride + left + x] >= OPAQUE_MIN else 0 for x in range(right - left)]
            for y in range(bottom - top)]


def mask_iou(a: list[list[int]], b: list[list[int]], reach: int = 6) -> float:
    """Best IoU of two ink masks over shifts of up to `reach` pixels on both axes."""
    if not a or not b:
        return 0.0
    height_b, width_b = len(b), len(b[0])
    best = 0.0
    for dy in range(-reach, reach + 1):
        for dx in range(-reach, reach + 1):
            inter = union = 0
            for y, row in enumerate(a):
                yy = y + dy
                if not 0 <= yy < height_b:
                    continue
                b_row = b[yy]
                for x, value in enumerate(row):
                    xx = x + dx
                    if not 0 <= xx < width_b:
                        continue
                    inter += value & b_row[xx]
                    union += value | b_row[xx]
            if union:
                best = max(best, inter / union)
    return best


def slot_ranges(slots: list[int]) -> list[list[int]]:
    """[start, end] pairs of consecutive slot numbers."""
    out: list[list[int]] = []
    for slot in sorted(slots):
        if out and slot == out[-1][1] + 1:
            out[-1][1] = slot
        else:
            out.append([slot, slot])
    return out


def ink_pixels(face: FontFace) -> int:
    """Texture pixels with any coverage: how much ink the atlas carries."""
    if face.texture is None:
        return 0
    return sum(1 for value in face.texture.image().getchannel("A").tobytes() if value)


def code_page_counts(codes: list[int], encoding: str) -> dict:
    """Which parts of the code page the inked slots reach."""
    return {
        "encoding": encoding,
        "codes": len(codes),
        "ascii_printable": len([c for c in codes if 32 <= c <= 126]),
        "latin_1_a1_ff": len([c for c in codes if 0xA1 <= c <= 0xFF]),
        "cp1252_punctuation_80_9f": len([c for c in codes if 0x80 <= c <= 0x9F]),
        "cyrillic_400_4ff": len([c for c in codes if 0x400 <= c <= 0x4FF]),
        "other": len([c for c in codes if not (32 <= c <= 0xFF or 0x400 <= c <= 0x4FF)]),
        "max_code": max(codes, default=0),
    }


def openmw_height_line(size: float) -> int:
    """The MyGUI line height OpenMW forces on its widgets: fontloader.cpp:204 and 528-531."""
    return max(12, min(18, int(size))) + 2


def probe_font(face: FontFace, inked: set[int]) -> dict:
    """Compare the ink of slot pairs to tell CP437 ordering from CP1252 ordering."""
    out = {}
    for label, pairs in PROBE_PAIRS:
        used = [(a, b, what) for a, b, what in pairs if a in inked and b in inked]
        if not used:
            return {}  # a font without the letters to compare (the Daedric scroll font)
        values = [{"what": what, "iou": round(mask_iou(ink_mask(face, face.glyphs[a]),
                                                       ink_mask(face, face.glyphs[b])), 3)}
                  for a, b, what in used]
        out[label] = {
            "pairs": values,
            "mean_iou": round(sum(v["iou"] for v in values) / len(values), 3) if values else 0.0,
        }
    return out


def survey_font(face: FontFace, encoding: str = "cp437", probes: bool = True) -> dict:
    """Everything the interface spec needs to know about one font."""
    width = face.texture.width if face.texture else 0
    height = face.texture.height if face.texture else 0
    inked = {g.index for g in face.glyphs if has_ink(g, width, height)}
    no_ink = [g for g in face.glyphs if g.index not in inked]
    roomy = [g for g in no_ink if pen_advance(g) > 0]
    space = face.glyphs[32]
    inked_glyphs = [g for g in face.glyphs if g.index in inked]
    codes = [c for c in (slot_code(i, encoding) for i in inked) if c is not None]
    result = {
        "font": face.name,
        "fnt": str(face.path),
        "fnt_bytes": face.path.stat().st_size if face.path.is_file() else None,
        "fnt_trailing_bytes": face.trailing_bytes,
        "size": face.size,
        "line_height": {
            "default_height": face.size,
            "baseline_at_the_bottom_of_the_line_box": True,
            "openmw_height_line": openmw_height_line(face.size),
        },
        "texture": {
            "named_by_fnt": face.texture_name,
            "path": str(face.texture.path) if face.texture else None,
            "found": face.texture is not None,
            "width": width,
            "height": height,
            "format": face.texture.format if face.texture else None,
            "bytes": len(face.texture.pixels) if face.texture else 0,
            "ink_pixels": ink_pixels(face),
        },
        "slots": {
            "total": GLYPH_COUNT,
            "with_ink": len(inked),
            "no_ink_but_a_pen_width": len(roomy),
            "nothing_at_all": len(no_ink) - len(roomy),
            "ranges": slot_ranges(sorted(inked)),
            "ascii_printable": len([i for i in inked if 33 <= i <= 126]),
            "upper_half": len([i for i in inked if i >= 128]),
            "cyrillic_slots_192_255": len([i for i in inked if 192 <= i <= 255]),
            "inked_with_a_zero_advance": [g.index for g in face.glyphs
                                          if g.index in inked and g.advance <= 0],
            "space_slot": {"advance": space.advance, "kerning": space.kerning,
                           "pen_advance": pen_advance(space)},
            "not_defined_marker": {"slot": NOT_DEFINED_SLOT, "has_ink": NOT_DEFINED_SLOT in inked,
                                   "pen_advance": pen_advance(face.glyphs[NOT_DEFINED_SLOT])},
            "cursor_marker": {"slot": CURSOR_SLOT, "has_ink": CURSOR_SLOT in inked,
                              "pen_advance": pen_advance(face.glyphs[CURSOR_SLOT])},
        },
        "code_pages": code_page_counts(codes, encoding),
        "metrics": {
            "advance_min": min((g.advance for g in inked_glyphs), default=0),
            "advance_max": max((g.advance for g in inked_glyphs), default=0),
            "height_max": max((g.height for g in inked_glyphs), default=0),
            "ascent_min": min((g.ascent for g in inked_glyphs), default=0),
            "ascent_max": max((g.ascent for g in inked_glyphs), default=0),
            "descent_max": max((g.height - g.ascent for g in inked_glyphs), default=0),
            "kerning_values": sorted({g.kerning for g in face.glyphs}),
            "kerning_of_inked_glyphs": sorted({g.kerning for g in inked_glyphs}),
            "rect_size_differs_from_stored_size": [
                g.index for g in face.glyphs
                if has_ink(g, width, height)
                and (round(glyph_box(g, width, height)[2]) != round(g.advance)
                     or round(glyph_box(g, width, height)[3]) != round(g.height))
            ],
        },
        "sample": "".join(chr(c) for c in sorted(codes)[:96] if c > 32),
    }
    if probes and face.texture is not None:
        found = probe_font(face, inked)
        if found:
            result["probes"] = found
    return result


def sample_png(fonts_dir: Path, out_dir: Path, encoding: str = "cp437") -> list[dict]:
    """Render one sample block per font to <out_dir>/<font>.png; says what was written."""
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for face in load_fonts(fonts_dir):
        upper = "".join(
            chr(code) for index in range(128, GLYPH_COUNT)
            if face.texture and has_ink(face.glyphs[index], face.texture.width, face.texture.height)
            and (code := slot_code(index, encoding)) is not None and code > 32
        )
        text = "\n".join(SAMPLE_LINES + (upper,))
        image = render_line(face, text, encoding=encoding)
        path = out_dir / f"{face.name}.png"
        image.convert("RGB").save(path)
        written.append({"font": face.name, "png": str(path), "width": image.width,
                        "height": image.height, "lines": text.count("\n") + 1,
                        "third_line": upper})
    return written


def fonts_dir_of(paths: ProjectPaths) -> Path:
    return paths.data_dir / "Fonts"


def survey(fonts_dir: Path, png_dir: Path, encoding: str = "cp437") -> dict:
    """Read every font, render the samples, return the survey."""
    fonts_dir = Path(fonts_dir)
    faces = load_fonts(fonts_dir)
    return {
        "fonts_dir": str(fonts_dir),
        "encoding": encoding,
        "fonts": [survey_font(face, encoding=encoding) for face in faces],
        "pngs": sample_png(fonts_dir, png_dir, encoding=encoding),
    }


def _table(header: list[str], rows: list[list]) -> list[str]:
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    for row in rows:
        lines.append("| " + " | ".join(str(cell) for cell in row) + " |")
    return lines


def render_markdown(result: dict) -> str:
    fonts = result["fonts"]
    lines = [
        "# The bitmap fonts of Morrowind (groundwork for the interface spec)", "",
        "Made by `tools/tes3tool/fonts.py` from `FontLoader::loadBitmapFont` of OpenMW 0.48",
        "(vendored in `vendor/OpenMW-src/fontloader.cpp`). Every number is read from the files of",
        f"`{result['fonts_dir']}`; the slot to code point mapping uses the code page `{result['encoding']}`,",
        "the one OpenMW picks for a WINDOWS-1252 game (fontloader.cpp:206-210).", "",
        "## 1. The file layout, as OpenMW reads it", "",
        "A `.fnt` is one fixed-size record: no counts, no offsets, always 256 slots.", "",
        *_table(["field", "bytes", "note"], [
            ["float fontSize", 4, "design height of a line, in pixels"],
            ["int 1", 4, "marker, must be 1"],
            ["int 1", 4, "second marker, must be 1"],
            ["char name[284]", NAME_BYTES, "the .tex to load, without extension"],
            [f"GlyphInfo[{GLYPH_COUNT}]", GLYPH_COUNT * GLYPH_BYTES,
             "14 floats each: unused, 4 corners, width, height, unused, kerning, ascent"],
        ]), "",
        f"Total {FNT_BYTES} bytes, which is the size of every shipped `.fnt`. The texture rect is",
        "`x = top_left.x * tex_w`, `y = top_left.y * tex_h`, `w = top_right.x * tex_w - x`,",
        "`h = bottom_left.y * tex_h - y`: the other two corners are stored but ignored, and",
        "`bottom_left.x` is not equal to `top_left.x` in the shipped fonts, so the four corners are",
        "not a rectangle.", "",
        f"A `.tex` is `int width`, `int height`, then `width*height*4` bytes uploaded as `{TEXTURE_FORMAT}`.",
        "The ink of the glyphs is in the **alpha** channel; RGB is white. The name of the .tex comes",
        "from the .fnt header and is matched case-insensitively: `daedric_font.fnt` asks for",
        "`Daedric_font_0_Lod_A` while the file on disk is lower case.", "",
        "## 2. The four fonts", "",
        *_table(["font", "fontSize", "texture", "format", "ink pixels", "slots with ink",
                 "ASCII 33-126", "slots >= 128", "slots 192-255"],
                [[f["font"], f["size"], f"{f['texture']['width']}x{f['texture']['height']}",
                  f["texture"]["format"], f["texture"]["ink_pixels"], f["slots"]["with_ink"],
                  f["slots"]["ascii_printable"], f["slots"]["upper_half"],
                  f["slots"]["cyrillic_slots_192_255"]] for f in fonts]), "",
        "Slot ranges that hold ink; the slots that carry no image but still move the pen, and the",
        "slots that hold nothing at all:", "",
        *_table(["font", "ranges with ink", "no image but a pen width", "nothing at all",
                 "space slot: advance / kerning"],
                [[f["font"], ", ".join(f"{a}-{b}" for a, b in f["slots"]["ranges"]),
                  f["slots"]["no_ink_but_a_pen_width"], f["slots"]["nothing_at_all"],
                  f"{f['slots']['space_slot']['advance']} / {f['slots']['space_slot']['kerning']}"]
                 for f in fonts]), "",
        "## 3. Code pages", "",
        "A slot number is a byte of the game's code page, not a code point. OpenMW decodes it as CP437",
        "when the game files are WINDOWS-1252 (English Morrowind), and as the game code page otherwise",
        "(CP1251 for Russian; CP1250 for Polish, where the byte is first remapped by `mapUtf8Char`).",
        "OpenMW also registers extra code points for some slots so that missing CP1252 signs fall back",
        f"to a similar glyph ({len(FALLBACK_CODES)} pairs in `FALLBACK_CODES`).", "",
        *_table(["font", "encoding", "codes", "ASCII 32-126", "Latin-1 A1-FF", "CP1252 80-9F",
                 "Cyrillic 400-4FF", "other", "highest code"],
                [[f["font"], f["code_pages"]["encoding"], f["code_pages"]["codes"],
                  f["code_pages"]["ascii_printable"], f["code_pages"]["latin_1_a1_ff"],
                  f["code_pages"]["cp1252_punctuation_80_9f"], f["code_pages"]["cyrillic_400_4ff"],
                  f["code_pages"]["other"], hex(f["code_pages"]["max_code"])] for f in fonts]), "",
        "The upper half of the shipped fonts is ordered as CP437, not as CP1252. Measured by comparing",
        "the ink of a slot with the ink of the letter each reading expects next to it (best IoU of the",
        "ink masks over shifts of up to 6 pixels):", "",
        *_table(["font", "mean IoU, CP437 reading", "mean IoU, CP1252 reading"],
                [[f["font"], f["probes"]["cp437 reading"]["mean_iou"],
                  f["probes"]["cp1252 reading"]["mean_iou"]] for f in fonts if "probes" in f]), "",
        "So slot 130 is e-acute and not a low quote, slot 144 is E-acute and not an undefined byte.",
        "Past slot 164 only slots 225, 227 and 245 carry ink at all (225 alone in",
        "`century_gothic_font_regular`). Under CP437 those decode as sharp s, pi and U+2321 (a bottom",
        "half integral): signs the game added for its own texts, not letters; they are the two \"other\"",
        "codes in the table above.", "",
        "**No Cyrillic in these four fonts**: slots 192-255 hold only those three signs, so a Russian",
        "interface cannot be built from them; the Russian localization ships its own .fnt set where",
        "those slots hold U+0410-U+042F (that is why OpenMW keeps the code page of the ESM as a setting).", "",
        "## 4. Line height and glyph metrics", "",
        *_table(["font", "fontSize", "MyGUI HeightLine", "advance min/max", "max height",
                 "ascent min/max", "max descent", "kerning of inked glyphs"],
                [[f["font"], f["size"], f["line_height"]["openmw_height_line"],
                  f"{f['metrics']['advance_min']}/{f['metrics']['advance_max']}",
                  f["metrics"]["height_max"],
                  f"{f['metrics']['ascent_min']}/{f['metrics']['ascent_max']}",
                  f["metrics"]["descent_max"],
                  ", ".join(str(v) for v in f["metrics"]["kerning_of_inked_glyphs"])] for f in fonts]), "",
        "The kerning field is one constant for every glyph that has an image (-1 in the Gothic fonts,",
        "0 in the Daedric one): the image already contains the side bearing, so the pen moves by the",
        "width of the image and the glyph is drawn one pixel to the left of the pen. There is no",
        "per-pair kerning in the format.", "",
        "The baseline is the bottom of the line box: the image top is `fontSize - ascent` below the top",
        "of the box, so a glyph with `height > ascent` hangs below the line by up to `max descent`.",
        "The rect size and the stored `width`/`height` agree for every inked slot of these fonts",
        f"(mismatches found: {sum(len(f['metrics']['rect_size_differs_from_stored_size']) for f in fonts)},",
        f"inked slots with a zero advance: {sum(len(f['slots']['inked_with_a_zero_advance']) for f in fonts)}).",
        "**The space is the odd one:** in all four fonts slot 32 has no image and an advance of 0,",
        "and its width (6 px) sits in the `kerning` field instead; the same happens to every other",
        "empty slot. OpenMW passes the first number to MyGUI as `advance` and the second as",
        "`bearing.x`, and what MyGUI does with a zero advance cannot be checked here (running",
        "OpenMW is out of scope). For a UE layout the safe rule is: pen advance = `advance` when the",
        "slot has an image, otherwise the `kerning` value; the sample lines above are rendered that",
        "way, and without it words come out glued together.",
        "OpenMW does not use the fontSize of the .fnt as the on-screen size: it clamps the `font size`",
        "setting to 12-18 (fontloader.cpp:204) and forces `HeightLine = font size + 2` on its widgets",
        "(fontloader.cpp:528-531). The .fnt is baked at one pixel size only.", "",
        "## 5. Sample lines", "",
        "Rendered by Pillow from the alpha of the .tex, one PNG per font in",
        "`runtime/cache/reports/fonts/`. The green line is the top of the line box, the red line the",
        "baseline (its bottom). Code points the font has no slot for are drawn with the NotDefined",
        "marker (the '?'), which is what OpenMW shows.", "",
        *_table(["png", "image", "lines", "the '?' marker", "the '|' cursor",
                 "third line: slots 128-255 with ink"],
                [[p["png"], f"{p['width']}x{p['height']}", p["lines"],
                  ("yes" if next(f for f in fonts if f["font"] == p["font"])["slots"]
                   ["not_defined_marker"]["has_ink"] else "missing: unknown signs are invisible"),
                  ("yes" if next(f for f in fonts if f["font"] == p["font"])["slots"]
                   ["cursor_marker"]["has_ink"] else "missing"), p["third_line"]]
                 for p in result["pngs"]]), "",
        "The third line of every block is the upper half of the font in slot order, decoded as CP437.",
        "The Daedric scroll font has only letters: it has no '?' either, so its NotDefined marker is an",
        "empty rect and unknown characters in a daedric text are simply invisible - worth knowing",
        "before a UI screen sets that face.", "",
        "## 6. What an Unreal UI needs from this", "",
        "Per font, two assets, both produced once by this tool and imported:", "",
        "1. **One texture atlas**: the .tex as it stands (256x256 for the three Gothic fonts, 128x128",
        "   for Daedric). Only the alpha channel carries information, so it can be imported as a",
        "   single-channel mask (G8) or kept RGBA8; sRGB off, no mipmaps for UI, and a compression",
        "   setup that does not smear the alpha (mask/default rather than DXT5 on thin strokes). UE",
        "   cannot read `.tex`, so the atlas has to go out as PNG (or be packed into one atlas page",
        "   with the other fonts).",
        "2. **One glyph table**: 256 rows of `code point -> atlas rect (x, y, w, h in pixels), advance,`",
        "   `bearing (kerning, fontSize - ascent), line height`, plus the extra code points of",
        "   `FALLBACK_CODES` (the same rect registered under a second code point), plus the four",
        "   markers MyGUI needs and the fonts do not have: the text cursor (the '|' of slot 124), the",
        "   NotDefined marker (the '?' of slot 63) and the two selection markers (empty rects).",
        "   A row fits in `uint16 code + uint16 rect[4] + uint8 advance + int8 bearing[2]`, so 256 rows",
        "   is under 4 kB per font: the table can be a static array in the C++ UI code, no font",
        "   asset, no shaping. The `advance` stored for a slot with no image (the space) is the",
        "   `kerning` field, not the `width` field - see section 4.", "",
        "What the .fnt does **not** give, and the spec has to decide on:", "",
        "- **Scaling.** The bitmap is baked at one size (16 px for the regular and the Daedric fonts,",
        "  20 px for `century_gothic_big`); there is no hinting and no second size. At a UI scale other",
        "  than 1 the atlas is resampled (nearest for the original pixel look, bilinear for a soft one).",
        "  OpenMW's answer was to clamp the setting to 12-18 px and to pick a different .fnt",
        "  (`Fonts\\Font 0/1/2`) instead of scaling.",
        "- **Line height.** `fontSize` for the text box, `fontSize + 2` for widget rows as OpenMW does,",
        "  and `max descent` of slack under the baseline, or descenders are clipped.",
        "- **Kerning.** Only a per-glyph left bearing (`kerning`) and a pen advance; the format has no",
        "  pair kerning, so the UI gets the same slightly loose spacing as the original.",
        "- **Which font for what.** OpenMW maps the face `daedric` to the scroll font",
        "  (`FontLoader::getFontForFace`) and everything else to the default font; the names come from",
        "  `Fonts\\Font 0/1/2` of Morrowind.ini, which is not in this Data Files folder, so the mapping",
        "  is a project setting here, not data.",
        "- **Text colour.** The atlas is white ink: colour comes from the vertex colour of the text",
        "  (Morrowind's `FontColor_color_*` settings in `config/fallback.cfg`), not from the texture.",
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--fonts", default="", help="a Fonts folder, default <Data Files>/Fonts")
    parser.add_argument("--encoding", default="cp437",
                        help="code page of the slots: cp437 (English), cp1251 (Russian), cp1250 (Polish)")
    parser.add_argument("--out", default="", help="report path, default <cache>/reports/fonts_survey.md")
    args = parser.parse_args()

    paths = load_paths()
    fonts_dir = Path(args.fonts) if args.fonts else fonts_dir_of(paths)
    if not fonts_dir.is_dir():
        print(f"ERROR: {fonts_dir} not found", file=sys.stderr)
        return 1
    result = survey(fonts_dir, paths.reports_dir / "fonts", encoding=args.encoding)
    out = Path(args.out) if args.out else paths.reports_dir / "fonts_survey.md"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(render_markdown(result), encoding="utf-8")
    out.with_suffix(".json").write_text(json.dumps(result, indent=1, sort_keys=True), encoding="utf-8")
    for face in result["fonts"]:
        print(f"{face['font']}: size={face['size']} "
              f"tex={face['texture']['width']}x{face['texture']['height']} "
              f"ink={face['slots']['with_ink']}/{GLYPH_COUNT} "
              f"ascii={face['slots']['ascii_printable']} upper={face['slots']['upper_half']} "
              f"slots_192_255={face['slots']['cyrillic_slots_192_255']} "
              f"space={face['slots']['space_slot']['pen_advance']}")
    print(f"report: {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
