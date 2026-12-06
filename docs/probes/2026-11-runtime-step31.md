# Step 31: on-screen weather, report (05.11.2026)

Specification: [2026-11-03-runtime-step31-weather-particles-design.md](../design/2026-11-03-runtime-step31-weather-particles-design.md).
Branch `runtime/step31`. Status: awaiting owner acceptance.

## What was done

- Rain, thunderstorm, ash storm, blight, snow and blizzard outdoors, with weather transitions, only outside interiors.
- Presets: classic like OpenMW 0.48, remaster with dense rain, soft particles, storm fog and shelter under roofs.
- Modeled particles in cells (portion 4): fire, smoke, steam, fog. One component per cell, one batch per texture and
  blending, models are parsed once, ordered from far to near.
- Owner's choice on 05.11.2026 based on frames with moving particles: storm density 1.0, fog 2. Rain left at 1.5.

## Bugs found during acceptance

None of the green tests caught them; found via frames, long runs, `start_test` and `game.py quests`:

| Bug | From which portion | How it was found |
|---|---|---|
| particles did not move: `Step` lacked `Position += Velocity * Dt` | 1 | steam frame, one puff instead of a column |
| dead particles stayed in the array, the frame got more expensive over time | 1 | a frame run instead of 3 minutes took 20-40 |
| instances accumulated frame after frame, 2 fps in an interior | 4b | per-frame profile |
| crash after a level change: a plain pointer to the material in static | 1b | `start_test` |
| the main copy did not build: duplicate helper name in tests under unity | 4b | packaging in the main copy |
| a separate plane per batch: quest memory peak 4355 MB, the guard killed parts | 4b | `game.py quests` |
| wrong local space and auto play flag bits, read from the wrong node | 1a | cross-check against the game files |
| the editor marker `Tri EditorMarker` was drawn as geometry | before step 31 | model review |

The blizzard square that in portion 3 was blamed on the `blizzard.nif` model turned out to be a consequence of the stationary particles.

## Frames

`runtime/cache/reports/s31_p5/` (2560x1440, `c_` classic, `r_` remaster): `*_rain` Seyda Neen, `*_thunder` coastline,
`*_ash` and `*_blight` Balmora, `*_fall` Molag Mar. Summary `frames.png`. Storm settings sweep:
`runtime/cache/reports/s31_p5t/sweep.png`. Fire, smoke, steam, torch, weather after the movement fix:
`runtime/cache/reports/s31_p4b/c3.png`, `c4.png`.

## Effect cost

Remaster, 2560x1440, `mw.gfx_ab`: one process in one place, the effect switches every 3 s, 10 cycles, the first
second of each state discarded. Different runs cannot be compared: one configuration gives 11-20 ms per frame, the GPU
is occupied by the owner's virtual machine windows (mksSandbox and csrss, about 20-25%).

| Effect | Where | GPU, ms |
|---|---|---|
| storm fog | Balmora, ash | 2.29 |
| world particles | Seyda Neen | 2.62 |
| world particles | Falasmaryon, 95 placements, 5700 particles | -0.12 |
| soft edges of world particles | Seyda Neen | -0.60 |
| rain | Seyda Neen | -0.13 |
| rain shelter | Seyda Neen | 0.10 |
| soft rain particles | Seyda Neen | -0.05 |
| ash clouds | Balmora | -0.32 |

Values near zero mean the cost is indistinguishable from noise. Game thread: droplets 0.16-0.35 ms, shelter snapshot 0.5 ms,
world particles in an interior 0.17 ms update and 1 ms draw, frame 3 ms, 60 fps.

## Flight

`mw.fly short`, remaster, 2560x1440 without frame cap, three laps, `worst_2s_fps` excluding the first 5 s. The machine is not quiet.

| Weather | Average frame, ms | Worst 2 s, fps |
|---|---|---|
| clear | 11.8-16.3 | 45-67 |
| rain | 10.6-16.1 | 46-81 |
| ash | 13.6-20.5 | 39-51 (two laps out of three) |

The specification criterion, no lower than 45 fps in the worst 2 s: rain meets it, ash does not in one lap out of two (38.7), and
clear weather in the same spread also drops to 45. Not repeated on a quiet machine. The owner's 30-45 fps budget is met.
The third ash lap was killed by the memory guard: without a frame cap off-screen memory grows, `game.py` reports it, this
is not a game leak. At the start of every flight there is a render stutter of 0.4-1.8 s, cause not investigated.

## Quests

`game.py quests`, classic, set of 362. Result as before step 31: 359 PASS, 3 FAIL (the same `B7_DrathaHort`, `HR_FindTharen`,
`MV_ParalyzedBarbarian`), 0 broken, 0 new. 351 PASS in the full run, 8 quests of part 4 counted separately,
all PASS, peak 2055 MB.

Memory peaks in parts 1948-2351 MB (was up to 3106), except part 4: 4068 MB, the 4000 MB guard killed it, a repeat gave 3835 MB.
The same 8 quests pass separately at 2055 MB; which quest in the part causes the spike is not established.

## Open questions

- World particles outdoors cost 2.6 ms GPU at 370 particles, while in an interior at 5700 they are invisible in the measurement. Cause unknown.
- The memory spike in quest part 4.
- The 0.4-1.8 s stutter at the start of the flight.
- Waterfall: a white cloud covers the jet, stronger on the remaster. Not compared with the original.
- Blight is very red: this is the weather color from the settings, revisit in step 32.
- Blizzard from above is solid white, look from the ground together with Solstheim.
- Emitter targets and `AtNode`, `AtVertex` are only needed by creatures, moved to the step with their effects.
- Ambient + Sun particle tint and interior lighting from a single ambient: assumptions, particles do not receive point light.
- Snow and blizzard were verified by command without frames for acceptance, as decided in the specification.