"""Every NPC_ of the load order and the body it resolves to, checked against the files of Data Files.

bodies.py dresses an NPC from the BODY records of its race and sex, chooses the skeleton it is skinned to (the
beast races take base_animkna.nif, a record with a model of its own takes that model) and scales it by the height
and the weight of its race. This tool runs that rule over every NPC_ record of the load order and reports the
NPCs that do not resolve: a part no BODY record covers, a model that is not in the files, a skeleton that is not
in the files, an NPC whose race has no RACE record.

Run from repo root:
  python tools/tes3tool/npc_bodies.py [out.txt]
The report goes to runtime/cache/reports/npc_bodies.txt: one line per NPC that fails, and a summary line.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from actor_survey import parse_body_part, parse_npc, parse_race
from bodies import find_race, npc_parts, npc_scale, npc_skeleton
from datafiles import DataFiles
from esm_reader import read_record

REPORT = Path("runtime/cache/reports/npc_bodies.txt")
DEFAULT_ESMS = ["Morrowind.esm"]


def merged_records(esm_paths) -> dict:
    """The merged NPC_, BODY and RACE records of the files in load order: lower-cased id -> parsed record."""
    npcs, bodies, races = {}, {}, {}
    for path in map(Path, esm_paths):
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "NPC_":
                    parsed = parse_npc(data)
                    npcs[parsed["id"].lower()] = parsed
                elif rec_type == "BODY":
                    parsed = parse_body_part(data)
                    bodies[parsed["id"].lower()] = parsed
                elif rec_type == "RACE":
                    parsed = parse_race(data)
                    races[parsed["id"].lower()] = parsed
    return {"npcs": npcs, "bodies": bodies, "races": races}


def check_npc(npc: dict, bodies: list, race: dict, exists) -> dict:
    """What the rules of bodies.py make of one NPC_, and why it may not be enough to draw it.

    exists(path) tells whether Data Files has that mesh. The failures are the reasons an NPC would not be built:
    no part at all, a part whose model is missing, a skeleton that is missing, a race with no record.
    """
    parts = npc_parts(npc, bodies)
    skeleton = npc_skeleton(npc, race)
    scale = npc_scale(race, bool(npc.get("female")))
    failures = []
    if not race:
        failures.append(f"no race {npc.get('race') or ''}")
    if not parts:
        failures.append("no parts")
    for part in parts:
        if not part["model"]:
            failures.append(f"no model {part['body']}")
        elif not exists(part["model"]):
            failures.append(f"no model {part['model']}")
    if not exists(skeleton):
        failures.append(f"no skeleton {skeleton}")
    return {"id": npc["id"], "race": npc.get("race", ""), "female": bool(npc.get("female")),
            "model": npc.get("model", ""), "skeleton": skeleton, "parts": len(parts),
            "models": sorted({part["model"] for part in parts}), "scale": scale,
            "failures": failures}


def check_all(records: dict, exists) -> dict:
    """The check of every NPC_ of the load order: counts, the distinct models, and the NPCs that fail."""
    body_list = list(records["bodies"].values())
    results = [check_npc(npc, body_list, find_race(records["races"], npc.get("race", "")), exists)
               for npc in sorted(records["npcs"].values(), key=lambda n: n["id"].lower())]
    failed = [result for result in results if result["failures"]]
    models = set()
    for result in results:
        models.update(result["models"])
        models.add(result["skeleton"])
    return {"npcs": len(results), "built": len(results) - len(failed), "failed": len(failed),
            "races": len(records["races"]), "body_records": len(records["bodies"]),
            "models": len(models), "parts": sum(result["parts"] for result in results),
            "failures": [{"id": result["id"], "skeleton": result["skeleton"], "parts": result["parts"],
                          "reasons": result["failures"]} for result in failed]}


def report_lines(summary: dict) -> list:
    lines = [f"npcs={summary['npcs']} built={summary['built']} failed={summary['failed']} "
             f"races={summary['races']} bodies={summary['body_records']} parts={summary['parts']} "
             f"models={summary['models']}"]
    for failure in summary["failures"]:
        lines.append(f"FAILED {failure['id']}: {', '.join(failure['reasons'])}")
    return lines


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    esms = paths.get("content_files", DEFAULT_ESMS)
    records = merged_records([data_dir / name for name in esms])
    files = DataFiles(data_dir)

    def exists(rel_path: str) -> bool:
        return files.read(str(rel_path).replace("/", "\\")) is not None

    summary = check_all(records, exists)
    lines = report_lines(summary)
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else REPORT
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
    print(lines[0])
    for line in lines[1:21]:
        print(line)
    print(f"npc_bodies out={out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
