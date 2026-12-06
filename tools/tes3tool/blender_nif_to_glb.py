"""Runs inside Blender: converts Morrowind NIF files to GLB.

  blender --background --factory-startup -P tools/tes3tool/blender_nif_to_glb.py -- <job.json> <result.json>

job.json: [{"key": ..., "nif": ..., "glb": ..., "materials": ...}]; result.json: {key: "ok" | "error: ..."}.
Each GLB holds one joined mesh in the cache GLB convention (see tools/tes3tool/coords.py).
Next to it goes the material description: {"slots": {material name in the GLB: description}}.
"""
import hashlib
import json
import sys
from pathlib import Path

import bpy

ADDON = "io_scene_mw"
SCALE_CORRECTION = 0.01
# NiAVObject flag bit 0: the node and everything under it is not rendered by the game.
HIDDEN_FLAG = 0x1
# Shadow hulls of the original engine; OpenMW does not render them either.
SHADOW_PREFIX = "tri shadow"


def log(message):
    print(f"[nif_to_glb] {message}", flush=True)


def enable_addon():
    bpy.ops.preferences.addon_enable(module=ADDON)
    bpy.context.preferences.addons[ADDON].preferences.scale_correction = SCALE_CORRECTION


def clear_scene():
    """Nothing of the previous model may survive: a leftover material would keep the name
    that the next model needs for the same material, and Blender would add a '.001' suffix."""
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for block in (bpy.data.meshes, bpy.data.materials, bpy.data.armatures, bpy.data.images, bpy.data.actions):
        for item in list(block):
            block.remove(item)


def is_hidden(obj):
    if obj.name.lower().startswith(SHADOW_PREFIX):
        return True
    while obj is not None:
        if obj.mw.object_flags & HIDDEN_FLAG:
            return True
        obj = obj.parent
    return False


def bake_skinning(meshes):
    """Replace skinned meshes with their posed shape while the armature still exists.

    Skinned vertices are stored in bind space; only the armature modifier puts them
    where the game shows them.
    """
    depsgraph = bpy.context.evaluated_depsgraph_get()
    for obj in meshes:
        if any(modifier.type == "ARMATURE" for modifier in obj.modifiers):
            posed = bpy.data.meshes.new_from_object(
                obj.evaluated_get(depsgraph), preserve_all_data_layers=True, depsgraph=depsgraph
            )
            obj.modifiers.clear()
            obj.data = posed


UNTEXTURED = {"texture": "", "alpha": "opaque", "alpha_threshold": None, "vertex_colors": False, "two_sided": False}


def material_record(material):
    """What the scene needs to know about a NIF material."""
    settings = material.mw
    texture = ""
    for slot in settings.texture_slots:
        if slot.name == "Base Texture" and slot.image is not None:
            texture = slot.image.filepath.replace("\\", "/").lower()
    if settings.use_alpha_blend:
        alpha = "blend"
    elif settings.use_alpha_clip:
        alpha = "test"
    else:
        alpha = "opaque"
    return {
        "texture": texture,
        "alpha": alpha,
        "alpha_threshold": round(material.alpha_threshold, 4) if alpha == "test" else None,
        "vertex_colors": bool(settings.use_vertex_colors),
        "two_sided": not material.use_backface_culling,
    }


def slot_name(record):
    digest = hashlib.sha1(json.dumps(record, sort_keys=True).encode("utf-8")).hexdigest()
    return "mw_" + digest[:12]


def canonicalize_materials(meshes):
    """One Blender material per distinct description, named by its hash.

    Returns {slot name: description}. Identical materials collapse into one slot when
    the meshes are joined, and the slot names survive the trip through GLB into Unreal.
    """
    records = {}
    canonical = {}
    untextured = None
    for obj in meshes:
        if not obj.material_slots:
            obj.data.materials.append(None)
        for slot in obj.material_slots:
            if slot.material is None or slot.material is untextured:
                if untextured is None:
                    untextured = bpy.data.materials.new("mw_untextured")
                slot.material = untextured
                record = dict(UNTEXTURED)
            else:
                record = material_record(slot.material)
            name = slot_name(record)
            if name not in canonical:
                slot.material.name = name
                canonical[name] = slot.material
                records[name] = record
            slot.material = canonical[name]
    return records


def convert(nif, glb, materials):
    clear_scene()
    # Collision geometry and animations are not part of the visible static mesh.
    # The root node transform is discarded: the game replaces it with the cell reference transform.
    bpy.ops.import_scene.mw(
        filepath=nif, ignore_collision_nodes=True, ignore_animations=True, discard_root_transforms=True
    )
    meshes = [obj for obj in bpy.data.objects if obj.type == "MESH" and not is_hidden(obj)]
    if not meshes:
        raise RuntimeError("no visible mesh objects after import")
    bake_skinning(meshes)
    records = canonicalize_materials(meshes)
    # Flatten the hierarchy so that removing armatures and empties does not move the meshes.
    for obj in meshes:
        world = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = world
    kept = set(meshes)
    for obj in [obj for obj in bpy.data.objects if obj not in kept]:
        bpy.data.objects.remove(obj, do_unlink=True)
    bpy.ops.object.select_all(action="DESELECT")
    for obj in meshes:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    # Bake the object transform into the vertices: the exported node is then identity.
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    Path(glb).parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=glb,
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_materials="EXPORT",
        export_image_format="NONE",
        export_texcoords=True,
        export_normals=True,
        export_colors=True,
        export_animations=False,
        export_skins=False,
    )
    with open(materials, "w", encoding="utf-8") as f:
        json.dump({"slots": records}, f, indent=1, sort_keys=True)


def write_results(result_file, results):
    with open(result_file, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=1)


def main():
    job_file, result_file = sys.argv[sys.argv.index("--") + 1 :][:2]
    with open(job_file, encoding="utf-8") as f:
        job = json.load(f)
    enable_addon()
    results = {}
    for item in job:
        try:
            convert(item["nif"], item["glb"], item["materials"])
            results[item["key"]] = "ok"
            log(f"OK {item['key']}")
        except Exception as error:  # noqa: BLE001 - one bad NIF must not stop the batch
            results[item["key"]] = f"error: {error}"
            log(f"FAIL {item['key']}: {error}")
        # Written after every model: if Blender dies, finished models keep their result
        # and the first model without one is the culprit.
        write_results(result_file, results)


main()
