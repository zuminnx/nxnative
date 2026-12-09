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
| **MetalFX frame interpolator** (`MTLFXFrameInterpolator` / `MTL4FXFrameInterpolator`, macOS / iOS 26) | Apple's game frame generation | colour, previous colour, **depth, motion vectors**, camera fields (field of view, near/far, view and projection matrices, jitter), frame time; an optional UI texture, with three UI modes (composited, offscreen, drawn every frame) | **halfway only: no phase parameter** | not usable on presented frames alone; one forum report of 11 to 18 ms at 2622x1206 on an iPhone 17 (`reported`); Apple publishes no cost |
| **VideoToolbox frame-rate conversion** (macOS 15.4 / iOS 26) | Apple's video interpolator | **two frames only** (CVPixelBuffers) | **any list of phases** | runs on a classic `MTLCommandBuffer`, not Metal 4; cost unknown |
| **VideoToolbox motion estimation** (macOS 26) | block motion vectors | two frames | n/a | 4x4 or 16x16 blocks, a "multi-pass true motion" option; asynchronous; hardware and latency not stated |
| **Vision optical flow** | dense optical flow | two images | n/a | revision 2 is learned; the header calls it "very resource intensive"; no numbers |
| **MPS / MPSGraph** | GPU primitives and graphs | | | no optical flow in the 27.2 headers |

## Running a network on the GPU

All `reported` (Apple's documentation, read 2026-12-10), unless marked.

- **Metal Performance Primitives (MPP)**, in the Metal Shading Language 4.1: a shader library of tensor
  operations (`matmul2d`, `convolution2d`) on `tensor<>` types and "cooperative tensors" kept in
  registers (https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf). This is
  hand-written shader code: no new runtime dependency.
- **The M5's neural accelerators:** on the Apple10 family each GPU core has one, running tensor
  operations in hardware
  (https://developer.apple.com/documentation/metal/running-inline-ml-operations-in-a-shader-with-metal-4).
  Apple claims over 4x the M4's peak GPU AI compute; no TFLOPS figure is published. On older chips the
  same MPP code runs as plain compute (`assumed`: slower). fsr4-mac's 2.8 ms frame generator uses exactly
  this ([ANR and fsr4-mac](anr-and-fsr4-mac.md)).
- **The Metal 4 machine learning encoder** (`MTL4MachineLearningCommandEncoder`,
  https://developer.apple.com/documentation/metal/machine-learning-passes): runs a Core ML model,
  converted with `xcrun metal-package-builder`, on the GPU timeline inside the same command buffer, with
  `MTLTensor` inputs and outputs and a scratch heap. The system chooses the GPU or the Neural Engine. It
  cannot build or change networks. Good for prototyping a model before hand-writing it.
- **A caution from mobile NPUs:** a 2026 paper found the warp step (`grid_sample`) unsupported or slower
  than the whole budget on the NPUs it tested, and iterative flow refinement collapsing under INT8
  (https://arxiv.org/html/2603.26835). Whether that applies to Apple's Neural Engine is unknown, which
  argues for keeping warps in our own shaders.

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
