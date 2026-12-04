# Skeleton guides: placement rigs that make a skeleton

**Status:** direction decided (D93, author, 2026-12-04). Sections 4 to 9 are proposals awaiting sign-off, and section 12 lists the open questions. Nothing is built. Each guide kind's command is designed one at a time after this page is signed off.

## 1. The problem

Starting a new asset means copying a few files, the skeleton among them, and reshaping that skeleton by hand. A joint with children can't be scaled or reoriented on its own, so the author unparents the children, scales, rotates and translates, freezes transforms and reparents. Names and markup are typed per joint. A Ribbon's bind joints are placed one at a time, though they only need to lie along a curve. Reuse between assets is copy and adjust, with no structure, and orientation is only as consistent as the person placing the joints.

## 2. What is decided (D93)

- **The skeleton stays the rig's only input** (D2, D18). Guides are an input to making a skeleton. They are never in a built rig and never drive a module's rest.
- **The workflow:** load guides, edit guides, save guides, create a skeleton from the guides, save the skeleton. `saveRigSkeleton` and the build are unchanged.
- **Guides are authoring data, like markers:** placement locators in an editing scene and a file of their own.
- **Guides come before the template**, as the skeleton does. They never read or edit a template. What a template selects is the joints' `[side, usage]`, and the guides decide those.
- **Guides are a rig in their own right, not another look for joints:** attributes such as joint count, enforced orientation rules, copying, a global scale, a scale per guide, and a parent the user can change.

Why the module-rest route was rejected: plans derive stored rests from joints in the read phase (the Ribbon's knots and offsets, the TwoBoneIk's offsets and `ControlPlacement`, the D57 checks), and rest is fixed at build (D27). Live rests would put plan math and validation into `compute()` and let the skeleton hash drift without a save.

## 3. The pieces

| Piece | What it is |
|---|---|
| **Guide set root** | One per scene, `guides_00_M_GDE`. Its uniform scale is the global scale |
| **Guide** | One per run of joints: a guide root transform (`spine_00_M_GDE`) that carries the guide's attributes in the channel box, its pins under it, and a `rigGuide` node that solves its joints and draws them |
| **Pin** | A locator the author moves (`spine_00_M_GDE_pin3`). Translate and rotate only. A `rigControlNode` in a pin shape, as the marker locators are (D73) |
| **Joint anchor** | One transform per solved joint, under the guide root, driven by the `rigGuide` node. Nothing to select or move: it is what another guide parents under (section 6) |
| **Preview** | The `rigGuide` node draws the joints it will make: bones, each joint's axes, and its name, so orientation is visible while editing. Problems (a pin on another pin, a straight limb with no pole) draw in red, with the reason in `getRigGuides` |
| **Guide file** | `skeletons/{skeleton}/guides.json` (section 10) |

The solve math is Maya-free, in `core/GuideSolve`, and testable without Maya. The `rigGuide` node is a thin adapter. Its MTypeId would be the next free one, 0x002198.

**Guides are named by the joints they lay out, not by module** (amending the first draft). Guides don't know about templates, so a guide doesn't know whether its joints become an FkChain or a Ribbon. Each module's page says which guide kind makes joints it accepts, and the kinds' orientation rules make sure the D57 checks pass.

## 4. Guide kinds and their attributes

| Kind | Pins | Joints | Attributes beyond the common ones |
|---|---|---|---|
| `point` | 1, a full frame | 1 | `orient`: `pin` (the pin's frame) or `world` |
| `chain` | 1 per joint, and an `up` pin | `jointCount`, one on each pin | `jointCount`, `endOrient` (`parent` or `pin`) |
| `limb` | `start`, `mid`, `end`, `pole` | 3, in one plane | `endOrient` (`parent`, `pin` or `world`) |
| `spline` | `shapeCount` shape pins (2 or more), each with its own up | `jointCount`, spread along the curve by arc length | `jointCount`, `shapeCount`, `spacing` (`even`, or `ends`: denser at both ends) |
| `aim` | `origin`, `target`, `up` | 3: the aim joint and the target and up joints Aim selects (`export` false by default) | none |

**Common attributes** on every guide root: `kind` (read-only), `name` (the base), `side`, `export`, `skin`, `mirror`, `parentJoint` (section 6), `displaySize`, `showAxes`.

Which kind for which module: `point` for the Layout root, a SingleJoint, a lone joint; `chain` for an FkChain, the run of an FkHierarchy branch, a SingleJoint stack; `limb` for a TwoBoneIk; `spline` for a Ribbon (the anchored form parents under a `limb`, section 6); `aim` for an Aim.

**What a count change does:**

- On a `spline`, `jointCount` is live: the joints spread along the same curve. Nothing else moves.
- On a `chain`, there is a pin per joint, so a count change adds or removes pins and needs a command. Raising it adds pins at the end, each one more of the last segment's length along it. Lowering it removes pins from the end. `insertRigGuidePin(guide, index=2)` splits the segment after joint 2 at its middle, and `removeRigGuidePin` removes one. In the channel box `jointCount` shows the count, and mayadev's guide panel changes it through the command (open question 4).

## 5. Orientation rules

The rules are the guides' contract: every joint a guide makes follows them, so every rig built on a guided skeleton is oriented the same way. No decision states a joint convention today, and D57 only implies one. These rules would become it.

1. **Primary axis X points down the chain**, toward the child. A joint with no child (a chain's end) follows its `endOrient`: `parent` copies its parent joint's orientation (zero local rotation), and `pin` takes its pin's frame.
2. **Z is the bend axis.** For a `limb`, Z is the normal of the plane through `start`, `end` and `pole`, and the `mid` pin is projected onto that plane, so the limb is always planar. For a `chain`, each joint's Z is perpendicular to X and to the direction to the `up` pin. For a `spline`, the up direction is the shape pins' ups, carried along the curve without twist between pins and blended between them.
3. **The pole and up side.** The pole or up pin sits on the joints' -Y side, as `ControlPlacement::placeLimb` already assumes when a straight limb has no bend (open question 1).
4. **Center joints are on the X = 0 plane.** A `Center` guide's pins can't leave it: X translate is locked on a pin that is on the plane, and the solve projects onto the plane.
5. **Right is the behaviour mirror of left.** A `Right` joint is the reflection of its `Left` source across X = 0 with all three axes then negated: X points up the chain (-X down it, which D57 accepts), and the same rotate values pose both sides mirror-wise. This is what `mirrorCopy` and `mirrorNegate` on channels (D34) rely on (open question 2).
6. **Joint output is orthonormal with unit scale and no shear.** Scale on a pin, a guide or the set root moves positions only. The rest goes into `jointOrient`, and `rotate` is zero, as `loadRigSkeleton` already does.
7. **`aim`:** the aim joint's X points at `target` and its Z toward `up`, as the Aim module expects, so it rests with no offset.

The preview draws each joint's axes in Maya's red, green and blue, so a broken rule is visible before the skeleton is made.

## 6. Parenting, scale and copying

**Guides parent by DAG, and the user reparents with Maya's own parent.** A guide root is a DAG child of a joint anchor of another guide (or of the set root). Moving, rotating or scaling the parent guide carries the child, because DAG inheritance is on in a guide scene. That is a deliberate exception to D1, which is about rigs: guides make no rig, and Maya's parent command, the outliner drag and "keep world position" are exactly the behaviour wanted. The anchor a guide sits under is the joint parent in the skeleton. `parentJoint` on the guide root shows it.

- **Global scale:** the set root's scale.
- **Scale per guide:** the guide root's scale. It scales the guide's pins and every guide under it (the arm's scale carries the hand and fingers), and joint scale stays 1 (rule 6).
- **A parent whose count changes:** an anchor removed by a lower count first moves its children to the guide's new last anchor, with a warning. A guide can be parented to a guide's `end` anchor, which is always the last joint, so a head on the end of a neck stays on the end when the neck gains a joint.
- **Anchored Ribbon:** a `spline` under a `limb` takes the limb's three joints as its shape: two shape pins per segment are replaced by the limb's joints, and `jointCount` is per segment (`upperCount`, `lowerCount`), with the stacked mid option (D92). Its per-kind design is still to come.

**Copying:**

- `duplicateRigGuide(guide, name=..., side=...)` copies a guide and everything under it with new names (`index1` to `middle1`, keeping its world place or offset by a value). Fingers are one guide copied four times.
- `mirror` on a `Left` guide makes its `Right` guide, driven live by rule 5. Turning `mirror` off on the `Right` guide bakes it into its own pins, so the two sides can differ.
- `loadRigGuides(file, guides=["arm_00_L_GDE"], parent="spine_00_M_GDE.end")` loads part of another guide file under a guide in this scene: a hand from a library, an arm from another asset.

## 7. Names and markup

The guide decides every joint's name and markup, from rules, never typed per joint:

| Kind | Joint names (`Left` shown) | Usage |
|---|---|---|
| Counted (`chain`, `spline`) | `<name>_00_L_JNT` to `<name>_<n-1>_L_JNT` | `<name>_00` to `<name>_<n-1>` |
| Fixed (`limb`, `aim`) | one name per joint, on the guide (`jointNames`: `upperArm`, `lowerArm`, `hand`), each `<jointName>_00_L_JNT` | the joint name |
| `point` | `<name>_00_L_JNT` | the name |

- A counted guide's joints are **numbered in order along the chain**, so inserting a pin renumbers every joint after it. Names are public API (weights, poses and templates select by markup), so `createRigSkeletonFromGuides` reports what changed against the skeleton it replaces: joints added, removed, and moved by more than a tolerance (open question 3).
- The usage follows the rule `NamingConvention` already applies to controls with no joint: a trailing `_NN` is the index.
- `export` and `skin` are per guide, and `aim` defaults its target and up joints to `export: false`.
- `(side, usage)` must be unique across the set. `saveRigGuides` and `createRigSkeletonFromGuides` fail on a clash and name both guides.
- Renaming a guide renames its joints on the next create. That's the only rename path, so a name never drifts between a guide and its joints.

## 8. The input for guides

Guides read no template and no rig. A guide set starts from one of:

1. **A guide file from a library**: biped, quadruped, prop, a hand. Starter files are data, kept with the project, not in the plugin.
2. **Another asset's guide file**, whole or in part (`loadRigGuides` with `guides` and `parent`), then the global scale and a few pins.
3. **Nothing**: `createRigGuide(kind="chain", name="tail", side="Center", jointCount=8, parent="spine_00_M_GDE.end")`.
4. **An existing skeleton** (`createRigGuidesFromSkeleton`), to move an asset made before guides onto them. Each guide is fitted to a run of joints the user selects, and the fit reports any joint the orientation rules would move. Later phase.

The model is the visual reference the pins are placed against. Nothing reads it.

## 9. Making the skeleton

```python
cmds.loadRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
# edit pins, counts, parents
cmds.saveRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
joints = cmds.createRigSkeletonFromGuides("guides_00_M_GDE", namespace="skel")
cmds.saveRigSkeleton(*joints, file="C:/assets/hero/skeletons/body/skeleton.json")
```

`createRigSkeletonFromGuides` creates every joint the guides preview, named, marked, parented and at rest, in the namespace. It replaces joints already there with the same names, and fails before changing the scene on any guide problem (all listed at once, as the build does). The joints are plain joints: nothing connects them to the guides afterward.

Editing joints by hand after this is allowed. The guide file records the hash of the skeleton it last made, and loading guides beside a skeleton with another hash is a status, never an error (D70).

## 10. The file

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "scale": 1.0,
    "guides": [
        {"name": "spine_00_M_GDE", "kind": "chain", "side": "Center", "parent": null, "jointCount": 4,
         "export": true, "skin": true, "endOrient": "parent", "root": [16 numbers], "pins": {"pin0": [16], "pin1": [16], "pin2": [16], "pin3": [16], "up": [16]}},
        {"name": "arm_00_L_GDE", "kind": "limb", "side": "Left", "mirror": true, "parent": ["spine_00_M_GDE", "end"],
         "jointNames": ["upperArm", "lowerArm", "hand"], "root": [16], "pins": {"start": [16], "mid": [16], "end": [16], "pole": [16]}}
    ]
}
```

- `root` is the guide root's matrix relative to its parent anchor (scale included). Pins are relative to the guide root.
- `parent` is a guide name and an anchor: a joint index or `end`.
- A mirrored `Right` guide is not stored while it follows its source. It is stored as its own guide once `mirror` is off.
- One guide per line, sorted by name, as the skeleton and markers files are, so a change is a small diff.
- The asset model's `fileTypes` gains `"guides": {"path": "skeletons/{skeleton}/guides.json"}`, and mayadev gains a handler beside its skeleton and markers handlers. Proposed to mayadev, not made.

## 11. Impact

- **Public names:** the `GDE` suffix (amends D58), the `rigGuide` node, the commands (`createRigGuide`, `saveRigGuides`, `loadRigGuides`, `getRigGuides`, `duplicateRigGuide`, `insertRigGuidePin`, `removeRigGuidePin`, `createRigSkeletonFromGuides`, later `createRigGuidesFromSkeleton`), the guide file keys, and the joint naming and orientation rules of sections 5 and 7. Nothing in a rig changes name.
- **Poses, animation, export, weights:** none from the guides themselves. A skeleton made from guides is an ordinary skeleton. Renumbering joints changes their markup, which `createRigSkeletonFromGuides` reports. Re-orienting an existing asset's joints to the rules changes its skeleton hash and its rests, so its animation goes through the joint-clip path. That's a migration to choose per asset, never automatic.
- **Maintenance surface:** one node type, five kinds in `core/GuideSolve`, one file format with an update table (D33), the commands, mayadev's guide panel and file handler. The module gate gains one line: "which guide kind makes its joints". Guides never run in a rig, so they add no evaluation cost.
- **Tests:** `core/GuideSolve` per kind and rule (planarity, Center plane, behaviour mirror, unit scale, end orient, spline spacing), `core/GuideFile` round trip and update. In Maya: guides → skeleton → each module's template builds with no D57 error, reparenting and scaling keep the rules, a count change renumbers and reports.

## 12. Open questions

1. **The pole and up side:** -Y (rule 3, matching `placeLimb`'s straight-limb default) or +Y? To check against the test skeletons before deciding.
2. **Right side:** the behaviour mirror (rule 5), or +X down the chain on both sides? To check against how D28 and D34 mirror the existing rigs.
3. **Renumbering:** renumber in order (proposed), or keep a joint's number when one is inserted and number the new one last? Renumbering keeps names readable. Keeping numbers keeps the markup of weights and poses.
4. **A chain's count:** changed by a command (proposed: no callbacks), or by an attribute-changed callback that adds pins when `jointCount` is typed in the channel box (closer to "an attribute", one more callback to keep stable, D37).
5. **Markers:** do guides stay joints only (proposed: markers keep their own authoring), or later place a foot's pivot markers too?

## 13. Phases

1. `core/GuideSolve` (`point`, `chain`, `limb`) and `core/GuideFile`, with tests. Maya-free, so a cloud session can do it.
2. The `rigGuide` node, pins, anchors, preview, `createRigGuide`, `saveRigGuides` and `loadRigGuides`, `createRigSkeletonFromGuides`. Needs a local build.
3. `spline` (free and anchored), `aim`, counts and pin insert, `duplicateRigGuide`, live mirror.
4. mayadev: the file handler and a guide panel (proposed to mayadev).
5. Starter guide files, and `createRigGuidesFromSkeleton`.
