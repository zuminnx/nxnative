# Roadmap: frame generation quality

The plan from today's `fgwarp` to generated frames a player cannot tell from real ones. Each step has a
**Done when**; a step is not started before the one it depends on is done, unless it says so. The
owner decides at every **Decision** line, from the data the step before it brought (`CLAUDE.md` § The
Laws). Measurements go in `README.md`, experiments in `experiments/`.

## The order

1. **Capture:** a frozen set of real frame sequences, repeatable on demand.
2. **Baseline:** `fgwarp` scored on it, and a catalogue of where it fails.
3. **Candidates:** learned interpolators scored offline against the same set.
4. **Decision:** which route goes into the game, if any.
5. **Port and play:** the winner in Metal 4, checked in game.

Quality cannot be improved before it can be measured, so steps 1 and 2 come first whatever the route.

## 1. Capture

### 1a. Is the game repeatable?

Run the same scripted scene twice with a fixed clock and compare the frames.

- How: a headless run of Fire Emblem: Three Houses from a fresh copy of the test save, with
  `DM_DETCLOCK=16666667 DM_DETCLOCK_PACE=1` (a fixed 60 fps clock and a fixed random seed),
  `DM_KEYS=@<script>` (scripted input) and `DM_NVN_SHOT=<frames>:<path>/%d.png` (frames saved as PNG).
  All three are upstream settings (`docs/env_switches.tsv`); no host change is needed.
- Why it matters: a repeatable scene can be captured again at any time, at another resolution or for
  the 120 Hz version, and two candidates are always compared on the very same frames.
- That the game is repeatable under `DM_DETCLOCK` is `assumed`: upstream uses it for replay and test
  runs, but not on this game.
- **Done when:** two runs give identical frames, or the differences are measured and explained (for
  example, a shader that reads host time).
- **Done, 2026-12-10:** not repeatable. Runs part by frame 246 to 300, before any input, because the
  game's threads run on host time, which `DM_DETCLOCK` does not fix. So every capture below is made once
  and frozen by hash; a new resolution or frame rate is a new capture
  ([experiment](experiments/2026-12-10-1a-repeatability.md)).

### 1b. The scenes

Nine short scenes, each a `DM_KEYS` script from a named save, chosen so that each known weakness of
motion estimation shows up at least once:

| Scene | What it stresses |
|---|---|
| Walking through the monastery, camera turning | large smooth motion, parallax |
| A character crossing close to the camera | edges of moving objects, background that appears behind them |
| Battle map scroll with the cursor moving | fast flat motion, a small sharp UI element moving on its own |
| Dialogue box and portraits over a moving 3D background | text and UI over motion |
| A menu opening over the 3D scene | UI that slides and fades |
| Combat close-up with spell effects | particles, transparency, motion blur |
| A fade or scene transition | brightness change with no motion |
| A hard camera cut | two unrelated frames: the right answer is to not blend them |
| Scrolling the save file list | look-alike rows moving fast: the motion search matches a row to its neighbour, and pieces of the wrong row are pasted in |

- Scenes start from the canonical save in the ML lab: FILE 6 (Ch. 2, the monastery) or FILE 17 (Ch. 13,
  battle preparations), the owner's choice on 2026-12-10. The save file list was added on the same day,
  after the owner saw it break worst of all in game (rows pasted into their neighbours while scrolling).
- **Done when:** each scene has a script, a save and a short note of what it shows, in the ML lab repo.
- **Done, 2026-12-10, differently:** scripts could not reach the same moments twice (runs drift; a replay
  of recorded play leaves it), so scenes were captured in the owner's own play with `DM_BURST` instead
  ([experiment](experiments/2026-12-10-1b-capturing-real-play.md)).

### 1c. Eval set v1

- Each scene captured as about 2 seconds of consecutive frames at 1920x1080 (60 fps).
- Every frame is scored by holding it out: a candidate gets frames *t−1* and *t+1* and must produce
  *t*. The gap is 33 ms, twice the 16.7 ms gap of real 60→120 use, so this is a harder test than play.
- Stored in the ML lab repo's data folder (not in git), with a manifest of file hashes.
- **Done when:** the set is frozen as v1 (`CLAUDE.md` § The eval set is frozen), and a separate set of
  training captures exists that shares no scene with it.
- **Done, 2026-12-10:** eval set v1 is 19 scenes, 2,280 frames, frozen in the ML lab
  (`sets/fe3h-eval-v1.tsv`, manifest hash `edbe3b17…`); training pool v1 is 28 other bursts
  (`sets/fe3h-train-v1.tsv`).

### 1d. True 60→120 ground truth (can run alongside step 2)

A game that renders 120 fps natively (Fire Emblem: Fortune's Weave has `fps_max 120`) gives real
in-between frames at the real 8.3 ms gap: hold out every other frame of a 120 fps capture.

- **Done when:** a small 120 fps set exists, and step 2 reports whether rankings on it agree with v1.

### 1e. A second game (can run alongside step 2)

A fix is called general only once a second game's frames agree (`CLAUDE.md` § The Laws, Fix the
weakness, not the game). The owner's choice, 2026-12-10: **The Legend of Zelda: Breath of the Wild**
(`01007EF00011E000`, update 1.9.0, 60 fps), from the owner's own save far into the game, kept in the ML
lab. Open world, foliage, a third-person camera, a painterly look and another engine: little in common
with Fire Emblem: Three Houses beyond the 60 -> 120 path.

- **Done when:** a handful of scenes from it are captured and frozen the same way as v1 (a set of its own,
  scored beside v1, never mixed into it).
- **Progress, 2026-12-10:** 131 bursts captured in the owner's play, packed losslessly and verified, with 37 of
  them labelled (Nakawari `docs/datasets.md`).
- **Done, 2026-12-11:** BotW eval set v1 frozen by the owner, 10 bursts of 240 frames, one or more per tagged class
  (battle, water, UI over motion, fade/cut, a still landscape, fog, fast camera, particles, foliage), with a hash of
  every frame (Nakawari `sets/botw-eval-v1.tsv`). Bursts within 60 s of an eval burst in the same session are a guard
  band, kept out of training as well, leaving 108 bursts to train on.

### 1f. Eval sets at other sizes (can run alongside step 2)

The learned synthesizer is meant to work at any size, with one set of weights (the owner's decision, 2026-12-11:
mixed resolutions in training, with scale augmentation; Nakawari `docs/plans/2026-12-11-student.md` § Resolution).
v1 and BotW v1 are both 1920x1080, so a claim about any other size would be untested.

- A 1440p set and a 4K set, frozen from the exos PC's recordings, and a 720p set from a game that renders at 720p,
  each frozen before any training on that game's footage, scored beside v1 and never mixed into it.
- **Done when:** the three sets are frozen, and step 3's table reports every candidate on them as well, with its GPU
  time at each size.

## 2. Baseline and failure catalogue

### 2a. Run `fgwarp` offline

- How: a new mode in `dm/gfx/tests/t_framegen.m` that reads PNG pairs, runs the unchanged
  `fgwarp.metal` kernels and writes the generated frame and its GPU time. The test already drives
  `fgwarp` on synthetic scenes (`t_framegen stab`), so this adds an input path, not a new synthesizer.
- Why not a Python copy of `fgwarp`: the number must be the in-game algorithm, not a re-implementation.
- **Done when:** every frame of eval set v1 has an `fgwarp` output.
- **Done, 2026-12-10:** `t_framegen eval` runs the unchanged fgwarp on a scene's frames, every held-out frame from
  its two true neighbours, in one stream a parity (checked: a still picture generates itself; a known pan beats
  repeating the previous frame by 18 dB; a deliberate off-by-one is caught). All 2,242 held-out frames of v1
  have an output.

### 2b. Score

- A scorer in the ML lab: PSNR, SSIM, LPIPS and FLIP per frame; per scene the mean and the worst 5% of
  frames; an error heatmap per frame; and a flicker score (how much the error jumps between consecutive
  generated frames, which a player sees as shimmer).
- **Done when:** the `fgwarp` baseline is in `README.md`, tagged `measured` with its regime.
- **Done, 2026-12-10:** Nakawari `tools/score.py` and `tools/compare.py`, checked by `tools/scorecheck.py`;
  the baseline is in `README.md` and [the 2b record](experiments/2026-12-10-2b-fgwarp-baseline.md).

### The win rule (approved by the owner, 2026-12-10)

What has to be true before a candidate counts as better than `fgwarp`. Fixed before any candidate was
scored, so it cannot be bent to fit one; `tools/compare.py` computes it.

1. **The scores.** Every held-out frame is compared with the real one by FLIP (the deciding score) and
   LPIPS; PSNR and SSIM are recorded beside them.
2. **Better overall, beyond chance.** The mean of (candidate − `fgwarp`) FLIP per frame favours the
   candidate, with a 95 % bootstrap interval that excludes zero. The bootstrap resamples scenes, then
   frames within each picked scene, so one lucky scene cannot carry it. LPIPS's mean difference must
   favour the candidate too.
3. **Never worse on hard frames.** In every scene, the candidate's worst 5 % of frames are not worse
   than `fgwarp`'s by more than 2 % (FLIP).
4. **No more flicker** than `fgwarp`.
5. **Cost reported, judged at step 4:** GPU time p50 and p95 at 1080p, against the game's own.
6. **Two more gates before shipping:** the owner's in-game check on the 240 Hz screen decides, and a fix
   is called general only once the second game's set agrees.
7. **Inconclusive means `fgwarp` stays.**

### 2c. Failure catalogue

- The worst frames of each scene, looked at by the owner, sorted into failure classes: object edges,
  UI and text, transparency and particles, fades, cuts, fine detail.
- **Done when:** an experiment record names the classes and how much of the total error each one
  carries.
- **Decision:** which failure classes matter most to the owner on screen. This sets what step 3 is
  judged on, beside the overall score.
- **Cuts and other transitions, planned 2026-12-12:** a set of them from the training captures, `fgwarp` scored on
  it, a cut check if the failure is common, and the student's share
  ([plans/cuts-and-transitions.md](plans/cuts-and-transitions.md)).

## 3. Candidates, scored offline

All on the M5 Max in PyTorch (Apple GPU backend), on eval set v1, against the `fgwarp` baseline.

| Candidate | Why it is on the list |
|---|---|
| RIFE 4.x (Practical-RIFE) | built for real-time video, any phase between frames, widely used |
| IFRNet-S | small and fast, any phase between frames |
| A cheap fix to `fgwarp`, aimed at the top failure class from 2c | the classic route may close most of the gap for a fraction of the cost |

- Speed in PyTorch says little about a Metal 4 port, so step 3 reports quality, and the model's size
  and operation count from which a port's cost is `derived`.
- Licences of each model's code and weights are checked before it is scored.
- **Done when:** one table, candidate against `fgwarp` per scene and per failure class, with the worst
  frames side by side.
- **Decision:** whether the learned route continues; if so, which model, and whether to fine-tune it on
  the training captures from 1c (never on the eval set).
- **Done, 2026-12-11:** 29 candidates scored on v1 (on the M5 Max, the M4 Pro and the exos PC). None wins by
  the rule: every one is worse than `fgwarp` on the hard frames of at least one scene. For 23 of them, the save file
  list scroll is one of those scenes ([experiment](experiments/2026-12-11-3-candidates.md)).
- **Decided, 2026-12-11 (the owner):** the learned route continues with **RIFE 4.26**, inducted as the candidate to
  port. It is not a winner, and `fgwarp` stays the default. Fine-tuning comes later, as a lever, under the plan
  [plans/rife-4.26.md](plans/rife-4.26.md).

## 4. Port and play (after the decision)

- **Decided, 2026-12-11 (the owner):** hand-written Metal 4 compute and tensor operations. The steps P0 to P6, and
  the levers against RIFE 4.26's weak points, are in [plans/rife-4.26.md](plans/rife-4.26.md):
  - P0, the map of layers;
  - P1, reference outputs and fp16;
  - P2, the kernels, each tested;
  - P3, offline parity on v1;
  - P4, cost;
  - P5, `DM_FRAMEGEN_SYNTH`;
  - P6, the in-game split screen, `fgwarp` | RIFE, for the owner's eyes.
- The port replaces the synthesis inside `nvn_fg.inc`'s existing shell (snapshot ring, pacing, timing)
  and keeps `fgwarp` as the fallback.
- **Done when:** the port's output matches the offline model on eval set v1 within an agreed tolerance;
  its GPU time per generated frame fits between two real frames on the M5 Max at 1080p (p95, measured);
  and an in-game run on the 240 Hz screen shows no late generated frames beyond the `fgwarp` baseline
  and passes the owner's eye.

## Later (not planned yet)

- **240 Hz:** three generated frames per real one at phases ¼, ½ and ¾, plus a 240 Hz display link
  mode. Candidates that work at any phase (RIFE, IFRNet) make the synthesis side cheap.
- **Game signals:** the depth buffer for object edges, and drawing the 3D scene before the UI so the UI
  is never warped. Game-specific, so off unless asked for (`CLAUDE.md` commitment 2).
- **Upstream:** an issue on seedds/nxnative with the step 3 table, before any pull request, and only
  with the owner's go-ahead.
