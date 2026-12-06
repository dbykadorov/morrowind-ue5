"""Creates /Game/World/Materials/M_MW_VolumetricCloud: the material of the volumetric clouds
(runtime step 32 portion 0, task 2).

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/cloud_material.py

Volume domain, additive blending, unlit. The textures come from tools/ue/cloud_textures.py: the real volume
textures T_MW_CloudShape and T_MW_CloudDetail when the editor built them, otherwise the sheets
T_MW_CloudShapeSheet and T_MW_CloudDetailSheet cut into volume coordinates by a Custom node (UE 5.8 has no
PseudoVolumeTexture material function in the engine content, so the fallback is written here).

P is the world position in km through a Custom node (a chain of masks on the world position does not compile
with LWC, see tools/ue/particle_material.py), h is NormAltitudeInLayer of the CloudSampleAttribute node:

  coverNoise = CoverTexture(P.xy / CoverScaleKm + WindOffset.xy / CoverScaleKm).r
  c          = saturate((coverNoise - (1 - Cover)) / 0.25)
  profile    = saturate(h / 0.12) * saturate((1 - h) / 0.35)
  conservative = c * profile
  shape      = Shape(P / ShapeScaleKm + WindOffset / ShapeScaleKm).r
  d          = saturate((shape + conservative - 1) / 0.35)
  detail     = Detail(P / DetailScaleKm).r
  d          = saturate(d - (1 - detail) * DetailErosion * (1 - d))
  BaseColor      = AlbedoColor.rgb
  SubsurfaceColor = (d * Density, d * Density, d * Density)   for a volume material this pin is the extinction
  EmissiveColor  = AmbientColor.rgb * d

The truth of the compile is in the editor log the run writes, not in this report: look for "Failed to compile"
and [SM6] errors for M_MW_VolumetricCloud in runtime/cache/reports/game/cloud_material.editor.log.
"""
import json
import os
from pathlib import Path

import unreal

REPO = Path(__file__).resolve().parents[2]
MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_VolumetricCloud"
CLOUD_DIR = "/Game/World/Clouds"

# Scalar and vector parameters the game sets on a dynamic instance (World/MwClouds.cpp, task 3).
SCALARS = (("Cover", 0.5), ("Density", 0.08), ("ShapeScaleKm", 12.0), ("DetailScaleKm", 1.5),
           ("CoverScaleKm", 60.0), ("DetailErosion", 0.3))
VECTORS = (("WindOffset", (0.0, 0.0, 0.0, 0.0)), ("AmbientColor", (0.1, 0.1, 0.12, 1.0)),
           ("AlbedoColor", (1.0, 1.0, 1.0, 1.0)))

# name of the texture parameter -> asset, for the two ways of sampling
VOLUME_TEXTURES = {"ShapeTexture": "T_MW_CloudShape", "DetailTexture": "T_MW_CloudDetail"}
SHEET_TEXTURES = {"CoverTexture": "T_MW_CloudCover", "ShapeTexture": "T_MW_CloudShapeSheet",
                  "DetailTexture": "T_MW_CloudDetailSheet"}
# tile size, tiles along x, sheet width and height of the two sheets, for the pseudo volume fallback
SHEETS = {"T_MW_CloudShapeSheet": (128, 16, 2048, 1024), "T_MW_CloudDetailSheet": (32, 8, 256, 128)}

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary


def scalar(material, name, default, x, y, params):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    params.append({"name": name, "kind": "scalar", "default": default})
    return node


def vector(material, name, value, x, y, params):
    node = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", unreal.LinearColor(value[0], value[1], value[2], value[3]))
    params.append({"name": name, "kind": "vector", "default": list(value)})
    return node


def constant(material, value, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionConstant, x, y)
    node.set_editor_property("r", value)
    return node


def binary(material, kind, a, b, x, y, errors, links, what, a_output="", b_output=""):
    """A node with two inputs A and B. a_output and b_output are the output pins of the sources: a texture sample
    connected with the empty name gives its RGB (a float3), so the density chain always asks for "R"."""
    node = library.create_material_expression(material, kind, x, y)
    if not library.connect_material_expressions(a, a_output, node, "A"):
        errors.append(f"could not connect A of the {what}")
    if not library.connect_material_expressions(b, b_output, node, "B"):
        errors.append(f"could not connect B of the {what}")
    check_links(material, node, 2, what, errors, links)
    return node


def saturate(material, node, x, y, errors, links, what):
    out = library.create_material_expression(material, unreal.MaterialExpressionSaturate, x, y)
    if not library.connect_material_expressions(node, "", out, ""):
        errors.append(f"could not connect the input of the saturate of {what}")
    check_links(material, out, 1, f"the saturate of {what}", errors, links)
    return out


def append3(material, r, g, b, x, y, errors, links, what):
    """float3 from three floats: AppendVector has two inputs, (r, g) then (rg, b)."""
    first = library.create_material_expression(material, unreal.MaterialExpressionAppendVector, x, y)
    if not library.connect_material_expressions(r, "", first, "A"):
        errors.append(f"could not connect r of {what}")
    if not library.connect_material_expressions(g, "", first, "B"):
        errors.append(f"could not connect g of {what}")
    out = library.create_material_expression(material, unreal.MaterialExpressionAppendVector, x + 120, y)
    if not library.connect_material_expressions(first, "", out, "A"):
        errors.append(f"could not connect rg of {what}")
    if not library.connect_material_expressions(b, "", out, "B"):
        errors.append(f"could not connect b of {what}")
    return out


def check_links(material, node, expected, what, errors, links):
    """A connect with an empty pin name can return True without making a link, so the inputs are read back:
    get_inputs_for_material_expression returns null for the inputs that are not connected."""
    get_inputs = getattr(library, "get_inputs_for_material_expression", None)
    if get_inputs is None:
        return
    try:
        connected = [expression for expression in get_inputs(material, node) if expression is not None]
    except Exception as error:
        errors.append(f"could not read the inputs of {what}: {error!r}")
        return
    links.append(f"{what} <- " + ", ".join(str(expression.get_class().get_name()) for expression in connected))
    if len(connected) != expected:
        errors.append(f"{what} has {len(connected)} connected input(s), expected {expected}")


def custom(material, name, code, output, inputs, x, y, errors, links):
    """One MaterialExpressionCustom. inputs is a list of (input name, source node, source output)."""
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    try:
        node.set_editor_property("output_type", getattr(unreal.CustomMaterialOutputType, output))
        node.set_editor_property("description", name)
        pins = []
        for input_name, _source, _output in inputs:
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", input_name)
            pins.append(pin)
        node.set_editor_property("inputs", pins)
        node.set_editor_property("code", code)
    except Exception as error:
        errors.append(f"could not build the custom node {name}: {error!r}")
        return None
    for input_name, source, source_output in inputs:
        if not library.connect_material_expressions(source, source_output, node, input_name):
            errors.append(f"could not connect {input_name} of {name}")
    check_links(material, node, len(inputs), name, errors, links)
    return node


def texture_sample(material, name, asset_path, volume, x, y, errors):
    kind = unreal.MaterialExpressionTextureSampleParameterVolume if volume else unreal.MaterialExpressionTextureSampleParameter2D
    node = library.create_material_expression(material, kind, x, y)
    node.set_editor_property("parameter_name", name)
    texture = assets.load_asset(asset_path)
    if texture is None:
        errors.append(f"the texture {asset_path} of the parameter {name} is not found")
        return None
    try:
        node.set_editor_property("texture", texture)
    except Exception as error:
        errors.append(f"could not set the texture of {name}: {error!r}")
        return None
    return node


def pseudo_volume_uv(material, coord, sheet_name, errors, links, x, y):
    """Volume coordinate in 0..1 -> the uv of the tile inside the sheet, the way UVolumeTexture cuts a volume
    out of a 2D sheet: slice z sits at column z % tiles_x, row (z / tiles_x)."""
    tile, tiles_x, width, height = SHEETS[sheet_name]
    code = (f"float x = frac(Coord.x) * {tile}.0f;\n"
            f"float y = frac(Coord.y) * {tile}.0f;\n"
            f"float z = frac(Coord.z) * {tile}.0f;\n"
            f"float col = fmod(z, {tiles_x}.0f);\n"
            f"float row = floor(z / {tiles_x}.0f);\n"
            f"return float2((col * {tile}.0f + x) / {width}.0f, (row * {tile}.0f + y) / {height}.0f);")
    return custom(material, "PseudoVolumeUv_" + sheet_name, code, "CMOT_FLOAT2",
                  [("Coord", coord, "")], x, y, errors, links)


def build(errors):
    path = f"{MATERIAL_DIR}/{NAME}"
    links = []
    params = []
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        errors.append("could not create " + NAME)
        return {}

    # The blend mode comes first: setting the volume domain makes UE compile the material, and that compile
    # checks that a volume material is additive (MaterialShared.cpp: "Volume materials must use an Additive
    # blend mode"). Setting the domain first therefore logs a compile error for the permutation built with the
    # default opaque blend mode.
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_VOLUME)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE)
    material.set_editor_property("two_sided", False)
    # The usage flag the volumetric cloud shaders need; UE 5.8 deprecated the bitfield but still reflects it.
    usage = None
    for flag in ("used_with_volumetric_cloud", "bUsedWithVolumetricCloud"):
        try:
            material.set_editor_property(flag, True)
            usage = flag
            break
        except Exception as error:
            errors.append(f"could not set the usage flag {flag}: {error!r}")

    # Are the real volume textures there?
    volumes = {name: assets.does_asset_exist(f"{CLOUD_DIR}/{asset}") for name, asset in VOLUME_TEXTURES.items()}
    use_volume = all(volumes.values())

    scalars = {name: scalar(material, name, value, -1600, y, params) for y, (name, value) in enumerate(SCALARS, start=-400)}
    vectors = {name: vector(material, name, value, -1600, 400 + 100 * index, params)
               for index, (name, value) in enumerate(VECTORS)}

    world = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1600, 900)
    position = custom(material, "WorldPosKm", "return WP / 100000.0;", "CMOT_FLOAT3",
                      [("WP", world, "")], -1400, 900, errors, links)
    if position is None:
        return {}

    # cover: the weather texture sampled in km
    cover_uv = custom(material, "CoverUv", "return (P.xy + Wind.xy) / CoverScale;", "CMOT_FLOAT2",
                      [("P", position, ""), ("Wind", vectors["WindOffset"], ""),
                       ("CoverScale", scalars["CoverScaleKm"], "")], -1200, 700, errors, links)
    cover_texture = texture_sample(material, "CoverTexture", f"{CLOUD_DIR}/{SHEET_TEXTURES['CoverTexture']}",
                                   False, -1000, 700, errors)
    if cover_texture is None or cover_uv is None:
        return {}
    if not library.connect_material_expressions(cover_uv, "", cover_texture, "UVs"):
        errors.append("could not connect the cover uv to the CoverTexture coordinates (the pin is named UVs)")

    one = constant(material, 1.0, -1200, 500)
    c = binary(material, unreal.MaterialExpressionSubtract, cover_texture,
               binary(material, unreal.MaterialExpressionSubtract, one, scalars["Cover"], -1000, 500, errors, links,
                      "1 - Cover"),
               -800, 500, errors, links, "coverNoise - (1 - Cover)", "R")
    c = saturate(material, binary(material, unreal.MaterialExpressionDivide, c,
                                  constant(material, 0.25, -600, 500, ), -500, 500, errors, links, "the cover / 0.25"),
                 -400, 500, errors, links, "the cover term")

    # the altitude profile of the layer
    cloud = library.create_material_expression(material, unreal.MaterialExpressionCloudSampleAttribute, -1200, 300)
    bottom_scaled = saturate(material, binary(material, unreal.MaterialExpressionDivide, cloud,
                                             constant(material, 0.12, -1100, 400), -900, 400, errors, links,
                                             "h / 0.12", "NormAltitudeInLayer"), -800, 400, errors, links, "h / 0.12")
    top_scaled = saturate(material, binary(material, unreal.MaterialExpressionDivide,
                                          binary(material, unreal.MaterialExpressionSubtract,
                                               constant(material, 1.0, -1100, 300), cloud, -1000, 300, errors, links,
                                               "1 - h", "", "NormAltitudeInLayer"),
                                          constant(material, 0.35, -900, 300), -800, 300, errors, links,
                                          "(1 - h) / 0.35"), -700, 300, errors, links, "(1 - h) / 0.35")
    profile = binary(material, unreal.MaterialExpressionMultiply, bottom_scaled, top_scaled, -500, 300, errors, links,
                     "the altitude profile")
    conservative = binary(material, unreal.MaterialExpressionMultiply, c, profile, -300, 400, errors, links,
                          "conservative density")

    # the shape of the cloud
    shape_coord = custom(material, "ShapeCoord", "return (P + Wind) / Scale;", "CMOT_FLOAT3",
                         [("P", position, ""), ("Wind", vectors["WindOffset"], ""),
                          ("Scale", scalars["ShapeScaleKm"], "")], -1200, 100, errors, links)
    if shape_coord is None:
        return {}
    if use_volume:
        shape_texture = texture_sample(material, "ShapeTexture", f"{CLOUD_DIR}/{VOLUME_TEXTURES['ShapeTexture']}",
                                       True, -1000, 100, errors)
        shape_coord_source = shape_coord
    else:
        shape_uv = pseudo_volume_uv(material, shape_coord, SHEET_TEXTURES["ShapeTexture"], errors, links, -1000, 100)
        shape_texture = texture_sample(material, "ShapeTexture", f"{CLOUD_DIR}/{SHEET_TEXTURES['ShapeTexture']}",
                                       False, -800, 100, errors)
        shape_coord_source = shape_uv
    # The pin of a texture sample is Coordinates, shortened to UVs by GetShortenPinName.
    if shape_texture is None:
        return {}
    if shape_coord_source is not None and not library.connect_material_expressions(shape_coord_source, "", shape_texture, "UVs"):
        errors.append("could not connect the shape coordinates to the ShapeTexture sample")
    # the R output of the texture sample is the shape value
    summed = binary(material, unreal.MaterialExpressionAdd, shape_texture, conservative, -400, 100,
                    errors, links, "shape + conservative", "R")
    d = saturate(material, binary(material, unreal.MaterialExpressionDivide,
                                  binary(material, unreal.MaterialExpressionSubtract, summed,
                                       constant(material, 1.0, -300, 200), -200, 100, errors, links,
                                       "shape + conservative - 1"),
                                  constant(material, 0.35, -100, 200), 0, 100, errors, links,
                                  "(shape + conservative - 1) / 0.35"), 100, 100, errors, links, "the shape density")

    # the detail erosion
    detail_coord = custom(material, "DetailCoord", "return P / Scale;", "CMOT_FLOAT3",
                         [("P", position, ""), ("Scale", scalars["DetailScaleKm"], "")], -1200, -100, errors, links)
    if detail_coord is None:
        return {}
    if use_volume:
        detail_texture = texture_sample(material, "DetailTexture", f"{CLOUD_DIR}/{VOLUME_TEXTURES['DetailTexture']}",
                                        True, -1000, -100, errors)
        detail_coord_source = detail_coord
    else:
        detail_uv = pseudo_volume_uv(material, detail_coord, SHEET_TEXTURES["DetailTexture"], errors, links, -1000, -100)
        detail_texture = texture_sample(material, "DetailTexture", f"{CLOUD_DIR}/{SHEET_TEXTURES['DetailTexture']}",
                                        False, -800, -100, errors)
        detail_coord_source = detail_uv
    if detail_texture is None:
        return {}
    if detail_coord_source is not None and not library.connect_material_expressions(detail_coord_source, "", detail_texture, "UVs"):
        errors.append("could not connect the detail coordinates to the DetailTexture sample")
    # the R output of the texture sample is the detail value
    erosion = binary(material, unreal.MaterialExpressionMultiply,
                     binary(material, unreal.MaterialExpressionSubtract,
                            constant(material, 1.0, -400, -200), detail_texture, -300, -100, errors, links,
                            "1 - detail", "", "R"),
                     scalars["DetailErosion"], -200, -100, errors, links, "(1 - detail) * DetailErosion")
    erosion = binary(material, unreal.MaterialExpressionMultiply, erosion,
                     binary(material, unreal.MaterialExpressionSubtract,
                            constant(material, 1.0, -300, -300), d, -200, -300, errors, links, "1 - d"),
                     -100, -100, errors, links, "the erosion term")
    d = saturate(material, binary(material, unreal.MaterialExpressionSubtract, d, erosion, 100, -100, errors, links,
                                  "d - erosion"), 300, -100, errors, links, "the eroded density")

    # the outputs
    if not library.connect_material_property(vectors["AlbedoColor"], "", unreal.MaterialProperty.MP_BASE_COLOR):
        errors.append("could not connect AlbedoColor to the base color")
    extinction = binary(material, unreal.MaterialExpressionMultiply, d, scalars["Density"], 300, 200, errors, links,
                        "d * Density")
    color = append3(material, extinction, extinction, extinction, 400, 200, errors, links, "the extinction colour")
    if not library.connect_material_property(color, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR):
        errors.append("could not connect the extinction to the subsurface color")
    emissive = binary(material, unreal.MaterialExpressionMultiply, vectors["AmbientColor"], d, 300, 400, errors, links,
                      "AmbientColor * d")
    if not library.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
        errors.append("could not connect the emissive to the emissive color")

    output = library.create_material_expression(material, unreal.MaterialExpressionVolumetricAdvancedMaterialOutput,
                                               300, 600)
    advanced = {}
    if not library.connect_material_expressions(conservative, "", output, "ConservativeDensity"):
        errors.append("could not connect the conservative density to the advanced output")
    for prop, value in (("const_phase_g", 0.6), ("const_phase_g2", -0.2), ("const_phase_blend", 0.3),
                        ("multi_scattering_approximation_octave_count", 2),
                        ("const_multi_scattering_contribution", 0.5), ("const_multi_scattering_occlusion", 0.5),
                        ("const_multi_scattering_eccentricity", 0.5), ("ground_contribution", False),
                        ("gray_scale_material", False), ("ray_march_volume_shadow", True),
                        ("per_sample_phase_evaluation", False)):
        try:
            output.set_editor_property(prop, value)
        except Exception as error:
            errors.append(f"could not set {prop} of the advanced output: {error!r}")
        try:
            advanced[prop] = output.get_editor_property(prop)
        except Exception:
            advanced[prop] = None

    compile_errors = list(library.recompile_material(material) or [])
    for error in compile_errors:
        errors.append(f"{NAME} does not compile: {error}")
    if not assets.save_asset(path):
        errors.append("could not save " + path)

    return {
        "path": path,
        "domain": str(material.get_editor_property("material_domain")),
        "blend_mode": str(material.get_editor_property("blend_mode")),
        "shading_model": str(material.get_editor_property("shading_model")),
        "two_sided": bool(material.get_editor_property("two_sided")),
        "usage_flag": usage,
        "used_with_volumetric_cloud": bool(material.get_editor_property("used_with_volumetric_cloud")) if usage else None,
        "volume_textures": use_volume,
        "texture_parameters": {name: ("volume" if name in ("ShapeTexture", "DetailTexture") and use_volume else "2d")
                               for name in ("CoverTexture", "ShapeTexture", "DetailTexture")},
        "advanced_output": {key: str(value) for key, value in advanced.items()},
        "parameters": params,
        "expressions": library.get_num_material_expressions(material),
        "compile_errors": compile_errors,
        "links": links,
    }


def main():
    errors = []
    try:
        material = build(errors)
    except Exception as error:  # the report must be written whatever happens
        errors.append(repr(error))
        material = {}
    report = {"errors": errors, "material": material}
    paths = [os.environ.get("MW_REPORT"),
             (REPO / "runtime" / "cache" / "reports" / "cloud_material.json").as_posix()]
    written = set()
    for path in paths:
        if not path or path in written:
            continue
        written.add(path)
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=1)


main()
