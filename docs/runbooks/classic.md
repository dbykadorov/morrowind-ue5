# Classic Morrowind in the UE5 runtime

Original Morrowind data (ESM/BSA) running in this UE5 runtime. The conversion pipeline and Blender are not needed for this.

## Original engine separately

This runbook is about the UE5 preset. If you specifically want the original engine, do none of the steps below: open your Steam or GOG library and press Play on your installed Morrowind. The game's Steam page: <https://store.steampowered.com/app/22320/>.

## Requirements (fresh clone)

- Windows x64.
- Git for Windows — <https://git-scm.com/download/win>.
- Unreal Engine 5.8 — <https://www.unrealengine.com/en-US/download>.
- Visual Studio 2022 Build Tools — <https://visualstudio.microsoft.com/downloads/>.
- Python 3.13 x64 — <https://www.python.org/downloads/windows/>.
- Your own Morrowind GOTY data — <https://www.gog.com/en/game/the_elder_scrolls_iii_morrowind_goty_edition>. Install GOTY and leave its `Data Files` folder untouched inside the installation directory: you need `Morrowind.esm`, `Tribunal.esm`, `Bloodmoon.esm` and the matching `.bsa` archives (`Morrowind.bsa`, `Tribunal.bsa`, `Bloodmoon.bsa`).
- Environment and toolchain per the [README](../../README.md): Unreal Engine 5.8 (the project includes the Water plugin; building the level requires a GPU; DX12 rendering, Shader Model 6, Lumen), Visual Studio 2022 Build Tools (MSVC 14.44, Windows 11 SDK 22621, .NET Framework 4.8 SDK), Python 3.13 x64 with Pillow (installed from requirements).

## Fresh clone: download, install, configure, build, run

Run the clone commands in PowerShell from the parent directory (outside the repository); run all subsequent commands from the repository root.

1. Download (take the URL from GitHub: the "Code" button → "Clone"):

```powershell
$repoUrl = Read-Host "Repository URL (GitHub -> Code -> Clone)"
git clone $repoUrl morrowind-ue5
cd morrowind-ue5
```

2. Install the environment (Python 3.13 x64 and the Visual Studio components from the "Requirements" section):

```powershell
py -3.13 -m venv venv
.\venv\Scripts\python.exe -m pip install -r requirements-dev.txt
```

3. Configure:

```powershell
Copy-Item .\config\paths.example.json .\config\paths.json
```

Edit only two keys in `config/paths.json` (leave the rest as they are):

```json
"morrowind_data_path": "C:/GOG Games/Morrowind GOTY/Data Files",
"unreal_engine_dir": "C:/Program Files/Epic Games/UE_5.8"
```

`morrowind_data_path` is the `Data Files` folder from the GOTY installation; `unreal_engine_dir` is the UE 5.8 folder. In JSON, Windows paths with backslashes must be escaped (`C:\\Program Files (x86)\\...`) or written with forward slashes (`C:/Program Files/Epic Games/UE_5.8`).

Only after the paths are set, run `setup.py` (it creates `runtime/` and the `runtime/mw` junction; `package` and `run` do not do this):

```powershell
.\venv\Scripts\python.exe scripts\setup.py
```

4. Build and package:

```powershell
.\venv\Scripts\python.exe scripts\game.py package
```

`package` builds and packages the game (BuildCookRun). The executable is at `runtime/game_build/Windows/MorrowindUE.exe`. The packaging log is written to `runtime/cache/reports/game/package.log`.

5. Run:

```powershell
.\venv\Scripts\python.exe scripts\game.py run --preset classic --window --no-cache --mem-limit-mb 8000
```

- `--preset classic` — only the Morrowind folder and the ESM files from `config/paths.json`. The preset ignores `config/mods.cfg`.
- `--window` — show the game window (rendering is off-screen by default).
- `--no-cache` — the game starts from Data Files without a cache folder (step 9, see the [report](../probes/2026-10-runtime-step9.md)).
- `--mem-limit-mb 8000` — memory limit. The default 3000 MB threshold stops world loading on a manual run with a new game (step 41, see the [report](../probes/2026-11-runtime-step41.md)).

The interactive `run` wrapper stops the game on a timeout: after 3600 seconds the process is killed (`game killed after 3600 s`).

In the start menu, press "New Game". Wait for the first scene to load and check that the character moves. The walkthrough is recorded in the [step 40 report](../probes/2026-11-runtime-step40.md).

## Automated check (headless smoke)

A separate command: two positional arguments, each quoted as one string on the same PowerShell line — first `'mw.start_menu press=newgame'`, then `'mw.start_test quit'`; the `--menu` flag, the frame limit `--frames 8000`, and no `--window` (off-screen rendering). The MSI test showed that with `--menu` the game must have "New Game" pressed separately via `mw.start_menu press=newgame` before `mw.start_test quit` — otherwise the test never reaches the in-game scene:

```powershell
.\venv\Scripts\python.exe scripts\game.py run --preset classic --menu --frames 8000 --no-cache --mem-limit-mb 8000 'mw.start_menu press=newgame' 'mw.start_test quit'
```

The command finishes on its own: the game starts, presses "New Game" (`mw.start_menu press=newgame`), runs `mw.start_test quit`, and exits. Expected result: exit code 0 and `start_test: PASS` in the output and in `runtime/cache/reports/game/run.log`.

## Logs and errors

- The run log is written to `runtime/cache/reports/game/run.log` (overwritten on every run).
- On failure, copy the log before the next attempt.
- If loading returns game exit code 1, check your own Data Files and that the ESM/BSA files match.
- If the packaged exe is missing, check the path `runtime/game_build/Windows/MorrowindUE.exe` and the packaging log.
