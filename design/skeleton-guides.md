# Skeleton guides: placement rigs that make a skeleton

**Status:** direction decided (D93, author, 2026-12-04), and the orientation rules of section 5 and the answers of the 2026-12-04 review agreed (D93 amendments). Sections 4 and 6 to 11 are proposals awaiting sign-off, and section 15 lists what is still open. Phase 1 is built (`core/GuideSolve`, `core/GuideFile`, core tests) and phase 2 is in progress; the rest is not built. Each guide kind's command is designed one at a time after this page is signed off.

A concept drawing of a guide scene (viewport, outliner, channel box, the leg plane with its computed `jointOrient`, an interactive finger curve, a preset load and the workflow) is `skeleton-guides-concept.html` beside this page: open it in a browser. Its geometry is illustrative, and its joint frames are computed by the rules of section 5.

## 1. The problem

Starting a new asset means copying a few files, the skeleton among them, and reshaping that skeleton by hand. A joint with children can't be scaled or reoriented on its own, so the author unparents the children, scales, rotates and translates, freezes transforms and reparents. Names and markup are typed per joint. A Ribbon's bind joints are placed one at a time, though they only need to lie along a curve. Reuse between assets is copy and adjust, with no structure, and orientation is only as consistent as the person placing the joints.

## 2. What is decided (D93)

- **The skeleton stays the rig's only input** (D2, D18). Guides are an input to making a skeleton (and its markers). They are never in a built rig and never drive a module's rest.
- **The workflow:** load guides, edit guides, save guides, create the skeleton and markers from the guides, save the skeleton and markers. `saveRigSkeleton`, `saveRigMarkers` and the build are unchanged.
- **Guides are authoring data, like markers:** placement locators in an editing scene and a file of their own.
- **Guides come before the template**, as the skeleton does. They never read or edit a template.
- **Guides are a rig in their own right, not another look for joints:** attributes such as joint count, enforced orientation rules, copying, a global scale, a scale per guide, and a parent the user can change.
- **Any joint may parent any other.** Joint parenting has none of the child plug and socket rules, so guide parenting is never validated beyond what Maya's DAG already refuses (a cycle).
- **Light and flexible** (author, 2026-12-04). Guides are used at the most creative, fluid stage of rigging, and they exist to save time. So they never block an edit: in the guide scene every problem is a drawn warning, and only `createRigSkeletonFromGuides` fails, on what would make a bad skeleton (a `(side, usage)` clash). Few nodes, few attributes, and no validation for its own sake.

Why the module-rest route was rejected: plans derive stored rests from joints in the read phase (the Ribbon's knots and offsets, the TwoBoneIk's offsets and `ControlPlacement`, the D57 checks), and rest is fixed at build (D27). Live rests would put plan math and validation into `compute()` and let the skeleton hash drift without a save.

## 3. The pieces

| Piece | What it is |
|---|---|
| **Guide set root** | One per scene, `guides_00_M_GDE`. Its uniform scale is the global scale |
| **Guide** | One per run of joints: its pins and a `rigGuide` node that solves its joints and draws them. A guide has no root transform of its own |
| **First pin** | The guide's first pin (`spine_00_M_GDE`) is its handle: it carries the guide's attributes in the channel box, its scale is the guide's scale, and the guide's other pins are its DAG children, so moving it moves the guide. Maya's "preserve child transforms" moves it alone |
| **Pin** | A locator the author moves (`spine_00_M_GDE_pin3`). A `rigControlNode` in a pin shape, as the marker locators are (D73) |
| **Roll pin** | A pin that only rotates, about the chain (section 6) |
| **Joint socket** | One transform per solved joint, driven by the `rigGuide` node. Nothing to select or move: it is what another guide parents under (section 7) |
| **Guide file** | `skeletons/{skeleton}/guides.json`, and the same format for presets (section 9) |

The solve math is Maya-free, in `core/GuideSolve`, and testable without Maya. The `rigGuide` node is a thin adapter with a draw override (section 8). Its MTypeId would be the next free one, 0x002198.

**Guides are named by the joints they lay out, not by module.** Guides don't know about templates. Each module's page says which guide kind makes joints it accepts.

## 4. Guide kinds

| Kind | Pins | Makes | Used for |
|---|---|---|---|
| `point` | 1, a full frame | 1 joint | Layout root, a SingleJoint, a lone joint (a jaw, a prop) |
| `chain` | by `placement` (below), and a roll pin | `jointCount` joints | FkChain (spine, neck, fingers), an FkHierarchy branch, a SingleJoint stack, a Ribbon's bind joints |
| `limb` | `start`, `mid`, `end`, `pole`, and with `footJoints` on, `ball` and `toeTip` | 3 joints, or 5 with the foot | TwoBoneIk, with a ReverseFoot's toe and toe tip on a leg |
| `aim` | `origin`, `target`, `up` | 3 joints: the aim joint and the target and up joints Aim selects (`export` false by default) | Aim |
| `marker` | 1, a full frame | 1 marker, following the joint socket it is parented under | A foot's pivots (heel, banks, toe pivots), any marker (D73) |

**Attributes** on a guide's first pin: `name` (the base), `side`, `export`, `skin`, `mirror`, and the kind's own (`jointCount`, `startIndex`, `placement`, `planar`, `stretch`, `endOrient`, `footJoints`). `setRigGuideDisplaySize(displaySize=)` sizes every guide's pin spheres, axes and joint frames together (default 2, for a rig in metres; a rig in centimetres wants about 7), and a guide made later takes the same size. The `rigGuide` node holds the display ones (`showAxes`, `showPlane`, `opacity`, section 8), so the first pin stays short. mayadev's guide panel shows the same attributes (proposed to mayadev).

**A count is an attribute** (author, 2026-12-04). Typing `jointCount` in the channel box or the panel changes the guide: the `rigGuide` node's attribute-changed callback queues the change as its own undoable step, as a command run on idle, so adding pins never happens inside a callback or during evaluation (D37 asks for callbacks kept few and stable: this is one per guide node, made in its `postConstructor` and removed with it).

**A foot** is a `limb` with `footJoints` on and five `marker` guides under its `end` socket, all in one leg preset. The markers take the usages the ReverseFoot selects. `createRigMarkersFromGuides` makes their locators, and `saveRigMarkers` (built) writes `markers.json` with each marker's offset from its joint.

### Chain placement

`placement` chooses how a chain's joints are positioned:

- **`pins`:** a pin per joint. Changing `jointCount` keeps the chain's length: the pins are spread evenly by length along the line through the old ones, so the two ends stay and the pins between move (author, 2026-12-04). A guide hung from a joint, and a joint's roll offset, go to the joint nearest their old place. `insertRigGuidePin(guide, index=2)` splits the segment after joint 2 at its middle, and `removeRigGuidePin` removes one.
- **`curve`:** `shapeCount` shape pins (2 or more) define a curve, and the joints ride it. Changing `jointCount` respreads the joints with nothing else moving. With `stretch` on (a Ribbon's bind joints) the joints spread over the whole curve by arc length, with `spacing` `even` or `ends` (denser at both ends). With `stretch` off (fingers) each segment keeps its stored length, the joints walk along the curve from the start by those lengths, and the curve past the last joint draws dimmed (agreed, author, 2026-12-04). The lengths are the guide's `segmentLengths`, set evenly over the curve when the guide is made, and `fitRigGuideLengths` spreads them over the current curve again.
  - **`fit`** (author, 2026-12-08) chooses the curve's relation to the shape pins: `through` (the default) passes through every pin, `cv` makes the pins the control vertices of a clamped cubic B-spline, so the curve starts on the first pin and ends on the last and is pulled toward the ones between without touching them, as a Maya CV curve is. Fewer than four pins give the highest degree they allow (three: a parabola). It is for a long even curve such as a tail, which takes a few pins far off the line, where the through curve needs many. The joints still ride the curve by arc length and are not draggable along it. The guide draws the line through the pins in grey. `fit` is written to the file only when it is `cv`, so older files are unchanged.

A chain also has `planar` (section 5, rule 3), on in the finger preset and off in the spine preset.

A chain's `startIndex` (default 0) is the number its first joint's name takes, and it is also the number in the guide's own name (`armRibbon_03_L_GDE`). A limb's ribbon is two chains: `armRibbon` from the shoulder (joints 00 to 02) and `armRibbon` with `startIndex` 3 from the elbow (03 to 05), so the lower pins and joints follow the middle joint, as the skeleton parents them. One chain has one parent, so a ribbon cannot be one guide. Keep the joint count even by convention. The file writes `startIndex` only when it is not 0.

### Limb

A limb is planar from its `start` to its last joint: a leg from the hip down to the toe tip, all in the plane through `start`, `end` and `pole`, and the `mid`, `ball` and `toeTip` pins are projected onto it. After `start`, the joints bend about Z only.

`endOrient` breaks the plane at the end joint (the ankle or the wrist) when the hand or foot points off the plane: `plane` (default) keeps the end joint bend-only, and `pin` gives it the full frame of its pin. With the foot on and `endOrient` `pin`, the ball and toe tip lie in the plane of the ankle's own frame and bend about its Z.

An anchored Ribbon (twist joints on a limb) is a `chain` with `placement` `curve` parented under a `limb`, taking the limb's joints as its curve. Its own design comes with the per-kind pass.

## 5. Orientation rules (agreed, author, 2026-12-04)

Every joint a guide makes follows these rules, so every rig built on a guided skeleton is oriented the same way. They are the skeleton convention (D93 amendment).

1. **Primary axis X points down the chain**, toward the child.
2. **Z is the bend axis.**
3. **A planar chain bends on Z only after its first joint.** The first joint has a full three-axis orientation. Every joint after it has a `jointOrient` about Z only, so the chain lies in the first joint's XY plane. Fingers and limbs are planar. A limb's end joint may break the plane (`endOrient` `pin`), and joints after a break bend on Z only in the end joint's own plane.
4. **The pole or up side is the joints' -Y side**, as `ControlPlacement::placeLimb` already assumes when a straight limb has no bend.
5. **Center joints are on the X = 0 plane.** The solve projects a `Center` guide onto the plane, and a pin left off it draws a warning. Amended 2026-12-09 (author feedback: the red ring appeared on a skirt joint under a rotated pelvis, and a `Center` curve chain was flattened when its root was rotated): only the first pin of a root `Center` guide is held to the plane. The other pins are in the first pin's frame, and a hanging guide's are in its parent's, so a turned root or parent moves them off the world plane legitimately.
6. **Right is the behaviour mirror of left:** a `Right` joint is its `Left` source reflected across X = 0, with all three axes then negated, so the same rotate values pose both sides mirror-wise (D34's `mirrorCopy` and `mirrorNegate`). X points up the chain on the right, which D57 accepts.
7. **A leaf joint (no child anywhere in the skeleton) has a zero `jointOrient`:** it copies its parent's orientation (author, 2026-12-04). Whether a chain's last joint is a leaf is known only across the whole set: a neck's last joint with a head guide under it is not a leaf. A non-leaf end follows its chain's rule: bend-only in a planar chain, or `endOrient`.
8. **Joint output is orthonormal with unit scale and no shear.** Scale on a pin, a guide or the set root moves positions only. The rest goes into `jointOrient`, and `rotate` is zero, as `loadRigSkeleton` already does.
9. **`aim`:** the aim joint's X points at `target` and its Z toward `up`, as the Aim module expects, so it rests with no offset.
10. **A marker takes its pin's frame**, and a `Right` marker is mirrored by rule 6.

**Checking planarity on any skeleton.** A command (name to settle: `getRigJointPlanarity`) takes joints, guided or not, and reports per joint how far it is from bending on Z only: the X and Y parts of its local orientation, in degrees. A guide reports the same live as a warning. It works on existing assets before they move to guides. A fix is a later choice.

## 6. Roll

A chain's roll comes from one **roll pin** at the chain's start. Rotating it rolls every joint at once, so no twist builds up between joints, which a roll per joint would allow.

- On a **planar** chain the roll pin is the only roll: it sets the plane, and the chain cannot twist.
- On a **non-planar** chain (a spine, a tail, a Ribbon's bind joints) each joint can also have its own roll pin, a DAG child of the shared roll pin, so a joint's roll is an offset on top of the shared one. New ones are at zero offset. Along a `curve` chain the roll between pins is carried along the curve without twist.
- A limb has no roll pin: its pole sets the plane.

## 7. Parenting, scale and copying

**Guides parent by DAG, and the user reparents with Maya's own parent.** A guide's first pin is a DAG child of a joint socket of another guide (or of the set root). Moving, rotating or scaling the parent guide carries the child, because DAG inheritance is on in a guide scene. That is a deliberate exception to D1, which is about rigs: guides make no rig, and Maya's parent command, the outliner drag and "keep world position" are exactly the behaviour wanted. The socket a guide sits under is the joint parent in the skeleton. Any socket is a valid parent.

- **Global scale:** the set root's scale.
- **Scale per guide:** the first pin's scale. It scales the guide's pins and every guide under it (the arm's scale carries the hand and fingers). Joint scale stays 1 (rule 8).
- **A parent whose count changes:** a socket removed by a lower count first moves its children to the guide's new last socket. The last socket is also `end`, so a guide on a neck's `end` stays on the last joint when the neck gains one.

**Copying:**

- `duplicateRigGuide(guide, name=..., side=...)` copies a guide and everything under it with new names. Fingers are one finger guide copied.
- `mirror` on a `Left` guide makes its `Right` guide, driven live by rule 6. Turning `mirror` off on the `Right` guide bakes it into its own pins, so the two sides can differ.
- Loading part of a file under a guide in this scene is how presets work (section 9).

## 8. What the guides draw

The `rigGuide` node draws what it will make and why:

- **Joints and markers:** bones and joint spheres, each joint's axes in Maya's red, green and blue (`showAxes`), names, and each marker as the `Axis` shape the marker locators use. `opacity` fades them, so the model and the pins stay readable (author, 2026-12-04).
- **Planes:** a planar chain or a limb draws its plane as a faint quad through its joints (`showPlane`), and a limb's foot after a break draws its second plane.
- **Pole:** a line from the limb's `mid` to `pole`, and the pole's projection onto the plane.
- **Aim:** the aim line from `origin` to `target`, and the up line to `up`.
- **Roll:** the shared roll pin's -Y as a short arrow at the chain's start, so the up side is visible.
- **Curve:** a `curve` chain's curve, dimmed past the last joint when it doesn't stretch.
- **Warnings, in red, with the reason in `getRigGuides`:** a pin on another pin, a straight limb with no pole offset, a planar chain whose pins are off its plane (they are projected, so the joints won't sit on the pins), a `Center` pin off X = 0, a non-stretching curve shorter than its segments, a `(side, usage)` clash.

## 9. Presets

A preset is a guide file holding a few guides (a finger, a hand, a spine, an arm, a leg with its foot pivots) in the same format as an asset's `guides.json`, so there is no second format. Loading one places it under a guide in the scene. Renaming on the way in (`name`, `side` flags) is not built; the file's names are kept:

```python
cmds.loadRigGuides(file="finger", parent="hand_00_L_GDE.end")
```

- **Where they live:** a new top-level folder in this repo for content, source data that is not code (author, 2026-12-04): `content/guides/` (author, 2026-12-04), beside `cpp/` and `python/` (`RigTemplates/` was removed 2026-12-13). A `file` given as a bare name is looked up there, and a path is read as a path. `RigModules.mod` puts the folder on an environment variable so the plugin finds it wherever the module is installed. The folder name is open (question 1).
- **Template presets** go in the same area later (`content/templates/`), once templates change less often. The example templates are the test fixtures (`tests/maya/fixtures/templates/`) since `RigTemplates/` was removed.
- `guides` picks which guides of a file to load, so any asset's file is a preset source too.
- `name` renames the top guide loaded. `side` moves the whole load to that side and mirrors it.
- The preset's top guide keeps its offset from its stored parent socket, now under the new socket. Its scale comes with it, and the set's global scale applies on top.
- A hand is a preset of five fingers under a `point`, and a biped is presets of presets.

## 10. Names and markup

The guide decides every joint's name and markup from rules, never typed per joint:

| Kind | Names (`Left` shown) | Usage |
|---|---|---|
| `chain` | `<name>_00_L_JNT` to `<name>_<n-1>_L_JNT` | `<name>_00` to `<name>_<n-1>` |
| `limb`, `aim` | one name per joint on the guide (`jointNames`: `thigh`, `shin`, `foot`, `ball`, `toeTip`), each `<jointName>_00_L_JNT` | the joint name |
| `point` | `<name>_00_L_JNT` | the name |
| `marker` | `<name>_00_L_MRK` | the name, with `joint` the socket's joint |

- **A chain's joints are renumbered in order along it** (author, 2026-12-04), so inserting one renumbers every joint after it. Names are public API (weights, poses and templates select by markup), so `createRigSkeletonFromGuides` reports what changed against the skeleton it replaces: joints added, removed, and moved by more than a tolerance.
- The usage follows the rule `NamingConvention` already applies to controls with no joint: a trailing `_NN` is the index.
- `export` and `skin` are per guide, and `aim` defaults its target and up joints to `export: false`.
- `(side, usage)` must be unique across the set, joints and markers each in their own namespace, as D73 has it.
- Renaming a guide renames its joints on the next create, the only rename path, so a name never drifts between a guide and its joints.

## 11. The input, making the skeleton, the file

**Input.** Guides read no template and no rig. A set starts from a preset, another asset's guide file, `createRigGuide(kind="chain", name="tail", side="Center", jointCount=8, placement="curve", parent="spine_00_M_GDE.end")`. Guides are one way: nothing makes guides from a skeleton (author, 2026-12-04). The model is the visual reference pins are placed against. Nothing reads it.

**Making the skeleton and markers:**

```python
cmds.loadRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
# edit pins, counts, parents
cmds.saveRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
joints = cmds.createRigSkeletonFromGuides("guides_00_M_GDE", namespace="skel")
cmds.saveRigSkeleton(*joints, file="C:/assets/hero/skeletons/body/skeleton.json")
markers = cmds.createRigMarkersFromGuides("guides_00_M_GDE", namespace="skel")
cmds.saveRigMarkers(*markers, file="C:/assets/hero/markers/body/markers.json")
```

`createRigSkeletonFromGuides` makes the joints the guides preview, named, marked, parented and at rest, in the namespace. `createRigMarkersFromGuides` does the same for the markers, as marked locators on those joints. Each fails before changing the scene on what would make a bad file, all listed at once. The results are plain joints and locators: nothing connects them to the guides afterward.

**It updates in place** (author, 2026-12-04). A joint already in the namespace with a name a guide makes is kept, the same node, so its Maya UUID and every connection to it survive. Only its rest (`translate`, `jointOrient`, `rotate` zeroed, `scale`), its markup and its parent change. Only missing joints are created. The same goes for marker locators.

- **Matching is by name.** Names are the public API, so a node follows its name: after a pin is inserted and the chain renumbers, `tail_03_M_JNT` stays the same node at the position the new `tail_03` takes, and the last joint is the new node.
- **Joints no guide makes are left alone**, such as a prop joint added by hand. When one hangs under a joint a guide makes, it stays under that same node.
- **A joint a guide no longer makes** (a lower count, a removed guide) is listed and kept. It is deleted only with `removeUnguided=True`, because deleting drops its id, and joints under it move up to its parent first.

**What a create would undo is shown first.** Before changing anything it compares the guides with the joints in the namespace and returns the joints it will move (by more than a tolerance), create, and leave unguided. A hand edit is never undone silently. With `query=True` it only returns that report.

Editing joints by hand after is allowed. The guide file records the hash of the skeleton it last made, so loading guides beside a skeleton with another hash is a status, never an error (D70). Guides are one way (author, 2026-12-04): nothing pulls a hand edit back into them. A hand edit is a one-off fix, or it is redone on the guides.

**Moving an existing asset onto guides** needs no command of its own: load the asset's skeleton, place guides over it (from presets), and create the skeleton in place in the same namespace. Joints whose names the guides make keep their nodes, the report lists every joint the rules move, and joints the guides don't make are left alone. The rests and the skeleton hash change, so its animation takes the joint-clip path (section 13).

**The file:**

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "scale": 1.0,
    "guides": [
        {"name": "spine_00_M_GDE", "kind": "chain", "side": "Center", "parent": null, "placement": "pins", "jointCount": 4, "planar": false,
         "export": true, "skin": true, "pins": {"pin0": [16 numbers], "pin1": [16], "pin2": [16], "pin3": [16], "roll": [16]}},
        {"name": "leg_00_L_GDE", "kind": "limb", "side": "Left", "mirror": true, "parent": ["spine_00_M_GDE", 0], "footJoints": true, "endOrient": "plane",
         "jointNames": ["thigh", "shin", "foot", "ball", "toeTip"], "pins": {"start": [16], "mid": [16], "end": [16], "pole": [16], "ball": [16], "toeTip": [16]}},
        {"name": "heel_00_L_GDE", "kind": "marker", "side": "Left", "mirror": true, "parent": ["leg_00_L_GDE", 2], "pins": {"pin0": [16]}}
    ]
}
```

- The first pin is relative to the parent socket (scale included), and the other pins to the first pin. A joint roll pin is relative to the shared roll pin.
- `parent` is a guide name and a socket: a joint index or `"end"`.
- A mirrored `Right` guide is not stored while it follows its source. It is stored as its own guide once `mirror` is off.
- One guide per line, sorted by name, as the skeleton and markers files are.
- The asset model's `fileTypes` gains `"guides": {"path": "skeletons/{skeleton}/guides.json"}`, and mayadev gains a handler beside its skeleton and markers handlers. Proposed to mayadev, not made.

## 12. Deferred: guides helping to write templates

Guides could later help write templates in a friendlier way: a guide set knows which runs of joints exist and how they hang together, which is most of a template's `moduleArgs` and `parentStructure`. That is deferred until it is clear how (author, 2026-12-04). Until then guides never read or write a template, and nothing here should be shaped for it. The first draft's starter-template export is withdrawn on the same grounds.

## 13. Impact

- **Public names:** the `GDE` suffix (amends D58), the `rigGuide` node, the commands (`createRigGuide`, `saveRigGuides`, `loadRigGuides`, `getRigGuides`, `duplicateRigGuide`, `insertRigGuidePin`, `removeRigGuidePin`, `fitRigGuideLengths`, `getRigJointPlanarity`, `createRigSkeletonFromGuides`, `createRigMarkersFromGuides`), the guide file keys, the presets folder, and the naming rules of section 10. Nothing in a rig changes name.
- **Poses, animation, export, weights:** none from the guides themselves. A skeleton made from guides is an ordinary skeleton. Renumbering joints changes their markup, which `createRigSkeletonFromGuides` reports. Moving an existing asset onto guides re-orients its joints to the rules, which changes its rests and hash, so its animation goes through the joint-clip path. That's a migration to choose per asset, never automatic.
- **Maintenance surface:** one node type with a draw override and one attribute callback, five kinds in `core/GuideSolve`, one file format with an update table (D33), the commands, a presets folder, and mayadev's guide panel and file handler. The module gate gains one line: "which guide kind makes its joints". Guides never run in a rig, so they add no evaluation cost.
- **Tests:** `core/GuideSolve` per kind and rule (planar Z-only orients after the first joint, the limb plane to the toe tip, the end break, Center plane, behaviour mirror, zero orient on leaves, unit scale, curve spacing with and without stretch, shared roll, marker frames), `core/GuideFile` round trip, partial load and update. In Maya: guides to a skeleton to each module's template with no D57 error, a leg preset's markers to a ReverseFoot build, a preset loaded under a guide and renamed, reparenting and scaling keep the rules, a count typed in the channel box renumbers, undoes in one step and reports.

## 14. Phases

1. `core/GuideSolve` (`point`, `chain` with `pins`, `limb` with the foot, `marker`) and `core/GuideFile`, with tests, and the planarity math. Maya-free, so a cloud session can do it.
2. The `rigGuide` node, pins, sockets, the draw override, `createRigGuide`, `saveRigGuides` and `loadRigGuides` (with partial load and the presets folder), `createRigSkeletonFromGuides`, `createRigMarkersFromGuides`, `getRigJointPlanarity`. Needs a local build.
3. `curve` placement, roll pins, `aim`, the count callback and pin insert, `duplicateRigGuide`, live mirror.
4. mayadev: the file handler and a guide panel (proposed to mayadev).
5. Starter presets (finger, hand, spine, neck and head, arm, leg with foot pivots, tail).

## 15. Open questions

None. Sections 4 and 6 to 11 await sign-off.

## 16. Later (author, from GUI testing, 2026-12-04)

- **The solved joints should read stronger than the guide's own pins.** On a chain the pins' red, green and blue axes stand out more than the solved joints' axes, though only the pins' positions are used (the joints' orientation is solved). Make the solved-chain drawing the more prominent of the two, and let a pin that only gives a position draw as a point or small sphere, with the full axes kept for a pin whose rotation counts (a point or marker frame, the roll pin, a limb's end pin with `endOrient` `pin`). Touches the pin's `rigControlNode` shape in `GuideScene` and the draw sizes. Done (2026-12-04): position-only pins are small white spheres (`guidePinUsesRotation`), the solved joints' axes are opaque at line width 3.5 and the draw size is 0.9 of the display size. The sizes are guesses until a viewport check.
