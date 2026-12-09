# Frame generation products

How shipped frame generators work: NVIDIA, AMD, Intel, Lossless Scaling and Arm. Most take the game's
own motion vectors and depth; the two that do not are the closest to our setting.

## Sources

Read 2026-12-10 by a research agent. All claims `reported` unless marked.

- DLSS 4: https://www.nvidia.com/en-us/geforce/news/dlss4-multi-frame-generation-ai-innovations/
- FSR 3.1: https://gpuopen.com/learn/amd_fsr_3_1_release/ ; API:
  https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/main/Kits/FidelityFX/docs/techniques/frame-interpolation-api.md
- FSR ML frame generation:
  https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/main/Kits/FidelityFX/docs/techniques/frame-interpolation-ml.md
- XeSS-FG: https://intel.com/content/www/us/en/developer/articles/technical/xess2-whitepaper.html
- AFMF 2: https://www.pcgamer.com/hardware/graphics-cards/amd-introduces-a-beta-preview-of-fluid-motion-frames-2-with-ai-optimized-enhancements-for-improved-quality-lower-latency-and-better-performance
- Lossless Scaling (LSFG): https://steamcommunity.com/app/993090/discussions/0/598520270912773034 ,
  https://www.tomshardware.com/pc-components/gpus/new-lossless-scaling-update-can-reduce-gpu-load-by-2x-version-3-1-could-be-the-most-potent-fsr-dlss-alternative-yet ,
  https://www.gamingonlinux.com/2025/07/lsfg-vk-aims-to-bring-lossless-scalings-frame-generation-to-linux
- Arm NFRU: model card https://huggingface.co/Arm/neural-frame-rate-upscaling ; paper
  https://huggingface.co/Arm/neural-frame-rate-upscaling/blob/main/2026-neural-frame-rate-upscaling.pdf
- AMD's FSR 3 internals: [FSR 3 frame interpolation](fsr3-frame-interpolation.md). ANR: [ANR and fsr4-mac](anr-and-fsr4-mac.md).

## What they do

| Product | Inputs | How | Notes |
|---|---|---|---|
| **DLSS 4** | motion vectors, depth | a learned model replaced the optical flow hardware; runs once per rendered frame and makes **up to three frames from that one run** | closed |
| **FSR 3.1** | motion vectors, depth, its own optical flow | classical, see the FSR 3 note; UI through a frame drawn without the HUD (`HUDLessColor`) or a UI callback (`presentCallback`) | **MIT source** |
| **FSR ML frame generation** ("Redstone") | motion vectors, depth, camera data | learned, RDNA 4 only; **2.2 ms at 4K** on an RX 9070 XT, 2.1 ms at 1440p on an RX 9060 XT | SDK licence: binary redistribution only, no reverse engineering |
| **XeSS-FG** | motion vectors, depth | learned, Arc GPUs | internals undocumented |
| **AFMF 2** | **none from the game** | driver-level | **switches itself off during fast motion** |
| **Lossless Scaling (LSFG)** | **presented frames only** | proprietary learned model; motion at reduced resolution; 3.1 "refines UI detection", claims up to 2x lower GPU load | users report HUD haze and pulsing crosshairs; architecture not public (the Linux port replays its extracted shaders) |
| **Arm NFRU** (2026, mobile) | block-matching optical flow, plus engine motion vectors and depth | a **hybrid**: classical motion makes four warped candidate frames (each real frame warped by flow, and by motion vectors); motion is scattered at low resolution and holes filled; a **small INT8 network at a fixed low resolution predicts only per-pixel blend weights**; colour is gathered at full resolution | 2x only. **Code Apache-2.0; weights under Arm's AI Model Community Licence, which allows retraining on your own content** |

## Patterns worth taking

- **The NFRU pattern: classical motion, a learned blend.** Colour never goes through the network, so a
  mistake is still a blend of real pixels: it fails gently. For us (`assumed`):
  - motion from `fgwarp`'s matcher, perhaps several candidate vectors per block;
  - candidate frames: each real frame warped forward or back, **plus a zero-motion candidate** the net can
    learn to pick for overlays;
  - a small network at a fixed low resolution predicts per-pixel blend weights; a full-resolution gather
    in Metal compute;
  - **any phase cheaply:** estimate motion once, then scale, warp and blend per phase;
  - runs as hand-written shaders with Metal Performance Primitives' `convolution2d` (the neural
    accelerators on the M5, plain compute on the M4, A17 Pro and M1): no new runtime dependency, and our
    own weights.
  - Its limit: blending cannot fix motion no candidate got right, so it helps the rows and UI failures
    more than the small figures.
- **DLSS 4's "one run, several frames"** is ANR's pattern again: the way to 240 Hz.
- **Every product good at UI takes the UI separately** (a HUD-less frame, a callback, MetalFX's
  `uiTexture`). The pictures-only tools (LSFG, AFMF) show UI artifacts or switch themselves off. So UI from
  pictures alone has a ceiling, and the host's UI-free frame (see [host signals](host-signals.md)) is
  the way past it.
- **AFMF's honesty:** switching off in fast motion rather than showing a broken frame. A per-frame
  fallback when confidence is low everywhere is a legitimate design.

## What we cannot use, and why

- DLSS, FSR ML, XeSS-FG, LSFG: closed, or need engine data we lack.
- FSR ML's SDK licence forbids reverse engineering; nothing from it.
- NFRU's weights: retraining is allowed under Arm's licence, but shipping them upstream needs the licence
  read in full; our own weights avoid the question.

## Open questions

- NFRU's quality against RIFE-class models: no public scores.
- LSFG's architecture.
