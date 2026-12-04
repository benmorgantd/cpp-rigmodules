# Skeleton guides: placement rigs that make a skeleton

**Status:** direction decided (D93, author, 2026-12-04), and the orientation rules of section 5 agreed (author, 2026-12-04, D93 amendment). Sections 4 and 6 to 11 are proposals awaiting sign-off, and section 14 lists the open questions. Nothing is built. Each guide kind's command is designed one at a time after this page is signed off.

## 1. The problem

Starting a new asset means copying a few files, the skeleton among them, and reshaping that skeleton by hand. A joint with children can't be scaled or reoriented on its own, so the author unparents the children, scales, rotates and translates, freezes transforms and reparents. Names and markup are typed per joint. A Ribbon's bind joints are placed one at a time, though they only need to lie along a curve. Reuse between assets is copy and adjust, with no structure, and orientation is only as consistent as the person placing the joints.

## 2. What is decided (D93)

- **The skeleton stays the rig's only input** (D2, D18). Guides are an input to making a skeleton. They are never in a built rig and never drive a module's rest.
- **The workflow:** load guides, edit guides, save guides, create a skeleton from the guides, save the skeleton. `saveRigSkeleton` and the build are unchanged.
- **Guides are authoring data, like markers:** placement locators in an editing scene and a file of their own.
- **Guides come before the template**, as the skeleton does. They never read or edit a template. What a template selects is the joints' `[side, usage]`, and the guides decide those.
- **Guides are a rig in their own right, not another look for joints:** attributes such as joint count, enforced orientation rules, copying, a global scale, a scale per guide, and a parent the user can change.
- **Any joint may parent any other** (author, 2026-12-04). Joint parenting has none of the child plug and socket rules, so guide parenting is never validated beyond what Maya's DAG already refuses (a cycle).

Why the module-rest route was rejected: plans derive stored rests from joints in the read phase (the Ribbon's knots and offsets, the TwoBoneIk's offsets and `ControlPlacement`, the D57 checks), and rest is fixed at build (D27). Live rests would put plan math and validation into `compute()` and let the skeleton hash drift without a save.

## 3. The pieces

| Piece | What it is |
|---|---|
| **Guide set root** | One per scene, `guides_00_M_GDE`. Its uniform scale is the global scale |
| **Guide** | One per run of joints: a guide root transform (`spine_00_M_GDE`) that carries the guide's attributes in the channel box, its pins under it, and a `rigGuide` node that solves its joints and draws them |
| **Pin** | A locator the author moves (`spine_00_M_GDE_pin3`). A `rigControlNode` in a pin shape, as the marker locators are (D73) |
| **Roll pin** | A pin that only rotates, about the chain (section 6) |
| **Joint anchor** | One transform per solved joint, under the guide root, driven by the `rigGuide` node. Nothing to select or move: it is what another guide parents under (section 7) |
| **Guide file** | `skeletons/{skeleton}/guides.json`, and the same format for presets (section 9) |

The solve math is Maya-free, in `core/GuideSolve`, and testable without Maya. The `rigGuide` node is a thin adapter with a draw override (section 8). Its MTypeId would be the next free one, 0x002198.

**Guides are named by the joints they lay out, not by module.** Guides don't know about templates, so a guide doesn't know whether its joints become an FkChain or a Ribbon. Each module's page says which guide kind makes joints it accepts.

## 4. Guide kinds

Three kinds (the first draft's `spline` is a chain placed by a curve, and its `limb` gains the foot):

| Kind | Pins | Joints | Used for |
|---|---|---|---|
| `point` | 1, a full frame | 1 | Layout root, a SingleJoint, a lone joint (a jaw, a prop) |
| `chain` | by `placement` (below), and a roll pin | `jointCount` | FkChain (spine, neck, fingers), an FkHierarchy branch, a SingleJoint stack, a Ribbon's bind joints |
| `limb` | `start`, `mid`, `end`, `pole`, and with `footJoints` on, `ball` and `toeTip` | 3, or 5 with the foot | TwoBoneIk, with a ReverseFoot's toe and toe tip on a leg |
| `aim` | `origin`, `target`, `up` | 3: the aim joint and the target and up joints Aim selects (`export` false by default) | Aim |

**Common attributes** on every guide root: `kind` (read-only), `name` (the base), `side`, `export`, `skin`, `mirror`, `parentJoint` (read-only, section 7), `displaySize`, `showAxes`, `showPlane`.

### Chain placement

`placement` chooses how a chain's joints are positioned:

- **`pins`:** a pin per joint. Raising `jointCount` adds pins at the end, each one more of the last segment's length along it, and lowering it removes pins from the end. `insertRigGuidePin(guide, index=2)` splits the segment after joint 2 at its middle, and `removeRigGuidePin` removes one.
- **`curve`:** `shapeCount` shape pins (2 or more) define a curve, and the joints ride it. `jointCount` is live: the joints respread with nothing else moving. With `stretch` on (a Ribbon's bind joints) the joints spread over the whole curve by arc length, with `spacing` `even` or `ends` (denser at both ends). With `stretch` off (fingers) each segment keeps its length, the joints walk along the curve from the start by those lengths, and the curve past the last joint draws dimmed. The lengths are the guide's `segmentLengths`, set evenly over the curve when the guide is made, and `fitRigGuideLengths` spreads them over the current curve again (open question 2).

A chain also has `planar` (section 5, rule 3), on by default for a new finger preset and off for a spine.

### Limb and foot

A limb is planar from its `start` to its last joint: a leg from the hip down to the toe tip, all in the plane through `start`, `end` and `pole`, and the `mid`, `ball` and `toeTip` pins are projected onto it. After `start`, the joints bend about Z only.

`endOrient` breaks the plane at the end joint (the ankle or the wrist) when the hand or foot points off the plane: `plane` (default) keeps the end joint bend-only, and `pin` gives it the full frame of its pin. With the foot on and `endOrient` `pin`, the ball and toe tip lie in the plane of the ankle's own frame and bend about its Z.

An anchored Ribbon (twist joints on a limb) is a `chain` with `placement` `curve` parented under a `limb`, taking the limb's joints as its curve. Its own design comes with the per-kind pass.

## 5. Orientation rules (agreed, author, 2026-12-04)

The rules are the guides' contract: every joint a guide makes follows them, so every rig built on a guided skeleton is oriented the same way. They become the skeleton convention (D93 amendment). No decision stated one before, and D57 only implied it.

1. **Primary axis X points down the chain**, toward the child.
2. **Z is the bend axis.**
3. **A planar chain bends on Z only after its first joint.** The first joint has a full three-axis orientation. Every joint after it has a `jointOrient` about Z only, so the chain lies in the first joint's XY plane. Fingers and limbs are planar. A limb's end joint may break the plane (`endOrient` `pin`, section 4), and joints after a break bend on Z only in the end joint's own plane.
4. **The pole or up side is the joints' -Y side**, as `ControlPlacement::placeLimb` already assumes when a straight limb has no bend.
5. **Center joints are on the X = 0 plane.** A `Center` guide's pins can't leave it: the solve projects onto the plane, and a pin on the plane has X translate locked.
6. **Right is the behaviour mirror of left:** a `Right` joint is its `Left` source reflected across X = 0, with all three axes then negated, so the same rotate values pose both sides mirror-wise (D34's `mirrorCopy` and `mirrorNegate`). X points up the chain on the right, which D57 accepts.
7. **A leaf joint (no child anywhere in the skeleton) is oriented to world** (open question 1). Whether a chain's last joint is a leaf is known only across the whole set: a neck's last joint with a head guide under it is not a leaf. A non-leaf end follows its chain's rule: bend-only in a planar chain, or `endOrient`.
8. **Joint output is orthonormal with unit scale and no shear.** Scale on a pin, a guide or the set root moves positions only. The rest goes into `jointOrient`, and `rotate` is zero, as `loadRigSkeleton` already does.
9. **`aim`:** the aim joint's X points at `target` and its Z toward `up`, as the Aim module expects, so it rests with no offset.

**Checking planarity on any skeleton.** A command (name to settle: `getRigJointPlanarity`) takes joints, guided or not, and reports per joint how far it is from bending on Z only: the X and Y parts of its local orientation, in degrees. A guide reports the same live as a warning (section 8). It works on existing assets before they move to guides. A fix is a later choice.

## 6. Roll

A chain's roll (the turn of its joints about the chain) comes from one **roll pin** at the chain's start. Rotating it rolls every joint at once, so no twist builds up between joints, which a roll per joint would allow.

- On a **planar** chain the roll pin is the only roll: it sets the plane, and the chain cannot twist.
- On a **non-planar** chain (a spine, a tail, a Ribbon's bind joints) each joint can also have its own roll pin, a DAG child of the shared roll pin, so a joint's roll is an offset on top of the shared one. `showJointRolls` shows them, and new ones are at zero offset. Along a `curve` chain the roll between pins is carried along the curve without twist.
- A limb has no roll pin: its pole sets the plane.

## 7. Parenting, scale and copying

**Guides parent by DAG, and the user reparents with Maya's own parent.** A guide root is a DAG child of a joint anchor of another guide (or of the set root). Moving, rotating or scaling the parent guide carries the child, because DAG inheritance is on in a guide scene. That is a deliberate exception to D1, which is about rigs: guides make no rig, and Maya's parent command, the outliner drag and "keep world position" are exactly the behaviour wanted. The anchor a guide sits under is the joint parent in the skeleton, shown in `parentJoint`. Any anchor is a valid parent (section 2).

- **Global scale:** the set root's scale.
- **Scale per guide:** the guide root's scale. It scales the guide's pins and every guide under it (the arm's scale carries the hand and fingers). Joint scale stays 1 (rule 8).
- **A parent whose count changes:** an anchor removed by a lower count first moves its children to the guide's new last anchor, with a warning. The last anchor is also `end`, so a guide on a neck's `end` stays on the last joint when the neck gains one.

**Copying:**

- `duplicateRigGuide(guide, name=..., side=...)` copies a guide and everything under it with new names. Fingers are one finger guide copied.
- `mirror` on a `Left` guide makes its `Right` guide, driven live by rule 6. Turning `mirror` off on the `Right` guide bakes it into its own pins, so the two sides can differ.
- Loading part of a file under a guide in this scene is how presets work (section 9).

## 8. What the guides draw

The `rigGuide` node draws what it will make and why:

- **Joints:** bones, each joint's axes in Maya's red, green and blue (`showAxes`), and names.
- **Planes:** a planar chain or a limb draws its plane as a faint quad through its joints (`showPlane`), and a limb's foot after a break draws its second plane.
- **Pole:** a line from the limb's `mid` to `pole`, and the pole's projection onto the plane.
- **Aim:** the aim line from `origin` to `target`, and the up line to `up`.
- **Roll:** the shared roll pin's -Y as a short arrow at the chain's start, so the up side is visible.
- **Curve:** a `curve` chain's curve, dimmed past the last joint when it doesn't stretch.
- **Warnings, in red, with the reason in `getRigGuides`:** a pin on another pin, a straight limb with no pole offset, a planar chain whose pins are off its plane by more than a tolerance (they are projected, so the warning says the joints won't sit on the pins), a `curve` chain whose segment lengths run past the curve's end, a `(side, usage)` clash.

## 9. Presets

A preset is a guide file holding a few guides (a finger, a hand, a spine, an arm, a leg) in the same format as an asset's `guides.json`, so there is no second format. Loading one places it under a guide in the scene and renames it on the way in:

```python
cmds.loadRigGuides(file="C:/presets/guides/finger.json", parent="hand_00_L_GDE.end", name="middle", side="Left")
```

- `guides` picks which guides of a file to load, so any asset's file is a preset source too.
- `name` renames the top guide loaded. `side` moves the whole load to that side and mirrors it.
- The preset's top guide keeps its offset from its stored parent anchor, now under the new anchor. Its scale comes with it, and the set's global scale applies on top.
- A hand is a preset of five fingers under a `point`, and a biped is presets of presets. A full starter rig is a preset like any other.

Where presets live is open (question 4).

## 10. Names and markup

The guide decides every joint's name and markup from rules, never typed per joint:

| Kind | Joint names (`Left` shown) | Usage |
|---|---|---|
| `chain` | `<name>_00_L_JNT` to `<name>_<n-1>_L_JNT` | `<name>_00` to `<name>_<n-1>` |
| `limb`, `aim` | one name per joint on the guide (`jointNames`: `thigh`, `shin`, `foot`, `ball`, `toeTip`), each `<jointName>_00_L_JNT` | the joint name |
| `point` | `<name>_00_L_JNT` | the name |

- A chain's joints are numbered in order along it, so inserting one renumbers every joint after it (open question 3). Names are public API (weights, poses and templates select by markup), so `createRigSkeletonFromGuides` reports what changed against the skeleton it replaces: joints added, removed, and moved by more than a tolerance.
- The usage follows the rule `NamingConvention` already applies to controls with no joint: a trailing `_NN` is the index.
- `export` and `skin` are per guide, and `aim` defaults its target and up joints to `export: false`.
- `(side, usage)` must be unique across the set. `saveRigGuides` and `createRigSkeletonFromGuides` fail on a clash and name both guides.
- Renaming a guide renames its joints on the next create, the only rename path, so a name never drifts between a guide and its joints.

## 11. The input, making the skeleton, the file

**Input.** Guides read no template and no rig. A set starts from a preset (section 9), another asset's guide file, `createRigGuide(kind="chain", name="tail", side="Center", jointCount=8, placement="curve", parent="spine_00_M_GDE.end")`, or later `createRigGuidesFromSkeleton`, which fits guides to an existing skeleton's joints the user selects and reports what the rules would move. The model is the visual reference pins are placed against. Nothing reads it.

**Making the skeleton:**

```python
cmds.loadRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
# edit pins, counts, parents
cmds.saveRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
joints = cmds.createRigSkeletonFromGuides("guides_00_M_GDE", namespace="skel")
cmds.saveRigSkeleton(*joints, file="C:/assets/hero/skeletons/body/skeleton.json")
```

`createRigSkeletonFromGuides` creates every joint the guides preview, named, marked, parented and at rest, in the namespace, replacing joints already there with the same names. It fails before changing the scene on any guide problem, all listed at once. The joints are plain joints: nothing connects them to the guides afterward. Editing joints by hand after is allowed, and the guide file records the hash of the skeleton it last made, so loading guides beside a skeleton with another hash is a status, never an error (D70).

**The file:**

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "scale": 1.0,
    "guides": [
        {"name": "spine_00_M_GDE", "kind": "chain", "side": "Center", "parent": null, "placement": "pins", "jointCount": 4, "planar": false,
         "export": true, "skin": true, "root": [16 numbers], "pins": {"pin0": [16], "pin1": [16], "pin2": [16], "pin3": [16], "roll": [16]}},
        {"name": "leg_00_L_GDE", "kind": "limb", "side": "Left", "mirror": true, "parent": ["spine_00_M_GDE", 0], "footJoints": true, "endOrient": "plane",
         "jointNames": ["thigh", "shin", "foot", "ball", "toeTip"], "root": [16], "pins": {"start": [16], "mid": [16], "end": [16], "pole": [16], "ball": [16], "toeTip": [16]}}
    ]
}
```

- `root` is the guide root's matrix relative to its parent anchor (scale included). Pins are relative to the guide root, and a joint roll pin is relative to the shared roll pin.
- `parent` is a guide name and an anchor: a joint index or `"end"`.
- A mirrored `Right` guide is not stored while it follows its source. It is stored as its own guide once `mirror` is off.
- One guide per line, sorted by name, as the skeleton and markers files are.
- The asset model's `fileTypes` gains `"guides": {"path": "skeletons/{skeleton}/guides.json"}`, and mayadev gains a handler beside its skeleton and markers handlers. Proposed to mayadev, not made.

## 12. Impact

- **Public names:** the `GDE` suffix (amends D58), the `rigGuide` node, the commands (`createRigGuide`, `saveRigGuides`, `loadRigGuides`, `getRigGuides`, `duplicateRigGuide`, `insertRigGuidePin`, `removeRigGuidePin`, `fitRigGuideLengths`, `getRigJointPlanarity`, `createRigSkeletonFromGuides`, later `createRigGuidesFromSkeleton`), the guide file keys, and the naming rules of section 10. Nothing in a rig changes name.
- **Poses, animation, export, weights:** none from the guides themselves. A skeleton made from guides is an ordinary skeleton. Renumbering joints changes their markup, which `createRigSkeletonFromGuides` reports. Moving an existing asset onto guides re-orients its joints to the rules, which changes its rests and hash, so its animation goes through the joint-clip path. That's a migration to choose per asset, never automatic.
- **Maintenance surface:** one node type with a draw override, three kinds in `core/GuideSolve`, one file format with an update table (D33), the commands, and mayadev's guide panel and file handler. The module gate gains one line: "which guide kind makes its joints". Guides never run in a rig, so they add no evaluation cost.
- **Tests:** `core/GuideSolve` per kind and rule (planar Z-only orients after the first joint, the limb plane to the toe tip, the end break, Center plane, behaviour mirror, leaf orientation, unit scale, curve spacing with and without stretch, shared roll), `core/GuideFile` round trip, partial load and update. In Maya: guides to a skeleton to each module's template with no D57 error, a preset loaded under a guide and renamed, reparenting and scaling keep the rules, a count change renumbers and reports.

## 13. Phases

1. `core/GuideSolve` (`point`, `chain` with `pins`, `limb` with the foot) and `core/GuideFile`, with tests, and the planarity math. Maya-free, so a cloud session can do it.
2. The `rigGuide` node, pins, anchors, the draw override, `createRigGuide`, `saveRigGuides` and `loadRigGuides` (with partial load), `createRigSkeletonFromGuides`, `getRigJointPlanarity`. Needs a local build.
3. `curve` placement, roll pins, `aim`, counts and pin insert, `duplicateRigGuide`, live mirror.
4. mayadev: the file handler and a guide panel (proposed to mayadev).
5. Starter presets, and `createRigGuidesFromSkeleton`.

## 14. Open questions

1. **Leaf orientation:** "oriented to world" and "jointOrient (0, 0, 0)" are two different results. World means the leaf's world rotation is identity, whatever its parent. A zero `jointOrient` means the leaf copies its parent's orientation. Which one?
2. **A non-stretching curve:** each segment keeps a stored length and the joints walk the curve from its start (proposed). Or do the joints keep their share of the curve as it was when stretch was turned off?
3. **Renumbering:** renumber in order (proposed), or keep a joint's number when one is inserted and number the new one last?
4. **Where presets live:** a folder in the project (mayadev's `project.json`), a folder shipped in this repo beside `RigTemplates/`, or both?
5. **A chain's count:** changed by a command (proposed: no callbacks), or by an attribute-changed callback so typing `jointCount` in the channel box adds pins (one more callback to keep stable, D37)?
6. **Markers:** guides stay joints only (proposed), or later place a foot's pivot markers too?
