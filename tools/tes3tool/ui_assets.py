"""The interface assets of Morrowind: every texture and font the original UI is built from.

Reference: the MyGUI skins and layouts of OpenMW 0.48 (`files/data/mygui/openmw_*.skin.xml` and
`*.layout`, vendored in `vendor/OpenMW-src/mygui/`) name the textures the interface uses, and say
what they are for: `openmw_windows.skin.xml` builds a window out of `menu_thick_border_*` pieces,
`openmw_button.skin.xml` out of `menu_button_frame_*`, `openmw_hud_energybar.skin.xml` fills
`menu_small_energy_bar_*`, `openmw_journal.skin.xml` pages `tx_menubook*`, `openmw_resources.xml`
holds the pointer images `tx_cursor`/`tx_cursormove`/`cursor_drop_ground`. The main menu buttons
(`menu_newgame*`) and the splash screens are named in OpenMW's C++ (`MWGui/MMMainMenu.cpp`) and in
the game's own load screens, not in a layout.

What is collected, and why:
  * `textures/` files whose name starts with one of `TEXTURE_PREFIXES` (the `menu_`, `tx_menu*`,
    `tx_cursor*`, `tx_compass`, `tx_journal*`, `tx_scroll*`, `tx_book*`, `tx_mainmenu*` and
    `splash*` families), plus every texture a vendored mygui file names (`named_by = "mygui"`):
    `compass.dds`, `target.dds`, `door_icon.dds` are interface textures that no prefix would find.
  * the whole `icons/` tree: `icons/<letter>/` is the item icon of every base object (a rmor,
    c lothing, w eapon, m isc, n gredient, l ight), `icons/s/` the spell and magic effect icons,
    `icons/k/` the skill and attribute icons, `icons/` itself the few widget icons;
  * the whole `bookart/` tree (the pictures shown in books);
  * the loose `Fonts/` folder (.fnt + .tex, counted only: `fonts.py` reads them) and the loose
    `Splash/` folder (the load screens, TGA on disk).

For every asset the survey records the path, the size in the archive, the container format and the
width x height read from the header only - never the pixels.

Run from the repo root:
  python tools/tes3tool/ui_assets.py                 # survey, write json + txt reports
  python tools/tes3tool/ui_assets.py --data <dir>    # another Data Files folder
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

from bsa_reader import BsaArchive
from paths import ProjectPaths, load_paths

ARCHIVES = ("Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa")
# Only the header is read: DDS is 128 bytes before its first pixel, TGA 18, BMP 54.
HEADER_BYTES = 128
# Texture families of the interface, as listed in the task; "cursor_" is added for the drop
# cursors, which belong to the same family as tx_cursor.
TEXTURE_PREFIXES = ("menu_", "tx_menu", "tx_cursor", "cursor_", "tx_compass", "tx_journal",
                    "tx_scroll", "tx_book", "tx_mainmenu", "splash")
# Loose folders that are interface data wholesale.
LOOSE_FOLDERS = ("Fonts", "Splash")
# Folder prefixes inside Data Files that are surveyed wholesale (case-insensitive match).
WHOLE_TREE_FOLDERS = ("icons", "bookart")
IMAGE_SUFFIXES = (".dds", ".tga", ".bmp")

GROUPS = (
    "window frames and borders", "buttons", "bars", "cursors", "compass and map",
    "journal and books", "main menu and splash", "item icons", "magic icons", "skill icons",
    "other",
)

# The pieces of a window frame: openmw_windows.skin.xml (Box skin MW_Box) and
# openmw_hud_box.skin.xml (HUD_Box) lay these out edge by edge.
FRAME_PREFIXES = ("menu_thick_border", "menu_thin_border", "menu_head_block", "menu_button_frame",
                  "menu_icon_frame", "menu_rightbutton", "tx_border")
FRAME_NAMES = ("menu_divider", "tx_menu_4x4white", "tx_menu_8x8black", "tx_menu_8x8grad")
# The main menu of the original game: MMMainMenu.cpp sets these on its buttons, each with an
# "_over" and a "_pressed" variant.
MAIN_MENU_NAMES = ("menu_newgame", "menu_loadgame", "menu_savegame", "menu_options",
                   "menu_exitgame", "menu_return", "menu_credits", "menu_morrowind")
# icons/<folder>: s = spells and magic effects, k = skills and attributes; every other letter is
# the item icon of a base object.
ICON_FOLDER_GROUPS = {"s": "magic icons", "k": "skill icons"}
# Files of icons/ itself that are widget parts rather than item icons.
ICON_ROOT_GROUPS = {
    "menu_scrollbar": "bars", "menu_elevator": "bars", "menu_up_arrow": "buttons",
    "menu_down_arrow": "buttons", "menu_number_inc": "buttons", "menu_number_dec": "buttons",
}
MAP_PREFIXES = ("menu_compass", "menu_map_", "map_marker", "compass", "target", "door_icon")
JOURNAL_PREFIXES = ("tx_menubook", "tx_book", "tx_scroll", "tx_parchment", "tx_paper",
                    "menu_book", "tx_paper")
BUTTON_SUFFIXES = ("_idle", "_over", "_pressed")
BUTTON_NAMES = ("menu_scroll_arrow", "menu_scroll_up", "menu_scroll_down", "menu_scroll_left",
                "menu_scroll_right", "menu_number_inc", "menu_number_dec", "menu_size_button",
                "tx_scroll_close", "tx_scroll_take")
# "bar" only counts as a bar when it stands alone: menu_bar_gray and menu_scroll_vertbar_vert are
# bars, menu_icon_barter is not.
BAR_RE = re.compile(r"(^|_)bar(_|$)|scrollbar|hortbar|vertbar|elevator|scroller")

MYGUI_TEXTURE_RE = re.compile(r"(?i)textures[\\\\/]+([a-z0-9_ .-]+?\.(?:dds|tga|bmp))")


class HeaderError(Exception):
    """A header that does not have the shape the container format promises."""


@dataclass
class Asset:
    """One interface file: where it is, how big, what shape its image is."""

    path: str  # as stored, forward slashes, lower case
    archive: str  # "Morrowind.bsa" ... or "loose"
    size: int
    group: str
    format: str = ""
    width: int = 0
    height: int = 0
    fourcc: str = ""
    bits: int = 0
    mips: int = 0
    named_by: str = ""  # "prefix" or "mygui"

    def to_dict(self) -> dict:
        return {"path": self.path, "archive": self.archive, "size": self.size,
                "group": self.group, "format": self.format, "width": self.width,
                "height": self.height, "fourcc": self.fourcc, "bits": self.bits,
                "mips": self.mips, "named_by": self.named_by}


def normalize(path: str) -> str:
    """Archive paths use backslashes; the survey uses forward slashes and lower case."""
    return path.replace("\\", "/").lower()


def base_name(path: str) -> str:
    return normalize(path).rpartition("/")[2].rsplit(".", 1)[0]


def folder_of(path: str) -> str:
    return normalize(path).rpartition("/")[0]


# --- headers -----------------------------------------------------------------------------

def dds_header(data: bytes) -> dict | None:
    """The DDS header: 'DDS ', size 124, then height, width, mips and the fourCC.

    Layout of the 128 byte header (Microsoft DDS spec, the same one OpenMW's myguitexture.cpp
    and the vanilla engine read): 0 'DDS ', 4 header size (124), 8 flags, 12 height, 16 width,
    20 pitch, 24 mipmap count, 76 pixel format size (32), 80 pixel format flags, 84 fourCC,
    88 RGB bit count.
    """
    if len(data) < 128 or data[:4] != b"DDS ":
        return None
    header_size, _flags, height, width, _pitch, mips = struct.unpack_from("<IIIIII", data, 4)
    if header_size != 124 or width <= 0 or height <= 0:
        return None
    pixel_size, pixel_flags = struct.unpack_from("<II", data, 76)
    if pixel_size != 32:
        return None
    fourcc = data[84:88].decode("latin-1")
    if pixel_flags & 0x4:  # DDPF_FOURCC
        fmt, bits = fourcc, 0
    elif pixel_flags & 0x40:  # DDPF_RGB
        fmt, bits = "RGB", struct.unpack_from("<I", data, 88)[0]
    else:
        fmt, bits = "", 0
    return {"format": "DDS", "codec": fmt, "width": width, "height": height,
            "bits": bits, "mips": mips}


def tga_header(data: bytes) -> dict | None:
    """The TGA header: 18 bytes, width and height as uint16 at 12 and 14, depth at 16.

    TGA has no magic, so the header is accepted only when the image type, the sizes and the
    pixel depth are the ones Morrowind's textures use (2 = uncompressed, 10 = RLE).
    """
    if len(data) < 18:
        return None
    id_length, color_map, image_type = struct.unpack_from("<BBB", data, 0)
    if image_type not in (1, 2, 3, 9, 10, 11):
        return None
    width, height, depth = struct.unpack_from("<HHB", data, 12)
    if not (0 < width <= 8192 and 0 < height <= 8192) or depth not in (8, 15, 16, 24, 32):
        return None
    alpha = (data[17] >> 4) & 0x0F
    return {"format": "TGA", "codec": "RLE" if image_type >= 9 else "raw",
            "width": width, "height": height, "bits": depth, "alpha_bits": alpha,
            "mips": 0, "id_length": id_length, "color_map": color_map}


def bmp_header(data: bytes) -> dict | None:
    """The BMP header: 'BM', width and height as int32 at 18 and 22, bpp uint16 at 28."""
    if len(data) < 26 or data[:2] != b"BM":
        return None
    width, height, _planes, depth = struct.unpack_from("<iiHH", data, 18)
    if width == 0 or height == 0 or depth not in (1, 4, 8, 15, 16, 24, 32):
        return None
    return {"format": "BMP", "codec": "raw", "width": abs(width), "height": abs(height),
            "bits": depth, "mips": 0, "top_down": height < 0}


def image_header(data: bytes, name: str = "") -> dict | None:
    """Read the container of one image from its header; pixels are never touched."""
    for reader in (dds_header, tga_header, bmp_header):
        try:
            found = reader(data)
        except (HeaderError, struct.error):
            found = None
        if found is not None:
            return found
    suffix = normalize(name).rsplit(".", 1)
    if len(suffix) == 2 and suffix[1] in ("dds", "tga", "bmp"):
        raise HeaderError(f"{name}: not a readable {suffix[1].upper()} header ({len(data)} bytes)")
    return None


# --- grouping ----------------------------------------------------------------------------

def classify(path: str) -> str:
    """What the interface uses this file for; the first rule that matches wins."""
    folder = folder_of(path)
    stem = base_name(path)
    top = folder.split("/")[0]

    if top == "icons":
        parts = folder.split("/")
        if len(parts) > 1:
            return ICON_FOLDER_GROUPS.get(parts[1], "item icons")
        if stem in ICON_ROOT_GROUPS:
            return ICON_ROOT_GROUPS[stem]
        if stem.startswith(MAP_PREFIXES):
            return "compass and map"
        return "item icons"
    if top == "bookart":
        return "journal and books"
    if top == "splash" or stem.startswith("splash"):
        return "main menu and splash"
    if top == "fonts":
        return "fonts"

    if stem.startswith(FRAME_PREFIXES) or stem in FRAME_NAMES:
        return "window frames and borders"
    if stem.startswith(MAP_PREFIXES):
        return "compass and map"
    if any(stem == name or stem.startswith(name + "_") for name in MAIN_MENU_NAMES):
        return "main menu and splash"
    if stem.startswith("tx_cursor") or stem.startswith("cursor_"):
        return "cursors"
    if BAR_RE.search(stem):
        return "bars"
    if stem.endswith(BUTTON_SUFFIXES) or "_button" in stem or stem in BUTTON_NAMES:
        return "buttons"
    if stem.startswith(JOURNAL_PREFIXES):
        return "journal and books"
    return "other"


def in_scope(path: str) -> bool:
    """Is this file of the interface? (before the mygui cross-check adds a few more)"""
    normalized = normalize(path)
    folder, _, _ = normalized.rpartition("/")
    top = folder.split("/")[0]
    if top in WHOLE_TREE_FOLDERS:
        return True
    if top == "fonts":
        return normalized.endswith((".fnt", ".tex"))
    if top == "textures":
        return base_name(path).startswith(TEXTURE_PREFIXES)
    return False


# --- the mygui reference ------------------------------------------------------------------

def mygui_texture_references(mygui_dir: Path) -> dict[str, list[str]]:
    """texture -> the mygui files that name it (openmw_*.skin.xml, *.layout, openmw_pointer.xml)."""
    out: dict[str, list[str]] = {}
    mygui_dir = Path(mygui_dir)
    if not mygui_dir.is_dir():
        return out
    for path in sorted(mygui_dir.glob("*")):
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for match in MYGUI_TEXTURE_RE.finditer(text):
            out.setdefault("textures/" + match.group(1).lower(), []).append(path.name)
    return out


# --- collection ---------------------------------------------------------------------------

def loose_files(data_dir: Path) -> list[tuple[str, int]]:
    """Interface files that sit loose in Data Files (Fonts/, Splash/, and the loose trees)."""
    out = []
    data_dir = Path(data_dir)
    for folder in LOOSE_FOLDERS:
        root = data_dir / folder
        if not root.is_dir():
            continue
        for path in sorted(root.rglob("*")):
            if path.is_file():
                rel = normalize(str(path.relative_to(data_dir)))
                out.append((rel, path.stat().st_size))
    for folder in WHOLE_TREE_FOLDERS:
        root = data_dir / folder
        if not root.is_dir():
            continue
        for path in sorted(root.rglob("*")):
            if path.is_file() and in_scope(str(path.relative_to(data_dir))):
                out.append((normalize(str(path.relative_to(data_dir))), path.stat().st_size))
    return out


def archive_files(archive) -> list[tuple[str, int]]:
    """Interface files of one BSA: (path, size in the archive)."""
    out = []
    for name in archive.names():
        if in_scope(name):
            entry = archive.entry(name)
            out.append((normalize(name), entry[1]))
    return out


def lookup(data_dir: Path, archives: dict, path: str) -> tuple[bytes, str, int]:
    """(header bytes, where it was found, size in the archive): loose first, then the BSAs."""
    loose = data_dir / path
    if loose.is_file():
        with open(loose, "rb") as f:
            return f.read(HEADER_BYTES), "loose", loose.stat().st_size
    for name, archive in archives.items():
        entry = archive.entry(path)
        if entry is not None:
            data = archive.read_range(path, HEADER_BYTES)
            return data or b"", name, entry[1]
    return b"", "", 0


def survey(data_dir: Path, mygui_dir: Path | None = None) -> dict:
    """Every interface asset of the Data Files, grouped, with the mygui cross-check."""
    data_dir = Path(data_dir)
    archives = {name: BsaArchive(data_dir / name) for name in ARCHIVES
                if (data_dir / name).is_file()}
    references = mygui_texture_references(mygui_dir) if mygui_dir else {}

    found: list[tuple[str, int, str]] = []
    for name, archive in archives.items():
        found += [(path, size, name) for path, size in archive_files(archive)]
    found += [(path, size, "loose") for path, size in loose_files(data_dir)]

    # A texture a mygui file names but no prefix matched still belongs to the survey.
    extra = sorted(set(references) - {path for path, _, _ in found})
    added_by_mygui: list[str] = []
    for path in extra:
        _data, archive, size = lookup(data_dir, archives, path)
        if archive:
            added_by_mygui.append(path)
            found.append((path, size, archive))

    assets: list[Asset] = []
    unreadable: list[dict] = []
    seen: set[tuple[str, str]] = set()
    for path, size, archive in sorted(found, key=lambda item: (item[2], item[0])):
        if (archive, path) in seen:
            continue
        seen.add((archive, path))
        asset = Asset(path=path, archive=archive, size=size, group=classify(path),
                      named_by="prefix+mygui" if (path in references and in_scope(path))
                      else ("mygui" if path in references else "prefix"))
        if path.endswith(IMAGE_SUFFIXES):
            data, _archive, _size = lookup(data_dir, archives, path)
            try:
                header = image_header(data, path)
            except HeaderError as error:
                unreadable.append({"path": path, "archive": archive, "error": str(error)})
                header = None
            if header:
                asset.format = header["format"]
                asset.fourcc = header.get("codec", "")
                asset.width = header["width"]
                asset.height = header["height"]
                asset.bits = header.get("bits", 0)
                asset.mips = header.get("mips", 0)
        else:
            asset.format = path.rsplit(".", 1)[-1].upper() if "." in path else ""
        assets.append(asset)

    result = build_result(data_dir, assets, references, added_by_mygui, unreadable, archives)
    result["fonts"] = fonts_summary(data_dir)
    return result


def build_result(data_dir: Path, assets: list[Asset], references: dict[str, list[str]],
                 missing: list[str], unreadable: list[dict], archives: dict) -> dict:
    """The survey as plain data: totals, one block per group, the mygui cross-check."""
    by_archive: dict[str, dict] = {}
    groups: dict[str, dict] = {name: {"count": 0, "bytes": 0, "by_archive": {}, "formats": {},
                                      "sizes": {}, "names": []} for name in GROUPS}
    groups["fonts"] = {"count": 0, "bytes": 0, "by_archive": {}, "formats": {}, "sizes": {},
                       "names": []}
    for asset in assets:
        block = by_archive.setdefault(asset.archive, {"count": 0, "bytes": 0})
        block["count"] += 1
        block["bytes"] += asset.size
        group = groups.setdefault(asset.group, {"count": 0, "bytes": 0, "by_archive": {},
                                                "formats": {}, "sizes": {}, "names": []})
        group["count"] += 1
        group["bytes"] += asset.size
        group["by_archive"][asset.archive] = group["by_archive"].get(asset.archive, 0) + 1
        key = f"{asset.format} {asset.fourcc}".strip() if asset.format else "unknown"
        group["formats"][key] = group["formats"].get(key, 0) + 1
        if asset.width:
            shape = f"{asset.width}x{asset.height}"
            group["sizes"][shape] = group["sizes"].get(shape, 0) + 1
        group["names"].append(asset.path.rpartition("/")[2])

    duplicates = _archive_duplicates(assets)

    for group in groups.values():
        group["names"] = sorted(set(group["names"]))
        group["sample"] = group["names"][:6]
        group["sizes_top"] = sorted(group["sizes"].items(), key=lambda kv: (-kv[1], kv[0]))[:6]
        del group["sizes"]

    return {
        "data_dir": str(data_dir),
        "archives": sorted(archives),
        "totals": {
            "assets": len(assets),
            "bytes": sum(asset.size for asset in assets),
            "by_archive": by_archive,
            "by_group": {name: groups[name]["count"] for name in sorted(groups)},
            "by_format": _format_counts(assets),
            "named_by_mygui": sum(1 for asset in assets if asset.named_by == "mygui"),
            "with_mipmaps": sum(1 for asset in assets if asset.mips > 0),
            "in_several_archives": len(duplicates),
            "shapes": _shape_counts(assets),
        },
        "groups": groups,
        "in_several_archives": duplicates,
        "mygui": {
            "referenced": {path: files for path, files in sorted(references.items())},
            "referenced_count": len(references),
            "added_by_mygui": sorted(missing),
            "missing_from_data_files": sorted(
                path for path in references
                if not any(asset.path == path for asset in assets)),
        },
        "unreadable_headers": unreadable,
        "assets": [asset.to_dict() for asset in assets],
    }


def _format_counts(assets: list[Asset]) -> dict:
    out: dict[str, int] = {}
    for asset in assets:
        key = f"{asset.format} {asset.fourcc}".strip() if asset.format else "unknown"
        out[key] = out.get(key, 0) + 1
    return dict(sorted(out.items(), key=lambda kv: (-kv[1], kv[0])))


def _archive_duplicates(assets: list[Asset]) -> dict[str, list[str]]:
    """Paths that more than one archive ships: Tribunal.bsa and Bloodmoon.bsa replace some of the
    Morrowind.bsa interface files (the journal buttons), the first archive in load order wins."""
    where: dict[str, list[str]] = {}
    for asset in assets:
        where.setdefault(asset.path, []).append(asset.archive)
    return {path: sorted(places) for path, places in where.items() if len(places) > 1}


def _shape_counts(assets: list[Asset]) -> dict:
    """How many assets of each width x height the interface ships."""
    out: dict[str, int] = {}
    for asset in assets:
        if asset.width:
            key = f"{asset.width}x{asset.height}"
            out[key] = out.get(key, 0) + 1
    return dict(sorted(out.items(), key=lambda kv: (-kv[1], kv[0])))


# --- report -------------------------------------------------------------------------------

def _table(header: list[str], rows: list[list]) -> list[str]:
    widths = [max(len(str(header[i])), *(len(str(row[i])) for row in rows)) if rows
              else len(str(header[i])) for i in range(len(header))]
    lines = [" ".join(f"{str(cell):>{widths[i]}}" for i, cell in enumerate(header))]
    lines.append(" ".join("-" * width for width in widths))
    for row in rows:
        lines.append(" ".join(f"{str(cell):>{widths[i]}}" for i, cell in enumerate(row)))
    return lines


def render_text(result: dict) -> str:
    """The human readable form of the survey: one block per group."""
    lines = [
        "The interface assets of Morrowind",
        f"Data Files: {result['data_dir']}",
        "Archives: " + ", ".join(result["archives"]) + " (+ loose files)",
        "Grouped after the MyGUI skins and layouts of OpenMW 0.48 "
        "(vendor/OpenMW-src/mygui).",
        "",
        f"{result['totals']['assets']} assets, "
        f"{result['totals']['bytes'] / 1e6:.1f} MB in all.",
        "",
        "Per archive:",
    ]
    rows = [[name, block["count"], f"{block['bytes'] / 1e6:.1f} MB"]
            for name, block in sorted(result["totals"]["by_archive"].items())]
    lines += _table(["archive", "assets", "size"], rows)
    lines += ["", "Formats:", ""]
    lines += _table(["format", "count"], [[k, v] for k, v in result["totals"]["by_format"].items()])
    lines += ["", f"Assets with mipmaps in the file: {result['totals']['with_mipmaps']}.",
              "", "Image sizes:", ""]
    lines += _table(["width x height", "count"],
                    [[k, v] for k, v in list(result["totals"]["shapes"].items())[:14]])
    lines += ["", "Groups:", ""]
    lines += _table(["group", "assets", "size"],
                    [[name, result["groups"][name]["count"],
                      f"{result['groups'][name]['bytes'] / 1e6:.2f} MB"]
                     for name in sorted(result["groups"],
                                        key=lambda n: -result["groups"][n]["count"])])
    for name in sorted(result["groups"], key=lambda n: -result["groups"][n]["count"]):
        group = result["groups"][name]
        if not group["count"]:
            continue
        lines += ["", f"## {name}: {group['count']} assets, {group['bytes'] / 1e6:.2f} MB"]
        lines.append("in: " + ", ".join(f"{k} {v}" for k, v in sorted(group["by_archive"].items())))
        lines.append("formats: " + ", ".join(f"{k} {v}" for k, v in group["formats"].items()))
        if group["sizes_top"]:
            lines.append("sizes: " + ", ".join(f"{k} x{v}" for k, v in group["sizes_top"]))
        lines.append("names: " + ", ".join(group["names"][:12])
                     + (" ..." if len(group["names"]) > 12 else ""))
    mygui = result["mygui"]
    reference_files = sorted({name for names in mygui["referenced"].values() for name in names})
    lines += ["", "## The OpenMW mygui reference",
              "files that name a texture: " + ", ".join(reference_files),
              f"{mygui['referenced_count']} textures named by the vendored skin and layout files.",
              "Textures the prefixes missed but a mygui file names: "
              + (", ".join(mygui["added_by_mygui"]) or "none"),
              "Named by mygui but not in these Data Files (OpenMW draws them itself): "
              + (", ".join(mygui["missing_from_data_files"]) or "none")]
    if result["unreadable_headers"]:
        lines += ["", "Headers that did not parse:"]
        lines += [f"  {item['path']} ({item['archive']}): {item['error']}"
                  for item in result["unreadable_headers"]]
    fonts = result.get("fonts", {})
    if fonts:
        lines += ["", "## Fonts (counted here, read by tools/tes3tool/fonts.py)",
                  f"{fonts['fnt']['count']} .fnt ({fonts['fnt']['bytes']} bytes) and "
                  f"{fonts['tex']['count']} .tex ({fonts['tex']['bytes']} bytes) in {fonts['dir']}",
                  "fnt: " + ", ".join(fonts["fnt"]["names"]),
                  "tex: " + ", ".join(fonts["tex"]["names"])]
    shadowed = result.get("in_several_archives", {})
    if shadowed:
        lines += ["", f"## {len(shadowed)} paths ship in more than one archive",
                  "DataFiles::read takes the first archive that has the file, so Morrowind.bsa wins;",
                  "the Tribunal and Bloodmoon copies are the same names with the expansion art."]
        lines += [f"  {path}: {', '.join(places)}" for path, places in sorted(shadowed.items())]
    lines += ["", "## How the groups are decided",
              "A file is in scope when it lives in icons/, bookart/ or Fonts/, when its name under",
              "textures/ starts with one of " + ", ".join(TEXTURE_PREFIXES) + ", or when a vendored",
              "mygui file names it. The group is the first rule that matches:",
              "  cursors: tx_cursor*, cursor_*; compass and map: compass, target, door_icon,",
              "menu_compass*, menu_map_*, map_marker_*; main menu and splash: the eight main menu",
              "buttons with their _over/_pressed variants, plus the loose Splash/ folder;",
              "window frames and borders: menu_thick_border_*, menu_thin_border_*, menu_head_block_*",
              "(HUD_Box), menu_button_frame_* (the button skin), menu_icon_frame_*,",
              "menu_rightbutton{up,down}_* (the inventory slot), tx_border_*, menu_divider and the",
              "tx_menu_4x4white/8x8black/8x8grad fills; bars: anything with a standalone 'bar',",
              "plus the elevators and scrollers; buttons: the _idle/_over/_pressed state triples",
              "and the arrow, number and scroll buttons; journal and books: tx_menubook, tx_book*,",
              "tx_scroll*, tx_parchment*, tx_paper* and the whole bookart/ tree; the icons/ tree is",
              "split by folder: icons/s magic effects, icons/k skills and attributes, every other",
              "letter (a c w m n l) the item icon of a base object; 'other' is the inventory and",
              "magic menu mode icons (menu_icon_equip, menu_icon_magic, ...) and the options radio",
              "dots (menu_on_dot, menu_off_dot), which have no skin of their own.",
              ""]
    return "\n".join(lines) + "\n"


def fonts_summary(data_dir: Path) -> dict:
    """The Fonts folder: counts only, fonts.py reads the records themselves."""
    fonts_dir = Path(data_dir) / "Fonts"
    out = {"dir": str(fonts_dir), "exists": fonts_dir.is_dir()}
    for suffix in (".fnt", ".tex"):
        files = sorted(fonts_dir.glob(f"*{suffix}")) if out["exists"] else []
        out[suffix[1:]] = {"count": len(files), "bytes": sum(f.stat().st_size for f in files),
                           "names": [f.name for f in files]}
    return out


def find_mygui_dir(paths: ProjectPaths) -> Path:
    """The vendored OpenMW mygui folder: next to the repo, or next to the runtime it uses."""
    candidates = [paths.repo / "vendor" / "OpenMW-src" / "mygui",
                  paths.cache_dir.parent.parent / "vendor" / "OpenMW-src" / "mygui",
                  paths.repo.parent / "vendor" / "OpenMW-src" / "mygui"]
    for candidate in candidates:
        if candidate.is_dir():
            return candidate
    return candidates[0]


def write_reports(result: dict, out_dir: Path) -> tuple[Path, Path]:
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    json_path = out_dir / "ui_assets_survey.json"
    txt_path = out_dir / "ui_assets_survey.txt"
    json_path.write_text(json.dumps(result, indent=1, sort_keys=True), encoding="utf-8")
    txt_path.write_text(render_text(result), encoding="utf-8")
    return json_path, txt_path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--data", default="", help="Data Files folder, default from config/paths.json")
    parser.add_argument("--mygui", default="", help="mygui reference folder, "
                        "default <repo>/vendor/OpenMW-src/mygui")
    parser.add_argument("--out", default="", help="report folder, default <cache>/reports")
    args = parser.parse_args()

    paths: ProjectPaths = load_paths()
    data_dir = Path(args.data) if args.data else paths.data_dir
    if not (data_dir / "Morrowind.esm").is_file():
        print(f"ERROR: {data_dir} has no Morrowind.esm: check config/paths.json", file=sys.stderr)
        return 1
    mygui_dir = Path(args.mygui) if args.mygui else find_mygui_dir(paths)
    result = survey(data_dir, mygui_dir)
    out_dir = Path(args.out) if args.out else paths.reports_dir
    json_path, txt_path = write_reports(result, out_dir)

    for name, count in sorted(result["totals"]["by_group"].items(), key=lambda kv: -kv[1]):
        print(f"{name:28} {count}")
    fonts = result["fonts"]
    print(f"{'fonts':28} {fonts['fnt']['count']} .fnt + {fonts['tex']['count']} .tex")
    print(f"total: {result['totals']['assets']} assets, "
          f"{result['totals']['bytes'] / 1e6:.1f} MB, "
          f"{len(result['unreadable_headers'])} unreadable headers")
    print(f"reports: {json_path}")
    print(f"         {txt_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
