# Runtime plan step 20: performance

Date: 2026-10-19. Status: approved by the owner on 2026-10-19.

Basis: roadmap, section 3.2 (performance step, no later than stage 3). Reports of steps [18](../probes/2026-10-runtime-step18.md) and [19](../probes/2026-10-runtime-step19.md).

## 1. What is known

- **VSM queue overflow.** The message "[VSM] Non-Nanite Marking Job Queue overflow" is written on every flight, both
  full and short. It does not occur during interior traversal. All our meshes are non-Nanite: they are built at runtime.
- **Stuttering on the full flight.**
  - Step 18: 1, 2, 5 stutters per flight.
  - Step 19, without a frame rate cap: 49 stutters, mostly the render thread at 50-400 ms while the game thread is about
    2 ms.
  - Short flights of step 19 with a 60 frames per second cap: 0 stutters.
  - The full flight with this cap has not been run yet: this is the first measurement of the step.
- **Startup stutter.** Building the Lumen ray tracing pipeline (RTPSO) takes 124-155 ms. The PSO cache does not cover it.
- **The stutter line** already contains `gpu_ms`, `gt_ms`, `rt_ms` and NPC counters. Garbage collections, cell unload, and
  render thread waits are not in it.

## 2. Goal and scope

A full flight with no series of stutters and no VSM message, with memory and traversal speed no worse than step 19.

Out of scope:
- startup stutter - the owner's decision: hide it under the loading screen, which is built in the UI base (section 3.1
  of the roadmap);
- moving the build of equipped NPCs off the game thread;
- animation frequency per actor (URO);
- Nanite for statics.

## 3. Owner decisions (2026-10-19)

| # | Question | Decision |
|---|---|---|
| 1 | Step scope | full flight and stutters; VSM overflow |
| 2 | VSM | first raise the queue limit (`r.Shadow.Virtual.*`); if the message or stutters remain - do not let distant meshes cast shadows in VSM (distant cascades or distance field shadows) |
| 3 | Startup stutter | loading screen, together with the UI base |
| 4 | Acceptance | fly x3 and crawl: no more than 3 stutters per flight, memory up to 2.5 GB, traversal median up to 300 ms, no VSM message; frame measurement of 100 Farargs with a window |

## 4. Baseline measurement (Opus, 2026-10-19)

Full `mw.fly` with a 60 frames per second cap (step 19 build): 0 stutters, mem_peak_mb 1914, video memory 2.7 GB,
VSM message 1 time; 257 cells, 214 NPCs and 510 creatures without failures. The stutters of the full flight went away
together with the memory fix of step 19. Open: flight with a window without a frame rate cap.

## 5. Batches (trimmed based on the baseline measurement, owner 2026-10-19)

1. Muse, one task:
   - VSM queue limit via the `r.Shadow.Virtual.*` variables in `unreal/Config/DefaultEngine.ini`; if the message remains -
     shadows of distant meshes not in VSM;
   - stutter line: garbage collection in the stutter frame (time and whether it happened), cell unload (how many and
     destruction time), render thread and GPU waits;
   - verification with short flights.
2. Opus: fly x3 and crawl without a window; one flight and measurement of 100 Farargs with a window (when the owner
   allows the window); report.
