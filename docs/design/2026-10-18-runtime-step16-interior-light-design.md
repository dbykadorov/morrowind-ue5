# Runtime plan step 16: interior lighting and actors in ray tracing

Date: 2026-10-18. Status: approved by the owner on 2026-10-18.

Basis: the owner's decision after the acceptance of step 15 (2026-10-17): dark interiors and actors outside ray
tracing - an intermediate step before stage 2; fly-through hitches are medium priority, silent morrowind is the
lowest (neither is in this step).

## 1. Why interiors are dark

This is a decision from step 4 ([report](../probes/2026-10-runtime-step4.md), "Interior environment"), not a bug:

- Interiors use the `MwInteriorLook` post-processing volume: **Lumen GI is off** (with GI everything outside light
  source radii was almost black: Lumen blocks skylight with the room's geometry, while OpenMW's ambient lights
  everything uniformly) and **constant exposure 1** (auto-exposure brightened interiors 2 - 3 times, brighter than
  OpenMW);
- light sources follow the OpenMW falloff curve, without units, brightness as in OpenMW (albedo * brightness);
- shadows - from the 8 sources nearest the player; MegaLights (shadows from all) is off: the step 4 probe showed
  hitches when enabling it from ini (likely PSO compilation), and candles under MegaLights are darker - the source
  sits inside its own model and the model shades its own light.

Result: the interior is lit like in OpenMW - flat cell ambient and source spots without bounced light. In the step
15 frame (Adanumuran cave) the first view came out black, the second - only near the lamps.

## 2. Actors outside ray tracing

Step 15 disabled ray tracing on NPC and creature components based on the hitch hypothesis. The hypothesis was not
confirmed: with ray tracing off, fly-through hitches are 3, 3, 1 - the same as with it on (1, 2, 1). The cost of
disabling: Lumen does not see actors - no light bounced from them and no reflections.

## 3. Goal and scope

Interiors should look like the game on Unreal: bounced light, shadows from fire, readable darkness, - without losing
Morrowind's mood (cell ambient and fog color, warm sources). Actors participate in lighting again.

Out of scope: outdoor light and atmosphere (a separate topic), fly-through hitches and PSO cache (medium priority),
animation.

## 4. Owner decisions (2026-10-18)

| # | Question | Decision |
|---|---|---|
| 1 | What interior light should be | Unreal with the Morrowind mood: Lumen GI, bounced light, cell ambient and fog color; the OpenMW look - via a toggle for comparison |
| 2 | Shadows from sources | try MegaLights again, interiors only, with a candle fix; if hitches or GPU worse than the threshold - the 8 nearest |
| 3 | Actors in ray tracing | restore everywhere, outdoors and in interiors |
| 4 | Acceptance criteria | before/after frames of six interiors (evaluated by the owner); interior GPU no more than +3 ms over current; three mw.fly short without step-15 hitches; crawl and full fly-throughs not needed - the step does not change loading |

## 5. Design (draft, refined by the answers)

- `MwInteriorLook`: Lumen GI on; cell ambient - not the skylight that Lumen blocks, but a fill light that GI does
  not suppress (variants are tried and measured: Lumen skylight leakage, post-process scattered light, weak
  shadowless light near the camera); exposure - constant with a correction, or auto-exposure within limits.
- Sources: the previous OpenMW curve; brightness is tuned from frames together with GI.
- Shadows: per the answer to question 2; a source standing inside its own model is not shaded by that model.
- Actors: the ray-tracing flag is enabled again (per the answer to question 3).
- The `mw.Light.Look openmw|unreal` toggle - the old and new looks in one build, for frame comparison.

## 6. Verification (draft)

- Set of interior views: Seyda Neen, Census and Excise Office; Vassamsi Grotto; Adanumuran cave; a tavern
  (Balmora or Ald-ruhn); dwemer ruins; a tomb. "Before" and "after" frames of the same views.
- GPU per view, as in the step 4 probe.
- Three `mw.fly short`; interior GPU no more than +3 ms over the OpenMW look on the same build.

## 7. Execution

Muse with a journal and metrics: probe ambient variants under Lumen (frames and GPU), then implement; Opus -
specification, tasks, review, frames for the owner. The full set of runs - only with the owner's permission.
