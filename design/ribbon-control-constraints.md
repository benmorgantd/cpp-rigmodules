# Ribbon control constraints: drivers on the fk controls (ik controls not built)

**Status:** Design A (fk mode) decided and built 2026-12-08 (author: "let's just allow the special driver for fk mode to keep it simple"), not yet verified in a GUI Maya. **Design B (ik mode, sections 5, 9 and the ik parts of 10 to 12) is not built and not planned** (author: "don't do the work to make ik controls be targets"); it is kept as the reasoning if it is asked for. The author also asked that every bind joint be a valid constraint driver: that audit is `BindJointDrivers` in `tests/maya/commands/test_constraints.py`. Extends D90 (weights per driver, slot overrides) and D91 (the driver catalog). Prompted by the author's notes: a template constraint `spineFk_01_M_CON` with `targetControl: ["Center", "spineFK_01"]` is refused with "the control is on 'spine_00_M_MOD', which does not take drivers on a control (FkChain, FkHierarchy and TwoBoneIk do)".

## 1. Animator-facing problem

A control on a Ribbon (a spine, a neck, a tail) cannot have a space. A mid-spine control that should follow the chest, a prop or a socket from another module cannot, and "keep the middle control in the middle" cannot be written. Every other module that has controls with no child plug already takes drivers (FkChain, FkHierarchy, TwoBoneIk's mid and end).

**Rule the author set (2026-12-08):** a ribbon in fk mode (`fkStyle` true) takes drivers on its **fk controls only**. A ribbon in ik mode (`fkStyle` false) takes drivers on its **ik controls only**. Never both, and never the tweakers.

## 1a. What was built (2026-12-08)

- **Core:** `RibbonMath::FkParentHook` (a pointer on `Input`, null by default so an unconstrained ribbon computes what it did). `evaluateEndControls` asks it for the offset parent matrix of each fk control after the first and tells it each fk world as it is solved. It is the section 3 hook, named for what it hooks.
- **Maya layer:** `RibbonSolve` implements it (`FkSlotHook`) over `SlotOverrideSolve::apply`, converting between the rest solve space and the world motions the drivers carry (`natural^W = rest^-1 * naturalOPM^S * startDelta`, and back with `startDelta^-1`). `evaluate` and `evaluateEnds` take the drivers; `compute`, `computeBlindSockets` and the ribbon inverse pass them. The anchored form takes none.
- **Eligibility, with no new attribute:** fk controls after the first. `ModuleInterface::slotChainFirst` (the first fk control's index) in the validator, and `slotChainFirst(oModule)` in `SlotOverrideScene`, which reads `fkControlCount` and the slot count. A control before it is refused with a message naming the rule, `FK_00` is pointed at `module.start`, and an own-module driver has to be an fk control before the target. A ribbon in ik mode takes none.
- **Public surface:** the `slotDrivers` array on `ribbonModule`. No name changed.

## 2. What exists

- **The override mechanism (D90, built for FkChain, FkHierarchy, TwoBoneIk):** a `slotDrivers` compound array on the module, one element per driver (`slot`, `type`, `matrix`, `rest`, `label`, `weight`). `SlotOverrideSolve::apply(drivers, slot, controlRest, naturalParentDelta)` blends the drivers with `ConstraintBlend` and returns the new parent delta, or the natural one when no weight is left. The module's own loop calls it where it computes the control's natural parent. `SlotOverrideScene` makes the constraint on a built rig, and `targetControl: [side, usage]` makes it from a template.
- **The catalog (D91):** every module publishes `driverName`, `driverWorld`, `driverRest`. The Ribbon already publishes one entry per control in slot order: the ik controls, the tweakers, then the fk controls. A same-module driver is resolved inside the compute, so it makes no DG loop.
- **The Ribbon's compute** (`RibbonMath::evaluateEndControls`, `evaluateInteriorControls`, run through `RibbonSolve::evaluate`):
  1. fk mode: the fk chain is composed, `fkOPM[k] = fkRest[k] * fkRest[k-1]^-1 * fkWorld[k-1]` (the chain's natural parent, the same shape as an FkChain). The base curve passes through the fk worlds. Every ik control, the ends too, then rides that curve at its own parameter: `controlOPM[j] = ikOffset[j] * frame(curve, knotU[j], roll)`.
  2. ik mode: the ends take `startOPM` and `endOPM` from the plugs, the base curve is built from the two, and the interior ik controls ride it: `controlOPM[j] = ikOffset[j] * controlFrame(...)`.
  3. The detail curve is built from every ik control's world (`local * controlOPM`), and the tweakers and bind joints ride that.
  4. `RibbonSolve` multiplies every OPM by the start plug's parent motion `mStartDelta` at the end. The solve runs in the space that motion carries it out of.

So the fk chain is a plain chain with a natural parent delta, and an interior ik control is a **frame on a curve** with no parent transform at all. These are the two designs.

## 3. The shared hook

`RibbonMath` is Maya-free and `SlotOverrideSolve` is not, so the core cannot call it. `RibbonMath::Input` gains one optional pointer, `const SlotHook* hook`, an interface with one function: `Mat4 parentDelta(int slot, const Mat4& rest, const Mat4& natural) const`. The Maya layer implements it over `SlotOverrideSolve::apply`. A null hook (no override made) skips everything, so an unconstrained ribbon computes what it does today and the node's `compute()` allocates nothing new.

The core works in the solve space and the drivers' motions are world motions. The hook takes a driver's motion into the solve space the way the end follow does (`world * mStartDelta.inverse()`, `RibbonSolve.cpp` `makeInput`), and the result is multiplied by `mStartDelta` with everything else. A test with a start delta that is not the identity holds this.

The override attributes (`slotDrivers`) go on the Ribbon node through the same shared initializer the other three modules use, with `attributeAffects` to every output. That is the conservative rule. A narrower dependency is only added where a real loop shows up, as the foot did for the TwoBoneIk handle.

## 4. Design A: fk mode, the fk controls

**Eligible:** fk controls `FK_01` to `FK_<n-1>`. `FK_00` is carried by the `start` plug (the whole ribbon rides it), so it is a plug target and the validator points a `targetControl` on it to `module.start`, as it does for an FkChain's first control.

**Math, the same as an FkChain** (`solveFkChain`):

```
natural_k   = fkRest[k-1]^-1 * fkWorld[k-1]
fkOPM[k]    = fkRest[k] * hook(slot, fkRest[k], natural_k)
```

Everything after the chain is unchanged: the base curve goes through the overridden fk worlds, the ik controls ride it, the detail curve and the tweakers follow. A driver on `FK_01` therefore moves the whole ribbon from that point out, as a driver on an FkChain control moves the controls below it.

**Same-module drivers:** an fk control may follow an **earlier fk control** of its module (a control follows a parent, never a child, author 2026-12-02), through the catalog and the lower-slot rule of D91. It may not follow an ik control (the ik controls ride the fk curve, so that is a loop), a tweaker, or a later fk control.

**Inverse:** the same as FkChain: `poseRigFromJointPose` hands the per-frame driver motions to the ribbon's fk step, and a driver that is another module's socket is followed.

This part is a small, mechanical copy of what FkHierarchy and FkChain do. Its only new piece is the hook reaching into `RibbonMath`.

## 5. Design B: ik mode, the interior ik controls

An interior ik control has no parent to override, so the design has to say what its "natural parent delta" is. It is the **motion of its frame since rest**:

```
natural_j  = controlRest[j]^-1 * controlOPM_j        (the frame the curve gives it)
controlOPM_j' = controlRest[j] * hook(slot, controlRest[j], natural_j)
```

With no driver this is the identity: `controlRest[j] * controlRest[j]^-1 * controlOPM_j = controlOPM_j`. With a driver, the type math splits it as it does anywhere (`Point` takes the driver's translation and the curve's rotation, `Orient` the reverse, `Parent` all of the driver). The control's own `local` (what the animator keys) sits on top as before, and the detail curve is built from the overridden worlds, so the bind joints follow.

**Eligible:** the interior ik controls, `IK_01` to `IK_<n-2>`.
- `IK_00` is the `start` plug's control and the last ik control is the `end` plug's, so both are plug targets. A ribbon with no `end` plug connected (self-contained) is open question 1.
- The tweakers are not eligible: they are the residual layer on the final bind frames, and the inverse relies on them being free.

**Same-module drivers:** the interior controls may follow the **two end ik controls** (their worlds come from the plugs and their locals, so nothing in the module feeds them) and **another interior ik control** (interior controls do not depend on each other, only on the base curve). This is the author's spine case: a middle control that shares its neighbours' space is an ik control driven by the two around it (`driver-catalog.md` section 3). A loop between two interior controls is refused by the same small per-module graph as the FkChain's. They may not follow a tweaker.

**The natural frame still matters.** A `Point` override with the two ends at weight 0.5 each puts the control at the straight-line midpoint of the ends' motion, keeping the curve's rotation. It leaves the curve, which is what "stays in the middle" asks for. A `Parent` override with an external socket makes the control ignore the curve completely.

**Inverse:** the ribbon inverse (`RibbonModule.cpp`, the joint-pose solve) has to start from `controlOPM_j'` and not from the curve frame. Phase 0 reads it to see whether it solves each ik local directly or iterates, since that decides the cost.

## 6. Why the mode rule

- **ik controls in fk mode** take their frame from the fk base curve, so a driver on one fights the curve, and an animator has two places that move the same thing. The fk chain is where the constraint belongs.
- **fk controls in ik mode** do not exist.
- **Both in one mode** would put two spaces on one ribbon, with an order of application nobody sees from the rig.

The validator refuses the wrong one with a message that names the right set: "`spineIK_01` is on a ribbon with `fkStyle`: its frame follows the fk chain, so constrain `spineFK_01`" and the reverse.

## 7. Template, commands, validator

- **Template:** `targetControl: ["Center", "spineFK_01"]` as built. No new key. A mirror swaps the side as it does for any control.
- **Commands:** `createRigConstraint`, `addRigConstraintDriver`, `setRigConstraintWeights` and `getRigConstraintCandidates` already work on any slot-override module, so none changes. The candidate list for a ribbon control names the modes' rules above.
- **`ModuleInterface`:** `takesSlotDrivers` is true for the Ribbon, and a new field names the eligible control indices (`slotControls`). Empty means the current rule, so FkChain, FkHierarchy and TwoBoneIk are untouched. The Ribbon fills it from `fkStyle` and the counts: the fk controls from 1, or the interior ik controls.
- **The error in the author's notes goes away** for fk controls, and a driver that is `spine_00_M_MOD.end`-like from another module works as everywhere else.

## 8. Names, public surface and what breaks

Added only: `slotDrivers` on the Ribbon node, the `SlotHook` in the core, the `slotControls` interface field. No control, channel, plug or socket is renamed, and a saved pose or animation is unaffected. Ribbons built before gain the empty array. The golden snapshot gains the attribute, which is a docs change in `modules.md`. mayadev is unaffected (every call it makes already takes these controls through the same commands).

## 9. Failure modes

- **A `Parent` override on `FK_01`** stops the controls below it following the controls above. This is as on an FkChain.
- **A driver that hangs from the ribbon** (a hand socket under the spine's end) is a module loop and is refused by the existing candidate check, with the path.
- **Twist and Swing** use the control's rest X. An ik control's rest X is the curve's tangent, which is the bone axis in ik mode, so they work. An override on a control whose rest X is not along the chain is not offered a meaningful twist.
- **An ik override and the twist ramp:** the ramp turns the natural frame about its tangent. With `Point` the rotation comes from the natural frame, ramp included. With `Parent` or `Orient` the driver's rotation replaces it and the ramp no longer turns that control.
- **Stretch and the end sockets:** the first and last sockets move by the bind-joint shift, which depends on the interior controls. An interior override changes it, so those two sockets are not blind to it. The `attributeAffects` rule in section 3 already covers this.

## 10. Phases (one commit each, after sign-off)

0. **Read and probe, no source change:**
   - which control each plug moves in each mode (is `FK_00`, `IK_00` and the last ik control a plug control in the interface);
   - how the ribbon inverse solves an ik local;
   - whether the end plug can host a constraint when the ribbon is self-contained.
1. **The hook and fk mode** (design A): `SlotHook`, the `slotDrivers` array on the node, `slotControls`, the validator, same-module drivers, the inverse. Tests below.
2. **ik mode** (design B): the interior override, the same-module graph with the end controls, the inverse.
3. **Docs pass**, the decision entry (a D90/D91 amendment and a new entry), and one `bench` of a ribbon rig with overrides (the Ribbon is the heaviest `compute()`; with no override the path is a null-pointer check).

## 11. Tests

- **Core:** with the hook off, `RibbonMath` output is bit-identical to today (the goldens hold). A hook that returns `natural` is a no-op in both modes. In fk mode a `Parent` driver at weight 1 puts `FK_k` at `fkRest[k] * driverMotion` and the controls after it follow. In ik mode the same driver puts `IK_j` at `controlRest[j] * driverMotion` and the detail curve passes through it. `Point` and `Orient` split as the closed form says. A start delta that is not the identity (the ribbon's parent moved) gives the same relative result.
- **Maya:** a `ModuleContract` run with an override on (fk and ik); a template with `targetControl` on `FK_01` builds and the rig evaluates with no DG cycle; the same on `IK_01`; the wrong-mode controls and the tweakers are refused with the messages above; a driver from the ribbon's own child is refused; mirror; the inverse round trip for a pose with an override on; the weights and the match on a switch hold the world matrix.
- **Not testable without a viewport:** how the bent curve looks when a mid control is pinned. A GUI check.

## 12. Open questions

1. **A self-contained ribbon's end control** (no `end` plug connected): is it a slot target in ik mode, or does the `end` plug host its constraint? The rule "start and end plugs both connected or neither" may refuse a constraint-fed `end` plug. Phase 0 reads it. Proposal: the plug hosts it, so the end is never a slot.
2. **Should an ik control be able to follow a tweaker or a bind joint of its own ribbon?** Proposed no (the tweakers depend on the detail curve, so it is a loop). The catalog already refuses it.
3. **`FK_00` and `IK_00`:** a driver on them is the `start` plug's constraint, which carries the whole ribbon. Confirm that is what a `targetControl` on either should do, with the message pointing at `module.start`.
4. **Narrowing the dependency** (which sockets an override does not reach) is left for when a real loop appears. Confirm that deferral.

## 13. Maintenance added

One optional hook in the core, one interface field, one attribute array on a node that has none, one more module on the shared slot-override path. Every new module still declares its eligible controls (`cpp/CLAUDE.md`, the gate).
