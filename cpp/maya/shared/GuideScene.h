#pragma once

#include "core/GuideFile.h"

#include <maya/MDagModifier.h>
#include <maya/MObject.h>
#include <maya/MObjectArray.h>
#include <maya/MStatus.h>

#include <string>

struct ValidationReport;

// Scene side of the guides (design/skeleton-guides.md sections 3 and 11): the set root, a guide's pins, joint anchors and
// rigGuide node, and reading them back into a core GuideSet. All of it is for editing scenes. Nothing here reads a template or
// a rig.
//
// A guide in the scene:
//   <name>              the first pin, a rigControlNode. Its DAG children are the other pins and the joint anchors
//   <name>_<pin>        another pin, named by its key in the guide file (pin1, roll, pole). A non-planar chain's joint roll pins
//                       (roll0, roll1, ...) are children of its roll pin, not of the first pin
//   <name>_anchor<j>    joint j's anchor, a transform driven by the solver. Another guide's first pin is parented under it
//   <name>_solver       the rigGuide node
//   <name>_draw         a transform under the set root with the guide's rigDraw shape, <name>_drawShape, fed by the solver
// The first pin hangs under an anchor of another guide, or under the set root, and the DAG says which: the file's "parent" is
// read from it.
class GuideScene
{
public:
	static constexpr const char* SetRootName{ "guides_00_M_GDE" };

	// The size the pins' axis shapes are drawn at, in scene units, when a command is given none.
	static constexpr double DefaultDisplaySize{ 2.0 };

	static std::string pinNodeName(const Guide& guide, std::size_t pinIndex);
	static std::string anchorNodeName(const std::string& guideName, int joint);
	static std::string solverNodeName(const std::string& guideName);
	// The transform of the guide's rigDraw node. The shape under it is this name and "Shape".
	static std::string drawNodeName(const std::string& guideName);

	// Every rigGuide node of the scene.
	static MStatus findGuideNodes(MObjectArray& oOutNodes);

	// The rigGuide node of the guide with this name, or a null object.
	static MObject findGuideNode(const std::string& guideName);

	// The anchor transform of one joint of a guide node, or a null object when the node has no such joint.
	static MObject findAnchor(const MObject& oGuideNode, int joint);

	// How many joints a guide node has anchors for: the joints that exist, whatever its jointCount attribute says.
	static int anchorCount(const MObject& oGuideNode);

	// The guide node and joint an anchor belongs to. False when the transform is not a guide's anchor.
	static bool findAnchorOwner(const MObject& oAnchor, MObject& oOutGuideNode, int& outJoint);

	// An anchor named as "<guide>.<joint index>" or "<guide>.end". outIsEnd is true for "end". False, with the reason in
	// outError, when the guide or the joint is not in the scene.
	static bool findAnchorByName(const std::string& text, MObject& oOutAnchor, bool& outIsEnd, std::string& outError);

	// The segment lengths that put jointCount joints evenly over a curve chain's curve as the pins are now, in the file's units.
	// Empty when the node is not a curve chain.
	static std::vector<double> evenSegmentLengths(const MObject& oGuideNode, int jointCount);

	// The step between a new chain's default pins, and when a chain grows from one joint, the step to its new pin, in the
	// first pin's units.
	static constexpr double DefaultPinSpacing{ 5.0 };

	// Changing a chain's size. Each queues its whole change on dagMod and runs dagMod.doIt() itself, so one undo takes it back.
	// A guide hanging from a joint that moves goes with it, and one that hangs from a removed joint goes to the chain's new
	// last joint (design/skeleton-guides.md, section 7). False, with the reason in outError and nothing changed, when the node
	// is not a chain or the request is out of range.
	//   setJointCount: a pins chain adds pins at the end, each one more step along the last segment, or removes pins from the
	//   end. A curve chain keeps its shape pins and spreads the joints evenly over the curve again.
	//   insertPin: a pins chain splits the segment after joint `index` at its middle (the joints after it move up one). A
	//   curve chain does the same to the segment between shape pins `index` and `index + 1`, with a straight midpoint.
	//   removePin: removes joint (or shape pin) `index`, never the first.
	static bool setJointCount(const MObject& oGuideNode, int jointCount, MDagModifier& dagMod, std::string& outError);
	static bool insertPin(const MObject& oGuideNode, int index, MDagModifier& dagMod, std::string& outError);
	static bool removePin(const MObject& oGuideNode, int index, MDagModifier& dagMod, std::string& outError);

	// Creates the guides of the set. A guide whose parent is not in the set (or has none) hangs under oUnder, an anchor in the
	// scene, or under the set root when oUnder is null. A new set root takes the set's scale, an existing one keeps its own.
	// oOutFirstPins follows set.guides. Runs dagMod.doIt() itself. Fails, with everything undone, when the set is invalid or
	// a node in the current namespace already has a name a guide needs: every problem goes into report.
	static MStatus createGuides(
		const GuideSet& set,
		const MObject& oUnder,
		bool isUnderEnd,
		double displaySize,
		MDagModifier& dagMod,
		MObjectArray& oOutFirstPins,
		ValidationReport& report
	);

	// Every guide of the scene as a GuideSet, with the set root's scale. Every problem goes into report: a guide without
	// a pin, a first pin that hangs under something that is neither the set root nor an anchor (a warning: the guide is read as
	// a root guide). The result is complete only when report has no errors, and is sorted and validated as a file's guides are.
	static MStatus readGuides(GuideSet& outSet, ValidationReport& report);

	// Sets what a guide's first pin being dragged to another joint leaves stale, from where the pins really hang: each joint's
	// jointHasChild (a guide that makes joints hangs under it, so it is not a leaf), and each guide's parentIsEnd (kept only
	// while the guide still hangs from its parent's last joint). readGuides runs it first, so saving and building see the
	// scene as it is. The values are derived from the DAG, so they are set outside the undo queue and set again after an undo.
	static void refreshParentFlags();

	// Runs refreshParentFlags on idle after any guide's first pin is given a new parent, so the leaf rule follows a drag in the
	// outliner. Started when the plugin loads and stopped when it unloads.
	static void startParentWatch();
	static void stopParentWatch();
};
