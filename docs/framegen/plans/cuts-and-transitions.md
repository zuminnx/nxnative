# Plan: cuts and other transitions

What frame generation should do when the two real frames around a generated one are not two moments of the same
shot, and the four steps to get there. Asked for by the owner on 2026-12-12. Nothing here is built yet. Each step
writes its own file in `experiments/` when it runs, with its verdict. The choices marked as the owner's are his.

## Why

- **It is a measured failure.** On eval set v1's camera cut (`09-cut`, frame 6143), `fgwarp` shreds the two shots
  into a mosaic of blocks: LPIPS 0.550 against 0.297 for a plain 50/50 blend. Every interpolator tried at step 3
  fails there too, including BiM-VFI and GIMM-VFI, the two best on the hard frames overall (`measured`, M5 Max,
  eval set v1, 1920x1080; [2b](../experiments/2026-12-10-2b-fgwarp-baseline.md),
  [3](../experiments/2026-12-11-3-candidates.md)).
- **Nothing in the host catches a cut.** Frame generation resets its history only when presents do not follow in
  sequence, or the picture's size or format changes (`fgw_encode` in `dm/gfx/nvn/nvn_fg.inc`). A cut, a load
  screen, a fade to white or a menu opening reaches `fgwarp` as an ordinary pair.
- **Hitches are already handled.** After dropped frames, generation pauses until 3 presents in a row arrive on
  time (`FG_STEADY`), so a hitch pair mostly never reaches the synthesizer. This plan leaves pacing alone.
- **The training data hides the problem.** Nakawari's loader (`tools/ftdata.py`) rightly drops pairs whose
  structure is lost (a brightness correlation under 0.2 at an eighth of the size). A learned model trained only on
  the rest has never seen a cut, so it will find motion that is not there.

## What the right output is

| Kind | Example | The right generated frame |
|---|---|---|
| cut or load | a new camera shot, a loading screen, a cut to white | **the older real frame, shown again** |
| repeat | the game presented the same picture twice | that picture |
| fade | one shot dissolving into another, or to black | the true in-between frame, which is a real frame in the captures: fades are ordinary training examples already |
| flash or lighting change | a laser flash, flying into a dark hall | the same: a real in-between frame exists |
| menu opening | a panel slides or snaps over the scene | partly a cut: the older frame where the panel appears, ordinary motion elsewhere |

**Why the older frame, not the newer one:** showing the newer real frame early would change when a real frame
appears, which commitment 1 forbids (the real frame is untouched). Showing the older one again is what frame
generation off would have shown, so at worst it costs one frame of smoothness. A 120 fps capture (Fortune's Weave)
can show what the game actually draws halfway across a cut, which checks this choice but does not change it.

## Step 1: the transitions set (Nakawari)

Every pair in the captures that is not ordinary motion, found, given a kind, and kept as a set of its own instead of
being thrown away.

- **Source:** the training pools only: BotW's 108 training bursts, FE3H's training bursts and NieR's seed, then the
  uncut recordings once they exist (Nakawari `docs/plans/2026-12-11-replay-buffer.md`). Part of
  [D1](../../../Docket/D1%20-%20Model%20generality%20and%20quality.md). Uncut play holds
  far more transitions than bursts, because nobody presses capture at a loading screen.
- **The eval sets are scored, never used to set anything** (CLAUDE.md, The eval set is frozen). Their cut pairs are
  reported separately in step 2's scores.
- **Found by the loader's own flags** (repeated, lost, low), plus the owner's labels that already name a cut, fade
  or menu. A tool in Nakawari writes `sets/transitions-v1.tsv`: game, burst uid, frame pair, kind, correlation and
  change in brightness. Kinds are proposed by rule, and the owner confirms them on contact sheets in the vault.
- **Done when:** every flagged pair in those bursts has a confirmed kind, and the counts per kind and per game are in
  Nakawari's `docs/datasets.md`.

## Step 2: what `fgwarp` does on them (an experiment, offline)

- **How:** `t_framegen eval` runs the unchanged `fgwarp` on every pair in the transitions set, as at step 2a. On
  the M5 Max, after checking that no Nagare measurement is running (CLAUDE.md, Leave the machine as you found it).
  It loads no model.
- **Scored** (`tools/score.py`): for each generated frame, FLIP and LPIPS against the older real frame, the newer
  one and their 50/50 blend. A cut frame close to none of them is a mosaic; close to the blend, a ghost. Reported
  per kind, with the worst frames side by side for the owner.
- **Also scored:** the eval sets' own cut pairs (v1's `09-cut` and any in BotW's), beside their published scores.
- **Done when:** `experiments/<date>-transitions-fgwarp.md` states, per kind, what `fgwarp` produces and how often it
  is worse than repeating the older frame.

## Step 3: a cut check in `fgwarp` (only if step 2 shows the failure is common)

A general fix aimed at a kind of picture, two pictures that do not match, not at a game.

- **The test:** decide, before warping, whether the two frames are related. Two designs, compared on the
  transitions set:
  - the correlation of the two frames' brightness at a coarse level of the pyramid `fgwarp` already builds, as the
    loader computes it;
  - FSR 3's test: brightness histograms over a 3x3 grid of the screen ([classical fixes](../research/classical-fixes.md)).
- **On a cut:** the generated frame is the older real frame, and the history `fgwarp` keeps for still HUD pixels
  starts again, so a stale shot cannot pin pixels in the new one.
- **The threshold** is set on BotW's transitions and checked on NieR's and FE3H's, never on an eval set. It is general
  only once the second game agrees (CLAUDE.md, Fix the weakness, not the game).
- **What it must not catch:** a flash, a lighting change or a fade is a real picture, not a cut. False cuts on
  ordinary and low pairs are counted and reported.
- **Tests first,** from the requirement (`t_framegen`): two unrelated pictures give exactly the older frame; the same
  picture shifted, or made brighter, is still generated; a deliberate bug (the comparison reversed) fails.
- **Cost:** GPU time p50 and p95 at 1080p, on the M5 Max and the M4 Pro.
- **Behind a setting** until the owner decides whether it becomes the default. A patent check comes before any
  upstream pull request (LANDSCAPE A3), and the pull request itself needs the owner's go-ahead.
- **Done when:** the step-2 scores are rerun with the check on; an in-game run on two games (windowed,
  `DM_FRAMEGEN=1 DM_PRESENT_LINK=2`, saves pointing at a copy) logs how often it fired, shows no `[RED]`, and the
  owner has looked at a cut on the 240 Hz screen.

## Step 4: the learned side (the student)

- **If step 3 ships,** the host catches whole-screen cuts before the student ever runs. The student then needs only
  the partial cases: a menu panel appearing, a UI element snapping in, part of the screen changing shot.
- **How:** the student's blend mask can already take one real frame whole, per pixel (Nakawari
  `docs/plans/2026-12-11-student.md`, the UI fallback). Pairs from the transitions set train it with the older frame
  as the target where the pictures do not match, at a small weight beside the ordinary examples.
- **Checked on:** the transitions set per kind, beside the eval sets, which must not get worse.
- **Done when:** the student plan names this data and its weight, and the student's scores on the transitions set
  are in its experiment file.

## The owner's decisions

1. Whether step 3 is built, once step 2's numbers are in.
2. Whether the cut check becomes the default under `DM_FRAMEGEN`, after the in-game run.
3. Whether the cut check goes upstream, after the patent check.
