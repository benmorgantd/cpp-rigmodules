# A user space on a control whose module owns its space (proposal, extends D90, D91, D52)

**Status (2026-12-17):** the author asked to remove owned spaces; the author signed off [`remove-owned-spaces.md`](remove-owned-spaces.md) (D103) and the owned layer was removed: the base layer, the `layers` report and the pole's refusal of every own-module driver below are superseded (the pole may follow its IK control). The slot drivers of the pole and settings stand. **Earlier status:** phase 1 (the pole takes user drivers) built and committed 2026-12-16 on `unify-control-pipeline`, signed off with the rule that the pole refuses own-module drivers. The pole control has no rotate channels, so a driver that turns its frame turns the pole in the world, and only its position is held when drivers are made or switched. Phase 2 (settings) is signed off by the author (2026-12-16, section 15, nothing built yet): the settings control follows only what does not depend on the limb, as the pole does, with no node change. Following the limb's end or the `index_2` bind joint was dropped at the author's direction (2026-12-16): it needs three output splits behind the ik target. Phase 3 (the `layers` key of `getRigControlSpace`, with `rigmodules.query.ControlSpace.layers`) is built and committed 2026-12-16; the mayadev panel reads it since 2026-12-17 (editor step 6): the owned space as buttons, the user's drivers as sliders. A settings control with one driver is deliberately not in `layers`: it has no module space to switch, and a single driver's weight is rig data everywhere else (`getRigControlSpace` reports nothing for it), so the panel shows no Space section for it. Phase 4 (the inverse with the sidecar's weights and owned space) is done: the code came with phases 1 and 2 (`poleDelta`, `settingsDelta`) and phase 4 added the round-trip tests, so nothing in the node changed. Phase 5 (the docs pass for the branch, full suite before push) is open. The rest of this page is the original proposal. Everything about the code is from reading `RigTemplateValidation.cpp`, `TwoBoneIkSolve.cpp`, `TwoBoneIkModule.cpp`, `SlotOverrideSolve.h` and the decision entries, not from running a scene. Section 9 (the Rig Template Editor) rests on one scratch probe of mayadev's `build_graph`, nothing kept. Section 10 answers the author's question about pose solvers.

## 1. Animator-facing problem

The author's direction (2026-12-16): a control whose space a module owns must still be able to take the user's spaces. Today it cannot. The TwoBoneIk pole has a module-owned `space` (`Parent`, `Ik`), and its plug refuses a constraint (`allowsConstraint=false`) because the constraint node would replace the plug's input and so drop the `Ik` space, which the module computes. The settings control is refused the same way. An animator who wants the pole to follow a prop, or a rigger who wants the settings control to follow the chest, has no way to do it.

## 2. What exists

- A slot override (D90 phase 4a, D91): a module owns a `slotDrivers` array and applies `SlotOverrideSolve::apply` to a control's natural parent delta inside its own loop. With every weight 0 the control follows its natural parent. TwoBoneIk already has it on its FK lower and end controls.
- The pole's natural parent delta is computed in two places in the solve: `poleFollowsIk ? computeDeltaFromRest(rest[Ik], ikWorld) : poleParentDelta` (`TwoBoneIkModule.cpp:451` in `computeHandleSockets`, `TwoBoneIkSolve` near line 911 in `evaluate`). (Matching later stopped using a per-label delta: section 12.1, D27 amended.)
- The settings control is solved with `solveControlStep(local, rest, settingsDelta)` and feeds no joint: it only hosts channels and writes one socket.
- `resolveSlotControl` sends a control in `ModuleInterface::plugControls` to the plug path (`target: "module.plug"`), and the plug path refuses `allowsConstraint=false`. So the pole and settings are in neither path.

## 3. Proposal: two layers on one control

```
final parent delta = SlotOverrideSolve::apply(ownedNaturalDelta, drivers, weights)
```

- `ownedNaturalDelta` is what the module computes today: for the pole, the delta of its current `space` label; for the settings control, its parent delta.
- Every weight 0 returns `ownedNaturalDelta` unchanged, so a rig with no user driver behaves exactly as now.
- The owned `space` enum stays and stays keyable (D52). The user's drivers are the same `space_<label>` weight channels as any multi-driver control (D90). The two are different channels and do not share a name.
- The plug still refuses a constraint node. The user path is the slot path only, so a control never has two mechanisms.

This reuses the machinery that exists. The new part is that the base is the owned space, and that the control sits on a child plug.

## 4. The TwoBoneIk pole and settings

**Interface.** `plugControls` today means "takes a plug constraint, not a slot override". Split it: the IK handle and the IK root stay `plugControls`, and the pole and settings move to a new `ownedControls`: controls on a child plug that refuses a constraint node and takes a slot override. `resolveSlotControl` accepts them, so `targetControl: ["Left", "armPole"]` validates. The error for `target: "arm_00_L_MOD.pole"` changes from "its module owns its space" to the same text plus "use targetControl". Both names are existing selectors (D25), so mirror works as for any slot override.

**Solve.** Apply the drivers to the pole's `mPoleDelta` in `computeHandleSockets` and in `evaluate`, and to `mSettingsDelta`, in the same place the owned delta is chosen. `slotDrivers` already reaches `TwoBoneIkSolve` (`input.slotDrivers`). The pole's drivers must be applied before the pole's position is used to steer the knee, so a driver on the pole moves the knee.

**The cycle risk (the main technical question).** `ik`, `pole` and `settings` are written to one output array, `aHandleSocketMatrix`, which is what lets a foot hang from the handle and feed `ikTarget` (blind sockets, D52). If the pole's drivers affect that array, then every driver that depends on the handle (a foot on the `ik` socket) becomes a DG cycle at the attribute level, because Maya's cycle check is per attribute, not per array element. So:

- Move the pole and settings sockets to their own output array (`aOwnedSocketMatrix`), and let `slotDrivers` for those two slots affect that array and the joint sockets, but **not** the `ik` array. Socket names do not change. The golden snapshot's attribute list does.
- What a pole may follow, after that, is whatever does not depend on the limb's joints: the world, the root, the COG, the spine, the handle (already the `Ik` label), any module not downstream of the limb. A foot that reads the limb's `end` socket cannot drive the pole, because the end joint depends on the pole through the IK solve (not verified for each ReverseFoot socket: the candidate query answers it from Maya's graph at creation, as in D90 phase 3, and phase 0 should list which foot sockets pass). The original proposal's example of a pole that follows a foot is limited by this, and the page should say so to the animator.
- Settings drivers need the same array split. The settings socket feeds the anchored Ribbon's `settings` plug, so a loop through the ribbon is possible and the candidate query covers it.

**Cost.** One more compound read in `readEval` and one more `attributeAffects` set. A control with no drivers does no `apply` work (a weight of 0 is not evaluated). One `bench` is warranted when it is built, run only on the author's request.

## 5. Matching and the commands (D27)

Holding a control's world matrix across a change needs its total delta before and after. With two layers the total depends on both, so switching the owned `space` while a user weight is above 0 changes the natural delta under the blend.

- Built as: `setRigControlSpace` (owned) and `setRigConstraintWeights` (user) both match by evaluating the module before and after (`RigPoseScene::matchControlAround`, D27 amended), so there is no `spaceDelta` and no shared blend function, and the two cannot drift.
- `setRigControlSpace` on the pole writes the owned label and keeps the user weights. `setRigConstraintWeights` takes the control's name for a slot override, as now.
- **`getRigControlSpace`** reports one kind today. Add a `layers` list (`kind: "owned"` or `"drivers"`, each with its labels and `current` or `weights`) and keep the existing keys, which describe the owned layer for a pole (what they describe today). A panel that does not know `layers` still shows the pole's `Parent` and `Ik`. Additive, so mayadev's `rigpanel.py` does not break, but its panel does not show the user layer until it reads `layers`.

## 6. Inverse (D41)

`poseRigFromJointPose` rebuilds the pole's local from the IK solution and its natural delta (`TwoBoneIkSolve` near line 911). That delta becomes the post-driver delta, and the weights come from the sidecar, as they do for the FK slot overrides. The owned `space` still comes from the sidecar. A driver read from another module's socket is followed, and an own-module driver is not applicable here (the pole's own-module entries are its limb's, and the rule in D91 is that a lower slot may be followed: the pole follows the handle already as `Ik`).

## 7. Public names, and what breaks

Added: `ownedControls` on the interface (internal), `aOwnedSocketMatrix` on the TwoBoneIk node, the `layers` key of `getRigControlSpace`, and `space_<label>` channels on a pole or settings control that has user drivers. Nothing is renamed or removed. The pole's `space` enum, its channel name and values, every socket name, and every saved pose and animation are unchanged. A rig with no user driver is unchanged. A pose saved before a user driver existed loads onto a rig that has one (a missing channel is at rest, D34), which phase 0 confirms.

The golden snapshot for `TwoBoneIk` changes (a new attribute). mayadev call sites: none break. Run `mayadev-callsites` for `getRigControlSpace` before the commit that adds `layers`.

## 8. Failure modes

- **A user driver on the pole and the owned label on `Ik`.** The user blend applies on top of the handle's frame. At weight 1 on one driver the control follows only that driver, and the owned label has no effect until the weight comes down. The panel should say so ("space: Ik, overridden by Chest").
- **A rebuild drops user constraints** (D90, requirement 7). Unchanged here, but more visible: the pole is a control animators key. The constraint-setup file is still parked and is now the main gap (the author's step 3).
- **A mirrored pair** where a driver was added to one side. Unchanged from D90 phase 2 and still untested for a pose mirror.
- **Settings drivers move a control the anchored Ribbon reads.** Intended.

## 9. How clear the Rig Template Editor is (the author's #5)

Read from `rigtemplateeditor.py`, `templateinspector.py` and `core/rigtemplate/graph.py` in mayadev, plus one scratch run of `build_graph`. Nothing was changed there (propose only).

1. **A bug: a constraint with `targetControl` sits on the layout with an error.** `graph.py:291` turns the `[side, usage]` list into a string (`"['Center', 'j_01']"`), `split_ref` then reads that as a module name, and the graph reports `The target "['Center', 'j_01']" names no module.` Run on a one-module template, the pill went to `layout_00_M_MOD` and the problem count was 1. The constraint test for `targetControl` (`test_maya_rigtemplate_constraints.py:121`) only checks that the own-plug error is absent, so it passes. The fix is to resolve a control selector to its module (the editor needs the controls of each module to do it, which is the next point).
2. **The editor does not know which controls exist or which can take what.** `ref_choices` lists `module.plug` for every plug with a control, which includes the pole and settings that C++ then rejects, and the pole's rejection only appears as a validation error after the edit. The "Target control" field is a free `[side, usage]` entry (`JointSelector`): the animator-facing usage names (`armFK_01`) are typed from memory.
3. **Two fields for one idea.** "Target" (a plug) and "Target control" (a slot) are a rigging implementation detail. The tooltip says "setting one clears the other". A rigger asks "which control gets the space", and should pick one control from one list, with a note on what kind it is (plug, slot, owned), not choose a mechanism.
4. **The driver list offers sockets only** (`DriverList(socket_refs)`). D91's catalog names (`module.spine_00_M`: every control and bind joint) cannot be picked, only typed, so "any control can drive" is not visible in the UI. The own-module rule (a lower slot) is checked in C++ at validation, not in the editor.
5. **Weights and the one-driver rule are in a tooltip** ("with one driver its weight is rig data; with several, each is a keyable `space_<label>` channel"). Nothing on the form shows which case a constraint is in.
6. **Root cause:** the editor takes ports from a stopgap (`graph.CONTROLLESS_PLUGS`, `schema.port_names`) until the planned C++ schema command lands (memory note 2026-12-11; I did not re-check whether D100 finished it). What the editor needs from it, beyond ports, is per module type and args: each control (side, usage, kind: `plug`, `slot`, `owned`, `none`), each driver catalog name, and for a slot control which earlier entries it may follow. With that, items 1 to 4 become one control chooser, one driver chooser, and a validator that matches C++.

For the owned layer the editor should show the pole as one control with the note "module-owned space: Parent, Ik. Your drivers apply on top".

**Built 2026-12-17 (editor steps 3 and 4).** `getRigTemplateSchema -moduleType` also returns `controls` (side, usage, kind, plug, driver), `controlsComplete` and `drivers`, from `ModuleArgSchema::controlsFor` in `core/`, held to each module's plan by `checkControls` the way `checkInterface` holds the ports. A control's markup is scene-free, so `controls` is exact. A catalog name is not always: a control that drives a joint is named from the joint's name in the skeleton, so its `driver` is the name its usage gives (`driverFromJoint`), right when the joint follows the naming convention. An FkHierarchy lists only its root (`controlsComplete` false), and the editor lets the rigger type the rest. The editor has one control chooser (kind plug, slot or owned) and a driver list of catalog names. No decision changed.

**Built 2026-12-17 (editor steps 5 and 6, mayadev).** The constraint form says where the weights live, in one line under the Drivers heading, from the control's schema `kind` and the rows in the list: one driver on a plug or slot control is rig data, several are `space_<label>` channels, and an owned control keeps its module's space with each of the user's drivers as a `space_<label>` channel on top. Whether one driver on an owned control is a channel was not checked against a built rig (the owned note already said so); the line follows that note. The rig panel reads `layers`: the owned space's buttons, one slider per user driver (weights written through the control), a line such as "Space: Ik. Chest 1.00 overrides it.", and no Add or Remove Driver for it.

## 10. Pose solvers (the author's #6): yes, it is the same limit

- A `rigFixup` is one per **target child plug**, a stage in the per-plug chain (constraint, fixup; push out was removed in D102). `RigTemplateValidation.cpp` checks each solver target as `module.childPlug` with a control and an owning-module refusal ("does not take a fixup: its module owns its space"), the same shape as a constraint's plug path. An FkChain has one child plug (`start`), so only its first control can be corrected. A push out (a collision) has the same limit (lines 743 to 767).
- So this is the plug-versus-slot split again, for a different stage. The slot path exists only for constraints.
- **The way to it** is the one in section 3, widened: the module's per-slot input becomes a list of stages applied to the natural delta in the chain's order: user drivers, then fixup, then (later) push out. A fixup's stage needs one thing from outside the module, the solver's fixup matrix for that slot (`rigPoseSolver.fixupMatrices`), which the module applies with the same blend `rigFixup` uses. That would be a `slotFixups` input beside `slotDrivers`, a `targetControl` form for a solver target, and the same `ownedControls` rule for the pole.
- **The hard case is the common one.** A corrective on an FK chain's mid control is usually driven by the control above it, which is on the same module. The solver is a node outside the module and reads the module's catalog, so the module and the solver depend on each other through different elements of one attribute, and Maya's check is per attribute (the open question in `driver-catalog.md` section 7, item 2). A solver on a slot control with drivers from **another module** (the spine, the clavicle's module) has no such loop. The same-module case needs the catalog split into a pre-override and a final array, or the solve inside the module. Neither is in scope for this page.
- **Not verified:** whether a solver's *driver* may name a D91 catalog entry (the inspector's solver driver list offers sockets only, and the inverse reads a control driver at rest).

Recommendation: do not build the fixup stage in step 1. Build step 1 so the stage list is possible (one per-slot input compound that drivers and a later fixup can both be children of) and treat solver targets on slots as the next design, after the pole and settings are done.

## 11. Phases (one commit each, after sign-off)

0. **Probes** (scratch): the cycle on `aHandleSocketMatrix` with a pole driver that is a foot's socket, before and after the split; which foot sockets are legal pole drivers; a pole with `Ik` space and a driver, matched through a switch; a pose saved before loads.
1. **Interface:** `ownedControls`, `resolveSlotControl` accepts them, the error texts, the validator tests.
2. **TwoBoneIk:** the array split, drivers applied to the pole and settings in `evaluate` and `computeHandleSockets`, the contract test with a driver on, the golden snapshot.
3. **Commands:** dispatch on `allowsConstraint` for a control on a plug, shared matching function, `layers` in `getRigControlSpace`, `setRigControlSpace` keeping weights, tests including a switch with drivers active.
4. **Inverse** with the weights from the sidecar.
5. **Docs pass, the decision entry** (a D90 amendment and an Index row), and a `bench` only if the author asks.

### 11.1 Phase 0 so far (2026-12-16)

Signed off by the author 2026-12-16. Answers: the pole follows only what does not depend on the limb's joints (its usual choices are the spine start and the layout); settings follow the limb's end or the layout, or only the layout when nothing on the limb can be followed; `layers` is additive; the editor fixes go in mayadev on the same branch.

- **Probe 1, `isDirty` after moving the control: unusable.** On the `reverse_foot` rig, 39 of 45 output plugs still reported dirty after a `getAttr` on each (the ribbon's `controlOPM` and most non-socket outputs), so a clean-then-move comparison says nothing. Dropped.
- **Probe 2, a walk of Maya's dependency rules from a control: too coarse to answer the question.** It follows `getAffectedAttributes` and every connection out of any element, as Maya's cycle check does. From the pole, the settings control or the IK handle alike, it reaches the arm, the ribbon, the foot and the dummy, and never the layout. The cause is that every control of a module feeds one array (`controlMatrix`), which affects every output of the module, so each control is "upstream of" all of them at attribute level. That is a fact about today's nodes, and it does not show what a new `slotDrivers` entry for the pole would reach, since that depends on the `attributeAffects` the build declares. What it does show: **the layout is independent of the limb, and everything on the limb, the ribbon, the foot and the dummy is downstream of it.**
- **What that settles for the author's cases.** The spine start and the layout are not downstream of the limb, so a pole driver on either has no loop. The foot is downstream of the limb at attribute level (it reads the limb's `end` as well as `ik`), so it cannot drive the pole, as section 4 says.
- **The array split in section 4 may not be needed.** I proposed moving the pole and settings sockets out of `aHandleSocketMatrix` so a module that reads only `ik` could still drive the pole. The foot reads `ik` **and** `end`, and `end` is downstream of the pole through the IK solve, so the split would not make the foot a legal pole driver. Nothing else in the repo reads only `ik`. So the split only helps a module a template hangs from the handle alone, and no such module exists. Recommendation: **drop the split** and let the pole's drivers affect the handle array. It stays an option if a module that reads only the handle appears. This removes one node change and the golden-snapshot change from phase 2.
- **A real consequence of answer 2: settings following the limb's own end.** The settings control feeds no joint, so it can be solved after the joints, from the module's own blended end world. But D91's catalog holds controls only, and a socket entry resolves through `outputSocketMatrix`, which D91 forbids on the target's own module (the inverse reads a limb FK entry as no motion). Following the limb's end therefore needs one new rule: **a slot that feeds no joint (settings) may take the module's own blended joint worlds as drivers, applied after the solve.** The pole cannot, since it feeds the solve. This has to be signed off: it is a narrow exception to D91's lower-slot rule, and the inverse needs the joints' world for it (it has them).
- **Not probed:** the pole switch with a user driver active (needs the slot override on the pole, phase 2), and a pose saved before a user driver loading onto a rig that has one (D34 says a missing channel is at rest; I will confirm it with the FK slot override that exists).

## 12. Tests

A pole with one driver at weights 0, 0.5 and 1 against hand-worked world matrices; the owned `Ik` switch with a driver active holding the world matrix; a foot's `ik` socket as a legal driver, and its `end`-dependent socket refused with the loop in the message; a settings control driven, with the Ribbon following; `ModuleContract` with drivers on; the inverse round trip with `space` and weights; mirror; the golden snapshot; a rig built before loads.

## 12.1 Can the modules be simpler? Parents in, local math (investigation 2026-12-16)

The author's question: pass parents into the modules and compute in local space, so no module computes world-space deltas. Read from `solveControlStep`, `solveFkChain`, `RigConstraintNode::computeDelta`, `ConstraintBlend`, `matchControlToNewDelta`, `ControlSpaceScene::setControlSpace` and the TwoBoneIk compute. Nothing built or measured.

**What the code does today.** A control's frame is `OPM = rest * D`, where `D = parentRest^-1 * parentWorld` is the parent's motion since rest, and `world = local * OPM`. The delta exists so a control at rest has an identity local, and so the constraint types can take part of a driver's motion (`computeDelta` already works on `childRest * delta`, the control's would-be frame, not on the delta alone). There are 37 `computeDeltaFromRest` calls over 15 files, and about 300 mentions of a delta in `cpp/`.

**Finding 1: "local" gives the same numbers, so it is a representation change, not a design change.** Store `R = childRest * parentRest^-1` once at build. Then `OPM = R * parentWorld`, which is `rest * D` exactly. The constraint types are unchanged (they use the would-be frame `R * driverWorld`-style candidates the same way). What it removes: a `rest.inverse()` per control per evaluation (`computeDeltaFromRest`; the code comments the last control's inverse is skipped for that reason), the `parentRest` inputs, and the `driverRest` outputs a constraint needs for its offsets. What it does not remove: the layering. The pole's `Parent`/`Ik` choice, the user blend, a fixup and a push out still have to be applied in an order inside the module, whatever form the matrices take. It touches the 15 files, the golden snapshots and the attribute lists, and needs a `bench` (author's request) to know the gain. Worth doing for cost, not for this problem.

**Finding 2 (the biggest, and cheap): match by evaluating, not by computing the new space's delta.** `matchControlToNewDelta` is `L' = L * OPM * D_new^-1 * D_old * OPM^-1`, which is `L * OPM_old * OPM_new^-1`. It needs `D_new`, so every module with an owned space registers `spaceDelta`, and the layered pole needs a `naturalParentDelta` and a shared blend as well (section 5). But the module already outputs `controlOPM[slot]`. So a switch can be: read `controlOPM` (old), write the new weights or label and `doIt` (the command already calls `doIt`, `ControlSpaceScene.cpp:162`), read `controlOPM` again (Maya evaluates the module), write `L' = L * OPM_old * OPM_new^-1`. No per-module delta function, no second copy of the blend, nothing to keep in step with `compute`. It removes `spaceDelta`, the planned `naturalParentDelta`, and `matchToWeights`'s own blend call (`ConstraintBlend` stays for `compute` and the inverse). Costs: the command makes two modifiers, so undo has to unwind both (the add-driver command already does the equivalent by hand); a locked or keyed channel is the same case as now; a module whose `controlOPM[slot]` depends on that control's own local would be wrong (none does: the OPM is the frame before the local). Not verified in Maya.

**Finding 3: the layering cost comes from two mechanisms, not from deltas.** A constraint on a plug is a node outside the module that splices the plug's input. A constraint on any other control is a slot override inside it. They share `ConstraintBlend`, but the validator, the commands, the template (`target` vs `targetControl`), the editor (two fields) and `allowsConstraint`/`plugControls`/`ownedControls` all branch on which one it is, and a fixup or push out would need a third and fourth copy for slots. `control-constraints.md` question 2 recommended keeping both "until the slot path is built and tested". It is built and tested. **Unify:** every control, plug or not, takes its drivers (and later fixup and push out) through the one per-slot pipeline inside its module, `apply(natural parent, drivers, weights, ...)`. Then:
- The plug path's node, its rewiring of the plug's `parentStructure` source and its dispatch go. `rigConstraint` as a node type could go with them.
- `target` (plug) and `targetControl` become one key, and the editor needs one chooser. The pole and settings stop being a special case: owned or not, a control's natural parent is whatever the module computes.
- Dependencies stay conservative and correct: a plug's input already affects every output of its module, and `slotDrivers` would too. A module still may not drive its own plug.
- Costs: every module's loop calls the pipeline for every control (small, and it is one call per control, not a per-feature block); the existing plug constraints change shape (no backward compatibility for now, D90); the inverse already follows slot drivers, so it needs the plug-path controls moved over; `bench` for the extra branch per control.

**Finding 4: one node per control (a matrix network) would make every control uniform, but not at this cost.** If each control were its own small node taking `parentWorld`, the FK chain's cycle problem and the `dependentSockets` question disappear, and Maya's own graph would do the loop check. It also multiplies the node count (a module is one node today by design, and the 30 fps target for 20 rigs in D36 depends on that), and the IK, Ribbon and foot solves need all their controls in one node anyway. Not recommended without a measured bench, and the other three findings get most of the gain.

**Recommendation, in order:** (a) finding 2 first. It shrinks step 1 itself (the pole's matching needs no `spaceDelta` for a layered space) and deletes code. (b) Finding 3 as its own design, after step 1 lands, since step 1 is the test of the pipeline on the hardest controls. (c) Finding 1 as a separate, mechanical change with one `bench`. (d) Finding 4 not pursued.

**Effect on this page's phases.** Phase 3 becomes smaller: no shared natural-delta function, `layers` and the command dispatch only. Phases 1, 2 and 4 are unchanged.

## 13. Open questions

1. ~~The pole follows only what does not depend on the limb's joints?~~ Answered 2026-12-16 (author): yes. Its usual choices are the spine start and the layout.
2. ~~Does the settings control take drivers, or only the pole?~~ Answered 2026-12-16 (author): the pole and settings both. Settings is a channel host, so a driver there moves where the animator finds the limb's switch.
3. ~~`layers` additive or reshaped?~~ Answered 2026-12-16 (author): additive.
4. ~~Editor fixes in mayadev?~~ Answered 2026-12-16 (author): yes, in the same branch as the RigModules work.
5. ~~Drop the array split, and let settings take the limb's own blended joint worlds as drivers after the solve?~~ Answered 2026-12-16 (author): approved both. **Corrected in section 14: the split is needed for settings, so these two answers conflict.**

## 14. Phase 1 as written against the code (2026-12-16, after match by evaluating landed)

Read from `RigTemplateValidation.cpp`, `SlotOverrideScene.cpp`, `ControlSpaceScene.cpp`, `TwoBoneIkSolve.cpp` and `TwoBoneIkModule.cpp`. Nothing built.

**Findings that change the plan**

1. **The settings split is back.** Settings after the solve needs the end joint's blended world, which depends on `ikTarget`. A foot hangs from the handle array (`aHandleSocketMatrix`) and feeds `ikTarget`. A settings element in that array that depends on the target makes the array depend on the target, and Maya checks per attribute, so foot, target, array, foot is a cycle. Section 11.1's "drop the split" holds for the pole (it feeds the solve and never reads the joints) and fails for settings. So settings leave the handle array for their own, and the pole stays in it. This is phase 2, not phase 1.
2. **Today a pole driver would not be seen.** `initializeSlotOverride` in `TwoBoneIkModule.cpp:688` makes `slotDrivers` affect the joint, socket and match outputs but not `aHandleSocketMatrix`, which carries the pole socket. Phase 1 adds it to the list.
3. **Four places refuse the pole today, and all four change.** `resolveSlotControl` (the `plugControls` error), `SlotOverrideScene::findSlotTarget` (`hasChildPlug`), `createSlot` ("already has drivers or a space attribute", which the pole's `space` enum trips), and `ControlSpaceScene::setControlSpace`/`getControlSpace`, which test the slot path before the module-owned one, so a driven pole would switch its user weights instead of `Parent`/`Ik`.
4. **The pole's delta is built three times** (`TwoBoneIkSolve::evaluate`, `computeHandleSockets`, the inverse at `TwoBoneIkModule.cpp:880`). One helper, `TwoBoneIkSolve::poleDelta(eval, mIkWorld)`, returns the owned natural delta (Parent or Ik) with the drivers applied. All three call it, so the inverse follows the drivers with the sidecar's weights the way the FK slots do, and this folds phase 4's pole part into phase 1.

**Phase 1: the pole, end to end (one commit)**

- **Interface.** `ModuleInterface::ownedControls` (new, `{Pole}` for TwoBoneIk). `plugControls` stays `{Ik, Pole, Settings, IkStart}` for the plug path, and `resolveSlotControl` checks `ownedControls` before the `plugControls` error. The error for `target: "arm_00_L_MOD.pole"` keeps its text and adds "use targetControl".
- **Own-module drivers on an owned control are refused** with "the pole has its Ik space for the handle". Without it the rule `driverSlot < targetSlot` would let the pole follow the FK controls, which are limb controls and not what you asked for. This is a rule I am adding: say if you want the FK controls allowed.
- **Scene.** `ModuleDescriptor::ownedControls` (a list of slots, set from the interface constant in `ModuleRegistry.cpp`). `findSlotTarget` accepts a control whose module lists its slot, so a child plug alone no longer rules it out. `createSlot` allows the `space` enum on an owned control. The weight channels are `space_<label>`, so they do not collide with `space`.
- **Compute.** The helper above, and `aHandleSocketMatrix` added to the `initializeSlotOverride` outputs. No new attribute, so the TwoBoneIk golden snapshot does not change.
- **Commands.** `ControlSpaceScene` checks for a module-owned `space` enum first, so `setRigControlSpace` on the pole always switches `Parent`/`Ik`, and the user weights stay on `setRigConstraintWeights`. `getRigControlSpace` still reports the owned layer. The `layers` key is phase 3.
- **Tests.** Validator: the pole as `targetControl` accepted, `target: "...pole"` refused with the new text, an own-module driver refused. Module: one driver at weights 0, 0.5 and 1 against hand-worked worlds; `Ik` switch with a driver active keeps the world matrix; `Parent` switch likewise; undo; a foot socket as a driver refused as a module loop; `ModuleContract` with a driver on; inverse round trip with weights; mirror; a pose saved without the channel loads onto a rig with one.
- **Not in it:** settings (phase 2), `layers` and the mayadev panel (phase 3), the template editor (its own phase), docs and the decision entry (phase 5), `bench` (only if you ask).

**Public names:** added `ModuleInterface::ownedControls` and `ModuleDescriptor::ownedControls` (internal), `space_<label>` channels on a driven pole. Nothing renamed, no saved pose or animation changes. mayadev: no call site breaks.

## 15. Phase 2: the settings control takes user drivers (proposal 2026-12-16, revised after the author's answer, not signed off)

**Author's answer (2026-12-16):** the settings control follows nothing in the limb module. If it could follow the bind joint at `index_2` cheaply it would, otherwise that is dropped.

**It cannot be done cheaply, so it is dropped.** The bind joint at `index_2` is the blended end joint, which depends on `ikTarget`. A settings control that follows it has its socket, its `aControlOPM` element and its driver catalog entry behind the target, and none of the three is target-dependent today (`declareAffects` in `TwoBoneIkModule.cpp:211` to `215` lists the target for `aJointOPM` and `aOutputSocketMatrix` only). That is three output splits, a new rule beside D91's lower-slot rule, and an unprobed loop risk through `aControlMatrix`. A cheaper stand-in (the blend of the FK end control and the IK handle, which skips the target) is not the bind joint and differs from it with a foot's roll, so it is not proposed either. Section 14's finding 1 (the settings socket must leave the handle array) therefore no longer applies: nothing in phase 2 reads the solve's result.

**Read:** `TwoBoneIkSolve.cpp` (`poleDelta` 116, `evaluate` 124 to 240, `makeInterface` 336 to 361), `TwoBoneIkModule.cpp` (`declareAffects` 208, `computeMatch` 290 to 349, `readEval` 352, `computeHandleSockets` 442, `initialize` 689), `SlotOverrideSolve.h`, `RigModule.h:593` (`initializeSlotOverride`), `RigTemplateValidation.cpp:629` to `659`, `twoboneik_basic.json`, D90 and D91. **Not read:** `RigPoseScene::matchControlAround`, `ControlSpaceScene`, and what the Ribbon does with the settings plug's matrix (only `RibbonModule.cpp:1366` and `1522` to `1532`). Nothing was built or run.

### 15.1 What the settings control is today

- **Slot and plug.** `TwoBoneIkSlot::Settings`, slot 5 (inferred from Upper 0, IkStart 6, Count 7 and the `ik` socket at element 3). It has a child plug `settings` that follows `start` (`makeInterface` 348). `readEval` 371 reads its parent motion into `mSettingsDelta`.
- **Delta and step.** `solveControlStep(local, rest, mSettingsDelta)` in `evaluate` 162 and `computeHandleSockets` 453. It feeds no joint. The inverse passes `mSettingsDelta` as `parentDelta[Settings]` (`TwoBoneIkModule.cpp:312`) and writes no local for it (331).
- **What reads it.** `aControlOPM[5]`, its driver catalog entry, and `aHandleSocketMatrix[5]` (the `settings` socket, with the handle and the pole; `isHandleSocket`, `TwoBoneIkSolve.h:195`). It is a blind socket of `ikTarget` (`makeInterface` 353).
- **Channels.** `ikFkBlend`, `stretch`, `soft` (`TwoBoneIkModule.cpp:579` to `583`) and, through the anchored Ribbon's `settings` plug, the Ribbon's channels (`RibbonModule.cpp:1522` to `1532`). Whether the Ribbon reads the socket's matrix is not verified.
- **Transforms** are locked and hidden (`TwoBoneIkModule.cpp:645`), so nothing can be held on it when a driver changes: it moves with its drivers.
- **Refusals today.** It is in `plugControls` only (`makeInterface` 342; `ownedControls` holds the pole, 344).

### 15.2 Design: the pole's pattern, no node change

- **Solve.** A helper `TwoBoneIkSolve::settingsDelta(eval)` returns `SlotOverrideSolve::apply(eval.slotDrivers, TwoBoneIkSlot::Settings, eval.mRest[Settings], eval.mSettingsDelta)`. `evaluate` 162, `computeHandleSockets` 453 and the inverse's `parentDelta[Settings]` (312) call it, as `poleDelta` is called for the pole. With no driver for the slot `apply` returns `mSettingsDelta`, so a rig with none is unchanged.
- **Interface.** `ownedControls = { Pole, Settings }`. `plugControls` keeps Settings for the plug path. A plug `target: "...settings"` errors with "use targetControl", as for the pole. `findSlotTarget` and `createSlot` already accept an owned slot (phase 1, `SlotOverrideScene.cpp:61` to `92`, `176`, `258`).
- **`attributeAffects`: none to add.** `initializeSlotOverride` (`TwoBoneIkModule.cpp:689`) already makes every `slotDrivers` child affect `aControlOPM`, `aJointOPM`, `aOutputSocketMatrix`, `aHandleSocketMatrix`, the match outputs and the catalog (`RigModule.h:606`). `slotDrivers` is an input and none of those outputs is an input of the solve, so it does not feed back into it. The settings socket stays in `aHandleSocketMatrix`.
- **Legal drivers.** What does not depend on the limb: the layout, the spine, the clavicle, any module upstream of the limb. Because `slotDrivers` affects the handle array, a module that reads it (the foot) or a module on the limb's joints (a Ribbon) is a loop, and the candidate query and the template check report it as they do for the pole.
- **Refused: every control and socket of the limb's own module.** `RigTemplateValidation.cpp:641` refuses an own-module control for an owned control, but its text names the pole's `Ik` space. It needs a reason per owned control. Proposed: a reason string in `ModuleInterface` beside `ownedControls`. Text for settings: "the settings control follows nothing in its limb module. Follow a control of another module". Own-module sockets (`index_2`, `end`, `ik`) hit the existing "a control can follow a control of its own module, not its socket" branch at 647, which the owned-control branch must come before so the same message shows.

### 15.3 Match, inverse, mirror, poses, goldens

- **Match by evaluating** (`RigPoseScene::matchControlAround`, not read) reads `controlOPM[slot]` before and after a change (section 12.1, finding 2), and `aControlOPM` stays the source, so it needs no change. The control's transforms are locked, so there is nothing to hold: a weight change moves it.
- **Space commands.** The settings control has no owned `space` enum, so its owned layer is empty and `setRigControlSpace` goes to the slot path. `layers` (phase 3) lists the drivers layer only.
- **Inverse (D41).** The settings control has no local to match, and `evaluate` is the forward solve the inverse calls, so it follows the drivers with the sidecar's weights. A driver at weight 0 changes nothing. Not run.
- **Mirror.** `space_<label>` channels are `mirrorCopy` as for any slot override. Not run for this control.
- **Poses and animation.** A rig with no driver on it has no new channel, so saved poses and animation load as before. A pose saved before a driver was added loads onto a rig that has one (missing channel at rest, D34; confirmed for the pole in phase 1, not for settings).
- **Goldens: none change.** They hold socket names, child plug names and control channels (`twoboneik_basic.json:9` and `10`), and none holds `handleSocketMatrix` or `slotDrivers`.

### 15.4 Cost

No new output and no new read. `SlotOverrideSolve::read` already runs in `readEval` (366), and `computeHandleSockets` calls `readEval`. The new work is one `apply` per settings evaluation, which returns early with no driver for the slot. No benchmark was run, and one is offered only if you ask.

### 15.5 Tests

In the style of `TwoBoneIkPoleDrivers` (`test_constraints.py:1149`):
- one driver on the settings control at weights 0, 0.5 and 1 against hand-worked worlds, with the driver from the module upstream of the limb (twoboneik_mirror's right arm does not depend on the left);
- the Ribbon still hosts its channels with the settings control driven;
- undo and redo, a pose saved without the channel loads, the inverse round trip with weights, mirror copy of the weights;
- validator: `settings` as `targetControl` accepted, `target: "...settings"` refused with "use targetControl", an own-module control refused with the new text, an own-module socket refused, a foot or Ribbon driver refused as a module loop;
- `ModuleContract` with a driver on the settings control.

### 15.6 Public names

Added: `ownedControls` gains Settings and a per-control reason (both internal), and `space_<label>` channels on a settings control that has user drivers. Nothing renamed or removed, and the `settings` plug, socket and channel names are unchanged. mayadev: no call site breaks.

### 15.7 Failure modes

- The settings control moves when a driver's weight changes, since nothing is held on a locked control.
- A rebuild drops user constraints (D90), unchanged.
- If the Ribbon reads the settings socket's matrix, a driver that reads the Ribbon is a loop. The candidate query reports it.

### 15.8 Questions for the author

1. ~~A reason string per owned control in `ModuleInterface`?~~ Answered 2026-12-16 (author): yes.
2. ~~Accept that a locked, hidden settings control is not held when a driver changes?~~ Answered 2026-12-16 (author): yes.

Phase 2 is signed off as written. Its decision entry (a D90 amendment and an Index change) lands in the commit that builds it, as `design/CLAUDE.md` says.
