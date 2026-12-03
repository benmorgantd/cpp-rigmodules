#pragma once

#include <maya/MArgList.h>
#include <maya/MDagModifier.h>
#include <maya/MObject.h>
#include <maya/MPxCommand.h>
#include <maya/MSyntax.h>

// Nodes are always passed by name. The selection is never used.
// cmds.createRigConstraint("rigControl", driver=["module.name", "otherModule.spine_00_M", ...], label=["Space", ...], weight=[0.2, ...], name="n", type="Orient")
//   -> the constraint node name. label and weight are each given once per driver or not at all. Default name: <control>_CON.
//   A driver is "module.name": an entry of the module's driver catalog (a control, named like the control without its type, "spine_00_M")
//   or one of the module's sockets ("layout_00_M_MOD.end"). getRigConstraintCandidates lists them.
//   weight is each driver's share, 0 to 1 and not required to add up to 1: the control's own parent takes what is left, and
//   weights over 1 in total are scaled to 1. Not given: the first driver is 1 and the rest 0. With two or more drivers each
//   weight is a keyable channel on the control, space_<label>; with one it stays on the node.
//   type is Parent (the default), Orient, Point, Swing or Twist.
//   Driver modules and an unqualified name resolve in the control's namespace.
//   A control with no child plug of its own (a mid-chain FkChain control, or any FkHierarchy control but the root) takes the drivers on
//   its module instead. That has no constraint node: the result, and the "constraint" of getRigConstraints, is the control's name, and
//   -name does not apply. Such a control may follow an earlier control of its own module, not a later one.
class CreateRigConstraintCmd : public MPxCommand
{
public:
	CreateRigConstraintCmd();
	virtual ~CreateRigConstraintCmd() override;

	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MDagModifier fDagMod;
	MObject fSlotModule;                  // a slot target: the module that got the driver elements, which undo empties
	unsigned int fFirstElement = 0;
	unsigned int fElementCount = 0;
};

// cmds.addRigConstraintDriver("rigControl", driver="module.name", label="Chest", weight=0.0)
//   Appends a driver to the control's constraint, on a rig that is already built, and returns the constraint node. label defaults
//   to the driver's name and weight to 0, so adding changes nothing until the weight is raised. The control keeps its world matrix.
//   Going from one driver to two makes the weights keyable channels, space_<label>, on the control. Existing channels do not change.
class AddConstraintDriverCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MDagModifier fDagMod;
	MObject fConstraint;                  // the constraint that got the driver, or for a control with no child plug the module that did
	unsigned int fDriverIndex = 0;        // the new driver's index, which undo removes
	bool fIsSlot = false;
};

// cmds.removeRigConstraintDriver("rigControl")
//   Removes the control's last driver, and only the last, so the others keep their order and their channels. A constraint keeps at
//   least one driver. The control keeps its world matrix. With two drivers the weight channels go and the weight is on the node.
class RemoveConstraintDriverCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MDagModifier fDagMod;
};

// cmds.getRigConstraintCandidates("rigControl")
//   -> JSON {"candidates": [{"id"}]}: the drivers the control may be given, as the ids createRigConstraint and addRigConstraintDriver
//   take, "module.name". A driver is left out when it is on the control's own module or already depends on what the control's
//   constraint feeds, since it would make a dependency cycle. A socket with two names is listed under each, and a module's catalog
//   entries after its sockets. Sockets of a parent rig are not listed.
class GetRigConstraintCandidatesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
	bool isUndoable() const override;
};

// cmds.getRigConstraints("rigRoot")
//   -> JSON {"constraints": [{"constraint", "control", "type", "drivers": [{"label", "source", "weight"}]}]}: every constraint
//   of the rig, each driver with its source id ("module.name") and weight.
class GetRigConstraintsCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
	bool isUndoable() const override;
};

// cmds.setRigConstraintWeights("constraintNode", weight=[0.0, 1.0])
//   One weight per driver, in order, each 0 to 1. The control keeps its world matrix: its values change to hold it. Sets no keys.
class SetConstraintWeightsCmd : public MPxCommand
{
public:
	SetConstraintWeightsCmd();
	virtual ~SetConstraintWeightsCmd() override;

	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MDagModifier fDagMod;
};
