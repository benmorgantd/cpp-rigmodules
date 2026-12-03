# Control constraints: implementation investigation (extends control-constraints.md)

**Status:** investigation 2026-12-02, revised the same day with the author's answers. All design questions are answered (section 12). Branch `control-constraints-investigation`. Nothing built. Not signed off: the author has not yet approved the phases to start, and the phase 0 probes have not run. Source read: `Constraints.cpp`, `ConstraintCmds.cpp`, `RigJsonStructs.h`, `RigModule.cpp` (`solveControlStep`), `ControlSpaceScene.cpp`, the `Human.json` constraints, mayadev's `rigpanel.py`, and the decision log. Not run in Maya. This page adds the author's 2026-12-02 requirements to [`control-constraints.md`](control-constraints.md) and says what it takes to build them. Where the two disagree, this page is the newer.

## 1. Requirements and answers (author, 2026-12-02)

1. Any control can take a constraint (the original proposal).
2. **Tools exist at the end** to create constraints: a command, a `rigmodules` function, and a panel action.
3. **A constraint is extendable after the template build**: drivers can be added, and the last one removed.
4. **A weight per driver**, given at creation (a 3 joint twist setup: 0.2, 0.5, 1.0 of the twist up the forearm). The weights are a list of floats beside the list of driver strings. The panel switches and blends them.
5. **Parent socket and child plug are not constraint words**: a constraint has a driver and a target.
6. **No backward compatibility for now.** Saved rigs, poses and animation made before this need no path forward, so nothing here keeps an old behaviour alive.
7. **The template is the rigger's static file.** The rig never writes constraints into it. Template constraints and user-made ("temporary") constraints are different things. Saving a constraint setup to a file to re-make it on other compatible rigs is a **new file type, parked for another day**.

## 2. Vocabulary

| Pair | Belongs to | Meaning |
|---|---|---|
| **parent socket** / **child plug** | module hierarchy (`parentStructure`) | A socket is a module output, a plug is a module input that follows one. They place a module in the rig. |
| **driver** / **target** | constraint | The **driver** is what is followed: a world matrix and its rest. The **target** is the control that follows. |

Confirmed 2026-12-02: the array of strings on the node is the drivers' human-readable names, as the enum labels are today. Today the two vocabularies leak into each other in four places:

- A constraint's target is written `module.childPlug` (`RigConstraintData::target`).
- `createConstraint` rewires the plug: it takes the plug's `parentStructure` source onto its own `parentMatrix` input and puts its own output on the plug.
- A driver is written `module.socket` and resolved with the hierarchy's `isParentSocketId` and `lookupParentSocket`.
- Error messages say "child plug" where they mean the target control.

The slot override (original page, section 4) removes the first two for slot targets by construction: the target is a control slot and nothing is spliced. The rule for new code: the constraint API says **target** and **driver**, a driver reference is a string that resolves to a world matrix and a rest, and the resolver is the one place that knows it is a socket. Sockets and plugs appear only in `parentStructure`, `matrixParentStructure` and the cycle graph. The existing `target: "module.childPlug"` stays valid, and a new `targetControl` addresses a control by `[side, usage]`. Nothing is renamed.

## 3. What already exists that this builds on

- `rigConstraint` holds a growable array `aDrivers` (matrix, rest, label), and `activeDriver` is an int on purpose (`Constraints.cpp:199`). **The node needs no change to hold more drivers.**
- `computeDelta(type, childRest, parentDelta, driverDelta, weight)` already blends between the natural parent and one driver below weight 1, as world matrices through `MathUtils::blendMatrices`, so the pivot moves on a straight line (`Constraints.cpp:102`). The twist example is this call with weights 0.2, 0.5 and 1.0 today, one constraint per twist control through `constraintWeight`. Blending several drivers is a second use of the same function.
- `matchControlToNewDelta(control, oldDelta, newDelta)` keeps a control in place across any change of delta, whatever produced it.
- `rigpanel.py` (mayadev) has `SpaceState`, `find_control_space` and `set_space(label, key)`, which keys the previous frame, switches, and keys the current frame in one undo chunk.

## 4. Weights per driver (requirement 4)

### 4.1 The data

- `aDrivers` gains `driverWeight` (double, 0 to 1) beside the matrix, rest and label. The node's single `constraintWeight` (D63) is **removed**: a driver's weight does its job, because the remainder goes to the natural parent (4.2). A twist control with one driver at 0.2 is `weight=[0.2]`. There is no old behaviour to keep (requirement 6).
- **Where the weight is stored depends on whether it is animation:**
  - A constraint with **one driver** is rig-builder data, like the twist example. Its weight stays on the node, not keyable, so it is not a channel, as D63 intended.
  - A constraint with **two or more drivers** is a space the animator switches and blends. Each driver gets a keyable 0 to 1 channel on the control, **named by its label** (`space_<label>`, author's choice), wired to the node's `driverWeight`. These are the animator's channels (D34: a rest of 0, `mirrorCopy`).
- **The `space` enum and `activeDriver` go (author, 2026-12-02).** The constraint is a list of floats, as Maya's own parent constraint shows its targets, and the **panel** is how an animator switches spaces. A selector beside the weights would be two answers to one question, and an enum cannot say "half of x and half of y". This also removes the enum-edit risk the original page raised.
- The panel reads the weights and says **"Current Driver: x"** when x is 1.0 and the rest 0, and **"Current Drivers: x (0.5) y (0.5)"** otherwise. That text is a UI reading of the floats, not stored.
- **No weight requirement:** a constraint may have one driver at 0.5, or two at 0.25 and 0.25. The natural parent takes the remainder (4.2), so no weight is ever required to be 1.0.

### 4.2 The rule (confirmed)

For each driver i with weight w_i:

- **Every weight 0: the control follows its natural parent.**
- **Any weight above 0:** each driver's constrained result is computed with `computeDelta` (the type math, full weight), and the results are blended as world matrices in driver order with running normalised weights (`t = w_i / sum of w so far`). The result is independent of the order beyond rounding.
- **Sum below 1:** the remainder (`1 - sum`) goes to the natural parent. **Sum above 1:** the weights are normalised to sum to 1, and the natural parent gets nothing.

The panel's switch to driver x sets x to 1.0 and the others to 0, holding the world matrix. The blend sliders set any weights.

### 4.3 What a driver is (author, 2026-12-02)

A driver is **any control's transform, or any exposed parent socket on a module** (the sockets that sit on bind joints, for one). This is a central point of the feature, so the driver reference is a string with two forms, resolved in one place:

- `module.socket`, as today.
- A control selector, `[side, usage]` as the joints and `targetControl` use (D25), resolved to the control's transform. Its world is the control's `worldMatrix` (every control has `inheritsTransform` off, so that is its local on its offset parent matrix, which its module computes) and its rest is `RigTraversal::getControlRestWorld`.

What this adds to the work:

- **The cycle graph has two kinds of driver node.** A socket is a module output. A control is read through its module too, so it depends on what its module computes up to that control (for an FkChain, the controls above it). The conservative default is "every input of its module", narrowed per module by the same declaration as `dependentSockets`. A control of the **target's own module** can be a driver only where the declaration allows it: a mid-chain control following an upstream control of its own chain.
- **A driver on a joint** that is not a socket is not in scope: a joint is a module output, so a module that wants it followed exposes a socket there. Phase 0 checks how the joints are driven so this holds.
- `getRigConstraintCandidates` lists both kinds, and the panel's create tool takes a selection of controls directly.
- Reading a control's `worldMatrix` brings the control's own channels into the driver's evaluation (an animator moving the driver moves the target, which is the intent). It is not a cycle unless the control is downstream of the target, which the graph checks.

### 4.4 What it costs

- The node reads only drivers with a weight above 0, so the cost is one `computeDelta` per active driver. Drivers at 0 are never read.
- The DG connections to every driver exist whatever the weights are, so **the cycle check treats every driver as live**. A weight of 0 does not make a loop legal.
- `blendMatrices` blends rotation by its own rule (`Utilities.cpp:169`). Two opposing rotations (a 180 degree difference) make slerp pick a path, and a switch has to hold the world matrix across it. This is a test that can force a different rule.
- `matchSwitchSpace` is replaced by `matchToWeights(constraint, newWeights)`. It builds the new delta through the same blend function the node's `compute` uses, a pure function shared by both, so the two cannot drift.
- D41 (the inverse): the sidecar stores `space` today. It stores the weights instead, and the inverse solves with them. A blend of two drivers is under-determined from one world matrix, so the weights must come from the sidecar.

### 4.5 Channel names and keys

A label becomes a channel name, so labels must be valid attribute names and unique on the control (checked at creation and at add driver, with the error naming the bad label). A label is not renamed after creation, since a rename would rename a keyed channel. Switching a space is **several keys at once** (x to 1, the others to 0): the panel keys the previous frame and the current frame as `set_space` does, with stepped tangents on those keys so a switch cuts instead of sliding through a blend. Removing a driver is allowed for the **last driver only** (author), so no remaining channel's name or order changes.

## 5. Extending after the build (requirement 3)

Template constraints and user constraints are the same node. The only difference is where they came from: the template builds the first, and commands make the second. **Both can be extended** by the commands below. A rebuild from the template makes the rig as the rigger defined it and drops everything a user added (requirement 7). Nothing is written back.

| Command | Does |
|---|---|
| `createRigConstraint` (widened) | A constraint on a plug's control, or on any eligible control (slot override, original page section 4). Takes `driver=[...]`, `label=[...]`, `weight=[...]`, `type`. |
| `addRigConstraintDriver` | Appends a driver to the target's constraint: one array element, one label, and (if it makes the constraint multi-driver) the control's weight channels. Existing channels do not change. |
| `removeRigConstraintDriver` | Removes the last driver. |
| `setRigConstraintWeights` | Writes the weights, holding the control's world matrix through `matchToWeights`. `-key` as `setRigControlSpace` has it. |
| `getRigConstraintCandidates` | Read-only: the drivers legal for a target (the cycle check). |

`setRigConstraintSpace` is replaced by `setRigConstraintWeights`, and `setRigControlSpace` keeps working for module-owned spaces (the TwoBoneIk pole). Going from one driver to two moves the weight from the node to a control channel (4.1), which `addRigConstraintDriver` does and tests. The constraint file (save a setup, re-make it on another compatible rig) is **not designed here**.

## 6. Where the target is a plug, and where it is a slot

- **Plug target (built):** the node sits in front of the plug. It gains weights and the commands with **no module change**.
- **Slot target (proposed):** the type math runs inside the module (`applyOverride`). About eight `solveControlStep` call sites: `AimModule.cpp` (2), `FkHierarchyModule.cpp`, `ReverseFootModule.cpp`, `TwoBoneIkModule.cpp` and `TwoBoneIkSolve.cpp` (ik, pole, settings), `ModuleInverse.cpp`, and the FkChain template in `RigModule.h:577`. Each needs the override attributes, the dependency declaration, `naturalParentDelta` and its inverse.

The weights live in the node and its control, so both paths share them. The twist example is a plug or a slot target, depending on the control. Build the plug path first.

## 7. The cycle check

As in the original page, section 4.4, with the vocabulary above: a graph in `core/` whose nodes are module sockets and (module, slot) targets. It serves the template validator, the commands and the candidate query. Every driver counts, whatever its weight.

## 8. User-facing tools at the end (requirement 2)

| Layer | Where | What |
|---|---|---|
| Commands | this repo | The five in section 5, and `getRigConstraints` (the read of a rig's constraints, for the panel and the later file). Long flags only. |
| Python | `python/rigmodules` | `constraint.create`, `add_driver`, `remove_driver`, `set_weights`, `candidates`, and `query.find_control_space` returning drivers and weights. |
| Rig panel | mayadev (propose only) | `SpaceState` gains the weights. The presenter gains `set_weights(weights, key)`. The view shows "Current Driver" or "Current Drivers", a dropdown to switch, a slider per driver, a key button, and add driver from the candidate list. A **create tool**: select a control and its drivers, pick the type, optionally set weights, and call `createRigConstraint`. |

`find_control_space` changes shape (`current` index to weights), which breaks mayadev's `rigpanel.py` and its two rig panel tests. With no compatibility to keep, that is a planned change: `mayadev-callsites` lists the call sites before the commit that changes it, and the mayadev edits are a proposal for the author's go-ahead, in a branch of that repo.

## 9. Phases

Each phase is one commit with the filtered suite, after sign-off.

0. **Probes** (scratch, nothing kept): `blendMatrices` on opposing rotations, a keyed weight channel wired to the node, a control's `worldMatrix` as a driver (and what a rest read gives), how joints are driven (4.3), `naturalParentDelta` per module.
1. **Weights and control drivers on the plug path:** `driverWeight`, the blend, a driver that is a control or a socket (refused on the target's own module),  `matchToWeights`, the twist example as a test (three controls, 0.2, 0.5, 1.0), the removal of `constraintWeight`, `activeDriver` and `space`, the template's driver `weight` meaning the creation weight, the sidecar, tests.
2. **Add and remove driver, `setRigConstraintWeights`, `getRigConstraints`:** commands and Python functions, tests, the docs pages.
3. **`core/` cycle graph and `dependentSockets`,** and `getRigConstraintCandidates`.
4. **Slot override on FkChain and FkHierarchy,** `targetControl`, the inverse with weights, then the other modules, one per commit.
5. **mayadev panel** (own repo and branch, on the author's go-ahead).
6. **Docs pass, one `bench`** on a rig with many constraints (a changed constraint behaviour: `cpp/CLAUDE.md`, gate item 5), the decision entry and the Index row.

Phases 1 and 2 deliver requirements 2 to 4 on the controls that take constraints today. Phases 3 and 4 deliver requirement 1.

### 9.1 Phase 0 results (2026-12-02)

Run in mayapy on a fresh Release build, on `layout_rig` with `rig:up_00_R_CTRL` and drivers `layout_00_M_MOD.end`, `fkchain_01_M_MOD.end`. Scratch only, nothing kept and no repo files changed. The probes used the existing `constraintWeight`, so they measure the blend the per-driver weights will reuse.

1. **Blend near opposition.** Away from opposition the world rotation is the short-arc blend, `P + w * wrap(D - P)`, for Parent and Orient, with the position a straight-line lerp (Parent) or the parent's (Orient). It is continuous for any pair under about 170 degrees apart. At **exactly 180 degrees apart** it is not: the tie goes to one side by float noise and the control jumps by about `w * 180` (w 0.5 jumped 177.5, w 0.25 jumped 133.75 in the sweep). The risk in section 11 is real but narrow: a weight between 0 and 1 and a driver motion exactly opposite the parent's. No shortest-arc blend is continuous at the antipode, so phase 1 documents it and does not fix it. The twist case (0.2, 0.5, 1.0) turns controls about one axis and only reaches it if the twist is 180 degrees from the parent.
2. **A keyed weight channel works.** A keyable float on the control wired to `constraintWeight` and keyed 0 to 1 over frames 1 to 11 moved the control exactly as the formula predicts (frame 6, w 0.5, +30 of +60). Parallel, serial and off evaluation agree and `cycleCheck` is clean. The multi-driver `space_<label>` channels in 4.1 can be plain keyable floats wired to `driverWeight[i]`.
3. **A control as a driver.** The node accepts a control's `worldMatrix[0]` as `driverMatrix` and its `controlRestWorld` (read by `RigTraversal::getControlRestWorld`) as `driverRest` when wired by hand: fk3 rotZ 30 gave 30 on the constrained control, and fk1 20 plus fk3 30 gave 50. `createRigConstraint` refuses it today only because the driver id must be `module.socket` (`resolveSocket`, `Constraints.cpp:313`, via `findSocketById`, `RigModule.cpp:514`). Today's refusals are `must be 'module.socket'` for a control or joint id and `A module cannot drive its own child plug` (`Constraints.cpp:362`). **A same-module control driver is a structural DG cycle**: `target_00_R_CTRL.worldMatrix` (an aim control) as a driver of `up` made `cycleCheck` return true whether that driver was active or not. The create-time check compares module names, so phase 1 must also compare a control driver's module before it accepts control ids.
4. **How joints are driven.** Each joint's `offsetParentMatrix` is driven by `<module>.jointOPM[i]`, written with the same world matrix as `outputSocketMatrix[i]` (`RigModule.h:580`, `:583`). A joint is a driver through its module's socket plug, with `jointRestWorld[i]` as the rest, or through its own `worldMatrix`. Controls take `controlOPM[i]` the same way. Not every control has a socket name: an FkChain's middle control has only `index_1`, and an Aim exposes `aim`, `target` and `up`. So "exposed socket" and "any control" are two lookups (4.3), and a control driver is read from its `worldMatrix` and `controlRestWorld`.
5. **`naturalParentDelta` is not in the code.** It is this page's proposed name. The nearest pieces: `readChildPlugParentDelta` and `computeDeltaFromRest` in `solveFkChain` (`RigModule.h:551` to `:590`), the shared `solveControlStep` (`RigModule.cpp:269`), and the one per-module delta registered for matching, `spaceDelta` on TwoBoneIk (`ModuleRegistry.cpp:60`, `TwoBoneIkModule.cpp:729`, used in `ControlSpaceScene.cpp:143` to `:148` and `RigPoseScene::matchControlToNewDelta`, `RigPoseScene.cpp:676`). `solveControlStep` call sites, the phase 4 work list: AimModule.cpp (131, 192, 197), FkHierarchyModule.cpp:127, ReverseFootModule.cpp (381, 486), TwoBoneIkModule.cpp (439 to 442), TwoBoneIkSolve.cpp (123 to 138), ModuleInverse.cpp:42.

What this changes in the plan:

- Phase 1 gains one check: refuse a control driver whose control is on the target's own module, since a hand-wired one is a cycle the node cannot see.
- The opposition jump is a documented limit in the docs pass (section 11), not a fix.
- A test trap: the target's parent module is under the layout, so rotating a driver that is also an ancestor of the parent rotates both. Phase 1 tests set the parent's rotation to `P - D` to hold them apart.

Not probed: pose loading on a constrained rig and the sidecar with weights. Both are phase 1 tests.

### 9.2 Phase 1 built (2026-12-02, branch `control-constraints-investigation`)

Built and tested through the full suite (1958 passed, 15 skipped). Decision D90. Where the build differs from the plan above:

- **`ConstraintBlend`** (`Constraints.h`) is the one blend `compute`, `matchToWeights` and the inverse share. `computeDelta` lost its weight parameter.
- **`setRigConstraintWeights`** replaced `setRigConstraintSpace` in this phase, not phase 2, because removing `activeDriver` left nothing else to switch with. `setRigControlSpace` stays and sets one driver to 1 and the rest to 0.
- **A weight channel's rest is the weight the rig was built with**, not 0, so zeroing a control returns it to its built space (found by `ZeroRigControls` failing). A channel's name is `space_<label>` with every character that is not a letter, digit or underscore made `_` (`driverWeightChannelName`).
- **Mirroring:** a default label is the socket's name, which carries the side, so the two sides' channels would differ. A mirrored constraint with several drivers must give explicit labels (a validation error, found by the mirror pose tests).
- **Control drivers** are given to `createRigConstraint` by name (a driver with no dot) and refused when the control is on the target's own module. They are not in a template yet. The inverse reads them as no motion and warns.
- **The probe 3 trap:** the module check on a control driver is the only cycle check. The `core/` graph is phase 3.
- **Pose blend:** a pose blend now blends a weight linearly, where the enum jumped at 0.5. The test that covered the enum jump was removed with it.
- **Not done:** `addRigConstraintDriver`, `removeRigConstraintDriver`, `getRigConstraints` and `getRigConstraintCandidates` (phase 2), the Python functions, the docs pass, the one `bench`, and the mayadev panel (own repo, on the author's go-ahead).

### 9.3 Phase 2 built (2026-12-02)

Built and tested through the full suite (1981 passed, 15 skipped); 23 new tests in `ExtendAfterTheBuild`. 

`addRigConstraintDriver`, `removeRigConstraintDriver` and `getRigConstraints`, with `rigmodules.constraint` (`create`, `add_driver`, `remove_driver`, `set_weights`) and `rigmodules.query.get_rig_constraints`. `setRigConstraintWeights` was phase 1. `getRigConstraintCandidates` waits for the phase 3 cycle graph, since a candidate is a driver the graph allows. Where the build differs from the plan:

- **The commands take the control**, as `createRigConstraint` does, so one name finds the constraint (`findControlConstraint`). `setRigConstraintWeights` takes the constraint node, as before.
- **Adding:** the new driver joins at weight 0 (the `weight` flag default), is wired and labelled, and then the weights are set through the same hold as a switch, so the control keeps its world matrix whatever weight it joins with. Going from one driver to two creates both channels in the same call: the first driver's rests at the weight it had, the new one's at the weight it joins with. A third driver changes no existing channel.
- **Removing:** the last driver goes, and the control is held through the blend without it. Going from two to one deletes both channels and puts the remaining weight back on the node, so the "one driver is not keyable" rule holds after the removal too. Keys on a deleted channel are disconnected, and the animCurve stays in the scene with nothing to drive.
- **Undo of an add** has to remove the driver's array element by hand (`undoIt` in `AddConstraintDriverCmd`): undoing the modifier takes the connections and channels back but leaves the element, which would read as an empty second driver. Removing a driver does not write the removed channel's weight, because undo did not restore a value written on an attribute that is later removed.
- **Mirroring:** a driver added to one side is not added to the other. The mirrored constraint stays as the template made it, so the two sides then have different weight channels. What a pose mirror does with a channel the other side lacks is not tested, and it needs a decision before the panel offers add driver on a mirrored rig.
- **`getRigConstraints`** reads the rig root's `constraints` slots, so it reports template constraints and added ones alike, and a driver's `source` is its module (a socket) or its control. It does not give a socket's name, only the module: the label is the name the animator sees.

### 9.4 Phase 3 built (2026-12-02): the loop check and the candidates, from Maya's own graph

`getRigConstraintCandidates`, and a dependency check in `createRigConstraint` and `addRigConstraintDriver`, so a loop through a chain of modules, made after the build, is refused with a message instead of reaching the animator as a silent DG cycle. `rigmodules.query.get_constraint_candidates` wraps the command.

**This differs from the plan, which was a `core/` graph with `dependentSockets`.** The plan's graph was for two things: a template and a scene the module code can't ask, and slots that have no connection until an override exists. For the plug path neither holds: the scene already has every connection, and Maya's own graph answers "does this driver depend on this child plug" through `attributeAffects`, the same rule it uses to find a cycle at evaluation. So a socket kept on a separate array because it does not depend on a plug (the Ribbon's blind sockets, the TwoBoneIk's handle sockets) is correct by construction and needs no second declaration to keep in step with the node. The `core/` graph and `dependentSockets` move to phase 4, where a slot override has no DG connection to ask about before it is built. The template validator keeps its module graph, which already covers constraint drivers on sockets.

- **Probe (scratch, 2026-12-02):** a plug-level downstream traversal from a module's child plug lists only the plugs connected on downstream: another module's child plug, a constraint's `driverMatrix`, a control's `offsetParentMatrix`. It does not list the module's output sockets, which sit behind `attributeAffects` inside the node. So `collectDownstream` adds, for every plug reached, the attributes that plug affects on its own node (`getAffectedAttributes`): a module's sockets, a control's `worldMatrix`. Found by the first test run (the downstream module was still listed).
- **What is listed:** every socket of the control's rig, and every control, that is not on the control's own module and is not in that set. A socket with two names is listed under each. A parent rig's sockets are not listed (a template can still name one).
- **What is checked:** the same-module rule stays as it was, with its clear message. The graph check is for the rest.
- **Not covered:** a control driver reads what its module computes, and the check treats its `worldMatrix` as depending on every input of the module through `attributeAffects`. That is Maya's rule and the conservative one. Control drivers in a template are still not built, so the template validator does not check them yet.
- **Cost:** one traversal per driver at creation and per call of the candidate query. Nothing runs at evaluation.

### 9.5 Phase 4a built (2026-12-02): the slot override on FkChain and FkHierarchy

A control with no child plug (a mid-chain FkChain control, any FkHierarchy control but the root) can take drivers with the same commands as a plug target.

- **Where the math runs:** inside the module. A control's natural parent delta is known only in the module's loop, and a separate constraint node would read the module's output and feed it back: a cycle. So the module owns a `slotDrivers` compound array (`slotDriverSlot`, `Type`, `Matrix`, `Rest`, `Label`, `Weight`), one array for all its controls. `SlotOverrideSolve::apply` blends the drivers with `ConstraintBlend` and returns the natural delta when no weight is left. A driver at weight 0 is not evaluated.
- **Names:** a slot target has no node, so its "constraint" is the control's name in `createRigConstraint`'s result, `ControlSpace.constraint`, `ConstraintReport.constraint` and `setRigConstraintWeights`. `-name` is refused. `setRigConstraintWeights` takes a control name only for a slot override, and still refuses a control whose constraint is a node.
- **Dispatch:** a control with a named child plug uses the plug path, a control of a module that has `slotDrivers` and no child plug uses `SlotOverrideScene`.
- **Loop check:** same-module drivers are refused ("A module cannot drive its own control"), which is the conservative reading of the dependency a driver would make on the module. The rest uses `DownstreamPlugs`, the traversal phase 3 used, now shared with `Constraints.cpp`.
- **Inverse:** `poseRigFromJointPose` fills `ModuleInverseInput::slotDrivers` per frame and `solveChain` applies them. Socket drivers are followed. A control driver reads as no motion and adds a warning. A slot-driver module is ordered after the module it follows.
- **Undo:** an add leaves empty array elements, which `undoIt` removes.
- **Template (built after the first 4a commit, 2026-12-02):** a constraint takes `targetControl: [side, usage]` in place of `target`, exactly one of the two. The validator finds the module that makes the control through `ModuleInterface::controls`, and refuses a module that does not set `takesSlotDrivers` (FkChain and FkHierarchy do), the module's first control (it is on the `start` child plug, so it is a plug target), a second constraint on the same control, and a driver on the same module. A mirror swaps the side. `name` is still required: a slot builds no node, so it appears only in messages and in a mirror's name, which keeps the validation, mirror and error paths the same for both kinds. The build finds the control with `RigModuleNodeBase::lookupControl` and calls `SlotOverrideScene::create`. A control whose drivers are all the parent rig's is locked like a plug target.
- **4c closed (author, 2026-12-02):** Aim and ReverseFoot have no control without a child plug, so nothing is built. TwoBoneIk has two (FK mid and end). They are deferred: the IK solve reads only the start control, so a driver moves the FK pose only, and the controls are hidden at full IK. Building it would change `TwoBoneIkSolve` (FK loop, match, inverse), add `initializeSlotOverride` with the handle socket left out (blindSockets contract), fix the repeated solves in `computeHandleSockets`, change the golden snapshot, and need a `bench`. The IK handle takes a plug constraint, and the pole and settings plugs forbid one.
- **Not built (as of 4a), built later the same day:** control drivers in a template and same-module drivers came with D91 (steps 1 and 2: `driver` is `module.name`, and a lower-slot rule stands in for the `core/` graph, `driver-catalog.md` section 3). The TwoBoneIk mid and end overrides are built (D91 follow-up): `evaluate` applies `slotDrivers` in its FK loop, the match outputs and the inverse pass them on, and the handle's sockets do not depend on them, so a foot on the handle is not made a cycle. A driver there moves the FK pose only.
- **Tested:** `SlotOverride`, `SlotOverrideInverse` and `TemplateSlotOverride` in `test_constraints.py`.

## 10. Decisions this reverses or amends

No decision allows this yet. Signing it off records these:

- **D63** rejected "a per-driver weight" and a keyable channel on the control, and made `constraintWeight` one baked value. This replaces it: a per-driver weight, with the channel only for a multi-driver (switchable) constraint. D63's rule that blends are matrices, not deltas, is kept.
- **D31:** "the space list is fixed at creation" and the `space` enum are gone.
- **D34:** the `space` channel is a public name. It is removed on purpose, under requirement 6, and the weight channels replace it. State this in the entry.
- **D52** rejected a slider beside the enum for the module-owned pole space. These weights are not beside an enum, since the enum is gone, and the pole's module-owned space (`spaceDelta`) stays as it is.
- **D17:** the cycle rule and "a target must be a child plug with a control" change.
- **D41 and D33:** the sidecar and pose format carry weights, not `space`.
- **D32:** the template stays the rigger's static input. User constraints are outside it by design (requirement 7).
- **D78:** a driver must be a socket. See question 3.

## 11. Risks

- **A blend of rotations** near opposition (4.4).
- **Weights and the inverse (D41):** weights must come from the sidecar.
- **Eight module call sites** for slot overrides, each with its own inverse and dependency declaration.
- **Two mechanisms** (plug and slot) until the unification question is answered.
- **The channel box:** N weight channels on a control with many drivers. The panel is the intended way to use them, and the channels can be hidden from the channel box and kept keyable.

## 12. Open questions

Answered 2026-12-02: no 1.0 requirement on any number of drivers; a single driver's weight is on the node, not keyable; a driver is any control transform or exposed socket; the enum is removed and the panel switches.

Decided (author, 2026-12-02):

1. **Order:** the plug path first (phases 1 and 2), then the slot override on any control (3 and 4).
2. **Control drivers are in phase 1.** Until the cycle graph exists (phase 3), a driver on the target's own module is refused, as `createConstraint` does today for a socket. The panel's create tool works on controls from the start.

No open questions remain. The remaining unknowns are the phase 0 probes.
