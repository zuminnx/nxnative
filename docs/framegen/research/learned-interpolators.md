# Learned interpolators

Neural video frame interpolation models that take two frames and make one in between: the candidates for
a learned synthesizer working from presented frames alone.

## Sources

Read 2026-12-10 by a research agent. Benchmark tables: VFIMamba tables 2, 3 and 7
(https://arxiv.org/html/2407.02315), LADDER (https://arxiv.org/html/2404.11108v1), IFRNet table 1
(https://openaccess.thecvf.com/content/CVPR2022/papers/Kong_IFRNet_Intermediate_Feature_Refine_Network_for_Efficient_Frame_Interpolation_CVPR_2022_paper.pdf),
BiM-VFI table 5 (https://arxiv.org/html/2412.11365v4). Repositories: RIFE
(https://github.com/megvii-research/ECCV2022-RIFE), Practical-RIFE (https://github.com/hzwer/Practical-RIFE).

## What they do

Each estimates dense motion between the two frames (most coarse to fine), warps both towards the wanted
moment, and blends them with a learned mask; most take the moment as an input (**any phase**).

## Numbers

PSNR in dB (pixel error; higher is better) on Vimeo90K / SNU-FILM extreme / X-TEST 4K. TFLOPs at 720p.
Runtimes at 1024x1024 on an RTX 2080 Ti unless marked. All `reported`.

| Model | Vimeo / SNU-ext / X4K | Params, TFLOPs, runtime | Any phase | Licence (code / weights) |
|---|---|---|---|---|
| RIFE (ECCV 2022) | 35.61 / 25.27 / 30.13 | 9.8M, 0.20, 35 ms | yes | MIT / MIT |
| Practical-RIFE 4.25, 4.25-lite | none published | none published; users report lite near 4.22-lite speed | yes | MIT / MIT |
| IFRNet-S / IFRNet / IFRNet-L | 35.59 / 25.05; 35.80 / 25.05; 36.20 / 25.27 | 2.8 / 5.0 / 19.7M; 0.12 / 0.21 / 0.79; **19 / 25 / 79 ms at 720p on a V100** | yes | MIT / weights not stated |
| EMA-VFI-S / EMA-VFI | 36.07 / 25.47 / 29.91; 36.64 / 25.69 | 14.5 / 65.6M; 0.20 / 0.91; 76 / 240 ms | yes | Apache-2.0 |
| VFIMamba-S / VFIMamba | 36.09 / 25.59 / 31.73; 36.64 / 25.79 / 32.15 | 0.24 / 0.94; 128 / 311 ms | yes | Apache-2.0 |
| SGM-VFI | 35.81 / 25.59 / 31.35 | 1.78; 943 ms | not stated | README says Apache-2.0, no licence file |
| FILM | out of memory at 4K on a V100 | over 100 ms per frame | halfway; quarters by recursion | Apache-2.0 |
| AMT-S / L / G | 35.97 / 36.35 / 36.53 (Vimeo) | 3.0 / 12.9 / 30.6M | AMT-S only | **CC BY-NC: excluded** |
| UPR-Net | 36.42 / 25.63 | 1.7M | yes | **CC BY-NC-ND: excluded** |
| BiM-VFI (CVPR 2025) | 35.01 (Vimeo; tuned for perceived quality) | 6.0M, 0.91 | yes | **research only: excluded** |

**Cost for us:** RIFE needs about 0.45 TFLOP per 1080p frame (`derived`: 0.20 x 2.25 for the pixel count);
in 3 ms that is about 150 TFLOP/s sustained (`derived`). Apple publishes no TFLOPS figure for the M5.
For scale: RIFE 4.6 at 1080p runs 3.5 to 8.7 ms per frame on an RTX 4090 with TensorRT (`reported`, SVP
forum). So a full-resolution RIFE probably does not fit beside the game on the M5 Max (`assumed`).
Estimating motion at half resolution (RIFE's `scale=0.5`) cuts that stage about 4x (`derived`).

**On Apple silicon:** a RIFE 4.25 Core ML package at 1920x1088 fp16 (MIT) and an EMA-VFI package exist,
reported 30 to 40% faster than a plain export on an M2 Max GPU, with no absolute times
(https://huggingface.co/WaveCut/lerp-models); an MLX port of RIFE 4.25 claims real time without numbers
(https://huggingface.co/mlx-community/RIFE-4.25). **No published 1080p timing for any RIFE-class model
on Apple silicon.**

## Against the three failures

`assumed` unless marked.

1. **Look-alike rows.** A purely local matcher cannot tell which row moved where. Models that match
   across the whole image (SGM-VFI, VFIMamba) score best on large motion (X4K 31.35 and 31.73 against
   RIFE's 30.13, `reported`), but no benchmark tests UI lists. The black streaks are a blending
   failure, which a learned per-pixel blend that can fall back to the nearer real frame addresses directly.
2. **Small figures.** Learned models estimate dense motion and refine it towards full resolution (RIFE
   from 1/16 to 1/4 scale; IFRNet to full), so a figure no longer inherits one block's vector. Small fast
   objects stay the weakest case everywhere: SNU-FILM extreme sits near 25 dB for every model (`reported`).
3. **UI over motion.** No pictures-only model handles UI well; products that do take the UI separately
   (see [frame generation products](frame-generation-products.md)). For us: give a learned blend a
   zero-motion candidate it can learn to pick for overlays.

## Fine-tuning on game frames

No published result shows that fine-tuning an interpolator on game captures helps (`reported` by
absence). Fine-tuning RIFE on sports footage helped that domain (https://arxiv.org/pdf/2511.11644v1);
Practical-RIFE's author reports anime "significantly" better in 4.25 after training changes. Papers on
rendered content use engine data instead (Disney 2021, depth, normals and albedo; Pacific Graphics 2025,
rendered motion vectors). Game datasets found are not interpolation sets (GameIR; Generative World
Renderer). Whether it helps has to be measured on our frozen eval set.

## Patterns worth taking

- **RIFE 4.25-lite first** as the fully learned offline candidate: MIT on code and weights, a phase input,
  an existing 1080p Core ML conversion. Motion at half resolution. Prototype through Metal 4's machine
  learning encoder; port to hand-written shaders only if it wins. Then **IFRNet-S** (the smallest
  published cost; its weights licence to confirm).
- **EMA-VFI-S and VFIMamba-S offline only**, as an upper bound on what learned motion buys on our frames
  (VFIMamba's state-space scan looks hard to port to Metal, `assumed`).
- The hybrid route (a small net that only blends) is in [frame generation products](frame-generation-products.md),
  under Arm NFRU.

## What we cannot use, and why

- AMT, UPR-Net, BiM-VFI: licences forbid commercial use or are research-only.
- FILM, SGM-VFI, diffusion models: far too slow.

## Open questions

- What the M5 Max's neural accelerators sustain for convolutions at these shapes: nothing published.
- Practical-RIFE 4.25-lite's cost and scores; IFRNet's weights licence; SGM-VFI's missing licence file.
- Whether the papers' "FLOPs" are multiply-accumulates, which would double the throughput figure above.
