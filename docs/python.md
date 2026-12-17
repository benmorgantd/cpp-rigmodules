# Python package

`python/rigmodules` is a small Python package that wraps the plugin's commands. Pipeline tools, such as mayadev's asset tools, reach a built rig only through it, never by walking its nodes or parsing names.

It imports no Qt and no pipeline code, and reads no environment variables or asset paths, so it works in a bare mayapy with only the plugin loaded. The one exception is `rigmodules.mocap`, which imports no Maya and calls no command.

## Install

`RigModules.mod` at the repo root puts `python/` on `PYTHONPATH` and `scripts/` on `MAYA_SCRIPT_PATH`. `scripts/` holds the one MEL file, the `rigRemap` Attribute Editor template; without the module file the remap's curve does not draw in the editor. Maya reads `.mod` files from the folders in `MAYA_MODULE_PATH`, which includes `Documents\maya\modules`. Do one of these:

- Add the repo root to `MAYA_MODULE_PATH`. The repo's `RigModules.mod` uses a path relative to itself.
- Put a copy of `RigModules.mod` in `Documents\maya\modules` and replace its `.` with the repo's full path.

The `.mod` doesn't add the plugin to `MAYA_PLUG_IN_PATH`. Load the `.mll` by path, from a copy if you also build: a loaded plugin locks the file.

## rigmodules.query

```python
import rigmodules.query

info = rigmodules.query.get_rig_info("hero_body:arm_00_L_CTRL")      # a control, module, rig root or driven joint
info.asset_id      # "shooter\\main\\characters\\hero"
info.rig_name      # "body"
info.rig_root      # "hero_body:rigRootModule1"
info.look          # None, or a LookInfo(asset_id, name, publish_version) once setRigLook has applied a look

rigmodules.query.get_rigs("hero_body")    # the rig built into the hero_body namespace (a namespace holds one rig)
```

| Function | Returns |
|---|---|
| `find_rig_info(node)` | A `RigInfo` for the rig a rig root, rig module, rig control or rig-driven joint belongs to, or `None` for any other node. Reports nothing for those, so it suits a selection callback. Raises `RuntimeError` for a missing node or a broken rig. Wraps [`getRigInfo`](commands.md#getriginfo) |
| `get_rig_info(node)` | Like `find_rig_info`, but raises `RuntimeError` when the node isn't part of a rig |
| `get_rigs(namespace=None)` | A `RigInfo` for every rig in the scene, or in one namespace, sorted by rig root name |
| `get_rig_controls(rig_root, module_type=None, side=None, usage=None)` | A list of `RigControl` in module order, then each module's control order. Each filter is optional, takes one value or a list, and every one given must match. Wraps [`getRigControls`](commands.md#getrigcontrols) and [`getRigControlInfo`](commands.md#getrigcontrolinfo) |
| `get_control(node)` | The `RigControl` for a rig control. Raises `RuntimeError` for any other node |
| `find_control(node)` | Like `get_control`, but returns `None` for a node that isn't a rig control |
| `find_control_space(control)` | A `ControlSpace` for a control with a space switch, or `None` when it has none. Raises `RuntimeError` for a node that isn't a rig control. Its `layers` field is a tuple of `SpaceLayer` (`kind`, `labels`, `current`, `weights`), owned first. Wraps [`getRigControlSpace`](commands.md#getrigcontrolspace) |
| `find_ik_fk_limb(control)` | An `IkFkLimb` for a control of a TwoBoneIk module, or `None` for a control of any other module (an anchored Ribbon's on the limb included). Raises `RuntimeError` for a node that isn't a rig control. Pass its `module` to [`setRigIkFkBlend`](commands.md#setrigikfkblend) |
| `get_channels(controls)` | A dict from each control's name to its list of `ControlChannel`, in one command call. Use it instead of `get_control_channels` in a loop |
| `get_control_channels(control)` | A list of `ControlChannel`, the control's animation interface in channel box order. Raises `RuntimeError` for a node that isn't a rig control, or a custom channel with no mirror mode. Wraps [`getRigControlChannels`](commands.md#getrigcontrolchannels) |

`ControlSpace` is a frozen dataclass: `constraint` (the `rigConstraint` node of a constraint space, which `cmds.setRigConstraintWeights` takes, and `""` for a module-owned space), `labels` (a tuple, in order), `weights` (a constraint space: each driver's weight in the order of `labels`, and empty for a module-owned space), `current` (a module-owned space: the index into `labels` it is in now, and -1 for a constraint space) and `module` (the module node of a module-owned space such as the TwoBoneIk pole's, and `""` for a constraint space). Switch either kind with `cmds.setRigControlSpace(control, label=...)`.

`rigmodules.query` also reads the constraints of a rig (wrapping [`getRigConstraints`](commands.md#getrigconstraints) and [`getRigConstraintCandidates`](commands.md#getrigconstraintcandidates)):

| Function | Returns |
|---|---|
| `get_rig_constraints(rig_root)` | A list of `ConstraintInfo` (`constraint`, `control`, `type`, `drivers`), each driver a `ConstraintDriver` (`label`, `source` as `module.name`, `weight`). The `constraint` of a control that took its drivers on its module is the control's name |
| `get_constraint_candidates(control)` | A list of `ConstraintCandidate` (`id` as `module.name`): the drivers the control may be given |

`rigmodules.constraint` changes them, one undo step each, and does not change the template (a rebuild drops them):

| Function | Wraps |
|---|---|
| `create(control, drivers, labels=None, weights=None, constraint_type="Parent", name=None)` | [`createRigConstraint`](commands.md#createrigconstraint), returns the constraint node |
| `add_driver(control, driver, label=None, weight=0.0)` | [`addRigConstraintDriver`](commands.md#addrigconstraintdriver) |
| `remove_driver(control)` | [`removeRigConstraintDriver`](commands.md#removerigconstraintdriver) |
| `set_weights(constraint, weights)` | [`setRigConstraintWeights`](commands.md#setrigconstraintweights) |

`IkFkLimb` is a frozen dataclass: `module` (the `twoBoneIkModule` node), `controls` (the module's seven controls), `settings` (the control that holds `ikFkBlend`, found by that channel, not by name) and `blend` (its `ikFkBlend` now: 0 is FK, 1 is IK, between is a blend).

`RigControl` is a frozen dataclass: `node`, `module` (the module node that owns it), `module_type` (`"Layout"`, `"FkChain"`, `"FkHierarchy"`, `"SingleJoint"`, `"Aim"`, `"TwoBoneIk"`, `"Ribbon"` or `"ReverseFoot"`), `side`, `usage` and `mirror` (the control on the other side, itself for a Center control, `None` when a side control has none).

`ControlChannel` is a frozen dataclass: `name`, `type` (Maya's attribute type, such as `doubleAngle` or `enum`), `rest` (the attribute default), `min` and `max` (`None` for no limit) and `mirror` (`"copy"` or `"negate"`). Values are in the scene's UI units.

`RigInfo` is a frozen dataclass:

| Field | Value |
|---|---|
| `rig_root` | The rig root node |
| `asset_id` | The asset id the rig was built for |
| `rig_name` | The rig root's `rigName` |
| `skeleton_hash` | The rig root's `skeletonHash`: the hash of its input joints at build (D54) |
| `markers_hash` | The rig root's `markersHash`: the hash of the markers file it was built with, `""` when it had none ([markers.md](markers.md), D73) |
| `namespace` | The namespace the rig was built into, without a leading `:` |
| `rig_version` | The template's `rigVersion` |
| `plugin_version` | The RigModules version that built the rig |
| `publish_version` | The publish the rig came from, `""` until published |
| `parent_rig_root` | The rig root an attachment follows, `None` for a rig that is not attached ([attachments.md](attachments.md), D55) |

## rigmodules.pose

Keying a rig's controls. The pose commands set values and key nothing, so keying is a separate step. Each function keys every channel of its controls (the keyable, writable attributes [`getRigControlChannels`](commands.md#getrigcontrolchannels) lists) with one `setKeyframe` call, at the current time or at `time`, and returns the number of channels keyed.

```python
import rigmodules.pose

rigmodules.pose.key_rig("hero_body:rigRootModule1")                                  # every control
rigmodules.pose.key_modules("hero_body:rigRootModule1", ["hero_body:arm_00_L_MOD", "hero_body:arm_00_R_MOD"])   # these modules' controls
rigmodules.pose.key_controls(["hero_body:upperArm_00_L_CTRL"], time=12)
```

- **`key_controls(controls, time=None)`**: the named controls.
- **`key_rig(rig_root, time=None)`**: every control in the rig.
- **`key_modules(rig_root, modules, time=None)`**: every control of the named module nodes. A node that isn't one of the rig's modules raises `RuntimeError`.

## rigmodules.library

Pose files and ControlAnim files, read and edited without loading them onto a rig ([library.md](library.md#file-meta)). The meta is a plain `dict` keyed as in the file, so a new meta field needs no change here.

```python
import rigmodules.library
found = rigmodules.library.get_data_file_info("hero_body:rigRootModule1", ["C:/lib/fist.controlpose.json", "C:/lib/walk.controlanim.json"])
found[0].meta["tags"], found[1].end_frame, found[1].unmatched_controls
rigmodules.library.set_data_file_meta("C:/lib/fist.controlpose.json", {"tags": ["hands"], "status": "review"})
```

| Function | Returns |
|---|---|
| `get_data_file_info(rig_root, files)` | A `DataFileInfo` per file, in the order given, from one [`getRigDataFileInfo`](commands.md#getrigdatafileinfo) call. A missing or invalid file has `error` set and does not stop the others. Raises `RuntimeError` when `rig_root` isn't a rig root |
| `set_data_file_meta(file, meta)` | Nothing. [`setRigDataFileMeta`](commands.md#setrigdatafilemeta) with the dict as JSON. Raises `RuntimeError`, leaving the file as it was, for a bad value, an unknown key or a rig field |

`DataFileInfo` is a frozen dataclass: `file`, `error` (`""` when the file was read), `kind` (`"pose"` or `"animation"`), `format_version`, `meta`, `frame_rate`, `start_frame` and `end_frame` (animations only), `control_count`, `channel_count` and `unmatched_controls` (a tuple of `(side, usage)`).

## rigmodules.naming

The [naming convention](naming.md) from Python. Both functions call [`renameRigNodes`](commands.md#renamerignodes), so the rules live in the plugin.

```python
import rigmodules.naming

rigmodules.naming.rename_nodes(["a", "b", "c"], base="upperArm", side="Left")   # ['upperArm_00_L_JNT', 'upperArm_01_L_JNT', 'upperArm_02_L_JNT']
rigmodules.naming.parse("skel:upperArm_00_L_JNT")   # RigName(base='upperArm', index=0, side='Left', kind='Joint')
```

| Function | Returns |
|---|---|
| `rename_nodes(nodes=None, base=None, side=None, start_index=0)` | Renames the nodes (the selection when `None`) into the convention, numbering them in order from `start_index`, and returns the new names |
| `parse(name)` | A `RigName(base, index, side, kind)`, or `None` when the name is not in the convention. A namespace is ignored |

## rigmodules.template

```python
import rigmodules.template

rigmodules.template.get_rig_name(r"C:\rigs\Human.json")    # "human"
```

| Function | Returns |
|---|---|
| `get_rig_name(path)` | The template's `rigName`, which names every rig built from it and its folder in the asset, and makes the default namespace `{asset name}_{rigName}`. Raises `ValueError` when the file isn't JSON or has no `rigName`. It reads the key only: it doesn't apply the build's snake_case default or check the lowercase rule |

It reads the file without checking the rest of it. Template validation runs when the rig is built ([templates.md](templates.md)).

## rigmodules.displaylayers

A rig's display layers ([`createRigFromTemplate`](commands.md#createrigfromtemplate)). The build makes the joint, mesh and control layers, and the model is imported after it, so a tool that imports the model puts the meshes in the mesh layer.

```python
import rigmodules.displaylayers

nodes = cmds.file(path, i=True, namespace="hero_body", returnNewNodes=True)
rigmodules.displaylayers.add_meshes("hero_body:rigRootModule1", nodes)
layer = rigmodules.displaylayers.get_layer("hero_body:rigRootModule1", "control")   # "hero_body:controlsLayer"
```

| Function | Meaning |
|---|---|
| `get_layer(rig_root, kind)` | The rig's `"joint"`, `"mesh"` or `"control"` display layer. Raises `RuntimeError` when the rig has none |
| `add_meshes(rig_root, nodes)` | Puts the mesh objects among `nodes` and under them in the mesh layer, moving them out of any other layer, and returns the mesh transforms added. Skips intermediate shapes. Undoable |

## rigmodules.groups

A rig's groups ([`createRigFromTemplate`](commands.md#createrigfromtemplate)). The build makes `rig_all` and `mesh_grp`, and the model is imported after it, so a tool that imports the model parents the imported transforms to `mesh_grp`.

```python
import rigmodules.groups

nodes = cmds.file(path, i=True, namespace="hero_body", returnNewNodes=True)
rigmodules.groups.parent_meshes("hero_body:rigRootModule1", nodes)
group = rigmodules.groups.get_group("hero_body:rigRootModule1", "all")   # "|hero_body:rig_all"
```

| Function | Meaning |
|---|---|
| `get_group(rig_root, kind)` | The rig's `"all"` (`rig_all`) or `"mesh"` (`mesh_grp`) group, as a full path, because a model's own group can share the short name `mesh_grp`. Raises `RuntimeError` when the rig has none |
| `parent_meshes(rig_root, nodes)` | Parents the topmost transforms among `nodes` to the mesh group, keeping their world transforms, and returns them (long names). A mesh shape counts as its transform, joints are skipped, and a transform already under the mesh group stays. Undoable |

## rigmodules.selection

A rig's selection sets ([`createRigFromTemplate`](commands.md#createrigfromtemplate)) and the skinning selections built on them. Sets are found through their `setMarkup`, and joints through their markup, never through names.

```python
import rigmodules.selection

rigmodules.selection.select_skin_joints("hero_body:rigRootModule1", module="arm_00_L_MOD")          # the left arm's skin joints
rigmodules.selection.get_skin_joints("hero_body:rigRootModule1", side="Right", usage="hand")
joints = rigmodules.selection.get_missing_influences("hero_body:rigRootModule1", "hero_body:body_geo")   # for a first bind
```

| Function | Returns |
|---|---|
| `find_set(rig_root, kind, side=None, module=None)` | The set of `kind` (`"controls"` or `"joints"`, the skin joints) for a side (`"Left"`, `"Right"` or `"Center"`) or a module (its node name without the namespace). With neither, the top set (`controls_set` or `joints_set`). The set that holds the module sets is not returned. `None` when there is none. Raises `RuntimeError` for a node that is not a rig root, or a rig without sets |
| `get_set(...)` | `find_set`, raising `RuntimeError` instead of returning `None` |
| `get_members(set_node)` | Every node in a set, nested sets included, as unique long names |
| `get_skin_joints(rig_root, side=None, module=None, usage=None)` | The skin joints, narrowed by every argument given. A module with no skin joints gives `[]` |
| `select_skin_joints(rig_root, side=None, module=None, usage=None, add=False)` | Selects `get_skin_joints(...)`, replacing the selection or, with `add`, extending it, and returns them |
| `get_missing_influences(rig_root, mesh)` | The rig's skin joints that are not influences of the mesh's skinCluster. All of them when the mesh has none |
| `get_extra_influences(rig_root, mesh)` | The influences of the mesh's skinCluster that are not skin joints of the rig |

## rigmodules.markers

The marker locators in a scene ([markers.md](markers.md)), for a tool that saves them all. The commands do the work. This module knows the attribute that marks a marker, so tools don't hard-code it.

```python
import rigmodules.markers

nodes = rigmodules.markers.get_markers("skel")
cmds.saveRigMarkers(*nodes, file="C:/assets/hero/markers/markers.json")
```

| Function | Returns |
|---|---|
| `get_markers(namespace)` | The marked nodes directly in the namespace (`""` or `":"` for the root), as long names, sorted |
| `add_markers(joint, usages, side, display_size=2.0)` | One marker locator per usage at the joint, following it, in the joint's namespace: the `Axis` locators `loadRigMarkers` makes, named in the convention by `renameRigNodes` (`heel_00_L_MRK`). Move them into place, then save. A usage that already has a marker on that side in the namespace raises `RuntimeError` and nothing is made. One undo step |

`MARKUP_ATTR` is the attribute name, `"rigMarkerMarkup"`. `DEFAULT_DISPLAY_SIZE` is the size `loadRigMarkers` draws at.

```python
nodes = rigmodules.markers.add_markers("skel:ball_00_L_JNT", ["heel", "bankIn", "bankOut", "toeTip", "toe"], "Left")
```

## rigmodules.skinweights

Helpers for tools that save or load the weights of many meshes at once. The commands do the work ([skinning.md](skinning.md)). This module knows the `meshId` attribute and where a weight file keeps its `meshId`, so tools don't hard-code either. Folders and file names are the tool's choice.

```python
import rigmodules.skinweights

for mesh in rigmodules.skinweights.get_skinned_meshes("hero_body"):
    cmds.saveRigSkinWeights(mesh, file=f"C:/weights/{mesh.split(':')[-1]}.json")
meshes = rigmodules.skinweights.get_meshes("hero_body")     # {meshId: mesh}
mesh = meshes[rigmodules.skinweights.read_file_mesh_id("C:/weights/body_geo.json")]
```

| Function | Returns |
|---|---|
| `get_mesh_id(mesh)` | The mesh transform's `meshId`, or `None` |
| `get_meshes(namespace)` | `{meshId: mesh transform}` for the meshes directly in the namespace (`""` for the root) that have a `meshId`. Raises `RuntimeError` when two share one |
| `get_meshes_by_name(namespace)` | `{name without namespace: mesh transform}` for every mesh directly in the namespace, marked or not: the by-name fallback for a weight file whose `meshId` no mesh has (D68) |
| `get_skinned_meshes(namespace)` | The mesh transforms in the namespace with a skinCluster in their history, sorted |
| `set_mesh_id(mesh, mesh_id)` | Gives the mesh this `meshId`, adding the attribute when it has none. Undoable. For a mesh matched to a weight file by name taking the file's id (D68) |
| `read_file_mesh_id(path)` | The `meshId` a weight file is for, read from the top of the file. Raises `ValueError` when it has none |
| `read_file_mesh_name(path)` | The name, without a namespace, of the mesh a weight file was saved from, or `""`. Loading never matches on it, except the by-name fallback (D68) |
| `read_file_skeleton_hash(path)` | The `skeletonHash` a weight file was saved from, read from the top of the file: 16 hex digits, or `""` for a file with none (version 1, or saved off a rig). A tool that holds one weights folder for a rig and its attachments uses it to give each rig the files of its own skeleton ([attachments.md](attachments.md)) |

`MESH_ID_ATTR` is the attribute name, `"meshId"`. `MESH_NAME_KEY` is the weight file's `"meshName"`. `SKELETON_HASH_ATTR` is `"skeletonHash"`.

## rigmodules.jointclip

Joint animation as a file the plugin reads (D41). A JointClip file is JSON: a source skeleton's joints with their markup and rest, and one JointPose per frame. [`poseRigFromJointPose`](commands.md#poserigfromjointpose) and [`animateRigFromJointClip`](commands.md#animaterigfromjointclip) read it.

```python
import rigmodules.jointclip

# Samples the active rig's export joints over frames 1 to 48 and writes the file. The same frame twice is a JointPose.
joints = rigmodules.jointclip.capture_joint_clip("hero_body:rigRootModule1", 1, 48, "C:/anims/walk.json")
```

| Function | Does |
|---|---|
| `capture_joint_clip(rig_root, start_frame, end_frame, clip_path)` | Writes a JointClip file from the rig's export joints (the joints in its namespace whose markup has `export` set), one JointPose per frame, and returns the joints captured, parents first. It reads each frame without moving the time slider. Raises `ValueError` when `start_frame` is after `end_frame`, and `RuntimeError` when the rig has no export joints or two would share a path |
| `write_fbx(clip_path, fbx_path)` | Writes a JointClip file as an FBX file ([below](#fbx-files)). A clip with one pose is a one-frame animation, so a pose reaches the engine as an animation. An existing file is replaced, and a failed write leaves it as it was. Raises `ValueError` for a file that isn't a JointClip, a clip with no poses, a joint name Maya can't use, two joints with one name, or a frame rate that differs from the scene's, and `RuntimeError` when the scene already has a node named like a joint |
| `read_fbx(fbx_path, clip_path, bone_map=None)` | Reads an FBX file into a JointClip file, with the markup of a [bone map](#bone-maps) when given. Raises `FileNotFoundError`, and `ValueError` for a bad bone map or a file with no joints |
| `write_skeleton_fbx(rig_root, skeleton_id, fbx_path, bone_map_path)` | The skeleton export: the rig's export joints at rest as a static FBX, and their bone map with the rig's asset id and `skeleton_id` (the id of the shared skeleton asset, which the caller knows). Raises what `write_fbx` raises, and `RuntimeError` when the rig has no export joints |
| `check_skeleton_match(animation_fbx, skeleton_fbx)` | Checks that an animation FBX is valid for a skeleton export: the same joint names, each under the same parent. Rests and bone lengths aren't compared. Reads both files with `read_fbx`. Raises `FileNotFoundError`, and `ValueError` naming every joint that differs ("the animation lacks head", "the skeleton lacks neck", "head is under hips but the skeleton has it under spine") |

A joint's transform is its world matrix relative to its nearest captured ancestor, so it doesn't depend on the rig's joints inheriting transforms. A joint's rest is its build pose. Shear is dropped, and a quaternion keeps the sign nearest the previous frame, so a long turn doesn't flip.

### File format

```json
{
    "formatVersion": 1,
    "frameRate": 30.0,
    "startFrame": 1,
    "joints": [
        { "path": "hips", "markup": "{\"markupVersion\":1,\"usage\":\"hips\",\"side\":\"Center\",\"export\":true,\"skin\":true}", "rest": { "translate": [0, 100, 0], "rotate": [0, 0, 0, 1], "scale": [1, 1, 1] } },
        { "path": "hips/spine", "markup": "", "rest": { "translate": [0, 10, 0], "rotate": [0, 0, 0, 1], "scale": [1, 1, 1] } }
    ],
    "poses": [
        [
            { "translate": [0, 100, 0], "rotate": [0, 0, 0, 1], "scale": [1, 1, 1] },
            { "translate": [0, 10, 0], "rotate": [0, 0, 0.7071068, 0.7071068], "scale": [1, 1, 1] }
        ]
    ]
}
```

- `startFrame` is the frame number of the first pose, and the poses are consecutive frames. `frameRate` is in frames per second.
- A joint's `path` is its hierarchy: the path above it is its parent, which comes earlier in the list. `markup` is the joint's `rigMarkup` JSON as it is, or `""` for a joint that has none. Unmarked joints stay in the file and are never matched to a rig. Two joints can't have the same side and usage.
- Every transform is local to the joint's parent: `translate` in Maya's internal units (centimeters), `rotate` a unit quaternion (x, y, z, w) and `scale`. A pose has one transform per joint, in joint order. `rest` is the source's rest, kept for retargeting.
- The reader checks the whole file before anything uses it (bad JSON, a missing or unknown key, a `formatVersion` this build doesn't read, a bad path or markup, a pose of the wrong length, a rotation that isn't a unit quaternion), so a bad file changes nothing.

### FBX files

FBX is the joint file for mocap and the engine (D42). `write_fbx` and `read_fbx` are adapters over the JointClip file and run through a Maya session with the FBX plugin, which they load. Both build or import a scratch skeleton and delete it, restore the selection, time, playback range and time unit, and leave nothing on the undo queue.

- **Writing** builds plain joints named like the clip's, parented by path, with the clip's local transforms keyed on every frame (euler rotation, the solution nearest the frame before, so a long turn doesn't flip), and exports them baked in the scene's up axis. A clip with one pose gives a one-frame animation. `write_skeleton_fbx` is the only writer with no keys. A joint's markup is written as its `rigMarkup` attribute. The rig's own joints aren't exported, because the exporter ignores `offsetParentMatrix`.
- **Reading** imports the file into a scratch namespace, applies the bone map, and samples every joint on the file's whole frames. The clip's frame rate is the file's (the scene keeps its own unit), its rest is the file's first frame, and a file with no keys gives one pose.
- **Names.** FBX bones bind by name, so joint names are unique in a clip, valid Maya node names, and the scene mustn't already hold a node of the same name when writing. A namespace is dropped in the file.
- **Frame rate.** Writing refuses a clip whose frame rate isn't the scene's. A restore does too (`poseRigFromJointPose` and `animateRigFromJointClip`).
- **Precision.** A round trip matches to about 1e-7.
- **Importer messages.** Maya's importer prints `setAttr: No object matches name: ...rigMarkup` for each marked joint when the file is imported into a namespace, and sets the attribute anyway. `read_fbx` mutes script errors for the import (and restores the setting), because importing without a namespace would rename joints that clash with the scene's.
- **Unreal.** The skeleton and animation pairing and the import and export paths are in `design/control-library.md`, section 6b. The import into Unreal itself has not been tested.

```python
import rigmodules.jointclip

rigmodules.jointclip.capture_joint_clip("hero_body:rigRootModule1", 1, 48, "C:/tmp/walk.json")
rigmodules.jointclip.write_fbx("C:/tmp/walk.json", "C:/export/walk/walk.fbx")
rigmodules.jointclip.read_fbx("C:/export/walk/walk.fbx", "C:/tmp/walk.json")
cmds.animateRigFromJointClip("hero_body:rigRootModule1", jointClip="C:/tmp/walk.json")
```

### Bone maps

A foreign FBX (a mocap take, a vendor skeleton) carries no markup, so a bone map file gives it some: a joint's leaf name (without namespace) to its `rigMarkup` object. `write_skeleton_fbx` writes one beside the skeleton FBX, `read_fbx` applies one, and a vendor skeleton's is written once and reused for every take.

```json
{
    "formatVersion": 1,
    "assetId": "shooter\\characters\\hero",
    "skeletonId": "shooter\\skeletons\\human",
    "joints": {
        "LeftArm": { "markupVersion": 1, "side": "Left", "usage": "upperArm", "export": true, "skin": true },
        "Hips": { "markupVersion": 1, "side": "Center", "usage": "pelvis", "export": true, "skin": true }
    }
}
```

| Function (`rigmodules.bonemap`) | Does |
|---|---|
| `write_bone_map(path, asset_id, skeleton_id, markups)` | Writes a bone map. `markups` is `{leaf name: rigMarkup JSON}`, and a joint with `""` is left out. A failed write keeps the old file. Raises `ValueError` for a bad id or markup |
| `read_bone_map(path)` | Reads and checks a bone map. Raises `FileNotFoundError`, and `ValueError` listing every problem: a `formatVersion` this build doesn't read, a bad id, a missing or mistyped markup key, an empty usage, two joints with the same side and usage |
| `apply_bone_map(bone_map, joints)` | Writes the map's markup on the joints it names, replacing markup they have, and returns the names no joint has |

A joint the map leaves out keeps the markup the file carries, or none: it stays in the clip for the world matrices of the joints below it and is never matched to a rig.

## rigmodules.mocap

Motion capture onto a rig as a JointClip file. It imports no Maya, so it needs no scene and reads a take in about half a second. The design is in [`design/mocap-retarget.md`](../design/mocap-retarget.md) (D84).

```python
import maya.cmds as cmds
import rigmodules.mocap.files

profile = rigmodules.mocap.files.retarget_cmu(
    "C:/mocap/skeleton1.asf", "C:/mocap/run_jog1.amc", "C:/assets/solomon/skeletons/default/skeleton.json",
    "C:/tmp/run_jog1.jointclip.json", frame_rate=30.0, profile_path="C:/assets/solomon/solomon.retarget.json",
    bind_pose_path="C:/tmp/bind.jointclip.json")
cmds.poseRigFromJointPose("solomon_default:rigRootModule1", jointPose="C:/tmp/bind.jointclip.json")   # the rig in the source's bind pose
cmds.animateRigFromJointClip("solomon_default:rigRootModule1", jointClip="C:/tmp/run_jog1.jointclip.json")
```

The rotation of every joint the map drives is the source's world rotation since its rest, turned by a stored per joint match of the rig's bone to the source's at rest. The rig keeps its own bone lengths, joint axes, markup and rest, and only the root travels, scaled by the ratio of the two skeletons' heights. So a take's first frame, the rig's proportions and its joint orientations don't matter, and the feet slide where proportions differ. On the solomon rig the spine, arms, hands and neck restore exactly, but the legs are off on some frames (a swing leg near full reach: knee and ankle up to about 20 cm), and the cause isn't found yet (`design/mocap-retarget.md`, section 5). Fingers, thumbs and the forearm's twist aren't driven yet: those joints stay at their rest locals, which is also why the clip holds every joint of the rig.

| Function | Does |
|---|---|
| `files.retarget_cmu(asf_path, amc_path, skeleton_path, clip_path, frame_rate=30.0, start_frame=1, profile_path=None, bind_pose_path=None, map_path=None)` | The whole retarget from files. `frame_rate` must be the scene's (`animateRigFromJointClip` refuses another). With `profile_path`, an existing profile is used and a missing one is made and written, so a rig keeps one match for all its takes. With `bind_pose_path`, the one pose clip for `poseRigFromJointPose` is written too. Returns the `RetargetProfile` |
| `asfamc.read_cmu(asf_path, amc_path, frame_rate=120.0)` | A `SourceMotion` in centimeters. Raises `FileNotFoundError`, and `ValueError` for a file with no bones or no frames |
| `sourcemotion.resample(motion, frame_rate)` | The motion at another rate: slerp for rotations, linear for the root |
| `target.read_skeleton(path)` | A rig's `skeleton.json` as a `TargetSkeleton`, parents first |
| `retarget.read_map(path)` | A `RetargetMap`: which source joint drives which rig joints (by markup), with a `share` and an `aim`. `rigmodules.mocap.MAPS["cmu_asf"]` is the CMU to standard skeleton map |
| `retarget.build_profile(motion, skeleton, retarget_map, alignment, scale)` | The bind pose match, the root scale (default: the heights' ratio) and the source to rig axis alignment (default none) |
| `retarget.retarget(motion, skeleton, retarget_map, profile, start_frame=1, include_unmapped=True)` | The JointClip dict. `include_unmapped=False` leaves out the joints the map doesn't drive, which breaks rigs whose modules need them |
| `retarget.get_bind_pose_clip(skeleton, retarget_map, profile, start_frame=1, include_unmapped=True, frame_rate=30.0)` | The one pose clip of the rig in the source's bind pose |
| `retarget.write_joint_clip`, `write_profile`, `read_profile` | The files. A failed write keeps the old one |

The retarget map is JSON: `{"formatVersion": 1, "name": "cmu_asf", "joints": [{"source": "lhumerus", "targets": [{"markup": ["Left", "shoulder_00"], "share": 1.0, "aim": ["Left", "elbow_00"]}]}]}`. `share` (above 0, at most 1, default 1) is the part of the source's rotation the rig joint takes, and `aim` (default: the joint's farthest child) is the rig joint its bone points at when the bind pose is matched. The profile is JSON too: `{"formatVersion": 1, "source": "cmu_asf", "scale": 0.978, "alignment": [0, 0, 0, 1], "match": {"Left/hip_00": [x, y, z, w]}}`, a quaternion per mapped joint. The suite runs the `retarget_cmu` call above on the test fixtures (`test_docs_examples.py`); the two `cmds` calls need a rig built from your asset and aren't run. `tests/maya/concepts/test_mocap.py` covers the functions.

A new source format adds a reader that returns a `SourceMotion` (`asfamc.read_cmu` is the model) and calls the rest. A source joint can drive several rig joints (`share`), as CMU's three spine joints drive the standard skeleton's seven.

