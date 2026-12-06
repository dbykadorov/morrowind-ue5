# Remaster in the UE5 runtime

Build the package following the [classic runbook](classic.md). Install the mods you need into local folders, for example under `runtime/mods/`. The remaster loads the Morrowind data and adds these folders to the resource set.

## Mods: manual download from Nexus

Do not move or rename the original Morrowind files: the Morrowind folder is connected via `runtime/mw` and is loaded first. Mods are downloaded manually from Nexus and placed in `runtime/mods/`:

- Patch for Purists — <https://www.nexusmods.com/morrowind/mods/45096>
- Morrowind Optimization Patch — <https://www.nexusmods.com/morrowind/mods/45384>
- Intelligent Textures — <https://www.nexusmods.com/morrowind/mods/47469>
- Project Atlas — <https://www.nexusmods.com/morrowind/mods/45399>

After unpacking, normalize the folder names: make them match the names used in `config/mods.cfg` below.

The documented base set (versions from the historical probe, [step 30 report](../probes/2026-11-runtime-step30.md), lines 40–41):

- Patch for Purists 5.0.7
- Morrowind Optimization Patch (MOP) 1.18 — `00 Core`, `01 Lake Fjalding Anti-Suck`, `04 Better Vanilla Textures`
- Intelligent Textures 2.0 — `00 Core`, `01 Atlas Textures`
- Project Atlas 0.7.5 — `00 Core`, `01 Textures - Intelligent Textures`

Use the listed versions to reproduce. Archive checksums were not verified. If you use a different version, check the folder structure and plugin names against the archive, then compare the `mods:` line with the expected output below.

## config/mods.cfg

Create `config/mods.cfg` and replace its entire contents with the block below — do not merge it with [config/mods.example.cfg](../../config/mods.example.cfg). If needed, specify your own paths and comment out the lines for mods you don't have. A comment line starts with `#`. Relative paths in `data=` are resolved relative to the folder containing the config.

The verification used Patch for Purists, Morrowind Optimization Patch, Intelligent Textures, and Project Atlas. [Step 30 report](../probes/2026-11-runtime-step30.md)

The verified set of lines:

```
data="../runtime/mods/PatchForPurists"
data="../runtime/mods/MOP/00 Core"
data="../runtime/mods/MOP/01 Lake Fjalding Anti-Suck"
data="../runtime/mods/MOP/04 Better Vanilla Textures"
data="../runtime/mods/IntelligentTextures/00 Core"
data="../runtime/mods/IntelligentTextures/01 Atlas Textures"
data="../runtime/mods/ProjectAtlas/00 Core"
data="../runtime/mods/ProjectAtlas/01 Textures - Intelligent Textures"
content=Patch for Purists.esm
content=Lake Fjalding Anti-Suck.ESP
```

Expected load plan: 9 data folders (the Morrowind folder plus eight `data=`), 5 plugins (three vanilla ESMs plus two `content=`), 3 archives (`Morrowind.bsa`, `Tribunal.bsa`, `Bloodmoon.bsa` from the Morrowind folder), no groundcover.

## Load order

1. `content_files` from `config/paths.json` (by default `Morrowind.esm`, `Tribunal.esm`, `Bloodmoon.esm`) — always first, from the Morrowind folder.
2. `content=` from `config/mods.cfg` — files are searched in the data folders from last to first (a later folder takes precedence over an earlier one). Duplicate names are skipped.
3. `groundcover=` — groundcover plugins (OpenMW 0.48, Remiros' Groundcover), after the content. Their references are plants without collision, drawn as instances.
4. From the archives, the `.bsa` files of `content_files` are loaded first (if present in the Morrowind folder), then `fallback-archive=` from `config/mods.cfg` (duplicate names are skipped).

The Morrowind folder comes first, followed by the folders from `data=` in `config/mods.cfg` in file order. A plugin or archive that is missing from every folder stops the launch before the game starts (exit code 2).

## Run (manually)

```powershell
.\venv\Scripts\python.exe scripts\game.py run --preset remaster --window --mem-limit-mb 8000
```

Before running, check the line with the preset name and the plugin list in the command output.

The interactive `run` wrapper stops the game on a timeout: after 3600 seconds the process is killed (`game killed after 3600 s`).

```
mods: preset remaster, data folders 9, content Morrowind.esm,Tribunal.esm,Bloodmoon.esm,Patch for Purists.esm,Lake Fjalding Anti-Suck.ESP, groundcover -, archives 3
```

The load plan (the `mods: preset remaster` line) is printed to the console — use it to confirm the preset selection. In the menu, press "New Game" and check that the first scene loads.

## Automated check (headless smoke)

A separate command: two positional arguments, each quoted as one string on the same PowerShell line — first `'mw.start_menu press=newgame'`, then `'mw.start_test quit'`; the `--menu` flag, the frame limit `--frames 8000`, and no `--window` (off-screen rendering). The MSI test showed that with `--menu` the game must have "New Game" pressed separately via `mw.start_menu press=newgame` before `mw.start_test quit` — otherwise the test never reaches the in-game scene:

```powershell
.\venv\Scripts\python.exe scripts\game.py run --preset remaster --menu --frames 8000 --mem-limit-mb 8000 'mw.start_menu press=newgame' 'mw.start_test quit'
```

The command finishes on its own: the game starts, presses "New Game" (`mw.start_menu press=newgame`), runs `mw.start_test quit`, and exits. Expected result: exit code 0, the `mods: preset remaster` load plan in the console output, and `start_test: PASS` in `runtime/cache/reports/game/run.log`. Check that the plan matches the expected one (9 folders, 5 plugins, 3 archives).

## --openmw-cfg (optional)

`--openmw-cfg <path>` reads `data=`, `content=`, `fallback-archive=`, and `groundcover=` from the specified `openmw.cfg` instead of `config/mods.cfg`. The line order defines the load order. Data folders are taken as-is (the Morrowind folder is not added at the beginning). Files from `content_files` in `config/paths.json` are still taken from the Morrowind folder. A missing file is an error: `mods: --openmw-cfg <path> does not exist`, exit code 2.

Substitute the path to your own file in the command.

```powershell
.\venv\Scripts\python.exe scripts\game.py run --preset remaster --openmw-cfg 'C:\Games\OpenMW\openmw.cfg' --window --mem-limit-mb 8000
```

## Warnings

- Without `config/mods.cfg` the game runs in `classic` mode. The console shows `mods: no config/mods.cfg, running classic`.
- `run.log` is overwritten on every run — save the log before the next run when comparing.
