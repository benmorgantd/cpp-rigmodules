# Pose solver

A pose solver corrects a control's placement from poses an artist authored. It reads some drivers (the motion of a socket or control, or a control channel), finds how close that is to each pose, and blends each pose's fixup by that weight. A shoulder that needs a deltoid helper pushed out at 90 degrees is the typical case.

Each target child plug gets one `rigFixup` node. The chain for a plug is: the parent socket, then its `rigConstraint`, then its `rigFixup`, then its [`rigPushOut`](push-out.md). A push out runs last, so a fixup can never push a control back into a capsule.

A rig builds without a pose file. Every pose weight is 0 and every fixup is the identity, so the plugs exist and do nothing until poses are authored.

## Example

```json
"poseSolvers": [
  { "name": "shoulderFix_00_L_CON",
    "drivers": [ { "source": "armFk_00_L_MOD.start", "space": "spine_00_M_MOD.end" } ],
    "targets": [ "deltoidHelper_00_L_MOD.start" ],
    "poseFile": "poses/shoulder.rigposes.json" } ]
```

```python
import maya.cmds as cmds

cmds.setRigPose("hero_body:shoulderFix_00_L_CON", pose="raise90")           # an empty pose, held at weight 0
cmds.setRigPose("hero_body:shoulderFix_00_L_CON", pose="raise90", capture=True)   # the drivers as they are now
cmds.saveRigSolverPoses("hero_body:shoulderFix_00_L_CON", file="C:/assets/hero/poses/shoulder.rigposes.json")
```

## Template keys

The `poseSolvers` list is built after `constraints` and before `collisions`. Its keys are in [templates.md](templates.md#pose-solvers).

## Nodes

- `rigPoseSolver` (the solver, named like a constraint, `_CON`): holds the poses as JSON, the settings and the live weights. Its drivers are inputs and its pose weights and fixup matrices are outputs.
- `rigFixup`: one per target plug, named from the target: `armTwist_00_L_MOD.start` is `armTwistStartFixup_00_L_CON`. It multiplies the solver's matrix onto the plug's incoming delta. A fixup that is the identity passes the delta through unchanged. A fixup's translation is scaled by the parent's uniform scale, as a constraint's is.

Solvers, fixups and constraints share one namespace of `_CON` names, and a name used twice is a validation error.

## Poses

A pose is one of:

- **base**: a location in driver space (`drivers`) and its `fixups`. A driver left out is at rest.
- **combo**: 2 to 4 distinct base poses named in `combo`, and a `fixups` residual. Its weight is the product of its parents' weights, and its fixup is what is added on top of what the parents already do.
- **undefined**: only a name. Its weight is held at 0, so a rig can have a pose slot before anyone authors it.

A matrix driver is measured as its motion since rest in the `space` driver's frame, so a pose that names no value for a driver is at rest. Weights come from a solved RBF: a pose's weight is 1 at its own location and 0 at every other pose, and the outputs are clamped to 0 to 1. A fixup is blended as translation, an axis-angle rotation and a log scale, so weight 0 is exactly the identity and weight 1 is exactly the authored value.

## The pose file

`*.rigposes.json`, version 1, kept in the asset's `poses/` folder beside `rigs/`. A relative `poseFile` in a template resolves from the asset folder (the folder that holds `rigs/`).

```json
{ "version": 1, "idHash": "9a31c04d7e2b6f55",
  "poses": [
    { "name": "raise90",
      "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 0, 90] } },
      "controlPose": { "armFk_00_L_CTRL": { "rotateZ": 90 } },
      "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0, 0.4, 0], "rotate": [0, 10, 0] } } },
    { "name": "forward90",
      "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 90, 0] } },
      "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0.2, 0, 0] } } },
    { "name": "raiseForward", "combo": ["raise90", "forward90"],
      "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0, 0.1, 0] } } } ] }
```

- Drivers and targets are named by id, never by index, so reordering a template cannot shift data.
- A float driver's value is a plain number. `controlPose` is optional: the control channels the animator posed, kept for tools, never read by the solver.
- `targetHash` and `driverHash` stamp the file with its target ids and its driver ids, and `idHash` with both together (the only one a file written before the two existed has). A file with a different hash loads, with a warning for every id the solver does not have, and the solver reports `idMismatch` as its status. Ids the file does not name are at the identity. A reader with no drivers compares `targetHash` only.
- A base pose's `drivers` are the RBF solver's location data. Whether they are all numbers or all transforms is checked when the solver is built, so a pose file is a plain list of names, combos and fixups to any other reader: a base pose with an empty `drivers` object is a pose that only has fixups.
- Unknown keys, duplicate keys, bad ids, a coincident pose and a combo that names a missing or non-base pose are errors that name the pose.

The file needs no Maya: `core/PoseSet` reads and writes it.

## Mirror

`"mirror": true` on a solver copies it to the other side in the read phase, with its drivers and targets swapped to the other side. Driver and fixup values are reflected across X. One pose file serves both sides. `mirrorRigSolverPose` reflects a float driver by its channel's `mirrorCopy` or `mirrorNegate`, and the pose file read of a mirrored solver is meant to as well, which has not been checked in Maya. `mirrorRigSolverPose` copies one pose between two solvers that already exist.

## The inverse

[`RigInverse`](architecture.md) runs a fixup forward, between the plug's constraint and its push out, so the controls it restores reproduce a pose a fixup corrects. It reads the solver's matrix drivers through their modules' sockets, which it has solved by then. A driver that is a control, and a solver in `float` mode, are not followed: the inverse reads such a driver at rest and warns that the pose may not be reproduced.

## Authoring

A pose is authored with the rig posed and the ghosts shown. A session, left to right:

```python
cmds.showRigPoseSolvers(namespace="hero_body")                                  # ghosts and the pose display
# pose the arm at 90 degrees, then:
cmds.setRigPose("hero_body:shoulderFix_00_L_CON", pose="raise90")               # the slot, held at weight 0
cmds.setRigPose("hero_body:shoulderFix_00_L_CON", pose="raise90", capture=True) # the drivers: the pose now has its location
# move the deltoid's ghost to where the deltoid should be, then:
cmds.setRigPose("hero_body:shoulderFix_00_L_CON", pose="raise90", capture=True) # the ghost's offset becomes the fixup
cmds.saveRigSolverPoses("hero_body:shoulderFix_00_L_CON", file="C:/assets/hero/poses/shoulder.rigposes.json")
cmds.hideRigPoseSolvers(namespace="hero_body")
```

- A ghost sits on the frame the control would have with no animation, with the fixup the solver makes at the current weights already in it. A capture composes the ghost's offset onto that live fixup, so moving a ghost a second time refines the pose instead of starting again. After a capture each ghost's own translate, rotate and scale go back to zero. It does not jump in the viewport: with the driver on the pose, the fixup now holds the offset, so the ghost's frame has moved to where you dragged it. A ghost is 1 unit in radius, the size of a control with no scaling (`radius` on the ghost changes it).
- **Or pose the control itself.** `cmds.setRigPose(solver, pose="raise90", capture=True, fromControls=True)` reads each target's own control instead of a ghost: translate, rotate and scale it as an animator would, then capture. Its offset is composed onto the live fixup the same way a ghost's is, and the control goes back to rest in the same undo step, so it is not moved by its channels and the fixup both. No ghost needs to be shown. It refuses, and changes nothing, when a target's ghost and control are both moved, or a moved control has a locked, keyed or driven transform channel off its rest. [`getRigPoseSolverCandidates`](commands.md#getrigposesolvercandidates) lists the plugs that have controls and the drivers that would not make a dependency cycle.
- A capture needs the drivers to be on the pose (its weight above 0.001), and it stores the residual for a combo.
- The capture also stores the controls of the drivers' channels as the pose's `controlPose`, so a tool can put the rig back to the pose.
- The pose display draws a frame at the driver for each base pose (a matrix driver; with a `space`, as the driver is at that pose in the space's frame, and with no space, at the driver's live world position, where the poses of that driver overlap and the brightest label is the active pose) or a bar on the control for each float pose, labelled with the pose's name and as bright as its weight: full colour at weight 1, a faint ghost of it at 0, so a pose out of reach is still there to read. A float bar sits 10 units out along the control's X (it turns with the control), so frame the camera on it to see it. Show again after editing poses to redraw it.
- Nothing is keyed and nothing here is part of the rig: a template builds the same solvers from the saved file.

## Editing and deleting a solver

A solver in a scene can be changed or removed without touching the template.

- [`deleteRigPoseSolver`](commands.md#deleterigposesolver) removes the solver, its fixups, its ghosts and its draw. Each corrected plug goes back to the constraint (then the push out), as if the solver had never been there. One undo step.
- [`editRigPoseSolver`](commands.md#editrigposesolver) gives the solver a new driver list, a new target list, or both. It rebuilds the solver under the same name and settings, and fits the poses the way a pose file load does: ids that are gone drop out, new ids start at the identity. Base poses made with other drivers are listed in `recapture`: capture them again. An edit that would leave the poses unsolvable, make a dependency cycle or take a target another solver corrects is refused and changes nothing.
- Both are scene-only. A rebuild from the template brings the template's solver back, so write the change into the template's `poseSolvers` to keep it.
- A solver made by the mirror of a template pair is a separate solver: editing one does not edit its twin.

## Commands

[`deleteRigPoseSolver`](commands.md#deleterigposesolver), [`editRigPoseSolver`](commands.md#editrigposesolver), [`showRigPoseSolvers`](commands.md#showrigposesolvers), [`hideRigPoseSolvers`](commands.md#hiderigposesolvers), [`setRigPose`](commands.md#setrigpose), [`getRigPoseSolverCandidates`](commands.md#getrigposesolvercandidates), [`removeRigPose`](commands.md#removerigpose), [`renameRigPose`](commands.md#renamerigpose), [`mirrorRigSolverPose`](commands.md#mirrorrigsolverpose), [`saveRigSolverPoses`](commands.md#saverigsolverposes), [`loadRigSolverPoses`](commands.md#loadrigsolverposes), [`getRigPoseSolver`](commands.md#getrigposesolver) and [`createRigPoseSolvers`](commands.md#createrigposesolvers).
