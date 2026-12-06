"""Every model the creatures and the body parts of the load order need, as "meshes/..." paths.

The CREA and BODY records are read as actor_survey.py reads them: every esm of the load order in order, a later
file replacing the record with the same lower-cased id. The MODL of each merged record becomes a lower case path
under meshes/ (_model_path of actor_survey), and the two base skeletons of the NPCs are added: the game hangs
the parts of an actor on meshes/base_anim.nif or meshes/base_anim_female.nif.

Run from repo root (the load order is config/paths.json "content_files", Morrowind.esm when it has no such key):
  python tools/tes3tool/actor_models.py
The sorted list, one path per line, goes to runtime/cache/reports/actor_models.txt; the count is printed.
tools/tes3tool/skeleton_reference.py reads these paths to make the reference of mw.verify_skeletons.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from actor_survey import _model_path, parse_body_part, parse_creature
from esm_reader import read_record

# The skeletons every NPC part is attached to; a creature carries its own skeleton.
BASE_ANIM_MODELS = ("meshes/base_anim.nif", "meshes/base_anim_female.nif")
REPORT = Path("runtime/cache/reports/actor_models.txt")
DEFAULT_ESMS = ["Morrowind.esm"]


def actor_records(esm_paths) -> dict:
    """The merged CREA and BODY records of the files in load order: lower-cased id -> parsed record."""
    creatures, bodies = {}, {}
    for path in map(Path, esm_paths):
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "CREA":
                    parsed = parse_creature(data)
                    creatures[parsed["id"].lower()] = parsed
                elif rec_type == "BODY":
                    parsed = parse_body_part(data)
                    bodies[parsed["id"].lower()] = parsed
    return {"creatures": creatures, "bodies": bodies}


def model_paths(records) -> list:
    """The distinct model paths of the merged records plus the base skeletons, sorted."""
    models = set(BASE_ANIM_MODELS)
    for rec in list(records["creatures"].values()) + list(records["bodies"].values()):
        if rec["model"]:
            models.add(_model_path(rec["model"]))
    return sorted(models)


def actor_models(esm_paths) -> list:
    """The sorted model paths of the CREA and BODY records of the files in load order."""
    return model_paths(actor_records(esm_paths))


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    esms = paths.get("content_files", DEFAULT_ESMS)
    records = actor_records([data_dir / name for name in esms])
    models = model_paths(records)
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else REPORT
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(("\n".join(models) + "\n").encode("utf-8"))
    print(f"actor_models esms={len(esms)} creatures={len(records['creatures'])} bodies={len(records['bodies'])} "
          f"models={len(models)} out={out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
