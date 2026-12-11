# Pose solver (RBF) and remap: pose-driven fixups and 1D remaps

**Status:** SIGNED OFF by the author 2026-12-09 (D98). Built 2026-12-09 (it compiles; not yet run in Maya): the core (`PoseSet`, `RbfSolve`, `FixupBlend`, `PoseSolverConfig`), the `rigPoseSolver` and `rigFixup` nodes, the `poseSolvers` template list with validation and mirroring, and the pose commands (`setRigPose`, `removeRigPose`, `renameRigPose`, `mirrorRigSolverPose`, `saveRigSolverPoses`, `loadRigSolverPoses`, `getRigPoseSolver`, `createRigPoseSolvers`). `RigInverse` runs the fixup forward (section 9), reading the solver's matrix drivers through their modules' sockets; a control driver and a float solver are not followed, and the inverse warns. Also built (merged from the remap branch): `rigRemap`, the `remaps` template list with validation, `CurveEval` and `getRigRemap` (see the D98 amendment for the spline). Not built: the debug visual and the `bench` run. All seven questions in section 11 were answered: solved RBF, chain order constraint then fixup then push out, additive combos, `controlPose` kept, `poses/` asset folder with a hash stamp, remap outputs may drive a non-keyable 0..1 module attribute or a texture value, and the curve is a sculptable `MRampAttribute` (linear if the widget cannot be matched). Builds on D46 (the stateless pose-driver, "Leaning") and D79 (the push-out stage). The questions are listed in section 11. Checked against the decisions (D12, D17, D27, D34, D35, D36, D41, D45, D46, D73, D75, D79, D94). Source of the first draft: a handoff note from another AI that had none of this repo's context. Section 10 says what was kept and what was changed.

## 1. The animator-facing problem (gate step 1)

Joints and controls need corrections that depend on the pose: a shoulder that collapses at 90 degrees, a hip twist helper, a lip corner that must move when the jaw opens and the lips pucker together. Today a rigger hides these in keyed driven keys or in a module's own special case. An animator should (a) pose the rig, (b) adjust a fixup, (c) name it, and (d) never see a control for it. A face region needs the same weights for its own modules.

Gate step 2: no existing module covers it. Aim and constraints react to one driver and cannot interpolate between authored poses. The new nodes are stages in the same per-plug chain as a constraint and a push out, not modules.

## 2. Shape: two nodes and a stage, plus a Maya-free core

| Piece | What it is |
|---|---|
| `rigPoseSolver` (0x00219A) | Reads drivers, outputs one 0..1 **weight per pose** and one **fixup matrix per target**. Knows nothing about the controls it corrects. One node per region (`rbf_shoulder_L`), so the evaluation manager can run regions side by side. |
| `rigFixup` (0x00219B) | One per target child plug, a stage like `rigPushOut`: reads the plug's delta from the stage before it and the solver's fixup matrix, outputs the new delta. Does not own the transform. |
| `rigRemap` (0x00219C) | N scalar channels, each a remap through a sculptable curve. Separate node, no pose logic (section 7). |
| `core/` | All the math, Maya-free: `PoseSet` (data, JSON, validation, mirror), `RbfSolve` (kernel, solve, weights, combos), `FixupBlend` (weighted TRS sum), `CurveEval` (1D curve). A face module (lips, eyes) calls these directly inside its own `compute()` and owns its own `PoseSet`. |

The solver outputs are plain plugs: `weights[]` (double, one per pose, in file order) and `fixups[]` (matrix, one per target). A face module or a blendshape reads `weights[]`. The body reads `fixups[]` through a `rigFixup` per target.

**Why a separate stage and not the solver writing the delta itself:** a stage with per-target inputs would make every target's constraint feed a dependency of every output, so one constraint changing would dirty the whole region. The solver's inputs are the drivers only, and each stage depends on its own plug's chain and one solver output.

## 3. Where it sits in the chain (D79)

Per child plug today: `parentStructure parent -> rigConstraint -> rigPushOut -> module`. Add `rigFixup`.

Recommended order: **constraint, then fixup, then push out.** The push out is a guarantee (the collar stays out of the head), so nothing may move the control after it. The author suggested "last"; if wanted, it is a one-line change in the build order, and the cost is that a fixup can push a control back into a capsule. The template gets a new top-level list `poseSolvers` built after `constraints` and before `collisions`.

A plug takes at most one `rigFixup` (the same rule as one push out per target). Loop safety reuses `DownstreamPlugs` and `wouldLoop`: a driver that depends on a target's chain is a build error.

## 4. Inputs, poses and the solve

**Drivers** (inputs the poses are measured on), per solver, either mode, not mixed:

- `matrix`: a socket or control world matrix (`"module.name"` ids, resolved like a constraint driver, D78 naming). The solver uses the driver's **motion since rest** (`rest^-1 * world`, identity at rest) in the optional `space` driver's frame, the same convention constraints use. A pose that says nothing about a driver is therefore "at rest".
- `float`: a control channel (`"ctrl.channel"`) or a `rigRemap` output (`"remapName.channel"`).

Each driver has a `weight` (default 1) that scales its share of the distance. Matrix distance is `rotation` (geodesic angle), `translation` or `full` (rotation plus translation times `translationScale`).

**Weights come from a solved RBF, not a bare falloff.** The handoff's per-pose Gaussian falloff gives weight 1 only at a pose's own centre if no neighbour overlaps it, and a neighbour's tail leaks into it. A solved RBF fixes this: at configure time the solver builds the kernel matrix of the pose locations (plus one implicit **rest pose** at the all-rest input, whose weights are all 0) and inverts it with a small dense LU (a few dozen poses at most, no Eigen needed). At run time `weights = (K^-1)^T * phi(x)`, which is exactly 1 at its own pose and exactly 0 at every other pose, so an authored fixup is reproduced as authored. Outputs clamp to 0..1 (`clampOutputs`, default true) because the solve can overshoot between poses.

- One `radius` per solver (the kernel width). Default is automatic: the mean nearest-neighbour pose distance times 1.5, computed at configure. Per-pose softness is not in v1: it makes the system hard to reason about and nobody has asked.
- `kernel`: `gaussian` (default), `inverseQuadratic`, `linear` (`|d|`, no radius). A tiny ridge term is added to the diagonal because the geodesic rotation distance is not strictly positive definite for every radius.
- A pose that coincides with another pose or the rest (distance under 1e-4) makes the matrix singular. It is rejected at load with both names.
- The solve happens when the pose data changes (a version counter on the node), not per frame. It allocates then, and only then; `compute()` allocates nothing.

Cost per evaluation: poses x drivers distance terms, an N x N multiply, then 9 numbers per target per pose. For 40 poses, 6 targets: a few thousand flops.

## 5. Poses, targets and combos

**A pose** has a unique `name`. It is one of:

- `base`: a location in driver space (`drivers`: id to matrix or float; a driver left out is at rest) and a `fixups` map (target id to `translate`, `rotate` degrees, `scale`; a target left out is identity).
- `combo`: `parents` (2 to 4 distinct base pose names) and a `fixups` map. It has no location. Its weight is the **product** of its parents' final weights.
- An **undefined** pose (a name with no `drivers` and no `parents`): its weight is held at 0, it stays out of the solve and its fixups are identity. This is how a rig builds, and its plugs exist, before anyone has authored a pose.

**Fixup blending.** Each fixup is stored as translate, rotate (degrees) and scale, which is also what the file shows. At configure it becomes a 9-vector: translation, rotation as an axis-angle vector, and log scale. The output for a target is `sum(weight_j * vector_j)` converted back to a matrix, so weight 0 is exactly identity, weight 1 is exactly the authored value, and several poses add smoothly. The matrix is in the control's local frame, relative to its own would-be frame; `rigFixup` multiplies it onto the incoming delta.

**Combos are additive residuals.** A combo's stored fixup is what must be added on top of what its parents already do, so the combined pose is never counted twice. The capture command computes the residual itself: it stores the posed value minus what the solver outputs with that pose's own term removed.

### What "cannot be double-triggered" means here

1. Every pose has one weight slot, computed once per evaluation: base poses first, then combos from the finished base weights. A combo may only name base poses, so there is no ordering problem and no feedback.
2. A combo has 2 to 4 distinct parents. Two combos with the same parent set are an error. A pose name appears once.
3. A combo's fixup is a residual (above), so A, B and A+B land on the posed value, not on A + B + (A+B).
4. A target plug takes one `rigFixup`, and a solver lists each target once.
5. A duplicate key anywhere in the pose file is an error (nlohmann keeps the last silently, so the reader must check).
6. Stateless: no memory between frames, so a scrub cannot fire a pose twice.

## 6. Files, JSON and building without poses

Two JSON documents. Both are read and written through `core/PoseSet` with `JsonUtils`, and a solver stores the canonical pose JSON in a string attribute so the scene is self-contained (the template file path is not needed at runtime).

**Template** (`poseSolvers`, structure only):

```json
"poseSolvers": [
  { "name": "shoulderFix_00_L_CON", "mirror": true,
    "mode": "matrix",
    "drivers": [ { "source": "armFk_00_L_MOD.start", "weight": 1.0, "space": "spine_00_M_MOD.end" } ],
    "targets": [ "deltoidHelper_00_L_MOD.start", "armTwist_00_L_MOD.start" ],
    "kernel": "gaussian", "radius": "auto", "metric": "rotation",
    "poseFile": "poses/shoulder.rigposes.json" } ]
```

`poseFile` omitted means no poses (everything identity). `poseFile` named but missing is a build error.

**Pose file** (`*.rigposes.json`, authored, versioned, exported from a rig and fed back as input):

```json
{ "version": 1,
  "poses": [
    { "name": "raise90",
      "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 0, 90] } },
      "controlPose": { "armFk_00_L_CTRL": { "rotateZ": 90 } },
      "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0, 0.4, 0], "rotate": [0, 10, 0] } } },
    { "name": "forward90", "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 90, 0] } } },
    { "name": "raiseForward", "combo": ["raise90", "forward90"],
      "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0, 0.1, 0] } } } ] }
```

- Poses refer to drivers and targets **by id, never by index**, so reordering the template cannot shift data. Ids are public API (names are public API, root `CLAUDE.md`).
- Driver values are stored as translate/rotate/scale (a 4x4 on request) or a plain number for a float driver. The file is readable and diffs well.
- `controlPose` is optional: the control channels the animator posed to get there (D34 names), so the editor can return to the pose to edit it. It is a snapshot for tooling and is never read by the solver.
- **File home and stamps (a gap in the decisions, D73 and D35 are the models):** the pose file is its own asset kind with its own format version, like markers (D73) and skin weights (D35). It carries a hash of its driver and target id lists. A hash mismatch against the rig is a status the loader reports (poses for removed ids dropped with a warning, new ids at identity), not an error. The folder name (`poses/` beside `rigs/`, D54) is open question 6.
- Both JSON documents are validated strictly: unknown key, duplicate key, bad id, bad version, a coincident pose, a combo that names a missing or non-base pose: all load-time errors with the pose name in the message.
- **Outside a rig:** `core/PoseSet` and the file format know no Maya. A pose file can be loaded, edited and saved without a rig, and the Python tooling can create one from a list of names.
- **Mirror (D28):** `"mirror": true` copies the solver to the other side in the read phase. Driver and fixup values are reflected across X; float drivers and channel values follow the channel's `mirrorCopy` or `mirrorNegate` (D34). One pose file serves both sides.

## 7. MultiRemap: `rigRemap`

A `remapValue` as an array. Pure 1D, so no solver, no weights, no poses. All of it is in the template.

```json
"remaps": [
  { "name": "lidRemap_00_M_CON",
    "channels": [
      { "name": "blinkL", "source": "lidL_00_L_CTRL.translateY",
        "inMin": 0.0, "inMax": -1.0, "outMin": 0.0, "outMax": 1.0,
        "interp": "smooth",
        "curve": [ [0.0, 0.0], [0.3, 0.1], [1.0, 1.0] ], "clamp": true } ] } ]
```

- Input normalised `t = (x - inMin) / (inMax - inMin)`, so an inverted pair (`inMin` 0, `inMax` -1) works. `t` is clamped to 0..1 when `clamp`. The curve gives `y(t)`, the output is `outMin + y * (outMax - outMin)`.
- `interp` is per curve: `linear`, `smooth` (smoothstep between points) or `spline` (monotone cubic, so it cannot overshoot between points). One setting per curve, not per point (priority 2: simplicity).
- The curve is a Maya curve ramp (`MRampAttribute`) so a rigger sculpts it in the Attribute Editor. **The curve points are read from the datablock** (the ramp is an array of position, value, interp), and `core/CurveEval` evaluates them. The handoff evaluated through `MRampAttribute::getValueAtPosition` on a plug in `compute()`; that reads the scene graph during evaluation, which parallel evaluation guidance avoids, and it allocates.
- Risk to check when built: Maya's ramp widget draws its own interpolation, and `core/CurveEval` must match it closely enough that the widget does not lie. A test compares them at 100 positions per type. If `spline` does not match, the options are to draw our own curve widget or to drop `spline` for the widget's own.
- **The stock Attribute Editor ramp control does not work for this attribute (2026-12-10, GUI check).** The ramp is nested in the `channels` compound array, and Maya's `AEaddRampControl` splits the plug on dots and names its controls after the last part, so the editor drew an empty line. The module ships its own `AErigRemapTemplate` as `scripts/AErigRemapTemplate.mel` (Maya finds a template only as that global MEL procedure; `RigModules.mod` puts `scripts/` on the script path): a ramp graph per channel built straight with `gradientControl`. The attribute layout is unchanged, and a test holds the file's attribute names to `RemapAttr`. Rejected: moving the ramp out of the compound (it would have renamed public attributes), the template as a raw MEL string compiled into `Remap.cpp` (works without the module file, but awkward to edit and MEL inside C++), and a Python-only widget (not known to exist for a template; unchecked). Attribute Editor templates are the one allowed MEL exception (D98, 2026-12-10).
- **Tension with D75:** `twistRamp` is plain template `[position, share]` data, and a rebuild from the template drops anything a rigger sculpted in the scene. A sculptable ramp has the same problem, so a sculpt only survives by pasting it back into the template. The alternative is no ramp attribute: plain `curve` points edited in a Python UI, no Attribute Editor widget, and no widget-matching risk below.
- `getRigRemap` returns the channel JSON from the live ramp, to paste back into the template (the same pattern as `getRigPushOutCapsule`).
- Cost: per channel, a normalise, a short segment search over the points and one interpolation. One node per region, same granularity as the solver.
- Outputs: `outputs[i]` (double), by channel name. They feed a solver's `float` drivers (`"lidRemap_00_M_CON.blinkL"`), a `weights[]` consumer, or a plug path a template names. What should receive a remap output in the rig today is open question 5.

## 8. Authoring and debug visual (animators are involved)

The C++ side exposes commands and a draw node. The editor window belongs in mayadev (Python, `bmaya.maya_ui.theme`, D24); this design proposes it and does not make it.

- `cmds.getRigPoseSolver(solver)` returns the poses, drivers, targets and live weights.
- `cmds.setRigPose(solver, pose="raise90", capture=True)` captures the live drivers (and the `controlPose` snapshot) into the pose and writes the fixups from the **ghosts** below. Without `capture` it only creates an undefined pose of that name.
- `cmds.removeRigPose`, `cmds.renameRigPose`, `cmds.mirrorRigPose` (copies one pose to the other side's solver).
- `cmds.saveRigSolverPoses(solver, path)` and `cmds.loadRigSolverPoses(solver, path)` (save/load: the system owns the file).
- `cmds.showRigPoseSolvers(namespace="skel")` and `cmds.hideRigPoseSolvers(...)`: a temporary display like the push-out display, not part of the rig. For each target it makes a **ghost**: a transform that follows the target's would-be frame at the current weights, which the animator moves to author the fixup. `setRigPose(capture=True)` reads each ghost's offset from that frame.
- **Visualizer:** the existing `rigDraw` locator (D93) draws the poses. A matrix driver pose is a small frame at the driver, labelled with the pose name and brightened by its live weight; a float driver shows a bar per pose on its axis. If `rigDraw` cannot draw text, the label is a small addition to it, not a new node.
- Typical animator session: pose the rig, `setRigPose("raise90")` creates it, move the ghosts, `setRigPose("raise90", capture=True)`, pose a second time for the combo, `capture` stores the residual, `saveRigSolverPoses`. The poses can then be named in a template and rebuilt. Nothing is keyed.

### 8.0 Capture from the target controls (2026-12-10)

An animator poses the target's own control rather than moving a ghost: `setRigPose(capture=True, fromControls=True)` takes each control's local matrix as the offset (`world = local * OPM`, the frame a ghost sits on), composes it onto the live fixup, and puts the control back to rest in the same undo step so it is not counted twice. See the D98 amendment of 2026-12-10 for the refusals (a ghost and a control both moved, a locked, keyed or driven offset channel) and for `getRigPoseSolverCandidates`. Not built: putting a target's control at a pose's stored fixup.

### 8.1 Built in step 4 (2026-12-10)

`setRigPose(capture=True)` with no `fixups` reads the ghosts (the fixups it records are the live fixup moved by the ghost's transform, so a second pass refines the first), zeroes their own translate, rotate and scale (the ghost does not move in the world: the fixup now holds the offset and the ghost's frame follows it), and stores a `controlPose` snapshot of the driver controls' channels unless `controlPose` is given. `showRigPoseSolvers` makes one orange `rigControlNode` ghost per fixup target (its `offsetParentMatrix` is the rest of the plug times the fixup's output) and one `rigDraw` per solver, with `frameWeight`, `frameLabel` and a bar style added to `rigDraw` (all generic: it still knows nothing of solvers; the weights are connected from the solver's `weights[]`). The draw is a snapshot of the poses, so the editor shows again after an edit; a ghost that exists is kept where it is. A matrix pose is a frame placed by `rest * spaceRest^-1 * motion` and the space's live world; a float pose is a bar along the driver control's X with the largest value 10 units out. Checked in a GUI Maya on 2026-12-10 (screenshots at weight 0, 0.5 and 1, the float bar framed): a frame's colour darkens as well as fades with its weight, because alpha alone over the viewport's grey read the same at half and full weight; the label is 16 px; the ghost's default radius is 1, the size of a control with no scaling.

### 8.2 Editor window (proposal for mayadev, not built)

Belongs in mayadev (`bmaya.maya_ui`, Qt, `bmaya.maya_ui.theme`: dark, flat, icons, no ad-hoc colours; full module paths, no import aliases). A dockable "Pose Solvers" window. This repo makes no change for it beyond the commands below, and mayadev's `docs/rigmodules.md` gains them when it is built.

Layout, left to right:

- **Solver list** for the active rig's namespace (`rigmodules.query` finds the rig; solvers are `cmds.ls(type="rigPoseSolver")` in its namespace). A solver row shows its name, mode and status (`idMismatch` or a solve error in red).
- **Pose list** for the selected solver, from `getRigPoseSolver`: name, kind (base, combo, undefined), the live weight as a bar. Buttons: Add (`setRigPose`), Remove (`removeRigPose`), Rename (`renameRigPose`), Mirror to... (`mirrorRigSolverPose`, enabled when the solver has a `mirror` twin, found by the L/R side of its name).
- **Pose detail:** a read-only table of the drivers' values and each target's fixup; the pose's combo parents; Go to pose (writes the pose's `controlPose` onto the controls through the existing pose commands); Capture (below).
- **Toolbar:** Show ghosts and Hide ghosts (`showRigPoseSolvers`, `hideRigPoseSolvers`), Save and Load (`saveRigSolverPoses`, `loadRigSolverPoses`, the system's `poses/` folder), and Refresh.

Workflow in the window: pick a solver, Show ghosts, pose the rig (or Go to pose), Add pose, Capture (location), move a ghost, Capture again (fixup), Save. Capture is always one command with `capture=True`; a combo adds `combo=[...]`. After any edit the window calls `showRigPoseSolvers` again so the draw shows the new poses. Closing the window calls `hideRigPoseSolvers`, since the display is not saved with the rig.

Commands the window calls: `getRigPoseSolver`, `setRigPose`, `removeRigPose`, `renameRigPose`, `mirrorRigSolverPose`, `saveRigSolverPoses`, `loadRigSolverPoses`, `showRigPoseSolvers`, `hideRigPoseSolvers`, and the existing rig query and pose commands for Go to pose. It would call no node plug directly. Open points for the author: whether Go to pose belongs in this window or the animation pose tools; whether a combo's parents are picked in a dialog or by multi-select in the list.

## 9. Export, pose libraries, versioning, mirror, inverse

- **Export (D46 open):** the engine can evaluate the same pose file, since the run-time maths is a kernel, a N x N multiply and a TRS sum. The file is the contract, and `K^-1` is derived on load, not stored. The `rigPoseSolver`'s weights and the fixup matrices are the values to bake.
- **Pose libraries and animation:** nothing in the solver is keyed. Fixups ride in the plug's delta chain, so a saved pose or clip sees only the driver and control channels it did before, and retargeting reads the final transform. A pose file carries a `version`; the loader upgrades older ones.
- **Names are public API:** a pose name, a driver id, a target id, a channel name in `remaps`. Renaming any of them breaks pose files. `renameRigPose` rewrites the file and the node's stored JSON together.
- **Inverse (D41):** the solve is not closed-form invertible (the fixup depends on drivers through an N x N solve), so the module says it has no inverse and `RigInverse` runs `rigFixup` forward after the target's constraint delta, as it does a push out. To confirm against `RigInverse` when built, not assumed here.
- **Scale (D94):** fixup translations are scaled by the parent socket's uniform scale factor, so a scaled Layout scales its fixups. Rotation and the weights are unchanged.
- **Expression joints (D45):** face expressions come from blend shapes. A face region's `weights[]` drive blend shapes; `rigFixup` must not target an expression joint. Head and neck layering is allowed.
- **No stored offsets (D27):** the pose data is authored data in a file and a string attribute, never a per-control stored offset. Checked at sign-off.
- **mayadev:** no rename or reshape of an existing command, flag or return value. New commands only. A new mayadev editor window is proposed, not made.

## 10. What changed from the handoff

Kept: stateless weights per pose, `[0, 1]` outputs, per-region nodes, combos driven by parents, JSON in and out, one node for the 1D remap, no allocation in `compute()`, Maya matrix convention, the C++ naming prefixes.

Changed, and why:

- **Not a module.** The handoff gave the nodes `aModuleType`, `aParentModule`, `createModule()` and a `ModuleArgsVariant`. These are stages in the per-plug chain, like `rigConstraint` and `rigPushOut`, built from top-level template lists (`poseSolvers`, `remaps`). They have no child plugs or sockets.
- **Weights from a solve, not a per-pose falloff** (section 4). Needs a small LU, no Eigen. Eigen would be a new dependency and is not needed.
- **`core/` cannot use `MMatrix`** (`core/` includes no Maya). The core structures use plain doubles; search `core/` for an existing matrix, quaternion and TRS helper before writing one.
- **Combos by product only**, with no `SmoothMin` and no `comboPower`, and base poses only as parents.
- **No per-pose softness** and no `translationScale` outside the `full` metric.
- **The solver outputs fixup matrices as well as weights**, which is the requirement the handoff did not cover (it only produced blendshape weights).
- **The ramp is read from the datablock**, not through a plug in `compute()` (section 7).
- **Output array elements** are created at build, by making the output plugs, so `compute()` only writes in place. Whether Maya keeps an element alive in the datablock without a connection must be checked on the first build, not assumed.

## 11. Open questions (they change the build)

1. **Weight model:** the solved RBF above (exact at each pose, may overshoot, small LU at configure) or the handoff's falloff (no solve, simpler, a pose never reaches exactly 1 when neighbours overlap). Recommended: solved.
2. **Chain order:** constraint, fixup, push out (recommended) or the author's "last" (fixup after push out).
3. **Combos:** additive residuals with an automatic capture (recommended) or a combo that takes over from its parents (parents scaled by `1 - w`), which breaks the "weights are independent" property.
4. **`controlPose` in the pose file:** keep it, so the editor can return to a pose (recommended), or leave poses to be re-posed by hand.
5. **Remap outputs (answered):** a remap output may drive a non-keyable 0..1 attribute on a module, a texture value or a solver's float driver, named by a plug path in the template. Few consumers exist today; the node is kept simple so it is useful later.
6. **Pose file home:** a `poses/` asset folder beside `rigs/` with a hash stamp (recommended, section 6), or a path beside the template.
7. **Remap curve:** a sculptable `MRampAttribute` (asked for, but a rebuild drops the sculpt unless pasted back, section 7) or plain template points edited in a UI.

Decisions to write at sign-off (no decision covers them today): pose-file format and home, combo semantics, list and chain position, pose-set mirroring, `rigRemap`, save/load commands, and the node-name suffix (these use `CON`, as the push out did). D36 asks for one `bench` run per new node, and the current rig is already 1.6 to 1.67 times the native floor against a 1.5 guard, so the run is also a check on the budget these nodes spend.

## 12. Maintenance surface, gate and tests

Adds: three node types, three `core/` pairs plus `CurveEval`, two template lists and one pose-file format, about ten commands, one `rigDraw` extension, one `PoseSolverScene` in `shared/`. No change to an existing command or file format.

Tests (written at push, `tests/CLAUDE.md`):

- `core`: kernel and LU (identity at poses, zero at other poses, coincident rejected), combo product, residual capture, TRS blend (0 is identity, 1 is exact, two poses add), JSON round trip and every strict error, duplicate-key detection, mirror reflection, `CurveEval` against hand-worked values and against `MRampAttribute` at 100 positions.
- `tests/maya`: node contract classes (`ModuleContract`-style for the nodes), a chain with constraint, fixup and push out, build with no pose file, with an undefined pose, `saveRigSolverPoses`/`loadRigSolverPoses` round trip, mirror, loop refusal, one fixup per plug, inverse forward run, show/hide ghosts, a docs example.
- Gate step 5: instances in the perf rig (`tools/perf/perf_scenes.py`) in the same change and one `bench` run, as for a new constraint type. The target is the 30 fps / 1.5x floor in `tests/README.md`.
