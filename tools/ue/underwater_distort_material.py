"""Creates /Game/World/Materials/M_MW_UnderwaterDistort: the light distortion of the underwater view
(runtime step 37 W5, design 2026-11-12 section 5 "underwater view: colour, fog and a light distortion").

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/underwater_distort_material.py

The material is a post process blendable: World/MwWeatherEffects.cpp (exterior) and
World/MwInteriorEnvironment.cpp (interiors) put it on a post process volume with weight 1 while the camera is
below the water and 0 above it, so nothing of it runs on a normal frame.

What it does: it reads the picture of the post process pass (PostProcessInput0) at a UV that is the pixel's own UV
pushed sideways by a slow field of sines - the light that comes through the surface is not in a straight line, so
the image under water shimmers. The offset is

    dx = Strength * sin(UV.y * Freq + Time * Speed)
    dy = Strength * cos(UV.x * Freq * 0.8 + Time * Speed * 1.3)

Strength 0.003 is three thousandths of the screen: at 2560x1440 about 8 pixels, small enough that the frame does not
blur into a smear and large enough to be seen on the edge of an object under water.

Parameters (World/MwWaterLook.cpp does not write them; they are the look of the effect):
  Strength  scalar, the size of the shift in screen UV (0 = no distortion)
  Freq      scalar, the spatial frequency of the field, cycles per screen UV
  Speed     scalar, how fast the field moves, radians per second
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_UnderwaterDistort"

STRENGTH = 0.003
FREQ = 40.0
SPEED = 1.5

# runtime step 37 W5c: where in the post process pass the blendable is applied. The warp must be mixed into the
# scene colour before the tonemapper, otherwise the material writes into the tonemapped picture and the plugin's
# underwater fog of the water body is multiplied over it. UE 5.8 exposes the enum as BlendableLocation with the
# entries of EBlendableLocation; the candidates are tried in this order and the one that exists is the one we set
# (the name we set is in the report, blendable_location is the read back from the asset).
BLENDABLE_CANDIDATES = [
    "BL_SCENE_COLOR_BEFORE_DOF",
    "BL_SCENE_COLOR_BEFORE_TONEMAPPING",
    "BL_BEFORE_TONEMAPPING",
    "BL_SCENE_COLOR_BEFORE_BLOOM",
    "BL_BL_SCENE_COLOR_BEFORE_DOF",
]

CREATED = []

WARP_CODE = """
// The pixel's own UV, pushed sideways by a slow field: the light under the surface is bent, so the picture
// under water shimmers. Both components move at a different rate so the pattern does not repeat as a grid.
float2 p = UV;
float a = p.y * Freq + Time * Speed;
float b = p.x * Freq * 0.8 + Time * Speed * 1.3;
return float2(p.x + Strength * sin(a), p.y + Strength * cos(b));
"""


def scalar(material, name, default, x, y):
    node = unreal.MaterialEditingLibrary.create_material_expression(
        material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    CREATED.append(name)
    return node


def set_blendable_location(material, report):
    """runtime step 37 W5c: the blendable location of the post process material.

    UE 5.8 keeps the location on the material itself (UMaterial.BlendableLocation / BlendableLocationOverride with
    bOverrideBlendableLocation). Whatever the enum of this engine version calls it, the name we set is written to
    the report, so the run can be compared with the read back.
    """
    enum = None
    for enum_name in ("BlendableLocation", "EBlendableLocation"):
        enum = getattr(unreal, enum_name, None)
        if enum is not None:
            report["blendable_location_enum"] = enum_name
            break
    if enum is None:
        report["blendable_location"] = "no BlendableLocation enum in this engine"
        return
    entries = {name: getattr(enum, name) for name in dir(enum) if name.startswith("BL_")}
    report["blendable_location_entries"] = sorted(entries)
    chosen = None
    for name in BLENDABLE_CANDIDATES:
        if name in entries:
            chosen = entries[name]
            break
    if chosen is None:
        report["blendable_location"] = "no candidate in EBlendableLocation"
        return
    for prop in ("blendable_location", "blendable_location_override"):
        try:
            material.set_editor_property(prop, chosen)
            report["blendable_location"] = str(chosen)
            report["blendable_location_property"] = prop
            if prop == "blendable_location_override":
                try:
                    material.set_editor_property("b_override_blendable_location", True)
                except Exception as error:
                    report["blendable_override_note"] = f"b_override_blendable_location: {error!r}"
            return
        except Exception as error:
            report.setdefault("blendable_location_attempts", []).append(f"{prop}: {error!r}")
    report["blendable_location"] = "could not set the blendable location"


def read_back(material):
    """The parameters and the flags of the material, read from the asset."""
    lib = unreal.MaterialEditingLibrary
    out = {"class": material.get_class().get_name()}
    for prop in ("blend_mode", "material_domain", "shading_model", "blendable_location", "blendable_priority"):
        try:
            out[prop] = str(material.get_editor_property(prop))
        except Exception as error:
            out[prop] = repr(error)
    scalars = {}
    for name in lib.get_scalar_parameter_names(material) or []:
        scalars[str(name)] = lib.get_material_default_scalar_parameter_value(material, str(name))
    out["scalars"] = scalars
    return out


def main():
    assets = unreal.EditorAssetLibrary
    lib = unreal.MaterialEditingLibrary
    report = {"errors": [], "material": None}

    full_path = f"{MATERIAL_DIR}/{NAME}"
    if assets.does_asset_exist(full_path):
        assets.delete_asset(full_path)

    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        report["errors"].append("could not create " + full_path)
        with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=1)
        raise SystemExit(1)

    # The post process domain: UE 5.8 has no "PostProcess" blend mode any more, the domain of the material is
    # what makes it a blendable of the post process pass.
    try:
        material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_POST_PROCESS)
    except Exception as error:
        report["blend_mode_note"] = f"UE 5.8 BlendMode has no post process entry ({error!r}); the domain carries it"
    try:
        material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    except Exception as error:
        report["errors"].append(f"material_domain: {error!r}")

    strength = scalar(material, "Strength", STRENGTH, -1200, -200)
    freq = scalar(material, "Freq", FREQ, -1200, 0)
    speed = scalar(material, "Speed", SPEED, -1200, 200)
    uv = lib.create_material_expression(material, unreal.MaterialExpressionTextureCoordinate, -1200, 400)
    time = lib.create_material_expression(material, unreal.MaterialExpressionTime, -1200, 600)

    warp = lib.create_material_expression(material, unreal.MaterialExpressionCustom, -700, 200)
    warp.set_editor_property("description", "UnderwaterWarp")
    output_type = getattr(unreal.CustomMaterialOutputType, "CMOT_FLOAT2", None)
    if output_type is None:
        report["errors"].append("no CMOT_FLOAT2 output type")
    else:
        warp.set_editor_property("output_type", output_type)
        pins = []
        for input_name in ("UV", "Time", "Strength", "Freq", "Speed"):
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", input_name)
            pins.append(pin)
        warp.set_editor_property("code", WARP_CODE)
        warp.set_editor_property("inputs", pins)
        for input_name, source in (("UV", uv), ("Time", time), ("Strength", strength), ("Freq", freq), ("Speed", speed)):
            if not lib.connect_material_expressions(source, "", warp, input_name):
                report["errors"].append(f"could not connect {input_name} of UnderwaterWarp")

    texture = lib.create_material_expression(material, unreal.MaterialExpressionSceneTexture, -200, 200)
    try:
        texture.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
        report["scene_texture_id"] = str(texture.get_editor_property("scene_texture_id"))
    except Exception as error:
        report["errors"].append(f"scene_texture_id: {error!r}")
    try:
        # Filtered lookup: a nearest texel read would make the shimmer step in whole pixels.
        texture.set_editor_property("b_filtered", True)
    except Exception as error:
        report["filtered_note"] = f"not set: {error!r}"
    connected = False
    for input_name in ("Coordinates", "UV Coordinates", ""):
        if lib.connect_material_expressions(warp, "", texture, input_name):
            connected = True
            report["scene_texture_input"] = input_name
            break
    if not connected:
        report["errors"].append("could not connect the UV of the scene texture node")
    try:
        report["scene_texture_connected_inputs"] = [str(one.get_editor_property("name"))
            for one in lib.get_inputs_for_material_expression(material, texture)]
    except Exception as error:
        report["scene_texture_connected_inputs"] = repr(error)

    # runtime step 37 W5c: a post process blendable takes its result from Emissive Color, not from Base Color.
    # Base Color of a post process material is never read by the post process pass, so the warped picture of the
    # SceneTexture node was thrown away and the blendable wrote 0: every frame with the distortion at weight 1
    # showed only the flat fog of the plugin's underwater look (W0 under_canal and W5b f02/f05/f08 are dark, the
    # interior frame is pure 0,0,0). Connecting the warp output to MP_EMISSIVE_COLOR makes the shimmer reach the
    # screen and the underwater fog paint over the picture instead of over black.
    if not lib.connect_material_property(texture, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
        report["errors"].append("could not connect the material output to Emissive Color")
    report["output_property"] = "MP_EMISSIVE_COLOR"
    set_blendable_location(material, report)
    for prop_name, prop in ("MP_BASE_COLOR", unreal.MaterialProperty.MP_BASE_COLOR), ("MP_EMISSIVE_COLOR", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
        node = lib.get_material_property_input_node(material, prop)
        report[f"connected_to_{prop_name}"] = (node.get_class().get_name() if node else None)

    compile_errors = [str(one) for one in (lib.recompile_material(material) or [])]
    report["compile_errors"] = compile_errors
    if compile_errors:
        report["errors"].append(f"{NAME} does not compile: {compile_errors}")

    assets.save_asset(full_path)
    reloaded = assets.load_asset(full_path)
    report["material"] = read_back(reloaded or material)
    report["created_parameters"] = sorted(set(CREATED))

    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as handle:
        json.dump(report, handle, indent=1)
    print(json.dumps(report, indent=1))
    if report["errors"]:
        raise SystemExit(1)


main()
