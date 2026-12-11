# RIFE 4.26: what it is, how big it is, and its floor in hand-written Metal 4

RIFE 4.26 layer by layer, its size, and the least time a hand-written Metal 4 port could take on each machine. This is
the first half of the plan's step P0 (`plans/rife-4.26.md`). The second half, mapping each layer onto Metal 4's tensor
operations from Apple's current documentation, is still to do. Every count below is read from the network's code
(`IFNet_HDv3.py`) and computed by Nakawari's `tools/rife_floor.py`, which loads and runs nothing.

## What it is

- **Practical-RIFE 4.26**, released 2024-09-21 by hzwer, the author of RIFE (ECCV 2022). Code and weights are MIT.
- **It is version 4.25's network with other weights.** Its `IFNet_HDv3.py` is byte for byte 4.25's. The README
  recommends 4.25 "by default for most scenes", and says the 4.25 line uses "more flow blocks" and that "the anime
  scenes have been significantly improved".
- **What it was trained on is not stated** in the README (`reported`: absent).
- **No refinement network.** Since 4.21 the "fast mode" path is the only one, and the context and U-Net refinement of
  RIFE's paper is removed. The output is purely the two frames, warped and blended.

## Size

| | Parameters | fp32 | half |
|---|---|---|---|
| **Used to make a frame** | **5,664,776** | **22.7 MB** | **11.3 MB** |
| In `flownet.pkl` too, used only in training (`teacher`, `caltime`) | 474,549 | 1.9 MB | |
| The file | 6,139,325 | 24.6 MB | |

The parameter count was read from `flownet.pkl` and agrees with PyTorch's count for `IFNet()`. The weights are small
next to the pictures: one 1080p frame in RGBA8 is 8.3 MB.

## The network, layer by layer

Frames are padded on the right and bottom to a multiple of 128, so 1920x1080 becomes 1920x1152. Every count below is
at that size.

1. **The encoder (`Head`)** runs once per real frame. A frame's features serve both pairs it belongs to.
   - It has four layers: a 3x3 convolution with stride 2 (3 -> 16 channels), two 3x3 convolutions (16 -> 16), and a
     4x4 transposed convolution back to full size (16 -> 4).
   - Its output is 4 feature channels per pixel.
2. **Five flow blocks**, coarse to fine, at 1/16, 1/8, 1/4, 1/2 and 1/1 of the frame, with 192, 128, 96, 64 and 32
   channels.
   - **Input.** Each block takes both frames (warped by the flow so far), both frames' features (warped the same way),
     the time `t` as one constant channel, and, after the first block, the last mask, 8 channels of features and the
     flow. That is 15 channels into the first block and 28 into the others. All of it is bilinearly resized to the
     block's scale.
   - **Body.** Two 3x3 convolutions with stride 2 (to 1/4 of the block's scale), then eight 3x3 residual
     convolutions. Each residual convolution is LeakyReLU(0.2) of (convolution × a per-channel scale + input).
   - **Output.** A 4x4 transposed convolution to 52 channels, with a pixel shuffle to 13 channels, resized back to
     full size: a correction to the two flows (4 channels), a blend mask (1) and features for the next block (8).
3. **Warp and blend.** Each frame is warped by its flow (bilinear, clamped to the border), and the two are mixed by
   the sigmoid of the mask.

| Part | Parameters | Share | Arithmetic a generated frame | Share |
|---|---|---|---|---|
| Encoder (once per real frame) | 6,116 | 0.1 % | 6.7 GFLOP | 7 % |
| Block 0 (1/16, 192 channels) | 2,996,212 | 52.9 % | 3.3 GFLOP | 4 % |
| Block 1 (1/8, 128) | 1,378,292 | 24.3 % | 6.2 GFLOP | 7 % |
| Block 2 (1/4, 96) | 798,724 | 14.1 % | 14.4 GFLOP | 16 % |
| Block 3 (1/2, 64) | 375,828 | 6.6 % | 27.6 GFLOP | 30 % |
| Block 4 (1/1, 32) | 109,604 | 1.9 % | 33.5 GFLOP | 37 % |
| **Total** | **5,664,776** | | **91.6 GFLOP** | |

**The weights and the work sit at opposite ends.** Block 0 holds half the parameters and does 4 % of the arithmetic;
the two finest blocks hold 9 % of the parameters and do two thirds of it.

**The arithmetic is checked.** PyTorch's own FLOP counter, run on the meta device (shapes only, no weights, no
arithmetic), gives 98.29 GFLOP with the encoder run on both frames. The count here gives 91.6 + 6.7 = 98.3
(`measured` against `derived`).

## The floor

**The peak floor of each kernel** is the larger of two times, plus one dispatch:
- its bytes divided by the machine's peak memory bandwidth;
- its arithmetic divided by the machine's rate.

That is the floor-drop skill's definition (`.claude/skills/floor-drop/`). The machine constants are Nagare's, from
`docs/physics/1.2-achieved-bandwidth-efficiency.md`:

| Machine | Peak bandwidth | Half-precision matrix rate | fp32 rate | Dispatch, chained |
|---|---|---|---|---|
| M5 Max | 614 GB/s (`reported`) | 64 TFLOP/s on the accelerators (`measured`) | 15.0 TFLOP/s (`measured`) | 728 ns |
| M4 Pro | 273 GB/s (`reported`) | 7.57 TFLOP/s, Apple's fp16 matmul, no tensor ops (`measured`) | 7.99 TFLOP/s (`measured`) | 682 ns |

**The byte model** is a port written as one kernel per convolution, 60 kernels in all, with the glue fused into
whichever kernel consumes it: the resizes, warps, concatenations and the pixel shuffle. Each activation is written
once and read once, each layer's weights are read once, and frames are RGBA8.

A whole generated frame, at 1920x1152, with the encoder counted once (all `derived`):

| Machine and precision | Arithmetic | Bytes moved | Arithmetic time | Byte time | **Peak floor** |
|---|---|---|---|---|---|
| M5 Max, half | 91.6 GFLOP | 818 MB | 1.43 ms | 1.33 ms | **1.95 ms** |
| M5 Max, fp32 | 91.6 GFLOP | 1,551 MB | 6.11 ms | 2.53 ms | **6.56 ms** |
| M4 Pro, half | 91.6 GFLOP | 818 MB | 12.10 ms | 3.00 ms | **12.51 ms** |
| M4 Pro, fp32 | 91.6 GFLOP | 1,551 MB | 11.46 ms | 5.68 ms | **12.57 ms** |
| M5 Max, half, 240 Hz (three phases a real frame) | 261.3 GFLOP | 2,189 MB | 4.08 ms | 3.57 ms | **5.41 ms** a real frame |

The peak floor is more than either column alone, because it takes the larger of the two for each kernel and then
adds them up.

### Bytes or arithmetic?

**On the M5 Max at half precision, both, about equally.**
- **The network as a whole sits on the ridge.** It does 112 FLOP for every byte it moves. The machine's ridge (rate
  divided by bandwidth) is 104, and arithmetic takes 1.43 ms against 1.33 ms for the bytes.
- **Kernel by kernel, it splits in two.**
  - **48 of the 60 kernels are bound by arithmetic:** the residual and transposed convolutions. Each weight is reused
    at every pixel, so they do far more arithmetic than reading.
  - **12 are bound by bytes:** the full-size stages, where there are few channels and many pixels. These are the
    encoder (216 µs), each block's first convolution, which reads the warped frames (182 µs at full size), and the
    final blend (137 µs). Together they are about 0.75 ms of the 1.95 ms.

**Everywhere else, arithmetic governs:**
- **in fp32 on the M5 Max:** ridge 24, the network at 59 FLOP a byte;
- **on the M4 Pro at either precision:** ridge 28, and no tensor operations.

Unlike Nagare's language models, the weights are not what costs bytes. Here they are 11 MB. The activations, at
1080p, are the 800.

This gives two separate kinds of lever:
- **For arithmetic:** how close 3x3 convolutions with 32 to 192 channels come to the 64 TFLOP/s matrix rate. That
  rate is Nagare's matrix-multiply measurement. A convolution with 32 channels is a narrow matrix, and whether it
  fills the accelerators is unmeasured.
- **For bytes:**
  - Fuse the encoder's four layers into one kernel whose intermediate tiles stay on chip.
  - Fuse each block's warp and first convolution.
  - The system level cache will hold the coarse blocks' small activations, so the byte floor counted at DRAM speed is
    conservative for them.

### Against the budget (`derived`)

- **2x at 120 Hz:** a generated frame has one 8.3 ms refresh.
  - **M5 Max, half:** the floor (1.95 ms) is 23 % of it, leaving the rest for the game and for a port that falls
    short of its floor.
  - **M5 Max, fp32:** 6.56 ms fits, but tightly.
- **M4 Pro: 12.5 ms is over 8.3 ms even at the floor**, so RIFE 4.26 at full size cannot make 2x at 120 Hz there,
  at either precision. That chip keeps `fgwarp`, unless motion runs at a lower scale or a smaller model is used
  (`plans/rife-4.26.md` lever L6).
- **240 Hz on the M5 Max at half precision:** 5.41 ms of the 16.7 ms between real frames.
- **The PyTorch run, 61 ms, is 31 times the M5 Max half-precision floor.**

### Not yet known

- **Whether the convolutions reach the matrix rate.** This is to be measured per kernel in P2.
- **The padding.** Padding to a multiple of 64 (1088 rows) is enough for the network's strides, and cuts the work by
  5.6 % (1.84 ms floor). It changes the bottom rows' output, so it is a new-bits change for the owner to approve.
- **The game's own GPU time on the same frame**, which the budget has to share. That is P5.

## Smaller chips

`tools/rife_floor.py --model … --scale …`, 2x at 1920x1152, half precision, peak floor a generated frame (`derived`).
- **The M5 Max and M4 Pro** rest on Nagare's constants.
- **The base M5, an M1 iPad and the A17 Pro** rest on recalled specifications and on rates scaled by GPU cores,
  so their rows are `assumed` until a device is measured.

`scale 0.5` is RIFE's own setting. It runs every flow block at half the resolution, with the same weights; the
encoder and the final warp and blend stay at full size.

| Machine | 4.26 | 4.26, scale 0.5 | 4.25 lite | 4.25 lite, scale 0.5 | 4.22 lite |
|---|---|---|---|---|---|
| M5 Max | 1.95 ms | 0.83 ms | 1.78 ms | 0.78 ms | 2.15 ms |
| M4 Pro | 12.51 ms | 4.08 ms | 10.86 ms | 3.71 ms | 14.33 ms |
| M5, 10-core GPU (`assumed`) | 7.68 ms | 3.17 ms | 7.01 ms | 3.01 ms | 8.51 ms |
| M1 iPad (`assumed`) | 37.2 ms | 12.7 ms | 32.4 ms | 11.6 ms | 42.4 ms |
| A17 Pro (`assumed`) | 46.4 ms | 16.0 ms | 40.5 ms | 14.6 ms | 52.9 ms |

- **The lite networks are not the answer for small chips.**
  - 4.25 lite is 4.26 with 24 channels where 4.26 has 32 in the finest block, and saves 9 to 13 %.
  - 4.22 lite costs more, because its finest block (32 channels) works at full size.
- **Motion at half resolution cuts the floor by 2.4 to 3 times.** Its quality on eval set v1 is not measured yet.
- **The floor is a lower bound.** A port reaches some fraction of it, measured in P2 and P4.
