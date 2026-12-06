import subprocess
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import game  # noqa: E402


class Paths:
    ue_engine_dir = Path("C:/UE")
    cache_dir = Path("C:/cache")
    # run() always passes the load order: a repo without config/paths.json gives the default Morrowind.esm.
    repo = Path("C:/no-repo")
    data_dir = Path("C:/mw")


class FakeProc:
    """The game process of the tests: it ends at once with the code asked for, and says whether it was killed."""

    def __init__(self, code: int):
        self.code = code
        self.killed = False
        self.pid = 4242

    def wait(self, timeout=None):
        return self.code

    def kill(self):
        self.killed = True


class GrowingProc(FakeProc):
    """A game process that never ends and keeps growing: what the memory guard must stop."""

    def __init__(self, code: int, polls: int = 1):
        super().__init__(code)
        self.polls = polls

    def wait(self, timeout=None):
        if self.killed or self.polls <= 0:
            return self.code
        self.polls -= 1
        raise subprocess.TimeoutExpired(["game"], timeout)


def fake_spawn(monkeypatch, tmp_path, code=0, log_text=""):
    """Replaces the start of the game process: the command is kept, the log is written, the process ends at once."""
    seen = {}

    def spawn(cmd):
        seen["cmd"] = cmd
        (tmp_path / "run.log").write_text(log_text, encoding="utf-8")
        return FakeProc(code)

    monkeypatch.setattr(game, "_spawn", spawn)
    return seen


def test_editor_script_refuses_while_the_editor_is_open(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "_editor_running", lambda: True)
    called = []
    monkeypatch.setattr(game, "_logged", lambda *a: called.append(a) or 0)
    assert game.editor_script(Paths(), tmp_path / "x.py") == 1
    assert called == []


def test_editor_script_runs_the_commandlet_with_rendering(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "_editor_running", lambda: False)
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    seen = {}

    def fake_logged(cmd, log, timeout, env=None):
        seen.update(cmd=cmd, env=env)
        Path(env["MW_REPORT"]).write_text('{"errors": []}', encoding="utf-8")
        return 0

    monkeypatch.setattr(game, "_logged", fake_logged)
    assert game.editor_script(Paths(), tmp_path / "x.py") == 0
    assert "-run=pythonscript" in seen["cmd"]
    assert "-AllowCommandletRendering" in seen["cmd"]
    assert any(arg.startswith("-script=") and arg.endswith("/x.py") for arg in seen["cmd"])


def test_editor_script_fails_on_errors_in_the_report(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "_editor_running", lambda: False)
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)

    def fake_logged(cmd, log, timeout, env=None):
        Path(env["MW_REPORT"]).write_text('{"errors": ["boom"]}', encoding="utf-8")
        return 0

    monkeypatch.setattr(game, "_logged", fake_logged)
    assert game.editor_script(Paths(), tmp_path / "x.py") == 1


def test_run_asks_the_game_to_exit_on_a_scene_error(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=1, log_text="LogMw: Error: boom\n")
    assert game.run(Paths(), [], None, None) == 1
    assert "-MWExitOnError" in seen["cmd"]


def test_run_passes_a_start_cell_as_one_argument(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    name = "Vivec, Foreign Quarter Canalworks's"
    assert game.run(Paths(), ["mw.shots quit"], None, None, start=name) == 0
    # One list element: Windows quotes it whole, the engine re-quotes the value after '=' (FCommandLine::BuildFromArgV).
    assert f"-MWStart={name}" in seen["cmd"]
    assert "-ExecCmds=t.MaxFPS 60,mw.shots quit" in seen["cmd"]


def test_run_passes_the_settings_file(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), [], None, None) == 0
    args = [arg for arg in seen["cmd"] if arg.startswith("-MWFallback=")]
    assert len(args) == 1
    assert args[0].endswith("/config/fallback.cfg")
    # as_posix(): forward slashes only, the path arrives on the command line unchanged.
    assert "\\" not in args[0]


def test_run_passes_the_settings_file_with_no_cache(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), [], None, None, no_cache=True) == 0
    args = [arg for arg in seen["cmd"] if arg.startswith("-MWFallback=")]
    assert len(args) == 1
    # The settings file does not live in the cache, so --no-cache cannot move it.
    assert args[0] == f"-MWFallback={(Paths.repo / 'config' / 'fallback.cfg').as_posix()}"


def test_run_passes_hour_timescale_and_weather(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), [], None, None, hour=12.0, timescale=0.0, weather="Rain") == 0
    # :g writes 12.0 as 12; timescale 0 is a real value (it stops the time), so it must still be passed.
    assert "-MWHour=12" in seen["cmd"]
    assert "-MWTimescale=0" in seen["cmd"]
    assert "-MWWeather=Rain" in seen["cmd"]


def test_run_passes_a_fractional_hour(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), [], None, None, hour=7.5) == 0
    assert "-MWHour=7.5" in seen["cmd"]


def test_run_without_them_passes_none_of_them(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), [], None, None) == 0
    for arg in seen["cmd"]:
        assert not arg.startswith("-MWHour=")
        assert not arg.startswith("-MWTimescale=")
        assert not arg.startswith("-MWWeather=")


def test_main_parses_hour_timescale_and_weather(monkeypatch):
    seen = {}

    def fake_run(*a, **kw):
        seen.update(kw)
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    monkeypatch.setattr(game, "load_paths", lambda: Paths())
    monkeypatch.setattr(sys, "argv", ["game.py", "run", "--hour", "18.5", "--timescale", "0", "--weather", "5"])
    assert game.main() == 0
    assert seen["hour"] == 18.5
    assert seen["timescale"] == 0.0
    assert seen["weather"] == "5"


def test_run_records_the_pipeline_cache_when_asked(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), ["mw.fly short quit"], None, None, record_pso=True) == 0
    assert "-logpso" in seen["cmd"]


def test_run_without_record_pso_passes_no_logpso(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), ["mw.fly short quit"], None, None) == 0
    assert "-logpso" not in seen["cmd"]


def test_run_kills_a_game_that_passes_the_memory_limit(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    proc = GrowingProc(0)

    def spawn(cmd):
        (tmp_path / "run.log").write_text("LogMw: fly start\n", encoding="utf-8")
        return proc

    killed = []
    monkeypatch.setattr(game, "_spawn", spawn)
    monkeypatch.setattr(game, "_kill_tree", lambda pid: killed.append(pid))
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (7400, 9100))
    assert game.run(Paths(), ["mw.fly short quit"], None, None, mem_limit_mb=6000) == 1
    assert killed == [proc.pid]


def test_run_kills_a_game_that_passes_the_video_memory_limit(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    proc = GrowingProc(0)

    def spawn(cmd):
        # The 2 s line of the game, with the video memory the driver reports for its adapter.
        (tmp_path / "run.log").write_text(
            "LogMw: fly mem cells=30 mem_used_mb=4700 vram_used_mb=9100 vram_budget_mb=15000\n"
            "LogMw: fly mem cells=31 mem_used_mb=4750 vram_used_mb=12500 vram_budget_mb=15000\n", encoding="utf-8")
        return proc

    killed = []
    monkeypatch.setattr(game, "_spawn", spawn)
    monkeypatch.setattr(game, "_kill_tree", lambda pid: killed.append(pid))
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (4800, 5000))
    # A distinct exit code: 3 for the video memory guard, 1 for the one of the working set.
    assert game.run(Paths(), ["mw.fly short quit"], None, None, mem_limit_mb=6000, vram_limit_mb=12000) == 3
    assert killed == [proc.pid]


def test_run_leaves_a_game_under_the_video_memory_limit_alone(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    proc = GrowingProc(0, polls=1)

    def spawn(cmd):
        (tmp_path / "run.log").write_text("LogMw: fly mem mem_used_mb=4700 vram_used_mb=9100\n", encoding="utf-8")
        return proc

    killed = []
    monkeypatch.setattr(game, "_spawn", spawn)
    monkeypatch.setattr(game, "_kill_tree", lambda pid: killed.append(pid))
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (4800, 5000))
    assert game.run(Paths(), ["mw.fly short quit"], None, None, mem_limit_mb=6000, vram_limit_mb=12000) == 0
    assert killed == []


def test_newest_vram_mb_reads_the_last_number_of_the_log(tmp_path):
    log = tmp_path / "run.log"
    log.write_text("fly mem vram_used_mb=9100\nfly mem vram_used_mb=-1\nfly mem vram_used_mb=11234\n", encoding="utf-8")
    assert game.newest_vram_mb(log) == 11234
    # A log without the number (the game has not printed its first 2 s line yet) is no answer.
    log.write_text("LogMw: fly start\n", encoding="utf-8")
    assert game.newest_vram_mb(log) is None
    assert game.newest_vram_mb(tmp_path / "nope.log") is None


def test_vram_guard_reports_the_peak_it_watched(monkeypatch):
    proc = GrowingProc(0, polls=2)
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (1000, 1500))
    monkeypatch.setattr(game, "newest_vram_mb", lambda log: 8000)
    assert game.wait_with_mem_guard(proc, 6000, 10, Path("run.log"), 12000) == (0, 1000, 8000, "")


def test_run_passes_an_engine_argument_of_its_own(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    override = "-ini:Engine:[/Script/Engine.RendererSettings]:r.RayTracing=False"
    assert game.run(Paths(), ["mw.fly short quit"], None, None, engine_args=[override]) == 0
    # One argument of the game, not a part of -ExecCmds: an ini override is read at startup.
    assert override in seen["cmd"]
    assert "-ExecCmds=t.MaxFPS 60,mw.fly short quit" in seen["cmd"]


def test_main_parses_vram_limit_and_engine_args(monkeypatch):
    seen = {}

    def fake_run(*a, **kw):
        seen.update(kw)
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    monkeypatch.setattr(game, "load_paths", lambda: Paths())
    argv = ["game.py", "run", "--vram-limit-mb", "9000",
            "--engine-arg=-ini:Engine:[/Script/Engine.RendererSettings]:r.RayTracing=False", "mw.fly short quit"]
    monkeypatch.setattr(sys, "argv", argv)
    assert game.main() == 0
    assert seen["vram_limit_mb"] == 9000
    assert seen["engine_args"] == ["-ini:Engine:[/Script/Engine.RendererSettings]:r.RayTracing=False"]


def test_mem_guard_reports_no_reason_when_the_game_ends(monkeypatch):
    proc = FakeProc(3)
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (1000, 1500))
    # The process ends at once: the guard never polls, so it reports no peak and no reason.
    assert game.wait_with_mem_guard(proc, 6000, 10) == (3, 0, 0, "")


def test_run_leaves_a_game_under_the_memory_limit_alone(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path)
    monkeypatch.setattr(game, "process_tree_memory_mb", lambda pid: (3000, 3200))
    assert game.run(Paths(), ["mw.fly short quit"], None, None, mem_limit_mb=6000) == 0


def test_main_parses_mem_limit_mb(monkeypatch):
    seen = {}

    def fake_run(*a, **kw):
        seen.update(kw)
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    monkeypatch.setattr(game, "load_paths", lambda: Paths())
    monkeypatch.setattr(sys, "argv", ["game.py", "run", "--mem-limit-mb", "4000", "mw.fly short quit"])
    assert game.main() == 0
    assert seen["mem_limit_mb"] == 4000


def test_main_parses_record_pso(monkeypatch):
    seen = {}

    def fake_run(*a, **kw):
        seen.update(kw)
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    monkeypatch.setattr(game, "load_paths", lambda: Paths())
    monkeypatch.setattr(sys, "argv", ["game.py", "run", "--record-pso", "mw.fly short quit"])
    assert game.main() == 0
    assert seen["record_pso"] is True


def test_pso_merge_merges_the_records_two_at_a_time(monkeypatch, tmp_path):
    rec_dir = tmp_path / "stage" / "Windows" / "MorrowindUE" / "Saved" / "CollectedPSOs"
    rec_dir.mkdir(parents=True)
    for name in ("one.rec.upipelinecache", "two.rec.upipelinecache", "three.rec.upipelinecache"):
        (rec_dir / name).write_text(name, encoding="utf-8")
    caches = tmp_path / "caches"
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path / "stage")
    monkeypatch.setattr(game, "PSO_CACHE_DIR", caches)
    monkeypatch.setattr(game, "LOG_DIR", tmp_path / "logs")
    calls = []

    def fake_logged(cmd, log, timeout, env=None):
        calls.append(cmd)
        # The commandlet writes the file named by the last path of its own directory.
        step = [arg for arg in cmd if arg.startswith(caches.as_posix())][-1]
        Path(step).write_text("merged", encoding="utf-8")
        return 0

    monkeypatch.setattr(game, "_logged", fake_logged)
    assert game.merge_pso_caches(Paths()) == 0
    # Three records, the commandlet takes two inputs: two merges, the second reads the result of the first.
    assert len(calls) == 2
    for cmd in calls:
        assert "-run=MergeShaderPipelineCaches" in cmd
        # The commandlet accepts only Default/FirstUsed/MostUsed, and returns 0 when it rejects the rest.
        assert "-Sort=MostUsed" in cmd
    out = caches / game.PSO_CACHE_NAME
    assert out.read_text(encoding="utf-8") == "merged"
    assert list(caches.glob("merge_*.upipelinecache")) == []


def test_pso_merge_without_records_fails(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "PSO_CACHE_DIR", tmp_path / "caches")
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    assert game.merge_pso_caches(Paths()) == 1


def test_package_stages_the_recorded_cache(monkeypatch, tmp_path):
    caches = tmp_path / "caches"
    caches.mkdir()
    (caches / game.PSO_CACHE_NAME).write_text("pso", encoding="utf-8")
    monkeypatch.setattr(game, "PSO_CACHE_DIR", caches)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path / "stage")
    staged = game._stage_pso_cache()
    # The game asks for <stage>/MorrowindUE/Content/PipelineCaches/Windows/<name>_<format>.stable.upipelinecache.
    dst = tmp_path / "stage" / "Windows" / "MorrowindUE" / "Content" / "PipelineCaches" / "Windows" / game.PSO_CACHE_NAME
    assert staged
    assert dst.read_text(encoding="utf-8") == "pso"


def test_package_stages_nothing_when_there_is_no_cache(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "PSO_CACHE_DIR", tmp_path / "caches")
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path / "stage")
    assert game._stage_pso_cache() == []
    assert not (tmp_path / "stage").exists()


def test_run_caps_the_frames_only_off_screen(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), ["mw.fly short quit"], None, None) == 0
    assert "-RenderOffScreen" in seen["cmd"]
    assert "-ExecCmds=t.MaxFPS 60,mw.fly short quit" in seen["cmd"]
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(Paths(), ["mw.fly short quit"], None, None, window=True) == 0
    assert "-RenderOffScreen" not in seen["cmd"]
    assert "-ExecCmds=mw.fly short quit" in seen["cmd"]


# --------------------------------------------------------------------------- the automation log

# A cut from a real tests.log: the two lines one test emits (AutomationControllerManager.cpp:42-43) and the
# end-of-run marker of the queue (AutomationCommandline.cpp:503).
DONE = "LogAutomationCommandLine: Display: **** TEST COMPLETE. EXIT CODE: 0 ****"


def started(name: str) -> str:
    return (f"LogAutomationController: Display: Test Started. Name={{{name}}} "
            f"Path={{MorrowindUE.Data.{name}}}")


def completed(name: str, result: str = "Success") -> str:
    return (f"LogAutomationController: Display: Test Completed. Result={{{result}}} "
            f"Name={{{name}}} Path={{MorrowindUE.Data.{name}}}")


def test_a_whole_automation_run_is_green():
    text = "\n".join([started("A"), completed("A"), started("B"), completed("B"), DONE])
    problems, results = game.check_test_log(text, 0)
    assert problems == []
    assert [name for _, name in results] == ["A", "B"]


def test_a_run_whose_editor_died_part_way_is_not_green():
    """The case of the task: 3 of 89 tests completed, the editor gone. Counting the completed lines alone
    called it green; the started test with no completion and the missing marker both say otherwise."""
    text = "\n".join([started("A"), completed("A"), started("B"), completed("B"), started("C"),
                      started("D")])
    problems, results = game.check_test_log(text, 0)
    assert len(results) == 2
    assert any("never completed" in problem and "C" in problem for problem in problems)
    assert any("end-of-run marker" in problem for problem in problems)
    assert len(problems) == 2, problems


def test_an_editor_that_exits_nonzero_is_not_green_even_with_a_full_log():
    text = "\n".join([started("A"), completed("A", "Fail"), DONE])
    problems, results = game.check_test_log(text, -1)
    assert any("exited -1" in problem for problem in problems)
    assert [result for result, _ in results] == ["Fail"]


def fake_editor(monkeypatch, tmp_path, log_text, code):
    """The editor of run_tests: it writes the log and exits with `code`."""
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "build_editor", lambda paths: 0)

    def run(cmd, timeout=None):
        (tmp_path / "tests.log").write_text(log_text, encoding="utf-8")
        return subprocess.CompletedProcess(cmd, code)

    monkeypatch.setattr(game.subprocess, "run", run)


def test_run_tests_fails_a_crashed_editor_and_passes_a_whole_run(monkeypatch, tmp_path):
    crashed = "\n".join([started("A"), completed("A"), started("B")])
    fake_editor(monkeypatch, tmp_path, crashed, code=0)
    assert game.run_tests(Paths(), "MorrowindUE") == 1
    whole = "\n".join([started("A"), completed("A"), started("B"), completed("B"), DONE])
    fake_editor(monkeypatch, tmp_path, whole, code=0)
    assert game.run_tests(Paths(), "MorrowindUE") == 0


def mod_paths(tmp_path):
    """A repo with config/ and a Morrowind Data Files folder of the three ESMs and their BSA."""
    data = tmp_path / "mw"
    data.mkdir()
    for name in ("Morrowind", "Tribunal", "Bloodmoon"):
        (data / f"{name}.esm").write_text("esm", encoding="utf-8")
        (data / f"{name}.bsa").write_text("bsa", encoding="utf-8")
    (tmp_path / "config").mkdir()

    class P(Paths):
        repo = tmp_path
        data_dir = data

    return P()


def test_run_classic_preset_is_exactly_the_old_command_line(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    paths = mod_paths(tmp_path)
    assert game.run(paths, [], None, None, preset="classic") == 0
    old_content = ",".join((paths.data_dir / n).as_posix() for n in ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"))
    old_archives = ",".join((paths.data_dir / n).as_posix() for n in ("Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa"))
    assert f"-MWData={paths.data_dir.as_posix()}" in seen["cmd"]
    assert not any(a.startswith("-MWDataDirs") for a in seen["cmd"])
    assert f"-MWContent={old_content}" in seen["cmd"]
    assert f"-MWArchives={old_archives}" in seen["cmd"]


def test_run_remaster_without_mods_cfg_runs_classic(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "REPO", tmp_path)
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    paths = mod_paths(tmp_path)
    assert game.run(paths, [], None, None) == 0
    assert "mods: no config/mods.cfg, running classic" in capsys.readouterr().out
    assert f"-MWData={paths.data_dir.as_posix()}" in seen["cmd"]
    assert not any(a.startswith("-MWDataDirs") for a in seen["cmd"])


def test_run_remaster_builds_data_dirs_content_and_archives_from_mods_cfg(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "REPO", tmp_path)
    paths = mod_paths(tmp_path)
    early = tmp_path / "runtime" / "mods" / "A"
    late = tmp_path / "runtime" / "mods" / "B"
    early.mkdir(parents=True)
    late.mkdir(parents=True)
    (early / "Patch for Purists.esm").write_text("esm", encoding="utf-8")
    (late / "Patch for Purists.esm").write_text("esm of the later folder", encoding="utf-8")
    (early / "Textures.bsa").write_text("bsa", encoding="utf-8")
    (tmp_path / "config" / "mods.cfg").write_text(
        f'data="{early.as_posix()}"\ndata="{late.as_posix()}"\ncontent=Patch for Purists.esm\n'
        f'content=patch for purists.esm\nfallback-archive=Textures.bsa\n', encoding="utf-8")
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(paths, [], None, None) == 0
    dirs = [paths.data_dir, early.resolve(), late.resolve()]
    assert f"-MWDataDirs={';'.join(d.as_posix() for d in dirs)}" in seen["cmd"]
    assert "-MWPreset=remaster" in seen["cmd"]
    content = [c for c in seen["cmd"] if c.startswith("-MWContent=")][0]
    assert (late / "Patch for Purists.esm").as_posix() in content
    assert (early / "Patch for Purists.esm").as_posix() not in content
    assert "Morrowind.esm" in content
    archives = [c for c in seen["cmd"] if c.startswith("-MWArchives=")][0]
    assert (early / "Textures.bsa").as_posix() in archives
    assert "Morrowind.bsa" in archives
    out = capsys.readouterr().out
    assert "mods: preset remaster, data folders 3, content Morrowind.esm,Tribunal.esm,Bloodmoon.esm,Patch for Purists.esm, groundcover -, archives 4" in out


def test_run_remaster_stops_when_a_plugin_is_in_no_data_folder(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "REPO", tmp_path)
    paths = mod_paths(tmp_path)
    (tmp_path / "runtime" / "mods" / "A").mkdir(parents=True)
    (tmp_path / "config" / "mods.cfg").write_text(
        f'data="{(tmp_path / "runtime" / "mods" / "A").as_posix()}"\ncontent=Lake Fjalding Anti-Suck.ESP\n',
        encoding="utf-8")
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(paths, [], None, None) == 2
    assert "mods: content Lake Fjalding Anti-Suck.ESP is in no data folder" in capsys.readouterr().out
    assert "cmd" not in seen  # the game was never started


def test_run_remaster_stops_when_a_data_folder_is_missing(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "REPO", tmp_path)
    paths = mod_paths(tmp_path)
    missing = (tmp_path / "runtime" / "mods" / "Nope").as_posix()
    (tmp_path / "config" / "mods.cfg").write_text(f'data="{missing}"\n', encoding="utf-8")
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(paths, [], None, None) == 2
    assert f"mods: data folder {missing} does not exist" in capsys.readouterr().out
    assert "cmd" not in seen


def test_run_openmw_cfg_uses_the_order_of_that_file(monkeypatch, tmp_path, capsys):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path)
    monkeypatch.setattr(game, "REPO", tmp_path)
    paths = mod_paths(tmp_path)
    mod = tmp_path / "runtime" / "mods" / "MOP"
    mod.mkdir(parents=True)
    (mod / "MOP.esm").write_text("esm", encoding="utf-8")
    (mod / "MOP.bsa").write_text("bsa", encoding="utf-8")
    cfg = tmp_path / "openmw.cfg"
    cfg.write_text(f'data="{paths.data_dir.as_posix()}"\ncontent=Morrowind.esm\n'
                   f'data="{mod.as_posix()}"\ncontent=MOP.esm\nfallback-archive=MOP.bsa\n', encoding="utf-8")
    seen = fake_spawn(monkeypatch, tmp_path, code=0, log_text="")
    assert game.run(paths, [], None, None, openmw_cfg=cfg) == 0
    dirs = [paths.data_dir, mod.resolve()]
    assert f"-MWDataDirs={';'.join(d.as_posix() for d in dirs)}" in seen["cmd"]
    assert f"-MWContent={paths.data_dir.as_posix()}/Morrowind.esm,{paths.data_dir.as_posix()}/Tribunal.esm,{paths.data_dir.as_posix()}/Bloodmoon.esm,{(mod / 'MOP.esm').as_posix()}" in seen["cmd"]
    archives_arg = [c for c in seen["cmd"] if c.startswith("-MWArchives=")][0]
    assert "Morrowind.bsa" in archives_arg and (mod / "MOP.bsa").as_posix() in archives_arg
    # the Morrowind.bsa of the file is the archive of today: it is indexed once, not twice
    assert archives_arg.count("Morrowind.bsa") == 1
    assert "mods: preset remaster, data folders 2, content Morrowind.esm,Tribunal.esm,Bloodmoon.esm,MOP.esm, groundcover -, archives 4" in capsys.readouterr().out


def test_quests_runs_the_classic_preset(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "LOG_DIR", tmp_path)
    monkeypatch.setattr(game, "QUEST_DIR", tmp_path / "quests")
    monkeypatch.setattr(game, "REPORT_DIR", tmp_path / "reports")
    (tmp_path / "reports").mkdir()

    def fake_read(path):
        name = str(path)
        if "survey" in name or "routes" in name:
            return {"quests": [{"id": "q1", "verdict": "ok", "routable": True}]}
        return {"quests": ["q1"]}

    monkeypatch.setattr(game, "_read_json", fake_read)
    monkeypatch.setattr(game, "parse_run_log", lambda text: {"q1": {"result": "PASS"}})
    monkeypatch.setattr(game, "batch_line", lambda text: {"passed": 1, "total": 1})
    (tmp_path / "run.log").write_text("quest_batch: 1/1\n", encoding="utf-8")
    calls = []

    def fake_run(paths, commands, frames, level, **kwargs):
        calls.append(kwargs)
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    assert game.quests(Paths(), tmp_path / "set.json", 30, 1, None) == 0
    assert calls and all(c.get("preset") == "classic" for c in calls)


def test_stage_config_stages_the_mods_example(monkeypatch, tmp_path):
    monkeypatch.setattr(game, "REPO", tmp_path)
    monkeypatch.setattr(game, "STAGE_DIR", tmp_path / "stage")
    (tmp_path / "config").mkdir()
    (tmp_path / "config" / "mods.example.cfg").write_text("data=x\n", encoding="utf-8")
    staged = game._stage_config()
    assert any("mods.example.cfg" in s for s in staged)
