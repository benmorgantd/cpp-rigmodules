#pragma once

#include "core/GuideFile.h"

#include <maya/MDagModifier.h>
#include <maya/MObject.h>
#include <maya/MObjectArray.h>
#include <maya/MStatus.h>

#include <string>
#include <vector>

struct ValidationReport;

// Scene side of the guides (design/skeleton-guides.md sections 3 and 11): the set root, a guide's pins, joint sockets and
// rigGuide node, and reading them back into a core GuideSet. All of it is for editing scenes. Nothing here reads a template or
// a rig.
//
// A guide in the scene:
//   <name>              the first pin, a rigControlNode. Its DAG children are the other pins and the joint sockets
//   <name>_<pin>        another pin, named by its key in the guide file (pin1, roll, pole). A non-planar chain's joint roll pins
//                       (roll0, roll1, ...) are children of its roll pin, not of the first pin
//   <name>_socket<j>    joint j's socket, a transform driven by the solver. Another guide's first pin is parented under it
//   <name>_plane        a limb's plane frame, under the first pin, driven by the solver. A limb's mid, ball and toeTip pins hang
//                       under it, so they roll with the plane when the pole moves
//   <name>_solver       the rigGuide node
//   <name>_draw         a transform under the set root with the guide's rigDraw shape, <name>_drawShape, fed by the solver
// The first pin hangs under a socket of another guide, or under the set root, and the DAG says which: the file's "parent" is
// read from it.
class GuideScene
{
public:
	static constexpr const char* SetRootName{ "guides_00_M_GDE" };

	// The size the pins' axis shapes are drawn at, in scene units, when a command is given none.
	static constexpr double DefaultDisplaySize{ 2.0 };

	static std::string pinNodeName(const Guide& guide, std::size_t pinIndex);
	static std::string socketNodeName(const std::string& guideName, int joint);
	static std::string solverNodeName(const std::string& guideName);
	// A limb's plane frame, the transform its mid, ball and toeTip pins hang under.
	static std::string planeNodeName(const std::string& guideName);
	// The transform of the guide's rigDraw node. The shape under it is this name and "Shape".
	static std::string drawNodeName(const std::string& guideName);

	// Every rigGuide node of the scene.
	static MStatus findGuideNodes(MObjectArray& oOutNodes);

	// The rigGuide node of the guide with this name, or a null object.
	static MObject findGuideNode(const std::string& guideName);

	// The socket transform of one joint of a guide node, or a null object when the node has no such joint.
	static MObject findSocket(const MObject& oGuideNode, int joint);

	// How many joints a guide node has sockets for: the joints that exist, whatever its jointCount attribute says.
	static int socketCount(const MObject& oGuideNode);

	// The guide node and joint a socket belongs to. False when the transform is not a guide's socket.
	static bool findSocketOwner(const MObject& oSocket, MObject& oOutGuideNode, int& outJoint);

	// A socket named as "<guide>.<joint index>" or "<guide>.end". outIsEnd is true for "end". False, with the reason in
	// outError, when the guide or the joint is not in the scene.
	static bool findSocketByName(const std::string& text, MObject& oOutSocket, bool& outIsEnd, std::string& outError);

	// The size the guides of the scene are drawn at: the pins' spheres and axes and the joint frames. DefaultDisplaySize when the
	// scene has no guide. A guide made after setDisplaySize is made at this size.
	static double displaySize();

	// Resizes every guide's pins and draw to size, as one undoable step on dagMod. False, with the reason in outError, for a
	// size of 0 or less.
	static bool setDisplaySize(double size, MDagModifier& dagMod, std::string& outError);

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

	// While one of these exists the scene code is setting the mirror attribute itself, so the callback that turns a typed edit of it
	// into setRigGuideMirror ignores the change.
	class MirrorEditScope
	{
	public:
		MirrorEditScope();
		~MirrorEditScope();
		MirrorEditScope(const MirrorEditScope&) = delete;
		MirrorEditScope& operator=(const MirrorEditScope&) = delete;
		static bool isActive();
	};

	// Turns a guide's mirror on or off. On, for a Left guide: its Right guide is made as a follower, which has no pins and solves
	// the Left guide's mirrored. Off, for the Left guide or for its Right follower: the follower becomes a guide of its own, with
	// the pins it was solving, so the two sides can differ, and the guides under its joints stay under them. Queues its change
	// on dagMod and runs dagMod.doIt() itself, so one undo takes it back. False, with the reason in outError and nothing changed,
	// when the guide can't mirror: it is not on the Left, the Right name is taken, or its parent is on the Left and not mirrored.
	static bool setMirror(const MObject& oGuideNode, bool isMirrored, MDagModifier& dagMod, std::string& outError);

	// Copies a guide and every guide under it, hanging the copy from the same joint as the original, so it sits on top of it until
	// it is moved. Each copy takes the lowest free index of its name, except the top guide when newName is not empty. A mirrored
	// guide's copy is mirrored and gets its own Right guide. outNames are the new guides in the file's order. Runs dagMod.doIt()
	// itself, so one undo takes it back. False, with the reason in outError and nothing changed, when the guide is a follower
	// (copy its Left guide) or a name is taken.
	static bool duplicateGuide(const MObject& oGuideNode, const std::string& newName, MDagModifier& dagMod, std::vector<std::string>& outNames, std::string& outError);

	// Gives a guide a new name: its pins, sockets, plane, solver and draw nodes, and its Right guide's nodes when it is mirrored,
	// are renamed to match. The guides under it stay under it, because they hang by the DAG. The name is <name>_##_<L|R|M>_GDE
	// with the letter of the guide's side. Runs dagMod.doIt() itself, so one undo takes it back. False, with the reason in
	// outError and nothing changed, when the guide is a follower (rename its Left guide), the name is not valid or one of the
	// nodes it needs exists.
	static bool renameGuide(const MObject& oGuideNode, const std::string& newName, MDagModifier& dagMod, std::string& outError);

	// Deletes a guide: its pins, sockets and plane, its solver and its draw node. A mirrored guide's Right guide goes with it,
	// and so does every guide that hangs from the joints of either, since they would have nothing to hang from. Deleting a guide's
	// pins in the outliner takes its solver and draw node with them but leaves its Right guide; this deletes that too. outNames
	// are the guides deleted. Runs dagMod.doIt() itself, so one undo takes it back. False, with the reason in outError and
	// nothing changed, for a follower (delete its Left guide, or turn its mirror off).
	static bool deleteGuide(const MObject& oGuideNode, MDagModifier& dagMod, std::vector<std::string>& outNames, std::string& outError);

	// Creates the guides of the set. A guide whose parent is not in the set (or has none) hangs under oUnder, a socket in the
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
	// a pin, a first pin that hangs under something that is neither the set root nor a socket (a warning: the guide is read as
	// a root guide). The result is complete only when report has no errors, and is sorted and validated as a file's guides are.
	// A mirrored Left guide's Right guide is not in the set, since it is made from the flag and has no pins of its own. With
	// expandFollowers each one is read as the guide it would be on its own, pins from the mirror of its Left guide's, and the
	// mirror flags are cleared: that is the set a skeleton is built from.
	static MStatus readGuides(GuideSet& outSet, ValidationReport& report, bool expandFollowers = false);

	// Whether the rigGuide node is a Right guide that follows a Left guide: it has no pins, only a root, sockets and a solver.
	static bool isFollower(const MObject& oGuideNode);

	// Whether the guide's first pin is parented under another guide's joint socket, not under the set root. A follower, which has
	// no pins, reports false.
	static bool hangsFromSocket(const MObject& oGuideNode);

	// True, with the reason in outError, when the node is a follower: it has no pins to edit, so a resize is refused.
	static bool refuseFollower(const MObject& oGuideNode, std::string& outError);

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
