"""
Merge rules for load order, spec 3.2.
Files validated in load order with master dependencies; objects/lights merged by id with DELE handling;
LTEX stored per file; LAND by grid; CELL merged by grid/name with header from last file; references parsed
with creating-file key and MVRF moves.
"""
import struct
from pathlib import Path
from esm_reader import read_record
from esm_reader import iter_subrecords
from esm_reader import get_cell_data_subrecord
from esm_reader import get_cell_name
from esm_reader import CELL_FLAG_INTERIOR
from esm_reader import OBJECT_RECORD_TYPES


class ContentError(Exception):
    """Raised for load order validation errors."""
    pass


class MergedCell:
    """Merged CELL with name, header file index, raw header and reference list."""
    __slots__ = ("name", "header_file", "header", "refs")
    def __init__(self, name="", header_file=-1, header=b"", refs=None):
        self.name = name
        self.header_file = header_file
        self.header = header
        self.refs = refs if refs is not None else []


class Content:
    """Container for merged content."""
    def __init__(self):
        self.files = []
        self.objects = {}
        self.lights = {}
        self.lands = {}
        self.exteriors = {}
        self.interiors = {}
        self._land_textures = {}

    def land_texture(self, file_index, intv_index):
        """Return LTEX texture for file and index or None."""
        return self._land_textures.get(file_index, {}).get(intv_index)


def _parse_tes3_masters(data):
    """Extract MAST names from TES3 record."""
    masters = []
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "MAST":
            name = payload.split(b"\x00")[0].decode("latin-1", errors="replace")
            masters.append(name)
    return masters


def _process_object(objects, rec_type, data):
    """Index object record into objects dict."""
    name_id = ""
    modl = ""
    deleted = False
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            name_id = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "MODL":
            modl = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "DELE":
            deleted = True
    if name_id:
        key = name_id.lower()
        if deleted:
            objects.pop(key, None)
        else:
            objects[key] = (rec_type, modl.replace("\\", "/"))


def _process_light(lights, data):
    """Index light record, storing only when LHDT present."""
    name_id = ""
    deleted = False
    has_lhdt = False
    radius = None
    color = None
    flags = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            name_id = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
        elif sub_type == "LHDT" and len(payload) >= 24:
            _, _, _, radius = struct.unpack("<fiii", payload[:16])
            r, g, b, _a = payload[16:20]
            flags = struct.unpack("<i", payload[20:24])[0]
            color = [r, g, b]
            has_lhdt = True
        elif sub_type == "DELE":
            deleted = True
    if name_id:
        key = name_id.lower()
        if deleted:
            lights.pop(key, None)
        else:
            if has_lhdt:
                lights[key] = {"radius": radius, "color": color, "flags": flags}


def _process_ltex(file_land_textures, data):
    """Parse LTEX record into per-file texture map."""
    intv_num = None
    texture = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INTV" and len(payload) >= 4:
            intv_num = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "DATA":
            texture = payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
    if intv_num is not None and texture is not None:
        file_land_textures[intv_num] = texture


def _process_land(lands, data, idx):
    """Store LAND by grid with file index."""
    grid = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INTV" and len(payload) >= 8:
            gx, gy = struct.unpack("<ii", payload[:8])
            grid = (gx, gy)
            break
    if grid:
        lands[grid] = (idx, data)


def _process_cell_refs(cell, subs, file_index, masters, name_to_index, exteriors):
    """Parse FRMR groups and MVRF moves for a cell dict."""
    pending_move = None
    i = 0
    n = len(subs)
    while i < n:
        sub_type, payload = subs[i]
        if sub_type == "FRMR":
            frmr_val = struct.unpack("<I", payload[:4])[0]
            j = i + 1
            deleted_ref = False
            base_id = ""
            pos = {"x": 0.0, "y": 0.0, "z": 0.0}
            rot = {"x": 0.0, "y": 0.0, "z": 0.0}
            scale = 1.0
            door_dest = None
            door_cell = None
            while j < n:
                st, pl = subs[j]
                if st in ("FRMR", "MVRF", "CNDT"):
                    break
                if st == "NAME":
                    base_id = pl.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
                elif st == "DATA" and len(pl) >= 24:
                    x, y, z, rx, ry, rz = struct.unpack("<6f", pl[:24])
                    pos = {"x": float(x), "y": float(y), "z": float(z)}
                    rot = {"x": float(rx), "y": float(ry), "z": float(rz)}
                elif st == "DODT" and len(pl) >= 24:
                    x, y, z, rx, ry, rz = struct.unpack("<6f", pl[:24])
                    door_dest = {"pos": {"x": float(x), "y": float(y), "z": float(z)}, "rot": {"x": float(rx), "y": float(ry), "z": float(rz)}}
                elif st == "DNAM":
                    door_cell = pl.split(b"\x00")[0].decode("latin-1", errors="replace").strip()
                elif st == "XSCL" and len(pl) >= 4:
                    scale = struct.unpack("<f", pl[:4])[0]
                elif st == "DELE":
                    deleted_ref = True
                j += 1
            high = (frmr_val >> 24) & 0xFF
            if high == 0:
                creating_idx = file_index
            else:
                if high - 1 < len(masters):
                    master_name = masters[high - 1]
                    master_idx = name_to_index.get(master_name.lower())
                    creating_idx = master_idx if master_idx is not None else file_index
                else:
                    creating_idx = file_index
            low = frmr_val & 0xFFFFFF
            key_ref = (creating_idx, low)
            ref_dict = {"id": str(frmr_val), "base_id": base_id, "pos": pos, "rot": rot, "scale": scale}
            if door_dest:
                ref_dict["door_dest"] = door_dest
            if door_cell:
                ref_dict["door_cell"] = door_cell
            ref_dict["key"] = key_ref
            if deleted_ref:
                if key_ref in cell["ref_map"]:
                    idx_in_list = cell["ref_map"][key_ref]
                    cell["refs"].pop(idx_in_list)
                    cell["ref_map"] = {ref["key"]: i for i, ref in enumerate(cell["refs"])}
            else:
                if key_ref in cell["ref_map"]:
                    idx_in_list = cell["ref_map"][key_ref]
                    cell["refs"][idx_in_list] = ref_dict
                else:
                    cell["refs"].append(ref_dict)
                    cell["ref_map"][key_ref] = len(cell["refs"]) - 1
            if pending_move and frmr_val == pending_move[0]:
                if key_ref in cell["ref_map"]:
                    idx_in_list = cell["ref_map"][key_ref]
                    ref_to_move = cell["refs"].pop(idx_in_list)
                    cell["ref_map"] = {ref["key"]: i for i, ref in enumerate(cell["refs"])}
                    target_x, target_y = pending_move[1], pending_move[2]
                    target_key = (target_x, target_y)
                    if target_key not in exteriors:
                        exteriors[target_key] = {"name": "", "header_file": -1, "header": b"", "refs": [], "ref_map": {}}
                    target_cell = exteriors[target_key]
                    if key_ref in target_cell["ref_map"]:
                        idx_t = target_cell["ref_map"][key_ref]
                        target_cell["refs"][idx_t] = ref_to_move
                    else:
                        target_cell["refs"].append(ref_to_move)
                        target_cell["ref_map"][key_ref] = len(target_cell["refs"]) - 1
                pending_move = None
            i = j
        elif sub_type == "MVRF":
            if i + 1 < n and subs[i + 1][0] == "CNDT":
                refnum = struct.unpack("<I", payload[:4])[0]
                cndt_payload = subs[i + 1][1]
                x, y = struct.unpack("<ii", cndt_payload[:8])
                pending_move = (refnum, x, y)
                i += 2
                continue
            i += 1
        else:
            i += 1


def load_content(paths):
    """Load and merge content from files in load order."""
    infos = []
    name_to_index = {}
    for i, p in enumerate(paths):
        if not p.exists():
            raise ContentError(f"{p.name} missing")
        with open(p, "rb") as f:
            rec = read_record(f)
            if not rec:
                raise ContentError(f"{p.name} empty")
            rec_type, _, data = rec
            if rec_type != "TES3":
                raise ContentError(f"{p.name} first record not TES3")
            masters = _parse_tes3_masters(data)
            infos.append({"path": p, "name": p.name, "masters": masters})
            name_to_index[p.name.lower()] = i
    for i, info in enumerate(infos):
        for master_name in info["masters"]:
            master_idx = name_to_index.get(master_name.lower())
            if master_idx is None:
                raise ContentError(f"master {master_name} not found")
            if master_idx >= i:
                raise ContentError(f"master {master_name} must be earlier")
    content = Content()
    content.files = [info["name"] for info in infos]

    objects = {}
    lights = {}
    lands = {}
    exteriors = {}
    interiors = {}
    land_textures = {}

    for idx, info in enumerate(infos):
        path = info["path"]
        masters = info["masters"]
        file_land_textures = {}
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, flags, data = rec
                if rec_type == "TES3":
                    continue
                if rec_type in OBJECT_RECORD_TYPES:
                    _process_object(objects, rec_type, data)
                if rec_type == "LIGH":
                    _process_light(lights, data)
                if rec_type == "LTEX":
                    _process_ltex(file_land_textures, data)
                if rec_type == "LAND":
                    _process_land(lands, data, idx)
                if rec_type == "CELL":
                    data_sub = get_cell_data_subrecord(data)
                    if not data_sub:
                        continue
                    flags_cell, gx, gy = data_sub
                    is_interior = bool(flags_cell & CELL_FLAG_INTERIOR)
                    name = get_cell_name(data)
                    if is_interior:
                        key = name.lower()
                        if key not in interiors:
                            interiors[key] = {"name": name, "header_file": idx, "header": data, "refs": [], "ref_map": {}}
                        cell = interiors[key]
                        cell["name"] = name
                        cell["header_file"] = idx
                        cell["header"] = data
                        subs = list(iter_subrecords(data))
                        _process_cell_refs(cell, subs, idx, masters, name_to_index, exteriors)
                    else:
                        key = (gx, gy)
                        if key not in exteriors:
                            exteriors[key] = {"name": name, "header_file": idx, "header": data, "refs": [], "ref_map": {}}
                        cell = exteriors[key]
                        cell["name"] = name
                        cell["header_file"] = idx
                        cell["header"] = data
                        subs = list(iter_subrecords(data))
                        _process_cell_refs(cell, subs, idx, masters, name_to_index, exteriors)
        land_textures[idx] = file_land_textures

    def build_cells(src):
        out = {}
        for k, v in src.items():
            mc = MergedCell(name=v["name"], header_file=v["header_file"], header=v["header"], refs=v["refs"])
            out[k] = mc
        return out

    content.objects = objects
    content.lights = lights
    content.lands = lands
    content.exteriors = build_cells(exteriors)
    content.interiors = build_cells(interiors)
    content._land_textures = land_textures
    return content
