"""Creates /Game/World/Materials/M_MW_SkyDome: the opaque sky of the remaster (runtime step 32 portion 0).

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/sky_dome_material.py

The volumetric clouds are composed before translucency, so the translucent atmosphere dome of M_MW_Sky lies over them. With
the clouds on, World/MwSky.cpp draws the same dome mesh with this material instead, far beyond the clouds:
  emissive = lerp(HorizonColor, Color, vertex alpha)
The vertex alpha of the dome is the fade to the horizon, which M_MW_Sky gets from the fog behind it.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_SkyDome"
library = unreal.MaterialEditingLibrary


def vector(material, name, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -800, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    return node


def build():
    assets = unreal.EditorAssetLibrary
    path = f"{MATERIAL_DIR}/{NAME}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("is_sky", True)

    vertex = library.create_material_expression(material, unreal.MaterialExpressionVertexColor, -800, 200)
    blend = library.create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, -400, 0)
    library.connect_material_expressions(vector(material, "HorizonColor", -200), "", blend, "A")
    library.connect_material_expressions(vector(material, "Color", 0), "", blend, "B")
    library.connect_material_expressions(vertex, "A", blend, "Alpha")
    library.connect_material_property(blend, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    library.recompile_material(material)
    assets.save_asset(path)
    return {"path": path, "is_sky": material.get_editor_property("is_sky")}


def main():
    report = build()
    out = os.environ.get("MW_REPORT", "")
    if out:
        with open(out, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
    unreal.log(f"sky_dome_material {report}")


main()
