#!/usr/bin/env python3
"""Every creature reference of one ESM through the leveled rule of leveled.py (runtime step 15).

Run from repo root (the ESM comes from config/paths.json):
  venv/Scripts/python.exe tools/tes3tool/leveled_creatures.py [--esm Morrowind.esm] [--level 1]

The report goes to runtime/cache/reports/leveled_creatures.txt: how many of the creature references of the
file end up at a CREA record, at nothing (the chance of the list, or no entry of it reaches the level of the
player), at a NPC_ record (the cattle of the creature lists) and at a failure (the picked id names no record),
and one line for every failure.

Every reference gets its own generator, seeded by the cell and the id of the reference (leveled.reference_seed),
so the same cell gives the same creatures every time it loads and the counts of this report are the counts the
game will see.
"""
from __future__ import annotations

import argparse
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import creature_survey  # noqa: E402
import leveled  # noqa: E402
from paths import load_paths  # noqa: E402

REPORT = Path("runtime/cache/reports/leveled_creatures.txt")
DEFAULT_ESM = "Morrowind.esm"


def walk(esm_path: Path, level: int = leveled.PLAYER_LEVEL_NEW_GAME) -> dict:
    """Resolve every creature reference of one ESM at one player level."""
    esm_path = Path(esm_path)
    if not esm_path.is_file():
        raise leveled.LeveledError(f"{esm_path} not found")
    store = leveled.Store.from_esm(esm_path)
    cells = creature_survey.all_cells(esm_path)

    kinds: Counter = Counter()
    whys: Counter = Counter()
    lists_used: Counter = Counter()
    per_list: dict = {}
    picked: Counter = Counter()
    nested = Counter()
    failures: list = []
    refs = 0
    for key in sorted(cells):
        cell = cells[key]
        for ref in cell["refs"]:
            base = ref["base_id"]
            if store.kind_of(base) not in (leveled.TYPE_CREATURE, leveled.TYPE_LIST):
                continue
            refs += 1
            lists_used[base.lower()] += 1
            outcomes = per_list.setdefault(base.lower(), Counter())
            pick = leveled.resolve_cell_reference(key, ref["id"], base, store, level)
            kinds[pick["kind"]] += 1
            outcomes[pick["kind"]] += 1
            if pick["why"]:
                whys[pick["why"]] += 1
            if pick["depth"] > 0:
                nested[pick["depth"]] += 1
            if pick["kind"] == leveled.KIND_CREATURE:
                picked[pick["id"].lower()] += 1
            if pick["kind"] in (leveled.KIND_FAIL, leveled.KIND_NPC):
                failures.append({"cell": key, "kind": cell["kind"], "ref": ref["id"], "list": base,
                                 "picked": pick["id"], "why": pick["why"] or "names_a_npc_record",
                                 "pick_kind": pick["kind"]})
    def candidates(list_rec: dict, at_level: int, all_levels: bool) -> frozenset:
        """The candidate ids of one list at one level, with and without the all levels flag.

        The all levels flag of a creature list is DATA bit 0x01 (CreatureLevList::AllLevels of
        vendor/OpenMW-src/loadlevlist.hpp). Counting where the two sets differ says what that bit is worth for
        this file at this player level.
        """
        highest = 0
        for entry in list_rec["entries"]:
            if entry["level"] > highest and entry["level"] <= at_level:
                highest = entry["level"]
        return frozenset(entry["id"] for entry in list_rec["entries"]
                         if at_level >= entry["level"] and (all_levels or entry["level"] == highest))

    flag_lists = sum(1 for rec in store.lists.values()
                     if candidates(rec, level, True) != candidates(rec, level, False))
    flag_refs = sum(count for name, count in lists_used.items()
                    if name in store.lists
                    and candidates(store.lists[name], level, True) != candidates(store.lists[name], level, False))
    return {
        "esm": esm_path.name,
        "level": level,
        "cells": len(cells),
        "refs": refs,
        "direct": sum(1 for key in cells for ref in cells[key]["refs"]
                      if store.kind_of(ref["base_id"]) == leveled.TYPE_CREATURE),
        "kinds": kinds,
        "whys": whys,
        "lists_used": lists_used,
        "per_list": per_list,
        "picked": picked,
        "nested": nested,
        "failures": failures,
        "flag_lists": flag_lists,
        "flag_refs": flag_refs,
        "store": {"creatures": len(store.creatures), "lists": len(store.lists), "npcs": len(store.npcs),
                  "lists_all_levels": sum(1 for rec in store.lists.values()
                                          if rec["flags"] & leveled.LEVC_FLAG_ALL_LEVELS)},
    }


def render(result: dict) -> str:
    kinds, whys = result["kinds"], result["whys"]
    lines = [
        f"leveled creatures of {result['esm']} (runtime step 15)",
        "",
        "Made by `tools/tes3tool/leveled_creatures.py`. The rule is `getLevelledItem` of",
        "`vendor/OpenMW-src/levelledlist.hpp` read with creature=true, as `tools/tes3tool/leveled.py` and",
        "`Data/MwLeveled.h` implement it: with the NNAM chance of the list nothing is picked; else the",
        "candidates are the entries whose level the player reaches, and unless the list carries the all",
        "levels flag only the entries of the highest such level are candidates; one candidate is picked at",
        "random, and a candidate that names another list is resolved the same way with the same generator.",
        "",
        f"player level={result['level']} (a new game, the owner's answer to question 1 of the step 15 spec);",
        "the generator of a reference is seeded by FNV-1a 64 of \"<cell>/<reference id>\", so a cell keeps its",
        "creatures from one load to the next.",
        "",
        "The all levels flag of a creature list is DATA bit 0x01 of the LEVC record: loadlevlist.hpp gives",
        "CreatureLevList only AllLevels = 0x01 (\"Calculate from all levels <= player level, not just the",
        "closest below player\"), while an item list carries Each = 0x01 and AllLevels = 0x02, and the rule of",
        "levelledlist.hpp reads the flag of the list type it is given.",
        f"Over this file the DATA value of a LEVC record is 1 ({result['store']['lists_all_levels']} lists,",
        f"AllLevels set) or 0 ({result['store']['lists'] - result['store']['lists_all_levels']} lists).",
        f"At player level {result['level']} the flag changes the candidate set of {result['flag_lists']} of",
        f"the {result['store']['lists']} lists, and so of {result['flag_refs']} references: no entry of this",
        "file stands below level 1, so at that level every entry the player reaches has the same level and",
        "both rules pick out of the same set. The bit decides which creature a reference gets at a higher",
        "player level, where the entries of the low levels would otherwise be crowded out by the highest one.",
        "",
        "## Counts",
        "",
        f"cells={result['cells']}",
        f"creature_references={result['refs']}",
        f"  of a CREA record (no list)={result['direct']}",
        f"  of a LEVC list={result['refs'] - result['direct']}",
        f"resolve_to_creature={kinds[leveled.KIND_CREATURE]}",
        f"resolve_to_none={kinds[leveled.KIND_NONE]}",
        f"resolve_to_npc={kinds[leveled.KIND_NPC]}",
        f"failed={kinds[leveled.KIND_FAIL]}",
        "",
        "Why a reference picked nothing, and why a reference failed:",
    ]
    for why, count in sorted(whys.items(), key=lambda kv: (-kv[1], kv[0])):
        lines.append(f"  {why}={count}")
    lines += ["", "Nested lists (a list entry that names another list):"]
    for depth in sorted(result["nested"]):
        lines.append(f"  depth={depth} references={result['nested'][depth]}")
    lines += ["", "Records the file holds:",
              f"  CREA={result['store']['creatures']} LEVC={result['store']['lists']} "
              f"NPC_={result['store']['npcs']}",
              f"  LEVC with the all levels flag (DATA bit 0x01)={result['store']['lists_all_levels']}",
              f"  lists whose candidates the flag changes at this level={result['flag_lists']}",
              f"  references naming such a list={result['flag_refs']}"]
    lines += ["", f"Lists a reference names={len(result['lists_used'])}",
              f"distinct creatures picked={len(result['picked'])}"]
    lines += ["", "## The ten lists a reference names the most often", "",
              "list,references,creature,none,npc,fail"]
    for name, count in result["lists_used"].most_common(10):
        outcomes = result["per_list"][name]
        lines.append(f"{name},{count},{outcomes[leveled.KIND_CREATURE]},{outcomes[leveled.KIND_NONE]},"
                     f"{outcomes[leveled.KIND_NPC]},{outcomes[leveled.KIND_FAIL]}")
    lines += ["", "## The ten creatures picked the most often", ""]
    for name, count in result["picked"].most_common(10):
        lines.append(f"  {name}={count}")
    lines += ["", f"## Failures and creature list entries that name a NPC_ record ({len(result['failures'])})", ""]
    for item in result["failures"]:
        lines.append(f"  cell={item['cell']} ref={item['ref']} names={item['list']} "
                     f"picked={item['picked']} why={item['why']}")
    if not result["failures"]:
        lines.append("  (none)")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esm", default=DEFAULT_ESM, help="the ESM to walk (default Morrowind.esm)")
    parser.add_argument("--data", default=None, help="the Data Files folder (default config/paths.json)")
    parser.add_argument("--level", type=int, default=leveled.PLAYER_LEVEL_NEW_GAME,
                        help="the level of the player the lists are resolved against (default 1)")
    parser.add_argument("--out", default=str(REPORT))
    args = parser.parse_args(argv)

    data_dir = Path(args.data) if args.data else load_paths().data_dir
    result = walk(data_dir / args.esm, args.level)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(render(result), encoding="utf-8", newline="\n")
    kinds = result["kinds"]
    print(f"leveled_creatures esm={result['esm']} level={result['level']} refs={result['refs']} "
          f"creature={kinds[leveled.KIND_CREATURE]} none={kinds[leveled.KIND_NONE]} "
          f"npc={kinds[leveled.KIND_NPC]} failed={kinds[leveled.KIND_FAIL]} out={out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
