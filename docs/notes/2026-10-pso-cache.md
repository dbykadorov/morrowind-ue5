# Note: PSO cache in the packaged game

Date: 2026-10-18. Status: research (read-only), no code was changed. Task: explain the hitching of the
first frames of the packaged game ("Encountered a new graphics PSO … (PSOPrecacheState: Missed)", 82-308 ms on
the starting cell) and describe the procedure for recording/packaging the cache. See also
[step 15 probe](../probes/2026-10-runtime-step15.md) (82.4 ms startup hitch at -2,-9) and
[step 4 probe](../probes/2026-10-runtime-step4.md) ("the PSO cache was not visible").

All engine references are to `C:/Program Files/Epic Games/UE_5.8/Engine`, relative paths are from `Engine/`.

## 0. What we see in our log

Run of the packaged game, `runtime/cache/reports/game/run.log` from 2026-10-17 (the file is local, not in git;
line numbers are valid for this run):

| line | what |
|---|---|
| 625-640, 744 | RHI = D3D12, feature level SM6, `shaderplatform="PCD3D_SM6"` |
| 733 | `Not using pipeline state disk cache per r.D3D12.PSO.DiskCache=0` |
| 734 | `Not using driver-optimized pipeline state disk cache per r.D3D12.PSO.DriverOptimizedDiskCache=0` |
| 750, 778 | shader code libraries `Global` (11565 shaders) and `MorrowindUE` (2690) opened |
| 781-784 | `Could not open FPipelineCacheFile: ../../../MorrowindUE/Content/PipelineCaches/Windows/MorrowindUE_PCD3D_SM6.stable.upipelinecache` |
| 908-… | `Encountered a new graphics PSO: <hash> (PSOPrecacheState: Missed)` |

Counting over this log: **73** graphics + **6** compute + **1** ray tracing "Encountered a new … PSO",
all with `PSOPrecacheState: Missed`. Per frame: 39 in frame 0, 24 in frame 2, 8 in frame 3, 6 in frame 12,
1 in 13, 1 in 697, 1 in 831. That is, almost all of them are in the first frames, which is exactly what causes the startup hitch.

In `runtime/cache/reports/game/package.log` (same day) the cook writes shader archives for **two**
formats: `ShaderArchive-MorrowindUE-PCD3D_SM5-…` and `-PCD3D_SM6-…` (lines 773-782), while
the runtime works on SM6. There are no `UShaderPipelineCacheToolsCommandlet` lines in this package.log -
the cook was incremental, and the PSO cache was not created at any step.

Preliminary conclusion: we have neither a bundled cache (file not found), nor a user cache, nor
a D3D12 driver cache (it is disabled and, per Epic's comment, broken - see §1.4).

## 1. Two different systems in UE 5.8

They are easy to confuse: both are about PSOs, but they solve different problems and cover our case
(material instances and meshes built in C++ at runtime) differently.

### 1.1 PSO precaching - `r.PSOPrecaching`, `r.PSOPrecache.*`

This is "compile the PSO ahead of time, before it is needed in a frame". The implementation is
`Runtime/RHI/Private/PipelineStateCache.cpp` (the precached-PSO cache) and
`Runtime/Engine/Private/PSOPrecache*.cpp` (building PSO lists from components and materials).

- Enabled by default: `r.PSOPrecaching` = 1 (`Source/Runtime/RHI/Private/PipelineStateCache.cpp:212`,
  variable `GPSOPrecaching = 1` one line above), and only if the RHI supports it - for D3D12
  `GRHISupportsPSOPrecaching = PLATFORM_WINDOWS` (`Source/Runtime/D3D12RHI/Private/D3D12RHI.cpp:248`);
  check at `PipelineStateCache.cpp:4957`.
- Who requests precaching: `UPrimitiveComponent::PrecachePSOs()`
  (`Source/Runtime/Engine/Private/Components/PrimitiveComponent.cpp:5407`, data collection -
  `CollectPSOPrecacheData` there too, line 5427). For meshes it is called, for example, from
  `UMeshComponent::SetMaterial` (`Source/Runtime/Engine/Private/Components/MeshComponent.cpp:109`).
  Per-component precaching is enabled by default: `r.PSOPrecache.Components` = 1
  (`Source/Runtime/Engine/Private/PSOPrecache.cpp:18`), while precaching by resources is disabled:
  `r.PSOPrecache.Resources` = 0 (`PSOPrecache.cpp:26`). Both are `ECVF_ReadOnly`, i.e. they must be changed
  in the ini before startup, not via the console.
- Where the PSO list comes from: `FMaterialShaderMap::CollectPSOPrecacheData`
  (`Source/Runtime/Engine/Private/Materials/MaterialShader.cpp:3462`). It returns an empty list
  if the material's shader map is not resolved (`MaterialShader.cpp:3483`) or if it has no mesh shader
  map for the required vertex factory type (`MaterialShader.cpp:3488`). For skeletal meshes
  a skinned asset and ready LOD data are additionally required
  (`Source/Runtime/Engine/Private/Components/SkinnedMeshComponent.cpp:750-763`).
- Statuses: `enum class EPSOPrecacheResult` - `Unknown, Active, Complete, Missed, TooLate,
  NotSupported, Untracked` (`Source/Runtime/RHI/Public/PipelineStateCache.h:78-87`).
  `Missed` is returned when there is no entry for this PSO in the precache at all
  (`PipelineStateCache.cpp:3128-3130`); `TooLate` - when the request exists but compilation is still in progress
  (`PipelineStateCache.cpp:4822-4825`).

Our log line is printed not by precaching but by the file cache: when a PSO is created in
`GetAndOrCreateGraphicsPipelineState` (`PipelineStateCache.cpp:4775-4805`),
`FPipelineFileCacheManager::CacheGraphicsPSO(...)` (`PipelineStateCache.cpp:4805`) is called, which calls
`LogNewGraphicsPSOToConsoleAndCSV` (`Source/Runtime/RHI/Private/PipelineFileCache.cpp:3625`), which in turn calls
`UE_LOGF(LogRHI, Display, "Encountered a new graphics PSO: %u (PSOPrecacheState: %ls)")`
(`PipelineFileCache.cpp:3491`). The parenthetical in the message is exactly the precache lookup
result passed into `CacheGraphicsPSO`.

What this means for us: precaching **in theory** covers our components too (MICs from
ready `M_MW_Opaque/Masked/Translucent`, `unreal/Source/MorrowindUE/Private/Build/MwMaterialLibrary.cpp:16-18,49-51`;
components are created with `NewObject<…>` at runtime, e.g. `unreal/Source/MorrowindUE/Private/World/MwCell.cpp:99`,
`unreal/Source/MorrowindUE/Private/World/MwActorProbe.cpp:178`) - precaching does not require the
asset to be cooked, it requires the material to have a cooked shader map with the required vertex factory.
But 79 of 79 cases for us are `Missed`, i.e. these PSOs were never requested for precaching
(or their hash did not match the requested one). Why exactly - the log does not say; how to find out, see §2.1 "diagnostics".

### 1.2 Bundled PSO cache - `r.ShaderPipelineCache.*`, `.upipelinecache`

This is "record the PSO descriptors the game actually used, and compile them ahead of time on the next launch". In 5.8 this is `FPipelineFileCache`
(`Runtime/RHI/Private/PipelineFileCache.cpp`, 4555 lines) + the `FShaderPipelineCache` layer
(`Runtime/RenderCore/Private/ShaderPipelineCache.cpp`). The old `ShaderPipelineCache.cpp` - is now
exactly that layer (precompilation, batches, saving), while the file format and the manager are in
`PipelineFileCache.cpp`; the CVar names historically remained `r.ShaderPipelineCache.*`
(`PipelineFileCache.cpp:112-117`).

- In the packaged game it is enabled by default: `r.ShaderPipelineCache.Enabled` =
  `PIPELINE_CACHE_DEFAULT_ENABLED`, which is `(!WITH_EDITOR)`
  (`Source/Runtime/RHI/Public/PipelineFileCache.h:19`, `PipelineFileCache.cpp:112-117`).
- Initialization and opening: `FShaderPipelineCache::Initialize` only for cooked data
  (`Source/Runtime/Launch/Private/LaunchEngineLoop.cpp:3198-3205`), opening happens right after
  the shader code library is opened (`LaunchEngineLoop.cpp:3668`), the cache name = the project name
  (`Source/Runtime/RenderCore/Private/ShaderPipelineCache.cpp:905` → `GetShaderPipelineBaseName`,
  `ShaderPipelineCache.cpp:389-401`).
- What is recorded is the PSO **descriptor** (state + shader hashes), not the compiled binary; on the
  next launch it is replayed back into `PipelineStateCache` with the flag
  `bFromPSOFileCache = true` (`ShaderPipelineCache.cpp:1180`) and compiled in batches
  (`ShaderPipelineCache.cpp:1192-1210`). Startup mode - `r.ShaderPipelineCache.StartupMode` = 1
  ("Fast") (`ShaderPipelineCache.cpp:56-66`), batch sizes - `BatchSize` = 50
  (`ShaderPipelineCache.cpp:73-78`) and `BackgroundBatchSize` = 1 (`ShaderPipelineCache.cpp:67-72`).
- Important limitation (direct quote): "PSOs are logged as they are encountered as the Unreal Engine
  does not provide facility to cook them offline, so this system will only collect PSOs which are
  actually used to render" (`Source/Runtime/RenderCore/Public/ShaderPipelineCache.h:57`).
- File paths (`Source/Runtime/RHI/Private/PipelineFileCache.cpp`):
  - bundled (what the game looks for): `FPaths::ProjectContentDir()/PipelineCaches/<IniPlatform>/<Name>_<Format>.stable.upipelinecache`
    - line **2196**; for us `MorrowindUE/Content/PipelineCaches/Windows/MorrowindUE_PCD3D_SM6.stable.upipelinecache`
    (exactly this name is what our log asks for, line 781);
  - user cache: `FPaths::ProjectSavedDir()/<Name>_<Format>.upipelinecache` - line **2293**;
  - run recording (`-logpso`): `FPaths::ProjectSavedDir()/CollectedPSOs/<branch>-CL-<CL>-<Name>_<Format>_<guid>.rec.upipelinecache`
    - lines **2288-2290**; the recording path is chosen in `SavePipelineFileCache` in
    `BoundPSOsOnly` mode (`PipelineFileCache.cpp:2401-2404`).
- The file is read with the ordinary `IFileManager::Get().CreateFileReader` (`PipelineFileCache.cpp:1923`), and
  it is only valid if the magic, format version, `GameVersion` and shader platform match
  (`PipelineFileCache.cpp:1931`; format version - `PipelineFileCache.cpp:105`). `GameVersion` by
  default = the engine changelist; it can be overridden with the `GameVersion` key in the
  `[ShaderPipelineCache.CacheFile]` section of the game ini (`ShaderPipelineCache.cpp:677-697`).
- About "stable keys": at runtime the cache is built on PSO descriptor hashes; shader
  stable keys (`.shk`, `.spc`) are needed **only** to build the cache offline, at cook time: the cook looks for
  `<Project>/Build/<IniPlatformName>/PipelineCaches/*<Library>_<Format>.spc`
  (`Source/Editor/UnrealEd/Private/Cooker/ShaderLibraryCooking.cpp:436-437`) and builds from them
  `<Library>_<Format>.stable.upipelinecache` (`ShaderLibraryCooking.cpp:470-471`), invoking
  `UShaderPipelineCacheToolsCommandlet` (`Source/Editor/UnrealEd/Private/CookOnTheFlyServer.cpp:9798`).
  Stable keys on Windows are **disabled** by default: they are enabled by
  `[DevOptions.Shaders] bNeedsShaderStableKeys` (`ShaderLibraryCooking.cpp:260-263`), and this setting is not present in
  `Engine/Config` (including `Windows/BaseWindowsEngine.ini`) - that is why we have
  no `PipelineCaches/*.shk` in `unreal/Saved/Cooked/Windows/MorrowindUE/Metadata/`.

### 1.3 What of this applies to materials and meshes created at runtime

- **The file cache - fully applicable.** It does not care whether the asset is cooked or built in C++: it
  operates on PSO descriptors and shader hashes from the opened shader code library (which we have opened:
  `run.log:750,778`). The requirement is that the shaders referenced by the recorded PSO be in the
  cooked library of the same build. Our MICs inherit the parent's shader map (`M_MW_*` are cooked
  assets, `unreal/Config/DefaultGame.ini:10` keeps `/Game/World` in the cook), we do not change static switches
  in the MIC (`MwMaterialLibrary.cpp:47-49` - only texture and scalar), so no new
  shader permutations appear at runtime and the hashes are stable.
- **Precaching - partially.** It works per component (`r.PSOPrecache.Components=1`) and
  should cover our `NewObject<...>` components, but it depends on the material's cooked data and
  vertex factory (`MaterialShader.cpp:3483,3488`) and on the readiness of the mesh data
  (`SkinnedMeshComponent.cpp:750-763`); global/renderer and compute PSOs are covered by it
  separately (`r.PSOPrecache.GlobalShaders`, `Source/Runtime/Engine/Private/PSOPrecacheSettings.cpp:17`,
  enabled on Windows: `Config/Windows/BaseWindowsEngine.ini:26`). Our log shows that
  precaching did not cover these PSOs (all `Missed`).
- Practical conclusion: **the startup hitches must be fixed with the file cache**
  (it covers 100 % of drawn PSOs), and precaching should be used as diagnostics and as a way to not draw until the PSOs are ready
  (`r.PSOPrecache.ProxyCreationStrategy`, `PSOPrecache.cpp:34-40`).

### 1.4 D3D12 driver cache - not our path

`D3D12.PSO.DiskCache` and `D3D12.PSO.DriverOptimizedDiskCache` default to 0
(`Source/Runtime/D3D12RHI/Private/Windows/WindowsD3D12PipelineState.cpp:31,41`), hence lines
733-734 in our log. Above the definition there is a comment "D3D12RHI PSO file cache doesn't work
anymore. Use FPipelineFileCacheManager instead" (`WindowsD3D12PipelineState.cpp:29`). That is,
enabling them is not worth it - it is the same `FPipelineFileCache`, only broken.

## 2. Procedure for the project

### 2.1 ini settings

`unreal/Config/DefaultEngine.ini`, section `[ConsoleVariables]` (the `[SystemSettings]` and
`[ConsoleVariables]` sections are applied to a CVar at startup -
`Source/Runtime/Core/Private/HAL/ConsoleManager.cpp:590,607`; since 2026-10-18 the
`[ConsoleVariables]` section exists in DefaultEngine.ini, here is its content):

```ini
[ConsoleVariables]
; base behavior of the file cache (already enabled in the packaged game, pinned explicitly)
r.ShaderPipelineCache.Enabled=1
r.ShaderPipelineCache.LogPSO=1
```

`SaveAfterPSOsLogged` defaults to 0 and autosave is disabled
(`ShaderPipelineCache.cpp:114-119`), and the timed autosave of the run recording is disabled by the value
`MAX_int32` of `r.ShaderPipelineCache.AutoSaveTimeBoundPSO` with the comment "the feature is broken.
See FORT-430086" (`ShaderPipelineCache.cpp:136-142`). Therefore saving must happen either via a correct
exit from the game (the `ApplicationWillDeactivateDelegate` delegate → save,
`ShaderPipelineCache.cpp:663-671` and registration `ShaderPipelineCache.cpp:1764`), or via the explicit
console command `r.ShaderPipelineCache.Save` (`ShaderPipelineCache.cpp:276-281`).

What is actually in `unreal/Config/DefaultEngine.ini` since 2026-10-18 (step 18, portion 4): only
`r.ShaderPipelineCache.Enabled=1` and `r.ShaderPipelineCache.LogPSO=1` - these are already the packaged-game
values, they are written so the build does not depend on engine defaults. `SaveUserCache` and
`SaveAfterPSOsLogged` are NOT enabled: a user cache in the archive's `Saved` makes runs "warm",
and the hitch counter stops being comparable (in Development it is 0 anyway,
`PipelineFileCache.cpp:159-164`). The run recording is enabled not by ini but by `-logpso` (see 2.2):
`ShouldLoadUserCache() = GetShaderPipelineCacheSaveBoundPSOLog() || GetPSOFileCacheSaveUserCache()`
(`ShaderPipelineCache.cpp:381-385`).

Diagnostics (to understand which exactly PSOs are not covered by precaching):

- `r.PSOPrecache.Validation=2` - "detailed logging on PSO misses in development builds", track by
  vertex factory and pass type (`Source/Runtime/Engine/Private/PSOPrecacheValidation.cpp:48-56`;
  in the packaged game this is available: `PSO_PRECACHING_VALIDATE = !WITH_EDITOR && …`,
  `Source/Runtime/Engine/Public/PSOPrecacheFwd.h:22`), dump - via the `r.PSOPrecache.DumpStats`
  command (`PSOPrecacheValidation.cpp:1564-1565`).
- `r.ShaderPipelineCache.PrintNewPSODescriptors=2` - print descriptions of new PSOs
  (`Source/Runtime/RHI/Private/PipelineFileCache.cpp:152-158`), plus the `-logpsodetails`
  switch (`PipelineFileCache.cpp:3141-3147`, not in Shipping).

Do not enable: `D3D12.PSO.DiskCache` (see 1.4).

### 2.2 Recording the cache

1. Build the game as usual: `venv/Scripts/python.exe scripts/game.py package`
   (`scripts/game.py:71-78`: BuildCookRun, `-cook -stage -pak -archive`, archive in
   `runtime/game_build`, maps `/Game/World/Exterior` and `/Game/World/Interior`, `scripts/game.py:28`).
2. Launch the packaged exe with the **`-logpso`** switch - it simultaneously enables PSO recording into
   the file cache (`PipelineFileCache.cpp:3110-3120`) and saving of the "bound PSO log"
   (`Source/Runtime/RenderCore/Private/ShaderPipelineCache.cpp:204-212`), and also opens the user
   cache (`ShaderPipelineCache.cpp:383-385`, `914-927`, call at `1033`). The arguments are the same as those built by
   `run()` (`scripts/game.py:98-140`: `-MWCache`, `-MWContent`, `-MWData`, `-MWArchives`,
   `-MWScene`, `-MWFallback`, `-ExecCmds=…`), plus `-logpso`. Currently `run()` does not pass this
   switch, so the first time it is a manual command; in `run()` it would be one line
   (we did not add it, no edits were made). **Since 2026-10-18 the switch exists**: `scripts/game.py run
   --record-pso "<commands>"` appends `-logpso` (in `run()`), saving happens on a correct
   exit (`quit`).
3. Run the coverage. Minimal set:
   - start on the starting cell (`-MWStart=<cell>`, `scripts/game.py:103`) and a few seconds
     of idling - these are the PSOs of the startup frame, the very 39 in frame 0;
   - `mw.fly quit` - the whole flight Seyda Neen → Vivec → Red Mountain → Ald'ruhn → Seyda Neen, with
     options `speed=`, `legs=<n>`, `short` (`unreal/Source/MorrowindUE/Private/World/MwDevCommands.cpp:797-800`);
   - `mw.crawl quit` - all 1134 interiors, options `from=`, `count=`, `filter=<word>`
     (`MwDevCommands.cpp:1421-1435`);
   - separately weather/time (`-MWHour`, `-MWWeather`, `scripts/game.py:130-134`), if
     they change the set of passes.
   The logic is simple: only actually drawn PSOs are recorded (`ShaderPipelineCache.h:57`), so
   coverage = the set of runs.
4. Save and exit correctly (`mw.quit_after N` / `quit`, not killing the process) - otherwise
   the save on deactivation will not run (`ShaderPipelineCache.cpp:663-671,1764`).
5. The run file: `runtime/game_build/Windows/MorrowindUE/Saved/CollectedPSOs/<branch>-CL-<CL>-MorrowindUE_PCD3D_SM6_<guid>.rec.upipelinecache`
   (`PipelineFileCache.cpp:2288-2290`; `ProjectSavedDir` of the packaged build is
   `runtime/game_build/Windows/MorrowindUE/Saved`, the directory already exists in the staged build). For
   an installed 5.8 `<branch>` = `++UE5+Release-5.8`, `<CL>` = `56702186`, i.e. a name like
   `++UE5+Release-5.8-CL-56702186-MorrowindUE_PCD3D_SM6_FFD8DA7844383E6B60F48A9490993E04.rec.upipelinecache`.
   The game prints this name in the line `Base name for record PSOs is …` (`PipelineFileCache.cpp:2291`).
6. Merge several runs into one file with the merge commandlet:
   `UnrealEditor-Cmd.exe unreal/MorrowindUE.uproject -run=MergeShaderPipelineCaches A B -Sort=MostUsed Out.upipelinecache`
   - usage: "FilePathA FilePathB -Sort=<Order> OutputPath. Order Values:Default/FirstUsed/MostUsed.
   Cache files must have the same game version, shader platform and format version"
   (`Source/Editor/UnrealEd/Private/Commandlets/MergeShaderPipelineCachesCommandlet.cpp:65-66`).
   Verified 2026-10-18: `-Sort=MostToLeastUsed` (the value from the enum name in the code,
   `PSOOrder::MostToLeastUsed`) is NOT accepted by the commandlet - only the strings `Default`,
   `FirstUsed`, `MostUsed` work; with an invalid value it prints "Usage: …" and **returns 0**, so you must
   check for the presence of the output file, not the exit code. The commandlet takes exactly two inputs and
   one output (`Tokens.Num() >= 3`), so N recordings are merged with N-1 calls; the output must not
   match one of the inputs. A successful call writes nothing to the log. In the project this is done by
   `scripts/game.py pso-merge` (writes `unreal/PipelineCaches/MorrowindUE_PCD3D_SM6.stable.upipelinecache`).
   The same commandlet is recommended in the API header: "Having generated logs in development and merged them
   with UnrealEd.MergeShaderPipelineCaches they should be packaged inside the Game Content directory
   for the relevant platform" (`ShaderPipelineCache.h:68-71`).

### 2.3 Packaging the cache

Three options, in increasing order of "correctness".

**A. User cache (for our machine, without changing the distribution).**
`r.ShaderPipelineCache.SaveUserCache=1` (by default it is 1 only in Shipping:
`PIPELINE_CACHE_DEFAULT_ENABLED && UE_BUILD_SHIPPING`, `PipelineFileCache.cpp:159-164`) - then the game
itself opens and appends to `runtime/game_build/Windows/MorrowindUE/Saved/MorrowindUE_PCD3D_SM6.upipelinecache`
(`PipelineFileCache.cpp:2293`; opening - `ShaderPipelineCache.cpp:383-385,914-927`). Plus: nothing needs to be
copied and no editor is needed. Minuses: the cache lives in the archive's `Saved` and disappears when the
archive is rebuilt; it does not ship with the distribution; the first launch after packaging is still "cold".

**B. Put the built file into the staged build (our cheapest reproducible path).**
After `package`, put the merged file as a loose file at exactly the path the game looks for:

```
runtime/game_build/Windows/MorrowindUE/Content/PipelineCaches/Windows/MorrowindUE_PCD3D_SM6.stable.upipelinecache
```

(the name is formed in `PipelineFileCache.cpp:2196`; it is read with the ordinary file manager,
`PipelineFileCache.cpp:1923`). **Since 2026-10-18 this is a post-step in `package()`**: `_stage_pso_cache()`
(`scripts/game.py`) copies all `unreal/PipelineCaches/*.upipelinecache` into the staged build at the path
above, if the file exists (and says "the build starts cold" if it does not). The source file lives in
`unreal/PipelineCaches`, not in `unreal/Content/PipelineCaches`, - see the paragraph below about deletion at
cook time. The 2026-10-18 runs confirmed that a loose file next to the pak is read:
`Opened FPipelineCacheFile: ../../../MorrowindUE/Content/PipelineCaches/Windows/MorrowindUE_PCD3D_SM6.stable.upipelinecache
(GUID …) with 127 entries.` (`PipelineFileCache.cpp:1982`).
Why you cannot just put the file in `unreal/Content/PipelineCaches/Windows/`: on every
`CreatePipelineCache` run the cook deletes such a file from the source Content - "Deleting %s, cooked data
doesn't belong here" (`ShaderLibraryCooking.cpp:471-476`), and the deletion branch runs even
when there are no `.spc` files, because the condition includes
`r.ShaderPipelineCacheTools.IncludeComputePSODuringCook >= 1`, whose default value is 2
(`ShaderLibraryCooking.cpp:459-466`, `Source/Editor/UnrealEd/Private/Commandlets/ShaderPipelineCacheToolsCommandlet.cpp:73-79`).
If we do want UAT to stage our file from the project (`*.upipelinecache` from
`unreal/Content/PipelineCaches/Windows`, `Source/Programs/AutomationTool/Scripts/CopyBuildToStagingDirectory.Automation.cs:2142-2146`,
in the pak without compression - same place, line 268), we must first disable that CVar, and this must be verified
with a separate cook run.

**C. The canonical path via stable keys (expensive, but "the Epic way").**
1. `unreal/Config/DefaultEngine.ini`: `[DevOptions.Shaders] bNeedsShaderStableKeys=true`
   (`ShaderLibraryCooking.cpp:260-263`) - the cook will start writing `.shk` into
   `<cooked>/Metadata/PipelineCaches` (`ShaderLibraryCooking.cpp:588-591`).
2. Record the cache, as in 2.2.
3. Convert the recording to stable keys and build the `.spc`:
   `-run=ShaderPipelineCacheTools Expand <rec>.upipelinecache <SCLInfo>.shk out.stablepc.csv`,
   then `-run=ShaderPipelineCacheTools Build out.stablepc.csv <SCLInfo>.shk MorrowindUE_PCD3D_SM6.spc`
   (command format - `ShaderPipelineCacheToolsCommandlet.cpp:2968-2969`).
4. Put the `.spc` in `unreal/Build/Windows/PipelineCaches/` (`ShaderLibraryCooking.cpp:436-437`) -
   then the cook itself will build `MorrowindUE_PCD3D_SM6.stable.upipelinecache` in the cooked sandbox
   (`ShaderLibraryCooking.cpp:470-471`) and it will end up in the distribution.
   Risk: step 3 works only if the hashes of the recorded PSOs are present in the `.shk` of that cook, i.e. the `.shk`
   and the recording must be from the same content build.

### 2.4 Verification

1. Was the cache opened: in `run.log`, instead of `Could not open FPipelineCacheFile: …` there should appear
   a line `Opened FPipelineCacheFile: … (GUID …) with <N> entries.`
   (`PipelineFileCache.cpp:1982`; the failure branch - `PipelineFileCache.cpp:1996`, version mismatch -
   `FPipelineCacheFile: skipping … (different …)`, `PipelineFileCache.cpp:1958-1966`).
2. Hitch counter: `grep -c "Encountered a new graphics PSO" runtime/cache/reports/game/run.log`
   (was 73; plus `Encountered a new compute PSO` - 6, `… ray tracing PSO` - 1). Goal - 0 in the first
   ~30 frames; count per frame, as in §0 (`sed -E 's/.*\[([ 0-9]+)\].*/\1/' | sort | uniq -c`).
   If the PSOs are still new but precached, instead of the line there will be a Verbose message
   "Encountered a new graphics PSO for the file cache but it was already precached at runtime"
   (`PipelineFileCache.cpp:3505`).
3. Hitches: the same `mw.fly` runs (3 times) and `mw.crawl` as in the step 14-15 probes; compare the number
   of hitches and the startup frame time (step 15 had 3, 3, 1 and 82.4 ms at -2,-9).
4. Warm-up: make sure precompilation finishes before the first frames. The means are
   `r.ShaderPipelineCache.SetBatchMode Fast` (`ShaderPipelineCache.cpp:289-295`) and
   `FShaderPipelineCache::NumPrecompilesRemaining()` (`ShaderPipelineCache.cpp:864-887`); our game has
   no loading screen, so this is a separate open question (see risks).
5. Statistics: `r.DumpPipelineCache` (`PipelineStateCache.cpp:245-250`), stats group
   `PipelineStateCache` (stats are declared in `PipelineFileCache.cpp:50-66`).

#### 2.4.1 What the 2026-10-18 runs gave (step 18, portion 4)

Recording: three runs with `run --record-pso` - `mw.fly short quit` (45714 B),
`mw.light_views settle=120 quit` (51325 B), `mw.fly short quit --hour 22 --weather Rain` (45714 B);
`pso-merge` (two merges) built `unreal/PipelineCaches/MorrowindUE_PCD3D_SM6.stable.upipelinecache`
(51325 B), `package` put it into the staged build. The game opened the cache: 127 entries.

Three runs `MSYS_NO_PATHCONV=1 <py> scripts/game.py run "mw.fly short quit"` (counts from `run.log`):

| | without cache | with cache |
|---|---|---|
| `PSOPrecacheState: Missed` | 77, 77, 77 | 0, 0, 0 |
| `Encountered a new … PSO` | 78 (71 graphics + 6 compute + 1 ray tracing) | 0 |
| `Opened FPipelineCacheFile` | no (3 lines `Could not open`) | yes, 127 entries |
| hitches (`LogMw: Warning: hitch`) | 1 (55.6 ms, cell -2,-9), 0, 0 | 2 (51.3 ms, -2,-9; 72.0 ms, 2,-10), 0, 0 |
| `Creating RTPSO … took` | 144.9 / 124.3 / 128.2 ms | 148.8 / 155.5 / 126.5 ms |

Per frame in the run without the cache, the new PSOs are distributed as: 39 in frame 0, 23 in frame 2, 1 in 6, 1 in 243, 8 in 244,
5 in 245, 1 in 478 (total 78). Frame 245 is exactly the hitch frame (the hitch is the same in both sets,
cell -2,-9): the 14 PSOs in it cost only ~4 ms in total (55.6 ms without the cache vs 51.3 ms with the cache).

Conclusion (an important clarification to §1.3 and to the risk "the cache does not guarantee the absence of hitches"): the file cache removes the **new-PSO
lines** (all 78), but **does not remove the hitches** of this run. The startup hitch is 51-56 ms,
`rt_ms≈67` at `gt_ms≈14`, i.e. it is on the render thread (first frame: `Forcing update for all mesh
draw commands: SkyLight real-time capture change`, `Recreating Persistent SBTs … NumGeometrySegments
2304 -> 4352`), not on PSO compilation; the hitch counter measures the wall pause between loader
ticks (`MwCellStreamer.cpp:63-73`), so a hitch with `gt_ms≈14` and `rt_ms≈67` is waiting on the render thread,
not work of the game thread. The D3D12 state
object linking for ray tracing (`Creating RTPSO with 14 shaders … link time 140-155 ms`) is not
covered by the cache - the time is the same before and after. Therefore, whether the cache fixes the step 17 hitches (appearance of animated
actors) must be measured separately on `mw.fly short` with actors: on the current coverage the gain is only
"PSOs are no longer created in the first frames".

### 2.5 Risks

- **Cache shelf life.** The file is discarded on a mismatch of the format version, `GameVersion` or
  shader platform (`PipelineFileCache.cpp:1931`); `GameVersion` = the engine changelist
  (`ShaderPipelineCache.cpp:677-697`). A 5.8.x update, a material rebuild or a change
  to `M_MW_*` → the cache must be rewritten. "The cache was not read" can be recognized by the line `skipping … (different …)`
  (`PipelineFileCache.cpp:1958-1966`).
- **Tied to SM6.** The game runs on `PCD3D_SM6` (`run.log:744`), but the cook also prepares SM5 archives
  (`package.log:773-782`). The cache is specific to the shader platform (`PipelineFileCache.cpp:2196`);
  if another machine picks SM5, our cache will not fit. It is worth explicitly limiting the build to one
  format and verifying that `-D3D12TargetedShaderFormats=PCD3D_SM5` +
  `+D3D12TargetedShaderFormats=PCD3D_SM6` (`unreal/Config/DefaultEngine.ini:26-29`) really
  yield a single format in the cook.
- **The cache does not guarantee the absence of hitches in the first frames.** Precompilation from the cache goes in batches across
  frames (`r.ShaderPipelineCache.StartupMode`=1 Fast, `BatchSize`=50, `BackgroundBatchSize`=1 -
  `ShaderPipelineCache.cpp:56-78`), and our game starts drawing immediately. Either a warm-up
  (screen/pause + `NumPrecompilesRemaining`) is needed, or `PrecompileBatchSize`/`PrecompileBatchTime`
  (`ShaderPipelineCache.cpp:79-84,103-108`), otherwise the PSOs from the cache simply will not make it to frame 0.
- **Incomplete coverage.** Only drawn PSOs are recorded (`ShaderPipelineCache.h:57`); a run without
  interiors, without weather/night, without creatures will leave holes, and they will fire in those same first frames.
- **Saving.** Autosave is officially "broken" and disabled (`ShaderPipelineCache.cpp:114-119,136-142`);
  a killed process writes nothing. Only a correct exit or `r.ShaderPipelineCache.Save`.
- **Interaction with precaching.** Only entries whose saved precache result is
  `Missed/Untracked/TooLate` are compiled from the cache (`r.ShaderPipelineCache.PSOPrecacheIncludeMode`=2,
  `ShaderPipelineCache.cpp:193-201`), and with `r.ShaderPipelineCache.UsePrecachingThreadPool`=1
  entries from the cache go into the precaching pool (`ShaderPipelineCache.cpp:311-317,1192-1210`). If
  precaching is fixed, the set of entries in the cache will change - it is better to write the cache after
  the precaching question is resolved.
- **Cache bloat.** Every extra combination (weather, time, cell) adds PSOs; the file
  is staged into the pak without compression (`CopyBuildToStagingDirectory.Automation.cs:268`).
- **Manual step in the build.** Option B - copying the file after `package`; it must be formalized as an
  explicit step (otherwise a "clean" `game.py package` gives a cold build), and option C requires an
  editor commandlet, which contradicts ADR 0002 ("the editor does not participate in the build",
  [ADR 0002](../decisions/0002-runtime-loading.md)) - yet another argument in favor of B.

## 3. What we did not verify (doubts)

- Why exactly `Missed` and not `TooLate`/`NotSupported`: runs with
  `r.PSOPrecache.Validation=2` are needed (running the game is forbidden). Possible causes: renderer/global
  PSOs and compute PSOs simply do not go through per-component precaching; early `PrecachePSOs` calls before the shader map is ready (`MaterialShader.cpp:3483,3488`); a hash mismatch
  between the requested and the used PSO.
- Whether `.upipelinecache` is read **from a pak**: not verified; we verified a loose file next to the pak -
  it is read (see 2.4.1). The code opens the file via `IFileManager` (`PipelineFileCache.cpp:1923`), the path
  in our log is `../../../MorrowindUE/Content/...`, so a mounted pak should theoretically
  work; staging into the pak (`CopyBuildToStagingDirectory.Automation.cs:2142-2146`) additionally requires
  disabling the file deletion at cook time (see 2.3 B).
- The real effect: how many PSOs from the cache will manage to compile before frame 0 without a loading screen.
- `r.ShaderPipelineCacheTools.IncludeComputePSODuringCook=0` as a way to stop the cook from deleting our
  file in `unreal/Content/PipelineCaches/Windows/` - not verified.

## 4. Sources (file:line)

Engine, `C:/Program Files/Epic Games/UE_5.8/Engine/`:

| what | where |
|---|---|
| `PIPELINE_CACHE_DEFAULT_ENABLED = (!WITH_EDITOR)` | `Source/Runtime/RHI/Public/PipelineFileCache.h:19` |
| `r.ShaderPipelineCache.Enabled` / `.LogPSO` / `.ReportPSO` | `Source/Runtime/RHI/Private/PipelineFileCache.cpp:112,119,126` |
| `r.ShaderPipelineCache.ExcludePrecachePSO` / `.IncludeAllPrecachedPSOs` | `PipelineFileCache.cpp:135,144` |
| `r.ShaderPipelineCache.PrintNewPSODescriptors` | `PipelineFileCache.cpp:152-158` |
| `r.ShaderPipelineCache.SaveUserCache` (Shipping-only) | `PipelineFileCache.cpp:159-164` |
| `r.ShaderPipelineCache.LazyLoadShadersWhenPSOCacheIsPresent` | `PipelineFileCache.cpp:180` |
| bundled cache path `<Content>/PipelineCaches/<IniPlatform>/<Name>_<Fmt>.stable.upipelinecache` | `PipelineFileCache.cpp:2196` |
| `-nostablepipelinecache` | `PipelineFileCache.cpp:2197` |
| run recording file name (`Saved/CollectedPSOs/*.rec.upipelinecache`) | `PipelineFileCache.cpp:2288-2290` |
| user cache path (`Saved/<Name>_<Fmt>.upipelinecache`) | `PipelineFileCache.cpp:2293` |
| `BoundPSOsOnly` → recording file | `PipelineFileCache.cpp:2401-2404` |
| file reading and header check | `PipelineFileCache.cpp:1923,1931` |
| "skipping … (different …)", "Could not open …", "Opened … with N entries" | `PipelineFileCache.cpp:1958-1966,1996,1982` |
| `SavePipelineFileCache` saves the user cache | `PipelineFileCache.cpp:3450-3460` |
| `-psocache`, `-logpso`, `-reportpso`, `-logpsodetails` | `PipelineFileCache.cpp:3104,3116,3129,3145` |
| our log line | `PipelineFileCache.cpp:3491` (and compute - 3519) |
| logging call from `CacheGraphicsPSO` | `PipelineFileCache.cpp:3625` |
| "already precached at runtime" (Verbose) | `PipelineFileCache.cpp:3505` |
| `.upipelinecache` format version | `PipelineFileCache.cpp:105` |
| `EPSOPrecacheResult` | `Source/Runtime/RHI/Public/PipelineStateCache.h:78-87` |
| `r.PSOPrecaching` = 1 | `Source/Runtime/RHI/Private/PipelineStateCache.cpp:211-219` |
| `Missed` = no entry | `PipelineStateCache.cpp:3128-3130` |
| `Active` → `TooLate` | `PipelineStateCache.cpp:4822-4825` |
| PSO creation + file cache call | `PipelineStateCache.cpp:4775-4805` |
| `IsPSOPrecachingEnabled` | `PipelineStateCache.cpp:4957` |
| `r.DumpPipelineCache` | `PipelineStateCache.cpp:245-250` |
| D3D12: `GRHISupportsPipelineFileCache` / `GRHISupportsPSOPrecaching` | `Source/Runtime/D3D12RHI/Private/D3D12RHI.cpp:247-248` |
| `D3D12.PSO.DiskCache` = 0 and the comment "doesn't work anymore" | `Source/Runtime/D3D12RHI/Private/Windows/WindowsD3D12PipelineState.cpp:29-41` |
| `r.PSOPrecache.Components` = 1, `r.PSOPrecache.Resources` = 0 | `Source/Runtime/Engine/Private/PSOPrecache.cpp:18,26` |
| `r.PSOPrecache.ProxyCreationStrategy` | `PSOPrecache.cpp:34-40` |
| `UPrimitiveComponent::PrecachePSOs` | `Source/Runtime/Engine/Private/Components/PrimitiveComponent.cpp:5407-5435` |
| call from `SetMaterial` | `Source/Runtime/Engine/Private/Components/MeshComponent.cpp:109` |
| collecting PSOs from the shader map, requirements | `Source/Runtime/Engine/Private/Materials/MaterialShader.cpp:3462,3483,3488` |
| requirements for skeletal meshes | `Source/Runtime/Engine/Private/Components/SkinnedMeshComponent.cpp:750-763` |
| `r.PSOPrecache.Validation` | `Source/Runtime/Engine/Private/PSOPrecacheValidation.cpp:48-56` |
| `r.PSOPrecache.DumpStats` | `PSOPrecacheValidation.cpp:1564-1565` |
| `PSO_PRECACHING_VALIDATE` in non-editor | `Source/Runtime/Engine/Public/PSOPrecacheFwd.h:22` |
| `r.PSOPrecache.GlobalShaders` | `Source/Runtime/Engine/Private/PSOPrecacheSettings.cpp:17` |
| Windows: `r.PSOPrecache.GlobalShaders=1`, `KeepInMemoryForActiveMaterials=1` | `Config/Windows/BaseWindowsEngine.ini:26,71` |
| `[/Script/Engine.PSOPrecacheSettingsManager]` | `Config/BaseEngine.ini:3970` |
| "PSOs are only logged when actually drawn" | `Source/Runtime/RenderCore/Public/ShaderPipelineCache.h:57` |
| "user Saved / immutable copy in Game Content / merge commandlet" | `ShaderPipelineCache.h:68-71` |
| "Share Material Shader Code" requirement | `ShaderPipelineCache.h:74` |
| `r.ShaderPipelineCache.StartupMode` = 1 | `Source/Runtime/RenderCore/Private/ShaderPipelineCache.cpp:56-66` |
| `BackgroundBatchSize` = 1, `BatchSize` = 50, `PrecompileBatchSize` = 50 | `ShaderPipelineCache.cpp:67-72,73-78,79-84` |
| `SaveAfterPSOsLogged` = 0 | `ShaderPipelineCache.cpp:114-119` |
| `AutoSaveTimeBoundPSO` = MAX_int32, "feature is broken" | `ShaderPipelineCache.cpp:136-142` |
| `r.ShaderPipelineCache.SaveBoundPSOLog` (enabled by `-logpso`) | `ShaderPipelineCache.cpp:144-149,204-212` |
| `PSOPrecacheIncludeMode` = 2 | `ShaderPipelineCache.cpp:193-201` |
| `UsePrecachingThreadPool` = 1 | `ShaderPipelineCache.cpp:311-317` |
| `ShouldLoadUserCache`, cache name = project name | `ShaderPipelineCache.cpp:383-385,389-401` |
| console `r.ShaderPipelineCache.Open/Save/Close/SetBatchMode` | `ShaderPipelineCache.cpp:270-295` |
| save on application deactivation | `ShaderPipelineCache.cpp:663-671,1764` |
| `GetGameVersionForPSOFileCache` | `ShaderPipelineCache.cpp:677-697` |
| `Initialize` only for cooked data; opening after the shader library | `Source/Runtime/Launch/Private/LaunchEngineLoop.cpp:3198-3205,3668` |
| precompilation from the cache (`bFromPSOFileCache = true`) | `ShaderPipelineCache.cpp:1180,1192-1210` |
| `NumPrecompilesRemaining` | `ShaderPipelineCache.cpp:864-887` |
| the cook looks for `Build/<IniPlatform>/PipelineCaches/*<Lib>_<Fmt>.spc` | `Source/Editor/UnrealEd/Private/Cooker/ShaderLibraryCooking.cpp:436-437` |
| the cook builds `<Lib>_<Fmt>.stable.upipelinecache` | `ShaderLibraryCooking.cpp:470-471` |
| the cook deletes such a file from the source Content | `ShaderLibraryCooking.cpp:471-476` |
| commandlet launch condition (`IncludeComputePSODuringCook >= 1`) | `ShaderLibraryCooking.cpp:459-466` |
| `r.ShaderPipelineCacheTools.IncludeComputePSODuringCook` = 2 | `Source/Editor/UnrealEd/Private/Commandlets/ShaderPipelineCacheToolsCommandlet.cpp:73-79` |
| `bNeedsShaderStableKeys` from `[DevOptions.Shaders]` | `ShaderLibraryCooking.cpp:260-263` |
| `.shk` metadata in `<cooked>/Metadata/PipelineCaches` | `ShaderLibraryCooking.cpp:588-591` |
| `CreatePipelineCache` call at cook time | `Source/Editor/UnrealEd/Private/CookOnTheFlyServer.cpp:9798` |
| `Expand`/`Build`/`Dump` commandlet | `ShaderPipelineCacheToolsCommandlet.cpp:2964-2971` |
| cache merging | `Source/Editor/UnrealEd/Private/Commandlets/MergeShaderPipelineCachesCommandlet.cpp:65-66` |
| staging of `Content/PipelineCaches/<PlatformDir>/*.upipelinecache` | `Source/Programs/AutomationTool/Scripts/CopyBuildToStagingDirectory.Automation.cs:2142-2146` |
| `.upipelinecache` is not compressed in the pak | `CopyBuildToStagingDirectory.Automation.cs:268` |
| `[SystemSettings]` and `[ConsoleVariables]` sections for CVar | `Source/Runtime/Core/Private/HAL/ConsoleManager.cpp:590,607` |

Project:

| what | where |
|---|---|
| `package()`: BuildCookRun, `-cook -stage -pak -archive`, Development | `scripts/game.py:71-78` |
| archive and maps | `scripts/game.py:24,28` |
| game launch arguments and `-ExecCmds` | `scripts/game.py:98-140` |
| maps in the cook, `/Game/World` | `unreal/Config/DefaultGame.ini:10-14` |
| DX12 + SM6 | `unreal/Config/DefaultEngine.ini:26-29` |
| MICs from cooked parents, only texture and scalar | `unreal/Source/MorrowindUE/Private/Build/MwMaterialLibrary.cpp:16-18,49-51` |
| components are created at runtime | `unreal/Source/MorrowindUE/Private/World/MwCell.cpp:99`, `unreal/Source/MorrowindUE/Private/World/MwActorProbe.cpp:178,195` |
| `mw.fly` | `unreal/Source/MorrowindUE/Private/World/MwDevCommands.cpp:797-800` |
| `mw.crawl` | `unreal/Source/MorrowindUE/Private/World/MwDevCommands.cpp:1421-1435` |