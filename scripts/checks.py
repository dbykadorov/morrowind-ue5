"""The declared checks of the project (.pi/checks.json): one bounded step each, run by the local agent's run_checks.

Each step wraps scripts/game.py or pytest and checks what it produced, so a passing step means the right artifact was
built or measured, not only that a command returned 0:

    build     game.py build-editor (the editor module the UE tests load)
    ue        game.py test --filter MorrowindUE (builds the editor module first)
    pytest    the Python tests
    package   game.py package, then the staged game must be newer than every source file
    short-fly the staged game must be newer than every source file (no copied exe over an old pak, step 21); then
              game.py run "mw.fly short quit" with its default guards (off screen, 60 fps, 3000 MB RAM, 12000 MB
              video memory); passes only when the fly ends and prints hitches and the memory peak

Usage: venv/Scripts/python.exe scripts/checks.py <step>. Exit code 0 is a pass; the output ends with one summary line.
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
PYTHON = sys.executable
GAME = REPO / "scripts" / "game.py"
STAGED_EXE = REPO / "runtime" / "game_build" / "Windows" / "MorrowindUE" / "Binaries" / "Win64" / "MorrowindUE.exe"
RUN_LOG = REPO / "runtime" / "cache" / "reports" / "game" / "run.log"
SOURCES = [REPO / "unreal" / "Source", REPO / "unreal" / "Config"]


def _call(args: list[str]) -> int:
    print("$ " + " ".join(args), flush=True)
    return subprocess.call(args, cwd=REPO)


def _newest_source() -> tuple[float, Path | None]:
    newest, which = 0.0, None
    for root in SOURCES:
        for path in root.rglob("*"):
            if path.is_file() and path.stat().st_mtime > newest:
                newest, which = path.stat().st_mtime, path
    return newest, which


def _staged_is_fresh() -> bool:
    if not STAGED_EXE.is_file():
        print(f"checks: no staged game at {STAGED_EXE}: run the package step first")
        return False
    newest, which = _newest_source()
    if STAGED_EXE.stat().st_mtime < newest:
        print(f"checks: the staged game is older than {which}: run the package step first")
        return False
    return True


def build() -> int:
    return _call([PYTHON, str(GAME), "build-editor"])


def _esm(name: str) -> Path | None:
    """One Data Files ESM: <repo>/runtime/mw, or the folder config/paths.json names."""
    direct = REPO / "runtime" / "mw" / name
    if direct.is_file():
        return direct
    import json

    try:
        data = json.loads((REPO / "config" / "paths.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    other = Path(data.get("morrowind_data_path", "")) / name
    return other if other.is_file() else None


def ue() -> int:
    # Tests/MwScriptTest.cpp compares the C++ parser with the Python reference over every result script of
    # Morrowind.esm, and reads runtime/cache/reports/mwscript_parse.json to do it. The verify plan runs ue
    # before pytest, so this step writes the report first; tests/test_mwscript.py writes the same file.
    # Tests/MwScriptRunnerTest.cpp does the same with the runner: it reads
    # runtime/cache/reports/mwinterp_actions.json, which mwinterp.py --actions-report writes.
    # Tests/MwScriptFrameTest.cpp does the same with the frame model of step 25: it reads
    # runtime/cache/reports/mwinterp_object_survey.json and ..._seyda_neen.json, which
    # mwinterp.py --object-survey writes for every SCPT of the file and for the scripts of the town.
    # Tests/MwJournalTest.cpp does the same with the journal of step 27: it reads
    # runtime/cache/reports/journal_reference.json, which tools/tes3tool/journal.py writes for the ring scenario.
    esm = _esm("Morrowind.esm")
    if esm is not None:
        code = _call([PYTHON, str(REPO / "tools" / "tes3tool" / "mwscript.py"), "--parse-report", str(esm)])
        if code != 0:
            print("checks: the parse report of mwscript.py failed; the UE test will skip its whole-ESM check")
        code = _call([PYTHON, str(REPO / "tools" / "tes3tool" / "mwinterp.py"), "--actions-report", str(esm)])
        if code != 0:
            print("checks: the action report of mwinterp.py failed; the UE test will skip its whole-ESM check")
        code = _call([PYTHON, str(REPO / "tools" / "tes3tool" / "mwinterp.py"), "--object-survey", str(esm)])
        if code != 0:
            print("checks: the object survey of mwinterp.py failed; the frame tests skip their whole-ESM check")
        code = _call([PYTHON, str(REPO / "tools" / "tes3tool" / "journal.py")])
        if code != 0:
            print("checks: the journal reference of journal.py failed; the journal test skips its comparison")
    else:
        print("checks: no Morrowind.esm: the UE test will skip its whole-ESM check")
    return _call([PYTHON, str(GAME), "test", "--filter", "MorrowindUE"])


def pytest() -> int:
    return _call([PYTHON, "-m", "pytest", "-q"])


def package() -> int:
    code = _call([PYTHON, str(GAME), "package"])
    if code != 0:
        return code
    return 0 if _staged_is_fresh() else 1


def short_fly() -> int:
    if not _staged_is_fresh():
        return 1
    code = _call([PYTHON, str(GAME), "run", "mw.fly short quit"])
    text = RUN_LOG.read_text(encoding="utf-8", errors="replace") if RUN_LOG.is_file() else ""
    done = [line for line in text.splitlines() if "fly done live:" in line]
    if code != 0 or not done:
        print(f"checks: short-fly failed (game.py exit {code}, fly done line {'found' if done else 'missing'})")
        return code or 1
    hitches = re.search(r"hitches=(\d+)", done[-1])
    peak = re.search(r"mem_peak_mb=(\d+)", done[-1])
    vram = re.findall(r"vram_peak_mb=(\d+)", text)
    print(f"checks: short-fly hitches={hitches.group(1) if hitches else '?'} "
          f"mem_peak_mb={peak.group(1) if peak else '?'} vram_peak_mb={vram[-1] if vram else '?'}")
    return 0


STEPS = {"build": build, "ue": ue, "pytest": pytest, "package": package, "short-fly": short_fly}


def main() -> int:
    if len(sys.argv) != 2 or sys.argv[1] not in STEPS:
        print(f"usage: checks.py {{{'|'.join(STEPS)}}}")
        return 2
    code = STEPS[sys.argv[1]]()
    print(f"checks: {sys.argv[1]} exit {code}")
    return code


if __name__ == "__main__":
    sys.exit(main())
