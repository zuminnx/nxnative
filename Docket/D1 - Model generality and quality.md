# D1 - Model generality and quality

Opened by the owner, 2026-12-12.

**What:** a learned model that is general, working on any game's pictures and not fitted to the games it was
trained on, and whose generated frames match real ones on the hard kinds of picture. The training data has to teach
what played frames never show, or show without labels.

**Why it is necessary:**
- Frame generation sees only pictures, so a model fitted to a few games' look is fitted to the wrong thing. A fix
  only counts as general once a second game's frames agree (CLAUDE.md, Fix the weakness, not the game).
- The hard frames decide the win rule, and they are where everything fails today. On eval set v1, `fgwarp`'s
  hardest failures are scrolling rows of text and camera cuts, and every one of the 29 interpolators tried is worse
  than `fgwarp` on the hard frames of at least one scene (`measured`, M5 Max;
  [2b](../docs/framegen/experiments/2026-12-10-2b-fgwarp-baseline.md),
  [3](../docs/framegen/experiments/2026-12-11-3-candidates.md)).

**The data it needs, beyond captured frames,** in the order recommended on 2026-12-12:
1. **The transitions set:** cuts, loads, fades and menus, kept and labelled instead of dropped by the loader.
   Planned: [cuts and transitions](../docs/framegen/plans/cuts-and-transitions.md).
2. **Synthetic UI over real frames:** our own text, lists, HUD frames and translucent panels composited over
   gameplay, so every pixel has an exact UI mask and exact motion. It uses Game2World's method, not its data, whose
   licence is unknown.
3. **Training-only signals from the host:** depth, and the scene before the UI is drawn, captured beside the
   presented frame. They serve as labels only, never as the model's inputs, so they leave commitment 2 intact.
4. **True ground truth for 240 Hz:** today's quarter-phase examples span 66.7 ms where the real job spans 16.7 ms
   (`derived`). Sources: native 120 fps games, games whose logic follows elapsed time run uncapped, and public
   high-rate video such as X4K1000FPS, after a licence check.
5. **A synthetic scene generator:** look-alike rows scrolling, small figures under a turning camera, particles and
   transparency, rendered with exact motion at any frame rate.
6. **The owner's verdicts from the 240 Hz screen:** to choose the metric that predicts what a player notices.
   Standard metrics correlate 0.60 to 0.67 with human scores on BVI-VFI (`reported`, FlyVQA).

**Where it stands, 2026-12-12:** item 1 is planned, and nothing has run. Items 2 to 6 are not started.

**Waiting on the owner:**
- May shipped weights be trained on game frames? If not, items 2 and 5, with public data under a clear licence, are
  the only route to weights that could go upstream.
- Is work on nxnative's host side, done only to make training labels (item 3), acceptable?

**Done when:** a student trained with this data passes the win rule against `fgwarp` on every game's eval set,
including on a game it never trained on, and each item above is either used or dropped on a measurement recorded in
`docs/framegen/experiments/`.
