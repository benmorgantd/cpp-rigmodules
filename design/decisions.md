# Design decisions: cpp-rigmodules

Running record of design decisions for the Maya C++ rig system. Before proposing architectural changes, read the Index below and then the entries it points to for the area you are changing. The file is long, so do not read all of it. Update it when a decision is made, changed, or reversed.

Source: compiled on 2026-11-04 from the Project memory for "Maya Rigging Modules". It records what was decided, and only records a reason where one was stated. Entries marked **Rationale not recorded** need the author to fill in the why. Where this file and the code disagree, the code wins. Flag the difference.

Status key: **Decided** (in use), **Leaning** (direction chosen, not built), **Open** (unresolved), **Reversed** (replaced by the later decision it names, kept for history).

---

## Index

One line per decision, in number order. Read the entry itself before changing anything it covers. Status is the entry's own **Status:** line. The entries are in `design/decisions/`, one file per area, in number order. The File column says which.

| D | Decision | Status | File |
|---|---|---|---|
| D1 | Nodes are the rig's brain, DAG inheritance is off | Decided | [foundations](decisions/foundations.md) |
| D2 | Joints are the main input, JSON is the template | Decided | [foundations](decisions/foundations.md) |
| D3 | Module inputs are world-space matrices | Decided | [foundations](decisions/foundations.md) |
| D4 | Child plugs and sockets define module attachment | Decided | [foundations](decisions/foundations.md) |
| D5 | Two-pass rig build | Decided | [foundations](decisions/foundations.md) |
| D6 | DAG parenting works | Decided | [foundations](decisions/foundations.md) |
| D7 | Shared attribute names live in `Constants.h` (`RigAttr`) | Decided | [foundations](decisions/foundations.md) |
| D8 | Reuse before writing new helpers | Decided | [foundations](decisions/foundations.md) |
| D9 | Where node creation names live | Open | [foundations](decisions/foundations.md) |
| D10 | Priorities for trade-offs | Decided | [foundations](decisions/foundations.md) |
| D11 | Design for future needs before they are built | Decided | [foundations](decisions/foundations.md) |
| D12 | New modules are gated | Decided | [foundations](decisions/foundations.md) |
| D13 | Maya-free core plus thin plugin layer | Decided | [foundations](decisions/foundations.md) |
| D14 | Code style and naming | Decided | [foundations](decisions/foundations.md) |
| D15 | Joint markup replaces joint names in templates | Decided | [foundations](decisions/foundations.md) |
| D16 | String attributes on nodes store JSON | Decided | [foundations](decisions/foundations.md) |
| D17 | Read-phase validation before any scene change | Decided | [foundations](decisions/foundations.md) |
| D18 | createRigFromTemplate takes its joints by name and owns the rig namespace | Decided | [foundations](decisions/foundations.md) |
| D19 | Commands take the same socket ids as templates | Decided | [foundations](decisions/foundations.md) |
| D20 | mayapy test suite with data-driven expectations (amended 2026-11-27: parallel mayapy workers, files merged by subject, template errors and pose checks as data; amended 2026-12-01: filtered suite per commit, full suite and new tests at push, runs only in `maya-runner`) | Decided | [foundations](decisions/foundations.md) |
| D21 | User docs in `docs/`, design docs in `design/` (amended 2026-12-01: docs pass once per branch at push, process in `docs/CLAUDE.md`, `CLAUDE.md` split by folder) | Decided | [foundations](decisions/foundations.md) |
| D22 | `maya/` grouped by role: modules, commands, nodes, shared | Decided | [foundations](decisions/foundations.md) |
| D23 | All C++ under `cpp/`, with its project | Decided | [foundations](decisions/foundations.md) |
| D24 | mayadev depends on RigModules, never the reverse | Decided | [foundations](decisions/foundations.md) |
| D25 | Controls carry markup, and tools find them by traversal | Decided | [controls](decisions/controls.md) |
| D26 | Every control shape is a fillable mesh, with one orientation convention, and per-rig shape files | Decided | [controls](decisions/controls.md) |
| D27 | Space switches match through the control's values, with no stored offsets | Decided | [controls](decisions/controls.md) |
| D28 | Modules and constraints mirror through the template, by side swap | Decided | [controls](decisions/controls.md) |
| D29 | The asset owns its namespace, its rig variants and its files | Decided | [assets](decisions/assets.md) |
| D30 | mayadev stays the pipeline repo, and rigs build anywhere before an asset exists | Decided | [assets](decisions/assets.md) |
| D31 | Orient and Point constraints take one component from the driver, on one `rigConstraint` node (amended 2026-12-02: `Twist` takes only the driver's twist, the position and scale are the parent's) | Decided | [controls](decisions/controls.md) |
| D32 | Shots reference published rigs, which are read only (amended 2026-12-01 by D81: no built rig file is published, so the rig is built from a publish; how a shot holds it is open) | Decided | [data](decisions/data.md) |
| D33 | The release version and format versions are separate, and updates never need a bake | Decided | [data](decisions/data.md) |
| D34 | The animation interface is the keyable channels, with rests set by the build | Decided | [controls](decisions/controls.md) |
| D35 | Weight files are keyed by joint markup, mesh id and topology hash | Decided | [data](decisions/data.md) |
| D36 | Rigs are optimized for parallel evaluation, and the goal is set against Maya's native floor | Decided | [foundations](decisions/foundations.md) |
| D37 | Control drawing stays an MPxDrawOverride, with cached bounds and a callback-kept selection set | Decided | [controls](decisions/controls.md) |
| D38 | The build makes three display layers, found by message attributes on the rig root | Decided | [assets](decisions/assets.md) |
| D39 | The build makes selection set hierarchies for controls and skin joints, found by markup | Decided | [assets](decisions/assets.md) |
| D40 | A module owns its controls' rotate orders, and the build locks them | Decided | [controls](decisions/controls.md) |
| D41 | Controls are restored from joints by a module-owned inverse, with USD joint files and a pose-format sidecar | Decided | [data](decisions/data.md) |
| D42 | Control data is the primary pose and animation library, and joint data is for remaps and the engine | Decided | [data](decisions/data.md) |
| D43 | The build makes `rig_all` over the rig and `mesh_grp` for the model, found by message attributes on the rig root | Decided | [assets](decisions/assets.md) |
| D44 | The art stages before the rig are file types with a status, not a second container | Leaning | [assets](decisions/assets.md) |
| D45 | Face expressions come from blend shapes, and blend shape targets are asset data | Leaning | [assets](decisions/assets.md) |
| D46 | After the IK limb: a pose-driver with a marker spec, then the face module, and overlap only on request | Leaning | [modules](decisions/modules.md) |
| D47 | mayadev menu tools name a function by readable id, and their files are checked and versioned | Decided | [pipeline](decisions/pipeline.md) |
| D48 | One launcher starts and ends Maya: `python/mayalaunch`, beside `rigmodules` | Decided | [pipeline](decisions/pipeline.md) |
| D49 | mayadev UIs are thin Qt views over headless view-models and workflows | Decided | [pipeline](decisions/pipeline.md) |
| D50 | The active rig panel is a launcher over the existing pose tools, with one new query for spaces | Decided | [pipeline](decisions/pipeline.md) |
| D51 | The library browser is a searchable view over control data, with sources, masks and file metadata | Decided | [pipeline](decisions/pipeline.md) |
| D52 | Two-bone IK: a `TwoBoneIk` limb with a matched IK/FK switch and module-owned spaces | Decided | [modules](decisions/modules.md) |
| D53 | Module source files and classes end in `Module`: `FkChainModule` | Decided | [modules](decisions/modules.md) |
| D54 | An asset holds skeletons, rigs and looks; a look replaces the variant | Decided | [assets](decisions/assets.md) |
| D55 | An attachment follows another rig through `parent:` ids, with no attach node | Decided | [assets](decisions/assets.md) |
| D56 | Ribbon module: a virtual ribbon with ik controls, tweakers and stateless twist (amended 2026-12-01: D89 replaces the branch-picking twist) | Leaning | [modules](decisions/modules.md) |
| D57 | Control placement is derived from the bind joints, with no control joints in the skeleton | Decided | [modules](decisions/modules.md) |
| D58 | One naming convention for joints, controls, modules and constraints: `<camelCaseName>_##_<L|R|M>_<JNT|CTRL|MOD|CON>` | Decided (meshes added by D69) | [assets](decisions/assets.md) |
| D59 | TwoBoneIk and Ribbon template keys for defaults, orientation and an FK layer | Decided | [modules](decisions/modules.md) |
| D60 | The build is faster through parallel compiles and two precompiled headers, not by splitting the project | Decided | [foundations](decisions/foundations.md) |
| D61 | The Asset Editor is a dockable asset context over files, markup and shapes | Decided | [assets](decisions/assets.md) |
| D62 | Limb: one module that runs the TwoBoneIk and Ribbon solves with one continuous ribbon. Reversed by D80: removed 2026-11-27 (D80 phase 3) | Reversed | [modules](decisions/modules.md) |
| D63 | `constraintWeight`: a baked 0..1 blend from "follow the parent" to the full constraint (amended 2026-12-02: removed, replaced by a weight per driver, D90) | Decided | [controls](decisions/controls.md) |
| D64 | `smoothSkinWeights`: neighbor-average smoothing on a working set, built to be a brush later | Decided | [skinning](decisions/skinning.md) |
| D65 | The skin weight brush: one context for every skin painting command, falloff over the mesh surface | Decided | [skinning](decisions/skinning.md) |
| D66 | Rest-match brushes: paint weights in a pose so the mesh goes back towards its rest deltas or edge lengths | Decided | [skinning](decisions/skinning.md) |
| D67 | Attribute and node type names: RigAttr, Maya's static MObjects, MayaAttr, MayaNodeType; the rig root's children attribute removed | Decided | [foundations](decisions/foundations.md) |
| D68 | A look build never fails over weights: marked meshes with no file bind rigidly to the topmost skin joint | Decided | [assets](decisions/assets.md) |
| D69 | Meshes are named by the convention too, with the suffix `GEO`: `body_00_M_GEO` | Decided | [assets](decisions/assets.md) |
| D70 | A look build survives a changed skeleton, mesh or weights: the hash is a status, a fallback ladder (loaded, folded, rigid) with a JSON report replaces `ignoreSkeletonHash`, a skeleton has one root, and gates move to publish. Phase 1 built; no weight transfer; gates not built | Decided | [assets](decisions/assets.md) |
| D71 | FkHierarchy: a separate module that builds an FK control for every joint under one root (optional terminators), with sockets named from joint markup. FkChain is unchanged. Built 2026-11-23 | Decided | [modules](decisions/modules.md) |
| D72 | Pose blend: `loadRigPose` `blend` (a weight from 0 up: 0 to 1 lerps, past 1 adds more of the pose's offset from rest; amended 2026-11-24: no negative weights) from a `blendReference` pose file, in `core/PoseBlend`. RigModules side built; the mayadev slider is not | Decided | [pipeline](decisions/pipeline.md) |
| D73 | Markers: placed points that follow a joint, in a `markers.json` of their own, stamped on the rig and on animation | Decided | [data](decisions/data.md) |
| D74 | ReverseFoot: a foot module on a Limb, with roll, pivot and toe channels (five pivots: the toe pivot is the ball of the foot, 2026-11-25), an FK toe, a blend driven by the limb (`ikFkDriver`) and an inverse that solves `footRoll`, `bank` and `toeTap` ("subtract the sidecar", read in the handle's space, a per-Limb pre-pass in the sweep, the match with a raised foot, and `setRigIkFkBlend` matching the toe both ways through the foot's own match outputs, 2026-11-25; the `ik` and `ankle` plugs carry the foot and toe FK controls for their DAG parents, 2026-11-26; amended 2026-12-01: an always-on heel lift and toe tap when the hips rise past the leg's reach) (amended 2026-12-01: the channels move to the TwoBoneIk's IK handle and the foot control goes, D85) | Decided | [modules](decisions/modules.md) |
| D75 | `twistRamp`: a template-set `[position, share]` ramp for how much of the fk roll each Ribbon (`fkStyle`) or Limb ik control takes. Default 1:1. Not a channel. Amends D59 and D62. Built 2026-11-25 | Decided | [modules](decisions/modules.md) |
| D76 | Machine learning on the animation formats (mocap solving, blending, tweening) fits the design with no plugin change: models work in joint space, and a non-ML key reducer is the baseline. Exploration, not built | Open | [data](decisions/data.md) |
| D78 | Every control and every bind joint a module solves is a socket, so it is a valid constraint driver and child plug target whether or not it can be a DAG parent. First step: the Ribbon's `bind_<n>` and `fk_<n>` sockets, named as the Limb's. Built 2026-11-26; the audit of the other modules is not. A DAG fallback for matrix-only `parentStructure` parents was rejected 2026-11-26; the author wants a strict `dagParent` (fails on a matrix-only socket, every control a DAG socket) and an optional `matrixParent` that defaults to it. Built 2026-11-26: `parentStructure` is the DAG parent (a socket with no control fails), `matrixParentStructure` the matrix parent, `rigControlNode.shown` replaces `visibility` for the ik/fk blend. GUI redraw not verified | Decided | [modules](decisions/modules.md) |
| D79 | Push out: a `PushOut` entry in a flat `collisions` list (after the constraints) keeps one control's plug out of one capsule (a joint-relative offset, `radius`, `halfLength`), closed form, stateless, translation only. A temporary display shows the capsule and reports it for the template. Replaces the D77 collision design, parked on the `collision` branch (tag `collision-archive`). Built 2026-11-26 on `pushout`, perf rig and `bench` not yet | Decided | [modules](decisions/modules.md) |
| D80 | Signed off and phases 1 to 3 built 2026-11-27 (the anchored Ribbon, channel hosting, parity with the Limb; `ikTarget` on TwoBoneIk, a foot on a TwoBoneIk; the Limb deleted, its fixtures, goldens and perf rig moved, a `Limb` entry a read-phase error), phase 4 (solomon, then `bench`) not: replace the Limb with a `TwoBoneIk` and a `Ribbon` in an anchored form (`anchorJoints`, plugs `start`, `mid`, `end` on the TwoBoneIk's joint sockets, one curve through the elbow; Limb's end rules and sharp corner become the arguments `startAnchorRotation`, `endAnchorRotation` and `bendSoftness`, neutral by default and set by a limb's template, so the Ribbon stays generic; three anchors only), with the ribbon's end ik controls dropped, its channels hosted on the TwoBoneIk's settings control, `ikTarget` moved to TwoBoneIk, both inverses kept, and existing templates edited by hand. Design: `limb-split.md` | Decided | [modules](decisions/modules.md) |
| D81 | A rig is built from an explicitly named rig and look publish, never from a built file: a publish holds everything its build reads (markers included), the version is the publish id with a computed ordinal and optional label, and an old publish rebuilds through the D33 update tables. Amends D32 and D70. Design: `published-builds.md`. Not built | Decided | [assets](decisions/assets.md) |
| D82 | An fkStyle Ribbon takes its end twist from a control-less `endFollow` input (set through `matrixParentStructure`, `"neck.endFollow": "head.start"`), so the head's twist reaches the neck without a cycle: a blind output array lets the head hang from `neck.end`. The inverse holds the restored twist on the head and puts the residual on the end tweaker. Built 2026-12-01 in steps 1 to 5 on `ribbon-end-follow`, `bench` not yet. Design: `ribbon-end-follow.md` (amended 2026-12-01: D89 replaces the branch-picking twist with an additive `endTwist`) | Decided | [modules](decisions/modules.md) |
| D83 | `bakeDeltaMushToSkinCluster`: bake Delta Mush volume preservation into a classic linear `skinCluster` across synthetic skeleton poses | Decided | [skinning](decisions/skinning.md) |
| D84 | Mocap reaches a rig as a retargeted JointClip: plain Python readers (`rigmodules.mocap`, CMU ASF/AMC first) make a `SourceMotion`, and a rotation retarget writes the rig's own joints (rest, markup and bone lengths kept) from the source's world rotation since rest, a stored per joint bind pose match and a root scaled by the heights' ratio. A `RetargetProfile` is kept per rig and source. First slice built 2026-12-01 on `mocap-retarget`, no foot locking, BVH or fingers. Design: `mocap-retarget.md` | Decided (author, 2026-12-01) | [data](decisions/data.md) |
| D85 | The ReverseFoot's 11 channels are hosted on its TwoBoneIk's IK handle through its existing `ik` plug (as the Ribbon's `settings` plug hosts its channels), and the foot has no control of its own: the foot control, its `foot` socket, `controlName` and `ikVisible` are gone. Amends D74. Saved poses on the old foot control do not load. Design: `reverse-foot.md` | Decided (author, 2026-12-01) | [modules](decisions/modules.md) |
| D86 | An `fkStyle` Ribbon's first ik control can follow its own matrix parent through an optional control-less `ikStart` input (set through `matrixParentStructure`), so a pelvis wiggles the lower ribbon without turning the torso from the bottom up. The fk chain, base curve and the other ik controls keep following `start`. Extends D59, follows D82. No control, channel or socket renamed. Design: `ribbon-ik-start.md` (amended 2026-12-01: the source's twist runs along the ribbon; D89 replaces the branch-picking twist with additive offsets) | Decided (author, 2026-12-01) | [modules](decisions/modules.md) |
| D87 | SingleJoint: a module whose last control drives one joint, with optional `leadControls` above it (default none), so a COG sits above the pelvis control and the spine and legs hang from the pelvis alone. Sockets are FkChain's names. `solveChain` takes a `firstJointSlot` for joint-less leads. Rejected: `leadControls` on FkChain | Decided (author, 2026-12-01) | [modules](decisions/modules.md) |
| D88 | Ribbon `ribbonStretch` (drafted as `stretch`; amended 2026-12-01: renamed because the TwoBoneIk host already has `stretch`, and the first and last socket follow the end joints below 1): a 0 to 1 channel (default 1 = today's behaviour, appended as channel 17) that blends the bind joints from the live spacing to their rest arc spacing along the live curve, like an ik spline without stretch. Overshoots past the end when the curve is shorter than rest, and scales the volume term by the same blend. Plain and anchored forms. Rejected: scaling `bindU` by the chord ratio. Design: `ribbon-stretch.md` | Decided (author, 2026-12-01), steps 1 and 2 built | [modules](decisions/modules.md) |
| D89 | Ribbon `startTwist` and `endTwist` are additive angle offsets, blended linearly from the start to the end and not wrapped, replacing the branch picker that did nothing below 180. Amends D56, D82, D86. Rejected: keeping the picker as a second channel | Decided (author, 2026-12-01), built, full suite passed 2026-12-02 | [modules](decisions/modules.md) |
| D90 | A constraint has a weight per driver, kept on the node for one driver and on keyable `space_<label>` control channels for two or more. The control's own parent takes what the weights leave, a driver is a socket or any control, and the `space` enum, `activeDriver` and `constraintWeight` are gone. Amends D63, D31, D34, D27, D17, D41, D78. Phases 1 (the plug path), 2 (add and remove driver, last only; `getRigConstraints`) and 3 (`getRigConstraintCandidates` and a loop check from Maya's dependency graph) built, and phase 4a (a slot override on FkChain and FkHierarchy: drivers owned by the module; D91 added the TwoBoneIk and own-module drivers). Rejected: a selector enum beside the weights, a required weight of 1. Design: `control-constraints-implementation.md` (amended 2026-12-02: a driver is a catalog entry, D91) | Decided (author, 2026-12-02) | [controls](decisions/controls.md) |
| D91 | A module publishes a driver catalog (`driverName`, `driverWorld`, `driverRest`: every control, bind joint and parent socket), and a driver is `module.name`. A same-module driver is resolved inside the compute with a `core/` cycle graph over the module's own slots, so a module can constrain its own controls. No control depends on its children. Amends D90, D78. Rejected: a control selector as a second form, a joint-only path, the whole-rig graph. Design: `driver-catalog.md` | Decided (author's direction, 2026-12-02), built (amended 2026-12-02: the catalog holds controls and sockets stay on `outputSocketMatrix`, and a same-module driver must name a lower slot, with no graph; a TwoBoneIk's FK lower and end controls take slot overrides that move the FK pose only, and its IK handle, pole and settings are refused as `targetControl`; the inverse follows own-module drivers and the foot's toe FK entry, and reads a limb FK or Ribbon end entry as no motion with a warning) | [controls](decisions/controls.md) |
| D92 | An anchored Ribbon may hold one or two bind joints at the mid anchor, found by position and list order (the first belongs to the upper side, the second to the lower), so a limb's corner can be hard and `bendSoftness` rounds it; the mid control takes the bisector frame. Amends D80 and its no-stacking rule (from D62). Rejected: two plain ribbons per limb, `bendRoundness` back, a per-joint side key. Design: `stacked-mid-joints.md` | Built (author's direction, 2026-12-03) | [modules](decisions/modules.md) |
| D93 | Skeletons are made from guides: placement rigs (point, chain, limb, aim) saved as `guides.json` beside the skeleton, that create named, marked, consistently oriented joints. Guides never enter a rig, feed a module's rest or read a template. Rejected: pins feeding module rests. Deferred: guides helping write templates. Design: `skeleton-guides.md` | Decided (author, 2026-12-04), phases 1 to 4 built (core solve and file, the node and scene, curve chains, mirror, the Asset Editor tab), phase 5 (starter presets) not built (amended 2026-12-04: phase 1 choices where the page was silent; orientation rules agreed, planar chains bend on Z after the first joint, one shared roll per chain, three kinds, presets; second review: zero orient on leaves, renumbering, count by attribute callback, marker guides, presets in a content folder, templates from guides deferred; third review: skeleton creation updates joints in place, matched by name, and reports what it would undo; guides stay one way, no guides from a skeleton; 2026-12-04 phase 2c: a separate `rigDraw` locator draws the guides, reusable for rig debug drawing; 2026-12-04 phase 3d: `mirror` makes a pinless Right follower that solves the Left guide's pins mirrored, is not stored, and bakes into its own guide when mirror is turned off; `duplicateRigGuide`; 2026-12-04 ribbon fix: a chain takes an optional `startIndex`, and a limb's ribbon is two chains, the second numbered on from 3 and hung from the middle joint; 2026-12-04 viewer review: a joint count change keeps the chain's length by resampling its pins, `setRigGuideDisplaySize`, a lighter plane; 2026-12-04 phases 2 to 4 built: the file commands, `createRigSkeletonFromGuides`, `createRigMarkersFromGuides`, `getRigJointPlanarity`, the `RIGMODULES_GUIDES` presets folder, and mayadev's `guides` file type and Guides tab; phase 5 starter presets not built) | [assets](decisions/assets.md) |
| D94 | A rig scaled through its Layout scales every module: each module derives one uniform scale factor from its parent socket's world matrix against the rest, scales its rest lengths and offsets by it and writes it onto its joints. TwoBoneIk in IK, an anchored Ribbon on it and Aim fail today. Rejected: scale through the DAG (D1), non-uniform scale | Decided (author, 2026-12-07), not built. Known-bug test: `tests/maya/known/test_rig_scale.py` | [modules](decisions/modules.md) |

---

## Open items

Checked against the repo on 2026-11-18. Items that were finished are not listed: the `compute()` review (2026-11-11), the pre-module checklist (weight commands, animation interface and tools, version update tables, channel naming, the IK limb: D33, D34, D35, D52), mirroring poses and animation (D34, D51), the selection highlight cost (D37), and the `python/` package and `.mod` files (D24, D30).

- **D9:** where node creation names should live.
- **D13:** `core/` and `maya/` are split by folder, but `core/` is not yet its own library and has no tests that run without Maya.
- **D29, D30:** the template authoring UI (after a module interface query), building a second variant into a namespace, the publish step, the out-of-date check, and a Perforce adapter when a project uses Perforce.
- **D29 (potential):** asset GUIDs for references between assets, if renames and moves become common. Not needed now: ids are relative to the projects root, so they survive branching. See "Potential TODO: asset GUIDs" in `asset-model.md`.

- **D29, D30 (asset editor, New > Rig):** the workflow asks for a template file first, which is backwards for an asset that has none yet. Offer a starting point instead: a generated simple template (one FkChain per joint in the skeleton) or an empty one, with browsing to an existing file as the third choice. Noted 2026-11-22; needs a design pass (generation rule for branching skeletons, where the generated file is saved) before building.
- **D55 (attachment layout):** an attachment whose child plugs all take `parent:` sockets still gets `layout_00_M_MOD` and its 3 controls, which nothing uses (`RigBuild.cpp`, `makeLayoutPlan`). Noted 2026-11-22. Add a template key (`"layout": false`, name to be decided) that skips the layout, and have validation reject any `layout_00_M_MOD.*` id or unlisted child plug (which defaults to the layout) when it is off. The alternative, skipping it automatically when nothing refers to it, was set aside in favour of the explicit key. Needs a design pass and an amendment to D55 before building. Also affects building a prop without its parent.
- **FkChain (branching):** answered by D71 (2026-11-23): a separate `FkHierarchy` module, not an extension of FkChain. The design is `design/fk-hierarchy.md`, with every question answered and sign-off pending. Built 2026-11-23. The tommygun asset (`root_00` with five children) is the first use, and its template is the author's to change.

- **D71 (consolidate the FK solves):** FkChain's `solveFkChain` and FkHierarchy's `computeHierarchyOutputs` do the same walk, and a chain is a tree where each control's parent is the one before it. If FkChain gets a `controlParentIndex` (`-1`, `0`, `1`, ...) the two can share one solve, and `ModuleInverse::solveChain` already takes a parent index, so its chain branch could go too. Noted 2026-11-23 as likely, not decided. Before doing it: FkChain would gain an attribute and need a rebuild (a saved rig has none, and no migration is promised, D24); the chain's loop would pay for a parent lookup and the scratch vector, so run the D36 benchmark on it; and its goldens and inverse tests must pass unchanged. FkHierarchy kept a separate solve so FkChain's hot loop did not change when it was built.

- **D79 (push out a whole chain or ribbon):** `PushOut` targets one child plug, and an FkChain has only `start`, so it cannot keep each control of a chain out of a capsule (the `index_<n>` ids are D78 sockets, which drive but cannot be targeted). The author shelved this on 2026-11-26 as a separate, later constraint type: a virtual spline that stays out of a collider shape and then deforms a Ribbon or an FK chain. Not an extension of `PushOut`. Needs a design pass first, and as a new constraint type it needs perf rig instances and one `bench` run (D36). Workaround now: one FkChain per pushed control.

- **D94 (rig scale):** decided, not built. TwoBoneIk (IK), the anchored Ribbon on it and Aim do not follow a scaled Layout. The known-bug test is `tests/maya/known/test_rig_scale.py`. Open: why the ReverseFoot rig's Ribbon bind joints stay at scale 1 in FK while `ribbon_arm` passes.

- **D90, D91 (follow-ups found at the push pass, 2026-12-02):**
  - **Performance (D36):** the complex x20 scene runs at 14 fps and 1.8 times the floor (floor 26 fps), measured on the branch with energy saver off. The targets are 30 fps and 1.5 times. The author says the rate has been falling as the rig grew, so this is expected and not a regression of this branch, but no `main` bench was taken to confirm it. The x50 pair was not run.
  - **Gallery:** `11_front_mirrored_arm`, `12_top_mirrored_arm` and `13_persp_mirrored_arm` render blank (the log says the arm built and mirrored). No `main` gallery was taken, so whether this is new is unknown. Look at the camera framing in `tests/viewport/gallery.py` first.
  - **Inverse:** a TwoBoneIk limb FK entry and a plain or fkStyle Ribbon's end entry read as no motion and warn. An anchored Ribbon's interior entries and an fkStyle Ribbon's end entry as drivers have no test.
  - **Code review leftovers:** the parent delta and the blend are written in `SlotOverrideScene.cpp`, `Constraints.cpp` and `TwoBoneIkModule.cpp` (share one helper); `parentSlot` and `findChildPlugParentMatrix` are shareable; some `MStatus` returns in `Constraints.cpp` are unchecked. The slot-driver vectors in the module computes stay empty, so they do not allocate unless a control has a driver.
  - **mayadev:** the Add Driver menu needs search, a tree grouped by module and a bounded popup (`control-constraints-mayadev-proposal.md`); `tests/asset/test_maya_asset_tools.py:1572` still has the old `"socket"` template key; the rig panel's GUI check passes, but it does not release a weight slider, so the crash fix (deferred reload) has only the offscreen view tests behind it and needs a hand check in a real session; `docs/rigmodules.md` needs the new commands and the `module.name` id.
  - **Attribute-level loop probe:** `driver-catalog.md` section 7, question 2, is open.

### Design now, build later

- **Format version callbacks** (D33): the open, import and reference load callbacks that offer an update.
- **Referenced rigs** (D32): the namespace strip in Save Rig, `getRigInfo` in a referenced file, the alias list and the shot update tool.
- **Rebuild from template keeping rigger tweaks.** Shape files (D26) and weight files (D35) cover shapes and weights. Nothing covers other tweaked values.
- **Plugin deployment** per Maya version (the `.mod` files in D24).

## Adding an entry

Use this shape:

```
### Dn. Short title
**Status:** Decided | Leaning | Open
What was decided, in one or two sentences.
- **Why:** the reason, including what was rejected.
- **Consequence:** what this constrains.
```
