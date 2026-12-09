# Apple frameworks

What Apple ships that could generate frames, estimate motion or run a network for us.

## Sources

- The macOS 27.2 SDK headers (`MacOSX27.2.sdk`): `MTLFXFrameInterpolator.h` (MetalFX),
  `VTFrameProcessor_FrameRateConversion.h` and `VTMotionEstimationSession` (VideoToolbox), Vision's
  optical flow request, MPS and MPSGraph. Checked 2026-12-10 by a research agent; Apple's documentation
  pages rendered only titles to a fetcher, so the headers are the source.
- Apple developer forums thread 853871 (MetalFX frame interpolator timing):
  https://developer.apple.com/forums/thread/853871
- fsr4-mac's documentation, for running networks on the M5's neural accelerators: see
  [ANR and fsr4-mac](anr-and-fsr4-mac.md).

## What exists

| Framework | What it does | Inputs | Phase | Notes |
|---|---|---|---|---|
| **MetalFX frame interpolator** (macOS / iOS 26) | Apple's game frame generation | colour, previous colour, **depth, motion vectors**, camera near/far/field of view/aspect, frame time, jitter; an optional UI texture | **halfway only: no phase parameter** | not usable on presented frames alone; one forum report of 11 to 18 ms at 2622x1206 on an iPhone 17 (`reported`); Apple publishes no cost |
| **VideoToolbox frame-rate conversion** (macOS 15.4 / iOS 26) | Apple's video interpolator | **two frames only** (CVPixelBuffers) | **any list of phases** | runs on a classic `MTLCommandBuffer`, not Metal 4; cost unknown |
| **VideoToolbox motion estimation** (macOS 26) | block motion vectors | two frames | n/a | 4x4 or 16x16 blocks, a "multi-pass true motion" option; asynchronous; hardware and latency not stated |
| **Vision optical flow** | dense optical flow | two images | n/a | revision 2 is learned; the header calls it "very resource intensive"; no numbers |
| **MPS / MPSGraph** | GPU primitives and graphs | | | no optical flow in the 27.2 headers |

Running a network on the GPU: Metal 4's tensors and Metal Performance Primitives give shader-side
tensor operations on the M5's neural accelerators; fsr4-mac uses exactly this for its 2.8 ms frame
generator. The learned-models research adds the rest (the Metal 4 machine learning encoder, Core ML).

## Patterns worth taking

- **VideoToolbox frame-rate conversion is a free reference opponent.** It works from two frames at any
  phase, which is exactly our setting, so we can score it offline on the eval set beside `fgwarp` and
  the learned candidates, at no cost but an hour of glue code in the lab.
- **MetalFX's interpolator is for games with motion vectors and depth**, and halfway only, so it is not
  a route to 240 Hz.

## What we cannot use, and why

- MetalFX frame interpolation in pictures-only mode: it needs motion vectors and depth.
- VideoToolbox inside the host's Metal 4 pipeline, as it stands: it runs on classic command buffers and
  CVPixelBuffers. Fine offline; in the game, its cost and synchronization would need measuring.

## Open questions

- The cost of VideoToolbox frame-rate conversion at 1080p on the M5 Max, and its quality on our frames.
- Whether VideoToolbox's motion estimation runs on dedicated hardware (the media engine), which would
  make it nearly free motion for `fgwarp`.
