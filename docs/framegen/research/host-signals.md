# What our host can supply

nxnative translates every NVN command a game sends to Metal, so the host sees every render target, depth
buffer and draw. That could give a frame generator more than the presented frames, for every game.

## Sources

- Upstream's code and docs at `framegen-ml`: `dm/gfx/nvn/nvn_capture.c` (render-target bindings),
  `dm/gfx/nvn/nvn_mtl.m:28852-29155` (the DLSS path), `docs/reference/rendering.md` (around lines
  2119-2137, the DLSS path; "The present upscales through MetalFX").
- NVIDIA Streamline, DLSS frame generation programming guide:
  https://github.com/NVIDIAGameWorks/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md
- Read 2026-12-10 by a research agent. Every heuristic below is `assumed` until tried.

## What it does: the three signals

| Signal | How the host could find it | Generality |
|---|---|---|
| **Depth** | Each `SetRenderTargets` carries its depth attachment (`p_set_rt.depth`). Heuristic: the depth target with the most draws, at the scene colour's size and aspect, cleared once per frame (which filters out shadow maps); its clear value tells the depth convention | general for 3D games (`assumed`); none for 2D games |
| **Motion vectors** | Labelled only when a Switch 2 game calls DLSS: `dlss_eval` already hands colour, depth and motion to MetalFX's upscaler. A Switch 1 game's TAA velocity target is unlabelled; finding it (a two-channel float target written beside the main depth, read later with the previous colour) is fragile | Switch 2 DLSS games only; per game otherwise, behind a switch |
| **A frame without the UI** | Copy the scene colour just before the first pass without depth that blends over it, after the last depth pass | moderate; upstream itself notes that nothing general identifies the plain upscale draw, so expect per-game hints, behind a switch |

Fire Emblem: Three Houses and Breath of the Wild are Switch 1 games: no labelled motion vectors.
Depth and a UI-free frame are the realistic signals for them.

## Patterns worth taking

- **Depth alone helps two failures**: it gives occlusion order (the nearer surface wins, as FSR 3 and
  DLSS frame generation use it) and separates a small figure from the ground behind it.
- **A UI-free frame removes the UI failure instead of patching it**: generate from the 3D scene, then
  draw the real frame's UI on top. NVIDIA's guide calls the UI-free colour and UI alpha "critical" for
  DLSS frame generation (`reported`).
- **One heuristic in the host, every game**: the general-before-game-specific rule holds when the signal
  is found by a rule about passes, not by a game's name. Where a rule fails, a per-game hint sits behind
  a switch, off unless asked for.

## What we cannot use, and why

- Game motion vectors in Switch 1 games, in general.

## Open questions

- Whether Fire Emblem: Three Houses draws its UI in its own pass after the 3D scene, and whether it has
  a velocity target. Upstream's frame dumps (`DM_NVN_*` diagnostics) can show this on one frame.
- How often the depth heuristic picks the right target across the profiled games.
