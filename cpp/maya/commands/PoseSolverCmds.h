#pragma once

#include <maya/MArgList.h>
#include <maya/MDagModifier.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MSyntax.h>

// The pose solver's commands (design/rbf-and-remap.md section 8). The logic is maya/shared/PoseSolverScene and core/PoseSet: these
// parse flags and delegate. A solver is named by its rigPoseSolver node. Every edit writes the solver's pose data through one modifier,
// so it undoes. The pose file is `*.rigposes.json`, version 1. A float driver's value is the channel's stored value (radians for an
// angle), the number the solver reads.

// The undo and redo every command that edits the scene shares: the subclass's doIt queues into fDagMod and runs it.
class PoseSolverEditCmd : public MPxCommand
{
public:
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

protected:
	MDagModifier fDagMod;
};

// cmds.setRigPose("shoulder_00_L_CON", pose="raise90")
//   -> the pose's name. Adds a pose with no location: its weight is 0 and its fixups are the identity, so the rig builds with it
//   before anyone authors it. Fails when the name is taken.
// cmds.setRigPose("shoulder_00_L_CON", pose="raise90", capture=True, fixups=json.dumps({"deltoid_00_L_MOD.start": {"translate": [0, 0.4, 0]}}))
//   -> the pose's name. Captures the live drivers as the pose's location, and `fixups` (target id to translate, rotate in degrees and
//   scale; a target left out is the identity) as what the rig should do here. The stored fixup is the residual that makes the solver
//   output that value, so a pose that other poses already move is not counted twice. Fails where the live weight of the pose is under
//   0.001 (the drivers are not on it), or the poses cannot be solved (two in one place, one on the rest). Without `fixups` only the
//   location is captured and the pose keeps its fixups. An existing pose is captured again the same way.
// cmds.setRigPose("shoulder_00_L_CON", pose="raiseForward", capture=True, combo=["raise90", "forward90"], fixups=...)
//   -> a combo of 2 to 4 base poses: no location, its weight is the product of its parents', its fixup a residual on top of theirs.
//   `controlPose` (JSON text, control name to channel values) is stored as the pose's snapshot for tooling.
// cmds.setRigPose("shoulder_00_L_CON", pose="raise90", capture=True, fromControls=True)
//   -> the pose's name. The fixups come from the targets' own controls: pose a target's control with its channels, and the fixup is that
//   offset on top of the live one, as a ghost's would be. Each moved control then goes back to rest in the same undo step, so the offset is
//   not counted twice. A target with neither a moved control nor a ghost keeps its fixup. Fails when a target's ghost and control are
//   both moved, or a moved control has a locked, keyed or driven translate, rotate or scale off its rest. Needs `capture`, not `fixups`.
// With `capture` and no `fixups`, the ghosts of showRigPoseSolvers give the fixups: each target with a ghost is posed where its ghost is
//   (the live fixup moved by the ghost's transform), and the ghosts go back to no offset. A solver with no ghosts captures the location
//   only. Without `controlPose`, a capture stores the channels of the controls the drivers belong to as the pose's `controlPose`, so a
//   tool can return the rig to the pose.
class SetRigPoseCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.removeRigPose("shoulder_00_L_CON", pose="raise90")
//   Removes the pose. Fails while a combo names it as a parent.
class RemoveRigPoseCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.renameRigPose("shoulder_00_L_CON", pose="raise90", name="armUp")
//   Renames the pose, and the parent entries of the combos that name it. A pose name is public API: saved pose files use it.
class RenameRigPoseCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.mirrorRigSolverPose("shoulder_00_L_CON", pose="raise90", toSolver="shoulder_00_R_CON")
//   Copies the pose onto the other side's solver, reflected across X (translation X and rotation Y and Z change sign, and a
//   mirrorNegate float driver changes sign). The two solvers' drivers and targets pair by position. A combo needs its parents
//   on the other solver already. The other solver's pose of that name is replaced.
class MirrorRigSolverPoseCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.saveRigSolverPoses("shoulder_00_L_CON", file="C:/assets/hero/poses/shoulder.rigposes.json")
//   Writes the solver's poses as a version 1 pose file, stamped with a hash of its driver and target ids. Not undoable.
class SaveRigSolverPosesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.loadRigSolverPoses("shoulder_00_L_CON", file="C:/assets/hero/poses/shoulder.rigposes.json")
//   -> "ok", or "idMismatch" when the file was made for other driver and target lists: poses for ids the solver lacks are dropped with
//   a warning and new ids sit at the identity. A mismatch is a status, not an error. Replaces the solver's poses. Fails for a bad file,
//   or poses that cannot be solved. Undoable.
class LoadRigSolverPosesCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.getRigPoseSolver("shoulder_00_L_CON")
//   -> JSON text: {"name", "mode", "drivers": [ids], "targets": [ids], "status": "" or why the solve is not running,
//   "weights": {pose name: live weight}, "poses": the pose file's object}. Not undoable.
class GetRigPoseSolverCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.getRigPoseSolverCandidates(namespace="skel", driver=["spine_00_M_MOD.end"], target=["deltoid_00_L_MOD.start"])
//   -> JSON text: {"targets": [{"id", "control", "solver", "loopsWith"}], "drivers": [ids]}. `targets` is every child plug of the
//   namespace's modules that a pose solver can correct: it has a control and a parent feeding it. "solver" names the one that corrects it
//   already ("" for none). "loopsWith" lists the `driver` ids that already depend on the plug, which a fixup there would make a
//   dependency cycle through. `drivers` appears only when `target` is given: the matrix driver ids ("module.name") that depend on none of
//   those targets' plugs and are on none of their modules, as getRigConstraintCandidates lists them for one control. Not undoable.
//   `space` ids count as drivers in "loopsWith" (the solver reads a space matrix like a driver), `solver` names a solver being edited so
//   its own targets are not "taken", `mode` is "matrix" or "float" for how `driver` is read. Each target has a "reason" in words, and
//   with `target` the result adds "blockedDrivers": [{"id", "target", "reason"}] for the drivers left out of `drivers`.
class GetRigPoseSolverCandidatesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.showRigPoseSolvers(namespace="skel")
//   -> the names of the nodes it shows. The temporary authoring display of every pose solver in the namespace (the current one when
//   left out), not part of the rig: a ghost per fixup target and a rigDraw per solver that draws its poses. A ghost follows its
//   target's frame as it is now, orange: move it to say what the fixup should be, then `setRigPose(capture=True)` reads it (and puts it
//   back). The draw has a frame per pose and driver, labelled, dimmed by the pose's live weight. A ghost that is already there stays
//   where it is and the draws are made again, so run this after editing poses to refresh them. Undoable.
class ShowRigPoseSolversCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MString fNamespace;   // without colons at its ends, "" for the root
};

// cmds.hideRigPoseSolvers(namespace="skel")
//   -> the names of the nodes it deleted: every ghost and draw of the namespace, and the utility nodes behind them. Undoable.
class HideRigPoseSolversCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.createRigPoseSolvers(solvers=json.dumps([...]), namespace="skel", templateFile="C:/assets/hero/rigs/body/template.json")
//   -> the names of the solver nodes it made. `solvers` is a template's `poseSolvers` list, with the same keys and checks, built on the
//   modules and controls that exist in the namespace, with or without a rig. A relative `poseFile` is read against templateFile the way a
//   build reads it. Entries are not mirrored: list both sides. Undoable.
class CreateRigPoseSolversCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MString fNamespace;   // without colons at its ends, "" for the root
};
