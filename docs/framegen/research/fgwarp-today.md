# fgwarp today

## Sources

- Upstream's code at `framegen-ml` after the merge of `d70a4b7`: `dm/gfx/msl/fgwarp.metal`,
  `dm/gfx/nvn/nvn_fg.inc`, `dm/gfx/nvn/nvn_mtl.m`; `docs/reference/frame-rate.md` § Frame generation
  between held presents. Read 2026-12-10 by a research agent; the confidence finding checked by hand.
- Upstream's licence, so this is the one source we may build on directly.

## What it does

All figures for a 1920x1080 frame, `derived` from the code.

1. **Pyramid.** Luma (Rec. 601 weights) at quarter size with a 4x4 box (`fgw_luma0`,
   `fgwarp.metal:17`), then four halvings with a 6-tap binomial filter (`fgw_down2`, `:26`; 5 levels,
   `FGW_LEVELS`): 480x270 down to 30x17.
2. **Motion search** (`fgw_search`, `:59`). One vector per pyramid texel, overlapping, so one every 4
   screen pixels at the finest level. The cost is the summed absolute difference (SAD) over 3x3 texels,
   12x12 screen pixels at the finest level, plus a small penalty on long vectors.
   - The coarsest level searches every half-texel out to ±4 texels, ±256 screen pixels, with distance
     penalty 0.025 (`nvn_fg.inc:265-270`).
   - Each finer level tries zero, the 3x3 coarser vectors doubled, and ±1 texel around the winner;
     sub-pixel by a parabola fit at the finest level. A vector can stray about ±60 px from the coarse
     guess in total (32 + 16 + 8 + 4).
   - A 3x3 median smooths the vectors at the coarsest and finest levels (`:109`).
3. **Confidence** (`fgw_conf`, `:120`). For each finest-level texel it computes a soft confidence `u`
   between 0 and 1 (the SAD of the chosen vector against the local contrast), flags a "still overlay"
   (`u = 2`) where zero motion fits far better than the chosen vector, and adds the vector to one
   screen-wide average.
4. **Pin** (`fgw_pin`, `:142`). Zeroes motion within one texel of a still-overlay flag.
5. **Pick** (`fgw_pick`, `:164`). For each 2x2 block of screen pixels, the best of 11 candidates (zero,
   the screen-wide average, the 3x3 neighbouring vectors), judged by how well the two frames agree at the
   halfway point on 9 luma taps.
6. **Interpolate** (`fgw_interp`, `:187`). A pixel that agrees within 2.5/255 over the last three frames
   is copied from the current frame. Otherwise the best of the 4 nearest picks warps both frames to the
   halfway point; the output is a 50/50 blend of their low frequencies plus the current frame's fine
   detail.

**What it does not have:** any handling of regions one frame hides and the other shows (always 50/50);
a fallback for one region when unsure (fallbacks are whole-frame only: history breaks, no Metal 4, an
unsupported format); memory of the previous pair's vectors; a scene-cut test; a repeated-pattern test.

**The confidence is computed and thrown away.** The confidence texture is bound only to `fgw_pin`
(`nvn_fg.inc:280-281`), which reads it as `> 1.5`, the still-overlay flag. The soft `u` between 0 and 1
is never read (`derived`, checked in the code 2026-12-10).

## Numbers

- GPU time per generated frame: 3.25 ms p50, about 3.7 ms p95, before `d70a4b7` (`measured`, see
  `README.md`); 1.8 to 3.0 ms p50 in later sessions (`measured`, uncontrolled, see the A/B experiment).
- Texture reads per frame: pick about 100 million, interpolate about 120 million, the finest-level
  search about 10 million (`derived` from loop counts, not timed). So pick and interpolate are where
  time goes; the per-pass GPU split has not been measured.

## Why it fails where the owner saw it fail

`derived` from the code, to be confirmed on captures.

1. **Look-alike rows scrolling.** Two candidate vectors one row apart score equally well, and the
   distance penalty prefers the shorter, wrong one. The coarse levels blur the rows together, and ±1
   texel refinement cannot jump a whole row. Static UI pulls the screen-wide average towards zero. The
   black streaks are pixels warped from the wrong row or from beyond a clip edge, blended 50/50.
2. **Small figures under a turning camera.** A figure a few pixels wide at quarter size is blurred
   away at the coarse levels, so its vector starts as the background's, and the finer levels only try
   neighbouring vectors, which are background too.
3. **UI over motion wobbling.** The still test needs three frames to agree, which see-through or
   anti-aliased UI over a moving scene never does. The pin works on a 4 px grid, spreads 12 px and has
   no hysteresis (no memory of last frame's decision), so it flips from frame to frame.

## Open questions

- How far the save file list scrolls per frame against its row pitch: past half a row, two frames alone
  cannot tell which row is which, and only temporal or regional prediction helps. Measure on captures.
- The GPU time per pass (needs timestamps between dispatches).
