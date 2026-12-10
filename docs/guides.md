# Skeleton guides

A guide is a placement rig that lays out a skeleton: a few pins you move in an editing scene, and a `rigGuide` node that solves the joints those pins imply, draws them and keeps them oriented by one set of rules. `createRigSkeletonFromGuides` then makes the skeleton, and `createRigMarkersFromGuides` the markers. Guides are authoring data, like markers: they are never in a built rig, the skeleton stays the rig's only input, and nothing reads a guide at build time. Guides are one way. Nothing makes guides from a skeleton, and a hand edit to the joints is never pulled back into them.

```python
cmds.createRigGuide(kind="point", name="pelvis", side="Center")
cmds.createRigGuide(kind="chain", name="spine", side="Center", jointCount=5, parent="pelvis_00_M_GDE.0")
cmds.createRigGuide(kind="limb", name="leg", side="Left", jointNames=["thigh", "shin", "foot", "ball", "toeTip"],
                    footJoints=True, parent="pelvis_00_M_GDE.0", mirror=True)
# ... move the pins ...
cmds.saveRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
joints = cmds.createRigSkeletonFromGuides(namespace="skel")
cmds.saveRigSkeleton(*joints, file="C:/assets/hero/skeletons/body/skeleton.json")
markers = cmds.createRigMarkersFromGuides(namespace="skel")
cmds.saveRigMarkers(*markers, file="C:/assets/hero/markers/body/markers.json")
```

Every command is in [commands.md](commands.md#createrigguide). Guides never block an edit: a problem is a red drawn warning, listed by `getRigGuides`, and only `createRigSkeletonFromGuides` fails, on what would make a bad skeleton.

## What is in the scene

| Piece | What it is |
|---|---|
| Guide set root | `guides_00_M_GDE`, made with the first guide. Its scale is the global scale: it moves positions only |
| Guide | One per run of joints, named `<name>_<NN>_<L\|R\|M>_GDE` (`spine_00_M_GDE`). It is its first pin, the guide's handle: it carries the guide's attributes and is the parent of its other pins, so moving it moves the guide, and its scale is the guide's scale. On a chain, limb or aim the handle is a larger white sphere, so it is the pin that is picked where the roll pin meets it. A point or marker is its own frame and draws axes |
| Pin | A `rigControlNode` you move: `<guide>_pin1`, `_pin2` on a chain, `_start`, `_mid`, `_end`, `_pole`, `_ball`, `_toeTip` on a limb, `_origin`, `_target`, `_up` on an aim. A pin that only gives a position is a small white sphere. One whose rotation counts (a point or marker frame, a limb end pin with `endOrient` `pin`) draws its axes. A limb's `_pole` is a larger orange diamond: it sets the limb's plane, so it is the pin to move to turn the plane |
| Roll pin | `<guide>_roll`: rotating it rolls every joint of a chain at once. It draws shorter axes out along its own X, away from the handle, like a lever to turn. A non-planar chain also has `<guide>_roll<j>` for each joint, a child of the shared one, that adds a roll to that joint alone |
| Joint socket | `<guide>_socket<j>`: one transform per solved joint, driven by the solver. Nothing to select or move. A guide hangs under another guide's socket |
| Solver | `<guide>_solver`, a `rigGuide` node (MTypeId `0x002198`). It reads the pins' world matrices and writes each joint's world, local and socket matrices and the warnings. The guide's settings are its attributes |
| Draw | `<guide>_draw`, a `rigDraw` node (`0x002199`) that draws the solver's output: bones, joint frames, planes, the pole line, the roll arrow, the curve and the warning rings. The draw transform hangs under the guide's first pin (a Right guide's, under its root), so deleting the pins in the outliner deletes the drawing, the solver and the sockets with them |

A guide hangs by the DAG. Its first pin is a child of a joint socket of another guide, or of the set root, and Maya's own `parent` command (or an outliner drag) reparents it. Moving, rotating or scaling a parent guide carries its children. Any joint may parent any other: only a cycle is refused. A guide's settings follow the DAG, so a hand reparent updates which guides count as the leaf of their parent the next time the scene is read.

## Guide kinds

| Kind | Pins | Makes | Used for |
|---|---|---|---|
| `point` | one, a full frame | one joint | a layout root, a jaw, a lone joint |
| `chain` | by `placement`, and a roll pin | `jointCount` joints | a spine, neck, fingers, a tail, a ribbon's bind joints |
| `limb` | `start`, `mid`, `end`, `pole`, and with `footJoints` `ball` and `toeTip` | three joints, or five with the foot | a TwoBoneIk, with a ReverseFoot's toe and toe tip on a leg |
| `aim` | `origin`, `target`, `up` | three joints: the aim joint, and the target and up joints an Aim module selects (`export` defaults to false for those) | an Aim module |
| `marker` | one, a full frame | one marker, following the joint socket it is parented under | a foot's pivots, any marker |

A limb is planar from its `start` to its last joint: the plane through `start`, `end` and `pole`, with `mid`, `ball` and `toeTip` projected onto it. `endOrient` `plane` (the default) keeps the end joint bend-only. `pin` gives it the full frame of its pin, for a hand or foot that points off the plane. The ribbon on a limb is not part of a limb guide (see `startIndex` below).

### Chains

`placement` sets how the joints are positioned:

- **`pins`** (the default): a pin per joint. `setRigGuideJointCount` keeps the chain's length: the pins are spread evenly by length along the line through the old ones, the two ends stay, and the pins between them move. A bent chain spaces by length around the bend. A guide hung from a joint, and a joint's roll offset, go to the joint nearest their old place. `insertRigGuidePin` splits a segment at its middle, and `removeRigGuidePin` removes a pin, never the first.
- **`curve`**: `shapeCount` shape pins (2 or more) define a curve and the joints ride it. Changing `jointCount` respreads the joints on the same curve. With `stretch` on, the joints spread over the whole curve by arc length, `spacing` `even` or `ends` (closer at both ends). With `stretch` off, each segment keeps its stored length (`segmentLengths`), the joints walk along the curve from the start, and the curve past the last joint is drawn dimmed. `fitRigGuideLengths` stores the lengths that spread the joints evenly over the curve as the pins are now.

`planar` makes a chain bend on Z only after its first joint. Turn it on by typing the attribute, but not off: a planar chain has no joint roll pins, so `getRigGuides` reports the missing pins until it is planar again. Make the guide again for a non-planar chain. Deleting a guide's pins in the viewport leaves its `<guide>_draw` node, and a new guide with the name is refused until that is deleted too. Typing a new value into a chain's `jointCount` attribute runs `setRigGuideJointCount` on idle as one undo step.

**`startIndex`** (chain only, default 0) is the number the chain's first joint takes in its name, and the number in the guide's own name (`armRibbon_03_L_GDE`). A limb's ribbon is two chains because a chain has one parent: `armRibbon` from the shoulder (joints 00 to 02) and `armRibbon` with `startIndex` 3 from the elbow (joints 03 to 05).

### Mirror

`mirror` on a Left guide makes its Right guide, `leg_00_R_GDE`, as a follower with no pins of its own: it solves the Left guide's pins mirrored, so it is always the other side. It hangs under the same joint, or under the Right guide of that joint's guide when that is mirrored. Turning `mirror` off, on either guide, bakes the follower into a guide with its own pins, so the two sides can differ. A guide on the Right that is not mirrored can hang from the Right guide of a mirrored guide (`parent="leg_00_R_GDE.1"`), for a prop on one side only. The file holds no follower, so that parent names a guide the file lacks, and it is valid because the Left guide is mirrored. A follower is not saved in the guide file and cannot be duplicated: copy the Left guide.

### Copying

`duplicateRigGuide` copies a guide and every guide under it, under the same joint, with the lowest free index. A mirrored guide's copy is mirrored, with its own Right guide.

### Renaming and deleting

`renameRigGuide` gives a guide a new full name and renames every node of it (pins, sockets, plane, solver, draw node) and its Right guide's. The guides under it stay under it, because they hang by the DAG. `deleteRigGuide` deletes a guide with its nodes, its Right guide and every guide under it. Neither works on a Right guide that follows its Left one: use the Left guide.

## Orientation rules

Every joint a guide makes follows these rules, so every rig built on a guided skeleton is oriented the same way.

1. X points down the chain, toward the child.
2. Z is the bend axis.
3. A planar chain bends on Z only after its first joint, which has a full three-axis orientation. A limb's end joint may break the plane (`endOrient` `pin`).
4. The pole or up side is the joints' -Y side.
5. A Center joint is on the X = 0 plane. The solve projects it, and a pin left off the plane draws a warning. Only a root Center guide's first pin is held to the plane. Its other pins are placed in the first pin's frame, and a guide that hangs from another is placed in that guide's frame, so turning a guide's root (or a pelvis a skirt joint hangs from) carries the whole guide, curve and joints, off the plane as one piece, with no warning.
6. Right is the behaviour mirror of Left: the Left joint reflected across X = 0 with all three axes negated, so the same rotate values pose both sides.
7. A leaf joint (no child anywhere in the skeleton) has a zero `jointOrient`: it copies its parent's orientation. A chain's last joint is not a leaf when a guide hangs under it.
8. Joint output is orthonormal, with unit scale and no shear. Scale on a pin, a guide or the set root moves positions only. The rest goes into `jointOrient` and `rotate` is zero.
9. An aim joint's X points at `target` and its Z toward `up`.
10. A marker takes its pin's frame, and a Right marker is mirrored by rule 6.

`getRigJointPlanarity` reports how far any joints, guided or not, are from bending on Z only.

## Names

The guide decides every joint's name and markup, never typed per joint:

| Kind | Joint names (Left shown) | Usage |
|---|---|---|
| `chain` | `<name>_00_L_JNT` to `<name>_<n-1>_L_JNT`, numbered from `startIndex` | `<name>_00` to `<name>_<n-1>` |
| `limb`, `aim` | one name per entry of `jointNames`, each `<jointName>_00_L_JNT` | `<jointName>_00` |
| `point` | `<name>_00_L_JNT` | `<name>_00` |
| `marker` | `<name>_00_L_MRK` | the name, with `joint` the socket's joint |

A chain's joints are numbered in order, so inserting a pin renumbers every joint after it. Names are public API (weights, poses and templates select by markup), so `createRigSkeletonFromGuides` reports what a make changes. `(side, usage)` must be unique across the set, joints and markers each in their own namespace, and a clash is the one error a make fails on. A guide's `export` and `skin` flags set every joint it makes, except where a joint's role or its own entry says otherwise. An aim's target and up joints are neither exported nor skinned. A limb's end joint (the ankle or wrist) and its ball are skinned whatever the guide's `skin` says. A guide can carry `jointFlags`, a list of per-joint exceptions, `{"joint": 2, "skin": false}` (the joint's index, then `export` and `skin`, either or both), which win over the role. `cmds.setRigGuideJointFlags("leg_00_L_GDE", joint=1, skin=True)` sets one ([`setRigGuideJointFlags`](commands.md#setrigguidejointflags)). A mirrored guide's Right guide takes the Left guide's flags.

## Making the skeleton and markers

`createRigSkeletonFromGuides` makes the joints the guides preview, named, marked, parented and at rest, in the namespace. It updates in place: a joint already in the namespace with a name a guide makes keeps its node (so its Maya UUID and connections survive) and only its rest, markup and parent change, and only missing joints are created. A joint no guide makes is left alone, with what hangs under it, unless `removeUnguided` is on. `query=True` returns the report without changing anything: `{"created": [...], "moved": [...], "changed": [...], "unguided": [...]}`. `createRigMarkersFromGuides` does the same for the marker guides' locators, on the joints of the namespace. The results are plain joints and locators: nothing connects them to the guides afterward.

Guides are one way, and the guide file records the skeleton hash it last made: loading guides beside a skeleton with another hash is a status, never an error. To bring an existing asset onto guides, load its skeleton, place guides over it and make the skeleton in the same namespace: names the guides make keep their nodes, and the report lists every joint the rules move. The rests and the skeleton hash change, so existing animation takes the joint-clip path ([library.md](library.md)).

## Display size

`setRigGuideDisplaySize(displaySize=7)` sizes every guide's pin spheres, axes and joint frames, and a guide made afterwards takes the same size. The default is 2, for a rig in metres: a rig in centimetres wants about 7. With no flag it returns the current size. The solved joints draw at 0.9 of it. `loadRigGuides` and `createRigGuide` take `displaySize` for the guides they make.

The `rigGuide` node has `showPlane` (a limb or planar chain's plane, drawn as a faint quad), and the `rigDraw` node has `showAxes`, `showFills`, `opacity` and `size`. A `rigDraw` frame can also carry a `frameWeight` (0 to 1, dims the frame), a `frameLabel` (drawn at it) and a `frameAxesOnly` of 2 (a bar instead of axes): the [pose solver display](pose-solver.md#authoring) uses them.

## The guide file

`saveRigGuides` writes every guide of the scene, and `loadRigGuides` creates the guides of a file. Format version 1, one guide per line, sorted by name:

```json
{
    "formatVersion": 1,
    "skeletonHash": "727fc558f44954b9",
    "scale": 1.0,
    "guides": [
        {"name": "spine_00_M_GDE", "kind": "chain", "side": "Center", "parent": null, "mirror": false, "export": true, "skin": true,
         "placement": "pins", "jointCount": 4, "planar": false, "pins": {"pin0": [16 numbers], "pin1": [16], "pin2": [16], "pin3": [16], "roll": [16], "roll0": [16], "roll1": [16], "roll2": [16], "roll3": [16]}},
        {"name": "leg_00_L_GDE", "kind": "limb", "side": "Left", "parent": ["spine_00_M_GDE", 0], "mirror": true, "export": true, "skin": true,
         "footJoints": true, "endOrient": "plane", "jointNames": ["thigh", "shin", "foot", "ball", "toeTip"],
         "pins": {"start": [16], "mid": [16], "end": [16], "pole": [16], "ball": [16], "toeTip": [16]}}
    ]
}
```

- `scale` is the set root's scale. `skeletonHash` is the hash of the skeleton the guides last made, empty before one was made.
- `parent` is `null` or `[guide name, joint index or "end"]`.
- A pin is a 16-number matrix, row by row as Maya's `MMatrix`, translation in the last row, scale included. A guide's first pin (`pin0`, or `start`) is relative to its parent joint (the set's scale when there is no parent). Every other pin is relative to the first pin, except a joint's roll pin, which is relative to the shared `roll` pin, and a limb's `mid`, `ball` and `toeTip`, which are relative to the limb's plane frame so they turn with the plane when the pole moves.
- A chain writes `startIndex` only when it is not 0. A `curve` chain also writes `shapeCount`, `stretch`, `spacing` and `segmentLengths`, and `fit` (`"cv"`) when its shape pins are control vertices: a cv curve starts on the first pin and ends on the last but does not touch the pins between, and the guide draws the line through the pins in grey. Without `fit` the curve passes through every shape pin. A non-planar chain has a `roll<j>` pin per joint.
- A Right guide that follows its Left guide is not stored. It is stored as its own guide once `mirror` is off.
- `loadRigGuides` reads every problem at once and creates nothing when the file is invalid or a node a guide needs already has its name.

## Presets

A preset is a guide file with a few guides in the same format, so there is no second format. `saveRigGuides(file=..., guides=[...])` writes only the named guides (a guide whose parent is not among them is saved as a root, keeping its offset), and `loadRigGuides(file=..., guides=[...], parent="hand_00_L_GDE.end")` places the guides it names under a guide joint of the scene. A guide whose parent is not among the loaded guides hangs from `parent`, or from the set root. Any asset's `guides.json` is a preset source. A `file` given as a bare name (`"finger"`) is `<name>.json` in the folder the `RIGMODULES_GUIDES` environment variable names; anything with a folder or an extension is a path. `RigModules.mod` sets the variable to the repo's `content/guides` folder.

## The guides_from_skeleton tool

`tools/guides_from_skeleton.py` is a helper, not part of the system. `build(path)` reads a `skeleton.json` that uses the standard biped joint names and places a guide set over it: Center guides (pelvis, spine, neck, head) and mirrored Left guides (clavicle, arm and its ribbon as two chains, fingers, leg with its foot, leg ribbon), with the pins on the skeleton's rest world positions and the display size set to 4% of the pelvis-to-head height. Orientation is not read: the guides derive it from the pins, so check each joint's axes before making the skeleton. A guide whose joints the skeleton lacks is skipped with a note.

```python
import guides_from_skeleton
guides_from_skeleton.build("C:/assets/hero/skeletons/default/skeleton.json")
```

## Not built yet

The starter presets in `content/guides/`: the folder `RIGMODULES_GUIDES` names does not exist yet, so a bare preset name finds nothing until they are added.
