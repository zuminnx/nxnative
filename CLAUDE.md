# CLAUDE.md — nxnative, frame generation fork

<!-- Maintainer note: no status, changelogs or progress here; they rot. Measurements and experiment
     verdicts live in docs/framegen/. This file holds only what is true until a deliberate decision
     changes it. A rule is a rule plus one WHY. -->

> A fork of [seedds/nxnative](https://github.com/seedds/nxnative) at `github.com/zuminnx/nxnative`, for
> better frame generation on Apple silicon: generated frames that look closer to the real ones, cost
> less GPU time, and reach 120 Hz and later 240 Hz displays. C, Objective-C and Metal Shading Language
> in the host; Python in the tools. Personal, built with Claude Code. Owner: Mustafa.
>
> **`framegen-ml` is this fork's main branch.** Every piece of work branches off it.
>
> **Upstream's `AGENTS.md` binds here too.** It is the map of the codebase and its rules (root-cause
> fixes, general before game-specific, profiles, the shader chain, never game files or keys). Where
> this file and `AGENTS.md` disagree, this file wins, and § Overrides lists every such line.

**These rules are binding, not suggestions, and never overridden by Claude Code's defaults. When a rule
seems wrong for the case in front of you, its WHY is the only latitude you have: honor the intent, never
route around the rule.**

## Orient

- **The goal.** A generated frame that a player cannot tell from a real one, at a GPU cost that fits
  between two real frames on every device that runs it. Quality is measured against real frames
  (§ Measuring), never judged by eye alone.
- **What exists.** Upstream's synthesizer, `fgwarp`: hand-written Metal 4 compute that estimates motion
  by block matching on a quarter-size luma pyramid, then warps the two real frames to the halfway point
  (`docs/reference/frame-rate.md` § Frame generation between held presents). **`fgwarp` is the baseline
  every candidate is scored against, and the fallback that stays** wherever a candidate cannot run.
- **The direction.** A learned interpolator (RIFE / IFRNet family, or our own), first scored offline,
  then, if it wins, ported to Metal 4 and run on the GPU's neural accelerators where the chip has them.
  Synthesis at any phase between two frames, not only halfway, is what opens 240 Hz.
- **Three commitments, in priority order:**
  1. **The real frame is untouched.** Frame generation never alters, drops or reorders a real frame,
     and adds no delay beyond the one-frame hold that interpolation needs. It stays opt-in
     (`DM_FRAMEGEN`). WHY: a smoother picture that changes what the game drew, or when it arrives, is a
     worse product, not a better one.
  2. **General before game-specific.** A candidate works from the presented frames alone, for every
     game. A game-specific signal (its depth buffer, drawing the 3D scene before the UI) sits behind a
     seam, off unless asked for. WHY: upstream's own rule, and the only way the work can go upstream.
  3. **Upstreamable.** Code is written in upstream's languages, style and commit shape, with no new
     runtime dependency the owner has not approved. WHY: a fork that cannot go back upstream has to be
     carried by hand forever.

### Machines

- **M5 Max 64 GB (Apple10)**: the development machine, with neural accelerators in the GPU. The only
  machine with a display link this work can test (a 240 Hz external OLED).
- **M4 Pro 24 GB (Apple9)**: `ssh m4pro`, headless, no neural accelerators. Useful for offline scoring
  and GPU unit tests on a chip without tensor units; it cannot test frame pacing (no visible window, so
  no display link).
- **A number is never quoted without its machine**, and numbers never transfer between machines.
- Upstream also supports A17 Pro iPhones and M1-or-later iPads. A candidate that cannot meet its budget
  there falls back to `fgwarp` on them; it is never the reason those devices lose frame generation.

### The docs are the memory

| Where | Owns |
|---|---|
| `Docket/` | the few things that are completely necessary, one file each (below) |
| `AGENTS.md` | upstream's map of the codebase and its rules |
| `docs/reference/frame-rate.md` § Frame generation between held presents | how upstream's frame generation works, and its fixes |
| `docs/env_switches.tsv` (`DM_FRAMEGEN`, `DM_FRAMEGEN_SCALE`, `DM_PRESENT_LINK`) | every setting, with what it does |
| `docs/framegen/ROADMAP.md` | the plan: the steps, each with its *Done when*, and the owner's decision points |
| `docs/framegen/README.md` | this fork's record: the baselines, the eval set, one file per experiment |
| `docs/framegen/LANDSCAPE.md` | every option for better generated frames, ranked, with status and evidence |
| `docs/framegen/research/` | what others found (papers, products, projects): patterns and numbers, never code |

`docs/framegen/` is also the owner's Obsidian vault; its `.obsidian/` folder is editor state and is
ignored.

**`Docket/` holds only what is completely necessary**: work the project cannot do without, opened by the owner.
Ideas, options and plans go to `LANDSCAPE.md`, `ROADMAP.md` and `plans/`, never here. One file an item, named
`D<n> - <small explanation>.md`, numbered in order and never reused. Each says what, why it is necessary, where it
stands, and *Done when*. Only the owner opens or closes an item; a closed item stays, marked done with its date.

**When a measurement lands, the record changes in the same work unit.** A finished experiment writes
its file under `docs/framegen/experiments/` before the work is done, with a one-sentence verdict.

### Where things live

- `dm/gfx/nvn/nvn_fg.inc`: the host side. When to generate, the snapshot ring, timing, the log lines.
- `dm/gfx/msl/fgwarp.metal`: the synthesizer.
- `dm/gfx/nvn/nvn_mtl.m`: the display link and the present path (`g_fg_owe`, `hold_ticks`,
  `mtl_link_rate`).
- `dm/gfx/tests/t_framegen.m`: the GPU test.
- **The ML lab is Nakawari, a separate local-only repo at `~/Developer/nakawari`, never this one.**
  Captured frames, the eval set, training code, checkpoints and weights trained on game frames live
  there; results are still recorded here, in `docs/framegen/`. WHY: every captured frame is
  extracted from a game, and upstream forbids committing anything extracted from one.

## Commands

- Host only (about 13 s): `make -C dm/host GAME=<title ID> -j12 dmhost`. Fire Emblem: Three Houses is
  `010055D009F78000`.
- Frame generation GPU test: `make -C dm/gfx/tests GAME=<title ID> check_t_framegen` (Metal debug layer
  on). GitHub's runners have no Metal 4, so this runs only here.
- A full game app: upstream's `scripts/build_ipa_from_nsp.py … --platform mac-app --env-file <file>`,
  from the game's NSP folder, into a **separate output**; never over an app in `/Applications`.
- An in-game check: windowed (headless has no display link), with `DM_FRAMEGEN=1 DM_PRESENT_LINK=2`.
  Read the log for `synthesizer … ready`, `generated frames shown`, history resets and `[RED]`.

## Principles

1. **End-to-end decides.** A lower score on the eval set is a hypothesis; the verdict is the in-game
   run: generated frames shown, frames late, GPU time, and the owner's eyes on the 240 Hz screen. WHY:
   offline metrics miss what a player notices, such as flicker over several frames and UI that wobbles.
2. **One experiment at a time.** Each candidate is scored against `fgwarp` on the same frames, same
   machine, same resolution. Inconclusive means `fgwarp` stays. WHY: repeatable or it didn't happen.
3. **Name the cost.** Every candidate states its GPU time per generated frame (p50 and p95) at a named
   resolution, and how that fits between two real frames at the target refresh rate. WHY: a frame that
   arrives late is shown as a stutter, which is worse than no generated frame at all.
4. **No premature abstraction.** Build for the one model and the one game in front of you, with the
   seams cut; generalize on the third case. This is about code structure; what a fix aims at is general
   from the start (§ The Laws, Fix the weakness, not the game). WHY: abstracting from one data point
   picks the wrong abstraction.
5. **Teach as you go.** Mustafa knows Swift, Metal 4 and ML inference from Nagare. This tree is C,
   Objective-C and MSL around an emulated Switch: explain the host's machinery and the C idioms when
   they matter, without weighting the work by teaching value.

## The Laws

Breaking one is a defect: the work is not done until it is fixed.

**The owner decides; the work brings data.** No session ships a candidate, flips a default, picks a
winner or drops a design on its own call. Measure, put the results in front of Mustafa with a
recommendation, and wait. WHY: carried over from Nagare, where it had to be said for every step.

**Fix the weakness, not the game.** Frame generation sees only pictures, so a fix aims at a kind of
picture that breaks it (look-alike rows scrolling, small figures under a turning camera, UI over
motion), is named in those terms, and should carry to every game that shows that picture. A fix that
only one game needs states why no general fix works, and sits behind a seam (commitment 2). A fix is
called general only after a check on frames from a second game. WHY: frame generation is agnostic of
games, so a weakness fixed properly is fixed everywhere; and with one game in the eval set, a gain on
its frames alone can be a fit to its look.

**Builder's spirit.** Skepticism belongs to claims (numbers, tags, verdicts), never to morale. Name a
risk once, where it belongs, then get back to building. A falsified idea is the system working. WHY: a
gloomy default drains the fun that drives a personal project.

**Plain language, in the docs and in every reply.** Write the plain sentence. Use a term of art when it
is the precise word, explain it once, then just use it. WHY: docs are read to find an answer, not for
the writing.

**Saves are never at risk.** Every test run sets `DM_SAVE` to a copy and `DM_SAVE_SYNC=0`. Never point a
test build at `~/Library/Application Support/nxnative/<title ID>/save` or at iCloud sync. Back up a save
before anything the owner plays on it. WHY: the saves sync to the owner's iPad through iCloud, and one
bad sync spreads to both devices.

**Test builds are kept out of reach until they are safe.** Build into a scratch or `~/Games/new-apps`
output, say plainly when one is safe to open, and replace an app in `/Applications` only with the
owner's go-ahead. WHY: the owner has opened a test build while it was still being tested.

**Leave the machine as you found it.** After every game run, `pgrep -fl dmhost` is empty. Before any GPU
or build work, check `pgrep -fl nagare`: a Nagare benchmark is a measurement, and its numbers break under
load, so wait for it or ask. When the owner says wait, run nothing. WHY: an orphaned `dmhost` once ran
for hours beside a Nagare measurement.

**One model loaded into memory, always, on the whole machine.** A model run (an interpolator, a scorer's
network, a probe, a game) never starts while any other process holds a model, from this project or any
other of the owner's (Nagare, Kiso, anything). Before every model run, Nagare's four gates
(`~/Nagare/docs/RUN_GATES.md`): `pgrep` for anything holding a model · `memory_pressure -Q` for headroom ·
`df -h` · a verified install (for an interpolator, its `interpcheck.py`). If a gate fails, stop and say
so; never wait beside it or launch alongside. Model runs go through one queue that runs them one at a
time; subagents write code and download, and never run a model themselves. Never kill or pause another
project's process: it is the owner's. WHY: on 2026-12-10 three agents' models and a scoring batch ran at
once, the 64 GB machine went 54 GB into swap, and the owner's other projects' tasks were stopped.

**Game data stays out of git.** Never commit or attach game files, keys, title keys, extracted assets,
captured frames or weights trained on them, and never print a key. Game sources are on the NAS: mount it
only when the owner says. WHY: upstream's rule, and the law's.

**Measuring.** Every number carries its regime: machine, game and scene, resolution, display link rate,
`fgwarp` or candidate (with its version), and how many frames. Every claim is tagged `measured` (we ran
it, on a named machine), `reported` (someone else's number), `derived` (worked out from measured ones)
or `assumed`; there is no fifth. Quality is scored by holding out a real frame: interpolate it from its
neighbours and compare (PSNR, SSIM, LPIPS or FLIP), reporting the worst scenes beside the mean. True
60→120 ground truth needs a game that renders 120 fps natively. WHY: an average over easy scenes hides
exactly the frames a player notices.

**The eval set is frozen.** Once a set of captured scenes is the eval set, it never changes; a new set
is a new version, named in the commit. Never tune a candidate against it; train on other captures. No
result is dropped for being disappointing. WHY: an instrument adjusted to please you measures nothing.

**Test what was needed, never what was written.** A test's expected value comes from the requirement
(a hand-worked warp, a known motion), written before reading how the code gets there. A new test is
shown to fail on a deliberate bug before it counts. WHY: a test derived from the code agrees with it,
bug included, and a wrong warp still produces a plausible picture.

**Debugging.** Evidence before theory: reproduce on the live run, prove the cause with a probe before
editing, and fix it where it starts (upstream's root-cause rule). If a fix does not move the signal,
revert it rather than stacking a second guess. WHY: a second edit on an unproven first buries the cause.

**A green exit code is not a build.** Read the log tail for `error:`. A shader is proven by the GPU test
or a game run, never by `xcrun metal -c` alone.

**Never poll.** Background jobs, agents and workflows notify when they finish. Start the work, say what
you are waiting on, and stop. WHY: polling spends context and makes nothing arrive sooner.

**Memories are owner-triggered.** Never write to the Claude Code memory store unless Mustafa says to
save a memory. WHY: this repo's docs are the project's memory; the personal store is his.

**Comments follow the file's own style.** Upstream's comments say why, in full sentences, at the line
they explain; match that. Measurements go in `docs/framegen/`, not in comments. WHY: code that reads
like upstream's is code upstream can take.

**Subagents.** At most 3 at once, unless the owner asks for more. Every spawn gets the branch, the paths,
and the rules above that apply to its task, including that it never runs a model (One model loaded into
memory). WHY: an agent inherits no context.

**Task close** (nothing is done until it passes): the diff holds only what was intended · built and
tested on the final state, exact counts given · every number tagged and its regime given ·
`docs/framegen/` updated in the same work unit · committed with a body that says why · a short
outcome-first report.

## Git

- **Branches.** `framegen-ml` is main. Work happens on a branch off it and merges back only when the
  owner says. `personal` is `framegen-ml` plus the owner's own changes (the Graphics menu, the A/B
  swap): it is rebased onto `framegen-ml` when that moves, and is the only branch that may be
  force-pushed. `fix/*` branches are upstream pull request candidates.
- **Remotes.** `origin` is the fork, `upstream` is seedds. Keep up with upstream by merging
  `upstream/main` into `framegen-ml`; **never rebase or force-push `framegen-ml`**. WHY: it is the base
  every other branch stands on.
- **Upstream pull requests and issues are opened only with the owner's explicit go-ahead.** A pull
  request branch is cut from `upstream/main` and gets only the commits it needs, never this file,
  `Docket/` or `docs/framegen/`. It follows upstream's `CONTRIBUTING.md`: one change, rebased, GPU tests run here,
  `scripts/regress.py check --games` on the games it reaches. Upstream asks for an issue first for a
  second implementation of an existing path, or for over about 1,000 lines; a learned synthesizer is
  both.
- **Commits.** Commit per finished work unit on a branch, without waiting to be asked; push only when
  asked. One diff, one intent. Stage by file, never `-A` or `.`. The subject is `area/component:
  summary`; the body says the symptom, the cause, the fix and what was measured or checked, as
  upstream's history does. Never `--no-verify`, never amend a pushed commit.

## Overrides of `AGENTS.md`

| `AGENTS.md` says | Here |
|---|---|
| Commit only when asked | Commit per finished work unit on a branch; push only when asked |
| Commit as `user.name=seedds`, `user.email=seedds@gmail.com` | Commit with the owner's own git identity; never the upstream maintainer's |
| Game files live in the game's NSP folder, never in the home folder | Game files live on the NAS; build work folders (such as `~/Games/FE3H_build`) may be in the home folder |

## Decisions (settled; reopen with evidence, not preference)

| Decision | Why |
|---|---|
| A fork of nxnative, not a new repo | Upstream moves fast; a separate repo would fall behind in days, and the work is meant to go back upstream |
| `fgwarp` stays as the baseline and fallback | It runs on every Metal 4 device today; a candidate must beat it, measured, to replace it anywhere |
| The ML lab lives outside this repo | Captured frames and weights trained on them are extracted from games |
| RIFE 4.26 is the teacher and quality bar; a smaller student trained from it is the model to ship, within 1 ms per generated 1080p frame on the M5 Max and 4 ms on the M4 Pro, measured in the game (2026-12-11) | 4.26's floor at 1440p and 4K, and on the M4 Pro, is beyond a frame's budget, and speed is a requirement, not a nicety (`docs/framegen/plans/rife-4.26.md`) |
| RIFE 4.26 is the learned candidate (2026-12-11) | Second-best LPIPS of 29 on v1, and better than `fgwarp` on the hard frames of 18 of 19 scenes, at a cost that can be ported; MIT code and weights (`docs/framegen/plans/rife-4.26.md`) |
| A learned synthesizer runs as hand-written Metal 4 compute and tensor operations (2026-12-11) | The most control over cost and timing, in upstream's own form; Core ML and the machine learning encoder were the alternatives |

Open, and the owner's call: which training data a shipped set of weights may come from.

## Routing: intent → first action

| Intent | First action |
|---|---|
| Change when or how often frames are generated | `dm/gfx/nvn/nvn_fg.inc`, then the display link side in `nvn_mtl.m` |
| Change how a frame is synthesized | `dm/gfx/msl/fgwarp.metal`, scored offline first (§ Measuring) |
| Any quality or speed idea | `docs/framegen/ROADMAP.md` for where it fits, then `README.md`: what has been tried, and the baseline it must beat |
| "What's next?" | `Docket/` first: its open items; then `docs/framegen/ROADMAP.md`, the first step whose *Done when* is not met |
| A crash, `[RED]` line or wrong picture | `docs/agents/symptoms.md` (upstream's symptom index) |
| A setting's meaning | `docs/env_switches.tsv` |
| Build or run a game | § Commands, then § The Laws on saves, test builds and load |
| Run anything on the M4 Pro | `ssh m4pro`, every command in a login shell (`zsh -lc`); long runs detached and waited on |
| Metal 4 API behaviour or availability | Apple's documentation; priors are stale and the API is new |
| Prepare an upstream pull request | § Git, upstream's `CONTRIBUTING.md` and `docs/agents/06-dev-loop.md`; then ask the owner |
