# 1a: is Fire Emblem: Three Houses repeatable under a fixed clock?

**Verdict: no. In five of six pairs, two runs of the same script from the same save parted between
frames 246 and 300, before any input, because the game's threads still run on host time; so the eval
set is captured once and frozen by hash, never re-captured.**

Roadmap step 1a. Measured on the M5 Max, 2026-12-08 and 2026-12-10.

## Regime

- Fire Emblem: Three Houses (`010055D009F78000`), the test app in `~/Games/new-apps` built from upstream
  `fbc16fb` plus this fork's changes (`DMCommit fbc16fb603f6+dirty`), before the merge of `d70a4b7`.
  Frame generation off, so `fgwarp` plays no part.
- Headless, no sound, 1920x1080 frames saved with `DM_NVN_SHOT`, each run from a fresh copy of the test
  save with `DM_SAVE_SYNC=0`.
- `DM_DETCLOCK=16666667 DM_DETCLOCK_PACE=1`: the guest clock steps exactly 1/60 s per present and the
  random source has a fixed seed.
- Scripts and tools in Nakawari: `experiments/1a_*.sh`, `tools/run_fe3h.sh`, `tools/framediff.py`,
  `tools/frameoffset.py`.

## Results

Each row is one pair of runs, compared pixel by pixel. All `measured`.

| Probe | Input | Frames saved | Identical | First differing frame |
|---|---|---|---|---|
| Repeat run, 2026-12-08 | A every 90 frames from frame 600 | every 30th from 300 to 2670, then 2700 to 2819 (200) | 3 of 200 | 300 |
| The same script, 2026-12-10 | same | same | 11 of 200 | 300 |
| No input | none | every frame, 240 to 479 | 240 of 240 | none |
| No input, sparse | none | every 30th, 240 to 1200 (33) | 1 of 33 | 270 |
| Input, every frame from 300 | A every 90 frames from frame 600 | every frame, 300 to 1199 | 0 of 900 | 300 |
| Input, every frame from 240 | same | every frame, 240 to 1199 | 184 of 359 compared (run A crashed) | 246 |

- By frame 2700 the two Dec 8 runs show different scenes: no shift of up to 40 frames matches them
  (best PSNR about 13 dB). Once the runs drift apart, the same button presses land in different game
  states, and the play-throughs split.
- **A crash in one run of six pairs.** Run A of the last probe stopped at frame 599, before its first
  button press: `CRASH sig=11 addr=0x58 pc=main+0xaa5a74`, a null pointer read in the game's own code on
  a thread that was recording draw commands. Its twin run did not crash. Not traced. It belongs to this
  test regime, not to play: the owner has played about 50 hours on the Mac without a crash (`reported`),
  never under the fixed clock, where game logic advances exactly 1/60 s per frame while the game's other
  threads run on host time.

## Why

`DM_DETCLOCK` fixes the game's clock and its random numbers, but by its own contract "relative thread
sleeps and synchronization timeouts use host time" (`docs/env_switches.tsv`, `reported`). The game's
threads run as host threads in parallel, so the order in which they finish work varies between runs,
and the fixed clock cannot fix it. This explains every row (`derived`): the runs part before any input,
at a different frame each time (246 to 300), one pair happened to stay together, and one run hit a crash
its twin did not.

A first guess, that saving every frame slowed the game enough for background loading to keep up, was
falsified by the last probe: saving every frame from 240, the runs still parted at frame 246.

## What it changes

- A capture is made once and frozen by its file hashes. A scene script reaches the scene; it does not
  reproduce its frames. Another resolution, or 120 fps ground truth, is a new capture and a new eval
  set version, never a re-run of an old one.
- `DM_DETCLOCK` stays on for captures: within one run every present advances game time by exactly 1/60 s,
  so a held-out frame lies exactly halfway in game time between its neighbours (`derived` from the
  contract above).
- Every capture run is checked for a `CRASH` line and for its last frame being saved before its frames
  are used.
