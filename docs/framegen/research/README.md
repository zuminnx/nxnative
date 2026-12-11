# Research: what others found

What other projects, products and papers do for frame generation, and what we take from them. This
folder holds **patterns, ideas and published numbers, never code**: several sources have no licence, and
some ship weights pulled from other vendors' binaries. Nothing here goes upstream; a pattern we adopt is
rewritten in our own code and checked by our own experiment.

How it fits with the rest of `docs/framegen/`:

- `experiments/`: what **we** measured. It decides things.
- `research/` (here): what **others** report. It suggests things.
- `LANDSCAPE.md`: every option, ranked, linking here and to experiments.
- `ROADMAP.md`: the options we are acting on, as steps.

## The shape of a note

One note per topic; a big project gets its own. Each note has, in this order:

1. **Sources**: links, licence, and the date read.
2. **What it does**: in our words.
3. **Numbers**: each with its regime, tagged `reported` (the source says so), `derived` (worked out
   from reported numbers or from reading code, with how) or `assumed` (our judgement).
4. **Patterns worth taking**: what we would do differently because of it.
5. **What we cannot use, and why**: licence, inputs we do not have, patents.
6. **Open questions**.

Notes are named by topic and updated when a source changes; the date read says how fresh a note is.

## Notes

| Note | Main takeaway |
|---|---|
| [fgwarp today](fgwarp-today.md) | Upstream's synthesizer, read from its code: why it fails on look-alike rows, small figures and UI, and that it already computes a per-pixel confidence it never uses |
| [Classical fixes](classical-fixes.md) | Cheap, game-agnostic fixes from TV motion interpolation, optical flow and FSR 3: use the confidence, temporal candidates, regional motions, a UI mask, cut detection |
| [FSR 3 frame interpolation](fsr3-frame-interpolation.md) | AMD's open method: game motion and depth plus its own block-matching flow, scattered to the midpoint, blended by colour similarity, the UI kept out |
| [ANR and fsr4-mac](anr-and-fsr4-mac.md) | A tiny learned frame generator (about 43 KB of weights) runs in 2.8 ms at 1080p on a base M5, given motion vectors and depth; one shared pass serves several phases |
| [What our host can supply](host-signals.md) | Depth from render-target bindings looks general for 3D games; motion vectors only from Switch 2 DLSS games; a UI-free frame has no general rule yet |
| [Learned interpolators](learned-interpolators.md) | Only RIFE 4.x and IFRNet combine an upstream-safe licence, any phase and a plausible cost; a full-resolution RIFE probably does not fit beside the game, motion at half resolution might; no one has timed one on Apple silicon |
| [Frame generation products](frame-generation-products.md) | DLSS, FSR, XeSS and MetalFX all take motion vectors, depth and the UI separately; Arm's NFRU is a hybrid (classical motion, a tiny net that only blends real pixels) that fails gently |
| [Apple frameworks](apple-frameworks.md) | MetalFX's frame interpolator needs game motion and depth and has no phase; VideoToolbox converts frame rates from two frames at any phase; Metal 4 runs networks in our own shaders on the M5's neural accelerators |
| [RIFE 4.26 anatomy and floor](rife-4.26-anatomy.md) | 5.66 M parameters (11.3 MB in half precision), 91.6 GFLOP a generated 1080p frame; a hand-written Metal 4 port's peak floor is 1.95 ms on the M5 Max in half precision, where arithmetic and bytes weigh about equally, and 12.5 ms on the M4 Pro, where arithmetic governs. It is read from the code, so it corrects the "learned interpolators" note: on the M5 Max, full-resolution RIFE fits beside the game |
