"""
Minimal ESM reader for Morrowind. No external deps.
Records: type (4) + data_size (4) + header1 (4) + flags (4) + data.  (16-byte header)
Subrecords: type (4) + size (4) + payload.
"""
from dataclasses import dataclass, field
from pathlib import Path
import struct
from typing import BinaryIO, Callable, Optional


def read_zstring(f: BinaryIO) -> str:
    buf = []
    while True:
        b = f.read(1)
        if not b or b == b"\x00":
            break
        buf.append(b[0])
    return bytes(buf).decode("latin-1", errors="replace")


def read_record(f: BinaryIO) -> Optional[tuple[str, int, bytes]]:
    """Returns (record_type, flags, data) or None at EOF. TES3 header is 16 bytes."""
    header = f.read(4)
    if len(header) < 4:
        return None
    rec_type = header.decode("ascii", errors="replace")
    data_size_b = f.read(4)
    if len(data_size_b) < 4:
        return None
    data_size = struct.unpack("<I", data_size_b)[0]
    header1 = f.read(4)  # unknown, usually 0 (TES3 16-byte record header)
    if len(header1) < 4:
        return None
    flags_b = f.read(4)
    if len(flags_b) < 4:
        return None
    flags = struct.unpack("<I", flags_b)[0]
    data = f.read(data_size) if data_size else b""
    if len(data) < data_size:
        return None
    return (rec_type, flags, data)


def iter_subrecords(data: bytes) -> list[tuple[str, bytes]]:
    """Yield (subrecord_type, payload) from record data."""
    out = []
    off = 0
    while off + 8 <= len(data):
        sub_type = data[off : off + 4].decode("ascii", errors="replace")
        sub_size = struct.unpack("<I", data[off + 4 : off + 8])[0]
        off += 8
        payload = data[off : off + sub_size]
        off += sub_size
        out.append((sub_type, payload))
    return out


def parse_cell_refs(cell_data: bytes) -> list[dict]:
    """Parse form references from CELL record data. Returns list of ref dicts with id, base_id, pos, rot, scale."""
    refs = []
    subs = iter_subrecords(cell_data)
    i = 0
    while i < len(subs):
        sub_type, payload = subs[i]
        if sub_type == "FRMR":
            ref_id = struct.unpack("<I", payload[:4])[0] if len(payload) >= 4 else 0
            ref = {"id": str(ref_id), "base_id": "", "pos": {"x": 0, "y": 0, "z": 0}, "rot": {"x": 0, "y": 0, "z": 0}, "scale": 1.0}
            i += 1
            while i < len(subs):
                st, pl = subs[i]
                if st == "FRMR":
                    break
                if st == "NAME":
                    ref["base_id"] = pl.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
                elif st == "DATA" and len(pl) >= 24:
                    x, y, z, rx, ry, rz = struct.unpack("<6f", pl[:24])
                    ref["pos"] = {"x": x, "y": y, "z": z}
                    ref["rot"] = {"x": rx, "y": ry, "z": rz}
                elif st == "DODT" and len(pl) >= 24:
                    x, y, z, rx, ry, rz = struct.unpack("<6f", pl[:24])
                    ref["door_dest"] = {"pos": {"x": x, "y": y, "z": z}, "rot": {"x": rx, "y": ry, "z": rz}}
                elif st == "DNAM":
                    ref["door_cell"] = pl.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
                elif st == "XSCL" and len(pl) >= 4:
                    ref["scale"] = struct.unpack("<f", pl[:4])[0]
                elif st == "DELE":
                    ref["deleted"] = True
                i += 1
            refs.append(ref)
            continue
        i += 1
    return [r for r in refs if not r.pop("deleted", False)]


def get_cell_data_subrecord(cell_data: bytes) -> Optional[tuple[int, int, int]]:
    """Get CELL DATA subrecord: (flags, grid_x, grid_y). For exterior cells, grid is set."""
    for sub_type, payload in iter_subrecords(cell_data):
        if sub_type == "DATA" and len(payload) >= 12:
            flags = struct.unpack("<I", payload[0:4])[0]
            grid_x = struct.unpack("<i", payload[4:8])[0]
            grid_y = struct.unpack("<i", payload[8:12])[0]
            return (flags, grid_x, grid_y)
    return None


def get_cell_name(cell_data: bytes) -> str:
    """Return cell name from first NAME subrecord, or "" if none."""
    for sub_type, payload in iter_subrecords(cell_data):
        if sub_type == "NAME":
            return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
    return ""


def get_cell_name_and_refs(cell_data: bytes) -> tuple[str, list[dict]]:
    """Get cell name (from first NAME subrecord) and refs from CELL data."""
    name = get_cell_name(cell_data)
    refs = parse_cell_refs(cell_data)
    return name, refs


# Record types that a cell reference can point to.
OBJECT_RECORD_TYPES = (
    "STAT", "DOOR", "LIGH", "CONT", "CREA", "ACTI", "MISC", "WEAP", "ARMO", "CLOT",
    "BOOK", "ALCH", "INGR", "APPA", "LOCK", "PROB", "REPA", "NPC_", "LEVC", "LEVI", "BODY",
)


def _index_object(index: dict[str, tuple[str, str]], rec_type: str, data: bytes) -> None:
    name_id = ""
    modl = ""
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not name_id:
            name_id = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "MODL" and not modl:
            modl = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
    if name_id:
        index[name_id.lower()] = (rec_type, modl.replace("\\", "/"))


def _load_order(esm_paths) -> list[Path]:
    """One path, or the list of paths of a load order, as a list of Paths."""
    if isinstance(esm_paths, (str, Path)):
        return [Path(esm_paths)]
    return [Path(p) for p in esm_paths]


def build_object_index(esm_paths) -> dict[str, tuple[str, str]]:
    """Lower-case object id -> (record type, model path with forward slashes or "").

    Only object records are indexed: dialogue topics reuse the same ids as NPCs and creatures.
    `esm_paths` is one file or the files of a load order: as in `ESMStore::load`, a record of a later
    file replaces the record of the same id (case-insensitive) and a deleted record drops it.
    """
    index: dict[str, tuple[str, str]] = {}
    for esm_path in _load_order(esm_paths):
        with open(esm_path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, flags, data = rec
                if rec_type in OBJECT_RECORD_TYPES:
                    if flags & 0x800:
                        key = _record_id(data)
                        if key:
                            index.pop(key, None)
                    else:
                        _index_object(index, rec_type, data)
    return index


def _record_id(data: bytes) -> str:
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip().lower()
    return ""


# LIGH LHDT flags
LIGHT_FLAGS = {"negative": 0x04, "flicker": 0x08, "off_by_default": 0x20, "flicker_slow": 0x40,
               "pulse": 0x80, "pulse_slow": 0x100}


def _index_light(index: dict, data: bytes) -> None:
    """LHDT: weight f, value i, time i, radius i, colour 4B (RGBA), flags i."""
    name_id = ""
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not name_id:
            name_id = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "LHDT" and len(payload) >= 24 and name_id:
            _, _, _, radius = struct.unpack("<fiii", payload[:16])
            r, g, b, _a = payload[16:20]
            flags = struct.unpack("<i", payload[20:24])[0]
            index[name_id.lower()] = {"radius": radius, "color": [r, g, b], "flags": flags}


def build_light_index(esm_path: Path) -> dict[str, dict]:
    """Lower-case light id -> {"radius", "color" (0-255 RGB), "flags"} from LIGH/LHDT."""
    index: dict[str, dict] = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type == "LIGH":
                _index_light(index, data)
    return index


# Interior cell flag (CELL DATA flags)
CELL_FLAG_INTERIOR = 0x01
CELL_FLAG_HAS_WATER = 0x02


def parse_interior_environment(cell_data: bytes) -> dict:
    """AMBI (ambient, sunlight, fog colour as RGBA bytes, fog density float) and the water level.

    Only the cell header (before the first FRMR) is read: a reference's INTV is not a water level.
    """
    env = {"ambient": [0.0, 0.0, 0.0], "sunlight": [0.0, 0.0, 0.0], "fog_color": [0.0, 0.0, 0.0],
           "fog_density": 0.0, "water_height": None}
    flags = (get_cell_data_subrecord(cell_data) or (0, 0, 0))[0]
    water = None
    for sub_type, payload in iter_subrecords(cell_data):
        if sub_type == "FRMR":
            break
        if sub_type == "AMBI" and len(payload) >= 16:
            for i, key in enumerate(("ambient", "sunlight", "fog_color")):
                env[key] = [b / 255.0 for b in payload[i * 4 : i * 4 + 3]]
            env["fog_density"] = struct.unpack("<f", payload[12:16])[0]
        elif sub_type == "WHGT" and len(payload) >= 4:
            water = struct.unpack("<f", payload[:4])[0]
        elif sub_type == "INTV" and len(payload) >= 4 and water is None:
            water = float(struct.unpack("<i", payload[:4])[0])
    if flags & CELL_FLAG_HAS_WATER:
        env["water_height"] = water if water is not None else 0.0
    return env

# LAND DATA flags: 0x01 = VNML+VHGT+WNAM, 0x02 = VCLR, 0x04 = VTEX
LAND_HAS_HEIGHT = 0x01
LAND_HAS_VCLR = 0x02

# VHGT: 4 (float offset) + 65*65 (int8 deltas) + 3 junk = 4232
VHGT_OFFSET_SIZE = 4
VHGT_GRID_SIZE = 65
VHGT_DELTAS_SIZE = VHGT_GRID_SIZE * VHGT_GRID_SIZE
VHGT_TOTAL_SIZE = VHGT_OFFSET_SIZE + VHGT_DELTAS_SIZE + 3

# VCLR: 65*65*3 = 12675 (RGB, no alpha)
VCLR_SIZE = VHGT_GRID_SIZE * VHGT_GRID_SIZE * 3

# VNML: 65*65 normals, three signed bytes each
VNML_SIZE = VHGT_GRID_SIZE * VHGT_GRID_SIZE * 3
# VTEX: 16*16 land texture indices (uint16); one texture cell covers 4x4 land quads
LAND_TEXTURE_GRID = 16
VTEX_SIZE = LAND_TEXTURE_GRID * LAND_TEXTURE_GRID * 2
DEFAULT_LAND_TEXTURE = "_land_default.tga"


def decode_vtex(payload: bytes) -> list[list[int]]:
    """16x16 land texture indices, grid[y][x]; 0 is the default texture, n is LTEX index n - 1.

    The file stores the grid as 4x4 blocks of 4x4 values (OpenMW ESM::Land, transposeTextureData).
    """
    raw = struct.unpack(f"<{LAND_TEXTURE_GRID * LAND_TEXTURE_GRID}H", payload[:VTEX_SIZE])
    grid = [[0] * LAND_TEXTURE_GRID for _ in range(LAND_TEXTURE_GRID)]
    read = 0
    for y1 in range(4):
        for x1 in range(4):
            for y2 in range(4):
                for x2 in range(4):
                    grid[y1 * 4 + y2][x1 * 4 + x2] = raw[read]
                    read += 1
    return grid


def decode_vnml(payload: bytes) -> list[list[list[int]]]:
    """65x65 vertex normals as signed byte triples, normals[y][x] = [nx, ny, nz]."""
    raw = struct.unpack(f"<{VNML_SIZE}b", payload[:VNML_SIZE])
    return [
        [list(raw[(y * VHGT_GRID_SIZE + x) * 3 : (y * VHGT_GRID_SIZE + x) * 3 + 3]) for x in range(VHGT_GRID_SIZE)]
        for y in range(VHGT_GRID_SIZE)
    ]


def _index_land_texture(index: dict[int, str], data: bytes) -> None:
    number = None
    texture = ""
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INTV" and len(payload) >= 4:
            number = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "DATA":
            texture = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
    if number is not None and texture:
        index[number] = texture


def build_land_texture_index(esm_path: Path) -> dict[int, str]:
    """LTEX index -> texture file name."""
    index: dict[int, str] = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type == "LTEX":
                _index_land_texture(index, data)
    return index


# VHGT stores (offset + running sum of signed deltas) * 8
VHGT_HEIGHT_SCALE = 8.0


def decode_vhgt(payload: bytes) -> list[list[float]]:
    """65x65 heights in Morrowind units, heights[y][x].

    The first delta of a row continues from the first value of the previous row;
    the rest of the row accumulates from that value (same as OpenMW ESM::Land).
    """
    offset = struct.unpack("<f", payload[:VHGT_OFFSET_SIZE])[0]
    deltas = struct.unpack(
        f"<{VHGT_DELTAS_SIZE}b", payload[VHGT_OFFSET_SIZE : VHGT_OFFSET_SIZE + VHGT_DELTAS_SIZE]
    )
    heights = [[0.0] * VHGT_GRID_SIZE for _ in range(VHGT_GRID_SIZE)]
    row_value = offset
    for y in range(VHGT_GRID_SIZE):
        row_value += deltas[y * VHGT_GRID_SIZE]
        heights[y][0] = row_value * VHGT_HEIGHT_SCALE
        value = row_value
        for x in range(1, VHGT_GRID_SIZE):
            value += deltas[y * VHGT_GRID_SIZE + x]
            heights[y][x] = value * VHGT_HEIGHT_SCALE
    return heights


def parse_land_record(data: bytes) -> Optional[dict]:
    """
    Parse LAND record data. Returns dict with grid_x, grid_y, heights (65x65), colors (65x65 RGB),
    normals (65x65 signed byte triples) and texture_indices (16x16, see decode_vtex),
    or None if incomplete. Heights are in Morrowind units (delta-sum * 8 + offset).
    """
    subs = list(iter_subrecords(data))
    intv = data_flags = None
    vhgt_payload = vclr_payload = vnml_payload = vtex_payload = None
    for sub_type, payload in subs:
        if sub_type == "INTV" and len(payload) >= 8:
            intv = struct.unpack("<ii", payload[:8])
        elif sub_type == "DATA" and len(payload) >= 4:
            data_flags = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "VHGT" and len(payload) >= VHGT_TOTAL_SIZE:
            vhgt_payload = payload
        elif sub_type == "VCLR" and len(payload) >= VCLR_SIZE:
            vclr_payload = payload
        elif sub_type == "VNML" and len(payload) >= VNML_SIZE:
            vnml_payload = payload
        elif sub_type == "VTEX" and len(payload) >= VTEX_SIZE:
            vtex_payload = payload
    if intv is None or vhgt_payload is None:
        return None
    grid_x, grid_y = intv

    heights = decode_vhgt(vhgt_payload)

    # Vertex colors: 65*65 RGB (no alpha)
    colors = []
    if vclr_payload and data_flags and (data_flags & LAND_HAS_VCLR):
        for i in range(VHGT_GRID_SIZE * VHGT_GRID_SIZE):
            off = i * 3
            r, g, b = vclr_payload[off], vclr_payload[off + 1], vclr_payload[off + 2]
            colors.append((r / 255.0, g / 255.0, b / 255.0))
    else:
        colors = [(0.5, 0.5, 0.5)] * (VHGT_GRID_SIZE * VHGT_GRID_SIZE)

    return {
        "grid_x": grid_x,
        "grid_y": grid_y,
        "heights": heights,
        "colors": colors,
        # a cell without VNML or VTEX gets flat normals and the default texture
        "normals": decode_vnml(vnml_payload)
        if vnml_payload
        else [[[0, 0, 127] for _ in range(VHGT_GRID_SIZE)] for _ in range(VHGT_GRID_SIZE)],
        "texture_indices": decode_vtex(vtex_payload)
        if vtex_payload
        else [[0] * LAND_TEXTURE_GRID for _ in range(LAND_TEXTURE_GRID)],
    }


def find_land_for_grid(esm_path: Path, grid_x: int, grid_y: int) -> Optional[dict]:
    """Find LAND record with matching INTV (grid_x, grid_y) and return parsed land data."""
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "LAND":
                continue
            land = parse_land_record(data)
            if land and land["grid_x"] == grid_x and land["grid_y"] == grid_y:
                return land
    return None


def find_exterior_cell(esm_path: Path, grid_x: int, grid_y: int) -> Optional[tuple[str, list[dict]]]:
    """Exterior CELL at the given grid: (cell name, refs with rotation in radians)."""
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "CELL":
                continue
            data_sub = get_cell_data_subrecord(data)
            if not data_sub:
                continue
            flags, gx, gy = data_sub
            if flags & CELL_FLAG_INTERIOR or (gx, gy) != (grid_x, grid_y):
                continue
            return get_cell_name_and_refs(data)
    return None


@dataclass
class ExteriorScan:
    index: dict
    land_textures: dict
    cells: dict
    lands: dict  # grid -> raw LAND record data
    lights: dict = field(default_factory=dict)  # lower-case light id -> radius, colour, flags


def _land_grid(data: bytes) -> Optional[tuple[int, int]]:
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INTV" and len(payload) >= 8:
            return struct.unpack("<ii", payload[:8])
    return None


def exterior_grids(esm_path: Path) -> set[tuple[int, int]]:
    """The exterior grids this file defines: every CELL record of it that is not flagged interior.

    Only the CELL headers are read (the grid and the interior flag), not the references, so this is a cheap
    pass over one file. A grid a later file only edits is still here if this file defined it; a grid only a
    later file defines is not. Used by the scene filter of runtime step 29 (config/scenes/vvardenfell.json,
    key `exterior_files`).
    """
    grids: set[tuple[int, int]] = set()
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "CELL":
                continue
            data_sub = get_cell_data_subrecord(data)
            if not data_sub or data_sub[0] & CELL_FLAG_INTERIOR:
                continue
            grids.add((data_sub[1], data_sub[2]))
    return grids


def scan_exterior(esm_path: Path, grids: Optional[set] = None) -> ExteriorScan:
    """Object index, land textures, exterior cells and their land in one pass over the file.

    grids: the cells to keep, or None for every exterior cell. LAND records are kept raw (bytes);
    decode them one at a time with parse_land_record.
    """
    index: dict[str, tuple[str, str]] = {}
    land_textures: dict[int, str] = {}
    cells: dict[tuple[int, int], tuple[str, list[dict]]] = {}
    lands: dict[tuple[int, int], dict] = {}
    lights: dict[str, dict] = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type in OBJECT_RECORD_TYPES:
                _index_object(index, rec_type, data)
                if rec_type == "LIGH":
                    _index_light(lights, data)
            elif rec_type == "LTEX":
                _index_land_texture(land_textures, data)
            elif rec_type == "CELL":
                data_sub = get_cell_data_subrecord(data)
                if not data_sub or data_sub[0] & CELL_FLAG_INTERIOR:
                    continue
                grid = (data_sub[1], data_sub[2])
                if grids is None or grid in grids:
                    cells[grid] = get_cell_name_and_refs(data)
            elif rec_type == "LAND":
                grid = _land_grid(data)
                if grid is not None and (grids is None or grid in grids):
                    lands[grid] = data
    return ExteriorScan(index, land_textures, cells, lands, lights)


@dataclass
class InteriorScan:
    index: dict
    lights: dict
    cells: dict  # cell name -> raw CELL record data


def scan_interiors(esm_path: Path, names: Optional[set] = None) -> InteriorScan:
    """Object index, light index and interior cells in one pass over the file.

    names: the interior cell names to keep, or None for every interior. CELL records are kept raw
    (bytes); read them with get_cell_name_and_refs and parse_interior_environment.
    """
    index: dict[str, tuple[str, str]] = {}
    lights: dict[str, dict] = {}
    cells: dict[str, bytes] = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type in OBJECT_RECORD_TYPES:
                _index_object(index, rec_type, data)
                if rec_type == "LIGH":
                    _index_light(lights, data)
            elif rec_type == "CELL":
                data_sub = get_cell_data_subrecord(data)
                if not data_sub or not data_sub[0] & CELL_FLAG_INTERIOR:
                    continue
                name = get_cell_name(data)
                if names is None or name in names:
                    cells[name] = data
    return InteriorScan(index, lights, cells)


def read_gmsts(esm_path: Path) -> dict:
    """Read GMST records from ESM: NAME -> value (FLTV/INTV/STRV)."""
    gmsts = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "GMST":
                continue
            name = None
            value = None
            for sub_type, payload in iter_subrecords(data):
                if sub_type == "NAME":
                    name = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
                elif sub_type == "FLTV" and len(payload) >= 4:
                    value = struct.unpack("<f", payload[:4])[0]
                elif sub_type == "INTV" and len(payload) >= 4:
                    value = struct.unpack("<i", payload[:4])[0]
                elif sub_type == "STRV":
                    value = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
            if name is not None and value is not None:
                gmsts[name] = value
    return gmsts


def parse_glob(data: bytes) -> dict:
    """Parse a GLOB record: id (NAME), type (FNAM first character: s short, l long, f float), value (FLTV)."""
    glob = {"id": "", "type": "f", "value": 0.0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            glob["id"] = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "FNAM" and payload:
            glob["type"] = payload[:1].decode("latin-1", errors="replace")
        elif sub_type == "FLTV" and len(payload) >= 4:
            glob["value"] = struct.unpack("<f", payload[:4])[0]
    return glob


def read_globals(esm_paths) -> dict:
    """Read GLOB records in load order; a later file replaces a record with the same lower-cased id."""
    globals_by_id = {}
    for path in esm_paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type != "GLOB":
                    continue
                parsed = parse_glob(data)
                if parsed["id"]:
                    globals_by_id[parsed["id"].lower()] = parsed
    return globals_by_id


def get_cell_region(cell_data: bytes) -> str:
    """Return the region id of a CELL record: first RGNN before the first FRMR, or "" if none.

    References start at the first FRMR, so an RGNN after it belongs to a reference and is ignored.
    """
    for sub_type, payload in iter_subrecords(cell_data):
        if sub_type == "FRMR":
            break
        if sub_type == "RGNN":
            return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
    return ""
