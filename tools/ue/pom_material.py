"""Creates /Game/World/Materials/M_MW_Opaque_Pom: the remaster parent of stone, masonry, pavement and ground with
parallax occlusion mapping (runtime step 34, M4b). Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/pom_material.py

A copy of M_MW_Opaque_Pbr (tools/ue/pbr_material.py) whose texture samples (BaseTexture, its low mip, NormalTexture)
take their UV from a Custom node that marches the view ray through a height map:
  HeightTexture   texture object, a linear one channel map (BC4 of <cache>/materials/ph): 1 high, 0 low (joints)
  HeightScale     3, the depth of the relief in cm of the world: the shader turns it into UV units by the ratio of the
                  screen derivatives of the UV and of the world position, so a ground texture spread over metres and a
                  wall texture over centimetres get the same depth (a depth in UV units gave 30 cm on the ground)
  FadeStart       1200 cm, FadeEnd 2000 cm: the relief fades out with the depth of the pixel, none beyond FadeEnd
The march takes 8 steps when the view is square to the surface and up to 32 at grazing angles, then refines between
the last two steps linearly. The view vector is the camera vector in tangent space; the sign of its Y is set by
VSign (default 1: UE's tangent Y runs along +V, the DirectX convention the normal of pbr_material.py is turned to;
the game sets it from mw.gfx.height_vsign).
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
SOURCE = "M_MW_Opaque_Pbr"
NAME = "M_MW_Opaque_Pom"
HEIGHT_DEFAULTS = ("/Engine/EngineMaterials/DefaultWhiteGrid", "/Engine/EngineMaterials/BaseFlattenLinearColor")

library = unreal.MaterialEditingLibrary

POM_CODE = """
float2 dx = ddx(UV);
float2 dy = ddy(UV);
// UV units per cm of the surface, from the screen derivatives: the depth in cm becomes a depth in UV.
float uvPerCm = (length(dx) + length(dy)) / max(length(ddx(World)) + length(ddy(World)), 1e-4);
float fade = saturate((FadeEnd - Depth) / max(FadeEnd - FadeStart, 1.0));
if (fade <= 0.0 || Scale <= 0.0)
{
    return UV;
}
float3 V = normalize(View);
V.y *= VSign;
float steps = lerp(32.0, 8.0, saturate(V.z));
float layer = 1.0 / steps;
float2 delta = V.xy / max(V.z, 0.2) * (Scale * uvPerCm * fade) * layer;
float2 uv = UV;
float depth = 0.0;
float below = 1.0 - Tex.SampleGrad(TexSampler, uv, dx, dy).r;
[loop] for (int i = 0; i < 32; ++i)
{
    if (i >= steps || depth >= below)
    {
        break;
    }
    uv -= delta;
    depth += layer;
    below = 1.0 - Tex.SampleGrad(TexSampler, uv, dx, dy).r;
}
float2 prev = uv + delta;
float after = below - depth;
float before = (1.0 - Tex.SampleGrad(TexSampler, prev, dx, dy).r) - (depth - layer);
float w = after / min(after - before, -1e-5);
return lerp(uv, prev, saturate(w));
"""


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def inputs_of(material, node):
    return [e for e in library.get_inputs_for_material_expression(material, node) if e is not None]


def samplers(material):
    """The texture samples of the parent graph: BaseTexture (twice) and NormalTexture."""
    found = []
    for prop in (unreal.MaterialProperty.MP_BASE_COLOR, unreal.MaterialProperty.MP_ROUGHNESS, unreal.MaterialProperty.MP_NORMAL,
                 unreal.MaterialProperty.MP_OPACITY_MASK):
        root = library.get_material_property_input_node(material, prop)
        stack = [root] if root is not None else []
        seen = set()
        while stack:
            node = stack.pop()
            key = node.get_name()
            if key in seen:
                continue
            seen.add(key)
            if node.get_class().get_name() == "MaterialExpressionTextureSampleParameter2D" and node not in found:
                found.append(node)
            stack.extend(inputs_of(material, node))
    return found


def build(errors):
    assets = unreal.EditorAssetLibrary
    path = f"{MATERIAL_DIR}/{NAME}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = assets.duplicate_asset(f"{MATERIAL_DIR}/{SOURCE}", path)
    if material is None:
        errors.append(f"could not duplicate {SOURCE}")
        return {}

    height = library.create_material_expression(material, unreal.MaterialExpressionTextureObjectParameter, -2200, 300)
    height.set_editor_property("parameter_name", "HeightTexture")
    for default in HEIGHT_DEFAULTS:
        texture = assets.load_asset(default)
        if texture is not None:
            height.set_editor_property("texture", texture)
            break
    uv = library.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -2200, 100)
    camera = library.create_material_expression(material, unreal.MaterialExpressionCameraVectorWS, -2400, 500)
    to_tangent = library.create_material_expression(material, unreal.MaterialExpressionTransform, -2200, 500)
    to_tangent.set_editor_property("transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    to_tangent.set_editor_property("transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    if not library.connect_material_expressions(camera, "", to_tangent, ""):
        errors.append("could not connect the camera vector to the transform")
    depth = library.create_material_expression(material, unreal.MaterialExpressionPixelDepth, -2200, 700)
    world = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -2400, 700)
    scale = scalar(material, "HeightScale", 3.0, -2200, 800)
    fade_start = scalar(material, "FadeStart", 1200.0, -2200, 900)
    fade_end = scalar(material, "FadeEnd", 2000.0, -2200, 1000)
    vsign = scalar(material, "VSign", 1.0, -2200, 1100)

    pom = library.create_material_expression(material, unreal.MaterialExpressionCustom, -1800, 500)
    pom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT2)
    pom.set_editor_property("description", "ParallaxUV")
    names = ("UV", "Tex", "View", "Depth", "Scale", "FadeStart", "FadeEnd", "VSign", "World")
    sources = (uv, height, to_tangent, depth, scale, fade_start, fade_end, vsign, world)
    pins = []
    for name in names:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    pom.set_editor_property("inputs", pins)
    pom.set_editor_property("code", POM_CODE)
    for name, source in zip(names, sources):
        if not library.connect_material_expressions(source, "", pom, name):
            errors.append(f"could not connect {name} of ParallaxUV")
    connected = inputs_of(material, pom)
    if len(connected) != len(names):
        errors.append(f"ParallaxUV has {len(connected)} connected inputs, expected {len(names)}")

    wired = []
    for sample in samplers(material):
        if library.connect_material_expressions(pom, "", sample, "UVs"):
            wired.append(str(sample.get_editor_property("parameter_name")))
        else:
            errors.append(f"could not connect the parallax UV to {sample.get_editor_property('parameter_name')}")
    if sorted(wired) != ["BaseTexture", "BaseTexture", "NormalTexture"]:
        errors.append(f"parallax UV wired to {wired}, expected BaseTexture twice and NormalTexture")

    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{NAME} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    return {"path": path, "wired": wired, "expressions": library.get_num_material_expressions(material)}


def main():
    errors = []
    made = {}
    try:
        made = build(errors)
    except Exception as error:  # the report must be written whatever happens
        errors.append(repr(error))
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "material": made}, report, indent=1)


main()
