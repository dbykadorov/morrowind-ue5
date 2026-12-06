"""Creates /Game/World/Materials/M_MW_Opaque_Pbr and M_MW_Masked_Pbr: the parents of the remaster surfaces (runtime
step 33). Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/pbr_material.py

Each is a copy of the classic parent (M_MW_Opaque, M_MW_Masked: colour = BaseTexture.rgb * lerp(1, vertex colour,
UseVertexColor), roughness 0.85, specular 0.2, the mask from BaseTexture.a) with:
  NormalTexture   a linear BGRA8 normal map the game builds (Data/MwNormalMap) or DeepBump made:
                  rgb = (X, Y, Z) * 0.5 + 0.5 with +Y to the top of the image (OpenGL, as OpenMW and DeepBump);
                  the material flips Y for the DirectX tangent space of UE
  NormalStrength  1, scales X and Y of the normal before it is normalised again
  RoughBase       0.75, RoughRange 0.15: roughness = clamp(RoughBase + RoughRange * (low - lum) * 4, 0.05, 1), where
                  lum is the luminance of BaseTexture and low that of BaseTexture sampled 5 mips lower: dark gaps are
                  rougher, bright raised parts smoother
  Specular        0.35
Metallic stays 0. The classic parents are not changed.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
PAIRS = (("M_MW_Opaque", "M_MW_Opaque_Pbr"), ("M_MW_Masked", "M_MW_Masked_Pbr"))
LINEAR_TEXTURES = ("/Engine/EngineMaterials/BaseFlattenLinearColor", "/Engine/EngineMaterials/DefaultWhiteGrid")
MIP_PIN_NAMES = ("MipBias", "Mip Bias", "MipValue", "Bias")
LOW_MIP_BIAS = 5.0

library = unreal.MaterialEditingLibrary


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def check_links(material, node, expected, what, errors, links):
    """A connect call can report success without a real link: the inputs are read back (see particle_material)."""
    try:
        connected = [e for e in library.get_inputs_for_material_expression(material, node) if e is not None]
    except Exception as error:
        errors.append(f"could not read the inputs of {what}: {error!r}")
        return
    links.append(f"{what} <- " + ", ".join(str(e.get_class().get_name()) for e in connected))
    if len(connected) != expected:
        errors.append(f"{what} has {len(connected)} connected input(s), expected {expected}")


def hlsl(material, name, code, output, inputs, x, y, errors, links):
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("output_type", getattr(unreal.CustomMaterialOutputType, output))
    node.set_editor_property("description", name)
    pins = []
    for input_name, _source, _output in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", input_name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    node.set_editor_property("code", code)
    for input_name, source, source_output in inputs:
        if not library.connect_material_expressions(source, source_output, node, input_name):
            errors.append(f"could not connect {input_name} of {name}")
    check_links(material, node, len(inputs), name, errors, links)
    return node


def linear_sampler(node, errors):
    enum = getattr(unreal, "MaterialSamplerType", None)
    for name in ("SAMPLERTYPE_LINEAR_COLOR", "SAMPLERTYPE_LinearColor"):
        value = getattr(enum, name, None) if enum is not None else None
        if value is None:
            continue
        try:
            node.set_editor_property("sampler_type", value)
            return name
        except Exception as error:
            errors.append(f"sampler type {name}: {error!r}")
    errors.append("could not set the linear sampler of NormalTexture")
    return ""


def default_linear_texture(node, errors):
    for path in LINEAR_TEXTURES:
        texture = unreal.EditorAssetLibrary.load_asset(path)
        if texture is None:
            continue
        try:
            node.set_editor_property("texture", texture)
            return path
        except Exception as error:
            errors.append(f"default texture {path}: {error!r}")
    errors.append("NormalTexture has no default texture")
    return ""


def build(errors, source, name):
    assets = unreal.EditorAssetLibrary
    links = []
    path = f"{MATERIAL_DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    material = assets.duplicate_asset(f"{MATERIAL_DIR}/{source}", path)
    if material is None:
        errors.append(f"could not duplicate {source} to {name}")
        return {}

    multiply = library.get_material_property_input_node(material, unreal.MaterialProperty.MP_BASE_COLOR)
    base = None
    for node in library.get_inputs_for_material_expression(material, multiply):
        if node is not None and node.get_class().get_name() == "MaterialExpressionTextureSampleParameter2D":
            base = node
    if base is None:
        errors.append(f"{name}: BaseTexture not found behind the base colour")
        return {}

    # The low mip of the colour: a second sample of the same parameter with a mip bias.
    low = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -1200, 500)
    low.set_editor_property("parameter_name", "BaseTexture")
    low.set_editor_property("texture", base.get_editor_property("texture"))
    low.set_editor_property("mip_value_mode", unreal.TextureMipValueMode.TMVM_MIP_BIAS)
    bias = library.create_material_expression(material, unreal.MaterialExpressionConstant, -1400, 600)
    bias.set_editor_property("r", LOW_MIP_BIAS)
    mip_pin = ""
    for pin in MIP_PIN_NAMES:
        if library.connect_material_expressions(bias, "", low, pin):
            mip_pin = pin
            break
    if not mip_pin:
        errors.append(f"{name}: could not connect the mip bias of the low sample")

    rough_base = scalar(material, "RoughBase", 0.75, -1200, 700)
    rough_range = scalar(material, "RoughRange", 0.15, -1200, 800)
    rough = hlsl(material, "Roughness",
                 "float3 W = float3(0.2126, 0.7152, 0.0722);\n"
                 "return clamp(RoughBase + RoughRange * (dot(Low, W) - dot(Base, W)) * 4.0, 0.05, 1.0);",
                 "CMOT_FLOAT1",
                 [("Base", base, "RGB"), ("Low", low, "RGB"), ("RoughBase", rough_base, ""),
                  ("RoughRange", rough_range, "")], -800, 500, errors, links)
    if not library.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS):
        errors.append(f"{name}: could not connect the roughness")

    normal_tex = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -1200, 1000)
    normal_tex.set_editor_property("parameter_name", "NormalTexture")
    sampler = linear_sampler(normal_tex, errors)
    default = default_linear_texture(normal_tex, errors)
    strength = scalar(material, "NormalStrength", 1.0, -1200, 1200)
    normal = hlsl(material, "Normal",
                  "float2 XY = (N.rg * 2.0 - 1.0) * Strength;\n"
                  "XY.y = -XY.y;\n"
                  "return normalize(float3(XY, sqrt(saturate(1.0 - dot(XY, XY))) + 1e-4));",
                  "CMOT_FLOAT3", [("N", normal_tex, "RGB"), ("Strength", strength, "")], -800, 1000, errors, links)
    if not library.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL):
        errors.append(f"{name}: could not connect the normal")

    specular = scalar(material, "Specular", 0.35, -800, 800)
    if not library.connect_material_property(specular, "", unreal.MaterialProperty.MP_SPECULAR):
        errors.append(f"{name}: could not connect the specular")

    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{name} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    return {"path": path, "mip_pin": mip_pin, "sampler": sampler, "default_normal": default,
            "expressions": library.get_num_material_expressions(material), "links": links,
            "blend_mode": str(material.get_editor_property("blend_mode"))}


def main():
    errors = []
    made = []
    try:
        for source, name in PAIRS:
            made.append(build(errors, source, name))
    except Exception as error:  # the report must be written whatever happens
        errors.append(repr(error))
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "materials": made}, report, indent=1)


main()
