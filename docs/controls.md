# Controls

Every rig control is a native `transform` with one degree-1 `nurbsCurve` shape for each connected part of its shape, so Maya draws, selects and isolates it like any curve. It carries `controlMarkup`, `rigModule`, `shapeType`, `shapeState` and `shown` as attributes of its own. Its module creates it and computes its world matrix. (Guide pins, markers and pose-solver ghosts are still `rigControlNode`s, so `cmds.ls(type="rigControlNode")` does not find a rig's controls: use `rigmodules.query.is_control` or [`getRigControls`](commands.md#getrigcontrols).) This page covers what a control carries besides its transform: its markup, its channels, its shape, and the shape file that saves shapes between builds.

## Control markup

The build writes markup on every control, so tools find controls by what they are instead of parsing names.

| Control | Markup |
|---|---|
| A control made for a joint (FkChain, Aim target and up, all seven of a TwoBoneIk) | The joint's `side` and `usage` |
| Layout control *n* | `Center`, `layout_<n>` |

The attribute is `controlMarkup`, a JSON string: `{"markupVersion": 1, "side": "Left", "usage": "upperArm"}`. It is not keyable. The key names are public, so don't rename them.

- `(side, usage)` is unique across a rig's controls. The build fails if a joint's markup would give a control the same pair as a layout control (a `Center` joint with usage `layout_0`, for example).
- The control's color and the side letter in its name come from its module's `side`, not from its markup.
- A **marker joint** is a joint that exists only to place a control: Aim's `target` and `up`. Mark it `export: false, skin: false`, so it never reaches the engine skeleton or the skin. Its control takes its markup like any other.
- Find controls with [`getRigControls`](commands.md#getrigcontrols).

## Channels

A control's channels are its keyable attributes that aren't locked or driven: the transforms, plus anything a module or a [space switch](commands.md#createrigconstraint) adds (the `space_<label>` weights of a constraint). They are what an animator keys, and what the pose commands read and write.

- A channel's **rest** is its attribute default, so a build pose is every channel at rest. [`zeroRigControls`](commands.md#zerorigcontrols) goes there.
- Its **mirror mode** is `copy` or `negate`. Transforms copy. A custom channel states its own as an attribute category (`mirrorCopy` or `mirrorNegate`), and the pose commands refuse a control that has a custom channel with neither.
- The TwoBoneIk's IK start control (`ikStart`) is translate only: its rotation channels are locked, so an animator keys three channels on it.
- The **TwoBoneIk** module adds `ikFkBlend`, `stretch` and `soft` (its settings control), `pin` (its pole) and `roll` (its IK handle). The pole and settings control take slot drivers only, with a `space_<label>` weight channel each once there are two or more (see [modules.md](modules.md#twoboneik)). The first three are numbers from 0 to 1 that copy in a mirror. `roll` is an angle and **negates**: a reflection reverses the sense of a rotation about the limb's axis. The values and what they do are in [modules.md](modules.md#twoboneik).
- A channel can sit on another module's control. An [anchored Ribbon](modules.md#the-anchored-form) on a TwoBoneIk puts its channels (the twists, `bendSoftness`, the sine and the volume) on the TwoBoneIk's settings control, so an arm's channels are all in one place. Each keeps its own rest and mirror mode.
- A control's **rotate order** is set by its module and locked, so it isn't a channel and can't be changed in the channel box. FkChain controls use XYZ: Y, the side swing, is the middle axis that gimbal locks at 90 degrees, Z is the bend and X the twist.
- A control can carry custom channels and no transform channels: the [ReverseFoot](modules.md#reversefoot)'s 11 angle channels are added to its limb's IK handle, each with its rest and mirror mode (`copy` or `negate`). Its own control, the toe FK (`toeFK_00_L_CTRL`), is rotate only, and the blend hides it at blend 1.
- A channel a module drives is not a channel. The TwoBoneIk module drives the `shown` attribute of its FK lower and end controls, IK handle and pole, and the ReverseFoot its toe FK control, from the ik/fk blend. `shown` is not keyable and not a channel. Those controls' `visibility` is locked and out of the channel box, so they have no `visibility` channel and the pose commands skip it. A control that is not `shown` draws nothing and cannot be picked, while its DAG children are unaffected (D78). The Ribbon's tweakers are not `shown` either.
- Channel names are public API, like markup: saved poses and animation depend on them. A rename needs an entry in the alias list (see D32).
- Query them with [`getRigControlChannels`](commands.md#getrigcontrolchannels). [`getRigControlInfo`](commands.md#getrigcontrolinfo) gives a control's module, side, usage and mirror.

## Shapes

A control's shape is a library shape through a matrix. It is held by:

| Where | Meaning |
|---|---|
| `shapeType` (string attribute) | The library shape (list below). Templates set it per module with `shapeType`. |
| `shapeState` (string attribute) | JSON, `{"transform": [16 numbers]}`: the row-major matrix (a point is a row vector, `p * m`) that took the library shape to the curves. A rig built before this attribute existed reads as the identity until it is rebuilt. |
| each curve's `alwaysDrawOnTop` | Xray: draws the control in front of meshes. On by default. Saved in the shape file. |
| each curve's `overrideColorRGB`, `overrideColorA` | Color and alpha. The build sets the color from the module's side. Alpha (0 to 1) is saved in the shape file, the color is not. |

The curves' control points are locked, so a hand-moved point can't leave `shapeState` saying something the curve no longer is, and the shape file never stores points. Change a shape with [`setRigControlShape`](commands.md#setrigcontrolshape), which sets the type, the matrix or both and keeps alpha, xray and color. A shape has no fill. At scale 1 every shape fits a cube from -1 to 1, and the matrix scales every shape freely on every axis, round ones included.

```python
cmds.setRigControlShape("hero_body:arm_00_L_CTRL", shapeType="Circle")
cmds.setRigControlShape("hero_body:arm_00_L_CTRL", shapeTransform=[2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1])
```

Every shape is traced from a small mesh: its wire edges become the curves. A shape with separate parts (`Axis`, `Pivot`, `CircleArrow`, `CircleStick`, `ArchedDoubleArrow`) is more than one curve under the control.

**Orientation**, so a shape on a joint with +X down the bone needs no rotation:

| Kind | Shapes | Orientation |
|---|---|---|
| Rings | `Circle`, `Square`, `Triangle`, `PointedCircle`, `HalfCircleArrow`, `CircleArrow` | Flat in the YZ plane, facing +X, so they wrap the bone. The circle arrows show a rotation about it. |
| Pointers | `SingleArrow`, `FourArrow`, `CircleStick`, `ArchedDoubleArrow` | Point down +X. The flat ones lie in the XZ plane. `ArchedDoubleArrow` arches over +Y with its tips at x = -1 and 1. |
| Solids | `Box`, `Sphere`, `Cylinder`, `Capsule`, `Dome`, `Diamond`, `Pivot` | Round ones run along +X. `Capsule` fills the cube like `Box` (its round ends are flattened along X), and `Dome` bulges toward +X. `Pivot` is three flat double arrows, one per axis. `Axis` is three arrows from the origin down +X, +Y and +Z, drawn red, green and blue like Maya's manipulator, each of its six curves in its own color: it is the marker locators' shape. Setting a control's shape to `Axis` colors the parts the same way, and setting it to another shape colors every curve by the control's side. |

The shape data is generated by `tools/generate_control_shapes.py` into `cpp/core/ControlShapeLibrary.cpp`. To change a shape, edit the generator, rerun it with mayapy and rebuild.

The control's bounding box is its curves', so framing a control (F) frames its shape. A control's `shown` attribute, which a module drives, is connected to each curve's `visibility`: a control that is not `shown` draws nothing and can't be picked, while its DAG children are unaffected.

Maya draws the curves, so selection, display layers and isolate select behave as they do for any curve.

## Shape file

Riggers edit control shapes per asset. The shape file saves them so a rig rebuilt from its template gets them back. There is one file per rig, keyed by control markup, so a renamed control keeps its shape as long as its joint keeps its markup.

```python
cmds.saveRigControlShapes("hero_body:rigRootModule1", file="C:/assets/hero/shapes.json")
# ... rebuild the rig from its template ...
cmds.loadRigControlShapes("hero_body:rigRootModule1", file="C:/assets/hero/shapes.json")
```

```json
{
    "formatVersion": 4,
    "controls": {
        "Left": {
            "arm": {
                "shapeType": "Circle",
                "shapeTransform": [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0],
                "xray": true,
                "wireframeAlpha": 0.5
            }
        }
    }
}
```

- `controls` maps side, then usage, to one control's `shapeType`, `shapeTransform` (16 numbers, row-major, rounded to 4 places), `xray` (true or false) and `wireframeAlpha` (0 to 1). Every key is required, and unknown keys are errors.
- The file never holds curve points. Loading rebuilds each control's curves from its `shapeType` through its `shapeTransform`, so a point moved by hand is not saved (the points are locked: change a shape with `setRigControlShape`).
- Color is not saved. It comes from the side of the module a control is built on. Alpha is saved, because the build doesn't set it.
- Older files still load and the next save writes version 4. Version 1 had no `wireframeAlpha` (loaded as 1), version 2 had no `xray` (loaded as true, as every control drew), and version 3 had a `filled` flag, which is dropped.
- Loading checks the whole file first. Any error loads nothing.
- A control with no entry keeps its shape, and an entry with no control is skipped. Both print a warning.

## Mirroring shapes

`mirrorRigControlShapes` copies each Left control's shape onto the Right control with the same `usage`, reflected across world X = 0, or Right onto Left with `leftToRight=False` ([commands.md](commands.md#mirrorrigcontrolshapes)). Edit one side, mirror it, then save the shape file.

```python
cmds.mirrorRigControlShapes("hero_body:rigRootModule1")
cmds.saveRigControlShapes("hero_body:rigRootModule1", file="C:/assets/hero/shapes.json")
```

`getRigMirrorControl` finds one control's mirror the same way, by markup.
