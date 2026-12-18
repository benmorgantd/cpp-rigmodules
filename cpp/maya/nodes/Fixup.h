#pragma once

#include "core/Constants.h"

#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDataBlock.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPxNode.h>
#include <maya/MTypeId.h>

// Everything needed to build one fixup.
struct FixupBuildArgs
{
	std::string name;
	MObject oModule;                 // module that owns the target child plug
	unsigned int plugIndex = 0;      // child plug (and control) index on that module
	MObject oControl;                // the corrected control, for its rest world
	MPlug pFixupMatrix;              // the pose solver's fixupMatrices element for this target
	std::vector<MPlug> driverPlugs;  // what the solver's drivers read: none may depend on this plug's feed (a loop)
	MObject oRigRoot;                // may be null
};

// A fixup on one child plug (design/rbf-and-remap.md). Sits on the plug's parentMatrix feed like a constraint,
// after the constraint: it reads the plug's delta (parentMatrix against parentRest, or a constraint's
// output with an identity rest) and the pose solver's matrix for this target, and outputs a new delta that moves the control by the
// matrix in its own frame. The matrix is the identity when no pose has weight, so the delta passes through. It does not own the
// transform and has no state. Not invertible (the solver's weights depend on the drivers through a solve), so RigInverse runs it
// forward.
class RigFixupNode : public MPxNode
{
public:
	RigFixupNode();
	virtual ~RigFixupNode() override;

	MStatus compute(const MPlug& plug, MDataBlock& data) override;
	// Keeps no state between evaluations, so it may run beside any other node (see RigModuleNodeBase::schedulingType).
	SchedulingType schedulingType() const override
	{
		return kParallel;
	}

	static void* creator();
	static MStatus initialize();

	// The pure part of compute, so the inverse runs the same thing. mFixup is the solver's matrix, in the control's own frame at
	// its would-be place; mChildRest is the control's rest world and mParentDelta what feeds the plug. A delta maps world points
	// (world = rest * delta), so the new delta is rest^-1 * fixup * rest * delta. The fixup's translation is scaled by the parent's
	// uniform scale factor, so a scaled layout scales its fixups; the rotation and the shear are left alone.
	static MMatrix computeDelta(const MMatrix& mFixup, const MMatrix& mChildRest, const MMatrix& mParentDelta);

	// Makes the node, wires it onto the target plug after whatever feeds it, and connects it to the rig root. The node is named
	// args.name. Fails when a driver of the solver already depends on the plug (a dependency cycle).
	static MStatus createFixup(const FixupBuildArgs& args, MDagModifier& dagMod, MObject& oOutFixup);

	// The reverse of createFixup, short of deleting the node: what fed the fixup feeds what it fed (the plug),
	// and that plug gets back the rest the fixup replaced with the identity. The chain is as if the fixup was never there, and the fixup
	// is left with nothing to read, for the caller to delete. The caller first deletes whatever else reads the fixup's output (a ghost).
	// Runs dagMod.
	static MStatus spliceOut(const MObject& oFixup, MDagModifier& dagMod);

public:
	static MTypeId id;

	static MObject aFixupMatrix;       // the solver's matrix for this target
	static MObject aParentMatrix;      // live world matrix of the plug's source, or the constraint's delta
	static MObject aParentRest;        // its rest (identity for a constraint's delta)
	static MObject aChildRest;         // rest world matrix of the corrected control
	static MObject aOutParentMatrix;   // delta for module.childPlugs[k].parentMatrix
	static MObject aRigRoot;           // message
};
