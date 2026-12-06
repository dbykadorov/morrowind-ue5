# Runtime plan Step 21: report

Date: 2026-10-20. Status: accepted by the owner on 2026-10-20. Specification: [2026-10-20-runtime-step21-ui-base-design.md](../design/2026-10-20-runtime-step21-ui-base-design.md). Plan: 270-runtime-step21-ui-base.md.

Commits for runtime/step21:
- groundwork merges: acc2e69 (g-items-cpp), b1e8246 (g-dialogue), 0f87823 (g-scripts), 1d8e286 (g-ui);
- a6155c7 / bb0718b - specification and plan;
- b285cf9 / 1fbdf57 - fonts, resources, SMwText;
- f2730f4 / d93c4f9 - scale, elements, windows, F2;
- e7dad73 / 6cb59d5 - fixes, HUD, loading screen;
- this report.

The game has a UI base in the style of the original Morrowind: windows, buttons, lists, bars, MessageBox, HUD, and a loading screen. Everything is drawn with textures and bitmap fonts from the player's files; the scale is set by screen height.

## Owner decisions

- 1: Slate in C++, without widget assets.
- 2: original look - Morrowind textures and bitmap fonts, layout as in OpenMW.
- 3: the step includes the window framework, the loading screen, and the HUD (crosshair, caption, messages, MessageBox).
- 4: scale by screen height (720 lines = 1.0, step 0.5) and the `mw.UI.Scale` multiplier.

## What was done

- **Fonts.** `Data/MwBitmapFont` reads `.fnt` and `.tex` and lays out text: glyph widths, kerning, line wrapping,
  alignment. The layout was cross-checked against `fonts.py` on 11 cases.
- **Text.** `UI/SMwText` draws per glyph within a rectangle, no smoothing, in integer scales.
- **Resources.** `UI/MwUiAssets` and `UI/MwUiTheme` take UI textures from BSAs and standalone files (DDS, TGA)
  and build brushes from pieces, like OpenMW skins. The theme waits until the renderer accepts the textures: without this the game crashed
  when a window was open on the first frame.
- **Scale.** Engine scale is disabled: the DPI curve is flattened to 1.0, by default it gives 2/3 at 720 lines.
  Custom scale - `UI/MwUiScale`: at 1440 lines the UI is exactly twice as large.
- **Elements and windows.**
  - Elements: window frame with title and dark backdrop, button in three states, list with scrolling and
    a scrollbar sized to the visible portion, bar, tooltip, `tx_cursor` cursor.
  - `UI/MwUiSubsystem`: window stack, modality, dragging. While a window is open, the pawn does not move and does not
    rotate the camera, and the cursor is visible. Esc closes the topmost window.
  - The F2 window (cell list) was moved to the new elements.
- **HUD.** Crosshair `target.dds`, caption under the crosshair (currently for doors), messages at the bottom of the screen with fading
  (`mw.msg`), MessageBox with buttons and a response into the handler (`mw.msgbox`).
- **Loading screen.** A random splash image from `Splash/` and a progress bar. The screen stays up while the starting
  cells are being built, plus `mw.UI.LoadingHoldFrames` = 45 frames.
- **Commands for verification:** `mw.ui_text_shot`, `mw.ui_shot window=demo|celllist|msgbox|hud|loading`,
  `game.py run --res WxH`.

## Frames

`runtime/cache/reports/`:
- `ui_demo_720.png`, `ui_demo_1440.png`;
- `ui_celllist_720.png`;
- `ui_msgbox_720.png`;
- `ui_hud_720.png`;
- `ui_loading_720.png`.

The owner reviewed the frames: "looks good".

## Checks (controller, build 6cb59d5)

- Editor build and packaging passed.
- UE tests: 77, 0 failed, including `MorrowindUE.Data.BitmapFont`, `MorrowindUE.UI.Scale`,
  `MorrowindUE.UI.WindowStack`.
- pytest: 799 passed.
- Short flight: no hitches from 50 ms; with a threshold of 30 ms there are 7, each 30-36 ms. The startup hitch of 124-155 ms is
  not visible: it went under the loading screen. Peak memory 1905 MB.

## Execution

- Muse, four batches:
  - batch 1 - about 2 hours;
  - batch 2 was stopped by the controller on a crash; batch 2b found and fixed the cause;
  - batch 3 was stopped by the controller after about 100 minutes: it never wrote the report, so the controller verified the edits and
    the frames.
- The memory spikes in Muse's batch 1 runs came from replacing the exe over the old packaging; this is forbidden in the tasks.
- On October 20 around noon, on this machine, idling at startup took 5.3 GB on any build, including step 20, with the
  same game counters. By evening everything was back to 1.9 GB without a reboot. The cause was not found; likely a driver
  state.
- While the batches were going, Muse did groundwork for stages 3, 4, and 6. The branches are not merged:
  - muse/g-tooltips - tooltips and captions;
  - muse/g-hyperlinks - links to topics in dialogue lines and the journal.

## What remains open

- There is no tooltip on the demo window frame.
- The demo list starts at the 4th row.
- The caption under the crosshair is only for doors so far; for items, NPCs, and containers it is stage 3 (tooltips are already marked in
  muse/g-tooltips).
- The VSM queue overflow message sometimes appears while idling at startup; it did not occur in the step 20 flights.
- The F2 search field still uses the engine font.
- There is no Cyrillic in the fonts (backlog).
