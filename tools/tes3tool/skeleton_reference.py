"""Reference of runtime step 13: the node tree and the skin of NIF files as the es3 library of io_scene_mw reads them.

Run with Blender's interpreter (it has numpy):
  vendor/blender/3.6/python/bin/python.exe tools/tes3tool/skeleton_reference.py <data dir> <out.json> <model>...
A model is a path under the data dir ("meshes/r/CaveMudcrab.NIF"), read from a loose file or the archives. Per
model: the nodes in file order (name, parent, transform: rotation rows, translation, scale - a point v goes to
R v * s + T, as tools/tes3tool/skinning.py applies it) and the shapes (node, vertices, skin: the skin root and
bone nodes, the transform of the skin data and per bone the transform and the vertex weights). mw.verify_skeletons
compares the game's reading with this file.
"""
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from nif_reference import _load_in_file_order, nif  # noqa: E402
from datafiles import DataFiles  # noqa: E402
import skinning  # noqa: E402


def _transform(rotation, translation, scale) -> dict:
    return {"rotation": [float(v) for v in rotation.ravel()], "translation": [float(v) for v in translation],
            "scale": float(scale)}


def model_record(objects, roots) -> dict:
    index = {id(o): i for i, o in enumerate(objects)}

    def index_of(obj):
        return index.get(id(obj), -1) if obj is not None else -1

    parents = {}
    for i, obj in enumerate(objects):
        for child in getattr(obj, "children", None) or []:
            if child is not None:
                parents[index_of(child)] = i
    nodes, shapes = [], []
    for i, obj in enumerate(objects):
        if not isinstance(obj, nif.NiAVObject):
            continue
        nodes.append({"index": i, "name": obj.name, "type": type(obj).__name__, "parent": parents.get(i, -1),
                      "transform": _transform(obj.rotation, obj.translation, obj.scale)})
        if isinstance(obj, nif.NiTriShape) and obj.data is not None:
            shape = {"node": i, "name": obj.name, "vertices": [[float(c) for c in v] for v in obj.data.vertices],
                     "skin": None}
            skin = obj.skin
            if skin is not None and skin.data is not None:
                data = skin.data
                shape["skin"] = {
                    "root": index_of(skin.root),
                    "bones": [index_of(b) for b in skin.bones],
                    "transform": _transform(data.rotation, data.translation, data.scale),
                    "bone_data": [{"transform": _transform(b.rotation, b.translation, b.scale),
                                   "weights": [[int(w[0]), float(w[1])] for w in b.vertex_weights]}
                                  for b in data.bone_data],
                }
            shapes.append(shape)
    _place(nodes, shapes)
    return {"nodes": nodes, "shapes": shapes, "roots": [index_of(r) for r in roots]}


def _place(nodes: list, shapes: list) -> None:
    """Every shape's "points" by OpenMW's rule (skinning.py): a skinned shape by its bones in the file's node pose,
    a shape without a skin by its own transform under its parent node (the root's own transform kept)."""
    by_index = {n["index"]: n for n in nodes}

    def world(index):
        chain = []
        while index != -1:
            chain.append(by_index[index])
            index = by_index[index]["parent"]
        result = skinning.IDENTITY
        for node in reversed(chain):
            result = skinning.compose(result, node["transform"])
        return result

    for shape in shapes:
        points = [tuple(v) for v in shape["vertices"]]
        skin = shape["skin"]
        if skin is not None and len(skin["bones"]) == len(skin["bone_data"]) and all(b in by_index for b in skin["bones"]):
            bones = [{"world": world(b), "inv_bind": d["transform"], "weights": d["weights"]}
                     for b, d in zip(skin["bones"], skin["bone_data"])]
            placed = skinning.skin_points(points, bones)
        else:
            placed = [skinning.apply(world(shape["node"]), p) for p in points]
        shape["points"] = [list(p) for p in placed]


def main() -> int:
    data_dir, out, models = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3:]
    files = DataFiles(data_dir)
    result = {}
    with tempfile.TemporaryDirectory() as tmp:
        for model in models:
            key = model.replace("\\", "/").lower()
            data = files.read(model.replace("/", "\\")) or files.read(model)
            if data is None:
                result[key] = {"error": "not found"}
                continue
            path = Path(tmp) / "model.nif"
            path.write_bytes(data)
            try:
                objects, roots = _load_in_file_order(path)
                result[key] = model_record(objects, roots)
            except Exception as error:  # noqa: BLE001 - any failure of the reference is reported per model
                result[key] = {"error": str(error)}
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result), encoding="utf-8")
    print(f"skeleton_reference models={len(result)} errors={sum(1 for v in result.values() if 'error' in v)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
