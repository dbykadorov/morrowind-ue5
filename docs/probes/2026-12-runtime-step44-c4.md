# Runtime step 44 C4 acceptance

## Save and load

The save path uses the active gameplay cell and records game-space coordinates. An exterior save records the grid under the pawn even while the cache contains interiors. Loading either slot uses ordinary map travel.

The C3 baseline reproduced both faults. The Tradehouse slot included the interior placement offset in its Z coordinate. A slot written after exiting to grid `-2,-9` recorded the cached Tradehouse as its cell. The corrected build round-tripped a slot from Fargoth's House in the second cache slot and an exterior slot after leaving the Tradehouse. In both probes the final cell, translation and pawn yaw matched.

## Scripts and dialogue

`GetPCCell` uses the resolved player cell name with a case-insensitive prefix match in OneWorld mode. Its input has no cell name until the scene is ready. The automation regression initially failed the three positive prefix assertions. The implementation passed the focused case. The final Win64 package built successfully and the full UE suite passed 220 of 220 tests.

The OneWorld Classic trace recorded one active cell and three local script runs in the Tradehouse. The exterior had nine active cells and 44 local runs. Each observed door edge produced a `CellChanged` frame and zero inactive references in the scheduler. The entry and return checks use the runtime's `CellChanged` event and active-reference scheduling.

| Scenario | Standard travel | OneWorld |
| --- | --- | --- |
| `rules_blades` | PASS, INFO `26164482857116358` | PASS with the same INFO after a real door entry, exit and cached return. Both dialogue participants resolved to the Tradehouse. |
| `MS_FargothRing` | PASS, INFO `2507536232473510507` and `3245423813243151497` | PASS with the same INFO records after a real door exit. Both dialogue participants resolved to Seyda Neen. The quest fixture seeded the ring. |

## Reproduction

Use the Classic preset, exterior start `-2,-9`, and the Intel adapter selected with `--engine-arg=-graphicsadapter=1` on the test host. Use `--engine-arg=-MWOneWorld --engine-arg=-MWOneWorldContextTrace` for the instrumented runs.

- Baseline with the OneWorld switch off: `mw.quest_run MS_FargothRing rules_blades quit`
- Interior quest: `mw.door_timing route=Tradehouse+out+Tradehouse quest=rules_blades expect=1 quit`
- Exterior quest: `mw.door_timing Tradehouse n=1 quest=MS_FargothRing expect=1 quit`
- Interior save: `mw.door_timing route=Tradehouse+out+Fargoth savecheck expect=1 quit`
- Exterior save: `mw.door_timing Tradehouse n=1 savecheck expect=1 quit`
- Pressure: `mw.door_timing Tradehouse n=2 expect=1 quit` with `--vram-limit-mb 0 --engine-arg=-MWVramLimitMb=500`

The console probes are accepted on their explicit PASS lines. The Windows bootstrap executable can return zero when the child probe logs a failure.

## Cache resources

A hidden cell stays referenced by the loader and keeps its assets for a warm return. Eviction destroys the cell and schedules the usual idle sweep of unused meshes, textures, materials and NPC resources. Under video-memory pressure the cache drops inactive cells and requests garbage collection. In the C4 pressure run, an engine-only VRAM limit of 500 MiB caused an eviction after each exit. The second entry rebuilt the Tradehouse. All four transitions used the same world. The external runner limit was disabled for this probe.
