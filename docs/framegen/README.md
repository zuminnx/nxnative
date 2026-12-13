# Frame generation: this fork's record

What has been measured, what has been tried and what came of it. The plan is in `ROADMAP.md`. The rules for how a number is taken
and tagged are in `CLAUDE.md` § Measuring. Captured frames and the eval set itself live in the ML lab,
Nakawari (`~/Developer/nakawari`, local only), never here.

## This folder

| Where | Holds |
|---|---|
| `ROADMAP.md` | the plan: steps, each with its *Done when*, and the owner's decision points |
| `LANDSCAPE.md` | every option for better generated frames, ranked, with its status and evidence |
| `plans/` | the detailed plan for a step the owner has started, linked from `ROADMAP.md` |
| `experiments/` | what we measured: one file per experiment, dated, never rewritten |
| `research/` | what others found: patterns and numbers, never code, one note per topic |

## The eval set

**v1, frozen 2026-12-10:** 19 scenes of Fire Emblem: Three Houses, 120 consecutive frames each (2,280 at
1920x1080), from the owner's own play, captured with `DM_BURST` (M5 Max, window, 60 fps, frame generation
off). Kept in the ML lab: `sets/fe3h-eval-v1.tsv` lists the scenes and the frames' manifest hash
(`edbe3b1789c9922dabc40747a7a119a47467e5a27a917c0ad82e570ef587a9a2`). Scored by holding out each frame
and generating it from its two neighbours, 118 held-out frames a scene.

## Capture

- **`DM_BURST`:** a controller press saves the next presented frames (240 on the capture apps) as PPMs; the eval sets
  come from these.
- **`DM_RECORD` (2026-12-11):** real presented frames, raw, in one-minute segments with a sidecar of each frame's
  timing and every gap, for long recordings of play. The game opens paused; Shift+Tab or the controller's touchpad
  starts a session and stops it (the light bar is steady green while one runs), so only the stretches worth having
  are kept. The present never waits for it, and it refuses to run with frame generation on. Nakawari encodes the segments to FFV1 behind the game (its
  `docs/plans/2026-12-11-recording.md`). GPU test: `make -C dm/gfx/tests GAME=<title ID> check_t_record`.
- **`DM_RECORD_MODE=ring` (2026-12-12):** the last 15 s of play stay in memory, each frame compressed losslessly on
  the GPU (gpk, `dm/gfx/msl/gpk.metal`), and a hidden random timer (a mean of 5 min) or the button saves them as a
  clip, straight to the NAS (the folder must be on a network disk). The timer's clips are the unselected sample, the
  only footage an eval set may be cut from; the button's are selected. The rules (the window, merged triggers, gaps,
  the timer's draws from its seed) are those of Nakawari's burst layer, so a clip means the same from either machine
  (Nakawari's `docs/plans/2026-12-11-replay-buffer.md`). Same GPU test, its `ring_` cases.
- **`DM_BURST_MODE=gpk` (2026-12-13):** a capture burst is the presents of `DM_BURST_S` seconds (5) at any frame rate,
  each compressed on the GPU as the ring's are, held in memory (`DM_BURST_MEM_GB`, 8) and written behind the game; raw
  bursts stopped at 240 frames, 2 s at 120 fps, because the game waited for the NAS beyond that. The bursts' rule stays:
  a present waits for a busy encoder rather than lose its frame (up to 100 ms). Nakawari's `pack_bursts.py` turns a gpk
  burst into the same PNG frames and `burst.json`. Same GPU test, its `burst_` cases.

## Baselines

| What | Number | Tag | Regime |
|---|---|---|---|
| `fgwarp` GPU time per generated frame (before upstream's `d70a4b7`; to be measured again) | 3.25 ms p50, about 3.7 ms p95 | measured | M5 Max · Fire Emblem: Three Houses (010055D009F78000), first 70 s after launch · 1920x1080 · 120 Hz link (`DM_PRESENT_LINK=2`) · 60 fps game · windowed · 2026-12-07 |
| Generated frames shown in that run | 1800; history reset 0 times; about 11 presents shown without their generated frame because they arrived late | measured | same run |
| `fgwarp` GPU time per generated frame, offline on eval set v1 | 2.25 ms p50, 4.54 ms p95, 5.77 ms max | measured | M5 Max · eval set v1 (19 scenes, 2,242 held-out frames, all generated) · 1920x1080 · `t_framegen eval`, fgwarp alone on the GPU, no game · after upstream's `d70a4b7` · 2026-12-10. `01-walk` (5.52 p50, run first) and `06-menu` (4.33) stand out: possibly a cold GPU for the first (`assumed`) |
| `fgwarp` quality on eval set v1: FLIP (lower is better), mean and worst 5 % a scene | 0.0868 mean; 0.1970 worst 5 % (mean over scenes); LPIPS 0.1384; PSNR 29.18 dB; SSIM 0.8115; flicker 0.0732. Showing the previous frame again: FLIP 0.1708; a 50/50 blend: 0.1532 | measured | M5 Max · eval set v1 (19 scenes, 2,242 held-out frames, each from its neighbours 1/30 s apart) · 1920x1080 · fgwarp after upstream's `d70a4b7`, offline (`t_framegen eval`) · Nakawari `tools/score.py` (`1924d0d`) · 2026-12-10. Per scene: [the 2b record](experiments/2026-12-10-2b-fgwarp-baseline.md) |

## Experiments

One file per experiment in `experiments/`, named `<date>-<slug>.md`, opening with its verdict in one
sentence.

| Experiment | Verdict |
|---|---|
| [1a: repeatability](experiments/2026-12-10-1a-repeatability.md) | Fire Emblem: Three Houses is not repeatable under `DM_DETCLOCK`: its threads run on host time, so runs part by frame 246 to 300. Captures are made once and frozen by hash. |
| [A/B by eye: upstream's anti-aliased `fgwarp`](experiments/2026-12-10-ab-upstream-antialias.md) | Upstream's `d70a4b7` does not fix the save file list scroll in Fire Emblem: Three Houses at 60 -> 120; the owner saw the same breakup. |
| [1b and 1c: capturing real play](experiments/2026-12-10-1b-capturing-real-play.md) | Scripted input and replays cannot reach the same moments twice, so frames are saved in bursts during the owner's own play; eval set v1 is 19 scenes captured that way. |
| [2b: fgwarp's quality on eval set v1](experiments/2026-12-10-2b-fgwarp-baseline.md) | fgwarp halves the error of repeating the previous frame and beats a 50/50 blend overall, but its worst frames are worse than the blend's in three scenes (near-still texture and HUD text, a spell, a camera cut); its hardest failures are scrolling text rows and cuts |
| [3: 29 interpolators on eval set v1](experiments/2026-12-11-3-candidates.md) | None beats `fgwarp` by the win rule: each is worse on the hard frames of at least one scene, the save file list scroll for 23 of them. RIFE 4.26 is better on the hard frames of 18 of 19 scenes at 61 ms in PyTorch, and the owner inducted it to port. |
| [RIFE at half-resolution motion](experiments/2026-12-11-rife-half-res-motion.md) | At RIFE's own `scale 0.5`, RIFE 4.26 sees up to 4 px of motion in a still 1080p frame (27.9 dB against 71.5 at scale 1.0), and the padding is not the cause. Half-resolution motion is no route to cheap motion on small chips, so the student is trained at the resolution it runs at. |
