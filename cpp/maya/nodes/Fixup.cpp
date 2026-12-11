#include "maya/nodes/Fixup.h"
#include "maya/nodes/Constraints.h"
#include "maya/nodes/PushOut.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <maya/MFnDependencyNode.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MPlugArray.h>

MTypeId RigFixupNode::id(0x00219B);

MObject RigFixupNode::aFixupMatrix;
MObject RigFixupNode::aParentMatrix;
MObject RigFixupNode::aParentRest;
MObject RigFixupNode::aChildRest;
MObject RigFixupNode::aOutParentMatrix;
MObject RigFixupNode::aRigRoot;

RigFixupNode::RigFixupNode()
{
}
RigFixupNode::~RigFixupNode()
{
}

void* RigFixupNode::creator()
{
	return new RigFixupNode();
}

MStatus RigFixupNode::initialize()
{
	MStatus status;
	MFnMatrixAttribute mAttr;
	MFnMessageAttribute msgAttr;

	const auto addMatrix = [&](MObject& oAttr, const char* name, bool isInput, bool storable)
	{
		oAttr = mAttr.create(name, name, MFnMatrixAttribute::kDouble, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		mAttr.setStorable(storable);
		mAttr.setWritable(isInput);
		return addAttribute(oAttr);
	};
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aFixupMatrix, FixupAttr::Matrix, true, false));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aParentMatrix, FixupAttr::ParentMatrix, true, false));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aParentRest, FixupAttr::ParentRest, true, true));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aChildRest, FixupAttr::ChildRest, true, true));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aOutParentMatrix, FixupAttr::OutParentMatrix, false, false));

	aRigRoot = msgAttr.create(FixupAttr::RigRoot, FixupAttr::RigRoot, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aRigRoot));

	const MObject* inputs[]{ &aFixupMatrix, &aParentMatrix, &aParentRest, &aChildRest };
	for (const MObject* oInput : inputs)
	{
		CHECK_MSTATUS_AND_RETURN_IT(attributeAffects(*oInput, aOutParentMatrix));
	}
	return MStatus::kSuccess;
}

MMatrix RigFixupNode::computeDelta(const MMatrix& mFixup, const MMatrix& mChildRest, const MMatrix& mParentDelta)
{
	// At rest the fixup is the identity (no pose has weight): pass the delta through exactly, without the inverse and the drift.
	if (mFixup == MMatrix::identity)
	{
		return mParentDelta;
	}

	MMatrix mScaled = mFixup;
	const double scale = MathUtils::uniformScaleOf(mParentDelta);
	mScaled[3][0] *= scale;
	mScaled[3][1] *= scale;
	mScaled[3][2] *= scale;
	return mChildRest.inverse() * mScaled * mChildRest * mParentDelta;
}

MStatus RigFixupNode::compute(const MPlug& plug, MDataBlock& data)
{
	if (plug.attribute() != aOutParentMatrix)
	{
		return MStatus::kUnknownParameter;
	}

	const MMatrix mParentDelta = MathUtils::computeDeltaFromRest(
		data.inputValue(aParentRest).asMatrix(), data.inputValue(aParentMatrix).asMatrix());
	data.outputValue(aOutParentMatrix).setMMatrix(
		computeDelta(data.inputValue(aFixupMatrix).asMatrix(), data.inputValue(aChildRest).asMatrix(), mParentDelta));
	data.setClean(aOutParentMatrix);
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Creation
// ------------------------------------------------------------------
MStatus RigFixupNode::createFixup(const FixupBuildArgs& args, MDagModifier& dagMod, MObject& oOutFixup)
{
	MStatus status;

	if (args.oModule.isNull() || args.oControl.isNull() || args.pFixupMatrix.isNull())
	{
		MGlobal::displayError("A fixup needs a module, its control and the pose solver's matrix for it.");
		return MStatus::kFailure;
	}

	MPlug pPlugParentMatrix;
	MPlug pPlugParentRest;
	status = RigModuleNodeBase::getChildPlugMatrixPlugs(args.oModule, args.plugIndex, pPlugParentMatrix, pPlugParentRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// What feeds the plug now: a socket or a constraint. The fixup takes it over and sits after it.
	const MPlug pSource = pPlugParentMatrix.source();
	if (pSource.isNull())
	{
		MGlobal::displayError(MString("The fixed-up child plug of ") + MFnDependencyNode(args.oControl).name() + " has no parent connected.");
		return MStatus::kFailure;
	}

	// A driver of the solver that already depends on what this plug feeds would make a cycle through the solver.
	DownstreamPlugs downstream;
	downstream.add(pPlugParentMatrix);
	for (const MPlug& pDriver : args.driverPlugs)
	{
		if (downstream.contains(pDriver))
		{
			MGlobal::displayError(MString("Fixup ") + args.name.c_str() + ": a driver of the pose solver already depends on "
				+ MFnDependencyNode(args.oControl).name() + "'s child plug, so correcting it would make a dependency cycle.");
			return MStatus::kFailure;
		}
	}

	const MMatrix mParentRest = DagUtils::getMatrixFromPlug(pPlugParentRest);
	MMatrix mChildRest;
	status = RigTraversal::getControlRestWorld(args.oControl, mChildRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MObject oFixup = dagMod.MDGModifier::createNode(RigFixupNode::id);
	status = dagMod.renameNode(oFixup, args.name.c_str());
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	status = dagMod.connect(args.pFixupMatrix, MPlug(oFixup, aFixupMatrix));
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MPlug pChildRest(oFixup, aChildRest);
	MPlug pParentRestStored(oFixup, aParentRest);
	CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pChildRest, mChildRest, dagMod));
	CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pParentRestStored, mParentRest, dagMod));

	status = dagMod.disconnect(pSource, pPlugParentMatrix);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = dagMod.connect(pSource, MPlug(oFixup, aParentMatrix));
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = dagMod.connect(MPlug(oFixup, aOutParentMatrix), pPlugParentMatrix);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The fixup's output is already a delta, so the plug's rest is identity, as after a constraint.
	CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pPlugParentRest, MMatrix::identity, dagMod));

	if (!args.oRigRoot.isNull())
	{
		MPlug pRigRootFixups = MFnDependencyNode(args.oRigRoot).findPlug(RigAttr::Fixups, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const unsigned int slot = pRigRootFixups.evaluateNumElements(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MPlug pSlot = pRigRootFixups.elementByLogicalIndex(slot, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.connect(pSlot, MPlug(oFixup, aRigRoot));
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}

	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutFixup = oFixup;
	return MStatus::kSuccess;
}

MStatus RigFixupNode::spliceOut(const MObject& oFixup, MDagModifier& dagMod)
{
	MStatus status;
	const MPlug pParentMatrix(oFixup, aParentMatrix);
	const MPlug pOut(oFixup, aOutParentMatrix);
	const MPlug pSource = pParentMatrix.source();
	if (pSource.isNull())
	{
		MGlobal::displayError(MString("The fixup ") + MFnDependencyNode(oFixup).name() + " has no parent connected, so it cannot be taken out of the chain.");
		return MStatus::kFailure;
	}

	// The rest the fixup took over from the plug: its own stored copy, given back to whatever is fed now.
	const MMatrix mRest = DagUtils::getMatrixFromPlug(MPlug(oFixup, aParentRest));
	MPlugArray destinations;
	pOut.destinations(destinations, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.disconnect(pSource, pParentMatrix));
	for (unsigned int d = 0; d < destinations.length(); ++d)
	{
		MPlug pDestination = destinations[d];
		MPlug pRest;
		const MFnDependencyNode fnDestination(pDestination.node());
		if (fnDestination.typeId() == RigPushOutNode::id)
		{
			pRest = MPlug(pDestination.node(), RigPushOutNode::aParentRest);
		}
		else if (pDestination.isChild() && pDestination.parent().isElement())
		{
			// A module's child plug: the rest is its sibling in the same element.
			MObject oRestAttr = fnDestination.attribute(RigAttr::ChildPlugParentRestMatrix, &status);
			if (status)
			{
				pRest = pDestination.parent().child(oRestAttr, &status);
			}
		}
		if (pRest.isNull())
		{
			// Something else reads the fixup (a ghost not deleted first): there is no rest to give back, so leave it connected.
			continue;
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.disconnect(pOut, pDestination));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pSource, pDestination));
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pRest, mRest, dagMod));
	}
	// Run now: the caller deletes the fixup in a later step, once it has nothing left to read.
	return dagMod.doIt();
}
