# Skeleton guides: placing joints with pin rigs

**Status:** proposal (2026-12-04), not signed off, no decision id yet. Nothing here is built. The general system comes first. The per-module guide commands are designed one at a time after it is signed off.

## 1. The problem

Starting a new asset means copying a few files, the skeleton among them, and then reshaping that skeleton by hand. A joint with children can't be scaled or reoriented on its own: today the author unparents the children, scales, rotates and translates, freezes transforms, then reparents. Names and markup are typed per joint (`rigJointMarkup`). A Ribbon's bind joints are placed one at a time, though they only need to lie along a curve. Reuse between assets is copy and adjust, with no structure.

The goal: a few **pins** (placement locators) per module that place that module's joints, so a skeleton is built, resized, renamed and reused at the level of "an arm" or "a tail", not one joint at a time.

## 2. Where the pins feed: the joints, not the modules' rest inputs

The idea as asked: each pin's world matrix feeds a module's rest matrix input.

**Recommended instead:** the pins drive **the skeleton's joints**, in an authoring scene. The skeleton file stays the only input the rig build reads, and the build does not change.

```
guides.json ──loadRigGuides──> pins + rigGuide nodes ──> joints (rest set live by the guides)
                                                              │
                                    saveRigSkeleton, saveRigMarkers (built)
                                                              │
                                    skeleton.json, markers.json ──createRigFromTemplate──> rig (unchanged)
```

Why not the module rest inputs:

- **The rest is not one matrix per module.** A plan derives stored data from the joints' rests in the read phase: the Ribbon's `knotU`, `bindU`, `restLength`, `restUp`, `ikRestOffset` and `anchorRest`; the TwoBoneIk's `ikRestOffset` and its derived IK, pole and settings placements (`ControlPlacement`); the ReverseFoot's pivot rests; the D57 axis checks. A live rest input would need each module's plan math to run again in `compute()` whenever a pin moved, with allocations and validation in the evaluation path. Today `compute()` is kept free of both.
- **Rest is fixed at build (D27).** Saved poses, the inverse solve, skin binding (`jointRestWorld`, D35) and the skeleton hash (D54) all assume it doesn't move under a built rig. A rest that moves live drifts the skeleton hash without a save.
- **Joints are the main input (D2, D18), and the engine gets the joints.** If modules read pins, the exported skeleton and the rig's idea of rest can disagree. With pins driving the joints, there is one rest and it is the exported one.
- **The rig build is already tested on skeletons.** Guides only add a way to make skeletons. Nothing about rigs, poses, animation or export changes, so nothing migrates.

On "world?": yes, a guide works in world space. It writes each joint's world rest, and `saveRigSkeleton` already turns world into `restLocal`. It reads `inclusiveMatrix()`, so a joint posed through `offsetParentMatrix` saves correctly.

## 3. The pieces

| Piece | What it is | Built from |
|---|---|---|
| **Pin** | A placement locator the author moves. Translate and rotate are open; scale is display only | `rigControlNode` in a pin shape, as the marker locators are (D73). No new node type |
| **Guide** | One per template module. A `rigGuide` node takes its pins' world matrices and writes its joints' world rests | New node `rigGuide`. Its math is in `core/GuideSolve` |
| **Guide joints** | Real joints, named and marked by the guide, driven through `offsetParentMatrix` with `inheritsTransform` off (as in a rig) | `JointMarkupScene`, `NamingConvention` |
| **Guide markers** | A guide may also place markers (the foot's heel and banks) | `rigMarkerMarkup` locators, saved by `saveRigMarkers` |
| **Guide file** | `skeletons/{skeleton}/guides.json`, beside the skeleton it makes | `core/GuideFile` |

**One node type with a few solve kinds, not a node per module.** The modules need five placements between them (section 5). Each module owns its guide through its `ModuleRegistry` entry: which kind it uses, its pins and their defaults, and how its `moduleArgs` name the joints. That keeps the module as the owner, as asked, without adding a node type and an MTypeId per module. The `rigGuide` id would be the next free one, 0x002198.

**Joint output is orthonormal with unit scale.** A guide outputs only position and orientation: the scale of a pin or of a whole guide set changes positions, never joint scale. Resizing a character is scaling the guide root, and there's nothing to freeze, because each rest is computed, never accumulated.

## 4. Guide parenting

A guide has one parent, the joint of another guide it hangs from: the arm guide's first joint under the clavicle guide's last joint. That becomes the joint parent in the skeleton file. A guide's pins are stored relative to that parent joint's world, so moving or scaling the spine guide carries the arm, the hand and the fingers along. The guide root is a pin with no parent, and its scale is the one uniform scale in the scene.

So "unparent, scale, freeze, reparent" becomes one move of a pin, or one scale of the root.

## 5. Solve kinds and what each module uses

Axis convention (see open question 2): +X down the chain, +Z toward the up or pole pin, as Aim and `ControlPlacement` already assume.

| Kind | Pins | Joints it writes | Draws | Modules |
|---|---|---|---|---|
| `point` | 1, full frame | 1 | axis tripod | Layout's root, SingleJoint, a ReverseFoot's toe tip, any lone joint |
| `chain` | n position pins + 1 up pin | n, joint i aims +X at pin i+1, roll from the up pin; the last joint copies the one before (or its own rotation, option) | line through the pins | FkChain, SingleJoint's stack, the base of FkHierarchy |
| `plane` | start, mid, end, pole | 3, all in the plane of start, end and pole; the mid pin is projected onto it | triangle and pole line | TwoBoneIk |
| `spline` | k ≥ 2 curve pins + up per pin, `jointCount` | `jointCount`, spread by arc length along the curve, +X on the tangent, roll interpolated between pins' ups | the curve and a tick per joint (the bind joint preview) | Ribbon. Anchored: the curve pins are the TwoBoneIk guide's three joints, with `upperCount` and `lowerCount` and the stacked mid option (D92) |
| `aim` | origin, target, up | 1 joint plus the 2 marker joints Aim selects today | aim line | Aim |

A ReverseFoot guide is a `chain` of two (toe, toe tip) under the TwoBoneIk guide's end, plus five marker pins (heel, toe pivot, toe tip pivot, bank in, bank out) that save to `markers.json`.

FkHierarchy (any tree) is a `chain` per branch, each branch a guide parented to another's joint. A dedicated tree kind waits until someone asks.

The spline kind should sample the curve with `core/RibbonMath`, so the preview curve is the same curve the Ribbon fits through its rest. Sharing that code is a reuse point to check at implementation, not an assumption.

## 6. Names and markup come from the guide

A guide is created with the same values a template entry has: module type, name, side, and the joints' usages (`["spine1", "spine2", "spine3"]`), or a base usage and a count for a Ribbon (`tail` and 8 → `tail_00` to `tail_07`, naming per `docs/naming.md`). The guide creates the joints already named and marked (`export`, `skin` per kind: an Aim's target and up joints default to `export: false`). No joint is typed or marked by hand, and renaming is a guide edit plus a re-save.

A guide set can also **write a starter template**: one module entry per guide, its `moduleArgs` joints and its `parentStructure` from the guide parenting. That answers the open item about generating a simple template for New > Rig (`decisions.md`, Open items), from real module types instead of one FkChain per joint. The template is then the author's to edit. Guides never read it back.

## 7. Mirroring

A guide entry with `"mirror": true` makes the other side's guide in the scene, driven live by its source's pins reflected across X = 0, as the template's mirror (D28) and `mirrorRigMarkers` do. Editing the left arm moves the right arm. The mirrored joints take the -X chain that D57 accepts, so the rig's mirror behaviour is unchanged (see open question 2). Breaking the symmetry is a pin on the mirrored guide that overrides its source, or turning `mirror` off.

## 8. The file

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "guides": [
        {"name": "root_00_M_GDE", "kind": "point", "moduleType": "Layout", "side": "Center", "parent": null,
         "joints": ["root"], "pins": {"root": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}},
        {"name": "arm_00_L_GDE", "kind": "plane", "moduleType": "TwoBoneIk", "side": "Left", "mirror": true,
         "parent": ["Left", "clavicle"], "joints": ["upperArm", "lowerArm", "hand"],
         "pins": {"start": [...], "mid": [...], "end": [...], "pole": [...]}}
    ]
}
```

- **Pins are local to the parent joint**, the guide root's world for a guide with no parent, 16 numbers as `restLocal`.
- **`skeletonHash` is the hash of the skeleton these guides last saved.** Loading guides beside a `skeleton.json` with another hash is a status, never an error (D70): the skeleton was edited by hand after the guides placed it. It is not a stamp on rigs, poses or animation. The skeleton hash already carries what changed.
- It lives with the skeleton (`skeletons/{skeleton}/guides.json`): guides make a skeleton, and several rigs share one (D54). The asset-model `fileTypes` gains `"guides"`, and mayadev a handler beside its skeleton and markers handlers (proposed to mayadev, not made).
- **Reuse:** a guide file is copied to a new asset and reshaped there (root scale, a few pins), the way D73 treats a copied markers file: a starting point, not a shared set. A library of starter guide files (biped, quadruped, prop) is data, not code.

## 9. Commands (names to settle at sign-off)

| Command | Does |
|---|---|
| `createRigGuide` | Creates one guide, its pins and its joints: `moduleType`, `name`, `side`, `joints` (or `usage` and `jointCount`), `parent` (a joint), `mirror` |
| `saveRigGuides`, `loadRigGuides` | The guide file to and from a scene. Load creates pins, `rigGuide` nodes and joints |
| `getRigGuides` | The guides in a scene with their kinds, pins and joints |
| `mirrorRigGuides` | Bakes a live mirror into its own pins (break symmetry) |
| `saveRigSkeleton`, `saveRigMarkers` | Built. Run on the guide joints and guide markers |

`exportRigTemplateFromGuides` (starter template) could be a `rigmodules` Python function instead. To be decided with mayadev's New Asset flow.

## 10. "Into the final rig"

Three readings, recommended order:

1. **Guides are an asset component, not part of the built rig** (recommended first). They live in `guides.json` and a guide scene. A change is: edit guides, `saveRigSkeleton`, rebuild (or publish, D81). Animation survives through control names and, for joint changes, the joint-clip path. The build stays fast and unaware of guides.
2. **Guides load beside a built rig for editing**, in their own namespace, with a rebuild on save. A convenience in mayadev's asset editor, with no change to rig nodes.
3. **Guides inside the rig, driving rests live:** rejected for now, for the reasons in section 2. Revisit only for a specific need: rest edits on a live animated rig without a rebuild.

## 11. Impact

- **Public names:** new suffix `GDE` (an amendment to D58), the `rigGuide` node, the commands, the guide file keys, and a `guides` file type. Rig names are unchanged: no control, socket, channel or template key changes.
- **Poses, animation, export:** none from the guides themselves. Moving a pin changes the skeleton hash on the next save, as moving a joint does today.
- **Maintenance surface:** one node type, five solve kinds in `core/`, one file format with an update table, a guide entry per module in the registry (a new module's gate gains "its guide"), and the commands. The guide solve never runs in a rig, so it adds no evaluation cost to rigs.
- **Tests:** `core/GuideSolve` and `core/GuideFile` in the core harness (round trip, hash, each kind's frames, mirror). In Maya: guide → `saveRigSkeleton` gives a skeleton that builds every module's template cleanly (the D57 checks pass). Guide → template → build matches a golden.

## 12. Phases

0. Sign off this page; settle the open questions; decision entry.
1. `core/GuideSolve` (`point`, `chain`, `plane`) and `core/GuideFile`, Maya-free, with tests. Doable in a cloud session.
2. `rigGuide` node, pins, `createRigGuide`, `save`/`loadRigGuides`, guide parenting and root scale. FkChain, SingleJoint, Layout and TwoBoneIk guides. Needs a local build.
3. `spline` (free and anchored Ribbon), `aim`, the ReverseFoot guide with its markers.
4. Live mirror, the starter template, and the mayadev handler and New Asset flow (proposed to mayadev).
5. Starter guide files.

## 13. Open questions for the author

1. **Do pins feed the joints (section 2) or the module rests?** Everything after depends on it.
2. **Joint axis convention.** No decision states one (only D57 implies it). Guides would make it a rule: +X down the chain and +Z toward the up or pole pin? And on the right side, the -X chain (mirrored behaviour) or +X?
3. **Name.** "Pin" is taken twice (the old name for child plugs, the TwoBoneIk's `pin` channel). Proposed: guide (`GDE`) for the module's set, and pin for the locators the author moves. Pins would be named `<guide>_<pinRole>` and not marked, because nothing outside the guide reads them.
4. **One `rigGuide` node with kinds, or one node per module?** Recommended: one node with kinds (section 3).
5. **Does a guide carry template data** (controlCount, fkStyle) so the starter template is closer to done, or only what places joints? Recommended: only joints, and a few kinds, until asked.
