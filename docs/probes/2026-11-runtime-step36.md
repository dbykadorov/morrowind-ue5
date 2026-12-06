# Step 36: distant view polish

Date: 12.11.2026. Specification: `docs/design/2026-11-12-runtime-steps36-38-graphics-finish-design.md`, section 4.

## What was done

1. **Classic does not build the distant layer** (`Game/MwGameMode.cpp`, FinishExterior): Build is called only when
   `MwGfx::Current().bDistantLand`. The classic log has no "distant land chunks=" or "distant statics" lines
   The classic frame is the same: difference from the previous frame is 0.79 out of 255 per channel.
2. **Distant land brightness**: LandGain parameter in `M_MW_DistantLand` (BaseColor = VertexColor * LandGain * (1 - f)),
   variable `mw.distant.land_gain`, default 1.25. Measurement from above Balmora (600 m, fog and haze disabled),
   brightness ratio of distant to near ground at the ring edge: 0.89 at 1.0, 1.04 at 1.3, 1.17 at 1.6; at 1.25 -
   1.016 (norm 1.0 +-0.1).
3. **Silhouette haze**: `mw.distant.static_haze_scale`, a HazeMin/HazeMax multiplier for silhouettes only. Frames
   from the sea toward Vivec at 1.0 / 0.7 / 0.5, owner choice 0.7 - the default; the sea_def frame matches
   sea_s07 (horizon strip 0.76 out of 255).

Both new numbers go through the step 35 "set only on change" path.

## Checks

- Build, tests 168/0, packaging - successful.
- Final 2x2 frame: seam without haze, eye-level view, Vivec from the sea, classic.

## Notes

- The first top-down seam measurement with haze was unusable: from 600 m all distant land is under full haze (pale,
  ratio 2.5), and the multiplier is barely visible in the frame. Color comparison - only with haze disabled.
- During one measurement run the owner's machine crashed (screen went dark, reboot, bugcheck 0xD1 in the log) after several
  days without a restart; the repeat on a fresh system passed cleanly, no DXGI/TDR errors in the logs. The cause is
  outside the game (driver or hardware), but keep it in mind for long run series.