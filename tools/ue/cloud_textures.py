"""Imports the cloud noise of tools/ue/cloud_noise.py into /Game/World/Clouds and makes the volume textures of
the volumetric clouds (runtime step 32 portion 0, task 1).

Run with the editor closed:
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/cloud_textures.py

Three 2D assets:
  T_MW_CloudShapeSheet  2048 x 1024, 16 x 8 tiles of 128 - the sheet the volume T_MW_CloudShape is cut from
  T_MW_CloudDetailSheet 256 x 128, 8 x 4 tiles of 32 - the sheet of T_MW_CloudDetail
  T_MW_CloudCover       1024 x 1024 - the weather cover, sampled with world coordinates in km
srgb off, compression TC_Grayscale, wrap addressing, never stream. The two sheets have no mip maps
(TMGS_NoMipmaps): the volume is cut out of mip 0 and the sheets are deliberately bigger than the usual texture.

Then UVolumeTexture: the factory makes the asset, source2d_texture plus source2d_tile_size_x and
source2d_tile_size_y fill it (VolumeTexture.cpp UpdateSourceFromSourceTexture takes slice z from the tile at
column z % NumTilesX, row (z / NumTilesX) % NumTilesY, which is how cloud_noise.py lays the sheet out). The
report gives the size read back from the asset. "volume" is false when the editor refuses to build them, and
then tools/ue/cloud_material.py samples the sheets instead.
"""
import json
import os
from pathlib import Path

import unreal

REPO = Path(__file__).resolve().parents[2]
CLOUD_DIR = REPO / "runtime" / "cache" / "cloud"
DEST = "/Game/World/Clouds"

SHEETS = (
    ("cloud_shape.tga", "T_MW_CloudShapeSheet", 2048, 1024),
    ("cloud_detail.tga", "T_MW_CloudDetailSheet", 256, 128),
    ("cloud_cover.tga", "T_MW_CloudCover", 1024, 1024),
)
# name, sheet, tile x, tile y. The depth of the volume is the number of tiles of the sheet: 16*8 = 128, 8*4 = 32.
VOLUMES = (
    ("T_MW_CloudShape", "T_MW_CloudShapeSheet", 128, 128, 128),
    ("T_MW_CloudDetail", "T_MW_CloudDetailSheet", 32, 32, 32),
)

assets = unreal.EditorAssetLibrary


def set_property(node, name, value, errors, label):
    if value is None:
        errors.append(f"{label}: no value for {name}")
        return False
    try:
        node.set_editor_property(name, value)
        return True
    except Exception as error:
        errors.append(f"{label}: could not set {name}: {error!r}")
        return False


def set_enum(node, name, enum_names, members, errors, label):
    """Try the spellings of the enum member in order; the first one the editor accepts is used."""
    value = None
    for enum_name in enum_names:
        enum_class = getattr(unreal, enum_name, None)
        if enum_class is None:
            continue
        for member in members:
            value = getattr(enum_class, member, None)
            if value is not None:
                break
        if value is not None:
            break
    if value is None:
        errors.append(f"{label}: the editor has no enum for {name} (looked for {', '.join(enum_names)})")
        return None
    if set_property(node, name, value, errors, label):
        return str(value)
    return None


def read_source_size(texture):
    """(x, y, slices) of the source of a texture, read through FTextureSource. None when the editor does not
    expose it."""
    try:
        source = texture.get_editor_property("source")
        return (int(source.get_editor_property("size_x")), int(source.get_editor_property("size_y")),
                int(source.get_editor_property("num_slices")))
    except Exception:
        return None


def built_size(texture):
    """(x, y, z) of the texture as it would be built: UTexture::Blueprint_GetBuiltTextureSize. z is 0 for a 2D
    texture and the depth of a volume texture."""
    try:
        size = texture.blueprint_get_built_texture_size()
        return (int(size.x), int(size.y), int(size.z))
    except Exception:
        return None


def registry_size(asset):
    """The Dimensions tag of the asset registry, "128x128x128" for a volume texture. None when the editor does
    not expose the registry."""
    try:
        registry = unreal.AssetRegistryHelpers.get_asset_registry()
        attributes = registry.get_asset_registry_attributes(asset)
        dimensions = attributes.get("Dimensions") if hasattr(attributes, "get") else None
        if dimensions is None:
            return None
        parts = [int(part) for part in str(dimensions).lower().replace("x", " ").split()]
        return parts
    except Exception:
        return None


def import_sheet(file, name, errors):
    path = CLOUD_DIR / file
    if not path.is_file():
        errors.append(f"{path} is missing: run tools/ue/cloud_noise.py with the Blender python first")
        return None
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path.as_posix())
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    importer = None
    for method in ("import_asset_tasks", "import_asset", "import_assets", "import_assets_automated"):
        candidate = getattr(tools, method, None)
        if candidate is not None:
            importer = (method, candidate)
            break
    if importer is None:
        errors.append("AssetTools has no import method; it has: " + ", ".join(sorted(dir(tools))))
        return None
    try:
        if importer[0] in ("import_asset_tasks", "import_assets", "import_assets_automated"):
            importer[1]([task])
        else:
            importer[1](task)
    except Exception as error:
        errors.append(f"{importer[0]} failed for {name}: {error!r}")
        return None
    if not task.get_editor_property("imported_object_paths"):
        errors.append(f"{name} was not imported from {file}")
        return None
    texture = assets.load_asset(f"{DEST}/{name}")
    if texture is None:
        errors.append(f"{DEST}/{name} is not loadable after the import")
    return texture


def configure(texture, name, no_mips, errors):
    set_property(texture, "srgb", False, errors, name)
    set_enum(texture, "compression_settings", ("TextureCompressionSettings",), ("TC_Grayscale", "TC_GRAYSCALE"), errors, name)
    if no_mips:
        set_enum(texture, "mip_gen_settings", ("TextureMipGenSettings",), ("TMGS_NoMipmaps", "TMGS_NO_MIPMAPS"), errors, name)
    for axis in ("address_x", "address_y"):
        set_enum(texture, axis, ("TextureAddress",), ("TA_Wrap", "TA_WRAP"), errors, name)
    set_property(texture, "never_stream", True, errors, name)
    return {
        "path": f"{DEST}/{name}",
        "srgb": bool(texture.get_editor_property("srgb")),
        "compression_settings": str(texture.get_editor_property("compression_settings")),
        "mip_gen_settings": str(texture.get_editor_property("mip_gen_settings")),
        "address_x": str(texture.get_editor_property("address_x")),
        "address_y": str(texture.get_editor_property("address_y")),
        "never_stream": bool(texture.get_editor_property("never_stream")),
        "source_size": list(read_source_size(texture) or ()),
    }


def make_volume(name, sheet_name, tile_x, tile_y, depth, errors):
    path = f"{DEST}/{name}"
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    # A volume texture does not follow a reimported sheet: always build it again.
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    if volume is None:
        volume = tools.create_asset(name, DEST, unreal.VolumeTexture, unreal.VolumeTextureFactory())
    if volume is None:
        errors.append(f"could not create the volume texture {name}")
        return None
    sheet = assets.load_asset(f"{DEST}/{sheet_name}")
    if sheet is None:
        errors.append(f"the sheet {sheet_name} of {name} is not loaded")
        return None
    # Setting the source resets the tile size (SetDefaultSource2DTileSize), so the source comes first and the
    # tile sizes afterwards: each of those changes runs UpdateSourceFromSourceTexture again.
    if not set_property(volume, "source2d_texture", sheet, errors, name):
        return None
    set_property(volume, "source2d_tile_size_x", tile_x, errors, name)
    set_property(volume, "source2d_tile_size_y", tile_y, errors, name)
    set_property(volume, "srgb", False, errors, name)
    set_enum(volume, "compression_settings", ("TextureCompressionSettings",), ("TC_Grayscale", "TC_GRAYSCALE"), errors, name)
    set_enum(volume, "address_mode", ("TextureAddress",), ("TA_WRAP", "TA_Wrap"), errors, name)
    if not assets.save_asset(path):
        errors.append(f"could not save {path}")
    size = built_size(volume) or read_source_size(volume) or registry_size(volume)
    return {
        "path": path,
        "source2d": sheet_name,
        "tile_x": int(volume.get_editor_property("source2d_tile_size_x")),
        "tile_y": int(volume.get_editor_property("source2d_tile_size_y")),
        "address_mode": str(volume.get_editor_property("address_mode")),
        "size_read_back": list(size) if size else None,
        "size_expected": [tile_x, tile_y, depth],
        "size_ok": size is not None and size[0] == tile_x and size[1] == tile_y and size[2] == depth,
    }


def main():
    errors = []
    report = {"assets": {}, "volumes": [], "volume": False}
    try:
        for file, name, width, height in SHEETS:
            texture = import_sheet(file, name, errors)
            if texture is None:
                continue
            entry = configure(texture, name, name.endswith("Sheet"), errors)
            entry["expected"] = [width, height]
            entry["built_size"] = list(built_size(texture) or ())
            entry["saved"] = bool(assets.save_asset(f"{DEST}/{name}"))
            report["assets"][name] = entry

        for name, sheet, tile_x, tile_y, depth in VOLUMES:
            made = make_volume(name, sheet, tile_x, tile_y, depth, errors)
            if made is not None:
                report["volumes"].append(made)
        report["volume"] = bool(report["volumes"]) and all(one["size_ok"] for one in report["volumes"])
    except Exception as error:  # the report must be written whatever happens
        errors.append(repr(error))
    report["errors"] = errors

    paths = [os.environ.get("MW_REPORT")]
    paths.append((REPO / "runtime" / "cache" / "reports" / "cloud_textures.json").as_posix())
    written = set()
    for path in paths:
        if not path or path in written:
            continue
        written.add(path)
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=1)


main()
