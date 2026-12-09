"""Build, test, package and run the game.

  venv/Scripts/python.exe scripts/game.py build-editor
  venv/Scripts/python.exe scripts/game.py test [--filter MorrowindUE]
  venv/Scripts/python.exe scripts/game.py package
  venv/Scripts/python.exe scripts/game.py run [--level /Game/...] [--frames N] [--start <cell>] [--mem-limit-mb 3000] [--vram-limit-mb 12000] "mw.shots quit"
  venv/Scripts/python.exe scripts/game.py quests [--set config/quest_set_all.json] [--part 30] [--retries 1] [--from-logs DIR]
  venv/Scripts/python.exe scripts/game.py pso-merge
  venv/Scripts/python.exe scripts/game.py editor-script <file.py>
"""
from __future__ import annotations

import argparse
import ctypes
import json
import os
import re
from collections import Counter
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools" / "tes3tool"))

from mods_cfg import read_mods_cfg  # noqa: E402
from paths import load_paths  # noqa: E402
from quests_report import batch_line, build_table, compare, parse_run_log, totals, write_report  # noqa: E402

STAGE_DIR = REPO / "runtime" / "game_build"
LOG_DIR = REPO / "runtime" / "cache" / "reports" / "game"
# The parts of a quest batch and their logs (runtime step 28, portion 26): the batch is run in parts because one
# long batch is killed by the memory guard when other processes hold video memory.
QUEST_DIR = LOG_DIR / "quests"
REPORT_DIR = REPO / "runtime" / "cache" / "reports"
UPROJECT = REPO / "unreal" / "MorrowindUE.uproject"
# The game starts on the island map; the interior map opens on travel. Both are cooked.
MAPS = ["/Game/World/Exterior", "/Game/World/Interior"]
# The recorded PSO cache of the game (docs/notes/2026-10-pso-cache.md): the merged file lives in the repo, package()
# copies it to the path the packaged game asks for. SM6 is the only shader format of the build (DefaultEngine.ini).
PSO_CACHE_DIR = REPO / "unreal" / "PipelineCaches"
PSO_CACHE_NAME = "MorrowindUE_PCD3D_SM6.stable.upipelinecache"


def _engine(paths, *parts) -> Path:
    return paths.ue_engine_dir.joinpath("Engine", *parts)


class _ProcessMemoryCountersEx(ctypes.Structure):
    """PROCESS_MEMORY_COUNTERS_EX of Windows (psapi): the two numbers a memory guard watches."""
    _fields_ = [("cb", ctypes.c_uint32), ("PageFaultCount", ctypes.c_uint32),
                ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t),
                ("PrivateUsage", ctypes.c_size_t)]


def process_memory_mb(pid: int) -> tuple[int, int] | None:
    """(working set, private bytes) of a process in MB, or None when they cannot be read.

    The guard watches the working set: what the process holds in RAM, the number the game itself calls mem_used_mb
    and mem_peak_mb, and the one that freezes the machine when a run grows without bound (owner, 2026-10-19). The
    private bytes say what it reserved for itself: a short fly of step 19 reserves 9 GB and holds 6.6 GB of RAM.
    None on a platform without psapi, when the process is already gone, or when the handle cannot be opened.
    """
    if sys.platform != "win32":
        return None
    counters = _ProcessMemoryCountersEx()
    counters.cb = ctypes.sizeof(counters)
    kernel32 = ctypes.windll.kernel32
    handle = kernel32.OpenProcess(0x1000 | 0x0400, False, pid)  # PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
    if not handle:
        return None
    try:
        if not ctypes.windll.psapi.GetProcessMemoryInfo(handle, ctypes.byref(counters), counters.cb):
            return None
        return (counters.WorkingSetSize // (1024 * 1024), counters.PrivateUsage // (1024 * 1024))
    finally:
        kernel32.CloseHandle(handle)


class _ProcessEntry32(ctypes.Structure):
    """PROCESSENTRY32 of the Windows Toolhelp snapshot: enough to walk the process tree."""
    _fields_ = [("dwSize", ctypes.c_uint32), ("cntUsage", ctypes.c_uint32),
                ("th32ProcessID", ctypes.c_uint32), ("th32DefaultHeapID", ctypes.c_size_t),
                ("th32ModuleID", ctypes.c_uint32), ("cntThreads", ctypes.c_uint32),
                ("th32ParentProcessID", ctypes.c_uint32), ("pcPriClassBase", ctypes.c_int32),
                ("dwFlags", ctypes.c_uint32), ("szExeFile", ctypes.c_char * 260)]


def _process_rows() -> list[tuple[int, int]]:
    """(pid, parent pid) of every process of the machine, [] when the snapshot cannot be taken."""
    if sys.platform != "win32":
        return []
    kernel32 = ctypes.windll.kernel32
    kernel32.CreateToolhelp32Snapshot.restype = ctypes.c_void_p
    snap = kernel32.CreateToolhelp32Snapshot(0x2, 0)  # TH32CS_SNAPPROCESS
    if not snap or ctypes.c_void_p(snap).value == ctypes.c_void_p(-1).value:
        return []
    entry = _ProcessEntry32()
    entry.dwSize = ctypes.sizeof(entry)
    rows = []
    try:
        if kernel32.Process32First(ctypes.c_void_p(snap), ctypes.byref(entry)):
            while True:
                rows.append((int(entry.th32ProcessID), int(entry.th32ParentProcessID)))
                if not kernel32.Process32Next(ctypes.c_void_p(snap), ctypes.byref(entry)):
                    break
    finally:
        kernel32.CloseHandle(ctypes.c_void_p(snap))
    return rows


def _tree_pids(root_pid: int) -> list[int]:
    """The process and everything it started: the staged game is launched by a small stub exe, which waits for
    the real binary under MorrowindUE/Binaries/Win64, so the memory of the run lives in the child."""
    children: dict[int, list[int]] = {}
    for pid, parent in _process_rows():
        children.setdefault(parent, []).append(pid)
    seen: list[int] = []
    stack = [root_pid]
    while stack:
        pid = stack.pop()
        if pid in seen:
            continue
        seen.append(pid)
        stack.extend(children.get(pid, []))
    return seen


def process_tree_memory_mb(pid: int) -> tuple[int, int] | None:
    """(working set, private bytes) of the process and its children in MB, or None when nothing could be read."""
    working = private = 0
    read = False
    for child in _tree_pids(pid):
        memory = process_memory_mb(child)
        if memory is None:
            continue
        read = True
        working += memory[0]
        private += memory[1]
    return (working, private) if read else None


def _kill_tree(pid: int) -> None:
    """Ends the process and its children: killing only the stub of a staged build would leave the game running."""
    if sys.platform == "win32":
        kernel32 = ctypes.windll.kernel32
        for child in reversed(_tree_pids(pid)):  # the game first, the stub after
            handle = kernel32.OpenProcess(0x0001, False, child)  # PROCESS_TERMINATE
            if handle:
                kernel32.TerminateProcess(handle, 1)
                kernel32.CloseHandle(handle)
    else:
        subprocess.run(["pkill", "-P", str(pid)], check=False)


def _spawn(cmd: list[str]):
    """Starts the game process; a seam the tests replace."""
    return subprocess.Popen(cmd)


# The number the video memory guard watches: the game prints it on its 2 s "fly mem" line, in the load summary and
# at fly end (World/MwWorldSubsystem.cpp, runtime step 19 portion 7).
VRAM_RE = re.compile(r"vram_used_mb=(-?\d+)")


def newest_vram_mb(log: Path) -> int | None:
    """The last vram_used_mb the game wrote to its log, or None when it has written none (yet).

    Only the tail of the log is read: the game is still writing it, and the line comes every 2 s. The number is what
    DXGI reports for the local video memory of the adapter the RHI draws with, so a run that wants more than the card
    has is stopped the way a run that wants more RAM is (runtime step 19, portion 7).
    """
    try:
        with open(log, "rb") as handle:
            handle.seek(0, os.SEEK_END)
            handle.seek(max(0, handle.tell() - 262144))
            text = handle.read().decode("utf-8", "replace")
    except OSError:
        return None  # the log may not exist yet in the first seconds of the run
    found = VRAM_RE.findall(text)
    return int(found[-1]) if found else None


def wait_with_mem_guard(proc, mem_limit_mb: int, timeout: int, log: Path | None = None, vram_limit_mb: int = 0) -> tuple[int, int, int, str]:
    """Waits for the game, polling its memory every second; kills it when it passes one of the limits.

    Returns (exit code, peak working-set MB, peak vram MB, reason). reason is "" when the game ended by itself,
    "mem_limit" when the RAM guard killed it, "vram_limit" when the video memory guard did and "timeout" when the
    timeout passed. A game that grows without bound must never take the machine with it (runtime step 19: a full
    mw.fly reached 10 GB of RAM); the same is true of the 16 GB card, whose limit the game itself reports as
    vram_used_mb on its 2 s "fly mem" line (runtime step 19, portion 7).
    """
    deadline = time.monotonic() + timeout
    peak_mb = 0
    vram_peak_mb = 0
    while True:
        try:
            return proc.wait(timeout=1.0), peak_mb, vram_peak_mb, ""
        except subprocess.TimeoutExpired:
            pass
        if time.monotonic() >= deadline:
            proc.kill()
            proc.wait()
            return 1, peak_mb, vram_peak_mb, "timeout"
        memory = process_tree_memory_mb(proc.pid)
        if memory is not None:
            peak_mb = max(peak_mb, memory[0])
            if mem_limit_mb > 0 and peak_mb > mem_limit_mb:
                _kill_tree(proc.pid)
                proc.wait()
                return 1, peak_mb, vram_peak_mb, "mem_limit"
        if vram_limit_mb > 0 and log is not None:
            vram_mb = newest_vram_mb(log)
            if vram_mb is not None:
                vram_peak_mb = max(vram_peak_mb, vram_mb)
                if vram_peak_mb > vram_limit_mb:
                    _kill_tree(proc.pid)
                    proc.wait()
                    return 3, peak_mb, vram_peak_mb, "vram_limit"


def _logged(cmd: list[str], log: Path, timeout: int, env: dict | None = None) -> int:
    LOG_DIR.mkdir(parents=True, exist_ok=True)
    with open(log, "w", encoding="utf-8") as out:
        return subprocess.run(cmd, stdout=out, stderr=subprocess.STDOUT, timeout=timeout,
                              env=env).returncode


def build_editor(paths) -> int:
    cmd = [str(_engine(paths, "Build", "BatchFiles", "Build.bat")), "MorrowindUEEditor", "Win64", "Development",
           f"-Project={UPROJECT}", "-WaitMutex"]
    code = _logged(cmd, LOG_DIR / "build_editor.log", 3600)
    print(f"build-editor exit code {code}, log {LOG_DIR / 'build_editor.log'}")
    return code


# The lines the automation controller writes, which is how a test run is judged. The first two are the
# defines of Engine/Source/Developer/AutomationController/Private/AutomationControllerManager.cpp:42-43
# ("these strings are parsed by Gauntlet (AutomationLogParser)"): a test emits "Test Started. Name={..}
# Path={..}" when it begins and "Test Completed. Result={..} Name={..} Path={..}" when it finishes. The last
# is the end of the queue, AutomationCommandline.cpp:503 - "// some tools parse this." and
# "**** TEST COMPLETE. EXIT CODE: %d ****", written just before the editor exits. A run whose editor crashed
# part-way stops emitting all three, so a green answer needs the marker, not only the results it happened to
# see (an earlier run counted 3 completed tests of 89 and exited 0).
TEST_STARTED_RE = re.compile(r"Test Started\. Name=\{([^}]*)\}")
TEST_COMPLETED_RE = re.compile(r"Test Completed\. Result=\{(\w+)\}\s+Name=\{([^}]*)\}")
TEST_RUN_DONE = "**** TEST COMPLETE. EXIT CODE:"


def check_test_log(text: str, exit_code: int) -> tuple[list[str], list[tuple[str, str]]]:
    """Judges the log of an automation run: (problems, results), results being (result, name) pairs.

    No problem means the run is green. The problems are named so the caller can print which one failed:
    a test that started and never completed (the editor died with it), an editor that did not exit 0, and
    a log without the end-of-run marker of the automation controller. Counting only the "Test Completed"
    lines found would call a crashed run green.
    """
    results = TEST_COMPLETED_RE.findall(text)
    completed = Counter(name for _, name in results)
    started = Counter(TEST_STARTED_RE.findall(text))
    problems = []
    never_finished = sorted((started - completed).elements())
    if never_finished:
        problems.append(f"{len(never_finished)} test(s) started and never completed: "
                        + ", ".join(never_finished[:10]))
    if exit_code != 0:
        problems.append(f"the editor process exited {exit_code}")
    if TEST_RUN_DONE not in text:
        problems.append(f"no end-of-run marker of the automation controller ({TEST_RUN_DONE} ...)")
    return problems, results


def run_tests(paths, test_filter: str) -> int:
    if build_editor(paths) != 0:
        return 1
    log = LOG_DIR / "tests.log"
    log.unlink(missing_ok=True)  # a stale log must never report green
    cmd = [str(_engine(paths, "Binaries", "Win64", "UnrealEditor-Cmd.exe")), str(UPROJECT),
           f"-ExecCmds=Automation RunTests {test_filter}; Quit", "-nullrhi", "-unattended", "-nosplash", "-nopause",
           f"-abslog={log}"]
    proc = subprocess.run(cmd, timeout=3600)
    if not log.exists():
        print(f"tests log missing after the run: {log}")
        return 1
    text = log.read_text(encoding="utf-8", errors="replace")
    problems, results = check_test_log(text, proc.returncode)
    failed = [name for result, name in results if result != "Success"]
    for result, name in results:
        print(f"{result:8} {name}")
    print(f"{len(results)} tests, {len(failed)} failed, log {log}")
    for problem in problems:
        print(f"tests: {problem}")
    return 0 if results and not failed and not problems else 1


def _stage_pso_cache() -> list[str]:
    """Copies the recorded PSO cache to the path the packaged game asks for (docs/notes/2026-10-pso-cache.md, 2.3 B).

    The game reads <stage>/MorrowindUE/Content/PipelineCaches/Windows/<name>_<format>.stable.upipelinecache with the
    plain file manager, so a loose file next to the pak is enough. The file lives in unreal/PipelineCaches, not in
    unreal/Content/PipelineCaches: the cook deletes a cooked file that sits in the project Content.
    """
    staged = []
    dst_dir = STAGE_DIR / "Windows" / "MorrowindUE" / "Content" / "PipelineCaches" / "Windows"
    for src in sorted(PSO_CACHE_DIR.glob("*.upipelinecache")):
        dst_dir.mkdir(parents=True, exist_ok=True)
        dst = dst_dir / src.name
        shutil.copyfile(src, dst)
        staged.append(f"{src.name} -> {dst}")
        print(f"staged PSO cache {staged[-1]}")
    if not staged:
        print(f"no PSO cache in {PSO_CACHE_DIR}: the build starts cold (game.py pso-merge makes one)")
    return staged


def _stage_config() -> list:
    """Copies the settings files of <repo>/config the packaged game asks for next to the archive.

    The game looks them up as <archive>/config/<name> (Data/MwPlayer.cpp and Data/MwStartState.cpp take
    FPaths::ProjectDir()/../config, the way the repository's own settings files are found), so package() puts them
    there: config/player.json for the character of the run, config/start_after_chargen.json for the state the
    character creation chain leaves (runtime step 26 portion 1), and config/quest_set_first.json for the batch of
    ids mw.quest_batch reads by a relative path (runtime step 28 portion 2).
    """
    staged = []
    dst_dir = STAGE_DIR / "Windows" / "config"
    for name in ("player.json", "start_after_chargen.json", "quest_set_first.json", "mods.example.cfg"):
        src = REPO / "config" / name
        if not src.is_file():
            print(f"no config/{name} to stage")
            continue
        dst_dir.mkdir(parents=True, exist_ok=True)
        dst = dst_dir / name
        shutil.copyfile(src, dst)
        staged.append(f"config/{name} -> {dst}")
    if staged:
        print("staged " + "; ".join(staged))
    return staged


def package(paths) -> int:
    # -WaitForUATMutex: one AutomationTool runs at a time on the machine; another package (a worktree) waits instead of
    # failing at once (AutomationTool/Program.cs:312, 465).
    cmd = [str(_engine(paths, "Build", "BatchFiles", "RunUAT.bat")), "-WaitForUATMutex", "BuildCookRun", f"-project={UPROJECT}",
           "-platform=Win64", "-clientconfig=Development", "-build", "-cook", "-stage", "-pak", "-archive",
           f"-archivedirectory={STAGE_DIR}", f"-map={'+'.join(MAPS)}", "-nop4", "-utf8output", "-unattended",
           "-noturnaround"]
    code = _logged(cmd, LOG_DIR / "package.log", 7200)
    print(f"package exit code {code}, log {LOG_DIR / 'package.log'}")
    if code == 0:
        _stage_pso_cache()
        _stage_config()
    return code


def merge_pso_caches(paths) -> int:
    """Merges the .rec.upipelinecache of the recording runs (run --record-pso) into one bundled cache.

    The merge commandlet takes two files at a time, so the runs are merged one after another into the file package()
    stages. Cache files of different builds do not merge (game version, shader platform, format version).
    """
    rec_dir = STAGE_DIR / "Windows" / "MorrowindUE" / "Saved" / "CollectedPSOs"
    recs = sorted(rec_dir.glob("*.rec.upipelinecache"), key=lambda p: p.stat().st_mtime)
    if not recs:
        print(f"no .rec.upipelinecache under {rec_dir}: run the game with run --record-pso first")
        return 1
    PSO_CACHE_DIR.mkdir(parents=True, exist_ok=True)
    out = PSO_CACHE_DIR / PSO_CACHE_NAME
    cmdlet = str(_engine(paths, "Binaries", "Win64", "UnrealEditor-Cmd.exe"))
    acc = recs[0]
    for i, rec in enumerate(recs[1:], start=1):
        # A merge never writes over one of its inputs: every step gets its own file, the last one becomes the cache.
        step = PSO_CACHE_DIR / f"merge_{i}.upipelinecache"
        cmd = [cmdlet, str(UPROJECT), "-run=MergeShaderPipelineCaches", f"{acc.as_posix()}", f"{rec.as_posix()}",
               "-Sort=MostUsed", step.as_posix(), "-unattended", "-nosplash", "-nopause"]
        code = _logged(cmd, LOG_DIR / f"pso_merge_{i}.log", 1800)
        if code != 0 or not step.is_file():
            print(f"merge of {acc.name} + {rec.name} failed (exit code {code}), see {LOG_DIR / f'pso_merge_{i}.log'}")
            return 1
        acc = step
    shutil.copyfile(acc, out)
    for step in PSO_CACHE_DIR.glob("merge_*.upipelinecache"):
        step.unlink()
    print(f"{len(recs)} recorded caches merged into {out} ({out.stat().st_size} bytes)")
    return 0


def _config(paths) -> dict:
    """config/paths.json, or {} when there is none (tests, a fresh checkout)."""
    try:
        return json.loads((paths.repo / "config" / "paths.json").read_text(encoding="utf-8"))
    except OSError:
        return {}


# The frame cap of an off-screen run (see run).
OFFSCREEN_MAX_FPS = 60


def _find_in_dirs(name: str, dirs: list[Path]) -> Path | None:
    """The file `name` of the data folders searched from the last to the first, case-insensitive (OpenMW VFS)."""
    low = name.lower()
    for d in reversed(list(dirs)):
        try:
            for f in d.iterdir():
                if f.is_file() and f.name.lower() == low:
                    return f
        except OSError:
            continue
    return None


def _mod_plan(paths, preset: str, openmw_cfg: Path | None):
    """The data folders, plugins and archives of a run (runtime step 30, portion 1b).

    classic: the Morrowind Data Files folder and the content of config/paths.json, no -MWDataDirs.
    remaster (default): the Morrowind folder first, then the data= folders of config/mods.cfg; the plugins and
    archives of that file are looked up in the data folders from the last to the first (case-insensitive). With
    --openmw-cfg the data, content and fallback-archive of that file are used in its own order. Without
    config/mods.cfg the remaster preset is classic.
    Returns (plan, error); plan is None when a data folder or a plugin is missing (error is the line to print).
    A plan is {"classic": bool, "preset": str, "dirs": [Path], "content": [str full paths], "archives": [str]}.
    """
    cfg = _config(paths)
    content_files = cfg.get("content_files", ["Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"])
    data_path = paths.data_dir
    archives = cfg_archives if (cfg_archives := cfg.get("archives")) else [
        f"{Path(n).stem}.bsa" for n in content_files if (data_path / f"{Path(n).stem}.bsa").is_file()]
    if preset == "classic":
        # A classic run never reads config/mods.cfg, so it never gets a groundcover plugin (runtime step 38 G2d).
        return {"classic": True, "preset": "classic", "dirs": [data_path], "groundcover": [],
                "content": [(data_path / n).as_posix() for n in content_files],
                "archives": [(data_path / a).as_posix() for a in archives]}, None
    src = Path(openmw_cfg) if openmw_cfg else REPO / "config" / "mods.cfg"
    mods = read_mods_cfg(src)
    if mods is None:
        if openmw_cfg:
            return None, f"mods: --openmw-cfg {src.as_posix()} does not exist"
        print("mods: no config/mods.cfg, running classic")
        return {"classic": True, "preset": "classic", "dirs": [data_path], "groundcover": [],
                "content": [(data_path / n).as_posix() for n in content_files],
                "archives": [(data_path / a).as_posix() for a in archives]}, None
    dirs = [data_path] + mods["data"] if not openmw_cfg else mods["data"]
    for d in mods["data"]:
        if not d.is_dir():
            return None, f"mods: data folder {d.as_posix()} does not exist"
    content = [(n, data_path / n) for n in content_files]
    plan_archives = [(data_path / a).as_posix() for a in archives]
    for name in mods["content"]:
        if name.lower() in {c[0].lower() for c in content}:
            continue
        found = _find_in_dirs(name, dirs)
        if found is None:
            return None, f"mods: content {name} is in no data folder"
        content.append((name, found))
    # A `groundcover=` plugin (OpenMW 0.48, Remiros' Groundcover) comes after the content in the load order: its
    # references are plants drawn without collision, not objects of the world (World/MwGroundcover.cpp).
    groundcover_paths = []
    for name in mods.get("groundcover", []):
        if name.lower() in {c[0].lower() for c in content}:
            continue
        found = _find_in_dirs(name, dirs)
        if found is None:
            return None, f"mods: groundcover {name} is in no data folder"
        content.append((name, found))
        groundcover_paths.append(found.as_posix())
    for name in mods["archives"]:
        found = _find_in_dirs(name, dirs)
        if found is None:
            return None, f"mods: archive {name} is in no data folder"
        if found.name.lower() in {Path(a).name.lower() for a in plan_archives}:
            continue  # a real openmw.cfg repeats the BSA of the Morrowind folder: index it once
        plan_archives.append(found.as_posix())
    return {"classic": False, "preset": "remaster", "dirs": dirs, "groundcover": groundcover_paths,
            "content": [p.as_posix() for _, p in content], "archives": plan_archives}, None


def run(paths, commands: list[str], frames: int | None, level: str | None, start: str | None = None, cache: bool = False, cache_textures: bool = False, cache_meshes: bool = False,
        scene: str = "vvardenfell", cache_scene: bool = False, cache_terrain: bool = False, no_cache: bool = False,
        hour: float | None = None, timescale: float | None = None, weather: str | None = None, record_pso: bool = False, window: bool = False,
        res: str = "1280x720",
        mem_limit_mb: int = 3000, vram_limit_mb: int = 12000, engine_args: list[str] | None = None,
        preset: str = "remaster", openmw_cfg: Path | None = None, menu: bool = False) -> int:
    exe = STAGE_DIR / "Windows" / "MorrowindUE.exe"
    log = LOG_DIR / "run.log"
    exec_cmds = list(commands) + ([f"mw.quit_after {frames}"] if frames else [])
    # Off screen nothing paces the frames: an easy scene ran at ~175 fps and the D3D12 driver kept ~6 MB of system
    # memory per frame, 1.5 GB/s, until the memory guard stopped the run (runtime step 19, interior "Alas Ancestral
    # Tomb"); with a window, or capped at 60 fps, the memory stays flat. So an off-screen run is capped.
    if not window:
        exec_cmds.insert(0, f"t.MaxFPS {OFFSCREEN_MAX_FPS}")
    # -MWExitOnError: a scene error ends the game with exit code 1 instead of a waiting error screen.
    # --no-cache points the game at a folder that does not exist: it must start from Data Files alone (step 9).
    cache_dir = paths.cache_dir / "_no_cache_" if no_cache else paths.cache_dir
    # The resolution of the run: the interface scale follows its height (UI/MwUiScale.cpp: 720 lines = 1.0), so a
    # frame taken at -ResY 1440 must be askable for (runtime step 21, portion 2).
    try:
        res_x, res_y = (int(P) for P in res.lower().split("x", 1))
    except ValueError:
        print(f"--res wants WxH, got '{res}'")
        return 2
    cmd = [str(exe), *([level] if level else []), f"-MWCache={cache_dir}", "-MWExitOnError", "-windowed",
           f"-ResX={res_x}", f"-ResY={res_y}", f"-abslog={log}"]
    # Runtime step 40: the start screen of spec 5 shows when the launch carries no start cell and no commands.
    # --menu puts it up anyway, so the acceptance can walk the buttons with -ExecCmds.
    if menu:
        cmd.append("-MWMenu")
    # Runs render off screen by default so the game window does not jump in front of the owner's work (owner,
    # 2026-10-19); --window shows it, for looking at the game.
    if not window:
        cmd.append("-RenderOffScreen")
    if start:
        # One argument, no quotes of our own: Windows quotes it whole and the engine re-quotes the value after '=',
        # so names with spaces, commas and apostrophes arrive intact (a shell would mangle the quotes).
        cmd.append(f"-MWStart={start}")
    # Cells come from the ESM unless --cache: the game always gets the load order.
    # The full version by default (runtime step 29): Morrowind + Tribunal + Bloodmoon, as OpenMW 0.48 loads them.
    # A "content_files" in config/paths.json still wins (the Morrowind-only preset is ["Morrowind.esm"]).
    plan, err = _mod_plan(paths, preset, openmw_cfg)
    if err:
        print(err)
        return 2
    print(f"mods: preset {plan['preset']}, data folders {len(plan['dirs'])}, "
          f"content {','.join(Path(c).name for c in plan['content'])}, "
          f"groundcover {','.join(plan.get('groundcover', [])) or '-'}, archives {len(plan['archives'])}")
    if cache:
        cmd.append("-MWCellSource=cache")
    cmd.append(f"-MWContent={','.join(plan['content'])}")
    if plan.get("groundcover"):
        # The plugins of `groundcover=` of config/mods.cfg: the game loads them with the content and draws their
        # grass as instances without collision (World/MwGroundcover.cpp). Classic never gets this argument.
        cmd.append(f"-MWGroundcover={';'.join(plan['groundcover'])}")
    # The graphics preset of the run (runtime step 31 portion 3a): World/MwGfx.cpp reads it as -MWPreset= when the
    # mw.gfx.preset cvar is empty.
    cmd.append(f"-MWPreset={plan['preset']}")
    if plan["classic"]:
        cmd.append(f"-MWData={plan['dirs'][0].as_posix()}")
    else:
        cmd.append(f"-MWDataDirs={';'.join(d.as_posix() for d in plan['dirs'])}")
    cmd.append(f"-MWArchives={','.join(plan['archives'])}")
    if cache_textures:
        cmd.append("-MWTextureSource=cache")
    if cache_meshes:
        cmd.append("-MWMeshSource=cache")
    cmd.append(f"-MWScene={scene}")
    cmd.append(f"-MWSceneFile={(paths.repo / 'config' / 'scenes' / (scene + '.json')).as_posix()}")
    # Settings file of the game: always the one of the repo, never a cached copy.
    cmd.append(f"-MWFallback={(paths.repo / 'config' / 'fallback.cfg').as_posix()}")
    # :g writes 12.0 as 12 and 7.5 as 7.5. Timescale 0 is a real value (it stops the time), so test against None.
    if hour is not None:
        cmd.append(f"-MWHour={hour:g}")
    if timescale is not None:
        cmd.append(f"-MWTimescale={timescale:g}")
    if weather is not None and weather:
        cmd.append(f"-MWWeather={weather}")
    if cache_scene:
        cmd.append("-MWSceneSource=cache")
    if cache_terrain:
        cmd.append("-MWTerrainSource=cache")
    if record_pso:
        # -logpso logs every PSO the run binds and saves them to <stage>/MorrowindUE/Saved/CollectedPSOs on a clean
        # exit (game.py pso-merge turns those files into the bundled cache).
        cmd.append("-logpso")
    if vram_limit_mb > 0:
        cmd.append(f"-MWVramLimitMb={vram_limit_mb}")
    for extra in engine_args or []:
        # An engine argument of its own, not an exec command: an ini override such as
        # -ini:Engine:[/Script/Engine.RendererSettings]:r.RayTracing=False reaches the renderer settings of the run
        # without touching config/*.ini (runtime step 19, portion 7).
        cmd.append(extra)
    if exec_cmds:
        cmd.insert(1 if not level else 2, f"-ExecCmds={','.join(exec_cmds)}")
    code, peak_mb, vram_peak_mb, reason = wait_with_mem_guard(_spawn(cmd), mem_limit_mb, 3600, log, vram_limit_mb)
    if reason == "mem_limit":
        print(f"game killed by the memory guard: working set passed {peak_mb} MB (--mem-limit-mb {mem_limit_mb});"
              f" the log ends where it stopped: {log}")
    elif reason == "vram_limit":
        print(f"game killed by the video memory guard: vram_used_mb passed {vram_peak_mb} MB"
              f" (--vram-limit-mb {vram_limit_mb}); the log ends where it stopped: {log}")
    elif reason == "timeout":
        print(f"game killed after 3600 s (peak working set {peak_mb} MB): {log}")
    else:
        print(f"game exit code {code}, peak working set watched {peak_mb} MB (limit {mem_limit_mb}),"
              f" peak vram watched {vram_peak_mb} MB (limit {vram_limit_mb})")
    lines = [line for line in log.read_text(encoding="utf-8", errors="replace").splitlines() if "LogMw" in line]
    print("\n".join(lines[-60:]))
    return code


def quest_parts(ids: list[str], part: int) -> list[list[str]]:
    """The ids of the set split into parts of at most `part` ids each; a part of 0 or less is one part."""
    part = int(part)
    if part < 1:
        return [list(ids)]
    return [ids[i:i + part] for i in range(0, len(ids), part)]


def _read_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def quests(paths, set_path: Path, part: int, retries: int, from_logs: Path | None, mem_limit_mb: int = 4000,
           save_midway: bool = False, *, res: str = "1280x720", engine_args: list[str] | None = None) -> int:
    """Runs the quest batch of a set in parts and writes the table of every quest of the survey.

    Each part is a text file of ids (the format mw.quest_batch reads) under runtime/cache/reports/game/quests/parts,
    run with the same defaults as `game.py run`; the log of the part is kept as part_NN.log. A part that exits
    non-zero or whose log has no `quest_batch: n/m` line is run again up to --retries times, and the last log of
    the part is what counts. --from-logs DIR builds the report from the part logs of DIR without starting the game.
    The previous quest_runs.json becomes quest_runs.prev.json and is the base of the diff. Exit code 0 when every
    quest of the set is PASS. The memory guard of a part is --mem-limit-mb (4000: the full version passes 3000 MB
    of working set in a batch; owner, 03.11.2026).
    """
    survey = _read_json(REPORT_DIR / "quest_survey.json")
    routes = _read_json(REPORT_DIR / "quest_routes.json")
    if not survey.get("quests"):
        print(f"no layer 1 survey: {REPORT_DIR / 'quest_survey.json'} (run tools/tes3tool/quest_survey.py first)")
        return 1
    set_path = Path(set_path)
    ids = _read_json(set_path).get("quests", [])
    runs: dict[str, dict] = {}
    retried: list[str] = []
    if from_logs:
        logs = sorted(Path(from_logs).glob("*.log"))
        if not logs:
            print(f"no part logs in {from_logs}")
            return 1
        for log in logs:
            runs.update(parse_run_log(log.read_text(encoding="utf-8", errors="replace")))
        print(f"report from {len(logs)} part logs of {from_logs}, the game was not started")
    else:
        parts_dir = QUEST_DIR / "parts"
        parts_dir.mkdir(parents=True, exist_ok=True)
        parts = quest_parts(ids, part)
        for number, chunk in enumerate(parts, 1):
            part_file = parts_dir / f"part{number:02d}.txt"
            part_file.write_text("\n".join(chunk) + "\n", encoding="utf-8")
            for attempt in range(int(retries) + 1):
                # The quest routes are built from the data without mods (decision 4): quests always run classic.
                # --save-midway (roadmap stage 9 portion S4, spec 9 point 4): the runner of MwQuestRun.cpp saves the
                # slot qmid after step floor(N/2) of every route and loads it back in the same process. The cvar is
                # set by the console before the batch starts.
                commands = (["mw.quest.savemidway 1"] if save_midway else []) + [f"mw.quest_batch {part_file.as_posix()} quit"]
                code = run(paths, commands, None, None, mem_limit_mb=mem_limit_mb, preset="classic",
                           res=res, engine_args=engine_args)
                log = LOG_DIR / "run.log"
                text = log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
                if log.is_file():
                    QUEST_DIR.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(log, QUEST_DIR / f"part_{number:02d}.log")
                batch = batch_line(text)
                # A batch that reached its end line is a result, also with exit code 1 for a failed quest; only a
                # game that crashed or was killed (no `quest_batch: n/m` line) is run again.
                if batch and "passed" in batch:
                    break
                retried.append(f"part {number:02d} attempt {attempt + 1}: exit {code}, "
                               f"{batch or 'no quest_batch: n/m line in the log'}")
            runs.update(parse_run_log(text))
            print(f"part {number:02d}: {len(chunk)} quests, batch {batch_line(text)}")
    rows = build_table(survey, routes, runs)
    previous = REPORT_DIR / "quest_runs.json"
    previous_rows = _read_json(previous).get("rows", [])
    if previous.is_file():
        shutil.copyfile(previous, REPORT_DIR / "quest_runs.json.prev")
    diff = compare(previous_rows, rows)
    json_path, text_path = write_report(rows, diff, REPORT_DIR, set_path.as_posix())
    if retried:
        print("retried parts:")
        for line in retried:
            print("  " + line)
    total = totals(rows)
    print(f"quests {len(rows)}: " + ", ".join(f"{name} {count}" for name, count in total.items() if count))
    print(f"PASS {total['PASS']} of {len(rows)}; set {len(ids)}")
    for name in ("broke", "fixed", "new"):
        print(f"{name} {len(diff[name])}: " + ", ".join(diff[name]))
    print(f"wrote {json_path} and {text_path}")
    of_set = [one for one in rows if one["id"] in set(ids)]
    return 0 if of_set and all(one["result"] == "PASS" for one in of_set) else 1


def _editor_running() -> bool:
    listed = subprocess.run(["tasklist", "/FI", "IMAGENAME eq UnrealEditor.exe", "/NH"],
                            capture_output=True, text=True, errors="replace")
    # Unknown counts as open: writing assets under a running editor is not safe.
    return listed.returncode != 0 or "unrealeditor.exe" in (listed.stdout or "").lower()


def editor_script(paths, script: Path) -> int:
    """Runs a Python script in the editor commandlet; the script writes a JSON report to MW_REPORT."""
    if _editor_running():
        print("UnrealEditor.exe is running: close the editor first")
        return 1
    report = LOG_DIR / f"{Path(script).stem}.json"
    report.parent.mkdir(parents=True, exist_ok=True)
    report.unlink(missing_ok=True)
    env = dict(os.environ, MW_REPORT=report.as_posix())
    # Forward slashes and no arguments after the script: the commandlet unescapes backslashes.
    cmd = [str(_engine(paths, "Binaries", "Win64", "UnrealEditor-Cmd.exe")), str(UPROJECT), "-run=pythonscript",
           f"-script={Path(script).resolve().as_posix()}", "-unattended", "-nosplash", "-nopause",
           "-AllowCommandletRendering"]
    code = _logged(cmd, LOG_DIR / f"{Path(script).stem}.editor.log", 3600, env)
    if not report.is_file():
        print(f"no report written (exit code {code}), see {LOG_DIR / (Path(script).stem + '.editor.log')}")
        return 1
    data = json.loads(report.read_text(encoding="utf-8"))
    print(json.dumps(data, indent=1))
    return 1 if data.get("errors") else 0


def safe_console() -> None:
    """Characters the console code page cannot show are printed as "?" instead of raising UnicodeEncodeError (the
    game log carries replies of Tribunal and Bloodmoon in their own code page; step 29)."""
    reconfigure = getattr(sys.stdout, "reconfigure", None)
    if reconfigure:
        reconfigure(errors="replace")


def materials(paths, learned: str, mem_limit_mb: int, preset: str = "remaster") -> int:
    """Bakes the normal maps of every texture of Data Files into <cache>/materials/bc5 (runtime step 33 M3b): run once after
    an install or a change of mods. With learned the colours the bake wrote to <cache>/materials/src go through a learned
    model and a second bake takes its maps: pbrify (the preset since M1c; tools/pbrify_bake.py, the CC0 models of
    vendor/pbrify/models) or deepbump (tools/deepbump_bake.py, vendor/deepbump, a separate program under GPL-3).
    The second bake reads the folder of the NormalSource of the preset, so deepbump needs -MWNormalSource=1 in the game."""
    code = run(paths, ["mw.materials_bake quit"], None, None, mem_limit_mb=mem_limit_mb, vram_limit_mb=0, preset=preset)
    if code != 0 or learned == "none":
        return code
    venvs = [REPO / "vendor" / name / "venv" / "Scripts" / "python.exe" for name in (learned, "deepbump")]
    venv_python = next((venv for venv in venvs if venv.exists()), None)
    if venv_python is None:
        print(f"materials: no venv with the model runtime ({venvs[0]}), the luminance normal maps stay")
        return 1
    tool = REPO / "tools" / ("pbrify_bake.py" if learned == "pbrify" else "deepbump_bake.py")
    code = subprocess.call([str(venv_python), "-I", "-X", "utf8", str(tool)])
    if code != 0:
        return code
    if learned == "pbrify":
        # The height maps of the parallax (runtime step 34) are the PBRify normals integrated: <cache>/materials/ph. The
        # game turns them into BC4 (<cache>/materials/bc4) when a texture first loads.
        code = subprocess.call([str(venv_python), "-I", "-X", "utf8", str(REPO / "tools" / "height_bake.py")])
        if code != 0:
            return code
    return run(paths, ["mw.materials_bake quit"], None, None, mem_limit_mb=mem_limit_mb, vram_limit_mb=0, preset=preset)


def main() -> int:
    safe_console()
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("build-editor")
    test = sub.add_parser("test")
    test.add_argument("--filter", default="MorrowindUE")
    sub.add_parser("package")
    run_parser = sub.add_parser("run")
    run_parser.add_argument("commands", nargs="*")
    run_parser.add_argument("--level")
    run_parser.add_argument("--frames", type=int)
    run_parser.add_argument("--start", help="start cell: interior name or x,y (-MWStart)")
    run_parser.add_argument("--cache", action="store_true", help="cells from the cache JSON instead of the ESM")
    run_parser.add_argument("--cache-textures", action="store_true", help="textures from the cache PNGs instead of Data Files")
    run_parser.add_argument("--scene", default="vvardenfell", help="scene of config/scenes")
    run_parser.add_argument("--cache-scene", action="store_true", help="scene from the cache instead of config/scenes and the ESM")
    run_parser.add_argument("--cache-terrain", action="store_true", help="terrain from the cache GLBs instead of LAND")
    run_parser.add_argument("--no-cache", action="store_true", help="run with a cache folder that does not exist")
    run_parser.add_argument("--cache-meshes", action="store_true", help="meshes from the cache GLBs instead of the NIFs of Data Files")
    run_parser.add_argument("--hour", type=float, help="start hour of the game clock, 0..24 (-MWHour)")
    run_parser.add_argument("--timescale", type=float, help="game seconds per real second, 0 stops the time (-MWTimescale)")
    run_parser.add_argument("--weather", help="weather of the whole run: id 0..9 or name (-MWWeather)")
    run_parser.add_argument("--record-pso", action="store_true", help="record the PSOs of the run (-logpso), see pso-merge")
    run_parser.add_argument("--window", action="store_true", help="show the game window (runs render off screen by default)")
    run_parser.add_argument("--menu", action="store_true", help="show the start screen of runtime step 40 (-MWMenu) even with commands")
    run_parser.add_argument("--res", default="1280x720", help="resolution of the run, WxH (-ResX/-ResY)")
    run_parser.add_argument("--mem-limit-mb", type=int, default=3000,
                            help="kill the game when its working set passes this many MB (0 turns the guard off)")
    run_parser.add_argument("--vram-limit-mb", type=int, default=12000,
                            help="kill the game when the vram_used_mb of its log passes this many MB (0 turns the"
                                 " guard off; exit code 3)")
    run_parser.add_argument("--preset", choices=["classic", "remaster"], default="remaster",
                            help="classic: the Morrowind folder and the ESMs of config/paths.json only; "
                                  "remaster (default): plus the data/content/fallback-archive of config/mods.cfg")
    run_parser.add_argument("--openmw-cfg", type=Path, help="read data=, content= and fallback-archive= from this"
                                                           " openmw.cfg instead of config/mods.cfg (its order is the order)")
    run_parser.add_argument("--engine-arg", action="append", default=[],
                            help="extra engine command line argument, repeatable; write it as"
                                 " --engine-arg=-ini:Engine:[/Script/Engine.RendererSettings]:r.RayTracing=False")
    quests_parser = sub.add_parser("quests")
    quests_parser.add_argument("--set", type=Path, default=REPO / "config" / "quest_set_all.json",
                               help="json set of ids to run (config/quest_set_all.json)")
    quests_parser.add_argument("--part", type=int, default=30, help="quests per batch run (30)")
    quests_parser.add_argument("--retries", type=int, default=1, help="extra tries of a part that failed (1)")
    quests_parser.add_argument("--from-logs", type=Path, help="build the report from the part logs of DIR, no game")
    quests_parser.add_argument("--res", default="1280x720", help="resolution of the Classic batch runs, WxH")
    quests_parser.add_argument("--engine-arg", action="append", default=[],
                               help="extra engine argument for each Classic batch, repeatable; use --engine-arg=-graphicsadapter=1")
    quests_parser.add_argument("--save-midway", action="store_true",
                               help="each quest saves qmid after step floor(N/2) of its route and loads it back (stage 9 S4)")
    quests_parser.add_argument("--mem-limit-mb", type=int, default=4000,
                               help="kill a part when the working set of the game passes this many MB (4000)")
    materials_parser = sub.add_parser("materials", help="bake the normal maps of the remaster into the cache")
    materials_parser.add_argument("--learned", choices=["pbrify", "deepbump", "none"], default="pbrify",
                                  help="then learned normal maps by this model and a second bake")
    materials_parser.add_argument("--mem-limit-mb", type=int, default=48000)
    materials_parser.add_argument("--preset", choices=["classic", "remaster"], default="remaster")
    sub.add_parser("pso-merge")
    script = sub.add_parser("editor-script")
    script.add_argument("script", type=Path)
    args = parser.parse_args()
    paths = load_paths()
    if args.command == "build-editor":
        return build_editor(paths)
    if args.command == "test":
        return run_tests(paths, args.filter)
    if args.command == "package":
        return package(paths)
    if args.command == "quests":
        return quests(paths, args.set, args.part, args.retries, args.from_logs, args.mem_limit_mb, args.save_midway,
                      res=args.res, engine_args=args.engine_arg)
    if args.command == "materials":
        return materials(paths, args.learned, args.mem_limit_mb, args.preset)
    if args.command == "pso-merge":
        return merge_pso_caches(paths)
    if args.command == "editor-script":
        return editor_script(paths, args.script)
    return run(paths, args.commands, args.frames, args.level, args.start, args.cache, args.cache_textures, args.cache_meshes,
               args.scene, args.cache_scene, args.cache_terrain, args.no_cache,
               hour=args.hour, timescale=args.timescale, weather=args.weather, record_pso=args.record_pso, window=args.window,
               res=args.res,
               mem_limit_mb=args.mem_limit_mb, vram_limit_mb=args.vram_limit_mb, engine_args=args.engine_arg,
               preset=args.preset, openmw_cfg=args.openmw_cfg, menu=args.menu)


if __name__ == "__main__":
    sys.exit(main())
