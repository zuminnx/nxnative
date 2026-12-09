# 1b and 1c: capturing frames of real play

**Verdict: frames of real play are saved while the owner plays, in bursts of 120 consecutive frames
(`DM_BURST`, a DualSense touchpad click); scripted input and replays of recorded input do not reach the
same moments twice. Eval set v1 is 19 scenes captured this way.**

Roadmap steps 1b and 1c. Measured on the M5 Max, 2026-12-10, Fire Emblem: Three Houses
(`010055D009F78000`), unless marked.

## What did not work, and why

All `measured`.

- **Hand-written `DM_KEYS` scripts drift.** The same script that walked Byleth out of the room in one
  headless run kept them in the room in the next (1a's finding, now on gameplay).
- **Under `DM_DETCLOCK`, the save file list's cursor races.** A one-frame stick tap moved it 16 rows and a
  two-frame tap to the end of the list, whether or not frames were being saved during the tap. The
  D-pad jumps to the ends. Not traced further; a quirk of scripted input in this menu.
- **`DM_DETCLOCK` does not belong in a played window.** Its clock advances 1/60 s a present, and on the
  owner's screen the window's link ticked every 8.29 ms with 317 presents in 300 ticks, so the game ran at
  double speed. `DM_PRESENT_LINK=1` did not change the tick there.
- **A replay of recorded play leaves the take.** The owner played a minute (`DM_REC`, 907 steps over
  4,037 frames, one reference frame a second). Replayed headless, it matched through the menus (up to
  infinite PSNR to frame 360), then after the first load sat 14 to 72 frames off on its own path (PSNR 20
  to 24 against the take where they should match), and missed a dialogue the take reached. The game's
  timing is not locked to frames, so the same input at the same frame meets a slightly different state.

## What works

- **Headless, the fixed clock gives one game update a frame in gameplay:** 119 of 119 consecutive frames
  new, change per frame steady (Byleth walking). Movies play at their own rate and repeat frames
  (123 of 239 in the title movie, in a `=x==xx` pattern), so eval scenes avoid them.
- **`DM_BURST`** (fork branch `framegen/burst-capture`): the next 120 presented frames saved as
  uncompressed PPM on a background queue. Headless: 120 consecutive frames, 0 repeated, 2 s of wall time,
  so no slowdown. In the owner's play: **85 bursts, every one complete and consecutive; 82 with no
  repeated frame**, 3 with repeats on loading fades (excluded); 59 GB.

## Eval set v1

19 scenes, one burst each, chosen with the owner: 2,280 frames at 1920x1080, in the ML lab
(`sets/fe3h-eval-v1.tsv`, frames under `data/eval/fe3h-v1/`, manifest hash `edbe3b17…`). Scenes: a walk
with the camera turning, pillars close to the camera, the battle map scrolling, small figures under a
turning camera, a dialogue over a moving scene, the menu opening, a spell, a fade, a hard cut, the save
list scrolling, the fastest spin, a wyvern across the sky, bookshelves, a door frame filling the screen,
still water, water with thin rods, a waterfall, mist through trees, mist over repeating arches.

The roadmap planned nine scenes; the owner's play covered them and more, and the owner chose 19.

## What it changes

- Captures come from the owner's play with `DM_BURST`; headless scripts remain for checks, not for
  eval frames.
- Training pool v1: 28 bursts; 38 excluded as captured where an eval scene was, or with repeated frames
  (`sets/fe3h-train-v1.tsv`).
