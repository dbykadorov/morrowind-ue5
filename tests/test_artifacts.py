"""Checks over pipeline outputs. Run after `tools/pipeline.py build`."""
import json
import os

import pytest

import glb_info
import scene as scene_module
from convert_meshes import converted_glb, model_cache_paths, sidecar_path
from terrain import terrain_glb_path
from scene import cell_file_name, scene_models, skip_set

pytestmark = pytest.mark.artifacts

SHIP = "x/ex_de_ship.nif"


def unavailable(reason):
    """`pipeline.py verify` demands the artifacts; a plain pytest run only skips."""
    if os.environ.get("MW_ARTIFACTS_REQUIRED") == "1":
        pytest.fail(reason)
    pytest.skip(reason)


@pytest.fixture(scope="module")
def scene(project_paths):
    return scene_module.load_scene(project_paths.repo, "seyda_neen")


@pytest.fixture(scope="module")
def cells(project_paths, scene):
    docs = []
    for grid_x, grid_y in pipeline.scene_cells(scene, project_paths):
        path = project_paths.cells_dir / cell_file_name(grid_x, grid_y)
        if not path.is_file():
            unavailable("cell cache not built: run tools/pipeline.py extract")
        docs.append(json.loads(path.read_text(encoding="utf-8")))
    return docs


import materials
import pipeline


@pytest.fixture(scope="module")
def plan(project_paths, scene, cells):
    sidecars = pipeline.load_sidecars(
        scene, project_paths, scene_models(cells, skip_set(scene)),
        [[doc["grid"]["x"], doc["grid"]["y"]] for doc in cells if doc.get("land")],
    )
    if not sidecars:
        unavailable("no converted models: run tools/pipeline.py convert")
    return materials.plan_materials(sidecars, project_paths)


def test_every_scene_texture_was_converted(scene, plan):
    allowed = scene_module.allowed_textures(scene)
    assert [key for key in plan["missing_textures"] if key not in allowed] == []


def test_ship_glb_follows_the_coordinate_contract(project_paths):
    glb = model_cache_paths(project_paths, SHIP)[1]
    if not glb.is_file():
        unavailable("ship not converted: run tools/pipeline.py convert")
    assert not glb_info.has_rotated_mesh_node(glb)
    lo, hi = glb_info.glb_world_bounds(glb)
    assert any(h > l for l, h in zip(lo, hi))


def test_every_scene_model_is_converted(project_paths, scene, cells):
    allowed = {scene_module.model_key(m) for m in scene["allowed_missing_models"]}
    missing = [k for k in scene_models(cells, skip_set(scene)) if converted_glb(project_paths, k) is None and k not in allowed]
    assert missing == []


def test_every_land_cell_has_a_terrain_glb(project_paths, cells):
    absent = []
    for doc in cells:
        if doc.get("land"):
            glb = terrain_glb_path(project_paths, doc["grid"]["x"], doc["grid"]["y"])
            if not glb.is_file() or not sidecar_path(glb).is_file():
                absent.append(f"{doc['grid']['x']},{doc['grid']['y']}")
    assert absent == [], "terrain GLB or its materials sidecar missing for cells: " + ", ".join(absent) + "; run tools/pipeline.py convert"


def test_scene_description_is_in_the_cache(project_paths, scene):
    path = project_paths.cache_dir / "scenes" / f"{scene['name']}.json"
    if not path.is_file():
        unavailable("scene description not written: run tools/pipeline.py extract")
    written = json.loads(path.read_text(encoding="utf-8"))
    index = written.pop("index")  # the index depends on the ESM, the rest is derived from the config
    assert written == {k: v for k, v in scene_module.scene_description(scene).items() if k != "index"}
    assert set(index) == {"interiors", "exterior_names"}


def test_foliage_is_masked_and_glass_is_translucent(plan):
    modes = {spec["texture"]: spec["mode"] for spec in plan["instances"].values()}
    assert modes["tx_bc_leaves_02"] == "mask"
    assert modes["tx_window_pane"] == "blend"
    assert modes["tx_bc_bark_02"] == "opaque"


def test_terrain_has_one_slot_per_land_texture(project_paths, plan):
    slots = plan["assignments"]["terrain/terrain_-2_-9.glb"]
    assert len(slots) == 8
    assert all(name is not None for name in slots.values())


def test_project_enables_the_water_plugin(project_paths):
    project = json.loads(project_paths.uproject.read_text(encoding="utf-8"))
    plugins = {plugin["Name"]: plugin["Enabled"] for plugin in project["Plugins"]}
    assert plugins.get("Water") is True


def test_project_renders_with_sm6_lumen_and_virtual_shadows(project_paths):
    # Without these lines the engine falls back to SM5, where Lumen and virtual shadow maps are off.
    engine_ini = project_paths.uproject.parent / "Config" / "DefaultEngine.ini"
    lines = engine_ini.read_text(encoding="utf-8").splitlines()
    for expected in (
        "DefaultGraphicsRHI=DefaultGraphicsRHI_DX12",
        "+D3D12TargetedShaderFormats=PCD3D_SM6",
        "r.DynamicGlobalIlluminationMethod=1",
        "r.ReflectionMethod=1",
        "r.GenerateMeshDistanceFields=True",
        "r.Shadow.Virtual.Enable=1",
        "r.RayTracing=True",
        "r.SkinCache.CompileShaders=True",
        "r.Lumen.HardwareRayTracing=True",
    ):
        assert expected in lines, expected


def test_project_starts_in_the_world_map(project_paths):
    engine_ini = project_paths.uproject.parent / "Config" / "DefaultEngine.ini"
    lines = engine_ini.read_text(encoding="utf-8").splitlines()
    assert "GameDefaultMap=/Game/World/Exterior.Exterior" in lines
    assert (project_paths.uproject.parent / "Content" / "World" / "Exterior.umap").is_file()


def test_project_travels_between_the_island_and_interior_maps(project_paths):
    config = project_paths.uproject.parent / "Config"
    engine = config.joinpath("DefaultEngine.ini").read_text(encoding="utf-8").splitlines()
    game = config.joinpath("DefaultGame.ini").read_text(encoding="utf-8").splitlines()
    assert "GameInstanceClass=/Script/MorrowindUE.MwGameInstance" in engine
    assert '+MapsToCook=(FilePath="/Game/World/Interior")' in game
    # The interior water is a plane of the engine's basic shapes, loaded by path: cooked only if listed.
    assert '+DirectoriesToAlwaysCook=(Path="/Engine/BasicShapes")' in game
    content = project_paths.uproject.parent / "Content" / "World"
    assert (content / "Interior.umap").is_file()
    assert (content / "Materials" / "M_InteriorWater.uasset").is_file()
