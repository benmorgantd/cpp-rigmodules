#pragma once

#include <maya/MArgList.h>
#include <maya/MDagModifier.h>
#include <maya/MPxCommand.h>
#include <maya/MSyntax.h>

// Nodes are always passed by name. The selection is never used.
// cmds.createRigConstraint("rigControl", driver=["module.socket", "otherControl", ...], label=["Space", ...], weight=[0.2, ...], name="n", type="Orient")
//   -> the constraint node name. label and weight are each given once per driver or not at all. Default name: <control>_CON.
//   A driver is a module's socket ("module.socket") or a control (its name, with no dot): a control's transform drives it.
//   weight is each driver's share, 0 to 1 and not required to add up to 1: the control's own parent takes what is left, and
//   weights over 1 in total are scaled to 1. Not given: the first driver is 1 and the rest 0. With two or more drivers each
//   weight is a keyable channel on the control, space_<label>; with one it stays on the node.
//   type is Parent (the default), Orient, Point, Swing or Twist.
//   Driver modules and an unqualified name resolve in the control's namespace.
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
