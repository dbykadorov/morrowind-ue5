# Runtime plan step 21: UI base

Date: 2026-10-20. Status: approved by the owner on 2026-10-20.

Basis: roadmap, section 3.1. Before stage 3 a common UI framework is
needed so that the screens of stages 3-9 (inventory, dialogue, journal, saving) are not each built in its own way. The
reference for look and layout is OpenMW 0.48 (`files/data/mygui/*.skin.xml`, `*.layout`, downloaded into
`vendor/OpenMW-src/mygui/`).

## 1. What already exists

- `Game/MwHUD`: loading screen, error and door label - engine text drawn on the HUD canvas.
- `Game/MwCellListWidget`: the F2 window with a cell list on Slate in C++ (search, list, Enter, Esc).
- Inventory of UI assets (`tools/tes3tool/ui_assets.py`, branch g-ui): 1725 files.
  - Window frames: thin strips `menu_thin_border_*`, `menu_thick_border_*`, `menu_head_block_*`.
  - Buttons in three states; strips `menu_bar_*`; cursors `tx_cursor*`; crosshair `target.dds`.
  - Splash screens `Splash/*.tga` 1024x1024.
  - UI DDS without mip levels.
- Fonts (`tools/tes3tool/fonts.py`): `.fnt` bitmaps + `.tex`, 256 cp437 slots, color in alpha. The game UI uses
  `century_gothic_font_regular` (16) and `century_gothic_big` (20); `daedric_font` - for scrolls.
  There is no Cyrillic (backlog).
- The game already builds textures from DDS at runtime (`Build/MwTextureBuilder`).

## 2. Goal and scope

The framework on which all game screens are built, in the original Morrowind look, plus what the player sees right away:
the loading screen and the HUD.

Out of scope:
- screens of stages 3-9 (inventory - stage 3, the next step);
- health, magic, fatigue bars and the compass - with the character (stage 7);
- main menu and settings;
- Cyrillic.

## 3. Owner decisions (2026-10-20)

| # | Question | Decision |
|---|---|---|
| 1 | Technology | Slate in C++, like the F2 window; no widget assets |
| 2 | Look | original: frame, button, bar and cursor textures and Morrowind bitmap fonts from the player's files, layout as in OpenMW |
| 3 | Scope | window framework; loading screen; HUD (crosshair, label under the crosshair, floating messages, MessageBox with buttons) |
| 4 | Scale | by screen height in whole and half steps (720 lines = 1.0), plus a multiplier setting |

## 4. Design (draft)

- **Assets.** `UI/MwUiAssets`: UI textures from BSA by name, via `MwTextureBuilder`; Slate brushes
  (`FSlateBrush`) on top of them. Font - a custom text widget `SMwText`: draws glyphs of the bitmap font as rectangles
  with the slot's UV region (`.tex` in alpha, text color - tint). Line wrapping and alignment - inside the widget.
- **Elements.** Window frame from strips and corners (like the `MW_Window` skin in OpenMW), button in three states, list
  with scrolling, bar, tooltip, cursor `tx_cursor`.
- **Windows.** `UMwUiSubsystem`: stack of windows, modality, dragging by the title bar.
  - A window is open - "UI" input mode: cursor visible, walking and looking are stopped.
  - All windows are closed - "game" mode.
  - Esc closes the topmost window. Focus is on the topmost window.
- **Scale.** `scale = max(1, round_half(height / 720)) * mw.UI.Scale`. Bitmaps are drawn without smoothing at whole
  scales.
- **Loading screen.** A random splash from `Splash/` and a progress bar. The screen is held until the start cells are
  ready, plus N frames after (N is tuned so that the Lumen pipeline build stutter goes under the screen; measurement in
  the stutter line).
- **HUD.**
  - Crosshair `target.dds`.
  - Label under the crosshair in the game's style (now the door; later - items of stage 3).
  - Floating messages - a stack at the bottom of the screen, fading out after a few seconds.
  - MessageBox: modal window with text and buttons, the answer goes back to the calling code (scripts, stage 5).
- **The F2 window** is migrated to the new elements - the first check of the framework.
- **Commands.**
  - `mw.ui_shot <window> file=...` - a window frame for acceptance.
  - `mw.msgbox "<text>" <buttons...>`.
  - `mw.UI.Scale`.

## 5. Batches for Muse

1. Assets and text: `MwUiAssets`, `SMwText`, verification of glyph layout against `fonts.py` (UE test on a fixture);
   a frame of a text line.
2. Elements and windows: frame, button, list, bar, cursor, `UMwUiSubsystem` (stack, input mode, Esc, scale);
   the F2 window on the new elements; frames.
3. HUD and loading: crosshair, label, messages, MessageBox, loading screen with splash; a short flight (startup
   stutter under the screen).
4. Opus: frames for the owner (window, MessageBox, HUD, loading screen at 720 and 1440 lines), review in the game,
   report.

## 6. Acceptance

- Frames of the window, MessageBox, HUD and loading screen resemble the original (assessed by the owner).
- Scale: 720 and 1440 lines, text is crisp.
- Input: window open - the character stands still, cursor visible; Esc closes it.
- The startup stutter is not visible: it is under the loading screen.
- UE tests and pytest pass; a short flight without new stutters.
