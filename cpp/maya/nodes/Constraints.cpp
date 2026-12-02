#include "maya/nodes/Constraints.h"
#include "core/Constants.h"
#include "core/JsonUtils.h"
#include "core/RigTemplateValidation.h"
#include "core/SwingTwist.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/SlotOverrideScene.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>

#include <maya/MArrayDataHandle.h>
#include <maya/MFnAttribute.h>
#include <maya/MFnCompoundAttribute.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MItDependencyGraph.h>
#include <maya/MNamespace.h>
#include <maya/MObjectHandle.h>
#include <maya/MPlugArray.h>
#include <maya/MPxTransform.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>

namespace
{
	constexpr int kParentType{ ConstraintTypes::indexOf(ConstraintTypes::Parent) };
	constexpr int kOrientType{ ConstraintTypes::indexOf(ConstraintTypes::Orient) };
	constexpr int kSwingType{ ConstraintTypes::indexOf(ConstraintTypes::Swing) };
	constexpr int kTwistType{ ConstraintTypes::indexOf(ConstraintTypes::Twist) };

	// A delta is a motion in world axes (world = rest * delta), so its twist about the bone is read in the child's own frame:
	// the motion the control's channels make is rest rotation * delta * rest rotation^-1. Reading the delta's own X would
	// measure the twist about the world X, which is the bone's axis only for a bone that lies along it.
	MMatrix localMotion(const MMatrix& mDelta, const MMatrix& mRestRotation)
	{
		return mRestRotation * mDelta * mRestRotation.inverse();
	}

	// The rotation about X by `sign` times the twist of a local motion, so `local = twistRotationAboutX(local, 1) * swing`.
	MMatrix twistRotationAboutX(const MMatrix& mLocal, double sign)
	{
		double rows[3][3];
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				rows[r][c] = mLocal[r][c];
			}
		}
		double about[3][3];
		SwingTwist::rotationAboutX(sign * SwingTwist::twistAboutX(rows), about);
		MMatrix mAbout;
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				mAbout[r][c] = about[r][c];
			}
		}
		return mAbout;
	}

	// A delta with its twist about the child's rest X taken out: the rotation is the swing, `twist * swing` being the delta.
	MMatrix withoutTwist(const MMatrix& mDelta, const MMatrix& mRestRotation)
	{
		const MMatrix mUntwist = twistRotationAboutX(localMotion(mDelta, mRestRotation), -1.0);
		return (mRestRotation.inverse() * mUntwist * mRestRotation) * mDelta;
	}

	// The driver's twist on the parent's swing, as a delta: in the child's frame `driver twist * parent swing`, the parent's
	// swing being its motion with its own twist taken out. A swing leaves the driver's twist alone and a twist leaves the
	// parent's swing alone, so the twist the Ribbon reads from this plug against another plug of the same parent is the
	// driver's twist minus the parent's.
	MMatrix driverTwistOnParentSwing(const MMatrix& mDriverDelta, const MMatrix& mParentDelta, const MMatrix& mRestRotation)
	{
		const MMatrix mParentLocal = localMotion(mParentDelta, mRestRotation);
		const MMatrix mLocal = twistRotationAboutX(localMotion(mDriverDelta, mRestRotation), 1.0) * twistRotationAboutX(mParentLocal, -1.0) * mParentLocal;
		return mRestRotation.inverse() * mLocal * mRestRotation;
	}
}

// The delta the module receives. Parent passes the driver's motion through. Orient, Point, Swing and Twist apply both
// motions to the control's rest, keep the driver's rotation, translation, swing (its rotation without its twist about the
// child's rest X) or twist (on the parent's swing), take the rest from the parent, and turn the result back into a delta on
// that rest. Swing also takes the driver's translation. Twist takes only the rotation, so its translation and scale are the
// parent's.
MMatrix RigConstraintNode::computeDelta(
	int type,
	const MMatrix& mChildRest,
	const MMatrix& mParentDelta,
	const MMatrix& mDriverDelta)
{
	if (type == kParentType)
	{
		return mDriverDelta;
	}

	MTransformationMatrix tOut(mChildRest * mParentDelta);
	const MTransformationMatrix tDriver(mChildRest * mDriverDelta);
	if (type == kOrientType)
	{
		tOut.rotateTo(tDriver.rotation());
	}
	else if (type == kSwingType)
	{
		const MTransformationMatrix tSwing(mChildRest * withoutTwist(mDriverDelta, MTransformationMatrix(mChildRest).asRotateMatrix()));
		tOut.rotateTo(tSwing.rotation());
		tOut.setTranslation(tDriver.getTranslation(MSpace::kTransform), MSpace::kTransform);
	}
	else if (type == kTwistType)
	{
		const MTransformationMatrix tTwist(mChildRest * driverTwistOnParentSwing(
			mDriverDelta, mParentDelta, MTransformationMatrix(mChildRest).asRotateMatrix()));
		// Only the twist comes from the driver. The position and scale stay the parent's, so a twist joint partway down a bone
		// doesn't swing around a driver that sits elsewhere (the wrist, say) when the driver swings.
		tOut.rotateTo(tTwist.rotation());
	}
	else
	{
		tOut.setTranslation(tDriver.getTranslation(MSpace::kTransform), MSpace::kTransform);
	}
	return mChildRest.inverse() * tOut.asMatrix();
}

ConstraintBlend::ConstraintBlend(int type, const MMatrix& mChildRest, const MMatrix& mParentDelta, double weightSum)
	: mType(type)
	, mChildRest(mChildRest)
	, mParentDelta(mParentDelta)
	, mWorld(MMatrix::identity)
	, mFirstDelta(mParentDelta)
{
	if (weightSum > 1.0)
	{
		mScale = 1.0 / weightSum;
	}
	else if (weightSum < 1.0)
	{
		// The natural parent keeps what the drivers leave.
		mBlendedWeight = 1.0 - weightSum;
		mWorld = mChildRest * mParentDelta;
		mCount = 1;
	}
}

void ConstraintBlend::add(const MMatrix& mDriverDelta, double weight)
{
	const double share = weight * mScale;
	if (share <= 0.0)
	{
		return;
	}

	const MMatrix mFull = RigConstraintNode::computeDelta(mType, mChildRest, mParentDelta, mDriverDelta);
	mHasDriver = true;
	if (mCount == 0)
	{
		mFirstDelta = mFull;
		mWorld = mChildRest * mFull;
		mBlendedWeight = share;
		mCount = 1;
		return;
	}

	// Blended as world matrices, so the pivot moves in a straight line between the results. Blending the deltas would
	// rotate the pivot's offset from the origin by the blended rotation too. Each step is the new share's part of the weight so
	// far, so the order of the drivers only changes the result by rounding.
	mWorld = MathUtils::blendMatrices(mWorld, mChildRest * mFull, share / (mBlendedWeight + share));
	mBlendedWeight += share;
	++mCount;
}

MMatrix ConstraintBlend::result() const
{
	if (!mHasDriver)
	{
		return mParentDelta;
	}
	// One driver and nothing else (a full-weight driver) is returned as it is.
	if (mCount == 1)
	{
		return mFirstDelta;
	}
	return mChildRest.inverse() * mWorld;
}

MTypeId RigConstraintNode::id(0x00218E);

MObject RigConstraintNode::aDrivers;
MObject RigConstraintNode::aDriverMatrix;
MObject RigConstraintNode::aDriverRest;
MObject RigConstraintNode::aDriverLabel;
MObject RigConstraintNode::aDriverWeight;
MObject RigConstraintNode::aConstraintType;
MObject RigConstraintNode::aParentMatrix;
MObject RigConstraintNode::aParentRest;
MObject RigConstraintNode::aChildRest;
MObject RigConstraintNode::aOutParentMatrix;
MObject RigConstraintNode::aRigRoot;

RigConstraintNode::RigConstraintNode()
{
}
RigConstraintNode::~RigConstraintNode()
{
}

void* RigConstraintNode::creator()
{
	return new RigConstraintNode();
}

MStatus RigConstraintNode::initialize()
{
	MStatus status;
	MFnMatrixAttribute mAttr;
	MFnTypedAttribute tAttr;
	MFnNumericAttribute nAttr;
	MFnCompoundAttribute cAttr;
	MFnMessageAttribute msgAttr;
	MFnEnumAttribute eAttr;

	aDriverMatrix = mAttr.create(ConstraintAttr::DriverMatrix, ConstraintAttr::DriverMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	aDriverRest = mAttr.create(ConstraintAttr::DriverRest, ConstraintAttr::DriverRest, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setStorable(true);

	aDriverLabel = tAttr.create(ConstraintAttr::DriverLabel, ConstraintAttr::DriverLabel, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	tAttr.setStorable(true);

	// Not keyable: with one driver this is the rig-builder's value and no channel. With two or more, the control's
	// space_<label> channel is connected to it and carries the animation.
	aDriverWeight = nAttr.create(ConstraintAttr::DriverWeight, ConstraintAttr::DriverWeight, MFnNumericData::kDouble, 0.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(0.0);
	nAttr.setMax(1.0);
	nAttr.setStorable(true);
	nAttr.setKeyable(false);

	aDrivers = cAttr.create(ConstraintAttr::Drivers, ConstraintAttr::Drivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	cAttr.addChild(aDriverMatrix);
	cAttr.addChild(aDriverRest);
	cAttr.addChild(aDriverLabel);
	cAttr.addChild(aDriverWeight);
	cAttr.setArray(true);
	cAttr.setUsesArrayDataBuilder(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aDrivers));

	// Set once at creation. The enum index is stored in scenes, so ConstraintTypes::All only grows at the end.
	aConstraintType = eAttr.create(ConstraintAttr::ConstraintType, ConstraintAttr::ConstraintType, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (std::size_t i = 0; i < ConstraintTypes::All.size(); ++i)
	{
		CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(ConstraintTypes::All[i], static_cast<short>(i)));
	}
	eAttr.setStorable(true);
	eAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aConstraintType));

	aParentMatrix = mAttr.create(ConstraintAttr::ParentMatrix, ConstraintAttr::ParentMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aParentMatrix));

	aParentRest = mAttr.create(ConstraintAttr::ParentRest, ConstraintAttr::ParentRest, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setStorable(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aParentRest));

	aChildRest = mAttr.create(ConstraintAttr::ChildRest, ConstraintAttr::ChildRest, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setStorable(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aChildRest));

	aOutParentMatrix = mAttr.create(ConstraintAttr::OutParentMatrix, ConstraintAttr::OutParentMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setWritable(false);
	mAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aOutParentMatrix));

	aRigRoot = msgAttr.create(ConstraintAttr::RigRoot, ConstraintAttr::RigRoot, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aRigRoot));

	// AFFECTS RELATIONSHIPS
	attributeAffects(aDriverMatrix, aOutParentMatrix);
	attributeAffects(aDriverRest, aOutParentMatrix);
	attributeAffects(aDriverWeight, aOutParentMatrix);
	attributeAffects(aConstraintType, aOutParentMatrix);
	attributeAffects(aParentMatrix, aOutParentMatrix);
	attributeAffects(aParentRest, aOutParentMatrix);
	attributeAffects(aChildRest, aOutParentMatrix);

	return MStatus::kSuccess;
}

// Reads the active driver only. Inactive drivers are never read, so they are never evaluated. A full-weight Parent
// constraint never reads its parent inputs, and a weight of 0 never reads the driver.
MStatus RigConstraintNode::compute(const MPlug& plug, MDataBlock& data)
{
	if (plug.attribute() != aOutParentMatrix)
	{
		return MStatus::kUnknownParameter;
	}

	MStatus status;
	const int type = data.inputValue(aConstraintType, &status).asShort();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MArrayDataHandle hDrivers = data.inputArrayValue(aDrivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The weights first: the natural parent's share and the scale of an over-full sum both depend on all of them.
	const unsigned int driverCount = hDrivers.elementCount();
	double weightSum = 0.0;
	for (unsigned int e = 0; e < driverCount; ++e)
	{
		CHECK_MSTATUS_AND_RETURN_IT(hDrivers.jumpToArrayElement(e));
		weightSum += std::clamp(hDrivers.inputValue(&status).child(aDriverWeight).asDouble(), 0.0, 1.0);
	}

	// A Parent constraint that the drivers fill never reads its parent inputs.
	MMatrix mParentDelta = MMatrix::identity;
	if (type != kParentType || weightSum < 1.0)
	{
		mParentDelta = MathUtils::computeDeltaFromRest(
			data.inputValue(aParentRest).asMatrix(), data.inputValue(aParentMatrix).asMatrix());
	}
	const MMatrix mChildRest = data.inputValue(aChildRest).asMatrix();

	// A driver at weight 0 is never read, so it is never evaluated.
	ConstraintBlend blend(type, mChildRest, mParentDelta, weightSum);
	for (unsigned int e = 0; e < driverCount; ++e)
	{
		CHECK_MSTATUS_AND_RETURN_IT(hDrivers.jumpToArrayElement(e));
		MDataHandle hDriver = hDrivers.inputValue(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		const double weight = std::clamp(hDriver.child(aDriverWeight).asDouble(), 0.0, 1.0);
		if (weight > 0.0)
		{
			blend.add(MathUtils::computeDeltaFromRest(hDriver.child(aDriverRest).asMatrix(), hDriver.child(aDriverMatrix).asMatrix()), weight);
		}
	}

	data.outputValue(aOutParentMatrix).setMMatrix(blend.result());
	data.setClean(plug);
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Scene resolution
// ------------------------------------------------------------------

// "module.socket" -> module node, socket index, rest matrix. Socket names live in socketNames as JSON string lists.
// A module name that already carries a namespace ("other:layout") is used as given.
MStatus RigConstraintNode::resolveSocket(const std::string& socketId, const MString& rigNamespace, ConstraintDriverInfo& outDriver)
{
	MObject oModule;
	RigModuleSocketInfo socketInfo;
	std::string error;
	if (!RigModuleNodeBase::findSocketById(rigNamespace, socketId, oModule, socketInfo, error))
	{
		MGlobal::displayError(MString("Driver ") + socketId.c_str() + ": " + error.c_str());
		return MStatus::kFailure;
	}

	outDriver.oModule = oModule;
	outDriver.socketIndex = socketInfo.outputIndex;
	outDriver.mRestWorld = socketInfo.mRestWorld;
	if (outDriver.label.empty())
	{
		outDriver.label = socketId;
	}
	return MStatus::kSuccess;
}

MStatus RigConstraintNode::resolveControlDriver(const std::string& controlId, const MString& rigNamespace, ConstraintDriverInfo& outDriver)
{
	// A name with no namespace of its own is in the rig the target control is in.
	MString name(controlId.c_str());
	if (name.index(':') < 0)
	{
		name = rigNamespace + ":" + name;
	}

	MObject oControl;
	if (!DagUtils::getMObjectFromName(name, oControl) || MFnDependencyNode(oControl).typeId() != RigControlNode::id)
	{
		MGlobal::displayError(MString("Driver ") + controlId.c_str() + ": '" + name + "' is not a rig control. A driver is 'module.socket' or a control's name.");
		return MStatus::kFailure;
	}

	outDriver.oControl = oControl;
	outDriver.oModule = RigTraversal::getNodeModule(oControl);
	if (outDriver.oModule.isNull())
	{
		MGlobal::displayError(MString("Driver ") + controlId.c_str() + ": the control belongs to no rig module.");
		return MStatus::kFailure;
	}
	MStatus status = RigTraversal::getControlRestWorld(oControl, outDriver.mRestWorld);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (outDriver.label.empty())
	{
		outDriver.label = controlId;
	}
	return MStatus::kSuccess;
}

MPlug RigConstraintNode::getDriverMatrixPlug(const ConstraintDriverInfo& driver)
{
	if (!driver.oControl.isNull())
	{
		// Every control has inheritsTransform off, so its world matrix is what its module computed for it.
		return MFnDependencyNode(driver.oControl).findPlug("worldMatrix", false).elementByLogicalIndex(0);
	}
	return RigModuleNodeBase::getSocketMatrixPlug(driver.oModule, driver.socketIndex);
}

namespace
{
	// The motion of a driver since its rest, from the plugs.
	MMatrix readDriverDelta(const MPlug& pDriver)
	{
		return MathUtils::computeDeltaFromRest(
			DagUtils::getMatrixFromPlug(pDriver.child(RigConstraintNode::aDriverRest)),
			DagUtils::getMatrixFromPlug(pDriver.child(RigConstraintNode::aDriverMatrix)));
	}

	// The delta a constraint makes of the given weights (one per driver, in physical order), read from its plugs the way
	// compute() reads them. The same ConstraintBlend, so matching a switch and evaluating it agree.
	MMatrix blendFromPlugs(const MObject& oConstraint, const std::vector<double>& weights)
	{
		const MPlug pDrivers(oConstraint, RigConstraintNode::aDrivers);
		double weightSum = 0.0;
		for (const double weight : weights)
		{
			weightSum += weight;
		}

		const MMatrix mParentDelta = MathUtils::computeDeltaFromRest(
			DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aParentRest)),
			DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aParentMatrix)));
		ConstraintBlend blend(MPlug(oConstraint, RigConstraintNode::aConstraintType).asShort(),
			DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aChildRest)), mParentDelta, weightSum);
		for (unsigned int e = 0; e < weights.size() && e < pDrivers.numElements(); ++e)
		{
			if (weights[e] > 0.0)
			{
				blend.add(readDriverDelta(pDrivers.elementByPhysicalIndex(e)), weights[e]);
			}
		}
		return blend.result();
	}

	// Queues the control's own values so it keeps its world matrix when the constraint's blend changes from what it outputs now to
	// the blend of these weights. Writes no weight.
	MStatus holdControl(const MObject& oConstraint, const std::vector<double>& weights, MDagModifier& dagMod)
	{
		const MMatrix mOld = DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aOutParentMatrix));
		const MMatrix mNew = blendFromPlugs(oConstraint, weights);

		// The control that holds the constraint's plug keeps its world matrix through its own values.
		MObject oControl;
		if (RigConstraintNode::findConstraintControl(oConstraint, oControl))
		{
			return RigPoseScene::matchControlToNewDelta(oControl, mOld, mNew, dagMod);
		}
		if (!mOld.isEquivalent(mNew))
		{
			MGlobal::displayError("The constraint feeds no control's child plug, so the control to match can't be found.");
			return MStatus::kFailure;
		}
		return MStatus::kSuccess;
	}
}

// ------------------------------------------------------------------
// What depends on what
// ------------------------------------------------------------------
namespace
{
	std::pair<unsigned int, std::string> keyOf(const MPlug& plug)
	{
		return { MObjectHandle(plug.node()).hashCode(), MFnAttribute(plug.attribute()).name().asChar() };
	}
}

// The traversal lists the plugs that are connected on downstream (another module's child plug, a control's offsetParentMatrix), not the
// outputs behind them, so each one adds the attributes it affects on its own node: a module's sockets, a control's worldMatrix.
void DownstreamPlugs::add(const MPlug& pStart)
{
	MStatus status;
	MPlug pRoot = pStart;
	fKeys.insert(keyOf(pRoot));
	MItDependencyGraph itGraph(pRoot, MFn::kInvalid, MItDependencyGraph::kDownstream, MItDependencyGraph::kDepthFirst,
		MItDependencyGraph::kPlugLevel, &status);
	for (; status && !itGraph.isDone(); itGraph.next())
	{
		const MPlug pReached = itGraph.thisPlug();
		if (pReached.isNull() || pReached.attribute().isNull())
		{
			continue;   // the traversal's own start, a node with no plug
		}
		fKeys.insert(keyOf(pReached));

		MObject oNode = pReached.node();
		MObjectArray oAffected;
		if (MFnDependencyNode(oNode).getAffectedAttributes(pReached.attribute(), oAffected))
		{
			const unsigned int hash = MObjectHandle(oNode).hashCode();
			for (unsigned int a = 0; a < oAffected.length(); ++a)
			{
				fKeys.insert({ hash, MFnAttribute(oAffected[a]).name().asChar() });
			}
		}
	}
}

bool DownstreamPlugs::contains(const MPlug& plug) const
{
	return !plug.isNull() && fKeys.count(keyOf(plug)) > 0;
}

bool RigConstraintNode::wouldLoop(const ConstraintDriverInfo& driver, const MPlug& pChildPlugParentMatrix, std::string& outReason)
{
	DownstreamPlugs downstream;
	downstream.add(pChildPlugParentMatrix);
	if (!downstream.contains(getDriverMatrixPlug(driver)))
	{
		return false;
	}
	outReason = "driver " + driver.label + " already depends on this control's child plug, so driving it would make a dependency cycle";
	return true;
}

MStatus RigConstraintNode::getCandidates(const MObject& oControl, std::vector<ConstraintCandidate>& outCandidates)
{
	outCandidates.clear();

	MObject oModule;
	unsigned int plugIndex = 0;
	DownstreamPlugs downstream;
	if (SlotOverrideScene::findSlotTarget(oControl, oModule, plugIndex))
	{
		// A control with no child plug of its own: what its module's outputs feed would make a loop.
		downstream = SlotOverrideScene::downstreamOfModule(oModule);
	}
	else
	{
		MStatus status = RigModuleNodeBase::resolveControlChildPlug(oControl, oModule, plugIndex);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MPlug pParentMatrix;
		MPlug pParentRest;
		status = RigModuleNodeBase::getChildPlugMatrixPlugs(oModule, plugIndex, pParentMatrix, pParentRest);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		// Anything downstream of the plug would make a loop.
		downstream.add(pParentMatrix);
	}
	return listCandidates(oControl, oModule, downstream, outCandidates);
}

MStatus RigConstraintNode::listCandidates(const MObject& oControl, const MObject& oModule, const DownstreamPlugs& downstream, std::vector<ConstraintCandidate>& outCandidates)
{
	MStatus status;
	const MObject oRigRoot = RigTraversal::findModuleRigRoot(oModule);
	if (oRigRoot.isNull())
	{
		MGlobal::displayError(MString("The control ") + MFnDependencyNode(oControl).name() + " is on a module that is in no rig.");
		return MStatus::kFailure;
	}

	// Anything on the control's own module would make a loop too.
	MObjectArray oModules;
	status = RigTraversal::getRigModules(oRigRoot, oModules);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (unsigned int m = 0; m < oModules.length(); ++m)
	{
		if (oModules[m] == oModule)
		{
			continue;
		}
		MFnDependencyNode fnModule(oModules[m]);
		const std::string moduleName = MNamespace::stripNamespaceFromName(fnModule.name()).asChar();
		const MPlug pSocketNames = fnModule.findPlug(RigAttr::SocketNames, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		// socketNames elements hold a JSON list of the names one socket has, the element's index being the socket's.
		for (unsigned int e = 0; e < pSocketNames.numElements(); ++e)
		{
			const MPlug pElement = pSocketNames.elementByPhysicalIndex(e);
			std::vector<std::string> names;
			std::string error;
			if (!JsonUtils::readJsonString(pElement.asString().asChar(), names, error))
			{
				MGlobal::displayError(MString("Invalid socketNames[") + pElement.logicalIndex() + "] on " + fnModule.name() + ": " + error.c_str());
				return MStatus::kFailure;
			}
			const MPlug pSocket = RigModuleNodeBase::getSocketMatrixPlug(oModules[m], pElement.logicalIndex());
			if (pSocket.isNull() || downstream.contains(pSocket))
			{
				continue;
			}
			for (const std::string& name : names)
			{
				outCandidates.push_back({ moduleName + "." + name, false });
			}
		}
	}

	MObjectArray oControls;
	status = RigTraversal::getRigControls(oRigRoot, RigControlFilter(), oControls);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (unsigned int c = 0; c < oControls.length(); ++c)
	{
		if (oControls[c] == oControl || RigTraversal::getNodeModule(oControls[c]) == oModule)
		{
			continue;
		}
		const MPlug pWorld = MFnDependencyNode(oControls[c]).findPlug("worldMatrix", false).elementByLogicalIndex(0);
		if (!downstream.contains(pWorld))
		{
			outCandidates.push_back({ MNamespace::stripNamespaceFromName(MFnDependencyNode(oControls[c]).name()).asChar(), true });
		}
	}
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Creation
// ------------------------------------------------------------------
MStatus RigConstraintNode::createConstraint(const ConstraintBuildArgs& args, MDagModifier& dagMod, MObject& oOutConstraint)
{
	MStatus status;

	if (args.oControl.isNull() || args.oModule.isNull() || args.drivers.empty())
	{
		MGlobal::displayError("Constraint needs a control, its module and at least one driver.");
		return MStatus::kFailure;
	}
	MFnDependencyNode fnControl(args.oControl);
	if (fnControl.hasAttribute(RigAttr::ControlSpace))
	{
		MGlobal::displayError(MString("Control already has a space attribute: ") + fnControl.name());
		return MStatus::kFailure;
	}

	double weightSum = 0.0;
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		// A module driving its own child plug is a DG cycle, and so is a control of that module: a control reads what its
		// module computes, and the module reads this constraint.
		if (driver.oModule == args.oModule)
		{
			MGlobal::displayError(MString("A module cannot drive its own child plug: ") + driver.label.c_str());
			return MStatus::kFailure;
		}
		if (!(driver.weight >= 0.0 && driver.weight <= 1.0))
		{
			MGlobal::displayError(MString("The weight of driver ") + driver.label.c_str() + " must be between 0 and 1.");
			return MStatus::kFailure;
		}
		weightSum += driver.weight;
	}

	if (args.type < 0 || args.type >= static_cast<int>(ConstraintTypes::All.size()))
	{
		MGlobal::displayError("Unknown constraint type index.");
		return MStatus::kFailure;
	}

	// Two or more drivers is a space the animator blends: each weight is a keyable channel on the control, named by its driver.
	const bool createWeightChannels = args.drivers.size() > 1;
	std::vector<std::string> channelNames;
	if (createWeightChannels)
	{
		for (const ConstraintDriverInfo& driver : args.drivers)
		{
			const std::string channelName = driverWeightChannelName(driver.label);
			if (std::find(channelNames.begin(), channelNames.end(), channelName) != channelNames.end() || fnControl.hasAttribute(channelName.c_str()))
			{
				MGlobal::displayError(MString("The weight channel ") + channelName.c_str() + " (from the driver label '" + driver.label.c_str()
					+ "') is already on " + fnControl.name() + " or on another driver. Give each driver a label of its own.");
				return MStatus::kFailure;
			}
			channelNames.push_back(channelName);
		}
	}

	MPlug pPlugParentMatrix;
	MPlug pPlugParentRest;
	status = RigModuleNodeBase::getChildPlugMatrixPlugs(args.oModule, args.plugIndex, pPlugParentMatrix, pPlugParentRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// A driver on another module can still depend on this control through a chain of modules, which the same-module rule can't see.
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		std::string reason;
		if (wouldLoop(driver, pPlugParentMatrix, reason))
		{
			MGlobal::displayError(MString("Constraint on ") + fnControl.name() + ": " + reason.c_str() + ".");
			return MStatus::kFailure;
		}
	}

	// The plug's parentStructure parent. The constraint takes it over, so Orient and Point can still read it.
	const MPlug pParentSource = pPlugParentMatrix.source();
	const MMatrix mParentRest = DagUtils::getMatrixFromPlug(pPlugParentRest);
	if ((args.type != kParentType || weightSum < 1.0) && pParentSource.isNull())
	{
		// Unreachable from a template, where every child plug has a parent (layout_00_M_MOD.end by default).
		// A Parent constraint whose weights add up to less than 1 follows the parent too.
		MGlobal::displayError(MString("A ") + ConstraintTypes::All[args.type] + " constraint takes the rest of its transform from the child plug's parent (a Parent one only when its weights add up to less than 1), and "
			+ fnControl.name() + "'s child plug has no parent connected.");
		return MStatus::kFailure;
	}

	MMatrix mChildRest;
	status = RigTraversal::getControlRestWorld(args.oControl, mChildRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Before the constraint exists, the plug's delta is its parent's motion.
	const MMatrix mCurrentDelta = MathUtils::computeDeltaFromRest(mParentRest, DagUtils::getMatrixFromPlug(pPlugParentMatrix));

	// What the plug receives once the drivers are in, built the way compute builds it.
	ConstraintBlend initialBlend(args.type, mChildRest, mCurrentDelta, weightSum);
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		if (driver.weight > 0.0)
		{
			initialBlend.add(MathUtils::computeDeltaFromRest(driver.mRestWorld, DagUtils::getMatrixFromPlug(getDriverMatrixPlug(driver))), driver.weight);
		}
	}
	const MMatrix mInitialDelta = initialBlend.result();

	// STAGE 1: the constraint node and the control's weight channels. A channel must exist in the scene before it can be wired.
	MObject oConstraint = dagMod.MDGModifier::createNode(RigConstraintNode::id);
	dagMod.renameNode(oConstraint, args.name.c_str());

	if (createWeightChannels)
	{
		for (std::size_t i = 0; i < channelNames.size(); ++i)
		{
			// The rest is the weight the rig is built with, so zeroing the control returns it to its built space, as the
			// old enum went to its first driver. A driver's weight copies across when mirrored.
			status = RigPoseScene::addDoubleChannel(args.oControl, channelNames[i].c_str(), args.drivers[i].weight, 0.0, 1.0, false, dagMod);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}

	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// STAGE 2: wiring and values
	MPlug pDrivers(oConstraint, aDrivers);
	for (unsigned int i = 0; i < args.drivers.size(); ++i)
	{
		const ConstraintDriverInfo& driver = args.drivers[i];
		MPlug pDriver = pDrivers.elementByLogicalIndex(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		MPlug pDriverMatrix = pDriver.child(aDriverMatrix);
		MPlug pDriverRest = pDriver.child(aDriverRest);
		MPlug pDriverLabel = pDriver.child(aDriverLabel);

		status = dagMod.connect(getDriverMatrixPlug(driver), pDriverMatrix);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		DagUtils::setMatrixPlug(pDriverRest, driver.mRestWorld, dagMod);
		dagMod.newPlugValueString(pDriverLabel, MString(driver.label.c_str()));

		// The weight is the control's channel when there are two or more drivers, so the channel carries the starting value and
		// the node's own value is only its default. A single driver keeps the weight on the node.
		MPlug pDriverWeight = pDriver.child(aDriverWeight);
		if (createWeightChannels)
		{
			MPlug pChannel = fnControl.findPlug(channelNames[i].c_str(), false, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			dagMod.newPlugValueDouble(pChannel, driver.weight);
			status = dagMod.connect(pChannel, pDriverWeight);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		else
		{
			dagMod.newPlugValueDouble(pDriverWeight, driver.weight);
		}
	}

	// On a posed rig the control would move to its new parent. Keep it in place through its own values.
	// At rest both deltas are identity and this writes nothing.
	status = RigPoseScene::matchControlToNewDelta(args.oControl, mCurrentDelta, mInitialDelta, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	dagMod.newPlugValueShort(MPlug(oConstraint, aConstraintType), static_cast<short>(args.type));
	MPlug pChildRest(oConstraint, aChildRest);
	DagUtils::setMatrixPlug(pChildRest, mChildRest, dagMod);

	// Move whatever the parenting pass connected to the child plug onto the constraint. Every type gets the same
	// wiring, and Parent ignores it.
	MPlug pConstraintParentMatrix(oConstraint, aParentMatrix);
	MPlug pConstraintParentRest(oConstraint, aParentRest);
	DagUtils::setMatrixPlug(pConstraintParentRest, mParentRest, dagMod);
	if (!pParentSource.isNull())
	{
		dagMod.disconnect(pParentSource, pPlugParentMatrix);
		status = dagMod.connect(pParentSource, pConstraintParentMatrix);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	MPlug pOut(oConstraint, aOutParentMatrix);
	status = dagMod.connect(pOut, pPlugParentMatrix);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The constraint output is already a delta, so the plug's rest is identity.
	DagUtils::setMatrixPlug(pPlugParentRest, MMatrix::identity, dagMod);

	// Network: rig root keeps a list of its constraints for traversal and baking.
	if (!args.oRigRoot.isNull())
	{
		MFnDependencyNode fnRigRoot(args.oRigRoot);
		MPlug pRigRootConstraints = fnRigRoot.findPlug(RigAttr::Constraints, false, &status);
		if (status && !pRigRootConstraints.isNull())
		{
			MPlug pSlot = pRigRootConstraints.elementByLogicalIndex(pRigRootConstraints.evaluateNumElements());
			MPlug pConstraintRigRoot(oConstraint, aRigRoot);
			dagMod.connect(pSlot, pConstraintRigRoot);
		}
	}

	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutConstraint = oConstraint;
	return MStatus::kSuccess;
}

MStatus RigConstraintNode::buildFromTemplate(
	const std::vector<RigConstraintData>& constraints,
	const std::unordered_map<std::string, RigModuleBuildResult>& rigModuleMap,
	const MString& parentNamespace,
	const MObject& oRigRoot,
	MDagModifier& dagMod)
{
	bool anyFailed = false;

	for (const RigConstraintData& constraintData : constraints)
	{
		const int type = ConstraintTypes::indexOf(constraintData.type);
		if (type < 0)
		{
			MGlobal::displayError(MString("Unknown constraint type '") + constraintData.type.c_str() + "' on " + constraintData.name.c_str());
			anyFailed = true;
			continue;
		}

		// Target "module.childPlug" -> the control and plug index from the build result.
		// A targetControl instead names a control with no child plug: its drivers go on its module (a slot override), which builds no node.
		const bool isSlot = constraintData.isSlotOverride();
		const RigModuleBuildResult* pTargetModule = nullptr;
		const RigModuleChildPlugInfo* pChildPlug = nullptr;
		MObject oSlotControl;
		if (isSlot)
		{
			if (!RigModuleNodeBase::lookupControl(rigModuleMap, constraintData.targetControl[0], constraintData.targetControl[1], oSlotControl))
			{
				MGlobal::displayError(MString("No control with side ") + constraintData.targetControl[0].c_str() + " and usage "
					+ constraintData.targetControl[1].c_str() + " (constraint " + constraintData.name.c_str() + ")");
				anyFailed = true;
				continue;
			}
		}
		else
		{
			if (!RigModuleNodeBase::lookupChildPlug(rigModuleMap, constraintData.target, pTargetModule, pChildPlug))
			{
				MGlobal::displayError(
					MString("Constraint target must be an existing 'module.childPlug': ") + constraintData.target.c_str() +
					" (constraint " + constraintData.name.c_str() + ")");
				anyFailed = true;
				continue;
			}
			if (pChildPlug->oTransform.isNull())
			{
				MGlobal::displayError(MString("Child plug has no control to host a space attribute: ") + constraintData.target.c_str());
				anyFailed = true;
				continue;
			}
		}

		ConstraintBuildArgs args;
		args.name = constraintData.name;
		args.type = type;
		args.oControl = isSlot ? oSlotControl : pChildPlug->oTransform;
		args.oModule = isSlot ? MObject() : pTargetModule->moduleNode;
		args.plugIndex = isSlot ? 0 : pChildPlug->plugIndex;
		args.oRigRoot = oRigRoot;

		// Drivers resolve through the build results, the same way pass 2 resolves parents.
		bool driversValid = true;
		for (unsigned int i = 0; i < constraintData.drivers.size(); ++i)
		{
			const RigConstraintDriverData& driverData = constraintData.drivers[i];

			ConstraintDriverInfo driver;
			driver.label = driverData.label;
			if (RigTemplateValidation::isParentSocketId(driverData.socket))
			{
				if (!resolveSocket(RigTemplateValidation::stripParentPrefix(driverData.socket), parentNamespace, driver))
				{
					driversValid = false;
					break;
				}
			}
			else
			{
				const RigModuleBuildResult* pDriverModule = nullptr;
				const RigModuleSocketInfo* pSocket = nullptr;
				if (!RigModuleNodeBase::lookupParentSocket(rigModuleMap, driverData.socket, pDriverModule, pSocket))
				{
					MGlobal::displayError(MString("Driver must be an existing 'module.socket': ") + driverData.socket.c_str());
					driversValid = false;
					break;
				}
				driver.oModule = pDriverModule->moduleNode;
				driver.socketIndex = pSocket->outputIndex;
				driver.mRestWorld = pSocket->mRestWorld;
			}
			// An unset weight makes the first driver the full constraint and the rest ready to be blended in.
			driver.weight = driverData.weight >= 0.0 ? driverData.weight : (i == 0 ? 1.0 : 0.0);
			args.drivers.push_back(driver);
		}

		MObject oConstraint;
		const bool built = driversValid && (isSlot
			? static_cast<bool>(SlotOverrideScene::create(SlotOverrideBuildArgs{ oSlotControl, type, args.drivers }, dagMod))
			: static_cast<bool>(createConstraint(args, dagMod, oConstraint)));
		if (!built)
		{
			MGlobal::displayError(MString("Failed to build constraint: ") + constraintData.name.c_str());
			anyFailed = true;
		}
	}

	return anyFailed ? MStatus::kFailure : MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Finding a control's constraint
// ------------------------------------------------------------------
namespace
{
	// The plug a module's child plug at `plugIndex` reads its parent matrix from. Walks the elements that exist, since a logical
	// lookup would create one.
	MPlug findChildPlugParentMatrix(const MObject& oModule, unsigned int plugIndex)
	{
		MFnDependencyNode fnModule(oModule);
		MStatus status;
		const MPlug pChildPlugs = fnModule.findPlug(RigAttr::ChildPlugs, false, &status);
		MObject oParentMatrix = fnModule.attribute(RigAttr::ChildPlugParentMatrix);
		if (!status || oParentMatrix.isNull())
		{
			return MPlug();
		}
		for (unsigned int e = 0; e < pChildPlugs.numElements(); ++e)
		{
			const MPlug pElement = pChildPlugs.elementByPhysicalIndex(e);
			if (pElement.logicalIndex() == plugIndex)
			{
				return pElement.child(oParentMatrix);
			}
		}
		return MPlug();
	}
}

bool RigConstraintNode::findControlConstraint(const MObject& oControl, MObject& oOutConstraint)
{
	if (oControl.isNull() || MFnDependencyNode(oControl).typeId() != RigControlNode::id)
	{
		return false;
	}

	const MPlug pModuleSource = MPlug(oControl, RigControlNode::aRigModule).source();
	if (pModuleSource.isNull() || !pModuleSource.isElement())
	{
		return false;
	}

	const MPlug pParentMatrix = findChildPlugParentMatrix(pModuleSource.node(), pModuleSource.logicalIndex());
	const MPlug pSource = pParentMatrix.isNull() ? MPlug() : pParentMatrix.source();
	if (pSource.isNull() || MFnDependencyNode(pSource.node()).typeId() != id)
	{
		return false;
	}
	oOutConstraint = pSource.node();
	return true;
}

bool RigConstraintNode::findConstraintControl(const MObject& oConstraint, MObject& oOutControl)
{
	MPlugArray pDestinations;
	MPlug(oConstraint, aOutParentMatrix).destinations(pDestinations);
	for (unsigned int i = 0; i < pDestinations.length(); ++i)
	{
		const MPlug pElement = pDestinations[i].parent();
		if (pElement.isNull() || !pElement.isElement())
		{
			continue;
		}

		// The child plug's index is its control's index on the module.
		MFnDependencyNode fnModule(pDestinations[i].node());
		const MPlug pControlMessages = fnModule.findPlug(RigAttr::ControlMessage, false);
		for (unsigned int e = 0; e < pControlMessages.numElements(); ++e)
		{
			const MPlug pControl = pControlMessages.elementByPhysicalIndex(e);
			MPlugArray pControls;
			pControl.connectedTo(pControls, false, true);
			if (pControl.logicalIndex() == pElement.logicalIndex() && pControls.length() > 0)
			{
				oOutControl = pControls[0].node();
				return true;
			}
		}
	}
	return false;
}

// ------------------------------------------------------------------
// Reading a control's space switch
// ------------------------------------------------------------------
bool RigConstraintNode::getControlSpace(const MObject& oControl, ControlSpace& outSpace, MObject* pOutConstraint)
{
	MObject oConstraint;
	if (!findControlConstraint(oControl, oConstraint))
	{
		return false;
	}

	// One driver is the rig-builder's weight, not a switch.
	MPlug pDrivers(oConstraint, aDrivers);
	if (pDrivers.numElements() < 2)
	{
		return false;
	}

	if (pOutConstraint)
	{
		*pOutConstraint = oConstraint;
	}
	outSpace.constraint = MFnDependencyNode(oConstraint).name().asChar();
	outSpace.module.clear();
	outSpace.labels.clear();
	outSpace.weights.clear();
	outSpace.current = -1;
	for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(e);
		outSpace.labels.push_back(pDriver.child(aDriverLabel).asString().asChar());
		outSpace.weights.push_back(pDriver.child(aDriverWeight).asDouble());
	}
	return true;
}

// ------------------------------------------------------------------
// Switching
// ------------------------------------------------------------------
MStatus RigConstraintNode::matchToWeights(const MObject& oConstraint, const std::vector<double>& weights, MDagModifier& dagMod)
{
	MStatus status;
	MPlug pDrivers(oConstraint, aDrivers);
	if (weights.size() != pDrivers.numElements())
	{
		MGlobal::displayError(MString("Constraint ") + MFnDependencyNode(oConstraint).name() + " has " + pDrivers.numElements()
			+ " drivers, so it takes that many weights, not " + static_cast<unsigned int>(weights.size()) + ".");
		return MStatus::kFailure;
	}
	for (const double weight : weights)
	{
		if (!(weight >= 0.0 && weight <= 1.0))
		{
			MGlobal::displayError("A driver weight must be between 0 and 1.");
			return MStatus::kFailure;
		}
	}

	status = holdControl(oConstraint, weights, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// A weight driven by a control's channel is written on the channel, and a plain one on the node.
	for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
	{
		MPlug pWeight = pDrivers.elementByPhysicalIndex(e).child(aDriverWeight);
		const MPlug pSource = pWeight.source();
		status = dagMod.newPlugValueDouble(pSource.isNull() ? pWeight : pSource, weights[e]);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}

	return dagMod.doIt();
}

// ------------------------------------------------------------------
// Extending after the build
// ------------------------------------------------------------------
MStatus RigConstraintNode::addDriver(const MObject& oConstraint, const ConstraintDriverInfo& driver, MDagModifier& dagMod)
{
	MStatus status;
	MObject oControl;
	if (!findConstraintControl(oConstraint, oControl))
	{
		MGlobal::displayError(MString("The constraint ") + MFnDependencyNode(oConstraint).name() + " feeds no control's child plug.");
		return MStatus::kFailure;
	}
	if (driver.oModule == RigTraversal::getNodeModule(oControl))
	{
		MGlobal::displayError(MString("A module cannot drive its own child plug: ") + driver.label.c_str());
		return MStatus::kFailure;
	}
	if (!(driver.weight >= 0.0 && driver.weight <= 1.0))
	{
		MGlobal::displayError(MString("The weight of driver ") + driver.label.c_str() + " must be between 0 and 1.");
		return MStatus::kFailure;
	}

	// The control's child plug, to ask whether the driver already depends on it.
	MObject oControlModule;
	unsigned int plugIndex = 0;
	status = RigModuleNodeBase::resolveControlChildPlug(oControl, oControlModule, plugIndex);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MPlug pPlugParentMatrix;
	MPlug pPlugParentRest;
	status = RigModuleNodeBase::getChildPlugMatrixPlugs(oControlModule, plugIndex, pPlugParentMatrix, pPlugParentRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	std::string loopReason;
	if (wouldLoop(driver, pPlugParentMatrix, loopReason))
	{
		MGlobal::displayError(MString("Constraint ") + MFnDependencyNode(oConstraint).name() + ": " + loopReason.c_str() + ".");
		return MStatus::kFailure;
	}

	MFnDependencyNode fnControl(oControl);
	MPlug pDrivers(oConstraint, aDrivers);
	const unsigned int count = pDrivers.numElements();
	std::vector<double> weights;
	std::vector<std::string> labels;
	for (unsigned int e = 0; e < count; ++e)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(e);
		weights.push_back(pDriver.child(aDriverWeight).asDouble());
		labels.push_back(pDriver.child(aDriverLabel).asString().asChar());
	}

	// A single driver has no channel yet, so the first driver gets one when the second arrives. A channel rests at the weight the driver
	// has when it joins, as at creation.
	std::vector<std::string> channelNames;
	std::vector<double> channelRests;
	if (count == 1)
	{
		channelNames.push_back(driverWeightChannelName(labels[0]));
		channelRests.push_back(weights[0]);
	}
	channelNames.push_back(driverWeightChannelName(driver.label));
	channelRests.push_back(driver.weight);
	for (std::size_t i = 0; i < channelNames.size(); ++i)
	{
		if (fnControl.hasAttribute(channelNames[i].c_str()) || std::find(channelNames.begin(), channelNames.begin() + i, channelNames[i]) != channelNames.begin() + i)
		{
			MGlobal::displayError(MString("The weight channel ") + channelNames[i].c_str() + " (from the driver label '" + driver.label.c_str()
				+ "') is already on " + fnControl.name() + ". Give the driver a label of its own.");
			return MStatus::kFailure;
		}
	}

	// STAGE 1: the channels must exist in the scene before they can be wired.
	for (std::size_t i = 0; i < channelNames.size(); ++i)
	{
		status = RigPoseScene::addDoubleChannel(oControl, channelNames[i].c_str(), channelRests[i], 0.0, 1.0, false, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// STAGE 2: the new driver joins at weight 0, so the control's parent delta does not change yet.
	MPlug pNew = pDrivers.elementByLogicalIndex(count, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MPlug pNewMatrix = pNew.child(aDriverMatrix);
	MPlug pNewRest = pNew.child(aDriverRest);
	MPlug pNewLabel = pNew.child(aDriverLabel);
	status = dagMod.connect(getDriverMatrixPlug(driver), pNewMatrix);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	DagUtils::setMatrixPlug(pNewRest, driver.mRestWorld, dagMod);
	dagMod.newPlugValueString(pNewLabel, MString(driver.label.c_str()));

	const MPlug pNewChannel = fnControl.findPlug(channelNames.back().c_str(), false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	dagMod.newPlugValueDouble(pNewChannel, 0.0);
	status = dagMod.connect(pNewChannel, pNew.child(aDriverWeight));
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (count == 1)
	{
		const MPlug pFirstChannel = fnControl.findPlug(channelNames.front().c_str(), false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		dagMod.newPlugValueDouble(pFirstChannel, weights[0]);
		status = dagMod.connect(pFirstChannel, pDrivers.elementByPhysicalIndex(0).child(aDriverWeight));
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Now the weight it joins with, held by the control's own values.
	weights.push_back(driver.weight);
	return matchToWeights(oConstraint, weights, dagMod);
}

MStatus RigConstraintNode::removeLastDriver(const MObject& oConstraint, MDagModifier& dagMod)
{
	MStatus status;
	MPlug pDrivers(oConstraint, aDrivers);
	const unsigned int count = pDrivers.numElements();
	if (count < 2)
	{
		MGlobal::displayError(MString("The constraint ") + MFnDependencyNode(oConstraint).name() + " has one driver, and a constraint keeps at least one.");
		return MStatus::kFailure;
	}
	MObject oControl;
	if (!findConstraintControl(oConstraint, oControl))
	{
		MGlobal::displayError(MString("The constraint ") + MFnDependencyNode(oConstraint).name() + " feeds no control's child plug.");
		return MStatus::kFailure;
	}

	std::vector<double> weights;
	for (unsigned int e = 0; e < count; ++e)
	{
		weights.push_back(pDrivers.elementByPhysicalIndex(e).child(aDriverWeight).asDouble());
	}

	// The control keeps its world matrix through the blend without the last driver, which is the blend with its weight at 0. That weight
	// is not written: it goes with the driver, and an undo brings back the channel with the value it had.
	const double keptWeight = weights.front();
	weights.back() = 0.0;
	status = holdControl(oConstraint, weights, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The channels to delete: the last driver's, and the first's too when one driver is left, since a single driver's weight is not keyable.
	std::vector<MPlug> channels;
	const MPlug pLast = pDrivers.elementByPhysicalIndex(count - 1);
	const MPlug pLastChannel = pLast.child(aDriverWeight).source();
	if (!pLastChannel.isNull())
	{
		channels.push_back(pLastChannel);
	}
	if (count == 2)
	{
		MPlug pKeptWeight = pDrivers.elementByPhysicalIndex(0).child(aDriverWeight);
		const MPlug pKeptChannel = pKeptWeight.source();
		if (!pKeptChannel.isNull())
		{
			status = dagMod.disconnect(pKeptChannel, pKeptWeight);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			dagMod.newPlugValueDouble(pKeptWeight, keptWeight);
			channels.push_back(pKeptChannel);
		}
	}

	// The element goes with its connections. Its channel's keys are disconnected first so the attribute can be removed.
	for (const MPlug& pChannel : channels)
	{
		const MPlug pKeys = pChannel.source();
		if (!pKeys.isNull())
		{
			status = dagMod.disconnect(pKeys, pChannel);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	status = dagMod.removeMultiInstance(pLast, true);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (const MPlug& pChannel : channels)
	{
		MObject oChannel = pChannel.attribute();
		status = dagMod.removeAttribute(oControl, oChannel);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return dagMod.doIt();
}

// ------------------------------------------------------------------
// Reading
// ------------------------------------------------------------------
void RigConstraintNode::getReport(const MObject& oConstraint, ConstraintReport& outReport)
{
	outReport = ConstraintReport();
	outReport.constraint = MFnDependencyNode(oConstraint).name().asChar();

	MObject oControl;
	if (findConstraintControl(oConstraint, oControl))
	{
		outReport.control = MFnDependencyNode(oControl).name().asChar();
	}
	const short type = MPlug(oConstraint, aConstraintType).asShort();
	if (type >= 0 && type < static_cast<short>(ConstraintTypes::All.size()))
	{
		outReport.type = ConstraintTypes::All[type];
	}

	MPlug pDrivers(oConstraint, aDrivers);
	for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(e);
		ConstraintReportDriver driver;
		driver.label = pDriver.child(aDriverLabel).asString().asChar();
		driver.weight = pDriver.child(aDriverWeight).asDouble();
		const MPlug pSource = pDriver.child(aDriverMatrix).source();
		if (!pSource.isNull())
		{
			driver.source = MFnDependencyNode(pSource.node()).name().asChar();
			driver.isControl = MFnDependencyNode(pSource.node()).typeId() == RigControlNode::id;
		}
		outReport.drivers.push_back(driver);
	}
}

void RigConstraintNode::getRigConstraints(const MObject& oRigRoot, std::vector<ConstraintReport>& outReports)
{
	outReports.clear();
	const MPlug pConstraints = MFnDependencyNode(oRigRoot).findPlug(RigAttr::Constraints, false);
	for (unsigned int e = 0; e < pConstraints.numElements(); ++e)
	{
		MPlugArray pSources;
		// The rig root's slot is the source of the constraint's rigRoot message.
		pConstraints.elementByPhysicalIndex(e).connectedTo(pSources, false, true);
		for (unsigned int s = 0; s < pSources.length(); ++s)
		{
			ConstraintReport report;
			getReport(pSources[s].node(), report);
			outReports.push_back(report);
		}
	}

	// Then the drivers given to a control with no child plug, which have no node.
	SlotOverrideScene::getRigReports(oRigRoot, outReports);
}
