"""Creates /Game/World/Materials/M_MW_DistantStatic: the material of the distant statics of runtime step 35 P3c.

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/distant_static_material.py

The silhouettes of the big models beyond the ring of loaded cells (Data/MwDistantStatics.cpp collects the refs, the
next portion draws them as instanced static meshes, one mesh per model, flat colour, no textures, no collision, no
shadows). The material is the distant land material of tools/ue/distant_land_material.py with two changes:

  BaseColor Tint.rgb * (1 - f): the models have no vertex colour and no texture, so one flat tint stands for all of
            them, and it fades out as the haze grows.
  Emissive  HazeColor.rgb * f: the same haze as the distant land, so the silhouettes sit in the same fog.
  Opacity   the ring mask of P3a, but read from the CELL OF THE INSTANCE instead of of the pixel: the instance
            carries its cell in per instance custom data 0 (cell x) and 1 (cell y), and the mask is 1 when
            max(|cx - CenterCell.x|, |cy - CenterCell.y|) > RingRadius, 0 otherwise. A building whose ref stands in
            a loaded cell is therefore never drawn as a silhouette, even where it reaches beyond the ring.

Everything else is as it is on M_MW_DistantLand: Blend Mode Translucent, translucency lit per pixel on the surface
(Surface ForwardShading), "Apply Fogging" off (and the two fog helpers with it), two sided off, roughness 1,
specular 0, no write of depth. "Used with Instanced Static Meshes" is on, because the mask reads the per instance
custom data.

Parameters (the same names and the same defaults as the land material, plus Tint):
  CenterCell    vector, the cell the player is in, in cells (x, y as the LAND grid names them)
  RingRadius    scalar, the radius of the ring of loaded cells in cells
  CellCm        scalar, one cell in cm: 8192 * 1.42875 = 11704.32 (Data/MwCoords.h: UnitsToCm, CellSize)
  Tint          vector, the flat colour of the silhouettes, default (0.35, 0.33, 0.3)
  HazeColor     vector, the colour the silhouettes haze to (the inscattering colour of the height fog)
  HazeStartCm   scalar, the distance where the haze ramp starts: the edge of the ring, MwRing::Radius() * CellCm
  HazeEndCm     scalar, the distance where it reaches HazeMax
  HazeMin       scalar, the haze at the start of the ramp (runtime step 35 P3b3)
  HazeMax       scalar, the highest opacity of the haze

The helpers of tools/ue/distant_land_material.py are copied, not imported: that script runs main() when it is
imported, so importing it would rebuild the land material.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_DistantStatic"
# Data/MwCoords.h: UnitsToCm = 1.42875, CellSize = 8192.
UNITS_TO_CM = 1.42875
CELL_CM = 8192.0 * UNITS_TO_CM
# The defaults of the haze of runtime step 35 P3b, kept the same on both materials.
HAZE_COLOR = (0.7, 0.75, 0.8)
HAZE_START_CM = 35000.0
HAZE_END_CM = 400000.0
HAZE_MAX = 0.8
HAZE_MIN = 0.6
# The flat colour of the silhouettes: a dark grey with a little blue in it, so a silhouette reads as a shape in the
# haze rather than as a flat board.
TINT = (0.35, 0.33, 0.3)

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary

# The haze factor of a pixel: HazeMin up to HazeStartCm, growing to HazeMax at HazeEndCm, saturate in between. The
# same node and the same code as on M_MW_DistantLand.
HAZE_CODE = """
// d = the distance from the camera to this point of the mesh, both in UE units (cm).
// t = where that distance sits on the ramp from the ring edge (HazeStartCm) to HazeEndCm, 0..1.
// f = the haze: HazeMin at the ring edge, where the full terrain is already deep in the fog, lerp'd up to HazeMax
// at the far end of the ramp, so the haze matches the fog there and only grows after it.
float3 v = World - Camera;
float d = length(v);
float span = max(HazeEndCm - HazeStartCm, 1.0);
float t = saturate((d - HazeStartCm) / span);
return lerp(HazeMin, HazeMax, t);
"""

# The ring mask of the INSTANCE: its cell comes from the per instance custom data, not from the pixel it covers.
MASK_CODE = """
// The instance carries its own cell in per instance custom data 0 (x) and 1 (y), in cells, the way the LAND grid
// names them. CellCm turns the cell of the instance and the cell of the player into cm, the same units the ring
// test of M_MW_DistantLand works in, so the two materials cut at the same square of cells.
float cx = CellX * CellCm;
float cy = CellY * CellCm;
float mx = CenterCell.x * CellCm;
float my = CenterCell.y * CellCm;
float far = max(abs(cx - mx), abs(cy - my));
return far > RingRadius * CellCm ? 1.0 : 0.0;
"""


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def vector(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    try:
        node.set_editor_property("default_value", unreal.Vector(default[0], default[1], default[2]))
    except Exception:
        node.set_editor_property("default_value", unreal.LinearColor(default[0], default[1], default[2], 1.0))
    return node


def custom(material, name, code, names, sources, x, y):
    """One Custom node: UE 5.8 has no GreaterThan, Negate or Compare expression of its own (they live in one
    MaterialExpressionOperator with dynamic pins), so the maths of the mask and of the haze is written as code, the
    way tools/ue/pom_material.py and tools/ue/distant_land_material.py write theirs.
    """
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    output_type = getattr(unreal.CustomMaterialOutputType, "CMOT_FLOAT1", None) or getattr(
        unreal.CustomMaterialOutputType, "CMOT_Float1", None)
    if output_type is None:
        raise RuntimeError("no float output type for the custom node")
    node.set_editor_property("output_type", output_type)
    node.set_editor_property("description", name)
    pins = []
    for input_name in names:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", input_name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    node.set_editor_property("code", code)
    for input_name, source in zip(names, sources):
        if not library.connect_material_expressions(source, "", node, input_name):
            raise RuntimeError(f"could not connect {input_name} of {name}")
    connected = library.get_inputs_for_material_expression(material, node)
    if len(connected) != len(names):
        raise RuntimeError(f"{name} has {len(connected)} connected inputs, expected {len(names)}")
    return node


def multiply(material, a, b, x, y):
    """a * b: the tint times one minus the haze, the haze colour times the haze."""
    try:
        node = library.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
        if not library.connect_material_expressions(a, "", node, "A"):
            raise RuntimeError("could not connect A of the multiply")
        if not library.connect_material_expressions(b, "", node, "B"):
            raise RuntimeError("could not connect B of the multiply")
        return node
    except Exception:
        # A multiply of two float3 by code works whatever the expression classes of this engine version are.
        return custom(material, "MulFloat3", "return A * B;", ("A", "B"), (a, b), x, y)


def one_minus(material, a, x, y):
    try:
        node = library.create_material_expression(material, unreal.MaterialExpressionOneMinus, x, y)
        if not library.connect_material_expressions(a, "", node, "Input"):
            raise RuntimeError("could not connect the input of one minus")
        return node
    except Exception:
        return custom(material, "OneMinus", "return 1.0 - A;", ("A",), (a,), x, y)


def instance_custom_data(material, index, x, y):
    """One channel of the per instance custom data of an instanced static mesh: cell x (index 0) or cell y (1)."""
    expression = getattr(unreal, "MaterialExpressionPerInstanceCustomData", None)
    if expression is None:
        raise RuntimeError("this engine version has no MaterialExpressionPerInstanceCustomData")
    node = library.create_material_expression(material, expression, x, y)
    try:
        node.set_editor_property("data_index", index)
    except Exception:
        node.set_editor_property("data_index", float(index))
    return node


def haze_factor(material, world, camera, x, y):
    """t = saturate((d - HazeStartCm) / max(HazeEndCm - HazeStartCm, 1)), f = lerp(HazeMin, HazeMax, t),
    d = |WorldPosition - CameraPosition| - the haze of the distant land, unchanged (runtime step 35 P3b, P3b3).
    """
    return custom(
        material,
        "Haze",
        HAZE_CODE,
        ("World", "Camera", "HazeStartCm", "HazeEndCm", "HazeMax", "HazeMin"),
        (world, camera,
         scalar(material, "HazeStartCm", HAZE_START_CM, x - 200, y + 300),
         scalar(material, "HazeEndCm", HAZE_END_CM, x - 200, y + 400),
         scalar(material, "HazeMax", HAZE_MAX, x - 200, y + 500),
         scalar(material, "HazeMin", HAZE_MIN, x - 200, y + 600)),
        x, y)


def instance_ring_mask(material, cell_x, cell_y, x, y):
    """1 when the CELL OF THE INSTANCE lies outside the ring of loaded cells, 0 when it does not: a static that
    stands in a cell the game still builds in full is never drawn as a silhouette, wherever its pixels fall.
    """
    return custom(
        material,
        "InstanceCellRing",
        MASK_CODE,
        ("CellX", "CellY", "CellCm", "CenterCell", "RingRadius"),
        (cell_x, cell_y,
         scalar(material, "CellCm", CELL_CM, x - 200, y + 300),
         vector(material, "CenterCell", (0.0, 0.0, 0.0), x - 200, y + 400),
         scalar(material, "RingRadius", 3.0, x - 200, y + 500)),
        x, y)


def translucency_mode(errors):
    """The enum value of "Surface ForwardShading" (TLM_SurfacePerPixelLighting in EngineTypes.h), whatever name the
    python bindings of this engine version give it."""
    enum = getattr(unreal, "TranslucencyLightingMode", None)
    if enum is None:
        errors.append("no unreal.TranslucencyLightingMode in this engine version")
        return None
    for name in ("TLM_SURFACE_PER_PIXEL_LIGHTING", "TLM_SurfacePerPixelLighting",
                 "TLM_SURFACE", "TLM_Surface", "TLM_VOLUMETRIC_NON_DIRECTIONAL"):
        value = getattr(enum, name, None)
        if value is not None:
            return value, name
    errors.append("no translucency lighting mode enum value found")
    return None, None


def set_flags(material, errors):
    """What the editor accepted, so the report says what is really on the material."""
    flags = {}
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mode, mode_name = translucency_mode(errors)
    if mode is not None:
        try:
            material.set_editor_property("translucency_lighting_mode", mode)
        except Exception as error:
            errors.append(f"translucency_lighting_mode ({mode_name}): {error!r}")
    # The fog of the ring must not touch the silhouettes: they make their own haze (runtime step 35 P3b), and the
    # mask reads the custom data of an instanced mesh, so the material must say it is used with one (P3c).
    for prop, value in (("two_sided", False),
                        ("use_translucency_vertex_fog", False),   # "Apply Fogging"
                        ("compute_fog_per_pixel", False),
                        ("apply_cloud_fogging", False),
                        ("output_translucent_velocity", False),   # "Output Depth and Velocity" (the write of depth)
                        ("used_with_static_lighting", False),
                        ("used_with_mesh_materials", True),
                        ("used_with_instanced_static_meshes", True)):
        try:
            material.set_editor_property(prop, value)
        except Exception as error:
            flags[prop] = f"not set: {error!r}"
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity",
                 "write_depth_when_unlit", "used_with_static_lighting", "used_with_mesh_materials",
                 "used_with_instanced_static_meshes"):
        try:
            flags[prop] = str(material.get_editor_property(prop))
        except Exception:
            flags[prop] = "not readable"
    return flags


def build(errors):
    path = f"{MATERIAL_DIR}/{NAME}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        errors.append("could not create " + path)
        return {}

    flags = set_flags(material, errors)

    # The samplers of the world position and of the camera: the haze of a pixel, as on the distant land.
    world_haze = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1700, 1100)
    camera = library.create_material_expression(material, unreal.MaterialExpressionCameraPositionWS, -1700, 1400)

    # The haze f, then the two colours it mixes between: the flat tint and the colour of the fog.
    f = haze_factor(material, world_haze, camera, -1100, 1100)
    tint = vector(material, "Tint", TINT, -1100, 1300)
    haze_colour = vector(material, "HazeColor", HAZE_COLOR, -1100, 1500)
    base = multiply(material, tint, one_minus(material, f, -900, 1250), -600, 1300)
    emissive = multiply(material, haze_colour, f, -600, 1500)

    if not library.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR):
        errors.append("could not connect the base colour")
    if not library.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
        errors.append("could not connect the emissive colour")
    rough = library.create_material_expression(material, unreal.MaterialExpressionConstant, -600, 1700)
    rough.set_editor_property("r", 1.0)
    if not library.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS):
        errors.append("could not connect roughness")
    spec = library.create_material_expression(material, unreal.MaterialExpressionConstant, -600, 1900)
    spec.set_editor_property("r", 0.0)
    if not library.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR):
        errors.append("could not connect specular")

    # The opacity: the cell of the instance, not the pixel it covers.
    try:
        cell_x = instance_custom_data(material, 0, -1700, 100)
        cell_y = instance_custom_data(material, 1, -1700, 200)
        mask = instance_ring_mask(material, cell_x, cell_y, -1100, 400)
        if not library.connect_material_property(mask, "", unreal.MaterialProperty.MP_OPACITY):
            errors.append("could not connect the instance cell mask to the opacity")
    except Exception as error:
        errors.append(f"opacity: {error!r}")

    opacity_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_OPACITY)
    base_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR)
    emissive_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{NAME} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    # Read the asset back: the blend mode, the lighting mode, the fog flags and the instanced mesh usage as they
    # are on disk.
    back = unreal.EditorAssetLibrary.load_asset(path)
    readback = {}
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity",
                 "used_with_instanced_static_meshes"):
        try:
            readback[prop] = str(back.get_editor_property(prop))
        except Exception as error:
            readback[prop] = f"not readable: {error!r}"
    print(f"{NAME} read back from the asset: {json.dumps(readback, indent=1)}")
    return {
        "path": path,
        "exists": assets.does_asset_exist(path),
        "flags": flags,
        "readback_from_asset": readback,
        "opacity_node": opacity_root.get_class().get_name() if opacity_root else None,
        "base_color_node": base_root.get_class().get_name() if base_root else None,
        "emissive_node": emissive_root.get_class().get_name() if emissive_root else None,
        "expressions": library.get_num_material_expressions(material),
        "parameters": ["CenterCell", "RingRadius", "CellCm", "Tint", "HazeColor", "HazeStartCm", "HazeEndCm",
                       "HazeMax", "HazeMin"],
        "cell_cm": CELL_CM,
        "tint_default": list(TINT),
        "haze_default_color": list(HAZE_COLOR),
        "haze_default_start_cm": HAZE_START_CM,
        "haze_default_end_cm": HAZE_END_CM,
        "haze_default_max": HAZE_MAX,
        "haze_default_min": HAZE_MIN,
    }


def main():
    errors = []
    try:
        made = build(errors)
    except Exception as error:  # the report must be written whatever happens
        made = {}
        errors.append(repr(error))
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "material": made}, report, indent=1)


main()
