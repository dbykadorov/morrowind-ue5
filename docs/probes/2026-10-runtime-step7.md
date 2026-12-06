# Runtime plan step 7: report

Date: 2026-10-09. Status: accepted by the owner on 2026-10-09. Specification: [2026-10-09-runtime-step7-dds-design.md](../design/2026-10-09-runtime-step7-dds-design.md). Plan: 120-runtime-step7-dds.md.

The game takes textures from Data Files (loose files and BSA) without re-encoding. DDS with BC1/BC2/BC3 go to video memory as-is; TGA/BMP are decoded on the CPU. Switch -MWTextureSource=cache|data, default cache until acceptance. mw.verify_textures compares the top mip and transparency statistics against the PNG cache.

## Comparison against the reference (mw.verify_textures)

mw.verify_textures (data): textures=2008 bc=2005 rgba=3 unpacked=3 differ=0 missing=0 bad_cache=0 max_mean=0.000 max_abs=0.

Before the fix differ=1987: the C++ BCn decoder divided the interpolation by 2, read color before transparency in BC2/BC3, and did not fully read BC3 transparency indices; the DDS test did not compare BC2/BC3. The decoder was rewritten following Pillow, and the test now compares all formats (b3edafd).

## Reference frames (mw.shots)

10 views, cache vs data: mean deviation 0.40-1.90 out of 255, pixels with deviation greater than 16 - 0.00-1.76%. Indistinguishable to the eye (town compared side by side). Frames: `runtime/cache/reports/shots_s7_cache`, `shots_s7_data`.

## mw.fly

Stutters (frames longer than 50 ms) over the whole route, 5 runs each: data 9, 12, 6, 2, 0 (mean 5.8); cache 2, 3, 6, 10, 3 (mean 4.8). Step 6: 3.

GPU on average on the seyda_neen segment: data 11.5-13.6 ms, cache 8.7-13.7 ms; step 6: 9.3-12.1.

mem_peak_mb: data 1813-1830, cache 1875-1898; step 6: 1880.

Loading summary on data: textures=1168 failed_textures=0 textures_bc=1168 textures_unpacked=0.

Stutter analysis (Muse measurements, not merged into the branch): loader work on the game thread in stuttering frames is at most 7 ms out of 50-68 ms; stutters are caused by the render thread and GPU, and the spread between runs is larger than the difference between data and cache. Texture creation on the game thread per flight: data 32-40 ms total (no more than 1.0 ms per texture), cache 128-156 ms (up to 3.4 ms).

## Game on data

mw.walk on data: passed. mw.crawl on data: 1134 interiors, failed 2 (ken's test hole, Magas Volar - the same as in steps 5 and 6), median 210 ms, max 450 ms (step 6: 199 / 380).

## Tests

pytest 227 passed. UE tests MorrowindUE: 33 tests, 0 failed.

## Step acceptance (specification section 6.2)

| Item | Status |
|---|---|
| 1. mw.verify_textures: size matches, top mip matches within tolerance, transparency statistics match the cache .json | done |
| 2. Step 2 reference frames on data and cache: indistinguishable to the eye | done |
| 3. mw.fly: stutters and GPU no worse than step 6; GPU memory no more than with the cache | done with a caveat: mean stutter count 5.8 vs 3 in step 6, but on cache under the same conditions 4.8 with a spread of 0-12; the cause is rendering and GPU, not textures; GPU in the same range, memory 50-80 MB lower |
| 4. mw.walk, mw.crawl - same as in step 6 | done |
| 5. Python and C++ tests pass | done |

## What remains open

- `-MWTextureSource` default `data` after acceptance (`-MWTextureSource=cache`, `game.py run --cache-textures` - PNG cache).
- Meshes and materials still come from the cache (step 8).
- Flight stutters (rendering and GPU) - carried over from earlier steps.

## Note

A BCn mip chain truncated before 1x1 goes to video memory as it is in the file (owner decision 2026-10-09).