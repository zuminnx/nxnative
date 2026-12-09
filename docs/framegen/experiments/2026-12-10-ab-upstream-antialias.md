# A/B by eye: does upstream's anti-aliased `fgwarp` fix the save file list?

**Verdict: no. With upstream's `d70a4b7` (an anti-aliased motion pyramid and a finer coarsest search),
scrolling Fire Emblem: Three Houses' save file list breaks up in generated frames just as before.**

Measured by eye by the owner on 2026-12-10: a judgement, not a number.

## Regime

- M5 Max, Fire Emblem: Three Houses (`010055D009F78000`), a window, 60 fps game, frame generation on
  (`DM_FRAMEGEN=1`) on the 120 Hz display link (`DM_PRESENT_LINK=2`), synthesizer at 1920x1080 (motion
  at 480x270).
- **A:** the Dec 7 test app, built from upstream `fbc16fb` plus this fork's 60 -> 120 changes: `fgwarp`
  before `d70a4b7`.
- **B:** built from `6705c5b` (`framegen-ml` with upstream merged through `d70a4b7`, plus the owner's
  `personal` commits): `fgwarp` after `d70a4b7`. `check_t_framegen` passed 48 of 48 and 4 of 4 on that
  tree, with the Metal debug layer (`measured`).
- The same saves in both (the canonical save's contents); the owner scrolled the save file list in each.

## Results

- **The save file list: same breakup in B as in A** (`measured`, by eye). Rows look alike, so the motion
  search matches a row to its neighbour and pastes pieces of it in; dark gaps between rows are dragged as
  black streaks (screenshots from A in the session that found it; not kept, as they are game frames).
- GPU time per generated frame, from each session's log, 600-frame windows at 1920x1080 (`measured`, but
  **not a controlled comparison**: different scenes and lengths, so no verdict on cost is drawn from it):
  A 2.19 to 2.56 ms p50, 3.91 to 5.10 ms p95 (3,600 frames); B 1.76 to 2.98 ms p50, 3.91 to 5.11 ms p95
  (1,800 frames). Upstream reports +2.3% p50 for `d70a4b7` at 1440p on an M4 Pro (`reported`).

## What it changes

- The look-alike rows failure is not aliasing in the motion pyramid, so it stays open for step 3. It is
  the ninth scene of eval set v1.
- `fgwarp` after `d70a4b7` is the baseline from now on: the GPU time baseline in `README.md` predates it
  and is measured again on B.
