# Native curve controls

**Status:** Signed off by the author 2026-12-17 as D104 (amends D26 and D37), with one change to the proposal: `rigControlNode` stays for guide pins, marker nodes and pose ghosts (see "Scope" below). Being built on the branch `native-curve-controls`. The sections below are the proposal as written, corrected where the build found it wrong; each correction is marked.

A rig control becomes a native `transform` with native degree-1 `nurbsCurve` shapes, drawn by Maya. The fill and xray display go away for rig controls.

**Scope (found while starting the build, author's choice 2026-12-17).** `rigControlNode` is not only the rig's controls. Guide pins (`GuideScene`), marker nodes (`MarkerScene`) and pose-solver ghosts (`PoseSolverScene`) are also `rigControlNode`s, and the ghosts are filled xray spheres. The proposal said the node would be removed. The author kept it for those three, since none is animated per frame and the fill and xray still matter for the ghosts. So the node, its draw override, the mesh library and `getShapeMesh` stay. Only rig controls change.

## 1. Why

Viewport playback is the cost animators feel, and it is almost all the control's draw path, not module compute.

Measured 2026-12-17 on the 50-rig complex scene (27,450 controls, parallel evaluation, GUI, single 30-frame passes, about 10% run-to-run noise). A is native transforms with no shapes, B is native transforms with a native nurbs circle, C is today's `rigControlNode`. A and B are the floor scene with no rig layer.

| ms per frame | A transform | B transform + curve | C `rigControlNode` | C / B |
|---|---|---|---|---|
| Headless bench | 98 | 116 | 207 | 1.8 |
| Viewport suspended (evaluation) | 99 | 123 | 151 | 1.2 |
| Viewport drawn | 118 | 145 | 552 | 3.8 |

- Drawing the controls costs about 14 ms (A), 37 ms (B) and 528 ms (C).
- D37 found the cause: VP2's per-object overhead on an animated object that has an `MPxDrawOverride` registered. The override's flags don't change it, and a draw-nothing override costs nearly as much as the real one. Today's 19 µs per control matches D37's 20 µs on the complex rig.
- Alternatives measured or ruled out:

| Variant (D37 probe and 2026-12-17 probe, 5,000 flat animated controls, µs per control) | µs |
|---|---|
| Native transform | 2.2 |
| Native transform + native nurbs curve | 3.2 |
| Native transform + native polyCube | 3.4 |
| Native transform + custom `MPxSurfaceShape` with `MPxGeometryOverride`, wire only, shared shader | 7.5 |
| Same, wire + fill | 22.3 |
| Current `rigControlNode` | 8.5 to 11.6 |
| `rigControlNode` with no draw override, native curve child (D37) | 4.9 |

A custom shape is not cheaper than the draw override, and a mesh can't use `alwaysDrawOnTop` (author, verified 2026-12-17: only nurbs curves have it). `MPxSubSceneOverride` stays rejected (D37).

**Estimated effect, 50 rigs, viewport drawn:** about 552 ms (1.8 fps) falls to about 146 to 173 ms (5.8 to 6.8 fps). The range depends on whether the transform is also native (the evaluation difference between B and C is about 27 ms). This is arithmetic on the numbers above, not a measurement. At 20 rigs that is about 14.5 to 17 fps. The plain-transform floor for this rig is about 25 fps at 20 rigs, so 30 fps needs fewer controls or fewer node evaluations as well (D36).

## 2. The proposal

A control is:

- a native `transform` (`inheritsTransform` off, as now), carrying the rig attributes `rigModule` (message) and `controlMarkup` (string) with the names it has today, plus the channels its module adds;
- one native `nurbsCurve` shape child, degree 1 (linear), whose CV positions are the shape in the control's object space.

`Axis` is the one shape that needs three shape nodes (red, green and blue arrows, one override color each). Every other shape is one traced curve, as in the legacy mayadev library, which kept every shape as one polyline.

### Attribute mapping

| Today (`rigControlNode`) | Becomes |
|---|---|
| `shapeType` (enum) | A string attribute `shapeType` on the transform, holding the library name the curve was generated from. A label for the shape tools. The CVs are the truth. |
| `shapeTransform` (matrix) | Not an attribute. It lives in the `shapeState` JSON on the control and in the shape file; the CVs are the library shape through it (2026-12-18). |
| `wireframeColor` | `overrideEnabled`, `overrideRGBColors` and `overrideColorRGB` on the shape node (set on the shape, not the transform, so a control parented under another control doesn't inherit its color) |
| `wireframeAlpha` | `overrideColorA` on the shape (author verified it works) |
| `filled`, fill drawing | Removed (author, 2026-12-17) |
| `xray` | `alwaysDrawOnTop` on the shape (author verified it puts a curve in front of meshes). On by default, saved in the shape file (2026-12-18), so it is not an attribute of ours. |
| `shown` | The shape's `visibility`. The reason `shown` exists (hiding a control must not hide the controls parented under it) holds, because shape visibility doesn't cascade. Modules connect `fkVisible` and `ikVisible` to the shape. |
| Bounding box, selection, layers, isolate select, highlight | Native |

Also free: `lineWidth` on the curve shape. Not used until asked for.

### Finding a control

Code that tests `typeId == RigControlNode::id` and `cmds.ls(type="rigControlNode")` (mayadev, the perf harness) needs a replacement test where it means "a rig control". Proposed: a rig control is a transform with a `controlMarkup` attribute. `RigTraversal` already reads that attribute, so one helper (`RigTraversal::isControl`) replaces the type tests that mean a rig control. The ones that mean a ghost, a pin or a marker keep the type test. This is not on a hot path.

### Shape data

**Correction to the proposal:** the curves are not taken from the legacy mayadev file and the generator is unchanged. `core/getShapeCurves` traces each shape's existing mesh edges into curves at first use (depth first, lowest unused neighbour, so it is the same every run). A control then draws the wire it drew before, in the D26 orientation and the -1..1 cube, with no data to convert, and Capsule and Axis come for free. `tests/core/ControlShapeCurveTests.cpp` holds that every mesh edge is on a curve and no curve segment is not an edge. A shape with several connected parts gets one curve each. Most shapes are one curve. Measured by the core test: `ArchedDoubleArrow` 3, `CircleArrow` 2, `CircleStick` 2, `Pivot` 3 and `Axis` 6 (a shaft and a cone for each axis). `Axis` keeps its red, green and blue, so its curves carry a color of their own. The dense solids are many CVs on one curve (`Sphere` 190, `Capsule` 165, `Dome` 140), which is the wire they draw today. A shape whose edges can't be walked in one pass (a cube) retraces some, which costs a few extra CVs and draws nothing new. The legacy file stays a possible source for a cleaner solid (a sphere as three rings, not a dense mesh wire), if the author wants one.

### Shape file, format version 4 (revised 2026-12-18: the file holds the type and the transform, not points)

The first draft stored the curves' points. The author's correction: the file keeps `shapeType` and `shapeTransform`, as before, because a shape is a library shape placed by a matrix and the points are derived. A curve edited by hand is therefore not something the file could save, and the build locks the control points. Keyed by side and usage as now:

```json
{
    "formatVersion": 4,
    "controls": {
        "Left": {
            "arm": {
                "shapeType": "Circle",
                "shapeTransform": [8.0, 0.0, 0.0, 0.0, 0.0, 8.0, 0.0, 0.0, 0.0, 0.0, 8.0, 0.0, 5.0, -5.0, 0.0, 1.0],
                "xray": false,
                "wireframeAlpha": 0.5
            }
        }
    }
}
```

- The curves are `getShapeCurves(shapeType)` through `shapeTransform`: one curve for most shapes, several for a shape of separate parts (`Axis` has six). Loading rebuilds them, so every library shape draws exactly as the control did before.
- `xray` is each curve's `alwaysDrawOnTop`. `filled` is gone, and the update table's new step (version 3 to 4) drops it. Versions 1 to 3 otherwise load as they are.
- A control also carries `shapeState`, a JSON string `{ "transform": [16 numbers] }`, the matrix it was last given. `setRigControlShape` reads it, so choosing another shape type keeps the placement. It is on the transform because a control with six curves would otherwise hold six copies.
- Color is still not saved.

**Mirroring** keeps D26's meaning (reflect across world X = 0), applied to the points: a point in the source control's object space goes to world, is reflected, and goes into the mirror control's object space. I haven't read `ControlShapeScene.cpp` to see which world matrices today's command uses, and the implementation must use the same ones.

### Building a control

`createRigControl` creates the transform and then a curve shape under it. MEL is not allowed, so the undoable route is `MDagModifier::createNode("nurbsCurve", oTransform)` followed by setting the shape's `create` input with curve data through the modifier. Whether the modifier takes that plug value undoably (and what the node's history looks like afterwards) is the first thing to prove (section 6).

## 3. Alternatives considered

| Option | Result |
|---|---|
| **Native transform + curve (proposed)** | About 3.2 µs per control. Loses the custom node type. |
| `rigControlNode` kept as a plain `MPxTransform` with no draw override, plus a curve child | About 4.9 µs per control (D37 probe), so about 2 µs more than native, about 58 ms per frame at 27,450 controls by that arithmetic. Keeps the node type and its typed attributes. A fallback if the type must stay. |
| Polygon mesh child with fill | Cheap (3.4 µs) but meshes have no `alwaysDrawOnTop`, a mesh can't carry loose lines, and fill color needs per-color shaders. |
| Custom `MPxSurfaceShape` | Not cheaper (7.5 µs wire, 22 µs with fill), more custom code. Rejected. |
| `MPxSubSceneOverride` | Rejected in D37: world-space render items, no xray, selection, layers and isolate select reimplemented. |

## 4. Public API impact

Names are public API. Each of these needs the author's sign-off.

| Name | Change | Affects |
|---|---|---|
| Node type `rigControlNode` (D33) | No longer the type of a rig control. It stays for guide pins, markers and ghosts. Old rigs still open, with their old controls. | `cmds.ls(type=...)` in mayadev and the perf harness, `RigTraversal` |
| Attributes `shapeType` (enum to string), `shapeTransform`, `filled`, `xray`, `shown`, `wireframeColor`, `wireframeAlpha` | Removed or moved to override attributes on the shape | Asset Editor Shapes tab, the ghost controls of the pose solver, saved shape files |
| Shape file `formatVersion` | 3 to 4 (`filled` dropped), versions 1 to 3 load through the update table | Files in asset folders |
| Commands `saveRigControlShapes`, `loadRigControlShapes`, `mirrorRigControlShapes` | Same names, flags and returns, new file contents | mayadev's asset handlers and tools |
| Control names, `rigModule`, `controlMarkup`, channels | Unchanged | Saved poses, animation, exports |
| Node count | One shape node per control (two more for `Axis`) | Scene size and load time (not measured) |

### mayadev call sites (from `mayadev-callsites`, 2026-12-17; none edited)

- **Type lookups:** nine sites go through `rigmodules.query.RIG_CONTROL_TYPE` (`shapemodel.py:75`, `markupmodel.py:74`, `librarybrowser.py:219`, `posetools.py:26,169,198`, `rigpanel.py:187,225,330,376`). One helper, for example `rigmodules.query.filter_controls(nodes)`, replaces them. Several use `cmds.ls(selection=True, type=...)`, so they need the helper, not a type string.
- **Hardcoded type:** `core/posesolvers.py:30` (`GHOST_TYPE`, used at `:1370`), `tests/core/fake_posesolver_commands.py:59`, and six lines of `tests/asset/test_maya_asset_editor.py`.
- **Shape attributes:** `shapemodel.py` (the Shapes tab model: reads and writes `shapeType`, `filled`, `xray`, `wireframeAlpha`, `shapeTransform`) is the largest rewrite. `core/shapemath.py` decomposes `shapeTransform` and becomes unused or is reused for CV edits. `core/posesolvers.py:1362-1378` styles the ghost controls through `shapeType`, `wireframeAlpha` and `filled`, and needs a new mechanism (a curve swap and `overrideColorA`). `maya_ui/asseteditor.py:653` fills its combo from the plugin's shape list.
- **Commands:** `assethandlers.py:224,227`, `assettools.py:886,903,1410` and `shapemodel.py:194` call the three shape commands. They keep working if the contracts hold.
- **Benefit:** `rigpanel.py:82-97` `control_color` already reads native shape overrides, so it starts working for controls.
- Tests to update: `test_maya_asset_editor.py`, `test_maya_asset_handlers.py`, `test_maya_asset_tools.py`, `test_core_posesolvers.py` and the view fakes.

## 5. Migration

Rigs are rebuilt from their template, as D24 sets for every earlier change. Shapes survive through the shape file: a version 2 file converts exactly. Saved animation and poses key on control names and channels, which don't change. Whether the keys on an old scene survive a rebuild is not verified.

No in-place conversion of an existing `rigControlNode` is proposed. It would have to move every connection, set and layer membership and animation curve onto a new node, and the rebuild does that already.

## 6. What to prove before building

1. **Undoable curve creation without MEL** through `MDagModifier` (section 2). If it can't be undone cleanly, the build needs another route.
2. **The look** in a viewport: `alwaysDrawOnTop` in front of a shaded mesh, `overrideColorA` alpha, `overrideRGBColors`, with a screenshot. The author has verified the first two individually.
3. **Every shape as one traced curve** that reads correctly after the generator re-orients it, including `CircleStick`, `Pivot` and `Capsule` (not in the legacy file), and `Axis` as three shapes.
4. **Playback cost on the real rig**: 50-rig complex scene with native curve controls, drawn and suspended. B above is the floor with curves, not the rig, so the estimate in section 1 isn't confirmed on the rig.
5. **Shape-node cost at load**: 27,450 more nodes in the scene (open time, file size).
6. **`shown` through shape visibility** under parallel evaluation: the module's blend drives it by connection, and `rigControlNode::postEvaluation` exists today only to handle that case for the custom node.
7. **Golden snapshots and `ModuleContract`** record control attributes and types. They change.

## 7. Phases (if signed off)

1. Prove items 1 and 2 with a throwaway build, outside the repo.
2. Generator and library: traced polylines in the D26 convention, `validateShapeLibrary`, tests.
3. `createRigControl` builds the transform and curve. `RigTraversal::isControl` replaces the type tests. `rigControlNode` is removed with its draw override, `ControlDrawData`, `ActiveSelection` and the bounds cache.
4. Shape file version 4, the update-table step, `saveRigControlShapes`, `loadRigControlShapes`, `mirrorRigControlShapes`, and the tests.
5. Docs (`controls.md`, `commands.md`, `architecture.md`, `source-map.md`) and the decision entry. Perf rig and harness updated, then one benchmark run when the author asks.
6. Proposed mayadev edits, listed in section 4, not made by this repo.

## 8. Open questions for sign-off

1. Native `transform` (proposed), or keep a plain custom `rigControlNode` with no draw override as a stepping stone (about 2 µs per control worse)?
2. Is "rebuild the rig, shape file converts" acceptable for existing scenes, with no in-place conversion?
3. Dropping `filled` and `xray` is signed off in chat (2026-12-17). Record it as the amendment to D26.
4. `Axis` as three colored shapes, or one color?
5. Shape visibility for `shown`, or an attribute on the transform that drives it?
