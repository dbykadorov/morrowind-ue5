"""Creates /Game/World/Materials/M_MW_ShoreFoam: the material of the shore foam of runtime step 37 W4.

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/shore_foam_material.py

World/MwShoreFoam.cpp finds the line where the 65x65 LAND grid of an exterior cell crosses the water level and
World/MwCell.cpp builds one static mesh per cell with a coast: a band of quads 220 cm into the water and 60 cm onto
the land, standing 3 cm over the surface. The pieces of the line of a cell are joined into chains, so a joint of two
pieces has one vertex on the bisector of the two normals instead of two notches (runtime step 37 W4b). The band has
four rows of vertices across it and the vertex colour carries that profile: R = 0 at the water edge, 1 40 cm into
the water (the thickest part of the foam), 0.6 on the iso-line itself, 0 at the land edge. This material turns that
profile into foam.

  BaseColor   white * FoamTint: the foam is a pale blue-white. The profile of the band is in the opacity, not in
              the colour (the vertex colour R = 0 - 1 - 0 across the strip is what Opacity uses).
  Opacity     the band profile, raised to BandSharp, times the foam pattern, times the pulse, times FoamOpacity.
              mw.water.shore_foam multiplies FoamOpacity, mw.water.foam_breakup writes FoamBreakup and
              mw.water.foam_sharp writes BandSharp on the instance of every cell (World/MwShoreFoam.cpp).
  Roughness   0.6, specular 0.2: foam is not a mirror.
  Two sided   off: the band is a flat sheet seen from above.
  Translucency lit per pixel on the surface (Surface ForwardShading), like M_MW_DistantLand.

The foam pattern is two noise fields of UV0, scrolling in different directions at FoamSpeed, multiplied. W4b: the
product is compared with FoamBreakup - below it there is no foam at all and the sea shows through the band, above it
a soft step of 0.25 brings the foam in. That is what makes real holes instead of a grey modulation.

The pulse makes the coast breathe: 0.65 + 0.35 * sin(Time * PulseSpeed + UV0.x * 2 + UV0.y * 3), one period every
2*pi/PulseSpeed seconds, shifted along the line by UV0.x (the world position of the vertex in metres, World/MwShoreFoam.cpp
MwFoamUvCm = 300 cm) and across the band by UV0.y, so the foam fades with the pulse instead of moving as one block.

Parameters:
  FoamTint      vector, the colour of the foam (default a pale blue-white)
  FoamOpacity   scalar, the highest opacity of the foam; mw.water.shore_foam multiplies it (1 = as baked)
  FoamBreakup   scalar, the threshold of the pattern: below it no foam. mw.water.foam_breakup writes it (-1 = this
                default)
  BandSharp     scalar, how sharply the foam falls off from the line: 1 is the linear ramp of the vertex colour.
                mw.water.foam_sharp writes it (-1 = this default)
  FoamSpeed     scalar, how fast the two noise fields scroll, UV units per second
  FoamContrast  scalar, how much the product of the two noise fields is pushed towards 0 or 1
  PulseSpeed    scalar, the rad/s of the breathing of the coast
  FoamDirX1, FoamDirY1   scalar, the direction of the first noise field, in UV units per second
  FoamDirX2, FoamDirY2   scalar, the direction of the second noise field

UV0.x of a vertex is (world x + world y) / 300 cm, UV0.y is the profile value of its row of the band (0, 1, 0.6, 0).
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_ShoreFoam"

FOAM_TINT = (0.9, 0.92, 0.95)
FOAM_OPACITY = 0.6      # W4b: the kerb of the first version was too opaque; 0.6 lets the sea show through
FOAM_BREAKUP = 0.55     # W4b: below this the pattern gives no foam at all - the holes in the band
BAND_SHARP = 1.5
FOAM_SPEED = 0.05
FOAM_CONTRAST = 2.5
PULSE_SPEED = 0.6
FOAM_DIR1 = (1.0, 0.35)
FOAM_DIR2 = (-0.6, 1.2)
ROUGHNESS = 0.6
SPECULAR = 0.2

# The names this script makes a node for; the readback of the asset uses them when the engine will not list the
# parameters of a material through python.
CREATED = []

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary

OFFSET_CODE = """
// The UV of this vertex, moved by the scroll of the field: UV + Time * FoamSpeed * direction.
// The noise node of the engine takes a float3 position, so the third component is 0.
float2 p = UV + Time * Speed * float2(Dx, Dy);
return float3(p.x, p.y, 0.0);
"""

NOISE_CODE = """
// Two noise fields multiplied. FoamBreakup is the threshold of the pattern: below it there is no foam and the sea
// shows through the band; above it a soft step of 0.25 brings the foam in. That is what makes real holes.
float t = saturate(A * B * Contrast);
float k = clamp((t - Breakup) / 0.25, 0.0, 1.0);
return k * k * (3.0 - 2.0 * k);
"""

PULSE_CODE = """
// The coast breathes: one period every 2*pi/PulseSpeed seconds, shifted along the line by its position in UV.x and
// across the band by UV.y, so the foam fades a bit with the pulse instead of moving as one block.
return 0.65 + 0.35 * sin(Time * PulseSpeed + UV.x * 2.0 + UV.y * 3.0);
"""

BAND_CODE = """
// The profile of the band: the vertex colour R is 0 on the water edge, 1 on the line, 0 on the land edge.
// BandSharp sharpens the ramp: 1 is the linear profile the mesh carries, more makes the foam fall off faster.
return pow(max(A.r, 0.0), max(B, 0.0));
"""

OPACITY_CODE = """
// The band profile times the foam pattern times the pulse times the opacity of the foam.
return Band * Pattern * Pulse * FoamOpacity;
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
    """The names of the parameters of a material, read back from the asset (the same helper as
    tools/ue/distant_land_material.py: UE 5.8 keeps them in the ScalarParameters / VectorParameters arrays)."""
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


def custom(material, name, code, names, sources, x, y, output=None):
    """One Custom node. UE 5.8 has no float2 arithmetic of its own for the scroll of the noise, so the offset of the
    UV, the smoothstep of the pattern and the pulse of the coast are written as code, the way
    tools/ue/distant_land_material.py writes its march and its haze."""
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    types = getattr(unreal, "CustomMaterialOutputType", None)
    if output is None:
        output = "CMOT_FLOAT1"
    value = getattr(types, output, None) or getattr(types, output.replace("CMOT_FLOAT", "CMOT_Float"), None)
    if value is None:
        raise RuntimeError("no custom output type for " + name)
    node.set_editor_property("output_type", value)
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
    try:
        node = library.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
        if not library.connect_material_expressions(a, "", node, "A"):
            raise RuntimeError("could not connect A of the multiply")
        if not library.connect_material_expressions(b, "", node, "B"):
            raise RuntimeError("could not connect B of the multiply")
        return node
    except Exception:
        return custom(material, "MulFloat3", "return A * B;", ("A", "B"), (a, b), x, y)


def noise_field(material, uv, time, speed, dx, dy, levels, scale, x, y):
    """One noise field of UV0, scrolling at FoamSpeed in the direction (dx, dy). The noise node of UE 5.8 takes its
    coordinates in the input named Position and has Scale / Levels / OutputMin / OutputMax."""
    offset = custom(
        material,
        "FoamOffset",
        OFFSET_CODE,
        ("UV", "Time", "Speed", "Dx", "Dy"),
        (uv, time, speed, dx, dy),
        x, y,
        "CMOT_FLOAT3",
    )
    node = library.create_material_expression(material, unreal.MaterialExpressionNoise, x - 300, y)
    for prop, value in (("scale", scale), ("levels", levels), ("output_min", 0.0), ("output_max", 1.0)):
        try:
            node.set_editor_property(prop, value)
        except Exception:
            pass
    connected = False
    for input_name in ("World Position", "Position", ""):
        if library.connect_material_expressions(offset, "", node, input_name):
            connected = True
            break
    if not connected:
        raise RuntimeError("could not connect the UV of a noise field")
    return node


def set_flags(material, errors):
    flags = {}
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    enum = getattr(unreal, "TranslucencyLightingMode", None)
    mode_name = None
    if enum is not None:
        for name in ("TLM_SURFACE_PER_PIXEL_LIGHTING", "TLM_SurfacePerPixelLighting", "TLM_SURFACE", "TLM_Surface"):
            value = getattr(enum, name, None)
            if value is not None:
                mode_name = name
                try:
                    material.set_editor_property("translucency_lighting_mode", value)
                except Exception as error:
                    errors.append(f"translucency_lighting_mode ({name}): {error!r}")
                break
    else:
        errors.append("no unreal.TranslucencyLightingMode in this engine version")
    for prop, value in (("two_sided", False),
                        ("use_translucency_vertex_fog", False),
                        ("compute_fog_per_pixel", False),
                        ("apply_cloud_fogging", False),
                        ("output_translucent_velocity", False)):
        try:
            material.set_editor_property(prop, value)
        except Exception as error:
            flags[prop] = f"not set: {error!r}"
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity"):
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

    uv = library.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -1700, 400)
    try:
        uv.set_editor_property("coordinate_index", 0)
    except Exception as error:
        errors.append(f"UV channel: {error!r}")
    time = library.create_material_expression(material, unreal.MaterialExpressionTime, -1700, 900)
    speed = scalar(material, "FoamSpeed", FOAM_SPEED, -1700, 1200)
    vertex = library.create_material_expression(material, unreal.MaterialExpressionVertexColor, -1700, 1500)

    # The two noise fields of the foam, scrolling in different directions.
    noise1 = noise_field(material, uv, time, speed,
                         scalar(material, "FoamDirX1", FOAM_DIR1[0], -1400, 1300),
                         scalar(material, "FoamDirY1", FOAM_DIR1[1], -1400, 1400),
                         3, 4.0, -1100, 300)
    noise2 = noise_field(material, uv, time, speed,
                         scalar(material, "FoamDirX2", FOAM_DIR2[0], -1400, 1500),
                         scalar(material, "FoamDirY2", FOAM_DIR2[1], -1400, 1600),
                         3, 4.0, -1100, 700)
    pattern = custom(
        material,
        "FoamPattern",
        NOISE_CODE,
        ("A", "B", "Contrast", "Breakup"),
        (noise1, noise2, scalar(material, "FoamContrast", FOAM_CONTRAST, -1400, 1700),
         scalar(material, "FoamBreakup", FOAM_BREAKUP, -1400, 2200)),
        -800, 500,
    )
    pulse = custom(
        material,
        "FoamPulse",
        PULSE_CODE,
        ("UV", "Time", "PulseSpeed"),
        (uv, time, scalar(material, "PulseSpeed", PULSE_SPEED, -1400, 1800)),
        -800, 900,
    )
    band = custom(
        material,
        "BandProfile",
        BAND_CODE,
        ("A", "B"),
        (vertex, scalar(material, "BandSharp", BAND_SHARP, -1400, 1900)),
        -800, 1200,
    )
    opacity = custom(
        material,
        "FoamOpacityNode",
        OPACITY_CODE,
        ("Band", "Pattern", "Pulse", "FoamOpacity"),
        (band, pattern, pulse, scalar(material, "FoamOpacity", FOAM_OPACITY, -1400, 2000)),
        -400, 800,
    )

    tint = vector(material, "FoamTint", FOAM_TINT, -1100, 2100)
    # BaseColor is white * FoamTint: the profile of the band lives in the opacity, not in the colour, so the
    # vertex colour of the strip (R = 0 - 1 - 0 across it) must not reach the base colour.
    white = library.create_material_expression(material, unreal.MaterialExpressionConstant, -900, 2100)
    white.set_editor_property("r", 1.0)  # the Constant node has one channel: 1 * FoamTint is white times the tint
    base = multiply(material, white, tint, -600, 1500)

    if not library.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY):
        errors.append("could not connect the opacity")
    if not library.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR):
        errors.append("could not connect the base colour")
    rough = library.create_material_expression(material, unreal.MaterialExpressionConstant, -600, 1700)
    rough.set_editor_property("r", ROUGHNESS)
    if not library.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS):
        errors.append("could not connect roughness")
    spec = library.create_material_expression(material, unreal.MaterialExpressionConstant, -600, 1900)
    spec.set_editor_property("r", SPECULAR)
    if not library.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR):
        errors.append("could not connect specular")

    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{NAME} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append("could not save " + path)

    back = unreal.EditorAssetLibrary.load_asset(path)
    readback = {}
    for prop in ("blend_mode", "translucency_lighting_mode", "two_sided", "use_translucency_vertex_fog",
                 "compute_fog_per_pixel", "apply_cloud_fogging", "output_translucent_velocity"):
        try:
            readback[prop] = str(back.get_editor_property(prop))
        except Exception as error:
            readback[prop] = f"not readable: {error!r}"
    print(f"{NAME} read back from the asset: {json.dumps(readback, indent=1)}")
    read_names = read_parameter_names(back)
    print(f"{NAME} parameters read back from the asset: {', '.join(read_names)}")
    print(f"{NAME} parameters the script made: {', '.join(sorted(set(CREATED)))}")
    return {
        "path": path,
        "exists": assets.does_asset_exist(path),
        "flags": flags,
        "readback_from_asset": readback,
        "opacity_node": (library.get_material_property_input_node(material, unreal.MaterialProperty.MP_OPACITY) or
                         None).get_class().get_name() if library.get_material_property_input_node(
            material, unreal.MaterialProperty.MP_OPACITY) else None,
        "base_color_node": (library.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR) or
                            None).get_class().get_name() if library.get_material_property_input_node(
            material, unreal.MaterialProperty.MP_BASE_COLOR) else None,
        "expressions": library.get_num_material_expressions(material),
        "parameters": ["FoamTint", "FoamOpacity", "FoamBreakup", "BandSharp", "FoamSpeed", "FoamContrast",
                       "PulseSpeed", "FoamDirX1", "FoamDirY1", "FoamDirX2", "FoamDirY2"],
        "parameters_read_back_from_asset": read_names,
        "parameters_created": sorted(set(CREATED)),
        "defaults": {"FoamTint": list(FOAM_TINT), "FoamOpacity": FOAM_OPACITY, "FoamBreakup": FOAM_BREAKUP,
                     "BandSharp": BAND_SHARP,
                     "FoamSpeed": FOAM_SPEED, "FoamContrast": FOAM_CONTRAST, "PulseSpeed": PULSE_SPEED,
                     "FoamDir1": list(FOAM_DIR1), "FoamDir2": list(FOAM_DIR2),
                     "Roughness": ROUGHNESS, "Specular": SPECULAR},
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
    print("errors: " + "; ".join(errors) if errors else "errors: none")


main()
