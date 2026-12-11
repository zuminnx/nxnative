# Landscape: every option for better generated frames

Every route to better generated frames we know of, in one table, with what backs it. Rewritten as
findings land. It says what is possible; `ROADMAP.md` says what we are doing, and an option moves there as
a step when the owner picks it. Evidence: `research/` (what others report) and `experiments/` (what we
measured).

**Status:** *idea* (no evidence yet) → *researched* (others' evidence or a code reading) → *measured* (our
experiment) → *decided* (the owner's call).

## Two choices make the quality

1. **What the generator sees.**
   - **A. Pictures only:** the two presented frames, the UI baked in. Every game, no work. Today.
   - **B. Pictures and host signals:** depth, and the frame before the UI was drawn, found by the host from
     the game's GPU commands. One rule for every game, hints behind a switch where it fails. Unique to
     nxnative, because the host sees every draw ([host signals](research/host-signals.md)).
   - **C. Pictures and the game's own motion vectors:** exact motion, only where a game renders it
     (Switch 2 games that call DLSS). How DLSS, FSR 3, ANR and MetalFX reach their quality.
2. **What does the generating:** `fgwarp` with classical fixes, a learned model, or a hybrid of the two.

## The options

The owner's three failures: **rows** (look-alike rows scrolling), **figures** (small figures under a
turning camera), **UI** (UI over a moving scene). Costs are per generated frame at 1080p.

| # | Option | Sees | Helps | Cost | Generality | Licence, patents | Status | Evidence |
|---|---|---|---|---|---|---|---|---|
| A1 | `fgwarp` as it is (after `d70a4b7`) | A | none of the three | 1.8 to 3.3 ms p50 on the M5 Max | all | upstream | **measured** (the baseline) | [A/B](experiments/2026-12-10-ab-upstream-antialias.md), [fgwarp today](research/fgwarp-today.md) |
| A2 | `fgwarp` + **use its unused confidence**: one real frame's pixel where unsure | A | rows (streaks), figures, UI, partly | about +0 | all | our own code | researched | [fgwarp today](research/fgwarp-today.md), [classical](research/classical-fixes.md) |
| A3 | `fgwarp` + temporal candidates, regional motions, ambiguity test, overlay mask, cut test | A | rows, UI, shimmer | +10 to 30% (`derived`) | all | patent check before upstream | researched | [classical](research/classical-fixes.md) |
| A4 | `fgwarp` + two-way occlusion, forward splatting, per-pixel refinement | A | figures, streaks | moderate, unknown | all | | researched | [classical](research/classical-fixes.md), [FSR 3](research/fsr3-frame-interpolation.md) |
| A5 | VideoToolbox frame-rate conversion (Apple's video interpolator) | A | unknown | unknown | all | Apple framework | researched, as a reference to score against | [Apple](research/apple-frameworks.md) |
| A6 | A learned interpolator: **RIFE 4.26**, inducted by the owner on 2026-12-11 out of 29 scored | A | better than `fgwarp` on the hard frames of 18 of the 19 v1 scenes; worse on the scrolling rows (`measured`) | 61 ms p50 in PyTorch on the M5 Max, an upper bound (`measured`); the Metal 4 port's cost is to be measured | all | MIT, code and weights | **decided**: to be ported as hand-written Metal 4 | [step 3](experiments/2026-12-11-3-candidates.md), [plan](plans/rife-4.26.md), [learned](research/learned-interpolators.md) |
| A7 | A6 fine-tuned on game frames | A | UI and flat shading, beyond A6 (`assumed`) | as A6 | all, if the training data is general | the owner decides which data a shipped model may come from | idea | |
| A8 | **Hybrid, Arm NFRU style:** `fgwarp`'s motion makes candidate frames (each real frame warped, plus a zero-motion one); a tiny net at low resolution predicts only per-pixel blend weights | A | rows and UI most, figures least (`assumed`); fails gently: always a blend of real pixels | small (`assumed`); any phase from one motion pass | all | our code, our weights | researched | [products](research/frame-generation-products.md) |
| B1 | Depth from the host, for occlusion order and small figures | B | figures, streaks | small (one depth copy) | 3D games, by a rule (`assumed`) | | researched | [host signals](research/host-signals.md) |
| B2 | The UI-free frame from the host: generate the 3D scene only, draw the real UI on top | B | **UI, the save-list rows** | small | no general rule yet: per-game hints behind a switch | | researched | [host signals](research/host-signals.md), [FSR 3](research/fsr3-frame-interpolation.md) |
| B3 | A small learned model given depth and the UI-free frame | B | all three (`assumed`) | about 3 ms: ANR does 2.8 ms with motion vectors on a base M5 (`reported`) | as B1, B2 | ours to train | idea | [ANR](research/anr-and-fsr4-mac.md) |
| C1 | MetalFX frame interpolator | C | all three, where it applies (`assumed`) | unknown on Mac; 11 to 18 ms on an iPhone 17 (`reported`) | Switch 2 DLSS games only; **halfway only**, no 240 Hz | Apple framework | researched | [Apple](research/apple-frameworks.md) |

## For 240 Hz

Three frames per real one at phases 1/4, 1/2, 3/4. A route needs **any-phase** generation: `fgwarp`
needs fractional phases added; learned interpolators of the RIFE family take a phase; MetalFX's
interpolator does not. ANR's pattern applies: **one pass over the pair, then a cheap step per phase**
([ANR](research/anr-and-fsr4-mac.md)).

## Where it points (an `assumed` reading, for the owner)

- **A2 is nearly free** and aims at all three failures: the obvious first experiment once eval set v1
  exists.
- **A8, the NFRU-style hybrid, is the most promising pictures-only route:** it keeps `fgwarp`'s motion,
  adds a tiny learned blend that can fall back to real pixels, runs in our own shaders on the M5's neural
  accelerators, and gives any phase from one motion pass (240 Hz). Our weights, so the training-data
  decision is the owner's.
- **A6 (RIFE, offline)** tells us how much fully learned motion buys on our frames: the upper
  bound A8 is measured against. A5 (VideoToolbox) is a free reference opponent. *Measured 2026-12-11:* learned
  motion buys a lot overall, but no model fixes the scrolling rows by itself ([step 3](experiments/2026-12-11-3-candidates.md)).
- **The best quality overall** is likely **B3 with A8 inside**: the host's depth and UI-free frame, a
  learned blend, and the pictures-only route as the fallback wherever host signals are missing. Inputs
  seem to buy more than model size (ANR's 43 KB of weights; every product good at UI takes it separately).
- Each step is scored against A1 on the same frozen frames, and on Breath of the Wild's set before a fix
  is called general.
