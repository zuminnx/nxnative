# Plan: RIFE 4.26, from offline candidate to the game

The owner inducted RIFE 4.26 (Practical-RIFE) on 2026-12-11 as the learned candidate to build on. This plan takes it
from a PyTorch model scored offline to a hand-written Metal 4 synthesizer inside nxnative. On the way, an in-game
split screen puts it beside `fgwarp`, and the levers below go after its weak points. The steps and their *Done when*
also appear in `ROADMAP.md` step 4; this file holds the reasoning and the detail.

**Its role, decided by the owner on 2026-12-11: the teacher and the quality bar, not the model to ship.**
- RIFE 4.26 is ported first, at 1080p on the M5 Max. That proves the Metal pipeline, and gives the in-game split
  screen against `fgwarp`.
- **The model to ship is a smaller student**, trained from 4.26 and on the lab's captures (never the eval set). It
  must meet the speed budget: **1 ms per generated 1080p frame on the M5 Max and 4 ms on the M4 Pro, measured in the
  game.**
- **Why:** at full motion resolution 4.26's peak floor is 1.95 ms at 1080p, 3.43 ms at 1440p and 7.25 ms at 4K on the
  M5 Max, and 12.5 ms on the M4 Pro at 1080p. A real port lands above its floor. LSFG is reported at about 0.5 to
  1.1 ms per generated frame ([anatomy](../research/rife-4.26-anatomy.md)).
- **The generator already runs at the game's own size,** before the present's spatial upscale
  (`fg_shown_size` in `nvn_fg.inc` only ever shrinks the snapshot). Most Switch games draw at 720p to 1080p, so 1080p
  is the budget's yardstick. Larger sizes reach it only through `DM_RENDER_SCALE`, or from Switch 2 games whose DLSS
  outputs 4K.
- **RIFE's own half-resolution motion is no way out:** it invents motion in still pictures
  ([experiment](../experiments/2026-12-11-rife-half-res-motion.md)).
- A RIFE-shaped student at half the width has a floor of 1.15 ms on the Max and 4.9 ms on the M4 Pro (`derived`).
  It uses the same operations, so every kernel and check built for 4.26 serves it.

**Inducted does not mean it won.** RIFE 4.26 fails the win rule on one scene (below), so `fgwarp` stays the default
and the fallback everywhere. Nothing here changes `DM_FRAMEGEN`'s behaviour unless a new setting asks for it. Shipping
RIFE, or making it a default, is the owner's call, at the end, from the in-game check.

## Why RIFE 4.26

From the step 3 record (`experiments/2026-12-11-3-candidates.md`), all `measured` on eval set v1 (FE3H, 19 scenes,
2,242 held-out frames, 1080p):

- **Second-best LPIPS of 29 candidates.** LPIPS 0.0585 against `fgwarp`'s 0.1384, FLIP 0.0710 against 0.0868,
  flicker 0.0555 against 0.0732. Only BiM-VFI has a better LPIPS, and its licence is for research only, at 406 ms a
  frame. On FLIP, eight candidates score better (as low as 0.0635). All of them are slower except the two VTFRC models, and
  both of those fail rule 3 in three scenes.
- **Better than `fgwarp` on its worst frames in 18 of 19 scenes.** Only one scene fails rule 3 of the win rule.
- **The best balance of picture and cost:** 61 ms p50 a frame in PyTorch, fp32, on the M5 Max with the GPU shared.
  Seven candidates fail rule 3 in only one scene. Of those, only RIFE 4.25 lite is faster, at 43 ms, and its picture is
  clearly worse (LPIPS 0.0669). The other five take 76 to 933 ms a frame, on whichever machine each ran.
- **MIT** for both the code and the weights, so a port and its weights can go upstream.
- **Takes any phase.** The time `t` between the two frames is an input, which 240 Hz needs.
- **A small, plain network.** Only 3x3 convolutions, 4x4 transposed convolutions, pixel shuffle, LeakyReLU, bilinear
  resizing, a bilinear warp, a sigmoid and concatenation. There is no attention and no correlation volume (read from
  `IFNet_HDv3.py`).

## Its weak points

All `measured` on v1, unless tagged otherwise.

| # | Weak point | Evidence | Lever (below) |
|---|---|---|---|
| W1 | **Scrolling look-alike rows** | `10-list-scroll`, the one scene it loses. Its worst frames are +5.7 % against `fgwarp`, and even its mean FLIP there is worse: 0.2240 against 0.1904. 23 of the 29 candidates fail on this scene too. | L1, L2, L4, L3 |
| W2 | **Text and HUD over a moving scene** | `05-dialogue-moving` has the highest error after the list: FLIP 0.127, and 0.305 on its worst 5 %. It beats `fgwarp` there, but only by 8 %. | L2, L3 |
| W3 | **Camera cuts** | On `09-cut` it is only 5 % better than `fgwarp`. RIFE's own video tool skips a cut by checking how similar the two frames are; that check was taken out for scoring, and the game path has no such check either. | L1 |
| W4 | **Near-still repeating texture with HUD text** | `13-shelves`: its worst frames are no better than `fgwarp`'s (-0.7 %). | L2 |
| W5 | **Small figures under a turning camera, and fast turns** | `04-small-figures`, `11-spin` and `12-sky` have the highest error after W1 and W2 (FLIP 0.097 to 0.109), though all beat `fgwarp`. | L3, L4 |
| W6 | **Cost** | 61 ms p50 and 66 ms p95 in PyTorch, against `fgwarp`'s 2.25 ms and 4.54 ms (M5 Max). The PyTorch time is only an upper bound for a Metal port. | Port, L6 |
| W7 | **Each phase is a full run** | `t` is fed into every one of the network's five flow blocks, so 240 Hz (phases 1/4, 1/2 and 3/4) costs three runs of the blocks per real frame. Only the small feature encoder (`Head`, 7 % of the arithmetic) can be shared. Read from the code. The peak floor is 5.41 ms a real frame on the M5 Max at half precision ([anatomy](../research/rife-4.26-anatomy.md)). | L5 |
| W8 | **Untested beyond one game and the midpoint** | No frozen BotW set yet, no true 60 -> 120 frames, and only `t = 0.5` scored. | References |

## The port: hand-written Metal 4

**The owner's decision, 2026-12-11:** RIFE runs as hand-written Metal 4 compute with tensor operations. It does not
go through Core ML or Metal 4's machine learning encoder. This gives the most control, and code in upstream's own
form (`CLAUDE.md` commitment 3). It closes the open runtime question in `CLAUDE.md` § Decisions.

The port lives beside `fgwarp`, never in its place: `dm/gfx/msl/` for the kernels, `nvn_fg.inc` for the switch
between synthesizers, and `dm/gfx/tests/t_framegen.m` for the GPU tests. `fgwarp` stays the fallback wherever RIFE
cannot run or would arrive late.

### P0. The map

- List every layer of IFNet 4.26 with its shapes at 1920x1152. That is 1080p padded to a multiple of 128, the way RIFE
  pads. Give the operation count per layer, from which the cost is `derived`.
- Read Apple's current Metal 4 documentation on tensors and on the shading language's tensor operations. They run on
  the M5's neural accelerators. Our priors on this API are stale (`CLAUDE.md` § Routing).
- **Done when:** a research note in `research/` names each layer, the Metal 4 operation it maps to, and the derived
  operation count.
- **Half done, 2026-12-11:** [research/rife-4.26-anatomy.md](../research/rife-4.26-anatomy.md) has every layer, its
  arithmetic, its bytes and the peak floor (1.95 ms a generated frame on the M5 Max at half precision, 6.56 ms in
  fp32, 12.5 ms on the M4 Pro). What remains is the mapping onto Metal 4's tensor operations, from Apple's
  documentation. Each kernel is then taken toward its floor with the `floor-drop` skill (`.claude/skills/floor-drop/`).

### P1. Reference outputs, and half precision

- In Nakawari, run RIFE 4.26 once through the queue (one model at a time, behind the gates) on a few v1 frame pairs.
  Save every layer's output as the reference.
- In the same run, score fp16 against fp32 on all of v1. This settles whether the port can use half precision
  (lever L6).
- **Done when:** the reference tensors exist, and an fp16 against fp32 row is in the step 3 record.

### P2. The kernels, each tested on its own

- Kernels: convolution (stride 1 and 2, and dilated), transposed convolution, pixel shuffle, bilinear resize and the
  warp. The warp must match `grid_sample`: bilinear sampling, clamping to the border, and `align_corners = True`.
- Each kernel gets a test in `t_framegen.m`, with its expected values taken from PyTorch's reference, not from our
  own code.
- Each test is shown to fail on a planted bug (a shifted sample, a swapped channel) before it counts (`CLAUDE.md`, Test
  what was needed).
- **Done when:** every kernel matches its reference within a stated error, with the Metal debug layer on.

### P3. The whole network, offline

- A `t_framegen eval` mode that runs the Metal RIFE on eval set v1, through the same path that scored `fgwarp`, and
  scores it with Nakawari's tools.
- **Done when:** its scores match the PyTorch run within a tolerance the owner agrees. Proposal: every held-out frame
  within 0.5 dB of PSNR of PyTorch's output, and the v1 table row the same to the third decimal.

### P4. Cost

- GPU time per generated frame, p50 and p95, at 1080p, on the M5 Max, with RIFE alone on the GPU. Also on the M4 Pro,
  for a chip without neural accelerators.
- **The floor, `derived`:** 1.95 ms a generated frame on the M5 Max at half precision; arithmetic and bytes weigh
  about equally there ([anatomy](../research/rife-4.26-anatomy.md)).
- **The budget, `derived`:**
  - **At 60 -> 120:** the generated frame has to be ready within one 8.3 ms refresh after its real frame lands, on a
    GPU the game is also using.
  - **At 240 Hz:** three phases share that time.
  - **Proposal for the owner:** 2x at p95 within 5 ms, about `fgwarp`'s p95 of 4.54 ms. Above that, it is only
    worth having if the picture gain is worth late frames, and the in-game run decides that.
- **Done when:** the numbers are in `README.md`'s baselines, each with its regime.

### P5. In the game, behind a setting

- A new setting chooses the synthesizer: `DM_FRAMEGEN_SYNTH` = `fgwarp` (the default) or `rife`. It is added to
  `docs/env_switches.tsv`.
- RIFE takes over the synthesis inside `nvn_fg.inc`'s existing frame (the snapshot ring, the pacing and the timing).
  `fgwarp` remains the fallback when RIFE is unsupported, or when it fell late on the previous frame.
- The log reports which synthesizer made each generated frame, with its GPU time.
- **Done when:** a windowed run with `DM_FRAMEGEN=1 DM_PRESENT_LINK=2 DM_FRAMEGEN_SYNTH=rife` shows `synthesizer …
  ready`, the generated frames, no `[RED]` lines, and its late-frame count beside `fgwarp`'s.

### P6. The split screen: `fgwarp` | RIFE

**The owner's choice, 2026-12-11.**

- `DM_FRAMEGEN_SPLIT=1` runs both synthesizers on every generated frame. Each generated frame shows `fgwarp`'s result
  on the left half and RIFE's on the right, for the same moment, with a thin divider.
- **Real frames are shown whole and unchanged** (commitment 1), so the divider appears only on generated frames.
- A swap setting puts RIFE on the left, so a habit of looking at one side cannot decide the verdict.
- Split mode runs both synthesizers, so its timing is not RIFE's. It is for the owner's eyes, never for cost numbers.
- **Done when:** the owner has looked at both FE3H and BotW in split mode on the 240 Hz screen, and the verdict is in
  an experiment record. This is the end-to-end check of `CLAUDE.md` Principle 1.

## The levers, against the weak points

These come from Nakawari's `docs/research/frame-generators-2026.md`, whose numbers say which lever there each one is.
Each is tried offline first, in Nakawari on PyTorch RIFE, and scored on v1. Only a lever that helps is ported. A fix is
called general only after the BotW set agrees (`CLAUDE.md`, Fix the weakness, not the game).

| # | Lever (research #) | Aims at | How it is tried | Done when |
|---|---|---|---|---|
| L1 | **Honest fallback and cut detection** (1, 2, 13): where motion can't be trusted, show a blended or repeated real frame; skip generation on a cut | W1, W3 | A pixel-only cut test, comparing brightness histograms per region as FSR 3 does, plus a per-pixel confidence. `fgwarp` already computes one and throws it away, and RIFE's blend mask is another. | The list scroll and the cut pass rule 3 against `fgwarp`, without costing the other scenes |
| L2 | **A UI and static-overlay detector with memory** (4, 6): find pixels that stay put across several real frames, and pin them to the nearer real frame | W1, W2, W4 | A small pass at low resolution, with hysteresis so it doesn't flip on and off | `05-dialogue-moving` and `13-shelves` improve, and no scene gets worse |
| L3 | **A fine-tune on game frames with UI** (5) | W1, W2, W5 | The FE3H training pool and the BotW bursts, never the eval set. Which data a shipped set of weights may come from is the owner's call (`CLAUDE.md` § Decisions). | A fine-tuned 4.26 passes rule 3 on v1, and on the BotW set |
| L4 | **A second motion source** (7): `fgwarp`'s wide block search offered to RIFE as a candidate flow | W1, W5 | Run after L1 and L2, which may already fix the streaks | The list scroll passes rule 3 |
| L5 | **The split network and any phase** (3, 9): a heavy pass once per real pair, a light pass per phase | W7 | Needs retraining, so that `t` enters only the last block. Until then, 240 Hz costs three runs. | Decided before 240 Hz work starts. It does not block P0 to P6, which are 2x only. |
| L6 | **Cost levers** (8, 10, 12): fp16, flow at a lower scale, and a smaller model for weaker chips | W6 | fp16 in P1; scale 0.5 offline | The P4 budget is met |

## References to measure against

- **LSFG, through `lsfg-vk` on the exos PC.** This is the owner's choice, 2026-12-11; the owner owns Lossless
  Scaling on Steam. LSFG is the product closest to our setting (presented frames only), so it is the bar to clear.
  - **How:** `lsfg-vk` is a Vulkan layer that runs LSFG's shaders from the owner's own `Lossless.dll`. A small Vulkan
    player presents a v1 scene's odd frames in order, as a 30 fps stream, with LSFG at 2x. LSFG's generated frames
    then stand where the held-out even frames were. A second pass, presenting the even frames, gives the odd ones.
    This keeps the frames in sequence, which LSFG's memory across frames needs. The burst layer, placed after
    `lsfg-vk` in the layer order, saves every presented frame.
  - **Rules:** `lsfg-vk` is CC BY-NC-ND. It is installed and run unchanged, and its code is never read or copied.
    `Lossless.dll` stays on the PC and never goes in git.
  - **What the numbers mean:** quality is compared directly. Its GPU time is the PC's only.
  - **Done when:** an LSFG row, marked as a reference, is in the step 3 record.
- **The BotW set** (`ROADMAP.md` step 1e): a handful of scenes from the 131 bursts, frozen as their own set. It is
  needed before any lever is called general.
- **True 60 -> 120 frames** (`ROADMAP.md` step 1d): a game that renders at 120 fps, to check that rankings at the 33 ms
  gap hold at 8.3 ms.

## Order

Two tracks run side by side, because one is GPU code on the Max and the other is offline runs through the queue:

1. **The port:** P0 -> P1 -> P2 -> P3 -> P4 -> P5 -> P6. P6 is the first time the owner sees RIFE in the game.
2. **Levers and references:**
   - L1, then L2, offline. They are cheap and need no training.
   - The LSFG reference and the BotW set alongside them.
   - Then L3 and L4.
   - L5 before any 240 Hz work.
   - A lever that helps is ported after P3, when there is a Metal RIFE to add it to.

## The owner's decisions in this plan

- **Settled on 2026-12-11:**
  - RIFE 4.26 is inducted.
  - It runs as hand-written Metal 4.
  - The in-game view is a split screen, `fgwarp` | RIFE.
  - LSFG is measured through `lsfg-vk` on the PC.
- **Still open:**
  - The parity tolerance at P3.
  - The cost budget at P4.
  - How RIFE's MIT weights reach the app: a file in the tree, or loaded from a path. Weights fine-tuned on game frames
    can never go in git.
  - Which training data a shipped set of weights may come from (L3).
