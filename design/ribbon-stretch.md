# Ribbon `stretch`: a blendable non-stretching ribbon

Status: design signed off by the author (2026-12-01), decision D88. Steps 1 and 2 of section 8 built 2026-12-01 (not yet run in Maya). Where the build differs: the channel is `ribbonStretch` (the anchored form's host control already has a `stretch`), the arc table is sampled per segment in its own table, the overshoot is a shift along the end tangent, and `restArcLength` was dropped. The amendment in D88 has the reasons. Below, `stretch` means that channel. The open questions of the first draft were answered the same day (section 9).

## 1. Animator-facing problem

A ribbon always stretches. Its bind joints keep their share of the control polyline, so pulling the ends apart spreads every joint evenly and the volume layer squashes the cross-section to match. That is right for a tail or a squash-and-stretch spine, and wrong for a spine, neck or arm that should keep its bone lengths, as an ik spline without stretch does. The animator wants one float, `stretch`, 0 to 1: 1 is today's behaviour, 0 keeps the joints at their rest spacing along the live curve, and values between blend.

## 2. Does something existing cover it?

- `volumePreserve` changes the scale, not the spacing.
- A `TwoBoneIk` already has its own stretch. An anchored ribbon on a limb rides it, and with `stretch` 0 the ribbon's joints no longer follow the pull. Arms often have stretch off, so this is the expected result (author, 2026-12-01).
- Nothing else sets joint spacing. `design/ribbon.md` section 15 ("Arc length") already named an arc-length table as the fix for uneven spacing.

## 3. What the code does today (read 2026-12-01)

- `Setup::bindU[i]` is a bind joint's share of the rest control polyline, set at build. `evaluate` writes `bindOPM[i] = bindOffset[i] * bindFrame(detail, bindU[i])` (`core/RibbonMath.cpp`, the last loop). The spline's parameter runs through the controls' `knotU` shares, so `u` is not an arc length.
- `bindOffset[i]` is the joint's rest in the detail curve's frame at `bindU[i]`. It is what makes the rest pose exact.
- `Detail::lengthRatio` is the sum of the control chords over `restLength`, clamped to 0.25 to 4. `crossScaleAt` raises it to `-0.5 * volumePreserve * w(u)`.
- `buildFrameTable` already walks the spline at `FrameSamples` (32) uniform steps in `u` and evaluates the position at each. A cumulative chord length at those samples is one more column.
- The spline extrapolates past its ends (design/ribbon.md section 14, "Layers"), so a joint asked for a parameter beyond 1 lands on the end tangent's line.

## 4. Proposal

### 4.1 The channel

`stretch`, a float 0 to 1 on the same control as the other channels (the first control of a plain ribbon, the host control of an anchored one, D75's and D80's rule). Default 1, which is today's behaviour, so an existing rig, saved pose or animation is unchanged. At rest every value gives the same pose.

It is appended as `RibbonChannel::Stretch`, index 16, `Count` 17. The channel list is append-only. Both the plain and the anchored form have it (`BendSoftness` stays the anchored form's only). It is `mirrorCopy`.

### 4.2 Setup, at build

`Setup::bindRestArc[i]`: the arc length along the rest detail curve from `u = 0` to `bindU[i]`, read from the arc column of the same frame table the evaluation uses. The rest curve is built the way `buildSetup` builds `bindOffset` already, so no new rest geometry is needed. `Setup::restArcLength` is the table's total (the volume term does not use it, section 4.4).

### 4.3 Evaluation

When `stretch == 1` nothing changes and the arc work is skipped.

Otherwise, on the live detail curve before the sine, twist and scale layers:

1. Extend the frame table with a cumulative arc length per sample (chord lengths between the positions it already evaluates).
2. For each bind joint, invert the table at `bindRestArc[i]` to `uFixed[i]` (piecewise linear between samples; beyond the last sample the distance runs on along the end tangent, so the joint overshoots, section 9).
3. `uEff[i] = uFixed[i] + stretch * (bindU[i] - uFixed[i])`, used wherever `bindU[i]` is used for that joint: the frame, the twist blend, the sine's envelope and the volume weight `w(u)`.

Blending in `u` keeps the order of the joints and is continuous in `stretch`. At 1 it is `bindU` and at 0 it is the rest arc spacing. The arc table does not include the sine, so a sine does not change joint spacing.

**Rest stays exact.** At rest the live curve is the rest curve, so inverting the table at `bindRestArc[i]` gives `bindU[i]` back. Table, rest arc and inverse come from one routine, so the round trip is exact up to float error, and `bindOffset[i]` still applies.

### 4.4 Volume

With the joints no longer spread by the ratio, the cross-section must follow what the spacing does: `lambdaEff = 1 + stretch * (lengthRatio - 1)` replaces `lengthRatio` in `crossScaleAt`. At 0 the cross-section does not squash. The clamp to 0.25 to 4 stays on `lengthRatio`.

### 4.5 Overshoot

When the live curve is shorter than rest, the joints that no longer fit continue past the end along the end tangent, as an ik spline does (author's answer). No clamp, no pile-up, no pop. The end control no longer coincides with the last joint then. That is the behaviour.

## 5. Interface

| Name | Where | Notes |
|---|---|---|
| `stretch` channel | the channel control: first control (plain), host control (anchored) | 0 to 1, default 1, `mirrorCopy`, keyable, index 16 |
| `RibbonChannel::Stretch` | `RibbonSolve.h`, `RigAttr::Stretch` in `core/Constants.h` | `Count` becomes 17 |
| `Params::stretch` | `core/RibbonMath.h` | default 1.0 |
| `Setup::bindRestArc[]`, `restArcLength` | `core/RibbonMath.h` | build data, stored with the node's other setup |

No control, socket, child plug or moduleArgs key is added or renamed.

## 6. Inverse

At the default 1 the inverse is unchanged. Below 1 the joints sit at `uEff`, so the inverse must read `stretch` from the sidecar, else the rest value 1, and pass it in `Params`, the way it passes the other channels (`ModuleInverseInput::channels`, in `RibbonChannel` order, so the new slot comes with the enum). A pose saved with `stretch` below 1 restores its joints to that spacing only when the channel is in the sidecar. Not checked yet: whether the sweep fits the ik controls from joint positions in a way that assumes `bindU`. Step 5 of section 8 starts there.

## 7. Failure modes and the maintenance surface

- A chord under about 1e-4 already falls back to the rest frame (design/ribbon.md section 9, Q-e). The arc table's total is guarded the same way, and a zero-length table makes `uFixed` equal to `bindU`.
- A low `FrameSamples` under-reads arc length on a tight bend. 32 uniform samples are fine for a smooth Hermite curve and a bound on error is part of the test (section 8). A sharp anchored corner (`cornerSoftness` 0) may need more samples, and the test decides whether `FrameSamples` rises.
- Cost: one more column in a table already built, up to 64 inverse look-ups (a forward walk, since `bindRestArc` is increasing), and 0 when `stretch == 1`. The perf scene keys only transforms, so `key_ribbons` must key `stretch` below 1, or the bench will flatter a branch on the value (section 15 of `ribbon.md`).
- Added surface: one channel, one `Params` field, two `Setup` fields.

## 8. Build plan (one commit each, after the author says go)

1. **Core:** `Params::stretch`, the arc column in the frame table, `bindRestArc` and `restArcLength` in `buildSetup` and `buildAnchoredSetup`, the `uEff` mapping, `lambdaEff`. Core tests: a closed-form circular arc (spacing within a stated bound), `stretch` 1 reproduces today's output bit for bit, `stretch` 0 keeps spacing under a pull and a bend, overshoot on a squash, rest exact at every value, monotonic joints across the blend.
2. **Plugin:** `RibbonChannel::Stretch`, `RigAttr::Stretch`, `channelSpecs()`, the node attribute and its `attributeAffects` to the outputs, `hostChannels` for the anchored form, the build of the setup data. `moduleVersion` decision as for D75 (no bump if loading an older node is unchanged).
3. **Golden and contract:** the golden snapshot grows by one channel, `ModuleContract` and the mirror tests check it.
4. **Perf rig:** key `stretch` below 1 in `key_ribbons`, one `bench` run (author's rule for evaluation cost).
5. **Inverse:** read `stretch` from the sidecar, pass it through, a round-trip test at 0 and 0.5.
6. **Docs:** `docs/modules.md` Ribbon (the channel and its overshoot), `docs/source-map.md` if a file is added, the golden, the D88 entry's consequences.

## 9. Answers (author, 2026-12-01)

1. **Compression: overshoot** along the end tangent, as an ik spline does.
2. **Anchored limb ribbons:** the channel is there too. With stretch off on an arm, the wrist joint not reaching the handle is the expected result.
3. **Default 1**, today's behaviour.

## 10. Impact on saved data

- Saved poses and animation: a new channel with default 1. Older files load unchanged. Mirroring copies it.
- Exports: joint spacing changes only when a rig animates `stretch` below 1. A game skeleton with a fixed bone length (the reason for the channel) gets it.
- mayadev: the channel list is read by position in the pose and mirror tables. `mayadev-callsites` must run on `RibbonChannel` and the 15 or 16 channel names before the build step (not run yet).
