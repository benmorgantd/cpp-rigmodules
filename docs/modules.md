# Modules

A module is a node that takes joints and controls and computes the joints' world transforms. Modules attach to each other through **child plugs** (inputs) and **sockets** (world-space matrix outputs). A template's `parentStructure` connects a child plug to a socket by id, `module.socket` (see [templates.md](templates.md#parentstructure)).

Controls and joints have `inheritsTransform` off. The module node computes every result, and the DAG hierarchy under the rig is only for organization.

Every name follows the [naming convention](naming.md), `<camelCaseName>_##_<L|R|M>_<JNT|CTRL|MOD|CON|GEO|MRK>`. A control's name is its joint's name with the module's side and `CTRL`: the namespace is dropped, so `skel:arm_00_L_JNT` in a `Left` module gives `arm_00_L_CTRL`. A control with no joint is named from its usage: the Layout's `layout_0` gives `layout_00_M_CTRL`, and TwoBoneIk's `armIK` gives `armIK_00_L_CTRL`.

Each control also carries markup, `(side, usage)`, taken from its joint. Tools and shape files find controls by markup instead of by name (see [controls.md](controls.md)).

Any `Left` or `Right` module can be built on both sides from one template entry with `"mirror": true` (see [templates.md](templates.md#mirroring)). The mirror builds from the other side's joints exactly as the module always does.

Child plug, socket, control and attribute names are public: saved poses, animation and exports depend on them.

Each module's `moduleArgs` and its child plugs and sockets are declared once, in a table in `core/ModuleArgSchema`, and a module reads its arguments from it. The ports follow the arguments (a chain has one `index_<n>` socket per joint, a Ribbon's plugs follow its form), and every plan checks the plugs and sockets the module built against the declared ones. `cmds.getRigTemplateSchema` returns the table, so a tool reads a module's arguments and ports from the plugin ([commands.md](commands.md#getrigtemplateschema)). The sections below describe each module's arguments and ports for people; the table is what the code enforces. FkHierarchy lists only the sockets that are always there, because its others depend on the skeleton.

## Driver catalog

A [constraint](templates.md#constraints) follows a **driver**, written `module.name`. A module offers two kinds of name: its **sockets** (`end`, `index_1`: the hierarchy's outputs, which a child plug attaches to) and its **catalog entries**, one per control. Every module publishes the catalog as three parallel arrays, written in the same compute as its other outputs:

| Attribute | Holds |
|---|---|
| `driverName` | The entry's name, written at build: the control's name without its type suffix, so `spine_00_M` for `spine_00_M_CTRL`, and `a_00_L` and `a_00_R` on a module with both sides. Unique within the module |
| `driverWorld` | The entry's world matrix this evaluation, after the module's own overrides |
| `driverRest` | The entry's rest world matrix |

`module.name` resolves the catalog name first, then the socket name. A control's name is public like any control name: renaming a control renames its entry. [`getRigConstraintCandidates`](commands.md#getrigconstraintcandidates) lists both kinds.

| Module | Entries, in order |
|---|---|
| Layout, FkChain, FkHierarchy, SingleJoint | Every control. For these modules entry `i` is also socket `i`'s transform |
| TwoBoneIk | Six: the three FK controls, the IK handle, the pole and the settings control. An FK entry is the FK control's own world, which at an IK blend differs from the blended limb joint that `index_N` carries |
| Ribbon | The ik controls, then the tweakers, then the fk controls of an `fkStyle` ribbon. On a plain or `fkStyle` ribbon the first and last entries are the end controls, which are not the sockets (the sockets follow the first and last bind joint) |
| Aim | Three: the aim joint (it has no control, so it is its own entry and holds the solved joint's world), the target control and the up control |
| ReverseFoot | One: the toe FK control, `toeFK_00_<side>`. The toe and toe tip joints have no control of their own (the toe is a blend of the FK and IK toes), so a constraint reads them as the sockets `toe` and `toeTip` |

On an FkChain, an FkHierarchy or a TwoBoneIk, a control with no child plug may follow an earlier entry of its own module (an FkChain's third control follows its first, say), and a control with a child plug may not follow its own module's entries. On a TwoBoneIk those are the FK lower and end controls: the drivers move the FK pose only, so at full IK (the FK controls are hidden) the joints do not show them. The other modules' controls take drivers from other modules only. The solve reads the entry from the worlds it has already solved, so no connection is made. [templates.md](templates.md#constraints) and [`createRigConstraint`](commands.md#createrigconstraint) give the rule.

## Layout

Built into every rig. A template never lists it, but refers to it as `layout_00_M_MOD`.

| | |
|---|---|
| Node | `layout_00_M_MOD` (type `layoutModule`) |
| Controls | `layout_00_M_CTRL`, `layout_01_M_CTRL`, `layout_02_M_CTRL`: three stacked square controls at the origin, each one driving the next. Markup `Center`, `layout_0` to `layout_2`. |
| Child plugs | none |
| Sockets | `index_0`, `index_1`, `index_2`. The last is also `end`. |

Any child plug that a template doesn't parent attaches to `layout_00_M_MOD.end`, so moving the layout controls moves the whole rig.

## FkChain

A forward-kinematics chain: one control per joint, each control's rotation and translation carried down the rest of the chain.

```json
{
  "moduleType": "FkChain",
  "name": "spine_00_M_MOD",
  "moduleArgs": { "joints": [["Center", "spine1"], ["Center", "spine2"], ["Center", "spine3"]] }
}
```

| `moduleArgs` key | Required | Value |
|---|---|---|
| `joints` | yes | Joint selectors in chain order, root first |

| | |
|---|---|
| Node type | `fkChainModule` |
| Controls | One per joint, named from the joint, with the joint's markup |
| Child plugs | `start`: the first control's parent |
| Sockets | `index_<n>` for joint *n* (from 0). The first is also `start`, the last also `end`. |

With a single joint, `index_0`, `start` and `end` are the same socket.

## FkHierarchy

An FK control for a root joint and every joint below it, branches included: a prop or weapon with many joints under one root, or any skeleton that is a tree rather than a chain. You name the root, and the module walks the joints below it. A joint added to the skeleton later gets a control the next time the rig is built, and the template does not change. Each control is carried by its own parent's motion, so a new joint follows its parent.

```json
{
  "moduleType": "FkHierarchy",
  "name": "gun_00_M_MOD",
  "moduleArgs": { "root": ["Center", "root"], "terminators": [["Center", "handle"]] },
  "parentStructure": { "start": "layout_00_M_MOD.end" }
}
```

| `moduleArgs` key | Required | Value |
|---|---|---|
| `root` | yes | Selector for the top joint. Its control is the module's one child plug. |
| `terminators` | no | Selectors for joints that end a branch. A terminator gets a control, and the joints below it do not. With none, the walk goes to every leaf. |

| | |
|---|---|
| Node type | `fkHierarchyModule` |
| Controls | One per joint, named from the joint, with the joint's markup. Their order is depth first, in the order the joints are in the hierarchy. |
| Child plugs | `start`: the root's control's parent |
| Sockets | One per joint, named from its markup: the side in lowercase, then the usage as written (`center_handle`, `left_upperArm`). The root's is also `start`. There is no `end` and no `index_<n>`: attach to a joint through its own socket. |

The rules:

- **Every joint the walk reaches needs markup**, and a joint's `(side, usage)` is unique in the rig as always. A joint with no markup, or one another module already drives, is an error that names it. To stop above it, list a terminator; to keep the rest of its branch, give that branch its own `FkHierarchy` rooted at it and attach it to the first module's socket for the joint above (`"start": "gun_00_M_MOD.center_handle"`).
- **Only joint-to-joint edges count.** A joint under a locator or group between two joints is not reached.
- **A terminator the walk never meets is an error**, to catch a typo.
- **One root per module.** A second root is a second `FkHierarchy`.
- **Mirroring** follows [templates.md](templates.md): `"mirror": true` copies the module to the other side with the selectors swapped. The other side's hierarchy may differ below the root. A mirrored terminator that matches no joint on the other side is dropped, with a warning, and that side then walks to every leaf. To give the other side its own terminators, write that module out yourself, without `mirror`.

## SingleJoint

One joint driven by a stack of controls: any number of lead controls above it, then the joint's own control last. A pelvis is the usual case, a COG above the pelvis control with the spine and legs hung from the pelvis control alone, so the COG moves the whole body and the pelvis moves only what hangs from it. Each control is carried by the one before it, as in an FkChain, and all of them rest at the joint.

```json
{
  "rigModules": [
    { "moduleType": "SingleJoint", "name": "pelvis_00_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": { "joint": ["Center", "pelvis"], "leadControls": ["cog"] } },
    { "moduleType": "FkChain", "name": "spine_00_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": { "joints": [["Center", "spine"], ["Center", "spine_01"]] },
      "parentStructure": { "start": "pelvis_00_M_MOD.end" } }
  ]
}
```

Turning the COG 90 degrees about Z turns the pelvis in place and swings the spine about it. Moving the pelvis control moves the pelvis and the spine, and the COG not at all.

| `moduleArgs` key | Required | Value |
|---|---|---|
| `joint` | yes | Selector for the joint the last control drives |
| `leadControls` | no | Names of the controls above the joint's own, top first, each in camelCase. Defaults to none, so the joint has one control. |

| | |
|---|---|
| Node type | `singleJointModule` |
| Controls | The leads, named from their usage (`cog_00_M_CTRL`) and drawn larger than the last so the stack stays reachable, then the joint's control, named from the joint with its markup |
| Child plugs | `start`: the first control's parent |
| Sockets | `index_<n>` for control *n* (from 0). The first is also `start`, the last also `end`. |

A lead has no joint, so a restore from joints cannot split a joint's motion between the leads and the joint's control: the leads come from the pose sidecar, else rest, and the joint's control takes the rest. Hang a module from `end` to follow the joint's control only, or from `start` to follow the whole stack. With no leads, `index_0`, `start` and `end` are the same socket.

## Aim

Points a joint at a target control, with an up control setting its roll. The aim joint's +X points at the target, and its +Z points toward the up control. The joint keeps its rest orientation at rest.

```json
{
  "moduleType": "Aim",
  "name": "eye_00_R_MOD",
  "side": "Right",
  "moduleArgs": { "aim": ["Right", "eye"], "target": ["Right", "eyeTarget"], "up": ["Right", "eyeUp"] },
  "parentStructure": { "aim": "head.end", "target": "head.end", "up": "head.end" }
}
```

| `moduleArgs` key | Required | Value |
|---|---|---|
| `aim` | yes | Selector for the joint that aims |
| `target` | yes | Selector for the joint where the target control is placed |
| `up` | yes | Selector for the joint where the up control is placed |

| | |
|---|---|
| Node type | `aimModule` |
| Controls | Target and up, named from their joints and with their markup. The aim joint has no control. |
| Child plugs | `aim` (the aim joint's parent), `target`, `up`. Each can attach to a different socket. |
| Sockets | `aim` (the solved aim joint), `target`, `up` (the controls) |

- The `aim` child plug has no control, so it cannot be a constraint target. `target` and `up` can.
- **Scale follows the aim plug's parent.** Scaling the space the aim joint hangs in (a Layout control, say) scales the joint's rest offset and the joint itself by the same uniform factor, which is the length of that space's first axis.
- The build fails if the target or up joint sits on the aim joint, or if the up joint lies on the line from the aim joint to the target.

## TwoBoneIk

A two-bone limb, an arm or a leg: an FK chain and an IK solve on the same three joints, blended joint by joint. Animators pose it by placing the hand or foot (IK) and by rotating the joints (FK), and switch between the two with `ikFkBlend`. The module does IK and FK only: there is no twist, bend bow or ribbon. One IK bone is [Aim](#aim), and an IK chain of three or more bones needs a different module.

```json
{
  "moduleType": "TwoBoneIk",
  "moduleVersion": 2,
  "name": "arm_00_L_MOD",
  "side": "Left",
  "mirror": true,
  "moduleArgs": {
    "joints": [["Left", "upperArm"], ["Left", "lowerArm"], ["Left", "hand"]],
    "controlName": "arm",
    "poleOffset": [0, 2, 0],
    "settingsOffset": [-1, 3, 0]
  },
  "parentStructure": { "start": "layout_00_M_MOD.end", "ik": "layout_00_M_MOD.end", "pole": "layout_00_M_MOD.end" }
}
```

| `moduleArgs` key | Required | Value |
|---|---|---|
| `joints` | yes | Exactly three selectors: root, mid, end |
| `controlName` | no | The base of the IK, pole, settings and IK start control names (below). Default: the first joint's usage without a trailing `_NN` (`upperArm` stays `upperArm`, so an arm wants `"controlName": "arm"`) |
| `poleOffset` | no | `[x, y, z]` in world space: the pole control's offset from the mid joint. Default: see below |
| `settingsOffset` | no | `[x, y, z]` in world space: the settings control's offset from the end joint. Default: see below |
| `ikFkBlend` | no | 0 to 1: the limb's blend when built, and the rest value of its `ikFkBlend` channel. Default 1 (IK). An arm usually wants 0 (FK). Out of range fails the build |
| `ikOrientToWorld` | no | `true` puts the IK handle on world axes instead of the end joint's. Default `false`. For arms and legs that want orthogonal controls. The joints keep their bind pose |
| `ikAlignToPole` | no | `true` (needs `ikOrientToWorld`) turns the world-aligned handle about world Y only, so +Z points along the horizontal part of the line from the end joint to the pole. Default `false`. For feet. Fails the build when the pole is straight above or below the end joint |

There are **no marker joints** (D57). The three limb joints belong to this module alone, and the other three controls are placed from them:

- **The IK handle** sits at the end joint, turned the way that joint is turned.
- **The pole** sits at the mid joint plus `poleOffset`. Without it, it is pushed out from the mid joint by the limb's length along the bend: the part of the root-to-mid vector that is perpendicular to the root-to-end line, so the elbow or knee points at it. A **straight limb is not an error** (mocap skeletons have them): when the mid joint is within 0.1 percent of the limb's length of the root-to-end line, the pole goes out along the **root joint's -Y** instead, which is the back of an elbow and the front of a knee on a skeleton whose joints are oriented the usual way. A straight limb whose root-to-end line runs along that same axis (a leg pointing straight down a Y axis) has no bend plane then, and the build fails with an error that asks for a `poleOffset`.
- **The settings control** sits at the end joint plus `settingsOffset`. Without it, it sits a quarter of the limb's length along world +X from the end joint (-X on the mirrored side).
- **Orientation.** The handle takes the end joint's rotation, or world axes with `ikOrientToWorld` (a yaw toward the pole as well with `ikAlignToPole`). Both keys apply to the mirrored side by the same rule: world axes stay world axes, and the yaw follows the mirrored pole, so the two feet turn equal and opposite and each faces its own pole. A world-aligned handle on both sides has the same axes, so its translate channels are not reflected the way a joint-aligned right handle's are. The pole and settings controls take **world axes**: their rotation is locked, so this only sets which way their translate channels point.
- **Mirroring.** `poleOffset` and `settingsOffset` are world vectors for a `Left` or `Center` module. On the mirrored copy of a module the offsets' X is negated, so one template entry gives both sides.

| | |
|---|---|
| Node type | `twoBoneIkModule` |
| Controls | Seven. The FK start, lower and end controls are named from their joints and take their markup. The IK handle, pole, settings and IK start controls have no joint: their usages are `<base>IK`, `<base>Pole`, `<base>Settings` and `<base>IkStart` (`armIK`, `armPole`, `armSettings`, `armIkStart`), with the side of the first joint, and their nodes are named from the usage (`armPole_00_L_CTRL`). The names are public: poses and animation depend on them. Control shapes come from the module's `shapeType`. |
| Child plugs | `start` (the FK start control's parent), `ik`, `pole`. Two more, `settings` and `ikStart`, default to `start`'s parent: see below. The optional `ikTarget` has no control: see below. |
| Sockets | `index_0`, `index_1`, `index_2` for the three blended joints, with `start` the same socket as `index_0` and `end` the same as `index_2`. Also `ik`, `pole`, `settings` and `ikStart` (the four derived controls). |

**Channels.** Names are public: saved poses and animation depend on them ([controls.md](controls.md#channels)).

| Control | Keyable channels | Locked and hidden |
|---|---|---|
| FK start, lower, end | translate, rotate, scale | none |
| IK handle | translate, rotate, `roll` | scale |
| Pole | translate, `pin` | rotate, scale |
| Settings | `ikFkBlend`, `stretch`, `soft` | translate, rotate, scale |
| IK start | translate | rotate, scale |

- **`ikFkBlend`** (0 to 1): 0 is FK and 1 is IK. The channel's default and rest come from the template's `ikFkBlend` key, which is 1 when absent, so **a limb is in IK when built unless the template says otherwise**. Between, each joint's translation and scale lerp and its rotation slerps. At exactly 0 and 1 the result is exactly FK or IK. The FK controls (start, lower and end) show below 1, and the IK handle, pole and IK start show above 0. The settings control is always visible.
- **Switch with [`setRigIkFkBlend`](commands.md#setrigikfkblend).** The two chains hold their own control values, so the command first writes the controls of both sides to match the current pose, then sets `ikFkBlend`. Switching with `setAttr` pops: it shows whatever the other side's controls say, the same way setting a `space` directly doesn't match.
- **Scale follows the `start` plug's parent.** The limb takes one uniform factor from it (the length of its first axis) and multiplies both bone lengths, each joint's IK rest offset and the joint scales by it. A limb in a scaled Layout therefore reaches its handle at the scaled reach.
- **The FK start control** moves and turns the FK chain, and is hidden at full IK. **The IK start control** moves the IK root: its translation is all that is used, and its rotation channels are locked. It sits at the root, turned the way the IK upper arm is, so it reads as the arm; its translate axes are those turned axes. The turn comes from the arm solved with the root where its parent leaves it, so it does not depend on the control's own translation. The IK plane comes from the pole. A constraint on `ikStart` is a space for the IK root, where one on `start` is a space for the FK chain.
- **`stretch`** (0 to 1, default 0): 0 stops the end at full reach, on the line to the handle, like any native IK. 1 stretches both bones so the end reaches the handle.
- **`soft`** (0 to 1, default 0): eases the reach as the handle nears full length, so the elbow doesn't snap straight. It is a fraction of the limb's reach: 0 is a hard stop, and 0.1 starts easing in the last tenth of the reach. With `stretch` off, the end stops a little short of a far handle, which is the point of soft IK.
- **`pin`** (0 to 1, default 0, on the pole): 1 puts the elbow on the pole control and the wrist on the handle, so the bones lengthen or shorten to fit. Pin wins over stretch and soft, and it fades `roll` out.
- **`roll`** (an angle, default 0, on the IK handle): turns the bend plane about the root-to-handle axis, right-handed. A mirrored limb negates it.
- **The pole** sits under its `pole` child plug's DAG parent (`layout_00_M_MOD.end` by default) and follows what that is attached to, as an FkChain control does. Its space is its drivers, like every control's: a constraint with `targetControl` (`["Left", "armPole"]`) puts slot drivers on it (below), so a pole that travels with the foot is one driver, the IK handle. A template that still has the `poleParentDefault` argument fails to read, and the error says to add that constraint. [`getRigControlSpace`](commands.md#getrigcontrolspace) lists the drivers once there are two or more.
- **The solve is stateless**: the same controls always give the same pose. A pole that crosses the line from the root to the handle flips the bend, as in a native IK. With the pole exactly on that line the bend keeps the direction it had at rest.
- A handle on the root folds the limb to its shortest reach. No input gives a NaN.
- Each IK joint keeps its rest orientation at rest, wherever the rigger put the pole. The end joint's rotation follows the IK handle's.

**`ikTarget`: where the end joint reaches.** An optional child plug (D62 section 8, on TwoBoneIk since D80 phase 2). Wire a module's socket to it in `parentStructure` (`"ikTarget": "foot_01_L_MOD.index_0"`) and the end joint reaches that socket's motion since rest instead of the IK handle's own. Leave it out and nothing changes: an arm reaches its handle. It is meant for a foot that hangs from the handle (`"start": "leg_01_L_MOD.ik"`) and pushes the ankle target up when the ball rises, so the handle stays the foot's root. The target moves the end joint and what follows it (the sockets `index_0` to `index_2`, `start` and `end`). The `ik`, `pole` and `settings` sockets do not read it, which is what makes a foot on `ik` feeding `ikTarget` acyclic; a foot on `end` would be a real loop and is a read-phase error. At `ikFkBlend` 0 the target is ignored. `setRigIkFkBlend` places the handle so the target's motion lands the end joint where it is, so a match with a raised foot does not pop. It takes no constraint and has no control. The [ReverseFoot](#reversefoot) is the module meant for it: its `ankle` socket carries the foot's roll and pivots into `ikTarget`, and a restore from joints gives the handle the foot's motion. `twoboneik_foot` in the tests is a one-joint FkChain standing in for a foot, and `reverse_foot_twoboneik` is a ReverseFoot on a TwoBoneIk. A two-bone limb and its foot are a coupled pair, so a change to the limb's blend, sockets, `ikTarget` or inverse changes the foot. See `design/archive/limb.md` section 8.

### Restoring a limb from joints

`poseRigFromJointPose` and `animateRigFromJointClip` put a limb's controls where its joints say ([commands.md](commands.md#how-the-joints-become-control-values)):

- **FK** controls come from the three joints, translate, rotate and scale, at any blend.
- The **IK handle** goes to the end joint, turned the way the hand joint is. The **pole** is placed so the elbow bends the way the joints bend, at its rest height from the root-to-handle line. With `pin` above 0 the pole's place along the limb is in the joints too, and it comes back where it was.
- `ikFkBlend`, `stretch`, `soft`, `pin` and `roll` come from the pose file given as the sidecar, and otherwise stay as they are in the scene. A `soft` or `stretch` the restore doesn't know about puts the handle in the wrong place, so give them in the sidecar for a pose that used them.
- **The IK side is exact at blend 0 and blend 1** for any pose the limb can make: bone lengths as built, or `stretch` or `pin` on. Between 0 and 1 the joints are a mix of both chains and IK matches them only approximately, so the restore warns. The FK controls reproduce the joints at any blend. A source with other bone lengths and `stretch` and `pin` off warns too: IK stops at the reach and FK still matches.
- A handle pulled past full reach with `stretch` off comes back at the wrist, because every handle from there on gives the same pose.
- The IK handle, pole and settings controls have no joints. The handle and pole are solved from the three limb joints as above, and the settings control comes from the sidecar.

### Switching IK and FK

[`setRigIkFkBlend`](commands.md#setrigikfkblend) runs the same inverse on the limb's live joints. The module publishes its result on three outputs that only a tool pulls, so playback never pays for them: `fkMatchLocal` (the FK start, lower and end controls' local matrices), `ikMatchLocal` (the IK handle's and the pole's) and `matchWarnings` (a JSON list of what the match can't do). The command turns each matrix into channel values and writes them with the blend. The same rules apply as to a restore: exact at blend 0 and 1, approximate for the IK side in between, and the FK side is exact at any blend.
- A limb joint the source lacks leaves all the limb's controls to the sidecar, or rest.

**The settings control** takes the parent of the `start` child plug (the chest for an arm, the pelvis for a leg) unless the template names its own, and whatever space the arm is in. A constraint on `start` doesn't carry it. The control has no transform channels, so its parent only decides where it is drawn: name a steadier one (`"settings": "layout_00_M_MOD.index_0"`) when `start`'s parent moves with the hips or the cog.

**Parenting:**

- `parentStructure` and `matrixParentStructure` take `start`, `ik`, `pole`, `settings` and `ikStart`. With no `settings` or `ikStart` entry the control takes `start`'s entries (the DAG parent and the matrix parent each separately).
- A constraint may target `start`, `ikStart` and `ik`. A constraint on the `pole` or `settings` child plug is an error: the module reads those plugs' parents itself, so use `targetControl` (`["Left", "armPole"]`), which gives the control slot drivers. With every weight 0 the pole and settings sit under their plugs' parents.
- **The pole's drivers.** The pole may follow a control of another module, and the IK handle of its own limb: `{"name": "armPoleSpace_00_L_CON", "targetControl": ["Left", "armPole"], "mirror": true, "drivers": [{"driver": "arm_00_L_MOD.armIK_00_L", "label": "Ik", "weight": 1.0}]}` (`arm_00_L_MOD` is the module's name, `armIK_00_L` its handle's entry in the driver catalog) makes the pole carry the handle's motion since rest, so moving the hand or foot moves the pole. It follows no other control of its limb (the joints are solved from the pole) and not the `ik` socket. With one driver the weight is rig data; with two or more each is a keyable `space_<label>` channel. The pole has no rotate channels, so a driver that turns its frame turns the pole in the world: only its position is held when drivers are made or switched.
- **The settings control** follows only what does not depend on the limb (its end joint depends on the IK target, so it cannot follow the limb). Its transforms are locked and hidden, so nothing is held when a weight changes: it moves with its drivers. It takes no driver from its own module.
- [`poseRigFromJointPose`](commands.md#poserigfromjointpose) reads the drivers' weights from the sidecar, as it does for a slot override on an FK control, and puts the pole where the joints need it with the drivers applied. A pose saved before a driver was added loads onto a rig that has one (a missing channel is at rest).
- Attach a hand's fingers to `arm_00_L_MOD.end` (or `index_2`): the sockets carry the blended joint, so the fingers follow the hand in IK and in FK, and their controls stay visible. A module cannot attach to its own sockets, so this module's own `pole` can't be parented to its `ik` socket: the pole's driver on the IK handle does that inside the module.
- Mirroring needs nothing extra: every selector's side is swapped, `roll` is negated by the pose mirror and everything else copies.

The build fails if the limb has any other count of joints, if two limb joints sit on each other, if `poleOffset` or `settingsOffset` isn't three numbers, or if the pole lands on the line from the root to the end joint (only a straight limb along its root's Y axis does that by default). A limb with a bent rest pose works wherever the pole is: IK at rest reproduces the rest bend.

**Version 1.** A `moduleVersion` 1 template names three marker joints in `ik`, `pole` and `settings`. The update to version 2 drops those keys, so the template still builds, but it has no scene to read the old joints from: the pole and settings controls go to the derived places above, **not where the old marker joints were**, and the controls are renamed (`handIk` becomes `<base>IK`). Add `controlName`, `poleOffset` and `settingsOffset` to put them back. Saved poses and animation that name the old controls stop matching.

```python
import maya.cmds as cmds

cmds.setAttr("rig:armIK_00_L_CTRL.translateY", 3)               # the hand follows the handle
cmds.setAttr("rig:armSettings_00_L_CTRL.stretch", 1)             # and reaches it even when it is far
cmds.setAttr("rig:armPole_00_L_CTRL.pin", 1)                     # the pole can be pinned to its place
```

## Ribbon

A bendy, stretchy run of bind joints driven by a few controls: a tail, a spine, or a twist-distributed limb segment. A few **ik controls** (a start, an end and up to six between) shape a virtual curve, and every **bind joint** rides it, so one move bends, stretches and twists many joints smoothly. There is no curve node and no mesh: the node evaluates the curve itself. [FkChain](#fkchain) is one control per joint, [Aim](#aim) points one joint and [TwoBoneIk](#twoboneik) is two bones with no bend of its own, so none of them covers this.

```json
{
  "moduleType": "Ribbon",
  "moduleVersion": 2,
  "name": "tail_01_M_MOD",
  "side": "Center",
  "moduleArgs": {
    "controlName": "tail",
    "joints": [["Center", "tail1"], ["Center", "tail2"], ["Center", "tail3"], ["Center", "tail4"], ["Center", "tail5"]]
  }
}
```

| `moduleArgs` key | Required | Value |
|---|---|---|
| `controlCount` | no | 2 to 8, default 3: how many ik controls, the start, the end and the interior ones, spread evenly by arc length along the chain |
| `controlName` | no | The base of the control names (below). Default: the first bind joint's usage without a trailing `_NN` (`spine_00` gives `spine`, `tail1` stays `tail1`). It must be camelCase: a lowercase letter, then letters and digits |
| `joints` | yes | 2 to 64 selectors for the **bind joints**, root to tip, already spaced the way the ribbon should hold them at rest |
| `startAimBlend`, `endAimBlend` | no | A number from 0 to 1, default 0: the default, and so the rest, of the channel of the same name (below). Set `startAimBlend` to 1 on a shoulder or thigh so its start aims down the limb on every build. A value outside 0 to 1 fails the build |
| `fkStyle` | no | `true` adds an **fk chain** under the ik controls (below). Default `false` |
| `fkControlCount` | no | 2 to 8, default `controlCount`: how many fk controls, placed the same way as the ik controls. Needs `fkStyle`. Setting it without `fkStyle`, or outside 2 to 8, fails the build. The fk controls after the first take constraint drivers (`targetControl: ["Center", "spineFK_01"]`, and an earlier fk control of the ribbon is a driver): the first rides `start`, and the ik controls and tweakers follow the ribbon's curve and take none |
| `twistRamp` | no | `[position, share]` pairs: how much of the fk chain's roll each ik control takes (below). Needs `fkStyle` or `anchorJoints`. Default: all of it everywhere |
| `anchorJoints`, `startAnchorRotation`, `endAnchorRotation`, `bendSoftness` | no | The [anchored form](#the-anchored-form): a ribbon whose curve runs through three frames another module's sockets carry. The last three need `anchorJoints` |

There are **no control joints**. The ik controls are placed from the bind joints (D57): a smooth spline runs through the bind joints' rest positions, and control `k` of `c` sits at the share `k / (c - 1)` of its length. Its orientation is the rotation of the two bind joints either side of it, blended by how far between them it sits, so the first and last controls take the first and last joints' frames. A bind joint's X axis must run along the chain, either toward the tip (+X down the chain, +Y up, the way an FK chain's do) or back up it (-X down the chain, as on a mirrored limb that keeps the other side's axes). The build reads which from the bind joints and every control's twist keeps its sign about its own X. The build fails, naming the joint, when a joint's X axis is more than 60 degrees off the line to the next joint (the last uses the line from the one before), when joints disagree about the direction, or when two neighbouring joints sit on each other. Every joint belongs to this module alone.

`moduleVersion` 1 templates have a `controls` list of control joints. It is read as `controlCount` (the list's length) and the joints are no longer used, so an old template still builds, with the controls at the derived places and under the new names.

| | |
|---|---|
| Node type | `ribbonModule` |
| Controls | `controlCount` **ik controls**, usage `<base>IK_<nn>` (`tailIK_00`, `tailIK_01`, ...), and one hidden **tweaker** per bind joint, usage `<base>Tweak_<nn>` with `nn` the bind joint's index from 00 (`tailTweak_00`, ...). The side is the first bind joint's. An ik control's node is named from its usage (`tailIK_00_M_CTRL`) and a tweaker's from its bind joint (`tail1_00_M_CTRL`). Usages are unique in a rig, so two ribbons with the same base and side fail the build: set `controlName` on one. Control shapes come from the module's `shapeType`. |
| Child plugs | `start` (the start control's parent) and `end` (the end control's parent). With `fkStyle` only `start`: the end rides the fk chain, and a template that connects `end` fails the build. With `fkStyle` the optional `endFollow` and `ikStart` have no control and are set through `matrixParentStructure` (below) |
| Sockets | `index_0` to `index_<j-1>` for the ik controls (`j` is `controlCount`), with `start` the same socket as `index_0` and `end` the last. `bind_0` to `bind_<n-1>` for the bind joints (an [anchored](#the-anchored-form) ribbon's too), and with `fkStyle` `fk_0` to `fk_<k-1>` for the fk controls. A bind socket is the bind joint's world matrix and carries the tweaker's transform (D78): the tweaker is not drawn, through its `shown` attribute and not its visibility, so a child plug's control can be parented under it and stays visible. An fk socket parents under its fk control. Every socket is a valid constraint driver. With `endFollow` connected, a child can hang from `start`, `index_0`, `end`, `index_<j-1>` or any `fk_<n>`, and not from an interior `index_<n>` or a `bind_<n>`: those move with the follow, so a template that does fails with the cycle error. |

**The fk chain (`fkStyle`).** `fkControlCount` more controls, usage `<base>FK_<nn>` (`tailFK_00`, ...), a real chain: each rides the one before, so turning one carries the rest, as in an [FkChain](#fkchain). The first follows the `start` plug. The ribbon's base curve passes through the chain's positions, and every ik control, the start and end too, floats on that curve and keeps its own local offset, so animators pose the shape with the ik controls on top of the chain they keep as a pose. Each ik control follows the fk chain 1:1: it takes the curve's direction and the chain's roll about it, interpolated between the fk controls at its place along the chain, so rolling an fk control rolls the ik control there, and the bind joints between the ik controls ease through those rolls, as they do for a roll on the ik controls themselves. The chain's own controls never move the ik controls' channels. The fk controls have no joints, so a restore from joints leaves them at the sidecar or rest values and the ik end controls and tweakers carry the joints exactly, as for the interior ik controls. The ik controls' rest is placed at the same spots as without `fkStyle`, so a rest rig is the same.

**`twistRamp`: how much of the fk roll the ik controls take.** By default every ik control takes all of the fk chain's roll at its place (1:1, above). `twistRamp` lets the template turn that down along the ribbon, so an fk control's twist can ease in instead of arriving at the first ik control. It is a list of `[position, share]` pairs: the position is a place along the ribbon from 0 (the start) to 1 (the end) and the share is how much of the roll an ik control takes there, from 0 (none) to 1 (all). Positions must increase. An ik control takes the line between the two pairs either side of its place, and the first and last shares hold before and after the pairs. A neck whose twist should not reach its first ik control, and arrive in full at the head:

```json
"moduleArgs": {
  "joints": [["Center", "neckTwist_00"], ["Center", "neckTwist_01"], ["Center", "neckTwist_02"]],
  "fkStyle": true,
  "twistRamp": [[0, 0.0], [0.5, 0.35], [1, 1.0]]
}
```

With three ik controls (at 0, 0.5 and 1) that is 0, 0.35 and 1 of the roll. Roll the first fk control 30 degrees and the ik controls roll 0, 10.5 and 30, and the bind joints between them ease through those rolls. The fk controls themselves still roll the whole 30, the ramp shares only the roll about the curve (a bend is never turned down), and the same shares reach the bind joints and the ik controls, so the skin never disagrees with a control. The ramp is rig data: it is stored on the module when it is built, it is not a channel and so is in no pose or animation, and changing it means rebuilding. Without `fkStyle` there is no fk roll to share, so `twistRamp` without it fails the build, as does a position or a share outside 0 to 1, or positions that do not increase.

**`endFollow`: the head's twist reaches the neck.** An `fkStyle` ribbon takes an optional input with no control, a world matrix that is normally the socket of the module hanging from the ribbon's end. The ribbon adds that module's twist about the ribbon's own X, measured against the end control, to the end's total twist, and the ramp carries it along: 0 at the start, the full turn at the end. Hang the head from `neck.end` and feed `neck.endFollow` from the head:

```json
{
  "rigModules": [
    { "moduleType": "Ribbon", "moduleVersion": 2, "name": "tail_01_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": {
        "controlName": "tail", "fkStyle": true,
        "joints": [["Center", "tail1"], ["Center", "tail2"], ["Center", "tail3"], ["Center", "tail4"], ["Center", "tail5"]] },
      "matrixParentStructure": { "endFollow": "extra_01_M_MOD.start" } },
    { "moduleType": "FkChain", "name": "extra_01_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": { "joints": [["Center", "extra"]] },
      "parentStructure": { "start": "tail_01_M_MOD.end" } }
  ]
}
```

With three ik controls, turning the head 60 about X leaves the end control where it is and rolls the middle ik control 30. The follow is the head's twist only: a head tilting sideways does not twist the neck, and past a half turn it wraps like any other twist, so key `endTwist` to the turn (360). Naming `endFollow` on a ribbon without `fkStyle` fails the build (use `end`). A rig with no `endFollow` entry behaves as it did. It adds no control, channel or socket, and the `blindSocketMatrix` array it uses is node data, so a scene made before it exists must be rebuilt.

**`ikStart`: the first ik control follows its own parent.** With `fkStyle` the whole ribbon, the first ik control too, follows the `start` plug. An optional `ikStart` input has no control and names another socket, usually the module above the ribbon, whose motion the first ik control follows instead. The fk chain, the base curve, the other ik controls and the end keep following `start`, so moving that socket bends the ribbon near its start without turning the whole ribbon from the bottom up: a pelvis that wiggles the lower spine while the chest stays. Here the module above the ribbon is an FkChain, and lifting its control 1 along Y lifts the first ik control and the first bind joint by 1 and leaves the end alone. Twist travels the same way: turning the source about the ribbon's axis turns the first ik control by the same angle, and the twist eases along the ribbon like the start control's own, so with three ik controls a 60 degree turn gives the first 60, the middle 30 and the last none:

```json
{
  "rigModules": [
    { "moduleType": "Ribbon", "moduleVersion": 2, "name": "tail_01_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": {
        "controlName": "tail", "fkStyle": true,
        "joints": [["Center", "tail1"], ["Center", "tail2"], ["Center", "tail3"], ["Center", "tail4"], ["Center", "tail5"]] },
      "matrixParentStructure": { "ikStart": "extra_01_M_MOD.start" } },
    { "moduleType": "FkChain", "name": "extra_01_M_MOD", "shapeType": "Box", "side": "Center",
      "moduleArgs": { "joints": [["Center", "extra"]] } }
  ]
}
```

The source must be above the ribbon: a module that hangs from it is a cycle and fails the build. When the socket is the one `start` already follows, nothing changes. A restore from joints reads the source's joint, so the first ik control comes back at its own pose and the motion stays on the source. A source with no joint in the clip gives a warning, and the first ik control then follows the start. Naming `ikStart` on a ribbon without `fkStyle` fails the build. A rig with no `ikStart` entry behaves as it did. It adds no control, channel or socket, and its three attributes are node data, so a scene made before it exists must be rebuilt.

**Restoring a neck and head from joints.** The neck's last bind joint and the head joint carry the same twist, so the joints cannot say which control held it, and the head does. The neck's end control keeps its swing and position from the last bind joint but takes its twist from the sidecar, else rest. The head's control takes the twist, and the last bind joint's tweaker takes whatever is left. A clip whose neck and head twists disagree is reproduced, with the difference on that tweaker and not on a key of the end control. A head with no joint in the clip gives no follow and a warning.

**How it moves.**

- The **start and end controls** place the ends. Their own X axes set the curve's tangents there, so turning an end bends the ribbon, and `startAimBlend` and `endAimBlend` blend each tangent toward the other end.
- An **interior ik control** floats on the curve between the ends and holds an offset from it. At rest it is where it was built. Moving it bends the curve through the new position, and only the segments around it change.
- A **tweaker** sits on the finished curve at its bind joint's place and holds the animator's last offset. It is hidden, and still keyable. What a tweaker is given reaches that one joint and no other.
- The ribbon is solved at rest and carried by the start's parent, so moving the parent moves the whole ribbon without changing its shape. The `end` child plug carries the end control with its own parent: drive it from another module's socket (a chest for a spine) and the ribbon runs between the two.
- **The end follows its parent's twist.** When the `end` plug's parent turns about the ribbon's X relative to the `start` plug's parent, the end's twist includes that turn, and the ramp carries it along the ribbon: 0 at the start, the full turn at the end. The turn is the swing-twist split of the end plug's motion relative to the start's, about the end control's rest X, wrapped to a half turn on either side, and `endTwist` is added to the sum as it is to the control's own roll. Parents that move together add nothing. An arm is two ribbons: the upper one's `start` on the clavicle or chest, its `end` on the elbow socket; the forearm's `start` on the elbow socket and `end` on the wrist. The shoulder's twist then eases in along the upper arm and the two ribbons meet at the elbow. A parent twisting past 180 degrees flips the sign like any other twist unless `endTwist` adds the missing turn.
- **Twist** is stateless. Each end's roll is read from its own rotation about X, wrapped to half a turn either side. The two ends' rolls ramp evenly along the whole ribbon (by the parameter `u`, 0 at the start to 1 at the end), and every interior control carries that ramp in its own frame, so a roll on the start reaches the far end of the chain and not only the next control. An interior control's own roll about X adds to the ramp at its place, and the joints between controls follow the controls' totals evenly. `startTwist` and `endTwist` add an angle to the start's and the end's total, so the added twist blends evenly from the start to the end along the ribbon. They are not wrapped, so an offset past 180 degrees turns the ribbon that far, and an offset of 360 adds a full turn to a roll that wrapped. Nothing is remembered between frames, so scrubbing and baking agree.
- **Scale** interpolates smoothly between the controls' scales. `volumePreserve` scales the cross-section by the length ratio to the power of -0.5, with the ratio clamped between 0.25 and 4, weighted along the ribbon by `scaleStart`, `scaleMid` and `scaleEnd`.
- **An anchored ribbon scales with its anchors.** It takes one uniform factor from the start anchor's delta and scales the axes of its controls and bind joints by it, so scaling the limb's FK control or its Layout scales the ribbon's bind joints too, as an FkChain's joints scale.
- A bind joint's place along the ribbon is its **parameter**: its share of the rest distance along the polyline through the ik controls' rest places. It is not an arc length, so a very uneven stretch spaces joints by that share and not by distance. `ribbonStretch` below 1 moves each joint toward its rest arc length along the live curve instead.
- **`ribbonStretch`** (0 to 1, default 1) blends how the ribbon stretches. At 1 the joints spread with the ribbon's length, as above. At 0 each joint keeps its rest distance from the start along the live curve, as an ik spline without stretch does, and the cross-section is not squashed by `volumePreserve`. Between, the two blend and the joints keep their order. When the curve is shorter than rest the joints that no longer fit run on past the end along the end tangent, so the last joint is not on the end control. A limb with stretch off does not reach its handle for the same reason. The channel is stored with a rest arc length per joint at build, so a ribbon built before it existed ignores it until it is rebuilt. An [anchored ribbon](#the-anchored-form) has it on the TwoBoneIk's settings control, which already has a `stretch`, so the Ribbon's is `ribbonStretch` in both forms.
- **The end sockets follow the end joints.** On a plain or fkStyle ribbon, `index_0` (`start`) and `index_<last>` (`end`) carry the first and last bind joint's place when `ribbonStretch` is below 1: the control's world moved by how far the joint is from where a stretch of 1 puts it. The control does not move, and at 1 the sockets are the controls' worlds. Hang what should ride the top of a spine (a neck, clavicles) on `end`. An anchored ribbon's ends are its anchors and are unchanged.

**Channels** are all on the **first control**, with the control's own translate, rotate and scale. Names are public ([controls.md](controls.md#channels)); each channel's default is its rest.

| Channel | Default | Range | What it does | Mirror |
|---|---|---|---|---|
| `startTwist`, `endTwist` | 0 | angle | An angle added to the start's or end's twist, blended evenly along the ribbon and not wrapped | negate |
| `sineAmplitude` | 0 | -5 to 5 | A sine wave along the ribbon, as a fraction of the rest length | copy |
| `sineFrequency` | 1 | 0 to 20 | Cycles along the whole ribbon | copy |
| `sinePhase` | 0 | -20 to 20 | Cycles | copy |
| `sineOrient` | 0 | angle | The wave's direction around the ribbon: 0 is up, a quarter turn is sideways | negate |
| `sineStartFalloff`, `sineEndFalloff` | 0.2 | 0 to 1 | The share of the ribbon over which the wave fades in and out | copy |
| `startAimBlend`, `endAimBlend` | 0, or the `moduleArgs` key | 0 to 1 | 0 lets the end's own X axis set its tangent, 1 aims it at the other end | copy |
| `bendRoundness` | 1 | 0 to 2 | The size of the end tangents: 0 is straight, about 0.65 to 1 is rounded | copy |
| `volumePreserve` | 0 | 0 to 1 | How much a stretch squashes the cross-section (and a squash fattens it) | copy |
| `scaleStart`, `scaleMid`, `scaleEnd` | 1 | 0 to 1 | The weight of `volumePreserve` at the start, the middle and the end | copy |
| `ribbonStretch` | 1 | 0 to 1 | 1 spreads the joints with the ribbon's length, 0 keeps their rest spacing along the curve (ik spline, no stretch) | copy |

The sine goes on after the twist.

**Parenting.** `parentStructure` may have `start` and `end`. A `start` you leave out parents to `layout_00_M_MOD.end`, as everywhere. An `end` you leave out takes **the same parent as `start`**, so a self-contained ribbon (a tail) moves as one with its parent. List `end` to drive the end from another socket. A constraint may target either. To hang another module from a twist joint, give its child plug a bind socket (`"start": "tail_01_M_MOD.bind_2"`), or drive it with a constraint whose driver is that socket. Mirroring needs nothing extra: selector sides swap, and `startTwist`, `endTwist` and `sineOrient` are negated by the pose mirror.

**An arm** is two ribbons on a [TwoBoneIk](#twoboneik) `arm_01_L_MOD`. The upper arm hangs from the body (here the layout's end; use the clavicle's socket in a rig that has one) and ends on the elbow socket, so it starts with no twist and gathers the shoulder's twist along its length. The forearm starts on the elbow socket and ends on the wrist, so it begins with the twist the upper arm ends with. The aim keys make each end aim down its bone.

```json
[
  {
    "moduleType": "Ribbon", "moduleVersion": 2, "name": "upper_01_M_MOD", "side": "Center",
    "moduleArgs": {
      "controlName": "up", "controlCount": 2,
      "joints": [["Center", "up1"], ["Center", "up2"], ["Center", "up3"], ["Center", "up4"], ["Center", "up5"]],
      "startAimBlend": 1, "endAimBlend": 1
    },
    "parentStructure": { "start": "layout_00_M_MOD.end", "end": "arm_01_L_MOD.index_1" }
  },
  {
    "moduleType": "Ribbon", "moduleVersion": 2, "name": "fore_01_M_MOD", "side": "Center",
    "moduleArgs": {
      "controlName": "fo", "controlCount": 2,
      "joints": [["Center", "fo1"], ["Center", "fo2"], ["Center", "fo3"], ["Center", "fo4"], ["Center", "fo5"]],
      "startAimBlend": 1, "endAimBlend": 1
    },
    "parentStructure": { "start": "arm_01_L_MOD.index_1", "end": "arm_01_L_MOD.end" }
  }
]
```

**A shoulder that sheds its twist.** The arm above gives the upper ribbon a start with no twist by hanging it from the body. To hang it from the shoulder instead, so its start follows the shoulder's position and swing (its X points up when the arm raises and forward when it swings forward) with the shoulder's twist removed, use a [`Swing`](templates.md#constraint-types) constraint on the start, driven by the shoulder's own socket, and a `Point` constraint on the end driven by the elbow. Both plugs take the shoulder as their parent: the end then keeps the shoulder's whole rotation, twist included, and the elbow's position. The twist eases in along the ribbon from nothing at the shoulder to the whole twist at the elbow, and a forearm ribbon that starts on the elbow socket takes it up from there.

```json
{
  "rigModules": [
    {
      "moduleType": "Ribbon", "moduleVersion": 2, "name": "upper_01_M_MOD", "side": "Center",
      "moduleArgs": {
        "controlName": "up", "controlCount": 2,
        "joints": [["Center", "up1"], ["Center", "up2"], ["Center", "up3"], ["Center", "up4"], ["Center", "up5"]]
      },
      "parentStructure": { "start": "arm_01_L_MOD.start", "end": "arm_01_L_MOD.start" }
    }
  ],
  "constraints": [
    { "name": "upperStartSwing_00_M_CON", "type": "Swing", "target": "upper_01_M_MOD.start",
      "drivers": [{ "driver": "arm_01_L_MOD.start", "label": "Shoulder", "weight": 1.0 }] },
    { "name": "upperEndPoint_00_M_CON", "type": "Point", "target": "upper_01_M_MOD.end",
      "drivers": [{ "driver": "arm_01_L_MOD.index_1", "label": "Elbow", "weight": 1.0 }] }
  ]
}
```

Without the `Swing` constraint a start parented on the shoulder carries its twist along the whole ribbon at once, with no ease. A shoulder that twists past a half turn flips the twist's sign like any other (see the end follows its parent's twist, above), and a swing of exactly a half turn from rest has no twist to remove, so the start's twist flips there. Neither is a case for the arm's normal range.

**A wrist that sends up only its twist.** A forearm ribbon whose end hangs from the wrist socket carries the hand's swing as well as its twist: the swing tilts the end frame and bends the ribbon, so the middle control moves when the hand flops. Use the [anchored form](#the-anchored-form) with `"endAnchorRotation": "twist"`, which takes the end anchor's position and only its twist on the mid anchor's swing. The same goes for an ankle on a leg ribbon. A [`Twist`](templates.md#constraint-types) constraint is not the way to do this: it takes the driver's twist and keeps the parent's position, so a ribbon end hung from the elbow and driven by the wrist would stay at the elbow.

The twist is the hand's whole twist about the bone since rest, the shoulder's and elbow's included, so a twist higher up the arm turns the whole forearm ribbon and nothing eases. Beyond a half turn the twist wraps like `Swing`'s, and the `endTwist` channel adds the missing turn.

**Restoring from joints** ([commands.md](commands.md#how-the-joints-become-control-values)): the start and end controls come from the first and last bind joints, whose frames they share, and each tweaker from its bind joint, so every bind joint present comes back exactly. An interior ik control has no joint, so it keeps the value from the sidecar, or rest, and the tweakers carry the difference. The channels above come from the sidecar, and otherwise stay as they are in the scene: a `sineAmplitude` the restore doesn't know about puts the interior controls in the wrong place.

The build fails if `controlCount` is not 2 to 8, if there are fewer than 2 or more than 64 bind joints, or if the bind joints' axes fail the checks above.

The build also fails if `fkControlCount` is set without `fkStyle` or is not 2 to 8.

```python
from maya import cmds

cmds.setAttr("rig:tailIK_01_M_CTRL.translateY", 2)    # the middle of the tail rises, and the joints bend around it
cmds.setAttr("rig:tailIK_02_M_CTRL.rotateX", 200)     # the end rolls 200 degrees about its own X, and the roll ramps along the ribbon, so the middle control's frame turns 100
cmds.setAttr("rig:tailIK_00_M_CTRL.endTwist", 360)    # the roll read as -160, and 360 more makes it 200, so the ribbon follows it past 180
cmds.setAttr("rig:tailIK_00_M_CTRL.volumePreserve", 1)  # squash and stretch fatten and thin the joints
```

### The anchored form

A ribbon given `anchorJoints` does not build its curve from its own two end controls. It is handed three frames through its `start`, `mid` and `end` child plugs, and its curve runs through them with a corner at the mid. On a [TwoBoneIk](#twoboneik) that is one ribbon from the shoulder through the elbow to the wrist, riding the blended joints, with no ik control doubling the FK and IK controls at the ends and the ribbon's channels on the limb's settings control (D80, [design/limb-split.md](../design/limb-split.md)). It replaced the [Limb](#limb-removed). The same form anchors a tail or a wire on any three sockets that rest at its anchor joints, an [FkChain](#fkchain) of three for example.

An arm, on the `limb_arm` joints (an upper arm 4 long along +X, a forearm 4 long along +Y, and nine bind joints, the fifth on the elbow):

```json
[
  {
    "moduleType": "TwoBoneIk", "moduleVersion": 2, "name": "arm_01_L_MOD", "shapeType": "Box", "side": "Left",
    "moduleArgs": {"joints": [["Left", "upperArm"], ["Left", "lowerArm"], ["Left", "hand"]], "controlName": "arm"},
    "parentStructure": {"start": "layout_00_M_MOD.end", "ik": "layout_00_M_MOD.end", "pole": "layout_00_M_MOD.end"}
  },
  {
    "moduleType": "Ribbon", "moduleVersion": 2, "name": "armRibbon_01_L_MOD", "shapeType": "Box", "side": "Left",
    "moduleArgs": {
      "anchorJoints": [["Left", "upperArm"], ["Left", "lowerArm"], ["Left", "hand"]],
      "joints": [["Left", "bind1"], ["Left", "bind2"], ["Left", "bind3"], ["Left", "bind4"], ["Left", "bind5"],
                 ["Left", "bind6"], ["Left", "bind7"], ["Left", "bind8"], ["Left", "bind9"]],
      "controlName": "armRibbon",
      "startAnchorRotation": "swing", "endAnchorRotation": "twist", "bendSoftness": 0
    },
    "parentStructure": {"start": "arm_01_L_MOD.index_0", "mid": "arm_01_L_MOD.index_1", "end": "arm_01_L_MOD.index_2",
                        "settings": "arm_01_L_MOD.settings"}
  }
]
```

| `moduleArgs` key | Required | Value in the anchored form |
|---|---|---|
| `anchorJoints` | yes | Three selectors, the start, mid and end anchors, root to tip. They are read and not claimed: the module whose sockets carry them drives them. Their X axes must run down the chain, as the bind joints' do (the end may point up to 80 degrees off it, an ankle at the ball of the foot) |
| `joints` | yes | 5 to 64 bind joints, root to tip: the first on the start anchor, the last on the end anchor, and one or two on the mid anchor (found by position, within 0.001 of the limb's length). One carries the corner's bend on the bisector. Two must be neighbours in the list, neither first nor last, the upper bone's joint first: at `bendSoftness` 0 each keeps its own bone's orientation (a hard corner), and at 1 both take the smooth tangent. Three at the mid, a second pair, or a pair listed the wrong way round fails the build. `bind_<n>` counts both joints of a pair |
| `controlCount` | no | 1 to 6, default 3: the **interior** ik controls. The curve's ends are the anchors, so they have none. The first is always on the mid anchor, and the rest are divided between the two segments by length. The bind joints' curve is drawn through the controls, so a ribbon with none would cut the corner |
| `controlName` | no | As above |
| `twistRamp` | no | As above, with positions along the anchors (the mid at its share of the length) |
| `startAnchorRotation` | no | What the curve takes from the start anchor: `"full"` (its whole frame, so its twist reaches the first bind joint, as a tail's first control should) or `"swing"` (its swing without its twist about the bone, so a shoulder's twist eases in from the elbow). Default `"full"` |
| `endAnchorRotation` | no | What the curve takes from the end anchor: `"full"` (its whole frame, so its bend tilts the last bind joint) or `"twist"` (its twist on the mid anchor's swing, so a hand's bend never reaches the forearm). Default `"full"` |
| `bendSoftness` | no | 0 to 1, default 1: the default, and so the rest, of the channel of that name. 0 is a sharp corner, where each half of the curve leaves the mid along its own segment, 1 the smooth curve |

The defaults are neutral: a ribbon anchored on three sockets does nothing limb-like unless its template asks. **An arm's or leg's ribbon sets all three**, `"swing"`, `"twist"` and 0, which was the removed Limb's behaviour. `fkStyle`, `fkControlCount`, `startAimBlend` and `endAimBlend` fail the build in this form, since the anchors give the curve and its ends' frames, and the last three keys fail it without `anchorJoints`.

| | |
|---|---|
| Controls | The interior ik controls, usage `<base>IK_<nn>`, numbered by their place on the curve from `_01` (the start anchor counts as `_00`): `armRibbonIK_01` to `_03` above, with `_02` on the elbow, which turns half the bend (the bisector of the corner's two tangents). One hidden tweaker per bind joint, `<base>Tweak_<nn>`, named from its bind joint (`bind1_00_L_CTRL`). Every ik control is a leaf child of the control behind the `start` plug's socket (the FK upper control on a limb), and every tweaker a leaf child of the first ik control |
| Child plugs | `start`, `mid` and `end`, the anchors, and `settings`, the control the channels go on. None has a control and none has a default, so each needs a `parentStructure` entry. A constraint on any of them fails the build. Each anchor plug's socket must rest at its anchor joint, or the build fails naming the plug and the joint: the curve was built from the anchor joints' rests. `settings` must name a socket with a control |
| Sockets | `index_0` to `index_<k-1>` for the interior ik controls and `bind_0` to `bind_<n-1>` for the bind joints. There are no `start` and `end` sockets: the limb's ends are the TwoBoneIk's |

**Channels** are the plain ribbon's less `startAimBlend`, `endAimBlend` and `bendRoundness`, plus `bendSoftness` (0 to 1, copy on the mirror), and they go on the control behind the `settings` plug: on a limb, the TwoBoneIk's settings control, beside its `ikFkBlend`, `stretch` and `soft`. The ribbon adds them when it is built and drives its node from them, and the TwoBoneIk never reads them. Poses, animation and the mirror address a channel by its control and name, so a hosted channel is an ordinary channel of the settings control; its mirror mode is on the attribute. Two modules cannot add the same channel to one control: a second anchored ribbon on the same settings plug fails the build.

**Restoring from joints:** the anchors are the plugs' parents, which the restore solves first. The interior ik controls have no joint, so they keep the sidecar's value or the rest, and each tweaker comes from its bind joint, so every bind joint present comes back exactly. The hosted channels come from the sidecar on the settings control.


## Limb (removed)

The Limb module was removed (D80, [design/limb-split.md](../design/limb-split.md)). An arm or a leg is now a [TwoBoneIk](#twoboneik) and an [anchored Ribbon](#the-anchored-form) on its three joints: the same joints with two ribbon controls fewer per limb, and the same channels on the same settings control. A template that still has a `"moduleType": "Limb"` entry fails in the read phase with an error that points here. Its node type, `limbModule` (MTypeId `0x002192`), is retired.

### Moving a Limb to a TwoBoneIk and a Ribbon

Edit the template by hand. For each Limb entry, write:

1. **A TwoBoneIk** with the Limb's `name`, `side`, `shapeType`, `mirror`, `parentStructure` and `matrixParentStructure` (including `ikTarget`), `"moduleVersion": 2`, and the `moduleArgs` the two share: `joints`, `controlName`, `poleOffset`, `settingsOffset`, `ikFkBlend`, `ikOrientToWorld` and `ikAlignToPole`. Keeping the name keeps every reference to its `start`, `ik`, `pole`, `settings`, `end` and `index_<n>` sockets working.
2. **A Ribbon** named `<base>Ribbon` with the Limb's index and side (`arm_00_L_MOD` gives `armRibbon_00_L_MOD`), with the same `side`, `shapeType` and `mirror`, `"moduleVersion": 2`, and these `moduleArgs`:
   - `anchorJoints`: the Limb's `joints`.
   - `joints`: its `bindJoints`.
   - `controlCount`: its `controlCount` less 2. Its default of 5 gives 3, which is the Ribbon's default, so leave the key out.
   - `controlName`: the Limb's control base (its `controlName`, else the first joint's usage without `_NN`) plus `Ribbon`.
   - `twistRamp`: copied.
   - `"startAnchorRotation": "swing"`, `"endAnchorRotation": "twist"` and `"bendSoftness": 0`, which were the Limb's behaviour.

   Its `parentStructure` is `start`, `mid`, `end` and `settings` on the TwoBoneIk's `index_0`, `index_1`, `index_2` and `settings`. The [anchored form's example](#the-anchored-form) is a Limb arm moved this way.
3. **References to the ribbon's sockets**, anywhere in the template (`parentStructure`, `matrixParentStructure`, constraint targets and drivers): `<limb>.bind_<n>` becomes `<ribbon>.bind_<n>`, and `<limb>.ribbon_<n>` becomes `<ribbon>.index_<n-1>` for an interior control. The first and last ribbon controls are gone: use the limb's `start` or `end` instead. The read phase reports an unknown socket if one is missed.

What changes for saved data (design/limb-split.md section 7.2):

- **Controls.** All of the TwoBoneIk's and the interior ribbon ik controls (`<base>RibbonIK_01` to `_03`) keep their names, and every channel stays on the settings control under its name. The first and last ribbon ik controls (`<base>RibbonIK_00` and `_04`) are removed, so a pose's values on them are dropped. The tweakers keep their node names, but their usage changes from `<base>Tweak_<nn>` to `<base>RibbonTweak_<nn>`, so pose and animation files keyed on the old usage do not load onto them.
- **The defined path for animation is through the joints**: capture a joint clip on the old rig, rebuild, and restore it with [`poseRigFromJointPose`](commands.md#poserigfromjointpose) or [`animateRigFromJointClip`](commands.md#animaterigfromjointclip). The TwoBoneIk gives the FK, IK and pole controls, and the tweakers bring every bind joint back exactly.
- **Shapes** are kept by node name. The two removed controls' shapes are left unused in the file. **Export** is unchanged: the skeleton is the same joints.

## ReverseFoot

Foot roll, pivots and bank as **channels on one control**, on top of a [TwoBoneIk](#twoboneik), the arm's or leg's two-bone limb (D74, `design/reverse-foot.md`; D80). In this section "the Limb" means that TwoBoneIk, not the removed Limb module. The animator rolls the foot over the heel, the ball and the toe tip with `footRoll`, banks it onto an edge, swivels it about a pivot and pushes the ankle up with the raise channels. The foot never drives the ankle bind joint: the limb owns it. The foot works out where the ankle should be, and the limb's `ikTarget` takes it from there. Below, "the Limb" means that TwoBoneIk: the Limb module did this job until D80, and the names it gave stayed.

> **Built.** The 11 channels on the limb's IK handle, the toe FK control, the `ik` and `ankle` child plugs, the `ankle` socket that feeds the Limb's `ikTarget`, the toe and toe tip joints, the blend the foot takes from its limb (`ikFkDriver`), the visibility it drives, the sockets, and the inverse ([restoring a foot from joints](#restoring-a-foot-from-joints)). Not built yet: the performance rig's feet.

The pivots are five [markers](markers.md) on the foot's side, found by their markup, so the build needs the markers file. Every foot has all five, and their usages are the roles: `heel`, `bankIn`, `bankOut`, `toeTip` and `toe` (`[Left, heel]`, the marker `heel_00_L_MRK`). There is no `ball` marker: the `toe` marker is the ball of the foot. A `ball` marker left in a markers file is not read. A mirrored foot uses the `Right` ones. A missing marker is an error that names it, and each marker's joint must be among the build's joints. A template that still has the old `reverseHierarchy` key fails with an unknown key: delete it. Only a marker's **position** is used: the roll, bank and swivel axes come from the heel to toe tip direction on the ground and world up, so a pivot marker that is not world aligned is a build warning (its rotation changes nothing).

- `heel`: the back of the sole, where the foot rolls back onto (a negative `footRoll` lifts the toes about it).
- `toeTip`: the front of the sole, where the foot peels onto past `breakAngle`.
- `bankIn` and `bankOut`: the inside and outside edges of the sole, either side of the ball of the foot. A bank turns about the one on the side it tips toward.
- `toe`: the ball of the foot. Put it at the toe joint. The roll below `breakAngle`, `ballRaise` and `ballRoll` turn the ankle about it while the toe stays planted, `ballSwivel` turns the whole foot about it, toe tip included, and `toeTap` turns the toe bone about it. At the toe joint the toe keeps its bone length while the heel lifts.

The chain is fixed: heel, toe tip, the banks, toe, then the ankle. Each pivot carries the ones after it, so the toe pivot's roll lifts the ankle and leaves the toe planted, and past the break the toe tip carries the whole foot and stays on the ground.

```json
{
  "moduleType": "ReverseFoot", "name": "foot_00_L_MOD", "shapeType": "Box", "side": "Left",
  "moduleArgs": {
    "joints": [ ["Left", "hand"], ["Left", "toe"], ["Left", "toeTip"] ],
    "ikFkDriver": "arm_01_L_MOD"
  },
  "parentStructure": { "ik": "arm_01_L_MOD.ik", "ankle": "arm_01_L_MOD.end" }
}
```

The Limb takes the foot's `ankle` socket in its own `parentStructure`: `"ikTarget": "foot_00_L_MOD.ankle"`. Build with `createRigFromTemplate(..., markers="C:/assets/hero/markers/body/markers.json")` ([commands.md](commands.md#createrigfromtemplate)).

| `moduleArgs` key | Default | Meaning |
|---|---|---|
| `joints` | required | Three joint selectors: the ankle, the toe (the ball joint) and the toe tip. The foot drives the toe and the toe tip. The ankle is a reference only: the Limb drives it, so a template that lists the Limb's end joint as the toe fails with a joint driven by two modules |
| `ikFkDriver` | required | The id, as written in the template, of the TwoBoneIk whose `ikFkBlend` the foot follows: the module name alone (`leg_00_L_MOD`), and a socket id (`leg_00_L_MOD.ik`) is an error. It must be a module of the template with an ik/fk blend, the module both child plugs hang from (`ik` and `ankle` parents are sockets of it), and it **must take the foot's ankle as its `ikTarget`** (`"ikTarget": "foot_00_L_MOD.ankle"` in its `parentStructure`): without it the channels would move nothing, so it is an error that names the line to add. A mirrored foot swaps its side, so the driver needs a Left or Right side in its name |

**The chain.** The pivots turn the ankle one after another, the last in the list first and the first last, each about its own marker position. Everything is in the foot's frame, which comes from the markers' positions alone (a marker's own axes are not read): **forward** runs from the heel to the toe tip along the ground, **up** is world +Y and **lateral** is up crossed with forward, so a character facing +Z has lateral +X, its left. The order is the module's (heel, toe tip, bankOut, bankIn, toe), so the toe pivot turns the ankle first and the heel last: below the break the toe stays planted, and past it the toe tip carries the foot and stays on the ground (D74).

**The peel.** `footRoll` rolls forward when it is positive and lifts the toes about the heel when it is negative. It is split over three pivots: the heel takes the negative part, the ball of the foot (the toe pivot) takes the positive part up to `breakAngle` (30 degrees), and the toe tip takes what is over it. The raise channels are added to their pivot's angle after the split, so `ballRaise` moves the foot and never starts the toe tip.

**Heel lift when the hips rise.** When the ankle target is past the leg's soft threshold (`(start + mid lengths) * (1 - soft)` from the hip), the foot adds an extra `footRoll`, up to 90 degrees, a smooth share of the roll that brings the ankle closest to the hip (never more than the roll that puts it 1% past that distance, so the knee stays extended as the hips rise; a hip less than 1% past the reach lifts nothing, and a hip pulled straight back hardly turns the foot): the heel lifts about the ball with the toe planted for as long as that brings the ankle closer (past `breakAngle` if needed), then the ball lifts with the toe tip planted, as a single-chain IK foot does. As the toe tip takes over, the ball's bend relaxes until the foot is straight, then the foot hangs down the line from the hip to the ankle, the toe flat; past that the whole foot hangs from the ankle and the toe never moves relative to it. It is always on, fades out as the leg's `stretch` goes to 1, and is not a channel, so a pose that already reaches adds nothing and the inverse needs no change.

**Channels** on the limb's IK handle (`armIK_00_L_CTRL`; the foot has no control of its own), all angles in degrees, with the mirror mode a mirrored pose uses:

| Channel | Rest | Mirror | Acts on |
|---|---|---|---|
| `footRoll` | 0 | copy | The peel: the heel (negative), then the ball, then the toe tip |
| `breakAngle` | 30 | copy | Where the ball hands the roll over to the toe tip |
| `heelRaise` | 0 | copy | The heel pivot, toes up |
| `heelSwivel` | 0 | negate | The heel pivot, about up (positive turns the toes toward lateral) |
| `ballRaise` | 0 | copy | The toe pivot (the ball of the foot), heel up |
| `ballSwivel` | 0 | negate | The toe pivot, about up: the whole foot turns about the ball, the toe and toe tip with it |
| `ballRoll` | 0 | negate | The toe pivot, about forward: the ankle goes toward lateral for a positive value |
| `bank` | 0 | negate | Signed. Positive banks the foot onto its lateral (+X) edge, about `bankOut` on a left foot and `bankIn` on a right foot, chosen from the pivots' positions with no side branch |
| `toeRaise` | 0 | copy | The toe tip pivot, heel and ball up |
| `toeSwivel` | 0 | negate | The toe tip pivot, about up |
| `toeTap` | 0 | copy | The toe bone about the toe pivot (positive tips the toe down): it moves the toe and the toe tip and never reaches the ankle |

These names are public: saved poses and animation key on them, under the handle's usage. The `ik` plug adds them to the control its socket carries when the rig is built, so that socket must have a control, and the build fails when it has none or when the handle already has a channel of one of these names (two feet on one handle, say). They are shown and hidden with the handle, so they appear above blend 0.

**The controls.** The foot adds one control, `<toe usage>FK` (`toeFK_00_L_CTRL` for the toe `toe`) is the FK toe; FK goes before a trailing number, so a toe marked `ball_00` gives `ballFK_00_L_CTRL`. It rotates the toe, and its translate and scale are locked and hidden. It sits at the toe joint and follows the ankle as it really is, whatever the Limb's blend.

**The toe.** The foot drives the toe and the toe tip joints, from the actual ankle (the `ankle` plug) and `ikFkBlend`:

- **IK** (blend 1): the toe is where the toe pivot's motion puts it (the pivots before it and `ballSwivel`, then `toeTap`, carried by the handle's motion), then **carried by how far the ankle as it really is falls short of where the foot wanted it**. A leg that reaches puts the ankle there, so the carry is nothing. A leg that cannot reach (after the heel lift above has done what it can) takes the whole foot with the ankle: the toe keeps its offset from the ankle and its bone length, and the bones only turn.
- **FK** (blend 0): the toe rides the actual ankle's motion since rest, with the toe FK control on top. The foot's channels do nothing.
- Between 0 and 1 the two blend with the same function TwoBoneIk blends its joints with. The toe tip rides the blended toe rigidly.

**The heel lift's inputs** are the limb's too: pass 2 also connects the driver's `limbLengths`, `soft` and `stretch` to the foot's inputs of the same names, and connects the parent matrices of the driver's `start` plug (`limbHipParent`, `limbHipParentRest`) and sets the start joint's rest (`limbHipRest`), which give the hip. None is keyable. A foot with no driver, or a driver without them, has lengths of 0 and no lift.

**The blend** is the limb's: build pass 2 connects the driver module's `ikFkBlend` to the foot's own `ikFkBlend` input, which is not keyable, not in the channel box and cannot be set while it is connected, so an animator reaches it only through the limb's settings control, and [`setRigIkFkBlend`](commands.md#setrigikfkblend) moves both. The blend also drives the toe FK control's visibility: it is hidden at blend 1. The channels' control is the limb's handle, which the limb hides at blend 0, where none of the channels moves anything (the Limb ignores `ikTarget` in FK and the toe is the FK toe).

**Child plugs and sockets.** Two child plugs, `ik` (the Limb's `ik` socket: the handle, which carries the foot) and `ankle` (the Limb's `end` socket: the ankle as it is). The `ik` plug has no control of its own: its socket's control, the IK handle, holds the foot's channels. The `ankle` plug carries the toe FK control for the outliner, so `"ankle": "arm_01_L_MOD.end"` puts it under the FK end control (the hand or the ankle). Both entries must be sockets with a control, and a matrix-only socket there fails the build; to follow another socket's matrix, name it in `matrixParentStructure` ([templates.md](templates.md#parentstructure)). The DAG places the controls only and moves nothing. The foot owns both inputs, so a constraint on either plug is an error. Sockets: `ankle`, the IK ankle target, the world the Limb's `ikTarget` takes; `toe` and `toeTip`, the solved bind joints' worlds (a child can hang from them); and one per pivot with its posed world (the marker's position turned by the pivots up to and including its own, carried by the handle): in chain order `heel`, `toeTipPivot`, `bankOut`, `bankIn` and `toePivot` (`toePivot` and `toeTipPivot` for the roles `toe` and `toeTip`, because `toe` and `toeTip` are the bind joints' sockets); and `toeFk` (the toe FK control's world, whatever the blend), which carries its control's transform, so a child can hang from it by DAG (D78). `ankle`, `toe`, `toeTip` and the pivot sockets are matrix only: valid constraint drivers and `matrixParentStructure` values, not DAG parents ([templates.md](templates.md#parentstructure)). The pivot sockets follow the IK pose, so at blend 0 they stay where the foot's channels would put them. The plugs are on separate attributes from the `ankle` socket (D62 phase 4: Maya orders the graph by attribute), and the template validator knows the `ankle` plug cannot see the `ankle` socket, so a foot wired in a loop (its `ik` plug on the Limb's `end` socket) is still reported as a cycle.

### Restoring a foot from joints

[`poseRigFromJointPose`](commands.md#poserigfromjointpose) and [`animateRigFromJointClip`](commands.md#animaterigfromjointclip) solve the foot from the ankle (its Limb's end joint) and the toe:

- `footRoll` and `bank` take the ankle's pitch and roll that the other channels (the sidecar's, else the rig's) don't already make. So a pose saved with `ballRaise` 10 and `footRoll` 25 comes back as it was with a sidecar holding the raise, and as `footRoll` 35 without one (with no sidecar every pitch goes into `footRoll` and every roll into `bank`).
- They are read in the space the Limb's IK handle hangs in, so a turned, tilted or scaled Layout stays in the Layout. A turn of the IK handle itself in pitch or roll comes back in `footRoll` and `bank`, and the handle comes back level: the handle takes the foot's heading and position.
- `toeTap` and the toe FK control come from the toe joint. The other eight channels come from the sidecar, else the rig's current value.
- The Limb's handle is placed so the foot's channels land the ankle on its joint. **The ankle always comes back exactly.** The toe comes back exactly when the channels can make its pose. When they can't, it is off by a little: a raise folded into `footRoll` past the break turns the toe tip pivot instead of the toe pivot, for example.

[`setRigIkFkBlend`](commands.md#setrigikfkblend) on the foot's Limb matches the foot too. It places the handle the same way, so a raised foot puts no pop in the ankle and keeps its channels. It writes the toe FK control and `toeTap` from the toe as it is, so the toe holds in either direction. From FK to IK, a toe FK control turned off its pitch (a roll or a swivel) can't be held by `toeTap`, and the command warns. The foot's match outputs, which only the command pulls, are `fkMatchLocal` (the toe FK control's local), `ikMatchToeTap` and `matchWarnings`.

**Coupled to its limb.** The foot reads the Limb's sockets and blend and feeds its `ikTarget`, so a change to the Limb's blend, sockets, `ikTarget` or inverse changes the foot, and the foot changes where the Limb's end joint reaches. At `ikFkBlend` 0 the Limb ignores `ikTarget`, so the channels that move the ankle do nothing in FK. A Limb with a foot at rest gives the joints of the same Limb alone.
