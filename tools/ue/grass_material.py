"""Runtime step 38 G2f: the grass of Remiros' Groundcover gets its own, simple material.

Why not a copy of the plant parent (the G2e way): the copy of M_MW_Masked_Sway keeps the BaseColor of the parent,
which is a Multiply whose inputs are protected and cannot be read or rewired by a script, and its Opacity is not
connected at all, so the alpha of the grass texture never reaches the mask. The tufts stayed black (0.05-0.14 of
the ground in the G2e frames). The G2e normal mix also did nothing: a world normal (0,0,1) fed into the Normal
input of a material that reads it in tangent space is not "up".

This script builds M_MW_Grass_Sway from scratch:

  BaseTexture   Texture2D parameter, the name the material library writes (Build/MwMaterialLibrary.cpp:53-54);
  UseVertexColor scalar, accepted so the loader can set it, ignored on grass (default 0).
                The vertex colours of the tufts (runtime/cache/reports/s38_g2/g2f_vertex_colors.py on the NIFs)
                are (0,0,~100) at the root AND at the tip of every mesh that has them: R and G are zero, so any
                multiply by the vertex colour kills the green. The soft lerp(1, vc, VertexMix) is in the graph but
                VertexMix = UseVertexColor = 0, so BaseColor is the RGB of the texture alone.
  BaseColor     BaseTexture.rgb * lerp(1, VertexColor.rgb, UseVertexColor)
  Opacity Mask  BaseTexture.a against the threshold MaskThreshold (0.33), multiplied by the distance fade of G2d
                (GrassNear/GrassFar + a per-instance dither). The alpha of the textures is a silhouette: the
                share of texels above 0.33 is printed by g2f_texture_alpha.py.
  Normal        world up (0,0,1): the material is built with the tangent space normal switched off, so the value
                fed to Normal is the world normal, exactly like the groundcover shader of OpenMW.
  Shading       MSM_DEFAULT_LIT, two sided. MSM_TWO_SIDED_FOLIAGE is tried too and the script reports which one
                the engine accepted; the frames decide which is brighter.
  WPO           the sway of the plants: MPC_MW_Wind, weight by the height of the tuft, the root still.
  Flags         used with instanced static meshes.

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/grass_material.py
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
NAME = "M_MW_Grass_Sway"
WIND_COLLECTION = "/Game/World/Materials/MPC_MW_Wind"

SCALARS = (
    ("UseVertexColor", 0.0),
    ("MaskThreshold", 0.33),
    ("Sway", 1.0),
    ("SwayAmount", 8.0),
    ("SwayFreq", 2.4),
    ("FloraBaseZ", 0.0),
    ("FloraHeight", 100.0),
    ("GrassFade", 1.0),
    ("GrassNear", 3900.0),   # 0.6 of GrassFar (runtime step 38 G2i); the code writes the cvar value over it
    ("GrassFar", 6500.0),    # mw.grass.distance of World/MwGroundcover.cpp, 6500 cm since G2i
    ("GrassUp", 1.0),
)

SWAY_CODE = """
float height = clamp((LocalZ - BaseZ) / max(Height, 1.0), 0.0, 1.0);
float foot = clamp((height - 0.20) / 0.80, 0.0, 1.0);
float amp = Wind * Sway * Amount * foot * foot;
// G2h: the phase comes from the instance, not from the position of the object. One instanced component holds
// every tuft of a mesh, and ObjectPositionWS is the same number for all of them, so a whole group swayed in step.
float phase = frac(Rand * 6.2831853);
float s = sin(Time * Freq + phase);
return float3(DirX * amp * s, DirY * amp * s, 0.0);
"""

# G2h: the distance of the fade is measured from the vertex being drawn (WorldPosition = the absolute world
# position: instance position + the offset of the vertex + the LWC offset), not from ObjectPositionWS. One
# instanced component covers a whole cell of tufts: its object position is the corner or the centre of the cell
# (about 117 m away), so every blade of that cell faded as one when that point passed GrassFar - the grass vanished
# in patches right under the player's feet. The dither is PerInstanceRandom, one value per tuft, so neighbouring
# tufts thin out one after the other instead of all at once.
MASK_CODE_RGB = """
float lum = 0.2126 * RGB.r + 0.7152 * RGB.g + 0.0722 * RGB.b;
float a = saturate((lum - 0.12) / 0.25);
float dist = length(WorldPos - CamPos);
float span = max(Far - Near, 1.0);
float f = clamp((Far - dist) / span, 0.0, 1.0);
float d = Rand;
float fade = saturate(f + (d - 0.5) * 0.35);
return a * ((Use > 0.0) ? fade : 1.0);
"""

MASK_CODE = """
float a = saturate((Alpha - Threshold) / 0.20 + 1.0);
float dist = length(WorldPos - CamPos);
float span = max(Far - Near, 1.0);
float f = clamp((Far - dist) / span, 0.0, 1.0);
float d = Rand;
float fade = saturate(f + (d - 0.5) * 0.35);
return a * ((Use > 0.0) ? fade : 1.0);
"""

COLOR_CODE = """
return RGB * (1.0 - Mix + Mix * VC);
"""

NORMAL_CODE = """
float3 up = float3(0.0, 0.0, 1.0);
float3 face = normalize(MeshN);
float3 n = up * Up + face * (1.0 - Up);
return normalize(n);
"""

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary

# unreal/Content next to this script: a /Game/... package path is a .uasset file under it.
CONTENT_ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), ), "unreal", "Content")
ENGINE_DEFAULT_TEXTURE = "/Engine/EngineResources/DefaultTexture"


def package_path(obj):
    if obj is None:
        return None
    try:
        full = str(obj.get_full_name())
    except Exception:
        return None
    full = full.split()[-1]          # "Texture2D /Game/World/Materials/T.T"
    return full.split(".", 1)[0] if "." in full else full


def file_of(package_path):
    rel = str(package_path).replace("/Game/", "").replace("/Engine/", os.path.join("Engine", ""))
    return os.path.join(CONTENT_ROOT, rel.replace("/", os.sep) + ".uasset")


def on_disk(package_path):
    path = file_of(package_path)
    return os.path.isfile(path), path


def enum_value(enum_name, needles):
    enum = getattr(unreal, enum_name, None)
    if enum is None:
        return None, ""
    for name in dir(enum):
        if name in needles:
            return getattr(enum, name), name
    for name in dir(enum):
        for needle in needles:
            if needle in name.upper():
                return getattr(enum, name), name
    return None, ""


def set_name(node, name):
    for prop in ("parameter_name", "param_name", "name", "ParameterName", "ParamName"):
        try:
            node.set_editor_property(prop, name)
            return prop
        except Exception:
            continue
    report_probe = [a for a in dir(node) if "name" in a.lower() or "texture" in a.lower()]
    raise RuntimeError(f"no parameter name property on {node.get_class().get_name()}: {report_probe}")


def object_position_fallback(material, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionObjectPositionWS, x, y)
    origin, _ = enum_value("PositionOrigin", ("ABSOLUTE",))
    if origin is not None:
        try:
            node.set_editor_property("origin_type", origin)
        except Exception:
            pass
    return node


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    set_name(node, name)
    node.set_editor_property("default_value", default)
    return node


def mask_channel(material, source, channels, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionComponentMask, x, y)
    node.set_editor_property("r", "r" in channels)
    node.set_editor_property("g", "g" in channels)
    node.set_editor_property("b", "b" in channels)
    node.set_editor_property("a", "a" in channels)
    if not library.connect_material_expressions(source, "", node, ""):
        raise RuntimeError("could not connect a texture sample to a component mask")
    return node


def custom(material, code, description, inputs, output_type_name, x, y, errors):
    out_type, out_name = enum_value("CustomMaterialOutputType", (output_type_name,))
    if out_type is None:
        errors.append(f"no {output_type_name} output for a custom expression")
        return None
    node = library.create_material_expression(material, unreal.MaterialExpressionCustom, x, y)
    node.set_editor_property("output_type", out_type)
    node.set_editor_property("description", description)
    pins = []
    for name, _source in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    node.set_editor_property("code", code)
    for name, source in inputs:
        if not library.connect_material_expressions(source, "", node, name):
            errors.append(f"could not connect {name} of the {description}")
            return None
    return node


def describe(node):
    if node is None:
        return None
    out = {"node": str(node.get_class().get_name())}
    for prop in ("ParameterName", "Code", "R", "G", "B", "A", "Collection", "DefaultValue", "RValue"):
        try:
            value = node.get_editor_property(prop)
        except Exception:
            continue
        if value is None:
            continue
        if prop == "Code":
            out[prop] = str(value)[:160]
        elif prop == "Collection":
            out[prop] = str(value.get_name())
        else:
            out[prop] = str(value)
    return out


def main():
    errors = []
    report = {"material": NAME}
    path = f"{MATERIAL_DIR}/{NAME}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(NAME, MATERIAL_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        report["errors"] = [f"could not create {path}"]
        with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as out:
            json.dump(report, out, indent=1)
        return

    # The blend mode of a masked material and the plain lit shading model.
    blend, blend_name = None, ""
    for enum_name in ("BlendMode", "MaterialBlendMode"):
        blend, blend_name = enum_value(enum_name, ("BLEND_MASKED", "MASKED"))
        if blend is not None:
            break
    lit, lit_name = enum_value("MaterialShadingModel", ("MSM_DEFAULT_LIT", "DEFAULT_LIT"))
    foliage, foliage_name = enum_value("MaterialShadingModel", ("MSM_TWO_SIDED_FOLIAGE", "TWO_SIDED_FOLIAGE"))
    report["shading_models_available"] = {"default_lit": lit_name, "two_sided_foliage": foliage_name}
    if lit is not None:
        material.set_editor_property("shading_model", lit)

    # The normal of a tuft is the up of the ground, in world space: the tangent space normal of the material is off.
    tangent_prop = None
    for prop in ("tangent_space_normal", "bTangentSpaceNormal", "tangent_space"):
        try:
            material.set_editor_property(prop, False)
            tangent_prop = prop
            break
        except Exception:
            continue
    report["tangent_space_normal_property"] = tangent_prop or "not found"
    try:
        material.set_editor_property("two_sided", True)
    except Exception as error:
        errors.append(f"two sided: {error!r}")
    for prop in ("used_with_instanced_static_meshes",):
        try:
            material.set_editor_property(prop, True)
        except Exception as error:
            errors.append(f"usage flag {prop}: {error!r}")

    nodes = {}
    for index, (name, default) in enumerate(SCALARS):
        nodes[name] = scalar(material, name, default, -2200 + 200 * (index % 5), 1400 + 200 * (index // 5))

    # A texture parameter with no texture defaults to DefaultTexture, which has no alpha channel, and the engine
    # then refuses the alpha mask of the tuft. The DDS of the mod is imported as the default texture of BaseTexture;
    # the runtime still overrides it per mesh (Build/MwMaterialLibrary.cpp:53).
    # BaseTexture's original placeholder is replaced by local model textures at runtime.
    default_texture = None
    png = os.path.join(os.path.dirname(__file__), "grass_placeholder.png")
    texture_path = f"{MATERIAL_DIR}/T_MW_Grass_Base"
    if os.path.isfile(png):
        task = unreal.AssetImportTask()
        for prop, value in (("filename", png), ("destination_path", MATERIAL_DIR),
                            ("destination_name", "T_MW_Grass_Base"), ("replace_existing", True),
                            ("automatic_rename", False)):
            try:
                task.set_editor_property(prop, value)
            except Exception:
                pass
        try:
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        except Exception as error:
            errors.append(f"import of the grass png: {error!r}")
        saved = False
        try:
            saved = bool(assets.save_asset(texture_path))
        except Exception as error:
            errors.append(f"save_asset of {texture_path}: {error!r}")
        exists, uasset = on_disk(texture_path)
        report["texture_saved"] = saved
        report["texture_uasset"] = uasset
        report["texture_on_disk"] = exists
        if saved and exists:
            default_texture = assets.load_asset(texture_path)
        else:
            errors.append(f"{texture_path} is not on disk after save_asset (saved={saved}), "
                          f"the material would lose its texture at cook time")
    if default_texture is None:
        # Fallback: the engine resource texture, which is always cooked.
        default_texture = assets.load_asset(ENGINE_DEFAULT_TEXTURE)
        report["default_texture_fallback"] = ENGINE_DEFAULT_TEXTURE
        if default_texture is None:
            errors.append("neither T_MW_Grass_Base nor the engine DefaultTexture is available")
    report["default_texture"] = str(default_texture.get_name()) if default_texture else "none"
    report["default_texture_path"] = package_path(default_texture)
    if default_texture is not None:
        report["default_texture_on_disk"] = on_disk(package_path(default_texture))[0]
    if default_texture is not None:
        report["texture_props"] = [a for a in dir(default_texture) if "alpha" in a.lower() or "format" in a.lower()][:12]

    sample_class = getattr(unreal, "MaterialExpressionTextureSampleParameter2D", None) or unreal.MaterialExpressionTextureSample
    sample = library.create_material_expression(material, sample_class, -2200, -400)
    report["texture_class"] = sample.get_class().get_name()
    report["name_property"] = set_name(sample, "BaseTexture")
    if default_texture is not None:
        sample.set_editor_property("texture", default_texture)
    try:
        sample.set_editor_property("use_gamma_correction", False)
    except Exception:
        pass

    rgb = mask_channel(material, sample, "rgb", -1800, -400)
    alpha = mask_channel(material, sample, "a", -1800, -100)
    report["alpha_output"] = describe(alpha)

    vertex_class = getattr(unreal, "MaterialExpressionVertexColor", None)
    if vertex_class is None:
        errors.append("no VertexColor expression in this engine")
        base = rgb
    else:
        vertex = library.create_material_expression(material, vertex_class, -1800, 200)
        vertex_rgb = mask_channel(material, vertex, "rgb", -1500, 200)
        base = custom(material, COLOR_CODE, "the rgb of the texture, softly mixed with the vertex colour",
                      [("RGB", rgb), ("VC", vertex_rgb), ("Mix", nodes["UseVertexColor"])],
                      "CMOT_FLOAT3", -900, -200, errors)
        if base is None:
            base = rgb

    if not library.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR):
        errors.append("could not connect BaseColor")
    if blend is not None:
        material.set_editor_property("blend_mode", blend)
        report["blend_mode_set_to"] = blend_name

    # The silhouette of the tuft comes from the alpha of the texture, thresholded, and from the distance fade.
    # G2h: WorldPosition = the absolute world position of the vertex (instance + vertex offset + LWC offset);
    # PerInstanceRandom = one number per instance of the component.
    world_pos = None
    world_class = getattr(unreal, "MaterialExpressionWorldPosition", None)
    if world_class is None:
        errors.append("no MaterialExpressionWorldPosition in this engine")
        world_pos = library.create_material_expression(material, unreal.MaterialExpressionObjectPositionWS, -2200, 800)
    else:
        world_pos = library.create_material_expression(material, world_class, -2200, 800)
        origin, origin_name = enum_value("PositionOrigin", ("ABSOLUTE",))
        if origin is None:
            origin, origin_name = enum_value("OriginType", ("ABSOLUTE",))
        if origin is not None:
            try:
                world_pos.set_editor_property("origin_type", origin)
            except Exception:
                pass
        report["world_position_origin"] = origin_name
    random_class = getattr(unreal, "MaterialExpressionPerInstanceRandom", None)
    instance_random = library.create_material_expression(material, random_class, -2200, 1200) if random_class else None
    if instance_random is None:
        errors.append("no MaterialExpressionPerInstanceRandom: the dither stays on the object position")
        instance_random = object_position_fallback(material, -2200, 1200)
    camera = library.create_material_expression(material, unreal.MaterialExpressionCameraPositionWS, -2200, 1000)
    report["fade_distance_node"] = describe(world_pos)
    report["dither_node"] = describe(instance_random)
    mask = custom(material, MASK_CODE, "alpha mask of the tuft and its distance fade from the vertex position",
                  [("Alpha", alpha), ("Threshold", nodes["MaskThreshold"]), ("Use", nodes["GrassFade"]),
                   ("Near", nodes["GrassNear"]), ("Far", nodes["GrassFar"]),
                   ("WorldPos", world_pos), ("CamPos", camera), ("Rand", instance_random)],
                  "CMOT_FLOAT1", -1200, 800, errors)
    # UE 5.8 gives a texture node several output pins (RGB, R, G, B, A). The A pin is the alpha of the texture;
    # a ComponentMask on the RGB output cannot reach it (the engine then says "not enough components ... 0001").
    direct = False
    for pin in ("A", "Alpha", "RGBA"):
        if library.connect_material_expressions(sample, pin, mask, "Alpha"):
            direct = True
            report["alpha_pin"] = pin
            break
    if not direct:
        report["alpha_pin"] = "none found, the mask falls back to the brightness of the rgb"
        mask2 = custom(material, MASK_CODE_RGB, "silhouette of the tuft from the brightness of the texture",
                       [("RGB", rgb), ("Threshold", nodes["MaskThreshold"]), ("Use", nodes["GrassFade"]),
                        ("Near", nodes["GrassNear"]), ("Far", nodes["GrassFar"]),
                        ("WorldPos", world_pos), ("CamPos", camera), ("Rand", instance_random)],
                       "CMOT_FLOAT1", -1200, 1100, errors)
        if mask2 is not None:
            mask = mask2
    report["mask_source"] = "BaseTexture.a" if direct else "luminance of BaseTexture.rgb"

    mask_property, mask_name = enum_value("MaterialProperty", ("MP_OPACITY_MASK", "OPACITY_MASK"))
    if mask_property is None:
        mask_property, mask_name = enum_value("MaterialProperty", ("MP_OPACITY", "OPACITY"))
    if mask is not None and mask_property is not None:
        if not library.connect_material_property(mask, "", mask_property):
            errors.append("could not connect the opacity mask")
    else:
        errors.append("no opacity mask property or mask node")

    # The normal: the up of the ground, world space.
    mesh_normal = library.create_material_expression(material, unreal.MaterialExpressionVertexNormalWS, -1600, -800)
    normal_node = custom(material, NORMAL_CODE, "the normal of a tuft is the up of the ground",
                         [("Up", nodes["GrassUp"]), ("MeshN", mesh_normal)], "CMOT_FLOAT3", -1200, -800, errors)
    normal_property, normal_name = enum_value("MaterialProperty", ("MP_NORMAL", "NORMAL"))
    if normal_node is not None and normal_property is not None:
        if not library.connect_material_property(normal_node, "", normal_property):
            errors.append("could not connect the world up normal")

    # The sway of the tuft in the wind of the world.
    collection = assets.load_asset(WIND_COLLECTION)
    if collection is None:
        errors.append(f"{WIND_COLLECTION} is missing - run tools/ue/wind_collection.py")
    wind_class = getattr(unreal, "MaterialExpressionCollectionParameter", None)
    if collection is not None and wind_class is None:
        errors.append("no MaterialExpressionCollectionParameter in this engine")
    if collection is not None and wind_class is not None:
        for index, name in enumerate(("WindStrength", "WindDirX", "WindDirY")):
            node = library.create_material_expression(material, wind_class, -2600, -1200 + 200 * index)
            node.set_editor_property("collection", collection)
            set_name(node, name)
            nodes[name] = node
        local_class = getattr(unreal, "MaterialExpressionLocalPosition", None)
        local_pos = library.create_material_expression(material, local_class, -2400, -1600) if local_class else None
        if local_pos is not None:
            instance_origin, _ = enum_value("LocalPositionOrigin", ("INSTANCE",))
            if instance_origin is not None:
                local_pos.set_editor_property("local_origin", instance_origin)
            exclude, _ = enum_value("PositionIncludedOffsets", ("EXCLUDE_OFFSETS", "EXCLUDE"))
            if exclude is not None:
                local_pos.set_editor_property("included_offsets", exclude)
        time = library.create_material_expression(material, unreal.MaterialExpressionTime, -2400, -1800)
        if local_pos is not None:
            sway_inputs = [("Wind", nodes["WindStrength"]), ("DirX", nodes["WindDirX"]), ("DirY", nodes["WindDirY"]),
                           ("Sway", nodes["Sway"]), ("Amount", nodes["SwayAmount"]), ("Freq", nodes["SwayFreq"]),
                           ("Time", time), ("BaseZ", nodes["FloraBaseZ"]), ("Height", nodes["FloraHeight"]),
                           ("LocalZ", mask_channel(material, local_pos, "b", -2000, -1600)),
                           ("Rand", instance_random)]
            wpo = custom(material, SWAY_CODE, "sway of a tuft in the wind", sway_inputs, "CMOT_FLOAT3",
                         -1200, -1200, errors)
            wpo_property, wpo_name = enum_value("MaterialProperty", ("MP_WORLD_POSITION_OFFSET", "WPO"))
            report["wpo_property"] = wpo_name
            if wpo is not None and wpo_property is not None and not library.connect_material_property(wpo, "", wpo_property):
                errors.append("could not connect the world position offset")

    # Every asset the material depends on has to be a file on disk, otherwise the cook drops it.
    dependencies = {}
    for prop in ("get_dependencies", "find_referencers_for_asset", "find_package_referencers_for_asset"):
        fn = getattr(assets, prop, None)
        if fn is None:
            continue
        try:
            if prop == "find_package_referencers_for_asset":
                value = [str(x) for x in fn(path, False)]
            else:
                value = [package_path(x) or str(x) for x in fn(path)]
            dependencies[prop] = value
        except Exception as error:
            dependencies[prop] = f"{error!r}"
    report["dependency_probe"] = dependencies
    needed = []
    if default_texture is not None:
        needed.append(package_path(default_texture))
    collection = assets.load_asset(WIND_COLLECTION)
    if collection is not None:
        needed.append(package_path(collection))
    report["dependencies_on_disk"] = {p: on_disk(p)[0] for p in needed}
    missing = [p for p, ok in report["dependencies_on_disk"].items() if not ok]
    if missing:
        errors.append(f"assets of the material are not on disk: {missing}")

    compile_errors = [str(e) for e in (library.recompile_material(material) or [])]
    errors.extend(f"{NAME} does not compile: {e}" for e in compile_errors)
    if not assets.save_asset(path):
        errors.append(f"could not save {path}")

    back = assets.load_asset(path)
    scalars = {}
    for name in library.get_scalar_parameter_names(back) or []:
        scalars[str(name)] = float(library.get_material_default_scalar_parameter_value(back, str(name)))
    textures = {}
    for name in library.get_texture_parameter_names(back) or []:
        value = library.get_material_default_texture_parameter_value(back, str(name))
        textures[str(name)] = str(value.get_name()) if value is not None else None
    report["read_back"] = {
        "blend_mode": str(back.get_editor_property("blend_mode")),
        "shading_model": str(back.get_editor_property("shading_model")),
        "two_sided": str(back.get_editor_property("two_sided")),
        "used_with_instanced_static_meshes": str(back.get_editor_property("used_with_instanced_static_meshes")),
        "scalars": scalars,
        "textures": textures,
        "base_color": describe(library.get_material_property_input_node(back, unreal.MaterialProperty.MP_BASE_COLOR)),
        "opacity_mask": describe(library.get_material_property_input_node(back, mask_property)) if mask_property else None,
        "opacity": describe(library.get_material_property_input_node(back, unreal.MaterialProperty.MP_OPACITY)),
        "normal": describe(library.get_material_property_input_node(back, unreal.MaterialProperty.MP_NORMAL)),
        "wpo": describe(library.get_material_property_input_node(back, wpo_property)) if wpo_property else None,
        "mask_property_name": mask_name,
        "normal_property_name": normal_name,
        "compile_errors": compile_errors,
    }
    try:
        report["tangent_space_normal"] = str(back.get_editor_property("tangent_space_normal"))
    except Exception:
        report["tangent_space_normal"] = "not readable"
    report["errors"] = errors
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as out:
        json.dump(report, out, indent=1)


main()
