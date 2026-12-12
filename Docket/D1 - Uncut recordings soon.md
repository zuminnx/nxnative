# D1 - Uncut recordings soon

Opened by the owner, 2026-12-12.

**What:** recordings of ordinary play, kept without anyone choosing what to keep, stored lossless (FFV1), checked and
in Nakawari's catalog. Bursts alone are not enough.

**Why it is necessary:**
- Bursts are kept because someone pressed a button. Only an unselected sample shows what ordinary play looks like,
  and only it may become an eval set of ordinary play (Nakawari `docs/plans/2026-12-11-replay-buffer.md`).
- The transitions set (cuts, loads, fades, menus) comes mostly from uncut play, because nobody presses capture at a
  loading screen ([plan](../docs/framegen/plans/cuts-and-transitions.md), step 1).
- The student's training needs breadth well beyond today's 171 bursts (Nakawari `docs/training-data.md`, How much
  is enough).

**Where it stands, 2026-12-12:**
- **Built, not merged:** `DM_RECORD` in sessions the player starts and stops, on `framegen/dm-record` (3 commits).
  `check_t_record` passed 73 of 73, `measured` on the M5 Max, per its commit. One FE3H recording exists (7,056 frames).
- **Why sessions alone do not get us there:** raw 1080p at 60 fps is about 1.3 TB an hour, about 10 minutes of the
  Mac's free space, and FFV1 is too slow to encode live beside the game (5 to 6 cores) (`derived`, Nakawari
  `docs/plans/2026-12-11-recording.md`). A player-toggled session is also a selected one.
- **Planned, not built:** the ring in memory with a hidden random timer (Mac M1 to M5, PC P1 to P7), and the quality
  gate shared by both machines (`2026-12-11-replay-buffer.md`).
- **Waiting on the owner:** that plan's open decisions: the clip length and the timer's mean (30 s and 5 min
  proposed), keeping toggled sessions, how hidden the timer is, PC memory, and Mac phase 2.

**Recommendation:** build the Mac's ring first, not the PC's as the plan orders it. `DM_RECORD` already does the copy
and the writer on the Mac, so the ring reuses tested code, and the Mac is where the games are played today.

**Done when:** at least one game has timer clips from real play, encoded to FFV1, checked bit for bit against the raw
frames, and listed in `sets/catalog.tsv` with their trigger.
