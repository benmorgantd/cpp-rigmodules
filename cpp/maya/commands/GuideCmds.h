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

// cmds.setRigGuideJointFlags("leg_00_L_GDE", joint=1, skin=False)
//   -> the guide's jointFlags afterwards, as JSON text
//   Sets one joint's skin and export where they differ from what its role gives (the joint is the index in the guide), so a
//   limb can skin its ankle and not its knee. With neither flag the joint goes back to its role's default. A guide on the Right
//   that follows a mirrored guide has the Left guide's flags: set them there. Undoable.
class SetRigGuideJointFlagsCmd : public MPxCommand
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

// cmds.setRigGuideDisplaySize(displaySize=7.0)
//   -> the display size the guides have afterwards (with no flag, the size they have now)
//   Resizes every guide's pin spheres and axes and its drawn joint frames, so a rig built in centimetres can read at its scale.
//   A guide made afterwards takes this size. The default is 2. Undoable.
class SetRigGuideDisplaySizeCmd : public MPxCommand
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
	bool fChanged{ false };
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

// cmds.setRigGuideMirror("leg_00_L_GDE", mirror=True)
//   -> the name of the Right guide that follows it
//   mirror=True on a Left guide makes its Right guide, leg_00_R_GDE: a follower with no pins that solves the Left guide's pins
//   mirrored, so it is always the other side of it. It hangs from the same joint, or from the Right guide of the joint's guide
//   when that is mirrored too. The command fails, changing nothing, when the guide is not on the Left, the Right name is taken, or
//   its parent is on the Left and not mirrored.
//   mirror=False on the Left guide or on its Right guide turns the follower into a guide of its own, with the pins it was
//   solving, so the two sides can differ. It returns the Right guide's name too. Typing the mirror attribute off on either
//   runs this on idle. One undo step.
class SetRigGuideMirrorCmd : public MPxCommand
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

// cmds.duplicateRigGuide("arm_00_L_GDE", name="arm_01_L_GDE")
//   -> the names of the guides it made, the copy of the guide first
//   Copies the guide and every guide under it (its children, their markers) under the same joint as the original, so the copy
//   sits on top of it until it is moved. name is the copy's full guide name (<name>_##_<L|R|M>_GDE) and defaults to the lowest free
//   index of the original's. The guides under it take the lowest free index of their own names. A mirrored guide's copy is
//   mirrored, with its own Right guide. A Right guide that follows its Left one can't be copied: copy the Left guide, or turn its
//   mirror off first. One undo step.
class DuplicateRigGuideCmd : public MPxCommand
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

// cmds.renameRigGuide("arm_01_L_GDE", name="armB_00_L_GDE")
//   -> the guide's new name
//   Renames a guide and every node that belongs to it: its pins, sockets, plane, solver and draw node, and its Right guide's nodes
//   when it is mirrored. The guides under it stay under it. name is the full guide name (<name>_##_<L|R|M>_GDE), with the letter of
//   the guide's side. Refuses, changing nothing, for a Right guide that follows its Left one (rename the Left guide), a name that is
//   not in that form, or a name whose nodes exist. One undo step.
class RenameRigGuideCmd : public MPxCommand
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

// cmds.deleteRigGuide("arm_00_L_GDE")
//   -> the names of the guides it deleted
//   Deletes a guide with everything that belongs to it: its pins, sockets, plane, solver and draw node. A mirrored guide's Right
//   guide goes too, and so does every guide that hangs from the joints of either. Deleting a guide's pins in the outliner takes
//   its solver and draw node with them but leaves its Right guide, so use this to delete a mirrored guide. A Right guide that
//   follows its Left one can't be deleted alone: delete the Left guide, or turn its mirror off first. One undo step.
class DeleteRigGuideCmd : public MPxCommand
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
