# Step 3: 29 interpolators scored offline on eval set v1

**Verdict:** none of the 29 candidates beats `fgwarp` by the win rule. Each one fails rule 3: its worst frames are worse
than `fgwarp`'s in at least one scene. For 23 of them, one of those scenes is the save file list scroll
(`10-list-scroll`). RIFE 4.26 has the second-best LPIPS. It fails rule 3 only on that scene, at 61 ms a frame in PyTorch,
so on 2026-12-11 the owner inducted it as the learned candidate to build on (`plans/rife-4.26.md`).

## Regime

- Eval set v1: Fire Emblem: Three Houses, 19 scenes, 2,242 held-out frames at 1920x1080. Each held-out frame is made
  from its two neighbours, 1/30 s apart.
- Scored with Nakawari `tools/score.py`; the win rule was applied by `tools/compare.py` against `fgwarp` (`ROADMAP.md`,
  The win rule).
- Every candidate ran in PyTorch, the way its own repository runs a 1080p video, after `tools/interpcheck.py` passed
  (a still frame, a known pan, and a planted one-frame-off label).
- Runs: from 2026-12-10 to 2026-12-11, one model at a time, on three machines:
  - the M5 Max, through the Apple GPU backend;
  - the M4 Pro, through the same backend;
  - the exos PC (AMD Radeon, ROCm).
- Quality scores are computed from pictures, so they compare across machines. **GPU times do not:** each belongs to
  the machine named beside it. "GPU shared" marks times taken while other work used the same GPU. All PyTorch times
  are only an upper bound on what a Metal port would cost.
- Per-model detail (source, commit, weights' SHA-256, licence, settings and per-scene scores) is in Nakawari's
  `models/<name>/README.md`, written from the score files by `tools/model_cards.py`.

## All results (`measured`)

Lower is better for FLIP, LPIPS and flicker; higher is better for PSNR. "FLIP worst 5 %" is the mean, over scenes, of
each scene's worst 5 % of frames. "Checks passed" counts rules 1, 2, 3 and 4 of the win rule.

| Model | FLIP | FLIP worst 5 % | LPIPS | PSNR | Flicker | Checks passed | Scenes worse on hard frames | GPU ms p50 / p95 | Machine |
|---|---|---|---|---|---|---|---|---|---|
| bimvfi | 0.0635 | 0.1703 | 0.0519 | 31.47 | 0.0527 | 3 of 4 | 1: 09-cut | 406.11 / 413.25 | exos PC |
| **rife426** | 0.0710 | 0.1751 | 0.0585 | 30.67 | 0.0555 | 3 of 4 | 1: 10-list-scroll | 61.01 / 65.92 | M5 Max (GPU shared) |
| rife425 | 0.0719 | 0.1760 | 0.0595 | 30.62 | 0.0559 | 3 of 4 | 1: 10-list-scroll | 75.86 / 218.25 | M5 Max (GPU shared) |
| rife422lite | 0.0726 | 0.1782 | 0.0623 | 30.42 | 0.0564 | 3 of 4 | 2: 10-list-scroll, 13-shelves | 47.11 / 49.46 | M5 Max (GPU shared) |
| film | 0.0729 | 0.1829 | 0.0639 | 30.95 | 0.0550 | 3 of 4 | 3: 05-dialogue-moving, 10-list-scroll, 15-water | 1229.97 / 1253.39 | M5 Max |
| vtfrc | 0.0693 | 0.1800 | 0.0646 | 30.61 | 0.0545 | 3 of 4 | 3: 09-cut, 10-list-scroll, 14-occluder | 26.64 / 44.54 | M5 Max (GPU shared) |
| vtfrc_speed | 0.0703 | 0.1782 | 0.0652 | 30.68 | 0.0528 | 3 of 4 | 3: 09-cut, 10-list-scroll, 14-occluder | 18.03 / 20.34 | M4 Pro |
| uprnet_large | 0.0646 | 0.1726 | 0.0659 | 31.79 | 0.0530 | 3 of 4 | 1: 10-list-scroll | 266.05 / 274.09 | exos PC |
| dqbc | 0.0672 | 0.1799 | 0.0661 | 31.62 | 0.0534 | 3 of 4 | 3: 05-dialogue-moving, 10-list-scroll, 14-occluder | 235.00 / 547.82 | M5 Max |
| rife425lite | 0.0772 | 0.1812 | 0.0669 | 30.09 | 0.0592 | 3 of 4 | 1: 10-list-scroll | 42.90 / 44.26 | M5 Max (GPU shared) |
| uprnet | 0.0659 | 0.1721 | 0.0690 | 31.69 | 0.0540 | 3 of 4 | 1: 10-list-scroll | 186.91 / 206.90 | exos PC |
| gimm_vfi | 0.0661 | 0.1664 | 0.0702 | 31.53 | 0.0505 | 3 of 4 | 1: 09-cut | 932.65 / 959.21 | M5 Max |
| rife46 | 0.0725 | 0.1762 | 0.0718 | 30.84 | 0.0564 | 3 of 4 | 2: 09-cut, 10-list-scroll | 48.41 / 56.41 | M5 Max (GPU shared) |
| rife_eccv | 0.0781 | 0.1887 | 0.0790 | 30.68 | 0.0585 | 3 of 4 | 4: 04-small-figures, 05-dialogue-moving, 10-list-scroll … | 149.32 / 162.38 | M5 Max (GPU shared) |
| vfiformer | 0.0705 | 0.1835 | 0.0821 | 31.65 | 0.0542 | 3 of 4 | 4: 04-small-figures, 05-dialogue-moving, 10-list-scroll … | 4745.84 / 4793.01 | M5 Max |
| amt_g | 0.0734 | 0.1939 | 0.0883 | 30.88 | 0.0559 | 3 of 4 | 7: 04-small-figures, 05-dialogue-moving, 10-list-scroll … | 1028.34 / 1040.96 | M5 Max |
| iaclearer | 0.0722 | 0.1826 | 0.0913 | 31.34 | 0.0553 | 3 of 4 | 2: 04-small-figures, 10-list-scroll | 341.29 / 342.97 | M4 Pro |
| dis_warp | 0.0769 | 0.1871 | 0.0919 | 30.62 | 0.0594 | 3 of 4 | 5: 05-dialogue-moving, 09-cut, 10-list-scroll … | 104.32 / 113.66 | M5 Max (GPU shared) |
| amt_l | 0.0753 | 0.1961 | 0.0921 | 30.70 | 0.0573 | 3 of 4 | 8: 04-small-figures, 05-dialogue-moving, 10-list-scroll … | 485.16 / 506.71 | M5 Max |
| amt_s | 0.0788 | 0.1993 | 0.0974 | 30.34 | 0.0590 | 2 of 4 | 8: 04-small-figures, 05-dialogue-moving, 10-list-scroll … | 189.35 / 209.06 | exos PC |
| searaft_warp | 0.0811 | 0.1874 | 0.1013 | 29.43 | 0.0620 | 2 of 4 | 4: 10-list-scroll, 14-occluder, 16-water-rods … | 97.22 / 98.70 | exos PC |
| raft_warp | 0.0812 | 0.1888 | 0.1015 | 28.94 | 0.0610 | 2 of 4 | 5: 09-cut, 10-list-scroll, 14-occluder … | 1406.26 / 1602.88 | M5 Max (GPU shared) |
| vision_warp | 0.0811 | 0.1901 | 0.1022 | 29.58 | 0.0588 | 2 of 4 | 5: 05-dialogue-moving, 10-list-scroll, 14-occluder … | 99.09 / 104.41 | M4 Pro |
| ifrnet_l | 0.0809 | 0.2029 | 0.1048 | 30.92 | 0.0608 | 2 of 4 | 9: 01-walk, 04-small-figures, 05-dialogue-moving … | 103.59 / 106.40 | exos PC |
| ifrnet | 0.0865 | 0.2073 | 0.1148 | 30.47 | 0.0641 | 2 of 4 | 10: 01-walk, 04-small-figures, 05-dialogue-moving … | 48.16 / 54.49 | exos PC |
| ifrnet_s | 0.0946 | 0.2136 | 0.1303 | 30.00 | 0.0683 | 2 of 4 | 10: 01-walk, 04-small-figures, 05-dialogue-moving … | 149.35 / 150.08 | M4 Pro |
| emavfi | 0.0880 | 0.2080 | 0.1335 | 30.68 | 0.0621 | 2 of 4 | 10: 01-walk, 04-small-figures, 05-dialogue-moving … | 1736.94 / 1769.73 | M5 Max |
| **fgwarp** | 0.0868 | 0.1970 | 0.1384 | 29.18 | 0.0732 | the baseline | | 2.25 / 4.54 | M5 Max (alone on the GPU) |
| ffmpeg_mi | 0.1113 | 0.2258 | 0.1392 | 29.19 | 0.0721 | 1 of 4 | 12: 01-walk, 02-close, 04-small-figures … | 251.43 / 265.24 | M5 Max (GPU shared) |
| emavfi_s | 0.0962 | 0.2156 | 0.1478 | 30.13 | 0.0676 | 1 of 4 | 11: 01-walk, 04-small-figures, 05-dialogue-moving … | 147.31 / 152.88 | exos PC |
| repeat (previous frame) | 0.1708 | 0.2863 | 0.1645 | 25.25 | 0.1116 | 0 of 4 | |  /  | none (no GPU work) |
| blend (50/50) | 0.1532 | 0.2610 | 0.1705 | 27.25 | 0.0932 | 0 of 4 | |  /  | none (no GPU work) |

## What it shows

- **Every learned model beats `fgwarp` on average, and the classic tools do too.** All 29 candidates have a lower LPIPS
  than `fgwarp` (0.1384), except FFmpeg's `minterpolate` (0.1392) and EMA-VFI small (0.1478). None of them flickers
  more than `fgwarp`: no candidate failed rule 4.
- **Rule 3 is where every candidate fails, and one scene does most of it.** Two kinds of scene catch them:
  - **The scrolling save file list.** Rows that look alike slide by fast. It catches 23 of the 29, the fastest among
    them included. RIFE 4.26 is +5.7 % on its worst frames there, and its mean FLIP on the scene is worse too: 0.2240
    against `fgwarp`'s 0.1904.
  - **The camera cut.** It catches BiM-VFI and GIMM-VFI, the two best on the hard frames overall, and several others.
- **Picture quality and speed pull apart.**
  - **Best picture:** BiM-VFI, with the best LPIPS and FLIP, at 406 ms a frame on the PC. Its licence is for research
    only, so it is a reference, never a candidate to ship.
  - **Best at a reasonable cost:** RIFE 4.26, at 61 ms on the M5 Max with the GPU shared.
  - **Fastest:** VTFRC speed, at 18 ms on the M4 Pro. Its picture is close to RIFE's (LPIPS 0.0652), but it fails
    rule 3 on three scenes.
- **RIFE 4.26 against `fgwarp`, scene by scene:** on its worst 5 % of frames, RIFE 4.26 is better in 18 of the 19
  scenes:
  - from -49 % on the menu to -4 % on the spin;
  - near-equal on the shelves (-0.7 %);
  - worse only on the list scroll (+5.7 %).

## What it does not show

- **Breath of the Wild.** No frozen BotW set exists yet. Its 131 bursts are training captures, so these rankings are
  for one game.
- **Phases other than the midpoint, and the 8.3 ms gap of real 60 -> 120 play.** Every frame here was made at the
  midpoint, from neighbours 33 ms apart.
- **Flicker over several frames as a player sees it, and any in-game cost.** Both wait for the port and the owner's
  check on the 240 Hz screen.
