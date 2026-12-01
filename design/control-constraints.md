# Constraints on any control (proposal, extends D27, D31, D63)

**Status:** proposed 2026-12-01, nothing built, not signed off. Everything below about the code is from reading `Constraints.cpp`, `RigModule.h/.cpp`, `RibbonModule.cpp`, `RigTemplateValidation.cpp/.h`, `ConstraintCmds.cpp` and the decision entries, not from running a scene. Section 12 lists what phase 0 must check. Off-rig drivers (a locator, a tracked external node) are **out of scope**: the author parked them on 2026-12-01 (mocap goes through the inverse solve, D41, not a constraint). The neck's end follow is a separate, smaller design: [`ribbon-end-follow.md`](ribbon-end-follow.md).

## 1. Animator-facing problem

An animator, or a rigger after the rig is built, wants to give any control a space: an FK arm control that can follow the chest, the world or the head, a mid-spine control that follows a prop, a pole that follows a foot. Today only a control that is a module's **child plug** can have one, so most of the rig's controls can't. Riggers work around it with modules that have special behaviour built in. That is the thing to stop.

## 2. What exists

- A constraint targets a child plug that has a control (`RigTemplateValidation.cpp:474`). The control hosts the `space` enum (a public channel, D34, mirrored as `mirrorCopy`).
- The `rigConstraint` node intercepts the plug's matrix input. It reads the plug's parent matrix and rest (`aParentMatrix`, `aParentRest`), picks a driver's motion by `activeDriver`, and outputs a delta (`computeDelta`, shared with the inverse and with D27 matching). The five types are `Parent`, `Orient`, `Point`, `Swing` and `Twist`.
- `createConstraint` rejects a second constraint on a control (`ControlSpace` exists already), and the driver list is fixed at creation (D31: "adding a space means editing the template and rebuilding").
- `createRigConstraint` works on a built rig, on a plug's control only.
- The cycle rule is static and module-level (`RigTemplateValidation.cpp:209`): a module's every input affects every output, except through a plug's `blindSockets`. `createConstraint` rejects only a driver on the plug's own module (`Constraints.cpp:357`), and a longer loop made after the build is not caught.

## 3. The finding that shapes the design: the natural parent is inside the module

Every module computes each control through one shared step, `solveControlStep(local, rest, parentDelta)` (`RigModule.cpp:268`). For a plug's control the `parentDelta` comes from the plug, outside the module, which is why an outside `rigConstraint` can sit in front of it. For any other control the `parentDelta` is **computed inside the module's `compute()`**: an FkChain child's parent delta is the previous control's world against its rest (`solveFkChain`, `RigModule.h:586`).

That has three consequences:

1. **A constraint node outside the module can't do it.** `Orient`, `Point`, `Swing`, `Twist` and a `Parent` below full `constraintWeight` all take the rest of the transform from the natural parent (D31, D63). That is read from the module's own output, and feeding it back into the module is a DG cycle through the same node.
2. **A constraint after the module can't do it either.** Overriding a control's OPM from outside would move that control and leave the controls below it in the chain where they were, because the module computed them already.
3. **So the type math runs inside the module's compute**, on the natural parent it already has, and the outside node only supplies what the module can't compute: the motion of the driver.

## 4. Proposal

### 4.1 Split: drivers outside, type math inside

- **Outside, the existing `rigConstraint` node** (no new node type) gets one more output, `outDriverDelta`: the active driver's motion since rest (`rest^-1 * world`), with no parent and no type. Its drivers array, labels and `activeDriver` are unchanged. A constraint on a plug keeps its current output, `outParentMatrix`, and works as it does today.
- **Inside, every module** reads one small override per control slot and applies it before `solveControlStep`:

```
effectiveParentDelta = override.on
    ? computeDelta(override.type, childRest, naturalParentDelta, override.driverDelta, override.weight)
    : naturalParentDelta
```

`computeDelta` is the function the node, the inverse and D27 matching already share, so the five types and `constraintWeight` come with it, and there is no second copy of the math. This is the "part of a matrix" the author asked for: `Orient` takes the driver's rotation and the natural parent's translation, `Point` the reverse, `Swing` and `Twist` split the rotation, `Parent` takes all of it.

### 4.2 Where the override lives

New children on the per-slot compound each module already has, `aControlInputData` (it holds `local` and `rest`; `readControlInput` is the shared reader):

| Child | Meaning |
|---|---|
| `overrideOn` | bool. False for every slot until a constraint is made. A false flag skips everything below |
| `overrideDriverDelta` | matrix, connected from the constraint node's `outDriverDelta` |
| `overrideType` | short, the `ConstraintTypes` index, set at creation |
| `overrideWeight` | double, `constraintWeight` (D63), set at creation |

`type` and `weight` are constants set when the constraint is made, so only the driver delta is connected. A module changes in one place: the line that turns the natural parent delta into the one `solveControlStep` gets goes through a shared `RigModuleNodeBase::applyOverride(...)`. About seven call sites use `solveControlStep` (FkChain through `solveFkChain`, FkHierarchy, Aim, TwoBoneIk, ReverseFoot, `ModuleInverse`, Ribbon's fk chain). Each needs the override attributes in its `initialize()` with `attributeAffects` (the child of the existing compound inherits the compound's), which the review checklist covers.

**Eligible controls.** A control is eligible when its module solves it with `solveControlStep`. The module's interface lists which (`ModuleInterface::controls` gains an `allowsOverride` per entry), like `allowsConstraint` on a plug today:

| Module | Eligible | Not eligible |
|---|---|---|
| FkChain, FkHierarchy | every control | |
| Aim | its parts | |
| TwoBoneIk | the ik handle, the fk controls | the pole (module-owned space), the settings control |
| ReverseFoot | foot, toe fk | pivots owned by the foot solve |
| Layout | every control | |
| Ribbon | the fk chain's controls | the ik controls and tweakers, which ride the curve and have no parent delta |

This table is a proposal for phase 0 to check module by module.

### 4.3 The space channel and the driver array

A constraint's drivers are already an array (`aDrivers`: matrix, rest, label). What the enum fixes is the **list of labels**, set once at creation. Two ways to remove that:

- **A (recommended first): keep `space` as it is, and grow it.** Adding a driver appends an element to `aDrivers` and a name to the control's `space` enum; removing one is the reverse. Existing indices don't change, so saved poses and keys stay valid. Phase 0 checks that an enum attribute's names can be edited on a keyed, connected dynamic attribute (`addAttr -edit -enumName`) without breaking the connection to `activeDriver` or the keys. The friendly switcher is then a UI over `space` and the labels, in the active rig panel (a mayadev proposal, section 9).
- **B: weights** (the author's idea): `driverWeight` as a float array, so a control follows a blend of drivers. This is a bigger change that the animator sees: a blend of matrices needs a rule (translation lerp, rotation slerp or nlerp, scale), D27 matching has to hold the control in place through a blend, and `space` as a channel animators already key goes away or turns into a derived value. **Renaming or removing `space` breaks saved poses, animation and the pose library (D34).** Recommend B only when a use for blending shows up, and build it on top of A as an optional `driverWeight` array, not as a replacement.

The template's driver `weight` today only picks the first active driver (`RigTemplateValidation.cpp:515`, "several drivers share the highest weight"). It is not a blend.

### 4.4 Which drivers a control may have: computed, not stored

The author's proposal: work out what would be a cycle, so each control knows its possible drivers, without storing it on the control node. This design computes it **on demand and stores nothing**, because a stored set goes stale the moment another constraint is added to the rig.

**Dependency declaration, per module.** Today a plug declares `blindSockets`: the sockets that don't depend on it. Generalize to control slots, declared the other way round, which is safer: `dependentSockets` for a slot, the module's sockets whose value reads that slot's override.

- Default, so no module has to change to stay correct: **every socket of the module** (the rule today: one module's inputs affect all its outputs).
- FkChain, FkHierarchy and the Ribbon's fk chain narrow it: a control's override affects the sockets of that control and the ones below it in the chain, **not the ones above**. So an FkChain's third control may be driven by the second control's socket. It could not be before, because a module couldn't drive its own plug. That is a real gain for animators (a mid-chain control that follows the chain's own upstream control or a sibling module's), and the declaration is the only thing that has to be exact: a module that declares less than it depends on makes a cycle the validator doesn't see. Each narrowing comes with a test that evaluates a rig with the override on and checks there is no DG cycle in Maya's own evaluation.
- Plugs keep `blindSockets` as they are. A plug is the slot of the module's first control, and the two declarations are one table in the end (section 10 asks whether to unify).

**The check.** A function in `core/` over a plain graph: nodes are (module, slot) and sockets; an edge from a slot to its `dependentSockets`, and from a socket to every slot whose constraint lists it as a driver, plus every child plug connected to it (`parentStructure` and `matrixParentStructure`). A control's possible drivers are every socket that is not reachable from that control's slot. It serves three callers with one algorithm:

1. The template validator (`CycleFinder`'s successor), before any scene change (D17).
2. `createRigConstraint` and the add-driver command, which build the graph from the scene through `RigTraversal` (the inverse already reads the same connections) and refuse a driver with the loop path in the message. This also closes the gap in section 2: a loop made after the build.
3. The UI, which asks for a control's candidate list (`getRigConstraintCandidates`) to fill its driver picker with only legal choices.

The cost is one walk over the modules and their connections, at creation and when a picker opens. Nothing runs at evaluation, so `bench` does not move on it. Nothing is stored, so there is nothing to invalidate.

### 4.5 Template and command

- **Template:** a constraint's `target` is `module.childPlug` today. A new, exclusive key `targetControl` takes a control selector in the form the joints already use, `[side, usage]` (`["Left", "armFK_01"]`), since controls carry unique markup (D25). Exactly one of `target` and `targetControl` is allowed. Mirror (D28) swaps the side in the selector and the driver ids as it does for joints. Everything else (`type`, `constraintWeight`, `drivers`, `name`) is unchanged.
- **Commands:** `createRigConstraint` takes a plug's control or any eligible control, so the flag set doesn't change. New: `addRigConstraintDriver` and `removeRigConstraintDriver` (a constraint's drivers after the build), and `getRigConstraintCandidates` (a read-only query). Command examples will be `cmds.createRigConstraint("hero_body:armFK_01_L_CTRL", driver=[...], label=[...], type="Orient")`.
- **Is it written back to the template?** I have not found where a command-made constraint is saved. If it isn't, a rebuild from the template loses it, and phase 0 decides how a rig's template is regenerated or whether the rig stays the source of truth (D17, D32).

## 5. D27 matching, the hardest part

A switch must keep the control's world matrix (D27) by writing its values. Today `matchSwitchSpace` asks the node for each driver's output and `RigPoseScene::matchControlToNewDelta` solves the local. With the type math inside the module, the matching code needs the **natural parent delta** of a slot, which only the module has. `ModuleInterface::spaceDelta` is the precedent: a function a module registers so `setRigControlSpace` can keep a control in place. Proposal: each module registers `naturalParentDelta(slot)` beside it, built from the same solve code with the override off, so `matchSwitchSpace` can compute `computeDelta(type, rest, natural, newDriverDelta, weight)` for the new driver and match to it. The inverse needs the same value (section 6).

## 6. Inverse (D41)

`RigInverse` already builds a constrained plug's parent delta from the constraint's own delta function and the sidecar's `space`. For a slot the same call happens inside the module's inverse, through the same `applyOverride`, with the driver delta read from the driver's socket earlier in the sweep. That needs the sweep order to hold at slot level: the sweep orders modules parents first and assumes a DAG (`inverse-solve.md` section 5), and a mid-chain control driven by an upstream control of its own module is a module that depends on itself. The same problem is open in the neck design (`ribbon-end-follow.md`, section 8, item 4), so solve it once: the sweep orders (module, slot) nodes with the `dependentSockets` graph. The foot's pre-pass (`RigInverse`, D74) is the existing workaround for one case.

## 7. Failure modes

- **A `Parent` constraint on a mid-chain control replaces the natural parent.** The control stops following the chain above it, as a plug's constraint stops following the plug's parent today. The controls below follow it as before.
- **A control with a plug constraint and a slot override.** A plug's control already has its constraint. The command refuses a second one (`space` exists), as now.
- **A control that is animated, locked, or driven.** Matching writes the local through `matchControlToNewDelta` with the rules in D27: locked channels keep their values with a warning. Nothing new.
- **Twist and Swing** use the control's rest X (D31). The control's own rest frame, so a mid-chain control's axis is the chain's bone axis: it works where every module's bone axis is X.
- **A driver on a module that is deleted or rebuilt:** the constraint node is removed with it, as for plugs.

## 8. What changes for users

- **Names:** additions only. `targetControl`, `overrideOn`/`overrideDriverDelta`/`overrideType`/`overrideWeight` on the slot compound, `outDriverDelta`, `addRigConstraintDriver`, `removeRigConstraintDriver`, `getRigConstraintCandidates`. No control, channel, plug or socket is renamed, so saved poses, animation, shape files and exports are unaffected. A constrained control gains a `space` channel with `mirrorCopy`, as a plug's does, which a pose saved before the constraint existed doesn't have: the pose library treats a missing channel as at rest (D34), which phase 0 confirms.
- **Rigs built before:** nothing changes until a constraint is made on a control. The new compound children default to off. Scene files grow by four attributes per slot, so the compound's children keep their defaults out of the file.
- **Export and retarget:** a constraint is rig behaviour and the exports read joints, so they are unaffected. The inverse reads `space` from the sidecar as now.

## 9. mayadev (propose only)

No existing call breaks: every change adds. The friendly switcher and driver picker belong in the active rig panel, calling `getRigConstraintCandidates`, `addRigConstraintDriver` and `setRigConstraintSpace`. Run `mayadev-callsites` before the first commit that touches `createRigConstraint`'s return shape (none is planned).

## 10. Open questions

1. **Space selection:** A (grow the enum, recommended) or B (weights, with the blend rule and the animator-facing change in section 4.3)?
2. **Unify plugs and slots?** A plug's control is the module's first control, so its constraint could use the same slot override and `rigConstraint` could stop reading `parentMatrix`. That removes the second mechanism and changes every existing constraint, the template output and the matching code. Recommended: no, until the slot path is built and tested. The two coexist, and a plug keeps its tested path.
3. **First modules:** FkChain and FkHierarchy (the dependency is clearest), then Aim and TwoBoneIk, then the Ribbon's fk chain. Is that the order you want?
4. **Template write-back** for a command-made constraint (section 4.5).

## 11. Not chosen

- **A constraint after the module** (section 3): moves one control, not the ones below.
- **DAG-parenting the control under the driver:** `inheritsTransform` is off for every control, and the architecture rule is that DAG parenting never drives transforms.
- **A forbidden-driver set stored on the control or the node:** stale as soon as the rig changes.
- **Letting Maya's DG detect the cycle:** a DG cycle is a silent wrong result or a warning in the script editor, found on the animator's machine. The check belongs at creation.
- **A new constraint node type:** the existing node already holds the driver array and labels. It gains one output.

## 12. Phase 0, and phases

**Phase 0 (read and probe, no source change):**

1. An enum's names can grow on a connected, keyed `space` without breaking either.
2. The modules' `solveControlStep` call sites: the eligibility table, and which sockets depend on which slot (the `dependentSockets` declarations).
3. Where a command-made constraint survives a rebuild.
4. How `matchControlToNewDelta` and `spaceDelta` can take the natural parent delta (section 5).
5. A pose saved before a constraint existed loads onto a rig that has one.

**Phases (one commit each, after sign-off):**

1. `core/`: the dependency graph and the cycle check, with `dependentSockets` on the interface (default all sockets), tests, and the validator using it. No behaviour change: every template that builds keeps building.
2. FkChain and FkHierarchy: the slot override, `applyOverride`, `outDriverDelta`, the contract tests, one type and then all five, the inverse.
3. `createRigConstraint` on a slot control, `targetControl` in the template and mirror, add and remove driver, candidates query, matching through `naturalParentDelta`.
4. The other modules, one per commit, each with its `dependentSockets` and a Maya-evaluated no-cycle test.
5. The docs pass, the `bench` run on a rig with many overrides (it adds one branch per slot), and the decision entry.

## 13. Maintenance added, tests, docs

- **Surface added:** four attributes per slot on every module that takes an override, one output on `rigConstraint`, one `core/` graph, one interface field, one template key, three commands, one registered function per module.
- **Complexity that remains:** every new module must declare its eligible controls and dependent sockets, and write its slot override and its inverse. That belongs in the new-module gate in `cpp/CLAUDE.md` when this is signed off.
- **Tests:** closed-form cases for the graph (a chain's upstream control may drive a downstream one, the reverse is rejected; a loop across two modules); each type on a mid-chain control against a hand-worked world matrix; a constraint with a single driver and with several, with the match on a switch holding the world matrix; a `ModuleContract` run with the override on; the inverse round trip for a pose with `space` set; mirror; the golden snapshots (new attribute names); a rig built before this change loads.
- **Docs:** `docs/commands.md` (the three commands and `createRigConstraint`'s wider target), `docs/templates.md` (`targetControl`), `docs/modules.md` (the eligible controls per module), `docs/architecture.md`, `docs/source-map.md`, `docs/mayadev.md` (the new commands), `design/decisions/controls.md` (a D31 amendment and a new entry) and its Index row.
