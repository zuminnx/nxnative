# 2b: fgwarp's quality on eval set v1

**Verdict: fgwarp halves the error of showing the previous frame again (FLIP 0.087 against 0.171) and
beats a plain 50/50 blend overall, but on its worst frames it is worse than the blend in three scenes
(a nearly still textured wall and HUD text, a spell, a camera cut), so by the win rule it would not
replace even the blend. Its hardest failures are scrolling rows of text and camera cuts.**

Roadmap step 2b. All numbers `measured` on the M5 Max, 2026-12-10: Fire Emblem: Three Houses
(`010055D009F78000`), eval set v1 (19 scenes, 118 held-out frames each, 2,242 in all), 1920x1080, the
unchanged fgwarp after upstream's `d70a4b7`, run offline by `t_framegen eval` (step 2a).

## How it was scored

- **The task.** Each frame of a scene is held out and generated from the real frames on either side.
  The eval frames are consecutive 60 fps presents, so the two neighbours are 1/30 s apart: the task is
  30→60, with twice the motion between neighbours that 60→120 in game has. Absolute scores are
  therefore harsher than in game; comparisons between methods on the same frames are what count.
- **The scores** (Nakawari `tools/score.py`). FLIP: NVIDIA's perceptual error, 0 to 1, the mean of its
  per-pixel error map at 67 pixels a degree, LDR; lower is better. LPIPS: a learned measure of how
  different two pictures look (AlexNet, the standard), lower is better. PSNR in dB, and SSIM. Flicker:
  generated frames j and j+2 come from the same stream and are shown one after the other with a real
  frame between them; flicker is the mean change of FLIP's error map from one to the next.
  "Worst 5 %": the mean of a scene's 6 worst frames.
- **Two trivial methods** scored on the same frames, as the floor: *repeat* shows the previous real
  frame (frame generation off), *blend* averages the two neighbours 50/50 (no motion at all).
- **Checked before use** (`tools/scorecheck.py`, expectations from the requirement): identical frames
  score perfectly; Gaussian noise of sigma 4 gives 36.09 dB as it must; four times the noise costs 11.99
  dB (12.04 expected); the scorer pairs every frame with its own real frame, and frames labelled one
  off are caught; the win rule gives the demanded verdict on five synthetic candidates. 10 of 10 pass,
  and a planted bug in the rule's hard-frames test makes its check fail.

## The numbers

fgwarp, with the two trivial methods for comparison:

| Scene | FLIP | FLIP, worst 5 % | LPIPS | LPIPS, worst 5 % | PSNR | Flicker | FLIP: repeat / blend | Worst 5 % FLIP: repeat / blend |
|---|---|---|---|---|---|---|---|---|
| `01-walk` | 0.1313 | 0.1723 | 0.2338 | 0.2823 | 23.14 | 0.1028 | 0.2630 / 0.2355 | 0.2870 / 0.2591 |
| `02-close` | 0.1251 | 0.2046 | 0.2133 | 0.4586 | 23.83 | 0.0954 | 0.2631 / 0.2320 | 0.3109 / 0.2779 |
| `03-map-scroll` | 0.0990 | 0.2248 | 0.1381 | 0.3360 | 25.78 | 0.0916 | 0.2553 / 0.2303 | 0.3597 / 0.3114 |
| `04-small-figures` | 0.1327 | 0.2085 | 0.2448 | 0.4407 | 22.61 | 0.1070 | 0.2406 / 0.2177 | 0.3483 / 0.3123 |
| `05-dialogue-moving` | 0.1530 | 0.3333 | 0.2547 | 0.5302 | 23.04 | 0.1137 | 0.2448 / 0.2232 | 0.3771 / 0.3572 |
| `06-menu` | 0.0102 | 0.0762 | 0.0141 | 0.1637 | 42.37 | 0.0110 | 0.0103 / 0.0081 | 0.0831 / 0.0422 |
| `07-spell` | 0.0721 | 0.2080 | 0.0930 | 0.2402 | 26.41 | 0.0602 | 0.1007 / 0.0784 | 0.2511 / 0.2016 |
| `08-fade` | 0.0160 | 0.0761 | 0.0267 | 0.1190 | 49.66 | 0.0121 | 0.0332 / 0.0222 | 0.1553 / 0.1364 |
| `09-cut` | 0.0149 | 0.1351 | 0.0198 | 0.2345 | 36.01 | 0.0187 | 0.0170 / 0.0153 | 0.1200 / 0.1263 |
| `10-list-scroll` | 0.1904 | 0.4036 | 0.2471 | 0.4958 | 26.68 | 0.1620 | 0.2615 / 0.2661 | 0.4074 / 0.4158 |
| `11-spin` | 0.1281 | 0.2170 | 0.1715 | 0.2895 | 22.36 | 0.1078 | 0.3049 / 0.2729 | 0.3916 / 0.3556 |
| `12-sky` | 0.1312 | 0.2638 | 0.1851 | 0.3464 | 21.52 | 0.1130 | 0.2698 / 0.2477 | 0.4193 / 0.3837 |
| `13-shelves` | 0.0718 | 0.2290 | 0.1762 | 0.5202 | 29.94 | 0.0716 | 0.1258 / 0.1144 | 0.2440 / 0.2254 |
| `14-occluder` | 0.0724 | 0.2544 | 0.1844 | 0.3977 | 28.87 | 0.0705 | 0.1307 / 0.1148 | 0.2783 / 0.2849 |
| `15-water` | 0.0507 | 0.1580 | 0.0740 | 0.2811 | 33.85 | 0.0387 | 0.1080 / 0.0928 | 0.2697 / 0.2439 |
| `16-water-rods` | 0.0802 | 0.1457 | 0.1175 | 0.2420 | 28.33 | 0.0663 | 0.1442 / 0.1266 | 0.2470 / 0.2231 |
| `17-waterfall` | 0.0506 | 0.2130 | 0.0554 | 0.2758 | 32.44 | 0.0439 | 0.1248 / 0.1052 | 0.3292 / 0.2975 |
| `18-mist-trees` | 0.0601 | 0.0901 | 0.0938 | 0.1476 | 27.30 | 0.0557 | 0.1703 / 0.1513 | 0.2622 / 0.2332 |
| `19-mist-arches` | 0.0595 | 0.1304 | 0.0861 | 0.1786 | 30.21 | 0.0487 | 0.1763 / 0.1555 | 0.2981 / 0.2718 |
| **all, 2,242 frames** | 0.0868 | 0.1970 | 0.1384 | 0.3147 | 29.18 | 0.0732 | 0.1708 / 0.1532 | 0.2863 / 0.2610 |

fgwarp's GPU time on these frames: 2.25 ms p50, 4.54 ms p95 a frame (step 2a).

## fgwarp through the win rule

Run with fgwarp as the candidate (`tools/compare.py`, 10,000 resamples), as a check that the rule
measures something real:

| Against | FLIP, mean difference (95 % interval) | LPIPS, mean difference | Worst 5 %, scenes more than 2 % worse | Flicker | Verdict |
|---|---|---|---|---|---|
| repeat | −0.084 (−0.107 .. −0.061) | −0.026 | `09-cut` (+12.6 %) | 0.073 against 0.112 | not a win |
| blend | −0.066 (−0.086 .. −0.047) | −0.032 | `06-menu` (+80.4 %), `07-spell` (+3.2 %), `09-cut` (+6.9 %) | 0.073 against 0.093 | not a win |

In 292 of 2,242 frames fgwarp's FLIP is worse than repeat's or blend's, mostly in `06-menu` (70),
`08-fade` (58), `10-list-scroll` (31) and `07-spell` (28).

## What the worst frames show

Looked at side by side with their FLIP heatmaps (real, fgwarp, blend, heatmap):

- **A textured surface that barely moves, and HUD text** (`06-menu` 3790, FLIP 0.081 against the
  blend's 0.024; LPIPS 0.181 against 0.013). The camera hardly moves past a stone wall; fgwarp smears
  the brick texture and garbles the "Harpstring Moon" text under the date, where the blend is nearly
  perfect. Block matching picks wrong matches in repeating texture when the true motion is almost
  zero.
- **A camera cut** (`09-cut` 6143). Its neighbours are two different shots; fgwarp shreds both into a
  mosaic of blocks (LPIPS 0.550), where the blend gives a soft cross-fade (0.297). No interpolator can
  make the new shot; the question is only how bad the wrong frame looks.
- **Rows of text scrolling** (`10-list-scroll`, 9 of the 10 worst frames by FLIP, about 0.40). fgwarp
  tears the save file rows apart; the blend doubles them. Both fail; this is the owner's first
  complaint (the save menu), now with a number.
- **Something in only the held-out frame** (`14-occluder` 29328, the worst frame, FLIP 0.478). A wall
  edge passes in front of the camera for one frame and is in neither neighbour. No method that sees
  only the two neighbours can make it; such frames set a floor on the score, not a target.

## What this means for the next steps

`derived` from the above; the choices are the owner's.

- Step 2c (failure catalogue) has its first classes: near-still repeating texture and small text,
  camera cuts, look-alike rows scrolling, and content in one frame only.
- Two candidate fixes stand out as cheap and general (§ The Laws, Fix the weakness, not the game):
  detecting a cut and showing a real frame instead of a generated one; and falling back towards the
  blend, or the real frame, where fgwarp's own match confidence is low (LANDSCAPE A2, which upstream
  computes in `fgw_conf` and does not use).

## Where the data is

Nakawari (local only): `data/runs/fgwarp-v1/` (the generated frames and GPU times),
`data/scores/{fgwarp,repeat,blend}-v1.tsv` (one row a frame) and `.summary.tsv`,
`data/scores/fgwarp-v1-heat/` (FLIP heatmaps, half size). Tools: `tools/score.py`,
`tools/compare.py`, `tools/scorecheck.py` (commit `1924d0d`).
