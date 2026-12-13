# Rig templates

A rig template is a JSON file that lists a rig's modules, how they attach to each other, and optional space-switch constraints. `createRigFromTemplate` reads it (see [commands.md](commands.md)). [`layout_rig.json`](../tests/maya/fixtures/templates/layout_rig.json) is a full example.

Templates never name joints. Modules pick joints by their markup (`[side, usage]`), so one template builds on any skeleton marked the same way. Templates don't name an asset either: `createRigFromTemplate` takes it as `asset`, so one template builds many assets.

## Example

```json
{
  "rigVersion": 1,
  "rigTemplateName": "SpineArm",
  "rigAuthor": "you",
  "rigModules": [
    {
      "moduleType": "FkChain",
      "name": "spine_00_M_MOD",
      "moduleArgs": { "joints": [["Center", "spine1"], ["Center", "spine2"]] }
    },
    {
      "moduleType": "FkChain",
      "name": "arm_00_L_MOD",
      "side": "Left",
      "moduleArgs": { "joints": [["Left", "arm"]] },
      "parentStructure": { "start": "spine_00_M_MOD.end" }
    }
  ],
  "constraints": [
    {
      "name": "armSpace_00_L_CON",
      "target": "arm_00_L_MOD.start",
      "drivers": [
        { "driver": "spine_00_M_MOD.end", "label": "Chest", "weight": 1.0 },
        { "driver": "layout_00_M_MOD.end", "label": "World" }
      ]
    }
  ]
}
```

## Top level

| Key | Required | Value |
|---|---|---|
| `formatVersion` | no | Integer: the version of the template format. Defaults to 1, which is the current one. A template with a newer version than this build reads is an error. Older versions are updated when the template loads, so old templates keep building |
| `rigVersion` | yes | Integer, 1 or more |
| `rigTemplateName` | yes | Non-empty string |
| `rigAuthor` | yes | String |
| `rigModules` | yes | Array of modules (below) |
| `rigName` | no | Names the rig: its folder in the asset (`body`, `face`, `cine`), and with the asset's name the default namespace, `{asset name}_{rigName}` (D54). Lowercase letters, digits and `_`, because it names a folder in the asset: `Human` is an error, not converted. Defaults to `rigTemplateName` in snake_case (`HumanRigTest` becomes `human_rig_test`). A namespace holds one rig, whatever its name |
| `constraints` | no | Array of constraints (below) |
| `collisions` | no | Array of [push outs](push-out.md): a control kept out of a capsule. Built after every constraint, so each one runs after its target's constraint. The only `type` is `PushOut` |
| `poseSolvers` | no | Array of [pose solvers](pose-solver.md) (below). Built after `constraints` and before `collisions` |
| `remaps` | no | Array of [remaps](remap.md) (below). Built after `collisions` |

## Markers

A module can select a point that no joint marks, a [marker](markers.md), with a `[side, usage]` pair in a `moduleArgs` key that names markers. The markers come from the file passed to [`createRigFromTemplate`](commands.md#createrigfromtemplate) as `markers`, and a template that selects a marker when no file was passed is a read-phase error naming the marker. A mirrored module swaps the selector's side, as it does a joint selector. The [ReverseFoot](modules.md#reversefoot) takes no marker selectors: it finds its six pivot markers by role on its own side (`[Left, heel]`), and its `ikFkDriver` module id swaps its side when the foot is mirrored.

## Modules

| Key | Required | Value |
|---|---|---|
| `moduleType` | yes | A module type from [modules.md](modules.md): `FkChain`, `FkHierarchy`, `SingleJoint`, `Aim`, `TwoBoneIk`, `Ribbon` or `ReverseFoot` |
| `name` | yes | The module's id, in the [naming convention](naming.md): `<camelCaseName>_##_<L|R|M>_MOD`, such as `arm_00_L_MOD`. Unique in the template, its side letter must match `side`, and it is not `layout_00_M_MOD`. The module node gets this name in the rig namespace. |
| `side` | no | `Center` (default), `Left` or `Right`. Sets the controls' side letter (`M`, `L`, `R`) and color, and must match the side letter in `name`. |
| `shapeType` | no | Control shape for the module's controls: `Box` (default) or any shape in [controls.md](controls.md#shapes) |
| `moduleVersion` | no | Integer from 1 to the module's current version. Defaults to 1. Layout, FkChain, FkHierarchy, SingleJoint, Aim and ReverseFoot are at version 1, and TwoBoneIk and Ribbon at version 2. A `moduleArgs` written for an older version is updated before the module reads it. |
| `moduleArgs` | no | Module-specific arguments, mostly joint selectors. See [modules.md](modules.md). |
| `parentStructure` | no | Maps this module's child plugs to their DAG parent sockets (below) |
| `matrixParentStructure` | no | Maps child plugs to the socket whose matrix they follow, where that differs from the DAG parent (below) |
| `mirror` | no | `true` also builds this module on the other side. Only `Left` and `Right` modules. See [Mirroring](#mirroring). |

### Joint selectors

A selector is a `[side, usage]` pair matched against each joint's `rigMarkup` attribute, for example `["Left", "upperArm"]`.

- A selector must match exactly one of the joints passed to the build.
- A joint can be claimed by only one module.
- A joint whose `offsetParentMatrix` is already connected cannot be claimed.

### parentStructure

```json
"parentStructure": { "start": "spine_00_M_MOD.end" }
```

Each key is one of this module's child plugs. Each value is a socket id, `module.socket`, where `module` is another module's `name` or `layout_00_M_MOD`.

- A bare socket name (`"end"`) is an error. Write `layout_00_M_MOD.end`.
- Child plugs that are not listed attach to `layout_00_M_MOD.end`, as do all child plugs of a module with no `parentStructure`. The exceptions are a [`Ribbon`](modules.md#ribbon)'s `end`, which takes the same parent as its `start` unless it is listed, a [`TwoBoneIk`](modules.md#twoboneik)'s `ikTarget`, and an fkStyle Ribbon's [`endFollow`](modules.md#ribbon), which both stay unconnected when they are not listed (they have no control, so they take a `matrixParentStructure` entry and no `parentStructure` one). An [anchored Ribbon](modules.md#the-anchored-form)'s `start`, `mid`, `end` and `settings` have no default: leaving one out fails the build.
- A module cannot parent to itself, directly or through a loop of modules.
- `parent:module.socket` names a socket of the rig this one is attached to, in a `parentStructure` value or a constraint driver. See [attachments.md](attachments.md).
- **A `parentStructure` value is a DAG parent.** For a child plug that has a control, the control is reparented under the socket's control, and the build fails when the socket has none (a matrix-only socket, below). The error says a valid `dagParent` must be given. A ReverseFoot's `ankle` carries the toe FK control, so it follows this rule too. A child plug with no control (an Aim's `aim`, a TwoBoneIk's `ikTarget`, an anchored Ribbon's anchors) has nothing to reparent, so its entry only says where its matrix comes from and any socket is valid. The exception is an anchored Ribbon's `settings` and a ReverseFoot's `ik`, which name the control their channels go on (the TwoBoneIk's settings control and IK handle), so their socket must have a control.
- Every control is a socket with a transform, except where it shares its joint's socket: a TwoBoneIk FK control is the transform of `start`, `index_<n>` and `end`. The sockets with no control are **matrix-only**: an Aim's `aim`, and a ReverseFoot's `ankle`, `toe`, `toeTip` and pivot sockets. They are valid `matrixParentStructure` values and constraint drivers, never DAG parents.
- The DAG parent decides the outliner and nothing else, because no control inherits a transform (`inheritsTransform` is off). Visibility does inherit, so a module hides its ik/fk controls through the control's `shown` attribute and not its `visibility`, and a control under a hidden one stays visible.

### matrixParentStructure

```json
"parentStructure": { "start": "arm_00_L_MOD.settings" },
"matrixParentStructure": { "start": "arm_00_L_MOD.end" }
```

The same keys as `parentStructure`, each a child plug, and the same `module.socket` values (or `parent:module.socket`), but any socket is valid, with or without a control. The plug's matrix, and the parent a [constraint](#constraints) leaves it, comes from this socket. The DAG parent stays the `parentStructure` entry.

- A plug with no `matrixParentStructure` entry follows its DAG parent, so most templates need only `parentStructure`.
- A neck's head reads the neck's end while the neck reads the head's twist: `"parentStructure": { "head.start": "neck.end" }` with `"matrixParentStructure": { "neck.endFollow": "head.start" }` ([Ribbon](modules.md#ribbon)). The head can hang from `neck.end` or an fk socket, not from an interior socket or a bind socket.
- A spine's first ik control can follow the pelvis while the rest follows `start`: `"matrixParentStructure": { "ikStart": "pelvis_00_M_MOD.end" }` ([Ribbon](modules.md#ribbon)). The socket must be above the ribbon, and `fkStyle` is required.
- The build does not compare the two. A rigger who names a control that hides in IK as the matrix parent gets a rig that is wrong in IK.
- A loop of matrix parents is an error, and so is a loop of DAG parents (Maya refuses it at the reparent).
- Mirroring swaps sides in both keys, as it does for `parentStructure`.

## Constraints

A constraint gives a control a choice of parent spaces, each a weighted driver. With one driver, its weight is rig data on the constraint. With two or more, each driver's weight is a keyable 0 to 1 channel on the control, `space_<label>`, so an animator switches or blends spaces by keying the weights (a rest of 0, `mirrorCopy`).

| Key | Required | Value |
|---|---|---|
| `name` | yes | The constraint node's name, in the [naming convention](naming.md): `<camelCaseName>_##_<L|R|M>_CON`, such as `armSpace_00_L_CON`. Unique in the template. |
| `target` | one of `target` or `targetControl` | `module.childPlug`. The child plug must have a control. Only one constraint can target a child plug. |
| `targetControl` | one of `target` or `targetControl` | `[side, usage]` of a control with no child plug: an FkChain or FkHierarchy control after the first, a TwoBoneIk's FK lower or end control, such as `["Left", "lowerArm"]`, or a Ribbon's fk control after the first (a ribbon with `fkStyle`: `["Center", "spineFK_01"]`; the ribbon's ik controls and tweakers follow its curve and take none, and the first fk control is `module.start`'s). The drivers go on the control's module and build no node, so `name` only appears in messages and in a mirror's name. Such a control may follow an earlier control of its own module (one with a lower index in the module's control order), never a later one or a socket of its own module. A `mirror` swaps the side. |
| `drivers` | yes | At least one driver (below) |
| `type` | no | `Parent` (the default), `Orient`, `Point`, `Swing` or `Twist`. See [Constraint types](#constraint-types). |
| `mirror` | no | `true` also builds this constraint on the other side. The target must be a `Left` or `Right` module. See [Mirroring](#mirroring). |

Drivers:

| Key | Required | Value |
|---|---|---|
| `driver` | yes | `module.name`: an entry of the module's [driver catalog](modules.md#driver-catalog) (a control, written like the control without its type: `spine_00_M`) or one of its sockets (`end`), in any module of the template |
| `label` | no | The driver's name, shown to the animator and the name of its weight channel (`space_<label>`). Defaults to the driver id. Unique within the constraint. A mirrored constraint with several drivers needs an explicit label, because the default carries the side |
| `weight` | no | 0 to 1: the driver's share when the rig is built. Not given anywhere: the first driver is 1 and the rest 0. The weights need not add up to 1: the control's own parent takes what they leave under 1, and weights over 1 in total are scaled to 1 |

A module cannot drive its own child plug (a control with a child plug takes drivers from other modules only), and no loop may run through `parentStructure` and constraint drivers together. One kind of loop is allowed: a plug may declare sockets its input does not reach, and a path that enters a module by that plug cannot leave it by one of them. A [`TwoBoneIk`](modules.md#twoboneik)'s `ikTarget` declares `ik`, `pole` and `settings`, so a foot that hangs from `ik` and feeds `ikTarget` is fine, and the same foot hanging from `end` is a cycle. A [`ReverseFoot`](modules.md#reversefoot) declares the same for its own `ankle` plug (the TwoBoneIk's `end` socket) and its `ankle` socket, so a foot that takes `end` in that plug is fine and one that takes `end` in its `ik` plug is a cycle. Neither of its plugs has a control, so a constraint on either is an error.

A module that follows another's ik/fk blend (the ReverseFoot's `ikFkDriver`) has three more checks: the driver must be a module of the template with a blend to follow (a TwoBoneIk), every child plug of the follower must hang from one of its sockets (a plug with no `parentStructure` entry takes `layout_00_M_MOD.end`, which is not), and the driver must read the follower's output where the follower needs it (the foot's `ankle` socket as the TwoBoneIk's `ikTarget`). The error names the `parentStructure` line to add.

A module can own a child plug's space, or take its parent from another plug of its own. [`TwoBoneIk`](modules.md#twoboneik)'s `pole` and `settings` take no constraint, and its `settings` takes no `parentStructure` entry either.

### Constraint types

The active driver gives only its own part of the motion. Everything else comes from the child plug's matrix parent, the socket it attaches to in `matrixParentStructure`, or `parentStructure` when that has no entry (or `layout_00_M_MOD.end`), as if there were no constraint.

| Type | Translate (pivot) | Rotate | Scale |
|---|---|---|---|
| `Parent` | driver | driver | driver |
| `Orient` | parent | driver | parent |
| `Point` | driver | parent | parent |
| `Swing` | driver | driver, without its twist about X | parent |
| `Twist` | driver | driver's twist about X, on the parent's swing | parent |

`Swing` is for the start of a [Ribbon](modules.md#ribbon) at a shoulder or a hip. The driver's rotation is a twist about the child's X (the bone's axis) and then a swing that turns X to where it points; `Swing` keeps the swing and drops the twist. The twist is the part of the rotation that spins about the bone, so with a rotate order of xyz it is the rotateX channel and rotateY and rotateZ are the swing. It is read about the child's own X, whichever way the bone points in the world. A twist is read as a half turn on either side (200 degrees is -160) and a swing of exactly half a turn from rest has no twist, so there the twist flips as the arm passes through. Give both ribbon plugs the same parent as the driver (below and [the Ribbon's shoulder example](modules.md#ribbon)).

`Twist` takes only a twist from the driver, for a twist joint along a bone (a forearm or shin twist joint, say). The rotation is the driver's twist about the child's X turned by the swing of the plug's parent: the swing of the driver never arrives, and the parent's own twist is replaced by the driver's. The position and scale are the parent's, so the joint stays where its parent puts it when the driver (the wrist or ankle) swings. Parent the plug on the elbow or the knee and drive it from the wrist or ankle. The twist is read about the child's own X, as for `Swing`, with the same wrap at a half turn. A [Ribbon](modules.md#ribbon) whose end sits at a wrist takes its twist from the [anchored form](modules.md#the-anchored-form) instead (`"endAnchorRotation": "twist"`).

In the README's quick start rig, the arm's `start` attaches to `spine_00_M_MOD.end`. With this `Orient` constraint, the arm keeps the world's rotation while its shoulder pivot swings with the chest. A leg on `spine_00_M_MOD.start` works the same way, with the hip as its pivot.

```json
{
  "name": "armSpace_00_L_CON",
  "type": "Orient",
  "target": "arm_00_L_MOD.start",
  "drivers": [
    { "driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0 },
    { "driver": "spine_00_M_MOD.end", "label": "Chest" }
  ]
}
```

Changing the weights keeps the control in place whatever the type. On an `Orient` constraint it changes only the control's rotate channels while its translate is zero, and on a `Point` constraint only its translate while its rotate is zero.

### Driver weights

A driver's `weight` takes a share of any type's effect, such as 20% of a wrist's twist: `"type": "Twist"` with one driver at `"weight": 0.2`. At 1 the control gets the full constraint from that driver. At 0 it gets none, and just follows its parent as if the constraint were not there, for every type, `Parent` included. In between, the pivot moves part of the way and the rotation turns part of the way (a slerp), so a `Twist` at 0.5 is close to half the twist. With several drivers each result is blended in driver order by the weights, and the control's own parent takes what is left under 1. With one driver the weight is rig data, set here or with `setRigConstraintWeights`, and is in no pose or animation. With two or more it is the control's `space_<label>` channel. A `Parent` constraint with weights under 1 reads its parent plug, so that plug needs a parent.

## Collisions

The `collisions` list holds [push outs](push-out.md): `{ "name": ..., "type": "PushOut", "target": "module.childPlug", "capsule": { ... } }`. It is a list of its own because collisions come after constraints: a push out on a plug runs after that plug's constraint. A plug takes at most one push out. `"mirror": true` copies it to the other side like a constraint (see [Mirroring](#mirroring)), with the capsule reflected across X for the copy. The keys, the capsule, the solve and the temporary display are on [push-out.md](push-out.md).

## Pose solvers

The `poseSolvers` list holds [pose solvers](pose-solver.md): `{ "name": ..., "targets": [...], "drivers": [...] }`. It is built after `constraints` and before `collisions`, so a plug's chain runs constraint, fixup, push out. Every target plug gets one fixup, and a plug is the target of one solver at most.

| Key | Required | Value |
|---|---|---|
| `name` | yes | The solver's node name, in the naming convention with the `_CON` kind. Unique among constraints, collisions and solvers |
| `targets` | yes | List of `module.childPlug` ids, each given one fixup. The plug needs a control and a module that lets a constraint feed it |
| `drivers` | yes | List of drivers (below), at least one |
| `mode` | no | `matrix` (default): drivers are socket or control world matrices. `float`: drivers are control channels |
| `kernel` | no | `gaussian` (default), `inverseQuadratic` or `linear` |
| `radius` | no | A number above 0, or `"auto"` (default): the mean nearest-pose distance times 1.5 |
| `metric` | no | How a matrix distance is measured: `rotation` (default), `translation` or `full` |
| `translationScale` | no | A number above 0 (default 1) that weighs translation against rotation in the `full` metric |
| `poseFile` | no | A `*.rigposes.json` file. A relative path resolves from the asset folder, beside `rigs/`. Left out, the rig builds with no poses. A named file that is missing is a build error |
| `mirror` | no | `true` copies the solver to the other side (see [Mirroring](#mirroring)) |

A driver is `{ "source": ..., "weight": ..., "space": ... }`. In `matrix` mode `source` is a `module.name` socket or control id and `space` is an optional `module.name` whose frame the motion is measured in. In `float` mode `source` is `control.channel` and there is no `space`. `weight` is above 0 and defaults to 1. A module cannot drive its own child plug.

## Remaps

The `remaps` list holds [remaps](remap.md): `{ "name": ..., "channels": [...] }`. It is built after `collisions`. A remap has no `mirror` key: list both sides.

| Key | Required | Value |
|---|---|---|
| `name` | yes | The node's name, in the naming convention with the `_CON` kind. Unique among constraints, collisions, solvers and remaps |
| `channels` | yes | List of channels (below), at least one |

A channel's keys:

| Key | Required | Value |
|---|---|---|
| `name` | yes | Letters, digits and `_`, starting with a letter. Unique within the remap |
| `source` | no | `control.attribute`: the control's name is from the naming convention. Feeds the channel's input. Left out, the input is unconnected |
| `connectTo` | no | `node.attribute` the output feeds. A module name must be one the template declares. Whether the attribute exists is found when the rig builds |
| `inMin`, `inMax` | no | Finite numbers (defaults 0 and 1). They must differ. `inMin` above `inMax` runs the channel backwards |
| `outMin`, `outMax` | no | Finite numbers (defaults 0 and 1) |
| `clamp` | no | Boolean, default `true` |
| `interp` | no | `step`, `linear` (default), `smooth` or `spline`: given to every point of the curve |
| `curve` | no | `[position, value]` pairs, default `[[0, 0], [1, 1]]`: 2 to 32 points, finite, positions from 0 to 1 and strictly increasing |

`outputs[i]` on the node is the channel in position `i`, so reordering `channels` re-points whatever was connected to the outputs by position.

## Mirroring

`"mirror": true` on a `Left` or `Right` module builds a second module on the other side from the same entry. The joints already carry their own behaviour or orientation mirror, so the mirror module builds from them like any other module.

```json
{
  "rigVersion": 1,
  "rigTemplateName": "Arms", "rigAuthor": "you",
  "rigModules": [
    { "moduleType": "FkChain", "name": "spine_00_M_MOD", "moduleArgs": { "joints": [["Center", "chest"]] } },
    { "moduleType": "FkChain", "name": "clavicle_00_L_MOD", "side": "Left", "mirror": true,
      "moduleArgs": { "joints": [["Left", "clavicle"]] }, "parentStructure": { "start": "spine_00_M_MOD.end" } },
    { "moduleType": "FkChain", "name": "arm_00_L_MOD", "side": "Left", "shapeType": "Circle", "mirror": true,
      "moduleArgs": { "joints": [["Left", "upperArm"], ["Left", "lowerArm"]] },
      "parentStructure": { "start": "clavicle_00_L_MOD.end" } }
  ],
  "constraints": [
    { "name": "armSpace_00_L_CON", "target": "arm_00_L_MOD.start", "mirror": true,
      "drivers": [ { "driver": "clavicle_00_L_MOD.end", "label": "Clavicle", "weight": 1.0 }, { "driver": "layout_00_M_MOD.end", "label": "World" } ] }
  ]
}
```

This builds `clavicle_00_R_MOD`, `arm_00_R_MOD` and `armSpace_00_R_CON` as well.

A [`TwoBoneIk`](modules.md#twoboneik) limb mirrors the same way. Its three selectors swap sides, its `poleOffset` and `settingsOffset` have their X negated, and the constraints that target its `start` and `ik` child plugs mirror like any other:

```json
{
  "rigVersion": 1,
  "rigTemplateName": "Arms", "rigAuthor": "you",
  "rigModules": [
    { "moduleType": "TwoBoneIk", "moduleVersion": 2, "name": "arm_00_L_MOD", "side": "Left", "mirror": true,
      "moduleArgs": {
        "joints": [["Left", "upperArm"], ["Left", "lowerArm"], ["Left", "hand"]],
        "controlName": "arm" },
      "parentStructure": { "start": "layout_00_M_MOD.end", "ik": "layout_00_M_MOD.end", "pole": "layout_00_M_MOD.end" } }
  ],
  "constraints": [
    { "name": "armIkSpace_00_L_CON", "target": "arm_00_L_MOD.ik", "mirror": true,
      "drivers": [ { "driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0 }, { "driver": "layout_00_M_MOD.index_0", "label": "Hips" } ] }
  ]
}
```

The mirror is the source entry with:

- **`side`** swapped, `Left` and `Right`.
- **`name`** with its side letter swapped: `arm_00_L_MOD` becomes `arm_00_R_MOD`. A mirrored module's or constraint's name must be in the naming convention with a side of `L` or `R`.
- **Every selector side** in `moduleArgs` swapped (a module that has world-space vectors in its `moduleArgs`, as TwoBoneIk does, mirrors those itself): `["Left", "upperArm"]` becomes `["Right", "upperArm"]`. `Center` selectors stay `Center`.
- **Socket ids and driver names** in `parentStructure`, `target` and `drivers` pointing at the other side's module when the named module is `Left` or `Right`: `clavicle_00_L_MOD.end` becomes `clavicle_00_R_MOD.end`. Ids on `Center` modules and `layout_00_M_MOD` stay as they are. The socket or child plug name never changes, with one exception: a socket named from joint markup (an [FkHierarchy](modules.md#fkhierarchy)'s `left_upperArm`) swaps its leading `left_` or `right_`, so a mirrored module attached to `arm_00_L_MOD.left_hand` attaches to `arm_00_R_MOD.right_hand`. This holds for ids on `Center` modules too. Such a `Left` or `Right` module needs a side letter in its name.
- **Driver labels** unchanged. A label left out defaults to the mirror's own driver id, so a mirrored constraint with several drivers must give every label.
- **`mirror`** removed. Everything else is copied.

The mirror then goes through every check an entry written by hand does. A mirror's errors name the entry it came from: `rigModules[2] 'arm_00_L_MOD' (mirror 'arm_00_R_MOD').moduleArgs: ...`.

- **A missing joint fails the build.** If no joint matches a mirrored selector, the pair is asymmetric.
- **Positions are not checked by default**, because a skeleton can be asymmetric where the rig is not. Pass `checkMirrorPositions=True` to `createRigFromTemplate` to also fail a mirrored joint that is more than 0.001 from its source joint reflected across X = 0.
- **Name clashes** fail like any duplicate: a mirror named `arm_00_R_MOD` and an entry named `arm_00_R_MOD` cannot both exist.

## Validation

`createRigFromTemplate` checks the template and the skeleton before it changes the scene. If anything is wrong it builds nothing (not even the namespace) and reports every problem at once. Each error starts with its location in the template:

```
rigModules[1] 'arm'.parentStructure.start: ...
```

Besides the rules in the tables above:

- **Unknown keys are errors** at every level, including inside `moduleArgs` and drivers, so a typo fails instead of being ignored.
- **Enum values are strict.** `side`, `shapeType` and selector sides must match exactly. There is no fallback.
- **Names must be free.** Every module's and joint's name must be unused in the rig namespace.
- **Module-specific checks** are listed in [modules.md](modules.md).

`cmds.validateRigTemplate(template=text)` runs the checks that need no scene (keys, names, module types, `moduleArgs`, and the parent structure against each module's child plugs and sockets) and returns them as JSON, and `cmds.getRigTemplateSchema()` returns the keys, argument table and allowed values they use ([commands.md](commands.md)). A tool that edits templates reads those two instead of keeping a copy.

Warnings do not stop the build:

- A joint marked `export: true` that no module claims.
