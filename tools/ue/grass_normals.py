"""Runtime step 38 G2e: the normals of the tufts of Remiros' Groundcover.

Reads the NIFs of the groundcover mod (no Blender, no engine) and prints, for every mesh, the Z range of the
vertex normals, the bounding box and the vertex colours when the mesh has them. The meshes are NIF 4.0.0.2 with
NiTriShapeData blocks, the same layout World/MwNifMesh.cpp reads.

  venv/Scripts/python.exe tools/ue/grass_normals.py [folder]
"""
import json
import os
import struct
import sys

GRASS_DIR = "runtime/mods/RemirosGroundcover/00 Core OpenMW/meshes/grass"


def shape_data(raw):
    """The NiTriShapeData blocks of a NIF: vertices, normals, colours."""
    out = []
    pos = 0
    while True:
        pos = raw.find(b"NiTriShapeData", pos)
        if pos < 0:
            return out
        i = pos + len(b"NiTriShapeData")
        num_vertices = struct.unpack_from("<H", raw, i)[0]
        i += 2
        has_vertices = raw[i] != 0
        i += 4
        vertices = []
        if has_vertices:
            vertices = [struct.unpack_from("<3f", raw, i + 12 * k) for k in range(num_vertices)]
            i += 12 * num_vertices
        has_normals = raw[i] != 0
        i += 4
        normals = []
        if has_normals:
            normals = [struct.unpack_from("<3f", raw, i + 12 * k) for k in range(num_vertices)]
            i += 12 * num_vertices
        i += 16  # centre and radius
        has_colors = raw[i] != 0
        i += 4
        colors = []
        if has_colors:
            colors = [struct.unpack_from("<4f", raw, i + 16 * k) for k in range(num_vertices)]
            i += 16 * num_vertices
        out.append((num_vertices, vertices, normals, colors, has_normals, has_colors))
        pos = i


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else GRASS_DIR
    report = []
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".nif"):
            continue
        raw = open(f"{folder}/{name}", "rb").read()
        for num_vertices, vertices, normals, colors, has_normals, has_colors in shape_data(raw):
            if not vertices:
                continue
            zs = [n[2] for n in normals]
            down = sum(1 for z in zs if z < 0.0)
            xs = [v[0] for v in vertices]
            ys = [v[1] for v in vertices]
            vz = [v[2] for v in vertices]
            entry = {
                "mesh": name,
                "vertices": num_vertices,
                "has_normals": has_normals,
                "has_colors": has_colors,
                "normal_z_min": round(min(zs), 3) if zs else None,
                "normal_z_max": round(max(zs), 3) if zs else None,
                "normals_pointing_down": down,
                "height_cm": round(max(vz) - min(vz), 1),
                "width_cm": round(max(xs) - min(xs), 1),
            }
            if colors:
                entry["color_min"] = round(min(min(c) for c in colors), 3)
                entry["color_max"] = round(max(max(c) for c in colors), 3)
            report.append(entry)
    print(json.dumps(report, indent=1))
    total = len(report)
    dark = sum(1 for e in report if e["normal_z_max"] is not None and e["normal_z_max"] <= 0.0)
    print(f"{total} shapes, {dark} of them have every vertex normal pointing down or sideways")


main()
