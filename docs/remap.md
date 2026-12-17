# Remap

A remap turns a number into another number through a curve an artist can sculpt. It reads a control's channel, maps its range onto 0 to 1, bends it through a curve ramp and scales the result to an output range. A blink that eases in, or a corrective that should stay at 0 until a control is half way, is the typical case.

A `rigRemap` node has one or more channels. Each channel is independent: its own input, ranges, curve and output. The node is named like a constraint (the `_CON` kind) and shares the constraint namespace, and it is not part of a module's plug chain.

## Example

```json
"remaps": [
  { "name": "lidRemap_00_M_CON",
    "channels": [
      { "name": "blink", "source": "a_00_M_CTRL.translateY",
        "inMin": 0, "inMax": 2, "outMin": 0, "outMax": 10,
        "interp": "linear", "curve": [[0, 0], [1, 1]] },
      { "name": "drive", "source": "a_00_M_CTRL.translateX", "connectTo": "b_00_M_CTRL.translateY",
        "interp": "smooth", "curve": [[0, 0], [0.5, 0.2], [1, 1]] } ] } ]
```

```python
import json

import maya.cmds as cmds

cmds.setAttr("hero_body:a_00_M_CTRL.translateY", 1)
print(cmds.getAttr("hero_body:lidRemap_00_M_CON.outputs[0]"))              # 5.0: the input is half of 0 to 2, the curve is straight
print(json.loads(cmds.getRigRemap("hero_body:lidRemap_00_M_CON"))[1]["curve"])   # [[0.0, 0.0], [0.5, 0.2], [1.0, 1.0]]
```

## What a channel does

For an input `x`: `t = (x - inMin) / (inMax - inMin)`, then `t` is clamped to 0 to 1 when `clamp` is on, the curve gives `v(t)`, and the output is `outMin + v * (outMax - outMin)`. An `inMin` above `inMax` runs the channel the other way. The curve holds its first value before its first point and its last value after its last, so an input outside the range holds the output at its end whether `clamp` is on or off.

The curve is a list of `[position, value]` points. Positions run from 0 to 1 and increase strictly, and there are 2 to 32 points. A value is usually 0 to 1 but may go outside it (an overshoot).

### Interpolation

`interp` is one of `step`, `linear`, `smooth` (a cosine ease) or `spline` (the curve ramp widget's own Catmull-Rom spline, which overshoots where the points ask it to). Every point of a built curve gets the channel's interpolation, and each point's interpolation shapes the segment after it, as the ramp widget does. A curve whose points were given different interpolations in the ramp is reported by `getRigRemap` as `"interp": "mixed"`, which a template does not accept.

The curve is a ramp attribute, `channels[i].curve`, drawn in the Attribute Editor by the template `scripts/AErigRemapTemplate.mel`, which Maya finds through `RigModules.mod` (see [python.md](python.md)): each channel gets its fields and its own ramp graph. Drag a point to sculpt it, click the graph to add one, and the selected point's position, value and interpolation are the fields above the graph. Maya's stock ramp control cannot draw a ramp nested in a compound array, which is why the module brings its own. Without the module file on `MAYA_MODULE_PATH` the node still works, but the Attribute Editor shows an empty line where the curve should be. Sculpting changes the output at once. Nothing writes the sculpt back to the template: read it with `getRigRemap` and paste it in.

## Wiring

- `source`: `control.attribute` that feeds the channel's `input`. Left out, `input` is an ordinary attribute to set or connect.
- `connectTo`: `node.attribute` that the channel's output feeds, for a module's control or another node in the rig. Left out, the output is there to connect later. A channel feeds one plug in a template.

A name is relative to the rig's namespace. The output of channel `i` is `outputs[i]` on the node, and `outputs` is indexed by the channel's position in `channels`. Reordering `channels` in a template therefore re-points every connection made to the node's outputs by position, including connections made outside the template. Add a new channel at the end.

A remap's output may drive a non-keyable 0 to 1 attribute on a module, a texture value or the float drivers of a [pose solver](pose-solver.md).

## Template keys

The keys are in [templates.md](templates.md#remaps). The list is built after `poseSolvers`.

## Commands

[`getRigRemap`](commands.md#getrigremap) returns a remap's channels as the template's JSON, read from the live curve, so a sculpted ramp can be put back in the template.
