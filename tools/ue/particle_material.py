"""Creates /Game/World/Materials/M_MW_Particle, M_MW_ParticleAdd and M_MW_Rain: the materials of the particle quads
(runtime step 31 portion 1b, the soft particles and the mip bias of the remaster in portion 3a, the rain occlusion of
portion 3c).

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/particle_material.py

Unlit, two sided, used on instanced static meshes. The game sets four floats of per instance custom data
(World/MwParticles.cpp): 0..3 = colour r, g, b and alpha.
  emissive = BaseTexture.rgb * colour
  opacity  = (BaseTexture.a * alpha) faded over SoftCm of scene depth by MaterialExpressionDepthFade
Two scalar parameters come from World/MwGfx.cpp through UMwParticleComponent::SetSoftness and
UMwRainComponent::SetSoftness:
  MipBias  0 by default, added to the mip level of BaseTexture (TMVM_MIP_BIAS): it smooths the dithered alpha of
           the ash of a storm, which is what the mip bias of the remaster is for
  SoftCm   0.01 by default, the depth over which a particle fades; the game never sends 0, the clamp of the
           component is 0.01, so a particle is never invisible by accident
M_MW_Particle blends translucent (the NiAlphaProperty destination blend is not ONE), M_MW_ParticleAdd is
additive (destination blend ONE, OpenMW nifloader.cpp getBlendMode).
M_MW_Rain is the material of the drops of the rain (portion 3c): translucent, and with occlusion=True the opacity that
reaches the depth fade is
  opacity * (1 - OcclusionOn * saturate((OcclusionTopZ - OcclusionMap.r - WorldZ) / 16))
The picture is the top down depth of the scene around the camera, taken by World/MwRainOcclusion.cpp; the game sets
OcclusionOn 1, OcclusionTopZ the z of the capture, OcclusionExtentCm its half side, OcclusionCenter its xy and
OcclusionMap the render target. Classic leaves OcclusionOn at its default 0, so the drops fall through the roofs.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAMES = ("M_MW_Particle", "M_MW_ParticleAdd", "M_MW_Rain")
# The default texture of the OcclusionMap parameter: a linear texture of the engine, so that the sampler type of the
# parameter matches the linear render target the game sets at runtime. Tried in this order; the first one that the
# editor accepts is the one the report names.
OCCLUSION_TEXTURES = ("/Engine/EngineMaterials/DefaultWhiteGrid", "/Engine/EngineMaterials/BaseFlattenLinearColor")
# The pins of the mip value of a texture sample, in the order the editor spells them. UE 5.8 shortens the pin name
# of the mip bias of a TMVM_MIP_BIAS sample (UMaterialGraphNode::GetShortenPinName), so "Bias" is the one that
# ConnectMaterialExpressions matches.
MIP_PIN_NAMES = ("MipBias", "Mip Bias", "MipValue", "Bias")


def texture(material, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    node.set_editor_property("parameter_name", "BaseTexture")
    return node


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def custom(material, index, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionPerInstanceCustomData, x, y)
    for name in ("index", "custom_data_index", "data_index"):
        try:
            node.set_editor_property(name, index)
            break
        except Exception:
            continue
    return node


def multiply(material, a, b, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
    library.connect_material_expressions(a, "", node, "A")
    library.connect_material_expressions(b, "", node, "B")
    return node


def multiply_out(material, a, a_output, b, x, y):
    """a[a_output] * b, where a is a texture sample."""
    node = library.create_material_expression(material, unreal.MaterialExpressionMultiply, x, y)
    library.connect_material_expressions(a, a_output, node, "A")
    library.connect_material_expressions(b, "", node, "B")
    return node


def mip_pin_names(material, base, errors):
    """The names to try for the mip pin of the texture sample. get_inputs_for_material_expression exists in this
    build but returns the nodes feeding the node, not the pin names, so the names of the material editor are added
    in any case."""
    get_inputs = getattr(library, "get_inputs_for_material_expression", None)
    if get_inputs is not None:
        try:
            names = [str(name) for name in get_inputs(material, base)
                     if name and str(name) not in ("", "None") and "<" not in str(name)]
            if names:
                return names + list(MIP_PIN_NAMES)
        except Exception as error:
            errors.append(f"get_inputs_for_material_expression: {error!r}")
    return list(MIP_PIN_NAMES)


def connect_mip_bias(material, base, errors):
    """BaseTexture samples with TMVM_MIP_BIAS and the MipBias parameter on its mip pin. Returns the pin used."""
    mip = scalar(material, "MipBias", 0.0, -1200, 300)
    try:
        base.set_editor_property("mip_value_mode", unreal.TextureMipValueMode.TMVM_MIP_BIAS)
    except Exception as error:
        errors.append(f"could not set the mip value mode of BaseTexture: {error!r}")
        return ""
    for pin in mip_pin_names(material, base, errors):
        if library.connect_material_expressions(mip, "", base, pin):
            return pin
    errors.append("could not connect MipBias to the mip pin of BaseTexture (tried " + ", ".join(MIP_PIN_NAMES) + ")")
    return ""


def check_links(material, node, expected, what, errors, links):
    """A connect call with the empty pin name can return True without making a real link, so the inputs of the node
    are read back after the connections: get_inputs_for_material_expression walks every input of the node and
    returns null for the ones that are not connected. A node with a missing input still gives an empty error list
    in the report, but LogMaterial says 'Failed to compile Material' (runtime step 31 portion 3c)."""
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


def hlsl(material, name, code, output, inputs, x, y, errors, links):
    """One MaterialExpressionCustom. inputs is a list of (input name, source node, source output). A chain of masks
    and arithmetic nodes on the world position does not compile: it is a large world coordinate value and a new
    ComponentMask has R and G already on. A Custom node takes its input as a plain float3 (the translator demotes
    it, FHLSLMaterialTranslator::CustomExpression)."""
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


def set_sampler_type(node, errors):
    """The linear colour sampler of the OcclusionMap parameter: the picture is a linear R32 render target, so the
    sampler must not decode a gamma. UE 5.8 spells the member SAMPLERTYPE_LinearColor; every name and the raw value of
    the enum are tried. Returns what worked, or "" when nothing did."""
    enum = getattr(unreal, "MaterialSamplerType", None)
    for name in ("SAMPLERTYPE_LinearColor", "SAMPLERTYPE_LINEAR_COLOR"):
        value = getattr(enum, name, None) if enum is not None else None
        if value is None:
            continue
        try:
            node.set_editor_property("sampler_type", value)
            return name
        except Exception as error:
            errors.append(f"could not set the sampler type of OcclusionMap with {name}: {error!r}")
    # The enum of EMaterialSamplerType is not a UENUM: SAMPLERTYPE_LinearColor is the seventh member, index 6.
    try:
        node.set_editor_property("sampler_type", 6)
        return "SAMPLERTYPE_LinearColor by value"
    except Exception as error:
        errors.append(f"could not set the sampler type of OcclusionMap: {error!r}")
    return ""


def connect_occlusion(material, opacity, errors, links):
    """The occlusion of the remaster (portion 3c): the opacity that reaches the depth fade is
    opacity * (1 - OcclusionOn * saturate((Height - WorldZ) / 16)), where Height = OcclusionTopZ - OcclusionMap.r is
    the surface the top down depth picture saw and WorldZ the z of the drop. Returns the last node of the chain."""
    on = scalar(material, "OcclusionOn", 0.0, -1500, 600)
    top = scalar(material, "OcclusionTopZ", 0.0, -1500, 700)
    extent = scalar(material, "OcclusionExtentCm", 3000.0, -1500, 800)
    center = library.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -1500, 900)
    center.set_editor_property("parameter_name", "OcclusionCenter")
    try:
        center.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    except Exception as error:
        errors.append(f"could not set the default of OcclusionCenter: {error!r}")

    map_texture = library.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -1200, 600)
    map_texture.set_editor_property("parameter_name", "OcclusionMap")
    sampler = set_sampler_type(map_texture, errors)
    texture_name = ""
    for path in OCCLUSION_TEXTURES:
        try:
            texture = unreal.EditorAssetLibrary.load_asset(path)
        except Exception as error:
            errors.append(f"the default occlusion texture {path} is not loaded: {error!r}")
            continue
        if texture is None:
            errors.append("the default occlusion texture " + path + " is not found")
            continue
        try:
            map_texture.set_editor_property("texture", texture)
            texture_name = path
            break
        except Exception as error:
            errors.append(f"could not set the default texture of OcclusionMap: {error!r}")
    if not texture_name:
        errors.append("OcclusionMap has no default texture")

    world = library.create_material_expression(material, unreal.MaterialExpressionWorldPosition, -1500, 300)
    uv = hlsl(material, "OcclusionUv", "return (WP.xy - Center.xy) / (2.0 * Extent) + 0.5;", "CMOT_FLOAT2",
              [("WP", world, ""), ("Center", center, ""), ("Extent", extent, "")], -1300, 500, errors, links)
    if uv is None:
        return opacity, sampler, texture_name
    if not library.connect_material_expressions(uv, "", map_texture, "UVs"):
        errors.append("could not connect the occlusion uv to the Coordinates of OcclusionMap")
    # The map holds the depth down from the capture plane: the surface is TopZ - depth.
    visible = hlsl(material, "OcclusionVisible", "return 1.0 - On * saturate((TopZ - Depth - WP.z) / 16.0);",
                   "CMOT_FLOAT1", [("WP", world, ""), ("Depth", map_texture, "R"), ("TopZ", top, ""), ("On", on, "")],
                   -900, 300, errors, links)
    if visible is None:
        return opacity, sampler, texture_name
    faded = library.create_material_expression(material, unreal.MaterialExpressionMultiply, -700, 200)
    if not library.connect_material_expressions(opacity, "", faded, "A"):
        errors.append("could not connect the opacity to the occlusion multiply")
    if not library.connect_material_expressions(visible, "", faded, "B"):
        errors.append("could not connect the visibility to the occlusion multiply")
    check_links(material, faded, 2, "the opacity multiply", errors, links)
    return faded, sampler, texture_name


def connect_softness(material, opacity, errors, links):
    """opacity = DepthFade(opacity, FadeDistance = SoftCm). Returns the depth fade node."""
    soft = scalar(material, "SoftCm", 0.01, -1200, 400)
    fade = library.create_material_expression(material, unreal.MaterialExpressionDepthFade, -500, 300)
    if not library.connect_material_expressions(opacity, "", fade, "Opacity"):
        errors.append("could not connect the opacity to the Opacity input of the depth fade")
    if not library.connect_material_expressions(soft, "", fade, "FadeDistance"):
        errors.append("could not connect SoftCm to the FadeDistance input of the depth fade")
    if not library.connect_material_property(fade, "", unreal.MaterialProperty.MP_OPACITY):
        errors.append("could not connect the depth fade to the opacity of the material")
    check_links(material, fade, 2, "the depth fade", errors, links)
    return fade


def build(errors, name, blend, occlusion=False):
    assets = unreal.EditorAssetLibrary
    links = []
    path = f"{MATERIAL_DIR}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(name, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        errors.append("could not create " + name)
        return {}
    material.set_editor_property("blend_mode", blend)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("used_with_instanced_static_meshes", True)
    # The particles are small quads in the air: the fog of the sky dome would hide them.
    material.set_editor_property("use_translucency_vertex_fog", False)

    base = texture(material, -900, -300)
    rgb = custom(material, 0, -1400, -100)
    green = custom(material, 1, -1400, 0)
    blue = custom(material, 2, -1400, 100)
    alpha = custom(material, 3, -1400, 200)

    # AppendVector has two inputs: (r, g), then (rg, b).
    red_green = library.create_material_expression(material, unreal.MaterialExpressionAppendVector, -1100, -60)
    library.connect_material_expressions(rgb, "", red_green, "A")
    library.connect_material_expressions(green, "", red_green, "B")
    color = library.create_material_expression(material, unreal.MaterialExpressionAppendVector, -950, 0)
    library.connect_material_expressions(red_green, "", color, "A")
    library.connect_material_expressions(blue, "", color, "B")

    emissive = multiply_out(material, base, "RGB", color, -700, -200)
    library.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    opacity = multiply_out(material, base, "A", alpha, -700, 200)
    mip_pin = connect_mip_bias(material, base, errors)
    occlusion_texture = ""
    occlusion_sampler = ""
    if occlusion:
        opacity, occlusion_sampler, occlusion_texture = connect_occlusion(material, opacity, errors, links)
    connect_softness(material, opacity, errors, links)

    compile_errors = list(library.recompile_material(material) or [])
    for error in compile_errors:
        errors.append(f"{name} does not compile: {error}")
    if not assets.save_asset(path):
        errors.append("could not save " + path)
    return {
        "path": path,
        "blend_mode": str(material.get_editor_property("blend_mode")),
        "shading_model": str(material.get_editor_property("shading_model")),
        "two_sided": bool(material.get_editor_property("two_sided")),
        "mip_value_mode": str(base.get_editor_property("mip_value_mode")),
        "mip_pin": mip_pin,
        "expressions": library.get_num_material_expressions(material),
        "compile_errors": compile_errors,
        "links": links,
        "occlusion": occlusion,
        "occlusion_texture": occlusion_texture,
        "occlusion_sampler": occlusion_sampler,
    }


library = unreal.MaterialEditingLibrary


def main():
    errors = []
    made = []
    try:
        made.append(build(errors, NAMES[0], unreal.BlendMode.BLEND_TRANSLUCENT))
        made.append(build(errors, NAMES[1], unreal.BlendMode.BLEND_ADDITIVE))
        made.append(build(errors, NAMES[2], unreal.BlendMode.BLEND_TRANSLUCENT, occlusion=True))
    except Exception as error:  # the report must be written whatever happens
        errors.append(repr(error))
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "materials": made}, report, indent=1)


main()
