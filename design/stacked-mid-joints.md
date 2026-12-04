# Two bind joints at an anchored Ribbon's mid anchor: design

**Status:** built (D92). The author's direction on 2026-12-03: two joints at the elbow that a channel can round, `bendSoftness` kept, the mid control on the bisector. It amends D80 and `limb-split.md` section 3.

## 1. Why

An anchored ribbon through a limb has one bind joint on the elbow. Measured on ronin and solomon (a 40 degree elbow bend, 2026-12-03): the joints on the upper arm stay at 0, the ones on the forearm turn 40, and the elbow joint turns 20, the bisector. That is the intended design (`limb-split.md` section 2), and it is a soft corner whenever the neighbours are far from the elbow. Solomon hides it with 4 joints a bone. A game skeleton cannot spend them (ronin has 3 a bone).

Two plain ribbons per limb give the hard corner with two joints at the elbow, but they lose what the anchored form was made for (D80): `bendSoftness`, the single settings control, the mid control, one node per limb. And `bendRoundness` does nothing on a ribbon that runs straight down one bone.

The skeleton for it already exists on ronin: `armRibbon_02` and `armRibbon_03`, both at the elbow, the first with the upper arm's orientation and the second with the forearm's.

## 2. The rule

An anchored ribbon's `joints` hold, root to tip:

- the first joint on the start anchor and the last on the end anchor, as now;
- **one or two joints at the mid anchor.**

**Finding them, with no new key.** A bind joint is at the mid when its rest is within the bind tolerance of the mid anchor's rest (the check that exists now, `kBindTolerance` times the limb's length). The build counts them:

| At the mid | Result |
|---|---|
| 0 | error, as now |
| 1 | the single corner joint, as now |
| 2 | the pair, if they are neighbours in `joints` and neither is the first or last joint |
| 3 or more, or a pair with a joint between | error, naming the joints |

**Telling them apart is list order.** The first is the upper side's (the curve arrives at the corner), the second the lower side's (the curve leaves it). A pair listed the wrong way round fails the orientation check: each joint's X axis must run down the bone on its own side, within the existing axis limit (the first against the chord from the joint before it, the second against the chord to the joint after it). The error names both joints and says which bone each should follow. This is `ControlPlacement::checkChain`, which now rejects a joint on top of another, so it takes the pair as a case and measures each side separately.

The pair needs no template key, and a one-joint template builds as before.

## 3. How the pair is placed

Both joints sit at the corner knot of the detail curve, so the closest-point parameter in `buildSetupImpl` gives them the same `u`, and `bindFrame` reads the same tangent for both. They need a side:

- `Setup` gets a side per bind joint: -1 for the first of a pair (the curve arriving), +1 for the second (leaving), 0 for every other joint, which uses the curve as now.
- `bindFrame` takes the side. At a corner knot of a split spline (`softenCorners` already holds an arriving tangent `mIn` and a leaving one `m` per knot, and `splitFrameAt` already evaluates one side of a knot for the fk roll), a nonzero side reads that side's tangent and carried normal instead of the centred difference across the knot.
- The twist at the pair: `twistIn` and `twistOut` already differ at a corner (the anchor's roll measured on each side), so the arriving joint takes `twistIn` and the leaving one `twistOut`.

**What softness does.** Both joints lie at one point, so the corner is all orientation:

| `bendSoftness` | First joint | Second joint |
|---|---|---|
| 0 | the upper bone's orientation | the lower bone's orientation |
| between | the two tangents blended | likewise |
| 1 | the smooth tangent | the same smooth tangent |

At 1 the pair is today's single elbow joint twice, each at half the bend, so nothing the rest rig has now is lost. No position rounds, since the joints do not move apart. If the author later wants the corner to round in position, it needs the joints to have room, which a game skeleton does not give.

## 4. The mid control

The mid control (`<base>IK_02`) stays where it is, with the name it has. It takes a new live frame: the **bisector** of the corner's arriving and leaving tangents, so it turns half the bend.

This changes behaviour that exists. Today `evaluateInteriorControls` builds its frame with `frameMatrix` at the corner knot, which reads the arriving (upper) side: measured, `shoulderRibbonIK_02` turns 0.01 degrees on ronin and 1.4 on solomon for a 40 degree elbow bend (the first and third controls: 0.7 and 40). That applies to a ribbon with one joint at the mid too. At `bendSoftness` 1 the two tangents are one tangent, so a smooth ribbon does not change.

The rest frame is unchanged: `buildAnchoredSetup` builds the controls' rests from the anchors' curve, not from the bind joints, so `derived-controls.md` section on a control's rest basis interpolating from the bracketing bind joints does not apply here and the coincident pair does not matter to it.

## 5. What else it touches

- **Stretch (D88).** `stretchedPlacement` takes each joint's rest arc. A pair has two equal arcs (a zero-length segment between them), and `ribbon-stretch.md` guards only the whole length. The two stay together at any stretch, and the new test holds it.
- **Sockets (D78).** The bind sockets are `bind_<n>`, with `n` counting both joints of a pair, so the sockets after the pair shift by one against a one-joint ribbon. A ribbon with one joint at the mid keeps its numbers.
- **Inverse.** The ribbon's inverse restores exact tweakers from the bind joints. I have not read it against a pair yet, and the build will have to confirm the suite's inverse cases.
- **Export.** No decision says whether the second elbow joint is exported or skinned. It follows the joint's own `export` and `skin` markup, as every joint does.
- **mayadev.** A search of mayadev for `bendSoftness`, `anchorJoints`, `armRibbon`, `legRibbon` and `RibbonIK` found nothing, so there is nothing to list or propose there.

## 6. Public names

None renamed. `bendSoftness` keeps its name and meaning. The mid control's frame changes (section 4), which a saved pose or animation of `<base>IK_02` would read differently. No rigs need to survive (D56).

## 7. Tests

At push (`tests/CLAUDE.md`):

- Core: a pair at softness 0, 0.5 and 1 keeps the upper joint on the upper bone and the lower on the lower at 0, and both on the smooth tangent at 1; the bind-chain check accepts a pair and rejects a reversed pair, a split pair and three joints; the arc table has no division by a zero-length segment.
- Maya (`ModuleContract` and pose cases): an anchored ribbon with a pair builds, bends 40 degrees with the pair at 0 and 40, stays together under stretch, mirrors, takes the twist ramp, and a one-joint ribbon's results do not change (the existing golden). The mid control's bisector case, at softness 0 and 1.
- A fixture: ronin's 6-joint limb, a template with `anchorJoints` and `joints` of 6.

## 8. Docs

`docs/modules.md` anchored form (the `joints` row, the table of controls, and the corner text), `design/limb-split.md` section 3 (the row "One bind joint exactly at the mid anchor"), and the rows in `design/README.md` and `design/decisions.md`.

## 9. Open after the build

Built 2026-12-03. The core and Maya tests pass (full suite 2080 passed, 15 skipped).

- Not tested: the bisector for a mid control at a bend near 180 degrees, where the two tangents oppose. The existing "shortest rotation" for the frames through the corner (`limb-split.md` section 3) is the model, and a test should hold a bend past a quarter turn.
- Done: the inverse (section 5). The `AnchoredPairContract` round trip passes.
- Not run: ronin's own scene.
- `bench`, only if the author asks: the pair adds no node and no control, and the solve does one more bind frame per limb.
