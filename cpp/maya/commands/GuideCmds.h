#pragma once

#include "maya/shared/Utilities.h"

#include <maya/MArgList.h>
#include <maya/MDagModifier.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MSyntax.h>

// Skeleton guides (design/skeleton-guides.md): placement rigs in an editing scene that lay out a skeleton. The commands only
// parse flags and delegate to GuideScene, GuideFile and GuideSolve.

// cmds.createRigGuide(kind="chain", name="tail", side="Center", jointCount=8, parent="spine_00_M_GDE.end", planar=False)
//   -> the guide's first pin
//   Makes one guide with a default layout (pins 5 units apart along its X, a leg or arm 10 long), named
//   <name>_00_<L|R|M>_GDE, under the guide joint parent names ("<guide>.<joint index>" or "<guide>.end") or under the set's
//   root, which is made when the scene has none. kind is point, chain, limb or marker. A chain needs jointCount, a limb
//   needs jointNames (three, or five with footJoints=True), a marker needs a parent. endOrient is "plane" or "pin", export
//   defaults to True (False for a marker), skin and mirror to True and False. Undoable.
class CreateRigGuideCmd : public MPxCommand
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

// cmds.saveRigGuides(file="C:/assets/hero/skeletons/body/guides.json")
//   -> how many guides it wrote
//   Writes every guide of the scene: its settings, its parent and its pins' matrices (the first relative to the joint it hangs
//   from, the others to the first pin). Not undoable: it changes no scene data.
class SaveRigGuidesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.loadRigGuides(file="finger", guides=["finger_00_L_GDE"], parent="hand_00_L_GDE.end", displaySize=2.0)
//   -> the first pin of each guide it created, in the file's order
//   Creates the guides of a file. A file given as a bare name is a preset, looked up as <name>.json in the folder the
//   RIGMODULES_GUIDES environment variable names (content/guides/ in this repo, put on it by RigModules.mod); anything with a
//   folder or an extension is a path. guides picks which guides to load, so any asset's file is a preset source: a guide
//   whose parent is not among them hangs from `parent`, a guide joint of the scene, or from the set's root. Fails and creates
//   nothing when the file is invalid or a node already has a name a guide needs. Undoable.
class LoadRigGuidesCmd : public MPxCommand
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

// cmds.getRigGuides()
//   -> one JSON text per guide of the scene, sorted by name
//   {"name", "node" (its rigGuide node), "kind", "side", "jointCount", "parent" (null or [guide, joint index or "end"]),
//    "warnings" (what the solve found awkward: a pin off its plane, a straight limb, a Center pin off X = 0)}.
class GetRigGuidesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.getRigJointPlanarity("skel:thigh_00_L_JNT", "skel:shin_00_L_JNT")
//   -> two numbers per joint, in the order given: the X and Y angles in degrees of its rest rotation relative to its parent.
//   Both are zero for a joint that bends on Z only, so this finds the joints of any skeleton, guided or not, that break the
//   planar rule. Reads the joint's local matrix as it is now, so the joints should be at rest.
class GetRigJointPlanarityCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};
