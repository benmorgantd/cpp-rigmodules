# Design pages

Which design page to read, and what state it is in. `decisions.md` is the log of what was decided and why (start with its Index). The pages below hold the long reasoning for one area. Read only the page for the area you are changing: most are 20 to 40 KB. Status is as of 2026-11-20, taken from each page's own status line, so check that line before relying on this table.

Design pages are history with dates, not user documentation. What a feature does now is in `README.md` and `docs/`.

## Decision log

| Page | Read when |
|---|---|
| [`decisions.md`](decisions.md) | Before any architectural change. Read its Index, then the entries it points to in [`decisions/`](decisions/) (one file per area) |

## Built: read for the reasoning

| Page | Decision | Area |
|---|---|---|
| [`fk-hierarchy.md`](fk-hierarchy.md) | D71 | `FkHierarchy`: an FK control per joint under one root, terminators, sockets named from markup. Section 16 lists where the build differs from the draft |
| [`two-bone-ik.md`](two-bone-ik.md) | D52 | The IK limb: the signed-off decisions and what it adds to maintenance. The full design is in [`archive/`](archive/) |
| [`inverse-solve.md`](inverse-solve.md) | D41 | Restoring controls from joints: the module-owned inverse. The USD part was withdrawn |
| [`control-library.md`](control-library.md) | D42 | The pose and animation library: ControlPose and ControlAnim, FBX and the bone map |
| [`asset-model.md`](asset-model.md) | D29, D54 | Asset id, scene structure, the file model. The scene side is built |
| [`rigs-and-looks.md`](rigs-and-looks.md), [`rigs-and-looks-phase4.md`](rigs-and-looks-phase4.md) | D54 | Skeletons, rigs and looks: the model and the phase 4 file model |
| [`attachments.md`](attachments.md) | D55 | A rig that follows another rig through `parent:` ids |
| [`mayadev-integration.md`](mayadev-integration.md) | D24 | The RigModules and mayadev boundary |
| [`tool-registry.md`](tool-registry.md) | D47 | mayadev's tool registry and menus (built in mayadev) |
| [`mayadev-ui.md`](mayadev-ui.md), [`active-rig-panel.md`](active-rig-panel.md), [`library-browser.md`](library-browser.md) | D49, D50, D51 | mayadev's Qt UIs, the active rig panel and the library browser (phases 1 to 3 built; the later phases are not) |
| [`asset-editor.md`](asset-editor.md) | D61 | mayadev's Asset Editor: the asset context, the Files, Markup and Shapes tabs (phases 1 to 3 built) |
| [`attachments-mayadev.md`](attachments-mayadev.md) | D55 | The mayadev side of attachments (built, merged into mayadev `main` and pushed (`01a3d55`)) |

## In progress

| Page | Decision | State |
|---|---|---|
| [`ribbon.md`](ribbon.md) | D56 | Built. `fkStyle` was added in D59 (2026-11-18). Open items are in its section 15 |
| [`derived-controls.md`](derived-controls.md) | D57 | Built (phases 0 to 5, 2026-11-18). The solomon asset's own files are the author's to change |
| [`ribbon-twist-follow.md`](ribbon-twist-follow.md) | D56 | Proposed, not signed off |
| [`control-constraints.md`](control-constraints.md) | D27, D31, D63 | Proposed 2026-12-01, not signed off. Constraints on any control |
| [`control-constraints-implementation.md`](control-constraints-implementation.md) | D27, D31, D63 | Investigation 2026-12-02: driver weights, post-build drivers, tools, phases. Not signed off |
| [`driver-catalog.md`](driver-catalog.md) | D91, D90 | Built 2026-12-02. Every module publishes its controls as drivers (`module.name`), and an FkChain, FkHierarchy or TwoBoneIk (FK lower and end) control may follow an earlier control of its own module |
| [`control-constraints-mayadev-proposal.md`](control-constraints-mayadev-proposal.md) | D90 | Proposal 2026-12-02: the mayadev rig panel changes (phase 5). Nothing in mayadev is changed |
| [`owned-space-layers.md`](owned-space-layers.md) | D90, D91, D52 | Superseded by D103 (`remove-owned-spaces.md`). Proposed 2026-12-16. Phases 1 (pole), 2 (settings), 3 (the `layers` report) and 4 (inverse tests) built and committed 2026-12-16; the template editor shows them (schema `controls`, `drivers` and `owned`, a control chooser, the rig panel reads `layers`), and the push pass (full suite, docs pass, reviewers) ran 2026-12-17. A user space on the pole and settings controls, on top of the module-owned space. Also the template editor findings and the pose solver slot limit |
| [`remove-owned-spaces.md`](remove-owned-spaces.md) | D52, D90, D91, D27, D34, D41 | Signed off 2026-12-17 (option B) and built on `unify-control-pipeline` (D103). Removes the module-owned `space` enum (Parent, Ik) and the owned layer of the TwoBoneIk pole and settings controls: they take slot drivers only, and the pole's follow-the-hand default becomes a one-driver constraint in the template. Alternatives, the effect on saved poses, animation, templates and goldens, and the mayadev call sites |
| [`ribbon-end-follow.md`](ribbon-end-follow.md) | D82 | Signed off 2026-12-01, steps 1 to 5 of 6 built (the follow, the input and blind array, the inverse, docs); step 6 (the perf rig and one `bench`) not. Open questions: `followRamp`, the names, a mirror test |
| [`ribbon-control-constraints.md`](ribbon-control-constraints.md) | D90, D91 | fk mode built 2026-12-08 (drivers on a Ribbon's fk controls after the first); ik mode (interior ik controls) is not built and not planned |
| [`ribbon-ik-start.md`](ribbon-ik-start.md) | D86 | Signed off and built 2026-12-01 (steps 1 to 6 of section 8); the source's twist runs along the ribbon (D86 amendment) |
| [`ribbon-stretch.md`](ribbon-stretch.md) | D88 | Signed off 2026-12-01, steps 1 and 2 built, the end-socket follow built, the perf rig keys it (the bench was run once on a loaded machine and is not a clean result). A `ribbonStretch` channel (0 to 1, default 1) that keeps the bind joints at their rest arc spacing |
| [`mocap-retarget.md`](mocap-retarget.md) | D84 | First slice built 2026-12-01 on `mocap-retarget`: Maya-free readers (CMU ASF/AMC) into a `SourceMotion`, a rotation retarget by world deltas on the rig's own rest with a stored bind pose match, written as a JointClip. No BVH, fingers or foot locking |
| [`archive/limb.md`](archive/limb.md) | D62 | Archived 2026-11-27: the removed Limb module, replaced by `limb-split.md` (D80 phase 3). History only |
| [`limb-split.md`](limb-split.md) | D80 | Signed off 2026-11-27, phases 1 to 3 built (the anchored Ribbon, channel hosting, the parity test; `ikTarget` on TwoBoneIk and a foot on it; the Limb deleted and the fixtures moved; section 12 lists where they differ), phase 4 (solomon, then `bench`) not: replace the Limb with a `TwoBoneIk` and a `Ribbon` in an anchored form (one curve through the elbow from the TwoBoneIk's sockets), with no doubled controls, both inverses kept, and existing templates edited by hand |
| [`stacked-mid-joints.md`](stacked-mid-joints.md) | D92 | Built 2026-12-03: an anchored Ribbon may hold two bind joints at the mid anchor (found by position and list order), so a limb's corner is hard at `bendSoftness` 0 and rounds toward today's single joint at 1, and the mid control takes the bisector frame. Amends D80 |
| [`reverse-foot.md`](reverse-foot.md) | D74 | `ReverseFoot`: roll, pivot and toe channels on a TwoBoneIk (a Limb until D80), an FK toe, the inverse. Signed off 2026-11-24. Phases 2 to 5 built (the math, the module, the toe, the toe FK control, the blend from its limb, and the inverse and match, 2026-11-25); the perf rig (phase 6) is not |
| [`rbf-and-remap.md`](rbf-and-remap.md) | D98 | A pose solver (solved RBF, named poses, additive combos, fixup matrices) and a 1D remap, as stages in the per-plug chain rather than modules. Signed off 2026-12-09. Built: the Maya-free core (`PoseSet`, `PoseFixups`, `RbfSolve`, `FixupBlend`, `PoseSolverConfig`, `CurveEval`), the `rigPoseSolver`, `rigFixup` and `rigRemap` nodes, the `poseSolvers` and `remaps` template lists, the pose commands and `getRigRemap`, the authoring display (ghosts and the pose draw) and the perf rig's instances. The `bench` run is not done: it runs on the author's request |
| [`markers.md`](markers.md) | D73 | Markers: placed points that follow a joint, in a `markers.json` of their own. The foot's pivots need it. Signed off 2026-11-24. Phases 0 and 1 built, and the `Axis` locator shape, user page `docs/markers.md` |
| [`asset-build-fallbacks.md`](asset-build-fallbacks.md) | D70 | Builds that survive a changed skeleton, mesh or weights: the fallback ladder (phase 1 built), the transfer (open, no mesh data in the weight files), draft and baseline gates |

## Proposals (nothing built)

| Page | Decision | Area |
|---|---|---|
| [`asset-pipeline.md`](asset-pipeline.md) | D44, D45 | The art stages before the rig, face data |
| [`skeleton-guides-mayadev-proposal.md`](skeleton-guides-mayadev-proposal.md) | D93 | Proposal to mayadev for phase 4, built 2026-12-04 on mayadev's `guides-phase4` branch (not merged): the guides file handler, the guide panel as an asset editor tab, and shipped and user presets (user presets outside the repo, saved from a selection) |
| [`skeleton-guides.md`](skeleton-guides.md) | D93 | Guides: placement rigs (point, chain, limb, aim) that create a skeleton's named, marked, consistently oriented joints, saved as `guides.json` beside the skeleton, with partial files as presets. Direction and orientation rules decided 2026-12-04; kinds, naming, parenting, drawing and commands await sign-off |
| [`native-curve-controls.md`](native-curve-controls.md) | none yet (amends D26, D33, D37) | Controls as a native transform with one degree-1 nurbs curve, replacing `rigControlNode` and its draw override: measured draw cost, the attribute mapping, shape file version 4, mayadev call sites and what to prove first. Proposed 2026-12-17 |
| [`python-file-io.md`](python-file-io.md) | none yet | Moving the pose, animation, library meta, control shape and joint clip file formats from `core/` to `python/rigmodules` dataclasses, with data-in and data-out commands. Feasibility study, 2026-11-27 |

## Ideas

[`ideas/`](ideas/) holds directions and speculation that nobody has signed off and nothing is built from. Read one only when its topic comes up. Where one and a decision disagree, the decision wins.

| Page | Decision | Area |
|---|---|---|
| [`ideas/control-node-perf.md`](ideas/control-node-perf.md) | D36, D37 | Making `rigControlNode` cheaper to evaluate: the 2026-11-15 measurements and the design space |
| [`ideas/module-directions.md`](ideas/module-directions.md) | D46 | Where the modules go after the IK limb |
| [`ideas/engine-rig.md`](ideas/engine-rig.md) | none | Running the rig in Unreal. Speculation, unverified |
| [`ideas/command-results.md`](ideas/command-results.md) | none yet | One JSON envelope for command results and errors, built in `core/`, for scripts and an MCP server |
| [`ideas/ml-solve.md`](ideas/ml-solve.md) | D76 | Machine learning on the animation formats: mocap solving, blending, tweening, a non-ML baseline first |

## Handoffs

A handoff is a note for the next session. Delete it in the commit that finishes its work, and move anything still open into the area's design page or decision first. There are none now.

## Archive

[`archive/`](archive/) holds the full text of designs whose short form replaced them. Archived pages are history: where one and the code disagree, the code wins.
