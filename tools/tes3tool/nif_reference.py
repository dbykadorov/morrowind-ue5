"""Reference of the NIF reader of runtime step 8: what the es3 library of io_scene_mw reads from each NIF.

Run with Blender's interpreter (it has numpy):
  vendor/blender/3.6/python/bin/python.exe tools/tes3tool/nif_reference.py <nif dir> <out.json>
Per file (path relative to the dir, lower case, '/'): the blocks in file order with the fields mw.verify_nif compares.
"""
import json
import sys
from pathlib import Path

ADDON_LIB = Path(__file__).resolve().parents[2] / "vendor/blender/3.6/scripts/addons/io_scene_mw/lib"
sys.path.insert(0, str(ADDON_LIB))

from es3 import nif  # noqa: E402


def _r(value):
    return round(float(value), 4)


def _sum(array):
    return _r(array.astype("float64").sum()) if array is not None and len(array) else 0.0


def block_record(obj, index_of) -> dict:
    record = {"type": type(obj).__name__}
    if isinstance(obj, nif.NiObjectNET):
        record["name"] = obj.name
    if isinstance(obj, nif.NiAVObject):
        record["flags"] = int(obj.flags)
        record["translation"] = [_r(v) for v in obj.translation]
        record["rotation"] = [_r(v) for v in obj.rotation.ravel()]
        record["scale"] = _r(obj.scale)
        record["properties"] = [index_of(p) for p in obj.properties]
    if isinstance(obj, nif.NiNode):
        record["children"] = [index_of(c) for c in obj.children]
    if isinstance(obj, nif.NiTriShape):
        record["data"] = index_of(obj.data)
        record["skin"] = index_of(obj.skin)
    if type(obj) is nif.NiTriShapeData:
        record["vertices"] = len(obj.vertices)
        record["vertex_sum"] = _sum(obj.vertices)
        record["normal_sum"] = _sum(obj.normals)
        record["color_sum"] = _sum(obj.vertex_colors)
        record["uv_sum"] = _sum(obj.uv_sets[0]) if len(obj.uv_sets) else 0.0
        record["triangles"] = len(obj.triangles)
        record["triangle_sum"] = int(obj.triangles.sum()) if len(obj.triangles) else 0
    if isinstance(obj, nif.NiTexturingProperty):
        base = obj.base_texture
        record["base_texture"] = index_of(base.source) if base is not None else -1
    if isinstance(obj, nif.NiSourceTexture):
        record["filename"] = getattr(obj, "filename", "")
    if isinstance(obj, nif.NiAlphaProperty):
        record["flags"] = int(obj.flags)
        record["test_ref"] = int(obj.test_ref)
    if isinstance(obj, nif.NiSkinInstance):
        record["data"] = index_of(obj.data)
        record["root"] = index_of(obj.root)
        record["bones"] = [index_of(b) for b in obj.bones]
    if isinstance(obj, nif.NiSkinData):
        record["bone_weights"] = [len(b.vertex_weights) for b in obj.bone_data]
        record["weight_sum"] = _r(sum(float(b.vertex_weights["f1"].astype("float64").sum()) for b in obj.bone_data if len(b.vertex_weights)))
    return record


def _load_in_file_order(path: Path):
    """The objects in file order and the roots (es3 itself keeps only a traversal order)."""
    from es3.nif.NiBinaryStream import NiBinaryStream

    order = []
    original = NiBinaryStream.read_objects

    def read_objects(self, object_types):
        num_objects = self.read_uint()
        self.history = {}
        for i in range(num_objects):
            cls = object_types[self.read_str()]
            self.history[i] = self.read_type(cls)
        order.extend(self.history[i] for i in range(num_objects))
        roots = [self.history.get(i) for i in self.read_links()]
        for obj in self.history.values():
            obj._resolve_links(self.history)
            if getattr(obj, "children", None):
                for i, root in enumerate(roots):
                    if root in obj.children:
                        roots[i] = obj
        del self.history
        return roots

    NiBinaryStream.read_objects = read_objects
    try:
        data = nif.NiStream()
        data.load(path)
    finally:
        NiBinaryStream.read_objects = original
    return order, data.roots


def main() -> int:
    root, out = Path(sys.argv[1]), Path(sys.argv[2])
    result = {}
    for path in sorted(root.rglob("*.nif")):
        key = path.relative_to(root).as_posix().lower()
        try:
            objects, roots = _load_in_file_order(path)
            index = {id(o): i for i, o in enumerate(objects)}

            def index_of(obj):
                return index.get(id(obj), -1) if obj is not None else -1

            result[key] = {
                "blocks": [block_record(o, index_of) for o in objects],
                "roots": [index_of(r) for r in roots],
            }
        except Exception as error:  # noqa: BLE001 - any failure of the reference is reported per file
            result[key] = {"error": str(error)}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result), encoding="utf-8")
    print(f"nif_reference files={len(result)} errors={sum(1 for v in result.values() if 'error' in v)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
