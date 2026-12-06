# Step 34: surface height and upscale probe, report (11.11.2026)

Specification: [2026-11-11-runtime-step34-height-upscale-design.md](../design/2026-11-11-runtime-step34-height-upscale-design.md).

## What was done

- **Height from the normal.** PBRify's Height model mirrored brightness: light mortar came out convex, and light
  patches became bumps. Therefore we derive the height by integrating the accepted PBRify normal (`pb`) via FFT. A
  wide blur (1/16 of the size) is subtracted from the result, the height is stretched by the 1st and 99th percentiles
  and written to `<cache>/materials/ph`. Script: `tools/height_bake.py`; `game.py materials` calls it after PBRify.
  Baking 4782 textures took 516 s, 0 failures. The sign was verified against the rotor: gx = -n.x/n.z, gy = +n.y/n.z.
- **M4a.** Height in BC4 (`MwEncodeBc4`, `PF_BC4`), on-disk cache `<cache>/materials/bc4` ('ATI1', Kind 5
  fingerprint, version 1). The map is built from the PNG on the texture's first load.
- **Texture selection.** `MwHeightScaleOf` by name: stone, rock, brick, cliff, wall, cobble, pave, road, mh_, vivec,
  velothi, ruin. Metal (including dwemer walls) gets 0.
- **Toggle.** `mw.gfx.height` and `-MWHeight=` (remaster 1, classic 0).
- **M4b.** Parent `M_MW_Opaque_Pom`: Custom node, 8-32 steps by view angle and linear refinement.
  - Depth is set in world centimeters: 3 cm, via screen-space derivatives of UV and world position. In texture
    fractions, ground stretched over meters got about 30 cm of depth and tore in bands.
  - Falloff 1200-2000 cm.
  - The V sign equals +1: at tripled depth A/B gives intact slabs; with -1 the seams skew.
  - Toggles `mw.gfx.height_gain` and `mw.gfx.height_vsign`.
- **Owner decision.** 11.11.2026 the owner chose a depth of 3 cm: "3 cm, go ahead". Frames: wall with cobblestone
  street, a street, and a rock, each without parallax, with 3 cm and with 6 cm.
- **M5, upscale probe.** Real-ESRGAN x4plus (ncnn-vulkan) processed 30 textures in 2.5 min. Not embedded, output
  below.

Classic is unchanged.

Review found and fixed:
- `Tol` name collisions when merging sources into shared batches, C4459;
- BC4 was marked as sRGB;
- depth in texture fractions;
- the V sign.

## Performance

Wall with cobblestone street in Balmora, 16:00, 2560x1440. The processes alternated; GPU was measured via
`mw.gfx_ab`:

| Round | Without parallax, GPU ms | With parallax, GPU ms |
|---|---|---|
| 1 | 11.80 | 11.74 |
| 2 | 11.99 | 11.82 |
| 3 | 12.06 | 11.64 |

View from the hill above Balmora: 19.38 / 19.62 and 15.58 / 16.35 ms. The difference is smaller than the spread
between rounds; the 1.5 ms threshold is met. Video memory grows by 30-100 MB: in Balmora 28 height maps, 17 MB.

Flyover `mw.fly short`, remaster, 2560x1440 without a frame cap:

| Weather | Average frame, ms | GPU, ms | Worst 2 s, fps | Video memory, MB (from and to) | Step 33: fps, MB |
|---|---|---|---|---|---|
| clear, 19:30 | 17.5 | 15.0 | 38.0 | 4511-4731 | 50.5, 4731 |
| ash storm, 12:00 | 19.6 | 16.8 | 39.1 | 4535-4760 | 37.0, 4728 |

Criteria met:
- not below 30 fps;
- video memory growth over the flyover 0.22 GB against a 0.5 GB threshold;
- peak video memory equals step 33.

At sunset the worst 2 s dropped from 50.5 to 38 fps. The average frame became better than at step 33 (19.5 ms), so
the drop is a jerk, not a constant cost. Likely causes: clouds after step 33 (4 samples, half resolution) and machine
load. The jerk at the start of the flyover (max 1.3 s) was there before too.

## Classic and cache

- Classic frames against step 33 (Seyda Neen at sunset and daytime, Balmora at sunset, ash storm): on average 0.4-4
  levels out of 255. Only the animated water waves and storm particles differ.
- `game.py materials` on a rerun: 4861 textures from cache, 0 built, 0 failures. Height: 0 baked, 0 failures. The 76
  PBRify rejections on tiny UI textures (4x4, 128x4) were present at step 33 as well.

## Upscale probe (M5)

Count: of the 4861 remaster textures (with mods), 1159 are smaller than 512: 822 at 256, 146 at 128, the rest
smaller. Almost all small textures are items, body parts, clothing, icons and UI, plants and trim (log ends, hinges,
locks, iron straps, paper lanterns). Large city and ground surfaces are already 512-1024 thanks to Intelligent
Textures.

Real-ESRGAN x4plus processed 30 small textures, taken from the cells of the most frequent ones in Seyda Neen and
Balmora. They were placed as a separate data folder `runtime/mods/UpscaleProbe` on top of the mods.

"Before / after" frames (Seyda Neen: dock, fern, silter strider, view from the start): a difference of 0.01-0.5% of
pixels, indistinguishable to the eye. Why - shown by a control run where the same textures were tinted red:

- Dock: only the log ends of the fence are red.
- Two streets of Balmora: no red at all.
- NPC at a door from a distance of 2.5 m: only the door hinges and the lantern are red. The small body and clothing
  textures on the NPC are not visible, only 0.1% of the frame.

Conclusion: with Intelligent Textures, small textures barely enter the frame, and upscaling gives nothing. I do not
propose embedding it into the preset. If the owner wants items in the inventory and up close, that is a separate task
with a different set of textures.

## Acceptance

- UE tests: 166, 0 failures.
- Quests (8 GB memory watchdog): 359 PASS out of a set of 362, 0 broken, 0 new failures - the same 3 FAIL as on main.