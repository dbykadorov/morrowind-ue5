"""Creates the sway copies of the plant parents of runtime step 38 G2a:
M_MW_Masked_Sway, M_MW_Masked_Pbr_Sway, M_MW_Opaque_Sway, M_MW_Opaque_Pbr_Sway.

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/sway_material.py

A copy is a duplicate of the parent it is made from: every texture, scalar and vector parameter of the original is
there with the same default, the blend mode, the shading model and the usage flags are the same, only a World
Position Offset is added:

  h     = clamp((LocalZ - FloraBaseZ) / FloraHeight, 0, 1)      (runtime step 38 G2b: LocalZ is the vertex in the
          units of its own mesh - MaterialExpressionLocalPosition with the Instance origin, before the instance
          scale and tilt. FloraBaseZ and FloraHeight are the local bounding box of the static mesh. The old version
          used WorldZ - ObjectZ, which carries the scale of the instance (about 1.43 for the Morrowind meshes), so
          the foot of a trunk read h > 0 and moved: the bottom of the mesh is not at the origin of the instance.
          A vertex of the same mesh on a hill and in a valley now gets the same h.)
  foot  = saturate((h - 0.25) / 0.75)      (the trunk below a quarter of its height does not move at all; the
          offset is weighted by foot squared, so the crown at h = 1 moves with the full amount)
  phase = frac((ObjectX * 0.00071 + ObjectY * 0.00137) * 2*pi)  (G2b: the position of the instance, not of the
          vertex. ObjectPositionWS of an instanced static mesh is the position of the instance, so every vertex of
          one tree has one phase and two trees of the same mesh still sway out of step)
  WPO   = WindStrength * Sway * SwayAmount * h^2 * sin(Time * SwayFreq + phase) * (WindDirX, WindDirY, 0)

Runtime step 38 G2c: WindStrength, WindDirX and WindDirY are not parameters of the material any more. They are the
three scalars of one Material Parameter Collection, MPC_MW_Wind (tools/ue/wind_collection.py), which World/MwWind.cpp
writes once a frame; every _Sway copy reads the same collection, so the wind of the world is one write instead of
one write per plant material.

The foot of a trunk has h = 0 and does not move; the crown has h = 1. Sway = 0 gives no offset at all, so a copy
that a run never asks for stays as still as the parent. The parents themselves are not touched: the classic and
every non-plant surface are drawn by them.

The plants of the mesh cache (runtime/cache/meshes/f/flora_*.materials.json) are 189 opaque and 72 blend slots, so
the opaque parents get their copy too.
"""
import json
import os

import unreal

MATERIAL_DIR = "/Game/World/Materials"
PAIRS = (
    ("M_MW_Masked", "M_MW_Masked_Sway"),
    ("M_MW_Masked_Pbr", "M_MW_Masked_Pbr_Sway"),
    ("M_MW_Opaque", "M_MW_Opaque_Sway"),
    ("M_MW_Opaque_Pbr", "M_MW_Opaque_Pbr_Sway"),
)
# The wind comes from MPC_MW_Wind (G2c); Sway, FloraBaseZ and FloraHeight are set per plant group by World/MwWind.cpp;
# SwayAmount (cm at the top of the mesh) and SwayFreq (rad/s) are the look of the sway.
WIND_COLLECTION = "/Game/World/Materials/MPC_MW_Wind"
WIND_SCALARS = ("WindStrength", "WindDirX", "WindDirY")
SCALARS = (
    ("Sway", 0.0),
    ("SwayAmount", 28.0),
    ("SwayFreq", 1.2),
    ("FloraBaseZ", 0.0),
    ("FloraHeight", 100.0),
    # G2d: the grass of a groundcover plugin fades with the distance. GrassFade is 0 for a tree (nothing
    # changes) and 1 for a grass group, where World/MwGroundcover.cpp sets GrassFar to mw.grass.distance.
    ("GrassFade", 0.0),
    ("GrassNear", 3900.0),   # 0.6 of GrassFar (runtime step 38 G2i); the code writes the cvar value over it
    ("GrassFar", 6500.0),    # mw.grass.distance of World/MwGroundcover.cpp, 6500 cm since G2i
)
FOOT = 0.25   # the part of the trunk that stays still, in the height of the mesh
CODE = """
float height = clamp((LocalZ - BaseZ) / max(Height, 1.0), 0.0, 1.0);
float foot = clamp((height - 0.25) / 0.75, 0.0, 1.0);
float amp = Wind * Sway * Amount * foot * foot;
float phase = frac((OX * 0.00071 + OY * 0.00137) * 6.2831853);
float s = sin(Time * Freq + phase);
return float3(DirX * amp * s, DirY * amp * s, 0.0);
"""

library = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary


def enum_value(enum_name, needles):
    """An enum member of the engine by name, or the first member whose name contains one of the needles."""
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


def scalar(material, name, default, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def component_mask(material, source, channel, x, y):
    node = library.create_material_expression(material, unreal.MaterialExpressionComponentMask, x, y)
    node.set_editor_property("r", channel == "r")
    node.set_editor_property("g", channel == "g")
    node.set_editor_property("b", channel == "b")
    if not library.connect_material_expressions(source, "", node, ""):
        raise RuntimeError("could not connect the world position to a component mask")
    return node


def clone(source_path, copy_path):
    """A duplicate of an asset: the editor library calls it duplicate_asset in this engine."""
    for method in ("duplicate_asset", "copy_asset"):
        function = getattr(assets, method, None)
        if function is not None:
            return function(source_path, copy_path)
    raise RuntimeError("EditorAssetLibrary has no copy of an asset")


def parameters(material):
    """The parameters of a material and their defaults, read back through the editing library."""
    scalars, vectors, textures = {}, {}, {}
    try:
        for name in library.get_scalar_parameter_names(material) or []:
            scalars[str(name)] = float(library.get_material_default_scalar_parameter_value(material, str(name)))
    except Exception as error:
        raise RuntimeError(f"cannot read the scalar parameters: {error!r}")
    try:
        for name in library.get_vector_parameter_names(material) or []:
            value = library.get_material_default_vector_parameter_value(material, str(name))
            vectors[str(name)] = [float(value.x), float(value.y), float(value.z), float(value.w)]
    except Exception as error:
        raise RuntimeError(f"cannot read the vector parameters: {error!r}")
    try:
        for name in library.get_texture_parameter_names(material) or []:
            texture = library.get_material_default_texture_parameter_value(material, str(name))
            textures[str(name)] = str(texture.get_name()) if texture is not None else None
    except Exception as error:
        raise RuntimeError(f"cannot read the texture parameters: {error!r}")
    return scalars, vectors, textures


FADE_CODE = """
float dist = length(ObjPos - CamPos);
float span = max(Far - Near, 1.0);
float f = clamp((Far - dist) / span, 0.0, 1.0);
float d = frac(sin(dot(ObjPos, float3(12.9898, 78.2333, 45.1234))) * 43758.5453);
float fade = saturate(f + (d - 0.5) * 0.35);
return (Use > 0.0) ? fade : 1.0;
"""

def make_pin(name):
    pin = unreal.CustomInput()
    pin.set_editor_property('input_name', name)
    return pin


def add_grass_fade(material, copy_name, errors, nodes):
    """The distance fade of the groundcover (runtime step 38 G2d): the opacity of the material is multiplied by a
    smooth function of the distance from the camera, dithered by a hash of the position of the instance, so the end
    of the view of the grass is not a line. GrassFade = 0 leaves the opacity exactly as it was: a tree is not touched."""
    cam_class = getattr(unreal, 'MaterialExpressionCameraPositionWS', None)
    if cam_class is None:
        errors.append(f'{copy_name}: no CameraPositionWS expression in this engine')
        return None
    cam = library.create_material_expression(material, cam_class, -1600, 1600)
    obj = library.create_material_expression(material, unreal.MaterialExpressionObjectPositionWS, -1600, 1800)
    origin, _ = enum_value('PositionOrigin', ('ABSOLUTE',))
    if origin is not None:
        obj.set_editor_property('origin_type', origin)
    inputs = [('Use', nodes['GrassFade']), ('Near', nodes['GrassNear']), ('Far', nodes['GrassFar']),
              ('CamPos', cam), ('ObjPos', obj)]
    fade = library.create_material_expression(material, unreal.MaterialExpressionCustom, -1200, 1600)
    out_type, out_name = enum_value('CustomMaterialOutputType', ('CMOT_FLOAT1', 'FLOAT1'))
    if out_type is None:
        errors.append(f'{copy_name}: no float output for the fade expression')
        return None
    fade.set_editor_property('output_type', out_type)
    fade.set_editor_property('description', 'distance fade of the groundcover')
    fade.set_editor_property('inputs', [make_pin(name) for name, _ in inputs])
    fade.set_editor_property('code', FADE_CODE)
    for name, source in inputs:
        if not library.connect_material_expressions(source, '', fade, name):
            errors.append(f'{copy_name}: could not connect {name} of the distance fade')
    opacity_property, opacity_name = enum_value('MaterialProperty', ('MP_OPACITY', 'OPACITY'))
    if opacity_property is None:
        errors.append(f'{copy_name}: no Opacity property in this engine')
        return None
    current = library.get_material_property_input_node(material, opacity_property)
    if current is not None:
        mul = library.create_material_expression(material, unreal.MaterialExpressionMultiply, -900, 1600)
        if not (library.connect_material_expressions(current, '', mul, 'A')
                and library.connect_material_expressions(fade, '', mul, 'B')):
            errors.append(f'{copy_name}: could not multiply the opacity by the distance fade')
            return None
        root = mul
    else:
        root = fade
    if not library.connect_material_property(root, '', opacity_property):
        errors.append(f'{copy_name}: could not connect the distance fade to the opacity')
        return None
    return f'{opacity_name} <- {str(fade.get_class().get_name())} (Custom, output {out_name})'



def build(source_name, copy_name, errors):
    source_path = f"{MATERIAL_DIR}/{source_name}"
    copy_path = f"{MATERIAL_DIR}/{copy_name}"
    if not assets.does_asset_exist(source_path):
        errors.append(f"{source_path} not found")
        return None
    if assets.does_asset_exist(copy_path):
        assets.delete_asset(copy_path)
    copied = clone(source_path, copy_path)
    if copied is None:
        errors.append(f"could not copy {source_path}")
        return None
    material = assets.load_asset(copy_path)

    # The parameters of the copy must be those of the parent, before anything is added.
    base_scalars, base_vectors, base_textures = parameters(material)
    source_scalars, source_vectors, source_textures = parameters(assets.load_asset(source_path))
    for name, value in source_scalars.items():
        if base_scalars.get(name) != value:
            errors.append(f"{copy_name}: scalar {name} default {base_scalars.get(name)} != {value} of {source_name}")
    if base_vectors != source_vectors:
        errors.append(f"{copy_name}: vector parameters differ from {source_name}: {base_vectors} vs {source_vectors}")
    if base_textures != source_textures:
        errors.append(f"{copy_name}: texture parameters differ from {source_name}")

    # The sway nodes.
    nodes = {}
    for index, (name, default) in enumerate(SCALARS):
        nodes[name] = scalar(material, name, default, -1800 + 200 * (index % 4), 1200 + 200 * (index // 4))

    # G2c: the wind of the world is one collection, MPC_MW_Wind, not three scalars of every material.
    collection = assets.load_asset(WIND_COLLECTION)
    if collection is None:
        errors.append(f"{copy_name}: {WIND_COLLECTION} is missing - run tools/ue/wind_collection.py first")
        return None
    wind_class = getattr(unreal, "MaterialExpressionCollectionParameter", None)
    if wind_class is None:
        errors.append(f"{copy_name}: no MaterialExpressionCollectionParameter in this engine")
        return None
    for index, name in enumerate(WIND_SCALARS):
        node = library.create_material_expression(material, wind_class, -2400, 1000 + 200 * index)
        node.set_editor_property("collection", collection)
        node.set_editor_property("parameter_name", name)
        nodes[name] = node

    # G2b (a): the height of a vertex in the units of its own mesh. LocalPosition with the Instance origin is the
    # vertex before the LocalToWorld of the instance, so the instance scale (about 1.43 for the Morrowind meshes)
    # and the tilt of the instance do not enter the height. PreSkinnedPosition is the same node for a static mesh;
    # LocalPosition is the one UE 5.8 documents for instanced meshes.
    local_class = getattr(unreal, "MaterialExpressionLocalPosition", None)
    if local_class is None:
        errors.append(f"{copy_name}: no LocalPosition expression in this engine")
        return None
    local_pos = library.create_material_expression(material, local_class, -2200, -200)
    instance_origin, local_origin_name = enum_value("LocalPositionOrigin", ("INSTANCE",))
    if instance_origin is not None:
        local_pos.set_editor_property("local_origin", instance_origin)
    exclude_offsets, offsets_name = enum_value("PositionIncludedOffsets", ("EXCLUDE_OFFSETS", "EXCLUDE"))
    if exclude_offsets is not None:
        local_pos.set_editor_property("included_offsets", exclude_offsets)
    # G2b (b): the phase comes from the position of the instance. For an instanced static mesh ObjectPositionWS is
    # the position of the instance (the shader reads GetObjectWorldPosition(Parameters) per instance), not of the
    # vertex, so one tree has one phase.
    object_pos = library.create_material_expression(material, unreal.MaterialExpressionObjectPositionWS, -2200, 400)
    origin, origin_name = enum_value("PositionOrigin", ("ABSOLUTE",))
    if origin is not None:
        object_pos.set_editor_property("origin_type", origin)
    time = library.create_material_expression(material, unreal.MaterialExpressionTime, -2200, 800)

    inputs = [
        ("Wind", nodes["WindStrength"], ""),
        ("DirX", nodes["WindDirX"], ""),
        ("DirY", nodes["WindDirY"], ""),
        ("Sway", nodes["Sway"], ""),
        ("Amount", nodes["SwayAmount"], ""),
        ("Freq", nodes["SwayFreq"], ""),
        ("Time", time, ""),
        ("BaseZ", nodes["FloraBaseZ"], ""),
        ("Height", nodes["FloraHeight"], ""),
        ("LocalZ", component_mask(material, local_pos, "b", -1900, -200), ""),
        ("OX", component_mask(material, object_pos, "r", -1900, 300), ""),
        ("OY", component_mask(material, object_pos, "g", -1900, 500), ""),
    ]
    custom = library.create_material_expression(material, unreal.MaterialExpressionCustom, -1200, 200)
    output_type, output_name = enum_value("CustomMaterialOutputType", ("CMOT_FLOAT3", "FLOAT3"))
    if output_type is None:
        errors.append("no float3 output for a custom expression")
        return None
    custom.set_editor_property("output_type", output_type)
    custom.set_editor_property("description", "sway of the flora in the wind")
    pins = []
    for input_name, _source, _output in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", input_name)
        pins.append(pin)
    custom.set_editor_property("inputs", pins)
    custom.set_editor_property("code", CODE)
    for input_name, source, source_output in inputs:
        if not library.connect_material_expressions(source, source_output, custom, input_name):
            errors.append(f"could not connect {input_name} of the sway offset of {copy_name}")

    wpo, wpo_name = enum_value("MaterialProperty", ("MP_WPO", "WORLD_POSITION_OFFSET", "WPO"))
    if wpo is None:
        errors.append("no World Position Offset property in this engine")
        return None
    if not library.connect_material_property(custom, "", wpo):
        errors.append(f"could not connect the sway offset to the World Position Offset of {copy_name}")
    connected = library.get_material_property_input_node(material, wpo)
    if connected is None:
        errors.append(f"{copy_name}: World Position Offset reads back empty")

    fade_node = add_grass_fade(material, copy_name, errors, nodes)

    try:
        material.set_editor_property("used_with_instanced_static_meshes", True)
    except Exception as error:
        errors.append(f"{copy_name}: usage flag: {error!r}")

    try:
        library.recompile_material(material)
    except Exception as error:
        errors.append(f"{copy_name}: recompile failed: {error!r}")

    if not assets.save_asset(copy_path):
        errors.append(f"could not save {copy_path}")

    final_scalars, final_vectors, final_textures = parameters(material)
    added = {name: final_scalars.get(name) for name, _default in SCALARS}
    return {
        "path": copy_path,
        "parent_of_copy": source_name,
        "blend_mode": str(material.get_editor_property("blend_mode")),
        "shading_model": str(material.get_editor_property("shading_model")),
        "used_with_instanced_static_meshes": bool(material.get_editor_property("used_with_instanced_static_meshes")),
        "used_with_skeletal_mesh": bool(material.get_editor_property("used_with_skeletal_mesh")),
        "parameters_of_parent": len(base_scalars) + len(base_vectors) + len(base_textures),
        "textures": base_textures,
        "scalars_after": final_scalars,
        "sway_scalars": added,
        "wind_collection": str(collection.get_name()),
        "wind_scalars_read_from_collection": list(WIND_SCALARS),
        "object_position_origin": origin_name,
        "height_node": getattr(local_class, "__name__", "LocalPosition"),
        "height_local_origin": local_origin_name,
        "height_included_offsets": offsets_name,
        "phase_node": "ObjectPositionWS",
        "foot_dead_zone": FOOT,
        "wpo_code": CODE,
        "grass_fade_code": FADE_CODE,
        "grass_fade": fade_node,
        "grass_scalars": {n: final_scalars.get(n) for n in ("GrassFade", "GrassNear", "GrassFar")},
        "wpo_property": wpo_name,
        "wpo_output": output_name,
        "wpo_root": str(connected.get_class().get_name()) if connected is not None else None,
    }


def main():
    errors = []
    built = {}
    for source, copy in PAIRS:
        try:
            result = build(source, copy, errors)
            if result:
                built[copy] = result
        except Exception as error:
            errors.append(f"{copy}: {error!r}")
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({"errors": errors, "materials": built}, report, indent=1)


main()
