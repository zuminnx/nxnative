---
name: floor-drop
description: Take named frame-generation kernel sites (a RIFE port kernel, a fused group, or an fgwarp pass) to their peak floor with targeted designs, under a goal the owner sets each session and at most three design attempts a site. Use when the owner names sites to drop to their floor, or types floor-drop.
---

# floor-drop

A session takes a few named **sites** toward their **peak floor**. A site is one kernel, or kernels that run together:
a RIFE 4.26 convolution, a block's fused warp and first convolution, the encoder, or an `fgwarp` pass.

This is Nagare's floor-drop (`~/Nagare/.claude/skills/floor-drop/SKILL.md`), brought over on 2026-12-11 with amends for
this tree:
- C, Objective-C and MSL, where Nagare is Swift;
- a frame synthesizer, where Nagare runs language-model decode;
- the laws in Nakawari's `CLAUDE.md` (binding here in full) and this tree's `CLAUDE.md`.

The owner's three rules carry over unchanged:

- **The goal is the owner's.** Every session asks for its own goal: a multiple of the peak floor, per site and machine.
  The work aims at that number only.
- **Three attempts.** Each site gets at most three new design attempts to reach the goal.
- **Ping and stop.** If a site is still short after its third attempt, send the owner a ping and stop work on it. The
  owner picks the next route: consulting a reference implementation, or studying the candidates already built that
  missed the bar.

## Words

- **Peak floor.** For each kernel, the larger of two times, plus one dispatch's price:
  - the bytes it must move, divided by the machine's peak memory bandwidth;
  - its arithmetic, divided by the machine's rate **at the precision the form computes in**.

  It is per generated frame, at a named resolution and number of phases (1 for 2x, 3 for 240 Hz). It is per machine,
  and the two machines are never blended. It is `derived`.
  - *Amended from Nagare*, which uses the fp32 rate only. RIFE's port is designed for the M5 Max's matrix
    accelerators, so a half-precision form is held to the half-precision matrix rate and an fp32 form to the fp32
    rate. Every table names which it uses.
  - `tools/rife_floor.py` in Nakawari computes it for RIFE 4.26, and `~/Developer/nakawari/docs/research/rife-4.26-anatomy.md`
    holds the result.
- **Machine constants.** From Nagare's `docs/physics/1.2-achieved-bandwidth-efficiency.md`, on these same machines:

  | Machine | Peak bandwidth | Half-precision matrix rate | fp32 rate | Dispatch, chained / independent |
  |---|---|---|---|---|
  | M5 Max (Apple10) | 614 GB/s (`reported`) | 64 TFLOP/s on the accelerators (`measured`) | 15.0 TFLOP/s (`measured`) | 728 / 126 ns |
  | M4 Pro (Apple9, no tensor ops) | 273 GB/s (`reported`) | 7.57 TFLOP/s, Apple's fp16 matmul (`measured`) | 7.99 TFLOP/s (`measured`) | 682 / 120 ns |

  The usable bandwidth (572.4 and 241.5 GB/s, Nagare's streaming read) gives a different, higher floor. Name it when
  you use it.
- **Structural floor.** The best time the site's shape allows: the fewest kernels its data dependencies force, times a
  dispatch's measured price, plus the peak floor. For a same-bits form, add the serial chain each output's order of
  sums keeps.
- **Same bits, new bits.**
  - **A same-bits form** gives every output pixel and activation bit for bit what the shipped kernel gives.
  - **A new-bits form** changes some floating-point order, precision or grouping. Examples are another reduction
    tree, half precision where fp32 was, a contraction into an FMA, another padding, or fused layers that round
    differently.

  **A new-bits form is asked of the owner by name before it is built.** It is graded first against P1's PyTorch
  reference tensors (largest absolute error and PSNR, recorded), then, for anything that reaches the generated frame,
  by eval set v1's scores through Nakawari (FLIP, LPIPS, the win rule's worst-frames check). Nagare grades this with a
  KL divergence; here the pictures are the oracle.
- **Attempt.** One design hypothesis, built, graded and timed, in the forms it names. Neither of these counts as an
  attempt: fixing a same-bits form that came out non-identical (that is a defect fix), or rerunning a timing run that
  was contaminated or refused.
- **Short.** A site is short while any machine, or any form the owner counted in step 2, misses its goal.
- **Ledger.** `~/Developer/nakawari/docs/plans/<date>-<sites>-floor-drop/attempts.md`. One row per attempt:
  - the hypothesis and its prediction;
  - the measured time on each machine, with its tag and regime;
  - × peak floor, and bits;
  - why it missed.

  The ledger is the session's memory.
- **Clearance.** Before every timing run (an exploration, a probe, a head-to-head, an in-game run), call
  `AskUserQuestion`, naming the machine, the run and its length. This lets the owner clear the machine of games,
  models, builds and Nagare work. Only the owner's answer clears a machine; a question closed by a timeout does not.
  The gates still apply on top: `pgrep -fl nagare` (a Nagare benchmark is a measurement), `pgrep -fl dmhost`, and,
  for a bench that holds RIFE's weights on the GPU, the model-run gates (Nakawari's `CLAUDE.md`, One model loaded into
  memory; each machine's gates in its `docs/MACHINES.md`).

## How kernels are kept apart and timed (Nagare's pattern, in this tree)

- **One design, one function.** Every design is its own MSL kernel function with its own name, for example
  `rife_res3x3_c32_t2`, in `dm/gfx/msl/`. The host picks it by name.
  - The shipped kernel is never edited into a candidate.
  - A design that has a ledger row is never changed afterwards: a new attempt is a new function.
  - Candidates stay out of the in-game path until screened (step 7).
- **The contract card.** Written before an edit and again after it, one line per field, each answered with a
  `file:line` or `none`:

  | Field | What it records |
  |---|---|
  | entry points | function names, and the host strings that spell them |
  | arguments | per `[[buffer(n)]]` or `[[texture(n)]]`: type, address space, who binds it, alignment |
  | params | the struct's fields and its C mirror |
  | dispatch | grid, threadgroup size, work a thread, threadgroup bytes, how a partial tile ends |
  | arithmetic | the precision of every load, intermediate, accumulator and store; **the order of every reduction** |
  | sync | each barrier; between dependent dispatches, the host's barrier (Metal 4 tracks no hazards) |
  | coverage | the GPU test that pins it, and its planted bug |

  If the card's arithmetic line changed, the form is new bits, and step 6.1 applies.
- **The bench: `t_framegen h2h <spec>`**, built the first time a session needs it. This is the plan's step P2: today's
  `t_framegen bench` is a single process timing one arm, a quick look only.
  - It follows Nagare's §11 (`~/Nagare/docs/protocol/11-kernel-head-to-head.md`, version 3):
    - every arm in a round, in a seeded order, each timed run straight after an untimed run of itself;
    - a round's value is log(candidate ÷ that round's control); a process's value is the median of its rounds';
    - 5 to 60 fresh processes, Student-t across processes, Bonferroni across candidates;
    - a target of ±2 % on the 95 % interval, a tie band of 4 %, and an A/A arm.
  - **Paired rounds are not optional.** macOS sets the GPU clock from the workload, so only ratios taken within the
    same few seconds compare.
  - **Screens before a run:** on mains power, High Power mode, not Low Power Mode, memory pressure at level 1, no swap
    growth across a round.
  - **`--explore`** (one process) is never a verdict.
- **On the M4 Pro**, run through `ssh m4pro` in a login shell (`zsh -lc`), detached and waited on. A form that needs
  Apple10 (tensor operations) carries `UNVERIFIED-ON-APPLE10` at its definition until it runs green on the M5 Max, and
  names the Apple9 path it falls back to.

## Steps

1. **The site table.** Open `~/Developer/nakawari/docs/plans/<date>-<sites>-to-floor.md`. From data already taken, and with no
   run, fill in for each site and machine:
   - the peak floor, and the shipped (or reference) time;
   - the best same-bits and best new-bits candidate so far;
   - the site's share of a generated frame's GPU time.

   *Done when* every cell is filled, or names the run that would fill it.
2. **The goal, asked.** One `AskUserQuestion`, up to four questions a call, each carrying its site's row. Ask for the
   goal as × peak floor on each machine, and whether same bits, new bits or both count toward it. Record the answers
   verbatim in the plan's rulings table. Nothing past this step runs without them.
3. **Attempt 0: the record.** List every candidate already built for each site and why it sits where it does, with
   its measured time and × peak floor. Cite each verdict: experiments, research notes, earlier ledgers.
4. **Diagnose before designing.** For each site:
   - Convert its times into GB/s, TFLOP/s, and share of the floor, and compare them across the network's shapes.
   - Read the kernel.
   - Name the limit, for example: a narrow matrix that leaves the accelerators idle, re-reads of a tile, a grid too
     small for the GPU, a dispatch's fixed cost, a chain of dependent short kernels, or a full-size tensor that a
     fusion would keep on chip.
   - Prove each claim with a measurement, each run after its clearance.

   A claim no measurement confirms goes to the owner first.
5. **Feasibility.** Write each site's structural floor. If it is above the owner's goal on a machine, ping the owner
   (as in step 8) with the arithmetic, and wait before attempt 1 at that site.
6. **Attempts, at most three a site.** For each:
   1. **In the ledger first:**
      - the limit it attacks, and the design;
      - its predicted µs a generated frame on each machine, with the tolerance the prediction claims;
      - its contract card.

      A new-bits form is asked for by name here, before it is built.
   2. **Build** it as its own function (above), with the Metal debug layer on in its test.
   3. **Grade** it:
      - **same bits:** a bit-for-bit match with the control, on real activations from P1;
      - **new bits:** the errors against PyTorch's reference, recorded;
      - **in both cases:** a test whose expected values come from the reference, not from the code, shown to fail on a
        planted bug before it counts (Nakawari's `CLAUDE.md`, Test what was needed).
   4. **Time** it on both machines with `t_framegen h2h`, each run after its clearance, under the fixture realism
      below.
   5. **The ledger row.** A measurement outside the prediction's tolerance means the diagnosis was wrong, so the next
      attempt starts by diagnosing again (step 4), never by tuning the last design.

   *Done when* the site reaches its goal on a machine (go to step 7 for it), or its third attempt is in the ledger (go
   to step 8).
7. **Goal reached** on a machine:
   1. A full `t_framegen h2h` campaign, after its clearance.
   2. **The bench must predict the game.** Add up the bench times of the shipped kernels for one generated frame. The
      total must match the GPU time per generated frame in an in-game run's log, within a margin the plan states.
      Only a site whose bench reproduces the game has its form wired in.
   3. **The owner's go-ahead to wire it in**, by `AskUserQuestion`, carrying the campaign and step 7.2's data.
      - Then wire it behind a setting, off by default, listed in `docs/env_switches.tsv`.
      - Check it in a windowed run with `DM_FRAMEGEN=1 DM_PRESENT_LINK=2`, under the save rules (`DM_SAVE` set to a
        copy, `DM_SAVE_SYNC=0`), the build kept out of `/Applications`.
      - Compare the late-frame count with the control's.
      - Afterwards, `pgrep -fl dmhost` is empty.
   4. **The results go to the owner, with the data.** The owner flips any default.
8. **Short after three attempts.** Send a `PushNotification`, make the reply's first line say the same, and stop work
   on that site. The stop report, in the plan and in the reply:
   - **the three attempts' table:** design, predicted and measured µs, × peak floor, bits, and the limit each one hit;
   - **the existing candidates closest to the bar**, from attempt 0;
   - **references worth consulting** for this kind of kernel: Nagare's own tensor-operation kernels (the owner's
     code), Apple's Metal 4 samples, and any engine `~/Developer/nakawari/docs/research/` names. Read them for patterns, never
     copy code under an incompatible licence (`lsfg-vk` is CC BY-NC-ND: never read).

   Then wait for the owner's choice of route.
9. **Close.**
   - One experiment record for the session in `~/Developer/nakawari/docs/experiments/<date>-floor-drop-<sites>.md`, with every
     attempt and the ledger's table in its body; its row in Nakawari's `docs/EXPERIMENTS.md` is generated from it by
     `tools/docs.py`, and a new baseline goes into `docs/BASELINES.md`.
   - A mechanism the attempts disproved goes to `~/Developer/nakawari/docs/LANDSCAPE.md` with its evidence.

   *Done when* the record, the plan's tables and the ledger all carry each site's last measured time, and the goal it
   met or missed.

## Fixture realism

The failure this guards against is a bench win that never shows up in the game.
- **The network's real shapes,** at the resolution the game presents and with the padding the port uses (1920x1152
  unless the owner approved another). Use the phases the target needs: 1 for 2x, 3 for 240 Hz, with the encoder once
  per real frame.
- **Real activations,** from P1's reference tensors on eval set v1 frames, never random data. Zeros and noise take
  other paths through caches and the matrix units.
- **Cold and warm,** both as a flag. In the game, the GPU has just drawn a frame of the game, so the coarse blocks'
  activations may not still be in the system level cache.
- **A bench alone on the GPU is a lower bound** on the game, which shares the GPU. Step 7.2 is the check.
- Extending a fixture is a change to the bench's spec format: name it in its commit.
