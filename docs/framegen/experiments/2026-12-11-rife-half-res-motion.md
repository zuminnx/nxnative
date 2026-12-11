# RIFE 4.26 with its motion at half resolution sees motion in still pictures

**Verdict:** at RIFE's own `scale 0.5`, given a 1080p game frame and itself, RIFE 4.26 reports motion almost everywhere
(81 % of pixels moved by more than half a pixel, up to 4 px). Its output is 27.9 dB from the input, against 71.5 dB at
scale 1.0. The padding is not the cause. So half-resolution motion, as RIFE does it, cannot be used on 1080p game frames:
it would make still HUDs and menus shimmer.

## Regime

- M5 Max, PyTorch on the Apple GPU backend, RIFE 4.26 (Practical-RIFE, the weights scored in step 3).
- One real frame of eval set v1: `01-walk/1388`, 1920x1080, the frame Nakawari's `tools/interpcheck.py` uses, paired
  with itself.
- Nakawari `tools/probe_rife_scale.py`, one model load, behind the model-run gates. 2026-12-11.

## Why it was run

`rife426_s05` (RIFE 4.26 at `scale 0.5`, the smaller chips' candidate from `research/rife-4.26-anatomy.md`) failed
interpcheck's still check before it was scored: a still picture came back at 27.9 dB, where 45 is required. The probe
separates the three possible causes.

## Results (`measured`)

The PSNR of the output against the input, a still pair:

| Setting | Whole frame | Inside 32 px | Bottom 64 rows | Right 64 columns |
|---|---|---|---|---|
| A: scale 1.0, zeros to a multiple of 128 (as scored) | 71.5 dB | 71.2 | 77.3 | 77.8 |
| B: scale 0.5, zeros to 256 (RIFE's own rule; the failing run) | 27.9 dB | 27.7 | 36.0 | 29.6 |
| C: scale 0.5, zeros to 128 | 27.9 dB | 27.7 | 35.8 | 30.5 |
| D: scale 0.5, the edge pixels repeated to 256 | 27.9 dB | 27.7 | 37.8 | 30.4 |

The motion RIFE reports for the same still pair. Any motion here is false:

| Setting | Largest | Mean | Pixels over 0.5 px |
|---|---|---|---|
| A: scale 1.0 | 0.14 px | 0.006 px | 0.00 % |
| B | 3.99 px | 0.780 px | 79.6 % |
| C | 3.99 px | 0.778 px | 79.5 % |
| D | 3.99 px | 0.773 px | 78.6 % |

## What it shows

- **Neither the padding's amount nor its content is the cause.** B, C and D are the same to a tenth of a decibel, and
  the false motion is everywhere, not near the padded edges.
- **The half-resolution motion itself is the cause.** At `scale 0.5` every flow block works at half the size it was
  presumably trained at. RIFE's README suggests `scale 0.5` for 4K, where a frame shrunk by half looks like the 1080p
  it knows. A 1080p frame shrunk by half looks like 540p, and there RIFE invents motion.
- **For the plan:** RIFE's motion scale is no route to cheap motion on smaller chips. A smaller model has to be trained
  at the resolution it runs at. That is the student (`plans/rife-4.26.md`).

## Not tested

- Scale 0.75, and other frames and games.
- Whether antialiasing the network's downscaling would help. The network resizes with plain bilinear sampling, which
  at 1/32 reads 4 pixels of every 1,024.
