# CLAUDE.md — nxnative, frame generation fork

<!-- Maintainer note: no status, changelogs or progress here; they rot. Since 2026-12-13 every plan, experiment,
     decision, dataset and research note lives in Nakawari (~/Developer/nakawari). This file holds only the rules for
     working in this code tree, each a rule plus one WHY. -->

> A fork of [seedds/nxnative](https://github.com/seedds/nxnative) at `github.com/zuminnx/nxnative`, for better frame
> generation on Apple silicon, and for capturing the frames that teach it. C, Objective-C and Metal Shading Language.
> Personal, built with Claude Code. Owner: Mustafa.
>
> **`framegen-ml` is this fork's main branch.** Every piece of work branches off it.
>
> **The work's home is Nakawari** (`~/Developer/nakawari`, local only; the owner, 2026-12-13): its `CLAUDE.md` is the
> rulebook for the work, and its `docs/` hold the plan, the experiments, the baselines, the datasets, the research, the
> docket and the tools. This fork is what we change, to collect data faster and better and, in the end, to run a
> learned synthesizer. **Read Nakawari's `CLAUDE.md` first**; this file adds only what working in this tree needs.
>
> **Upstream's `AGENTS.md` binds here too.** It is the map of the codebase and its rules (root-cause fixes, general
> before game-specific, profiles, the shader chain, never game files or keys). Where this file and `AGENTS.md`
> disagree, this file wins, and § Overrides lists every such line.

Nakawari's rulebook, loaded with this file (Claude Code imports a file named on a line of its own; the first
time, it asks the owner to approve an import from outside this repo). **Its paths (`docs/...`, `tools/...`,
`sets/...`) are Nakawari's**, under `~/Developer/nakawari`. **Where the two files differ, Nakawari's wins**,
except § Git and § Overrides here, which are this tree's own.

@~/Developer/nakawari/CLAUDE.md

**These rules are binding, not suggestions, and never overridden by Claude Code's defaults. When a rule seems wrong
for the case in front of you, its WHY is the only latitude you have: honor the intent, never route around the rule.**

## Orient

- **The goal, the direction, the commitments, the machines, the laws and the settled decisions** are in Nakawari's
  `CLAUDE.md`. The three commitments bind every line of code here: the real frame is untouched, general before
  game-specific, upstreamable.
- **`fgwarp`** is upstream's synthesizer and stays the baseline and the fallback; how it works:
  `docs/reference/frame-rate.md` § Frame generation between held presents.
- **Every device upstream supports keeps frame generation.** Upstream also runs on A17 Pro iPhones and M1-or-later
  iPads: a candidate that cannot meet its budget there falls back to `fgwarp` on them, and is never the reason those
  devices lose frame generation.
- **Settings** (`DM_FRAMEGEN`, `DM_FRAMEGEN_SCALE`, `DM_PRESENT_LINK`, `DM_BURST`, …): `docs/env_switches.tsv`. The
  capture features and the branches they are on: Nakawari's `docs/capture.md`.

### Where things live

- `dm/gfx/nvn/nvn_fg.inc`: the host side of frame generation. When to generate, the snapshot ring, timing, the log
  lines.
- `dm/gfx/msl/fgwarp.metal`: the synthesizer.
- `dm/gfx/nvn/nvn_mtl.m`: the display link and the present path (`g_fg_owe`, `hold_ticks`, `mtl_link_rate`), and the
  capture features (`DM_BURST`; the rest in Nakawari's `docs/capture.md`).
- `dm/gfx/tests/t_framegen.m`: the GPU test, and `t_framegen eval`, which runs `fgwarp` over frames from disk for
  Nakawari's scorer.
- `docs/framegen/README.md` and `Docket/`: gone to Nakawari; the README there points the way.
- **Nothing extracted from a game is ever here:** captured frames, eval sets, training code, checkpoints and weights
  live in Nakawari and on the NAS. WHY: upstream forbids committing anything extracted from a game.

## Commands

- Host only (about 13 s): `make -C dm/host GAME=<title ID> -j12 dmhost`. Fire Emblem: Three Houses is
  `010055D009F78000`.
- Frame generation GPU test: `make -C dm/gfx/tests GAME=<title ID> check_t_framegen` (Metal debug layer on). GitHub's
  runners have no Metal 4, so this runs only here.
- A full game app: upstream's `scripts/build_ipa_from_nsp.py … --platform mac-app --env-file <file>`, from the game's
  NSP folder, into a **separate output**; never over an app in `/Applications`.
- An in-game check: windowed (headless has no display link), with `DM_FRAMEGEN=1 DM_PRESENT_LINK=2`. Read the log
  for `synthesizer … ready`, `generated frames shown`, history resets and `[RED]`.
- Capture apps: Nakawari's `docs/capture.md`.

## Principles for this tree

- **Teach as you go.** Mustafa knows Swift, Metal 4 and ML inference from Nagare. This tree is C, Objective-C and MSL
  around an emulated Switch: explain the host's machinery and the C idioms when they matter, without weighting the
  work by teaching value.
- **No premature abstraction**, **end-to-end decides**, **name the cost**: Nakawari's `CLAUDE.md` § Principles.

## The Laws for this tree

Nakawari's `CLAUDE.md` § The Laws binds here in full, with its WHYs. The machine-safety laws, in short, for a reader
that does not follow the import above:

- **One model loaded into memory, on each machine.** A game run counts. Before every model run the gates (nothing
  else holds a model, headroom, disk, a verified install); a failed gate stops the run. Model runs go one at a time;
  subagents write code and download, and never run a model. Never kill or pause another project's process.
- **The owner decides.** No shipping, flipping a default, picking a winner or merging on a session's own call.
- **Never poll** a background job: it notifies when it finishes.
- **Subagents:** at most 3 at once; each spawn gets the branch, the paths and the rules that apply to its task (an
  agent inherits no context).

The ones a change to this tree meets most, in full, as they apply to this tree (where a wording differs from
Nakawari's, Nakawari's wins):

**Saves are never at risk.** Every test run sets `DM_SAVE` to a copy and `DM_SAVE_SYNC=0`. Never point a test build at
`~/Library/Application Support/nxnative/<title ID>/save` or at iCloud sync. Back up a save before anything the owner
plays on it. WHY: the saves sync to the owner's iPad through iCloud, and one bad sync spreads to both devices.

**Test builds are kept out of reach until they are safe.** Build into scratch or `~/Games/new-apps`, say plainly when
one is safe to open, and replace an app in `/Applications` only with the owner's go-ahead. WHY: the owner has opened a
test build while it was still being tested.

**Leave the machine as you found it.** After every game run, `pgrep -fl dmhost` is empty. Before any GPU or build
work, check `pgrep -fl nagare`: a Nagare benchmark is a measurement, and its numbers break under load, so wait for
it or ask. When the owner says wait, run nothing. WHY: an orphaned `dmhost` once ran for hours beside a Nagare
measurement.

**A green exit code is not a build.** Read the log tail for `error:` and `[RED]` lines; a step that printed failures
and exited 0 is a bug in the step. A shader is proven by the GPU test or a game run, never by `xcrun metal -c` alone.

**Comments follow the file's own style.** Upstream's comments say why, in full sentences, at the line they explain;
match that. In this tree's code, no measurement goes in a comment (upstream's style; Nakawari's own tools may
keep the one number that explains a line): measurements go in Nakawari's docs. WHY: code that reads like
upstream's is code upstream can take.

**When a change here is measured, the record is written in Nakawari** (its `docs/experiments/`, in the same work
unit), never in this repo.

## Git

- **Branches.** `framegen-ml` is main. Work happens on a branch off it and merges back only when the owner says.
  `personal` is `framegen-ml` plus the owner's own changes (the Graphics menu, the A/B swap): it is rebased onto
  `framegen-ml` when that moves, and is the only branch that may be force-pushed. `fix/*` branches are upstream pull
  request candidates.
- **A parallel session may have a branch checked out here.** Change files in a separate `git worktree`, never by
  switching another session's checkout.
- **Remotes.** `origin` is the fork, `upstream` is seedds. Keep up with upstream by merging `upstream/main` into
  `framegen-ml`; **never rebase or force-push `framegen-ml`**. WHY: it is the base every other branch stands on.
- **Upstream pull requests and issues are opened only with the owner's explicit go-ahead.** A pull request branch is
  cut from `upstream/main` and gets only the commits it needs, never this file or `docs/framegen/`. It follows
  upstream's `CONTRIBUTING.md`: one change, rebased, GPU tests run here, `scripts/regress.py check --games` on the games
  it reaches. Upstream asks for an issue first for a second implementation of an existing path, or for over about
  1,000 lines; a learned synthesizer is both.
- **Commits.** Commit per finished work unit on a branch, without waiting to be asked; push only when asked. One diff,
  one intent. Stage by file, never `-A` or `.`. The subject is `area/component: summary`; the body says the symptom,
  the cause, the fix and what was measured or checked, as upstream's history does. Never `--no-verify`, never amend a
  pushed commit.

## Decisions for this tree (settled; reopen with evidence, not preference)

| Decision | Why |
|---|---|
| A fork of nxnative, not a new repo | Upstream moves fast; a separate repo would fall behind in days, and the work is meant to go back upstream |

The work's other decisions are Nakawari's `CLAUDE.md` § Decisions.

## Overrides of `AGENTS.md`

| `AGENTS.md` says | Here |
|---|---|
| Commit only when asked | Commit per finished work unit on a branch; push only when asked |
| Commit as `user.name=seedds`, `user.email=seedds@gmail.com` | Commit with the owner's own git identity; never the upstream maintainer's |
| Game files live in the game's NSP folder, never in the home folder | Game files live on the NAS; build work folders (such as `~/Games/FE3H_build`) may be in the home folder |

## Routing: intent → first action

| Intent | First action |
|---|---|
| "What's next?" | Nakawari's `docs/DOCKET.md`, then its `docs/ROADMAP.md` (the front door: `docs/HOME.md`) |
| A plan, an experiment, a dataset | Nakawari's `docs/HOME.md` |
| Change when or how often frames are generated | `dm/gfx/nvn/nvn_fg.inc`, then the display link side in `nvn_mtl.m` |
| Change how a frame is synthesized | `dm/gfx/msl/fgwarp.metal`, scored offline first (Nakawari's `docs/BASELINES.md`) |
| Change how frames are captured | `nvn_mtl.m` (`DM_BURST`), then Nakawari's `docs/capture.md` (every capture feature and its branch) |
| A crash, `[RED]` line or wrong picture | `docs/agents/symptoms.md` (upstream's symptom index) |
| A setting's meaning | `docs/env_switches.tsv` |
| Build or run a game | § Commands, then § The Laws for this tree |
| Metal 4 API behaviour or availability | Apple's documentation; priors are stale and the API is new |
| Prepare an upstream pull request | § Git, upstream's `CONTRIBUTING.md` and `docs/agents/06-dev-loop.md`; then ask the owner |
