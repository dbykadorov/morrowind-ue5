"""Creates /Game/World/Materials/M_MW_Sky: the one material of the sky (runtime step 11).

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/sky_material.py

Unlit, translucent, two sided, no fog. M_MW_SkyCloudFog is the same with fogging and cloud fogging on (runtime step 32):
the remaster puts it on the sun, the moons and the stars while the volumetric clouds are on, so that the clouds cover
them. The game sets the parameters on dynamic instances (World/MwSky.cpp):
  emissive = Color * lerp(1, BaseTexture.rgb, UseTexture) + AddColor
  opacity  = Opacity * lerp(1, vertex alpha, UseVertexAlpha) * lerp(1, BaseTexture.a, UseTextureAlpha)
             * lerp(1, MaskTexture.a, UseMaskAlpha)
BaseTexture is sampled at UV + (0, ScrollV) (clouds scroll), MaskTexture at UV.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_Sky"
CLOUD_FOG_NAME = "M_MW_SkyCloudFog"
library = unreal.MaterialEditingLibrary


def scalar(material, name, default, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -1400, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def vector(material, name, value, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -1400, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", unreal.LinearColor(value, value, value, 1.0))
    return node


def one(material, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionConstant, -900, y)
    node.set_editor_property("r", 1.0)
    return node


def lerp_from_one(material, value, output, switch, y):
    """lerp(1, value, switch)."""
    node = library.create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, -650, y)
    library.connect_material_expressions(one(material, y - 40), "", node, "A")
    library.connect_material_expressions(value, output, node, "B")
    library.connect_material_expressions(switch, "", node, "Alpha")
    return node


def multiply(material, a, b, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
    library.connect_material_expressions(a, "", node, "A")
    library.connect_material_expressions(b, "", node, "B")
    return node


def build(errors, name=NAME, cloud_fog=False):
    assets = unreal.EditorAssetLibrary
    path = f"{MATERIAL_DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(name, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        errors.append("could not create the material")
        return {}
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    # "Apply Fogging" off: the sky is beyond the fog; the horizon fades by vertex alpha instead.
    material.set_editor_property("use_translucency_vertex_fog", cloud_fog)
    if cloud_fog:
        # The clouds are composed before translucency; with cloud fogging the translucent sky behind them is covered.
        material.set_editor_property("apply_cloud_fogging", True)
        material.set_editor_property("compute_fog_per_pixel", True)

    scroll = scalar(material, "ScrollV", 0.0, -400)
    coords = library.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -1400, -520)
    zero = library.create_material_expression(material, unreal.MaterialExpressionConstant, -1400, -300)
    zero.set_editor_property("r", 0.0)
    offset = library.create_material_expression(material, unreal.MaterialExpressionAppendVector, -1200, -380)
    library.connect_material_expressions(zero, "", offset, "A")
    library.connect_material_expressions(scroll, "", offset, "B")
    scrolled = library.create_material_expression(material, unreal.MaterialExpressionAdd, -1050, -480)
    library.connect_material_expressions(coords, "", scrolled, "A")
    library.connect_material_expressions(offset, "", scrolled, "B")

    base = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -500)
    base.set_editor_property("parameter_name", "BaseTexture")
    library.connect_material_expressions(scrolled, "", base, "UVs")
    mask = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, 700)
    mask.set_editor_property("parameter_name", "MaskTexture")
    vertex = library.create_material_expression(material, unreal.MaterialExpressionVertexColor, -900, 400)

    color = vector(material, "Color", 1.0, -150)
    add_color = vector(material, "AddColor", 0.0, 50)
    opacity = scalar(material, "Opacity", 1.0, 250)
    use_texture = scalar(material, "UseTexture", 0.0, -250)
    use_vertex_alpha = scalar(material, "UseVertexAlpha", 0.0, 350)
    use_texture_alpha = scalar(material, "UseTextureAlpha", 0.0, 450)
    use_mask_alpha = scalar(material, "UseMaskAlpha", 0.0, 550)

    textured = lerp_from_one(material, base, "RGB", use_texture, -300)
    lit = multiply(material, color, textured, -400, -150)
    emissive = library.create_material_expression(material, unreal.MaterialExpressionAdd, -200, -100)
    library.connect_material_expressions(lit, "", emissive, "A")
    library.connect_material_expressions(add_color, "", emissive, "B")
    library.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    alpha = multiply(material, opacity, lerp_from_one(material, vertex, "A", use_vertex_alpha, 350), -400, 300)
    alpha = multiply(material, alpha, lerp_from_one(material, base, "A", use_texture_alpha, 480), -250, 380)
    alpha = multiply(material, alpha, lerp_from_one(material, mask, "A", use_mask_alpha, 620), -100, 460)
    library.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)

    library.recompile_material(material)
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    return {
        "path": path,
        "blend_mode": str(material.get_editor_property("blend_mode")),
        "shading_model": str(material.get_editor_property("shading_model")),
        "fog": bool(material.get_editor_property("use_translucency_vertex_fog")),
        "cloud_fog": bool(material.get_editor_property("apply_cloud_fogging")),
        "expressions": library.get_num_material_expressions(material),
    }


def main():
    errors = []
    try:
        made = [build(errors), build(errors, CLOUD_FOG_NAME, True)]
    except Exception as error:  # the report must be written whatever happens
        made = {}
        errors.append(repr(error))
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "material": made}, report, indent=1)


main()
