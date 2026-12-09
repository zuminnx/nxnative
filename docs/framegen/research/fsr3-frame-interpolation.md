# FSR 3 frame interpolation

## Sources

- AMD FidelityFX SDK manual, frame interpolation:
  https://gpuopen.com/manuals/fidelityfx_sdk/techniques/frame-interpolation/
- AMD FidelityFX SDK manual, optical flow: https://gpuopen.com/manuals/fidelityfx_sdk/techniques/optical-flow/
- Not yet read: the frame interpolation swap chain page,
  https://gpuopen.com/manuals/fidelityfx_sdk/techniques/frame-interpolation-swap-chain/ (UI and
  pacing details).
- The SDK is open source (AMD's MIT-style licence; check the exact terms before reusing anything).
- Read 2026-12-10 by research agents. The pages' text came back only partly verbatim, so quoted phrases
  should be checked against the live pages.

## What it does

FSR 3 frame interpolation is given the game's colour, its **dilated depth and motion vectors** (from the
FSR upscaler) and, optionally, a **frame without the UI**. It also runs its own optical flow on the
colour, and combines both. Its passes (`reported`):

1. Clear the working fields.
2. Reconstruct the previous frame's depth by reprojecting the upscaler's depth and motion.
3. Scatter the game's motion vectors to the halfway frame, each with a packed **priority**: a primary or
   secondary flag, the distance to the camera (nearer wins), and colour similarity.
4. Fill holes in that vector field from a mip pyramid, keeping "the closest vector in 2D and the
   farthest in depth".
5. Scatter the optical flow's vectors the same way; their priority comes from vector length and colour
   similarity.
6. Two disocclusion masks: halfway against the previous frame, and halfway against the current one.
7. Interpolate: blend the two frames' samples by the disocclusion masks, then blend the optical-flow
   result with the game-vector result by colour similarity; "if optical flow motion vectors result in a
   better match the algorithm prefers them".
8. A colour mip pyramid, and 9. inpainting: holes take "the closest available color"; then the UI.

**UI:** when the game supplies the UI-free frame, that is what gets interpolated, and the UI is cleaned
up afterwards. The manual describes no UI detection from the frames.

**Its optical flow** is close to `fgwarp`: a 7-level luma pyramid; non-overlapping 8x8 blocks; at each
level an exhaustive SAD search over a 24x24 window (±8 px, 256 offsets); a 3x3 filter; 4 candidates
when moving to the next level, checked on 4x4 blocks; motion up to 512 px. **Scene-change detection:**
a luma histogram over 9 screen sections against the previous frame, and above a threshold the flow
returns zero motion. No confidence output.

**After a reset**, the first interpolation simply copies the latest frame.

## Numbers

- No timings published on either page. Optical flow memory at 4K: 26 to 28 MB depending on the GPU
  (`reported`).

## Patterns worth taking

- **Priority-based scattering.** Push each vector to where its pixel will be at the halfway point, and
  let the nearer (by depth) or more similar (by colour) one win where several land. That is how it
  handles a small figure over a background: the figure's vector wins its own pixels.
- **Two motion sources, blended by colour agreement.** Whichever motion makes the two frames agree better
  wins, per pixel. For us the two sources could be `fgwarp`'s field and a refined or temporal one.
- **Disocclusion masks both ways**, and one-sided sampling where a region is hidden in one frame.
- **Scene-change detection by sectioned histograms**, with zero motion on a cut.
- **A UI-free source** makes the UI problem disappear rather than be solved; see
  [What our host can supply](host-signals.md).

## What we cannot use, and why

- Game motion vectors and depth: Switch 1 games give us none we can find in general (see
  [host signals](host-signals.md)). The optical-flow half and the blending logic apply to us as they are.
- Code: none copied; ideas only, rewritten in Metal.

## Open questions

- The exact blend formula and thresholds (the manual gives none; the SDK source would).
- Its GPU cost on comparable hardware.
