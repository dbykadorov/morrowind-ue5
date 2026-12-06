"""Creates the Material Parameter Collection MPC_MW_Wind of runtime step 38 G2c.

Run with the editor closed, before tools/ue/sway_material.py (the sway materials read their wind from it):
  venv/Scripts/python.exe scripts/game.py editor-script tools/ue/wind_collection.py

One collection for the whole world: WindStrength, WindDirX, WindDirY. World/MwWind.cpp writes it once a frame when
the smoothed wind moved, instead of writing three scalars into every one of the 1529-2013 dynamic plant materials.
"""
import json
import os

import unreal

COLLECTION_DIR = "/Game/World/Materials"
COLLECTION_NAME = "MPC_MW_Wind"
COLLECTION_PATH = f"{COLLECTION_DIR}/{COLLECTION_NAME}"
SCALARS = (
    ("WindStrength", 0.0),
    ("WindDirX", 1.0),
    ("WindDirY", 0.0),
)


def existing():
    if unreal.EditorAssetLibrary.does_asset_exist(COLLECTION_PATH):
        return unreal.EditorAssetLibrary.load_asset(COLLECTION_PATH)
    return None


def create(errors):
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    factory_class = getattr(unreal, "MaterialParameterCollectionFactoryNew", None)
    asset_class = getattr(unreal, "MaterialParameterCollection", None)
    if factory_class is None or asset_class is None:
        errors.append("this engine exposes no MaterialParameterCollection / MaterialParameterCollectionFactoryNew in Python")
        return None
    try:
        factory = factory_class()
        collection = tools.create_asset(COLLECTION_NAME, COLLECTION_DIR, asset_class, factory)
    except Exception as error:
        errors.append(f"AssetTools.create_asset with MaterialParameterCollectionFactoryNew: {error!r}")
        return None
    if collection is None:
        errors.append("create_asset returned nothing")
        return None
    return collection


def set_scalars(collection, errors):
    """Fill the scalar parameters of the collection and read them back."""
    try:
        parameters = collection.get_editor_property("scalar_parameters")
    except Exception as error:
        errors.append(f"cannot read scalar_parameters of {COLLECTION_NAME}: {error!r}")
        return None
    wanted = {name: value for name, value in SCALARS}
    found = {}
    for parameter in parameters or []:
        found[str(parameter.get_editor_property("parameter_name"))] = float(parameter.get_editor_property("default_value"))
    missing = [name for name in wanted if name not in found]
    if missing:
        struct_class = getattr(unreal, "CollectionScalarParameter", None)
        if struct_class is None:
            errors.append("this engine exposes no CollectionScalarParameter struct in Python")
            return found
        built = list(parameters or [])
        for name in missing:
            parameter = struct_class()
            parameter.set_editor_property("parameter_name", name)
            parameter.set_editor_property("default_value", wanted[name])
            built.append(parameter)
        try:
            collection.set_editor_property("scalar_parameters", built)
        except Exception as error:
            errors.append(f"cannot set scalar_parameters of {COLLECTION_NAME}: {error!r}")
            return found
    try:
        parameters = collection.get_editor_property("scalar_parameters")
    except Exception as error:
        errors.append(f"cannot read the collection back: {error!r}")
        return found
    found = {str(p.get_editor_property("parameter_name")): float(p.get_editor_property("default_value")) for p in parameters or []}
    for name, value in wanted.items():
        if found.get(name) != value:
            errors.append(f"{COLLECTION_NAME}: scalar {name} reads back {found.get(name)}, expected {value}")
    return found


def main():
    errors = []
    collection = existing()
    created = collection is None
    if collection is None:
        collection = create(errors)
    read_back = set_scalars(collection, errors) if collection is not None else None
    if collection is not None:
        try:
            unreal.MaterialEditingLibrary.recompile_material(collection)
        except Exception:
            # A collection is not a material: recompiling it is not needed, only the materials that use it.
            pass
        if not unreal.EditorAssetLibrary.save_asset(COLLECTION_PATH):
            errors.append(f"could not save {COLLECTION_PATH}")
    with open(os.environ["MW_REPORT"], "w", encoding="utf-8") as report:
        json.dump({
            "errors": errors,
            "created": created,
            "path": COLLECTION_PATH if collection is not None else None,
            "class": str(collection.get_class().get_name()) if collection is not None else None,
            "scalars": read_back,
        }, report, indent=1)


main()
