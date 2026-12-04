#pragma once

#include "maya/shared/Utilities.h"

#include <maya/MArgList.h>
#include <maya/MDagModifier.h>
#include <maya/MDGModifier.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MSyntax.h>

// Skeleton guides (design/skeleton-guides.md): placement rigs in an editing scene that lay out a skeleton. The commands only
// parse flags and delegate to GuideScene, GuideFile and GuideSolve.

// cmds.createRigGuide(kind="chain", name="tail", side="Center", jointCount=8, parent="spine_00_M_GDE.end", planar=False)
//   -> the guide's first pin
//   Makes one guide with a default layout (pins 5 units apart along its X, a leg or arm 10 long), named
//   <name>_00_<L|R|M>_GDE, under the guide joint parent names ("<guide>.<joint index>" or "<guide>.end") or under the set's
//   root, which is made when the scene has none. kind is point, chain, limb, aim or marker. A chain needs jointCount, a limb
//   needs jointNames (three, or five with footJoints=True), an aim needs three (the aim, target and up joints), a marker needs
//   a parent. A chain with placement="curve" rides a
//   curve through shapeCount pins (default 3): its joints spread over the whole curve with stretch=True (spacing "even" or
//   "ends"), and otherwise keep the segment lengths the default layout gives (see fitRigGuideLengths). endOrient is "plane" or "pin", export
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

// cmds.fitRigGuideLengths("tail_00_M_GDE")
//   -> the segment lengths it stored, one per segment
//   Stores the lengths that spread a curve chain's joints evenly over its curve as the pins are now, so turning stretch off
//   keeps the joints where they are. Fails on a guide that is not a curve chain. Undoable.
class FitRigGuideLengthsCmd : public MPxCommand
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
	MDGModifier fDgMod;
};

// Changing a chain's size. Each takes the guide's name and returns the chain's joint count afterwards. A guide that hangs
// from a joint that moves goes with it, and one that hangs from a removed joint goes to the new last joint. Undoable in one step.
class RigGuideResizeCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

protected:
	virtual const char* commandName() const = 0;
	// The long name of the flag that carries the number.
	virtual const char* valueFlag() const = 0;
	virtual bool resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const = 0;
	// True when the request would change nothing, so the command leaves no undo step.
	virtual bool isNoop(const MObject& oGuideNode, int value) const;

private:
	MDagModifier fDagMod;
	bool fIsNoop = false;
};

// cmds.setRigGuideJointCount("tail_00_L_GDE", jointCount=6)
//   A pins chain adds pins at the end, each one more step along the last segment, or removes pins from the end. A curve chain
//   keeps its shape pins and spreads the joints evenly over the curve again, so the stored segment lengths change.
//   Typing a new value into a chain's jointCount attribute runs this command on idle, as one undo step that also puts the
//   typed value back first.
class SetRigGuideJointCountCmd : public RigGuideResizeCmd
{
public:
	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

protected:
	const char* commandName() const override;
	const char* valueFlag() const override;
	bool isNoop(const MObject& oGuideNode, int value) const override;
	bool resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const override;
};

// cmds.insertRigGuidePin("tail_00_L_GDE", index=2)
//   A pins chain splits the segment after joint 2 at its middle: a new joint 3, and the joints after it move up one. A curve
//   chain adds a shape pin between shape pins 2 and 3, at the middle of the straight line between them.
class InsertRigGuidePinCmd : public RigGuideResizeCmd
{
public:
	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

protected:
	const char* commandName() const override;
	const char* valueFlag() const override;
	bool resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const override;
};

// cmds.removeRigGuidePin("tail_00_L_GDE", index=2)
//   Removes joint 2 of a pins chain, or shape pin 2 of a curve chain. Never the first, which is the guide.
class RemoveRigGuidePinCmd : public RigGuideResizeCmd
{
public:
	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

protected:
	const char* commandName() const override;
	const char* valueFlag() const override;
	bool resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const override;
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

// cmds.createRigSkeletonFromGuides("guides_00_M_GDE", namespace="skel", removeUnguided=False, query=False)
//   -> the joints the guides make, in guide order, or with query=True one JSON text
//   {"created": [...], "moved": [...], "changed": [...], "unguided": [...]} of joint names: what a create would do to the joints
//   already in the namespace, changing nothing.
//   Makes the joints the guides preview, named (<name>_00 to <name>_<n-1> for a chain, the jointNames of a limb), marked,
//   parented and at rest. It updates in place: a joint of the namespace with a name the guides make is kept, the same node, and
//   only its rest, markup and parent change. A joint no guide makes stays, with what hangs under it, unless removeUnguided is
//   True. The optional object is the set's root and may be left out. Fails, and changes nothing, when two guides would make one
//   (side, usage) or a joint of the namespace already has one a guide needs. namespace defaults to the current one. Undoable
//   except with query=True.
class CreateRigSkeletonFromGuidesCmd : public MPxCommand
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
	MString fNamespace;   // without colons at its ends, "" for the root
	bool fIsQuery = false;
	CreatedNamespaces fCreatedNamespaces;
};

// cmds.createRigMarkersFromGuides("guides_00_M_GDE", namespace="skel", removeUnguided=False, query=False, displaySize=2.0)
//   -> the marker locators the guides make, in guide order, or with query=True the JSON report of createRigSkeletonFromGuides
//   with an empty "changed".
//   Makes the marker guides' locators, marked, on the joints of the namespace: the skeleton is made first, so a marker whose
//   joint is missing fails, and nothing is changed. It updates in place by name, as the skeleton does: a locator that exists is
//   moved and re-marked, and one no marker guide makes stays unless removeUnguided is True. Undoable except with query=True.
class CreateRigMarkersFromGuidesCmd : public MPxCommand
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
	MString fNamespace;
	bool fIsQuery = false;
	CreatedNamespaces fCreatedNamespaces;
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
