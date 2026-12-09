# Classical fixes

Game-agnostic improvements to a block-matching interpolator like `fgwarp`, from optical flow research,
TV motion interpolation chips and AMD's FSR 3.

## Sources

Read 2026-12-10 by a research agent; costs are `derived` from texture read counts in `fgwarp`, not timed.

- FSR 3 frame interpolation and optical flow (AMD FidelityFX SDK): see
  [FSR 3 frame interpolation](fsr3-frame-interpolation.md).
- Sundaram, Brox, Keutzer, "Dense point trajectories by GPU-accelerated large displacement optical flow",
  ECCV 2010 (forward-backward consistency).
- de Haan et al., "True-motion estimation with 3-D recursive search block matching", IEEE TCSVT 1993:
  https://dblp.uni-trier.de/rec/journals/tcsv/HaanBHO93.html
- Kroeger et al., "Fast Optical Flow using Dense Inverse Search", 2016: https://arxiv.org/abs/1603.03590
- Niklaus, Liu, "Softmax Splatting for Video Frame Interpolation", 2020: https://arxiv.org/abs/2003.05534
- Patents: US8537283 (regional dominant motions), US5889890 and US9197891 (periodic structures),
  US9807339 and US8396302 (logo and overlay detection).

## The ideas

| Failure | Idea | Cost | Generality |
|---|---|---|---|
| rows, figures, UI | **Use the confidence `fgwarp` already computes:** where unsure, output one real frame's pixel (the current frame's, or the side that agrees better) instead of the blend | about 0: the texture exists | all games |
| rows (streaks), figures | **Occlusion:** search both directions; where they disagree, the region is hidden in one frame, so take it from the other only | +5 to 10% of reads | all |
| rows, figures, shimmer | **Temporal candidates (3-D recursive search):** add the previous pair's vector at each place, and small nudges of it, as candidates in search and pick | +10 to 25% of pick | all |
| rows | **Regional dominant motions:** the top few vectors per screen tile, from a histogram, instead of one screen-wide average | small (`assumed`) | all |
| rows | **Ambiguity test:** a second near-equal best match at a distance marks the vector unsure, which feeds the first idea | a comparison | all |
| figures | **Per-pixel refinement** at half or full size (DIS inverse search, PatchMatch-style propagation) | DIS: 300 to 600 frames/s at 1024x436 on one CPU core (`reported`); GPU cost unknown | all |
| rows, figures | **Forward splatting:** push vectors to the halfway frame with a priority (atomics), fill holes from a blurred mip pyramid; softmax splatting for colour | moderate (`assumed`) | all |
| UI | **Persistent overlay mask:** per pixel, count frames where an edge stays put while its surroundings change; with hysteresis, masked pixels come from the current frame | one full-size pass + an 8-bit history: 5 to 10% of interpolate | all, but UI that moves still needs motion |
| cuts | **Scene-cut test:** luma histograms over a 3x3 grid of screen sections; on a cut, generate nothing (show the previous real frame again) | tiny | all |

## Patterns worth taking

The ranked shortlist, cheapest and most likely first (`assumed`, the research agent's ranking):

1. Use the confidence: one-sided output where unsure.
2. Temporal candidates in the finest search and in pick.
3. Regional dominant motions instead of the screen-wide average.
4. A persistent overlay mask with hysteresis.
5. The ambiguity test, feeding 1.
6. The scene-cut test.

Then the larger steps: two-way occlusion, then per-pixel refinement for small figures.

## What we cannot use, and why

- **Patents.** Recursive search, periodic-structure handling and logo detection are crowded patent areas
  from TV chips. Which patents are still in force has not been checked. It matters before any upstream
  pull request; it does not stop offline experiments. Idea 1 is plain use of our own code.

## Open questions

- The real GPU cost of each idea on the M5 Max (all costs above are read counts).
- Whether one-sided output where unsure looks better to the owner than a blur: a hold on a few pixels
  can itself read as judder.
