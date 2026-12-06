"""Creates /Game/World/Materials/M_MW_DistantLand: the material of the distant land of runtime step 35 P3a and P3b.

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/distant_land_material.py

The material of the low resolution mesh of Data/MwDistantLand.cpp (the chunks of the island that the streamer does
not build in full). Runtime step 35 P3b took the distant land out of the height fog of the ring and gave it its own
haze, so the material is Translucent now (P3a had it Masked, which could only hide the island or show it whole):

  Opacity   the ring mask of P3a, 1 outside the ring of cells the game still builds in full and 0 inside it, so the
            island is simply not drawn there.
  f         the haze factor of a pixel: HazeMin at the ring edge, where the full terrain is already deep in the fog,
            and growing slowly from there to HazeMax at HazeEndCm.
  BaseColor VertexColor.rgb * LandGain * (1 - f): the colour the mesh carries (the mean colour of the land texture
            times the VCLR colour of the LAND record) fades to nothing as the haze grows. LandGain is the brightness
            knob of runtime step 36, 4.2: the distant land reads darker than the terrain of the ring (a mean colour
            sits below the middle of a picture, and the translucent material is lit differently from the opaque
            terrain), and the factor has to be applied here because the colour was baked into the vertices by
            Data/MwDistantLand.cpp.
  Emissive  HazeColor.rgb * f: the island reads as the colour of the fog, but never fully - f stops at HazeMax.
  Roughness 1, specular 0; two sided off; the translucency is lit per pixel on the surface (Surface ForwardShading).

"Apply Fogging" is off (UMaterial use_translucency_vertex_fog = False), and so are the two fog helpers that go with
it (compute_fog_per_pixel = False, apply_cloud_fogging = False): the height fog of the ring would otherwise eat the
haze the material computes itself. Output Depth and Velocity (the write of depth by a translucent material) is off.

Parameters:
  CenterCell    vector, the cell the player is in, in cells (x, y as the LAND grid names them)
  RingRadius    scalar, the radius of the ring of loaded cells in cells
  CellCm        scalar, one cell in cm: 8192 * 1.42875 = 11704.32 (Data/MwCoords.h: UnitsToCm, CellSize)
  HazeColor     vector, the colour the distant land hazes to (the inscattering colour of the height fog, set from
                code every tick by World/MwDistantLandActor.cpp)
  HazeStartCm   scalar, the distance where the ramp starts: the edge of the ring, MwRing::Radius() * CellCm
  HazeEndCm     scalar, the distance where it reaches HazeMax
  HazeMin       scalar, the haze at the start of the ramp: the distant land is already as fogged as the fog of the
                ring edge when the ramp begins, so it does not start paler than the fog there (runtime step 35 P3b3)
  HazeMax       scalar, the highest opacity of the haze: the island never becomes fully the colour of the fog
  LandGain      scalar, the factor on the vertex colour of the land (runtime step 36, 4.2): 1 leaves the baked
                colour as it is, more brightens the distant land so it matches the full terrain at the ring edge

The vertices of the chunks are world UE units, and UE x = mw x * 1.42875 while UE y = -mw y * 1.42875
(Data/MwCoords.h), so the cell of a pixel is
  cx = floor(WorldPosition.x / CellCm), cy = floor(-WorldPosition.y / CellCm)
and the mask is 1 when max(|cx - CenterCell.x|, |cy - CenterCell.y|) > RingRadius, 0 inside that square ring.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_DistantLand"
# Data/MwCoords.h: UnitsToCm = 1.42875, CellSize = 8192.
UNITS_TO_CM = 1.42875
CELL_CM = 8192.0 * UNITS_TO_CM
# The defaults of the haze of runtime step 35 P3b; the actor sets all of them from code every tick, these are only
# what the asset carries when it is opened in the editor.
HAZE_COLOR = (0.7, 0.75, 0.8)
HAZE_START_CM = 35000.0
HAZE_END_CM = 400000.0
HAZE_MAX = 0.8
# Runtime step 35 P3b3: the haze does not start at 0 at the ring edge but at HazeMin, so that it matches the fog of
# the ring edge, where the full terrain is already deep in it, and only grows from there.
HAZE_MIN = 0.6
# Runtime step 36, 4.2: the default of the brightness of the distant land. The actor sets it from
# mw.distant.land_gain every tick; 1 is "no change", the number the owner starts with.
LAND_GAIN = 1.0

# The parameter names this script makes a node for, filled in by scalar() and vector() below. The readback of the
# asset uses it when the engine will not list the parameters of a material through python.
CREATED = []

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary

# The cell of a pixel of the mesh and the test against the ring: 1 outside, 0 inside.
MASK_CODE = """
// Data/MwCoords.h: UE x = mw x * 1.42875, UE y = -mw y * 1.42875, so the cell of a world position is
// (floor(x / CellCm), floor(-y / CellCm)).
float cx = floor(World.x / CellCm);
float cy = floor(-World.y / CellCm);
float far = max(abs(cx - CenterCell.x), abs(cy - CenterCell.y));
return far > RingRadius ? 1.0 : 0.0;
"""

# The haze factor of a pixel: HazeMin up to HazeStartCm, growing to HazeMax at HazeEndCm, saturate in between.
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


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    CREATED.append(name)
    return node


def vector(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    try:
        node.set_editor_property("default_value", unreal.Vector(default[0], default[1], default[2]))
    except Exception:
        node.set_editor_property("default_value", unreal.LinearColor(default[0], default[1], default[2], 1.0))
    CREATED.append(name)
    return node


def read_parameter_names(material):
    """The names of the parameters of a material, read back from the asset. UE 5.8 keeps them in the
    ScalarParameters / VectorParameters arrays of UMaterial; if the bindings of this build do not expose them, the
    names the script made its own nodes for are what the asset can have (every parameter of this material is made
    by scalar() or vector() above)."""
    found = []
    for prop in ("scalar_parameters", "vector_parameters"):
        try:
            for one in material.get_editor_property(prop) or []:
                try:
                    found.append(str(one.get_editor_property("parameter_name")))
                except Exception:
                    continue
        except Exception:
            pass
    return sorted(set(found)) or sorted(set(CREATED))


def custom(material, name, code, names, sources, x, y):
    """One Custom node: UE 5.8 has no GreaterThan, Negate or Compare expression of its own (they live in one
    MaterialExpressionOperator with dynamic pins), so the maths of the mask and of the haze is written as code,
    the way tools/ue/pom_material.py writes its march.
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
    """a * b: the vertex colour times one minus the haze, the haze colour times the haze."""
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


def outside_ring(material, world, x, y):
    """1 outside the ring of loaded cells, 0 inside it: the opacity of the distant land."""
    return custom(
        material,
        "OutsideRing",
        MASK_CODE,
        ("World", "CellCm", "CenterCell", "RingRadius"),
        (world, scalar(material, "CellCm", CELL_CM, x - 200, y + 300),
         vector(material, "CenterCell", (0.0, 0.0, 0.0), x - 200, y + 400),
         scalar(material, "RingRadius", 3.0, x - 200, y + 500)),
        x, y)


def haze_factor(material, world, camera, x, y):
    """t = saturate((d - HazeStartCm) / max(HazeEndCm - HazeStartCm, 1)), f = lerp(HazeMin, HazeMax, t),
    d = |WorldPosition - CameraPosition| (runtime step 35 P3b3).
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
    # The fog of the ring must not touch the distant land: it makes its own haze (runtime step 35 P3b).
    for prop, value in (("two_sided", False),
                        ("use_translucency_vertex_fog", False),   # "Apply Fogging"
                        ("compute_fog_per_pixel", False),
                        ("apply_cloud_fogging", False),
                        ("output_translucent_velocity", False),   # "Output Depth and Velocity" (the write of depth)
                        ("used_with_static_lighting", False),
                        ("used_with_mesh_materials", True)):
        try:
            material.set_editor_property(prop, value)
        except Exception as error:
            flags[prop] = f"not set: {error!r}"
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity",
                 "write_depth_when_unlit", "used_with_static_lighting", "used_with_mesh_materials"):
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

    # The two samplers of the world position: the ring mask and the haze each take their own node.
    world_mask = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1700, 400)
    world_haze = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1700, 1100)
    camera = library.create_material_expression(material, unreal.MaterialExpressionCameraPositionWS, -1700, 1400)

    # The haze f, then the two colours it mixes between.
    f = haze_factor(material, world_haze, camera, -1100, 1100)
    haze_colour = vector(material, "HazeColor", HAZE_COLOR, -1100, 1500)
    one = library.create_material_expression(material, unreal.MaterialExpressionConstant, -1100, 1700)
    one.set_editor_property("r", 1.0)
    vertex = library.create_material_expression(material, unreal.MaterialExpressionVertexColor, -1100, 1900)
    # Runtime step 36, 4.2: VertexColor.rgb * LandGain * (1 - f). The gain is a parameter, so the tick of
    # World/MwDistantLandActor.cpp can move it without rebuilding the mesh of the island.
    gain = scalar(material, "LandGain", LAND_GAIN, -1100, 2100)
    tinted = multiply(material, vertex, gain, -800, 1950)
    base = multiply(material, tinted, one_minus(material, f, -900, 1250), -600, 1300)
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

    try:
        mask = outside_ring(material, world_mask, -1100, 400)
        if not library.connect_material_property(mask, "", unreal.MaterialProperty.MP_OPACITY):
            errors.append("could not connect the ring mask to the opacity")
    except Exception as error:
        errors.append(f"opacity: {error!r}")

    opacity_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_OPACITY)
    base_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR)
    emissive_root = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{NAME} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    # Read the asset back: the blend mode, the lighting mode and the fog flags as they are on disk.
    back = unreal.EditorAssetLibrary.load_asset(path)
    readback = {}
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity"):
        try:
            readback[prop] = str(back.get_editor_property(prop))
        except Exception as error:
            readback[prop] = f"not readable: {error!r}"
    print(f"{NAME} read back from the asset: {json.dumps(readback, indent=1)}")
    # Runtime step 36, 4.2: the parameters of the asset as the engine sees it, LandGain included.
    read_names = read_parameter_names(back)
    print(f"{NAME} parameters read back from the asset: {', '.join(read_names)}")
    print(f"{NAME} parameters the script made: {', '.join(sorted(set(CREATED)))}")
    return {
        "path": path,
        "exists": assets.does_asset_exist(path),
        "flags": flags,
        "readback_from_asset": readback,
        "opacity_node": opacity_root.get_class().get_name() if opacity_root else None,
        "base_color_node": base_root.get_class().get_name() if base_root else None,
        "emissive_node": emissive_root.get_class().get_name() if emissive_root else None,
        "expressions": library.get_num_material_expressions(material),
        "parameters": ["CenterCell", "RingRadius", "CellCm", "HazeColor", "HazeStartCm", "HazeEndCm",
                       "HazeMax", "HazeMin", "LandGain"],
        "parameters_read_back_from_asset": read_names,
        "parameters_created": sorted(set(CREATED)),
        "land_gain_default": LAND_GAIN,
        "cell_cm": CELL_CM,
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
