#pragma once

#include "core/Constants.h"
#include "core/ControlChannels.h"
#include "core/RigJsonStructs.h"
#include "maya/shared/RigModule.h"

#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDataBlock.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPxNode.h>
#include <maya/MString.h>
#include <maya/MTypeId.h>

// One driver of a constraint: an entry of a module's driver catalog (a control), or one of its sockets.
struct ConstraintDriverInfo
{
	MObject oModule;                 // the module that owns the entry or the socket
	unsigned int socketIndex = 0;    // logical index into driverWorld (a catalog entry) or into the module's socket array
	bool fromCatalog = false;        // true: socketIndex is a catalog entry's, and its world is driverWorld[socketIndex]
	MMatrix mRestWorld;              // the driver's world matrix at rest
	std::string label;               // the driver's name: shown to the animator, and names its weight channel
	double weight = 0.0;             // 0..1, its weight when the constraint is made
};

// Everything needed to build one constraint. Filled from build results (template path) or the scene (command path).
struct ConstraintBuildArgs
{
	std::string name;
	int type = 0;                    // index into ConstraintTypes::All
	MObject oControl;                // rig control that hosts the weight channels
	MObject oModule;                 // module that owns the control
	unsigned int plugIndex = 0;      // child plug (and control) index on that module
	std::vector<ConstraintDriverInfo> drivers;
	MObject oRigRoot;                // may be null
};

// The blend of a constraint's drivers, built from plain matrices so compute(), the weight switch and the inverse solve use the
// same one. Each driver's weight is a share of the control's motion: the share the weights leave under 1 goes to the control's
// natural parent, and weights that add up to more than 1 are scaled to add up to 1. Every driver's result is the type's full
// result, and the results are blended as world matrices (rotation slerps, translation lerps), so a pivot moves on a straight
// line. Give the constructor the sum of every weight, then add each driver with a weight above 0 in order.
class ConstraintBlend
{
public:
	ConstraintBlend(int type, const MMatrix& mChildRest, const MMatrix& mParentDelta, double weightSum);

	// mDriverDelta is the driver's motion since rest (rest^-1 * world, identity at rest).
	void add(const MMatrix& mDriverDelta, double weight);

	// The delta the module receives: the parent's own motion while no driver has weight.
	MMatrix result() const;

private:
	int mType;
	MMatrix mChildRest;
	MMatrix mParentDelta;
	double mScale = 1.0;       // 1 over the weight sum when it is above 1
	double mBlendedWeight = 0.0;
	MMatrix mWorld;            // the blend so far, a world matrix
	MMatrix mFirstDelta;       // the only result so far, returned as it is so a single full-weight driver costs no blend
	unsigned int mCount = 0;   // results in the blend, the parent's share counting as one
	bool mHasDriver = false;
};

// What lies downstream of some plugs, found by Maya's own graph through attributeAffects. A socket that does not depend on the
// plug is not in it, so a loop made after the build is found too, which a module-level rule can't see. A node and the name of one of
// its attributes is the unit, so a socket array's elements are one: a module's outputs in one array all read the same inputs.
// Reads the scene and changes nothing.
class DownstreamPlugs
{
public:
	// Adds everything downstream of pStart, and the plug itself.
	void add(const MPlug& pStart);

	bool contains(const MPlug& plug) const;

private:
	std::set<std::pair<unsigned int, std::string>> fKeys;
};

// A weighted constraint for one child plug. Outputs the motion the module reads as a child plug delta: each driver's motion
// since rest, taken through the constraint's type (Parent passes it on whole; Orient, Point, Swing and Twist take only the
// driver's rotation, translation, translation and rotation without its twist about X, or translation and its twist about X on the
// parent's swing, and the rest from the plug's parentStructure parent), blended by the drivers' weights with the natural
// parent taking what they leave under 1 (ConstraintBlend).
// Every driver's delta is identity at rest, so every weighting gives the rest pose. Nothing is stored per
// switch: matching changes the control's own values instead (see matchToWeights).
// One node per child plug. Attribute naming follows the module nodes (aMyAttr).
class RigConstraintNode : public MPxNode
{
public:
	RigConstraintNode();
	virtual ~RigConstraintNode() override;

	MStatus compute(const MPlug& plug, MDataBlock& data) override;
	// Keeps no state between evaluations, so it may run beside any other node (see RigModuleNodeBase::schedulingType).
	SchedulingType schedulingType() const override
	{
		return kParallel;
	}

	static void* creator();
	static MStatus initialize();

public:
	static MTypeId id;

	static MObject aDrivers;           // compound array
	static MObject aDriverMatrix;      //   live world matrix of the driver socket
	static MObject aDriverRest;        //   socket world matrix at rest
	static MObject aDriverLabel;       //   the driver's name
	static MObject aDriverWeight;      //   double 0..1. Driven by the control's space_<label> channel when there are two or more drivers
	static MObject aConstraintType;    // enum, ConstraintTypes::All
	static MObject aParentMatrix;     // live world matrix of the plug's parentStructure socket
	static MObject aParentRest;        // that socket's world matrix at rest
	static MObject aChildRest;         // rest world matrix of the constrained control
	static MObject aOutParentMatrix;   // delta for module.childPlugs[k].parentMatrix
	static MObject aRigRoot;           // message

public:
	// What one driver makes of the control's motion at full weight, from plain matrices: the child's rest, the motion of its
	// parentStructure parent and the motion of the driver (each rest^-1 * world, identity at rest). ConstraintBlend calls
	// it for each driver, so compute() and the inverse solve's sweep can't drift.
	static MMatrix computeDelta(
		int type,
		const MMatrix& mChildRest,
		const MMatrix& mParentDelta,
		const MMatrix& mDriverDelta);

	// An unqualified module name resolves in rigNamespace (the constrained control's namespace), the same ids templates use.
	// A driver id, "module.name": a catalog entry of the module or one of its sockets. An empty label takes the id.
	static MStatus resolveDriver(const std::string& driverId, const MString& rigNamespace, ConstraintDriverInfo& outDriver);

	// The plug that holds the driver's live world matrix: the module's driverWorld element, or its socket.
	static MPlug getDriverMatrixPlug(const ConstraintDriverInfo& driver);

	// Two-stage build. Runs dagMod.doIt() twice, so it must run after the controls exist in the scene.
	static MStatus createConstraint(const ConstraintBuildArgs& args, MDagModifier& dagMod, MObject& oOutConstraint);

	// Template path. Resolves names through the build results of the earlier passes. A "parent:module.socket"
	// driver resolves in parentNamespace, the rig this one is attached to.
	static MStatus buildFromTemplate(
		const std::vector<RigConstraintData>& constraints,
		const std::unordered_map<std::string, RigModuleBuildResult>& rigModuleMap,
		const MString& parentNamespace,
		const MObject& oRigRoot,
		MDagModifier& dagMod);

	// The constraint on a rig control's child plug, if it has one. False for a control with none. Read only.
	static bool findControlConstraint(const MObject& oControl, MObject& oOutConstraint);

	// The control a constraint is on, found through the child plug its output feeds. False if it feeds none.
	static bool findConstraintControl(const MObject& oConstraint, MObject& oOutControl);

	// The space switch of a rig control: its constraint, the drivers' labels and their weights. Returns false for a control
	// whose constraint has fewer than two drivers: a single driver's weight is rig-builder data, not a switch. Read only.
	// pOutConstraint, when given, receives the constraint node.
	static bool getControlSpace(const MObject& oControl, ControlSpace& outSpace, MObject* pOutConstraint = nullptr);

	// Sets the drivers' weights (one per driver, in order, each 0 to 1) without a jump: sets the control's translate, rotate and
	// scale so it keeps its world matrix under the new blend, then writes the weights (the control's weight channels, or the node's
	// own value for a single driver). Sets no keys.
	static MStatus matchToWeights(const MObject& oConstraint, const std::vector<double>& weights, MDagModifier& dagMod);

	// Appends a driver (resolved, with its label and its weight) to an existing constraint, so a rig can be extended after the build. The
	// control keeps its world matrix. Going from one driver to two moves the first driver's weight from the node to a keyable channel
	// on the control, and every driver after that gets a channel of its own. No existing channel changes. Runs dagMod.doIt() more than once.
	static MStatus addDriver(const MObject& oConstraint, const ConstraintDriverInfo& driver, MDagModifier& dagMod);

	// Removes the last driver, and only the last, so no other driver's index or channel changes. The control keeps its world matrix.
	// Going from two drivers to one deletes the weight channels and puts the weight back on the node. A constraint keeps at least one
	// driver. Any keys on a deleted channel stay in the scene as an animCurve with nothing to drive.
	static MStatus removeLastDriver(const MObject& oConstraint, MDagModifier& dagMod);

	// Whether the driver's matrix would loop back into the child plug it is meant to drive: its value already depends on what the
	// constraint feeds. Asks Maya's own graph what lies downstream of the plug's parentMatrix (through attributeAffects, so a socket
	// that does not depend on the plug is no loop), so a loop made after the build is found too, which a module-level rule can't see.
	// Reads the scene and changes nothing. Reports why in outReason when it is a loop.
	static bool wouldLoop(const ConstraintDriverInfo& driver, const MPlug& pChildPlugParentMatrix, std::string& outReason);

	// The drivers a control may be given: every socket of the control's rig, and every control, that does not depend on what the
	// control's constraint feeds and is not on its own module. A socket that has two names is listed under each. Sockets of a parent
	// rig are not listed (a template can still name one). Read only.
	static MStatus getCandidates(const MObject& oControl, std::vector<ConstraintCandidate>& outCandidates);

	// The candidates once the downstream set is known: every socket and control of the control's rig that is not in it and not on oModule.
	// ownControls: how many of the control's own module's catalog entries are candidates too (the controls before a control that takes drivers
	// of its own, which its module reads from its own solve). 0 for a control on a child plug.
	static MStatus listCandidates(const MObject& oControl, const MObject& oModule, const DownstreamPlugs& downstream, unsigned int ownControls,
		std::vector<ConstraintCandidate>& outCandidates);

	// What a constraint holds, for getRigConstraints. Read only.
	static void getReport(const MObject& oConstraint, ConstraintReport& outReport);

	// Every constraint of a rig, in the order they were made.
	static void getRigConstraints(const MObject& oRigRoot, std::vector<ConstraintReport>& outReports);
};
