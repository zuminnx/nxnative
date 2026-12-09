# ANR and fsr4-mac

A learned frame generator, ANR, running natively on Apple silicon inside a project that also ports AMD's
FSR 4 upscaler to Metal.

## Sources

- fsr4-mac: https://github.com/UzenUPoZiTiV4ik/fsr4-native-macos (README, `docs/ANR_RESEARCH.md`,
  `docs/FSR_M5_INT8_OPTIMIZATION.md`, `docs/NETAL.md`). Created 2026-09, v4.7. **No licence.**
- ANR (Apex Neural Rendering) by Apex Compute: https://github.com/apex-compute/ANR (README, releases up
  to FG-V.B20, 2026-11-19). Beta, **no licence**, "source code: coming soon".
- Read 2026-12-10. All numbers are the projects' own; none checked by us.

## What it does

**fsr4-mac** does two things for Windows games run under CrossOver:

1. **FSR 4.1.2 upscaling:** AMD's INT8 neural upscaler, its model taken from AMD's Windows driver DLL and
   its shaders translated to Metal, byte-identical to the DLL's output by their test. When a game asks
   for DLSS, it gets FSR 4.
2. **ANR frame generation:** it intercepts the **MetalFX frame interpolator** that D3DMetal (Apple's
   Direct3D-to-Metal layer in CrossOver) creates for a game's DLSS frame generation, and runs ANR in its
   place, on the game's own Metal command buffer.

**ANR** is Apex Compute's frame generator for Windows and Linux games: it replaces NVIDIA's DLSS frame
generation, so it takes DLSS frame generation's inputs (colour, **motion vectors, depth**). fsr4-mac
reverse-engineered its encrypted model container (a Zstd frame under an XOR stream) and runs its graph
natively in Metal.

## Numbers

All `reported` by fsr4-mac, on a base, fanless Apple M5, macOS 27, interleaved A/B runs:

- **ANR 2x** (one frame at t = 1/2): **2.82 ms** per generated frame at 1080p (PQ10 colour).
- **ANR 3x** (frames at t = 1/3 and t = 2/3): **4.22 ms** for both, from one shared pass over the pair.
- **Model size:** 43,520 bytes of weights in one Metal program (FG-V.B14); about 1.5 MB for the whole
  prepared V.B20 runtime with its shaders.
- Any resolution from 640x360 to 7680x4320; native sRGB, PQ10 and scRGB colour without conversion.
- Their optimization history: neural passes made 62 to 70% faster in places by running convolutions on the
  M5's GPU neural accelerators through Metal Performance Primitives' cooperative tensors (in shaders),
  with INT8 weights; FSR 4 upscaling from 12.7 to 1.75 ms over their versions.

## Patterns worth taking

- **A small learned model fits our budget on Apple silicon.** 2.8 ms at 1080p on the smallest M5 is
  within a 120 Hz interval with room to spare; the M5 Max has many more GPU cores (`assumed`: faster).
- **The model can be tiny when its inputs are good.** About 43 KB of weights is enough *given motion
  vectors and depth*. So inputs may buy more quality than model size: an argument for the host signals
  (Level B in `LANDSCAPE.md`).
- **One shared pass over the pair, then a cheap step per phase.** Their 3x mode makes t = 1/3 and 2/3
  from one encoding of the two frames. That is the design 240 Hz needs (phases 1/4, 1/2, 3/4).
- **How to run a net fast on the M5:** cooperative tensors in Metal shaders on the neural accelerators,
  INT8 weights, convolution chains kept in registers, a CPU reference to check every kernel byte for byte,
  and interleaved A/B timing with warm-up excluded. A worked example for the open decision of how a
  learned synthesizer runs.
- **MetalFX frame interpolation is real and reachable:** D3DMetal maps DLSS frame generation onto it, so
  a game with motion vectors and depth can feed it (see [Apple frameworks](apple-frameworks.md)).
- **A record, replay and compare tool** (ANR's `nr-record`): record a game's frame generation inputs,
  replay them through several generators, compare the videos side by side with a divider and pixel zoom.
  We could build the same for the eval set, in our own code, in Nakawari.

## What we cannot use, and why

- **No code, no weights.** Neither project has a licence (all rights reserved); FSR 4's model came out
  of AMD's driver and ANR's weights out of an encrypted beta. Nothing from them goes into this tree or
  upstream, and we do not run them.
- **ANR needs motion vectors and depth.** It cannot take presented frames alone, so even as a reference
  it does not compare like for like with `fgwarp`.

## Open questions

- ANR's architecture and training data: unpublished until its source is.
- How ANR's quality compares with DLSS frame generation: their `nr-record` tool exists for that, but we
  found no published comparison.
