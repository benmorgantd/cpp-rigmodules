#include "maya/nodes/Constraints.h"
#include "core/Constants.h"
#include "core/RigTemplateValidation.h"
#include "core/SwingTwist.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <cmath>
#include <unordered_map>

#include <maya/MArrayDataHandle.h>
#include <maya/MFnCompoundAttribute.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>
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
	const MMatrix& mDriverDelta,
	double weight)
{
	// The delta of a control that only follows its parent is the parent's own motion, for every type.
	if (weight <= 0.0)
	{
		return mParentDelta;
	}
	if (weight < 1.0)
	{
		// Blended as world matrices, so the pivot moves in a straight line between the two results. Blending the deltas would
		// rotate the pivot's offset from the origin by the blended rotation too.
		const MMatrix mFull = mChildRest * computeDelta(type, mChildRest, mParentDelta, mDriverDelta);
		return mChildRest.inverse() * MathUtils::blendMatrices(mChildRest * mParentDelta, mFull, weight);
	}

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

MTypeId RigConstraintNode::id(0x00218E);

MObject RigConstraintNode::aDrivers;
MObject RigConstraintNode::aDriverMatrix;
MObject RigConstraintNode::aDriverRest;
MObject RigConstraintNode::aDriverLabel;
MObject RigConstraintNode::aActiveDriver;
MObject RigConstraintNode::aConstraintType;
MObject RigConstraintNode::aConstraintWeight;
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

	aDrivers = cAttr.create(ConstraintAttr::Drivers, ConstraintAttr::Drivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	cAttr.addChild(aDriverMatrix);
	cAttr.addChild(aDriverRest);
	cAttr.addChild(aDriverLabel);
	cAttr.setArray(true);
	cAttr.setUsesArrayDataBuilder(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aDrivers));

	// An int (not an enum attribute) so the number of drivers can grow after creation.
	aActiveDriver = nAttr.create(ConstraintAttr::ActiveDriver, ConstraintAttr::ActiveDriver, MFnNumericData::kInt, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setStorable(true);
	nAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aActiveDriver));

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

	// Rig-builder data, not an animator channel: not keyable, so it stays out of poses and animation.
	aConstraintWeight = nAttr.create(ConstraintAttr::ConstraintWeight, ConstraintAttr::ConstraintWeight, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(0.0);
	nAttr.setMax(1.0);
	nAttr.setStorable(true);
	nAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aConstraintWeight));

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
	attributeAffects(aActiveDriver, aOutParentMatrix);
	attributeAffects(aConstraintType, aOutParentMatrix);
	attributeAffects(aConstraintWeight, aOutParentMatrix);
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
	const int activeDriver = data.inputValue(aActiveDriver, &status).asInt();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const int type = data.inputValue(aConstraintType, &status).asShort();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const double weight = data.inputValue(aConstraintWeight, &status).asDouble();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MArrayDataHandle hDrivers = data.inputArrayValue(aDrivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MMatrix mDriverDelta = MMatrix::identity;
	if (weight > 0.0 && activeDriver >= 0 && hDrivers.jumpToElement(static_cast<unsigned int>(activeDriver)) == MStatus::kSuccess)
	{
		MDataHandle hDriver = hDrivers.inputValue(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		const MMatrix mWorld = hDriver.child(aDriverMatrix).asMatrix();
		const MMatrix mRest = hDriver.child(aDriverRest).asMatrix();
		mDriverDelta = MathUtils::computeDeltaFromRest(mRest, mWorld);
	}

	MMatrix mOut = mDriverDelta;
	if (type != kParentType || weight < 1.0)
	{
		const MMatrix mParentDelta = MathUtils::computeDeltaFromRest(
			data.inputValue(aParentRest).asMatrix(), data.inputValue(aParentMatrix).asMatrix());
		mOut = computeDelta(type, data.inputValue(aChildRest).asMatrix(), mParentDelta, mDriverDelta, weight);
	}

	data.outputValue(aOutParentMatrix).setMMatrix(mOut);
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
	if (args.initialDriver >= args.drivers.size())
	{
		MGlobal::displayError("Initial driver index is out of range.");
		return MStatus::kFailure;
	}

	MFnDependencyNode fnControl(args.oControl);
	if (fnControl.hasAttribute(RigAttr::ControlSpace))
	{
		MGlobal::displayError(MString("Control already has a space attribute: ") + fnControl.name());
		return MStatus::kFailure;
	}

	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		// A module driving its own child plug is a DG cycle.
		if (driver.oModule == args.oModule)
		{
			MGlobal::displayError(MString("A module cannot drive its own child plug: ") + driver.label.c_str());
			return MStatus::kFailure;
		}
	}

	if (args.type < 0 || args.type >= static_cast<int>(ConstraintTypes::All.size()))
	{
		MGlobal::displayError("Unknown constraint type index.");
		return MStatus::kFailure;
	}

	if (!(args.constraintWeight >= 0.0 && args.constraintWeight <= 1.0))
	{
		MGlobal::displayError("constraintWeight must be between 0 and 1.");
		return MStatus::kFailure;
	}

	bool createEnumAttr = args.drivers.size() > 1;

	MPlug pPlugParentMatrix;
	MPlug pPlugParentRest;
	status = RigModuleNodeBase::getChildPlugMatrixPlugs(args.oModule, args.plugIndex, pPlugParentMatrix, pPlugParentRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The plug's parentStructure parent. The constraint takes it over, so Orient and Point can still read it.
	const MPlug pParentSource = pPlugParentMatrix.source();
	const MMatrix mParentRest = DagUtils::getMatrixFromPlug(pPlugParentRest);
	if ((args.type != kParentType || args.constraintWeight < 1.0) && pParentSource.isNull())
	{
		// Unreachable from a template, where every child plug has a parent (layout_00_M_MOD.end by default).
		// A Parent constraint below full weight follows the parent too.
		MGlobal::displayError(MString("A ") + ConstraintTypes::All[args.type] + " constraint takes the rest of its transform from the child plug's parent (a Parent one only below constraintWeight 1), and "
			+ fnControl.name() + "'s child plug has no parent connected.");
		return MStatus::kFailure;
	}

	MMatrix mChildRest;
	status = RigTraversal::getControlRestWorld(args.oControl, mChildRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Before the constraint exists, the plug's delta is its parent's motion.
	const MMatrix mCurrentDelta = MathUtils::computeDeltaFromRest(mParentRest, DagUtils::getMatrixFromPlug(pPlugParentMatrix));

	const ConstraintDriverInfo& initialDriver = args.drivers[args.initialDriver];
	const MMatrix mInitialDriverDelta = computeDelta(args.type, mChildRest, mCurrentDelta, MathUtils::computeDeltaFromRest(
		initialDriver.mRestWorld,
		DagUtils::getMatrixFromPlug(RigModuleNodeBase::getSocketMatrixPlug(initialDriver.oModule, initialDriver.socketIndex))),
		args.constraintWeight);

	// STAGE 1: the constraint node and the control's enum. The enum must exist in the scene before it can be wired.
	MObject oConstraint = dagMod.MDGModifier::createNode(RigConstraintNode::id);
	dagMod.renameNode(oConstraint, args.name.c_str());

	if (createEnumAttr)
	{
		std::vector<std::string> labels;
		for (const ConstraintDriverInfo& driver : args.drivers)
		{
			labels.push_back(driver.label);
		}
		// The mirrored constraint lists its drivers in the same order, so the index copies across.
		status = RigPoseScene::addEnumChannel(args.oControl, RigAttr::ControlSpace, labels, static_cast<short>(args.initialDriver), false, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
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

		status = dagMod.connect(RigModuleNodeBase::getSocketMatrixPlug(driver.oModule, driver.socketIndex), pDriverMatrix);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		DagUtils::setMatrixPlug(pDriverRest, driver.mRestWorld, dagMod);
		dagMod.newPlugValueString(pDriverLabel, MString(driver.label.c_str()));
	}

	// On a posed rig the control would move to its new parent. Keep it in place through its own values.
	// At rest both deltas are identity and this writes nothing.
	status = RigPoseScene::matchControlToNewDelta(args.oControl, mCurrentDelta, mInitialDriverDelta, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MPlug pActiveDriver(oConstraint, aActiveDriver);
	if (createEnumAttr)
	{
		MPlug pControlSpace = fnControl.findPlug(RigAttr::ControlSpace, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.connect(pControlSpace, pActiveDriver);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	else
	{
		dagMod.newPlugValueInt(pActiveDriver, static_cast<int>(args.initialDriver));
	}

	dagMod.newPlugValueShort(MPlug(oConstraint, aConstraintType), static_cast<short>(args.type));
	dagMod.newPlugValueDouble(MPlug(oConstraint, aConstraintWeight), args.constraintWeight);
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
		const RigModuleBuildResult* pTargetModule = nullptr;
		const RigModuleChildPlugInfo* pChildPlug = nullptr;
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

		ConstraintBuildArgs args;
		args.name = constraintData.name;
		args.type = type;
		args.constraintWeight = constraintData.constraintWeight;
		args.oControl = pChildPlug->oTransform;
		args.oModule = pTargetModule->moduleNode;
		args.plugIndex = pChildPlug->plugIndex;
		args.oRigRoot = oRigRoot;

		// Drivers resolve through the build results, the same way pass 2 resolves parents.
		double bestWeight = 0.0;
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
			args.drivers.push_back(driver);

			if (driverData.weight > bestWeight)
			{
				bestWeight = driverData.weight;
				args.initialDriver = i;
			}
		}

		MObject oConstraint;
		if (!driversValid || !createConstraint(args, dagMod, oConstraint))
		{
			MGlobal::displayError(MString("Failed to build constraint: ") + constraintData.name.c_str());
			anyFailed = true;
		}
	}

	return anyFailed ? MStatus::kFailure : MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Reading a control's space switch
// ------------------------------------------------------------------
bool RigConstraintNode::getControlSpace(const MObject& oControl, ControlSpace& outSpace, MObject* pOutConstraint)
{
	MStatus status;
	MFnDependencyNode fnControl(oControl);
	MPlug pSpace = fnControl.findPlug(RigAttr::ControlSpace, false, &status);
	if (!status)
	{
		return false;
	}

	// The enum drives the constraint's activeDriver, which is how the two are found from each other.
	MPlugArray pDestinations;
	pSpace.destinations(pDestinations, &status);
	for (unsigned int i = 0; i < pDestinations.length(); ++i)
	{
		const MObject oConstraint = pDestinations[i].node();
		if (MFnDependencyNode(oConstraint).typeId() != id || pDestinations[i].attribute() != aActiveDriver)
		{
			continue;
		}

		if (pOutConstraint)
		{
			*pOutConstraint = oConstraint;
		}
		outSpace.constraint = MFnDependencyNode(oConstraint).name().asChar();
		outSpace.module.clear();
		outSpace.labels.clear();
		MPlug pDrivers(oConstraint, aDrivers);
		for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
		{
			outSpace.labels.push_back(pDrivers.elementByPhysicalIndex(e).child(aDriverLabel).asString().asChar());
		}
		outSpace.current = pSpace.asShort();
		return true;
	}
	return false;
}

// ------------------------------------------------------------------
// Switching
// ------------------------------------------------------------------
MStatus RigConstraintNode::matchSwitchSpace(const MObject& oConstraint, unsigned int newDriver, MDagModifier& dagMod)
{
	MStatus status;
	MPlug pDrivers(oConstraint, aDrivers);

	MPlug pNewDriver;
	for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
	{
		MPlug pElement = pDrivers.elementByPhysicalIndex(e);
		if (pElement.logicalIndex() == newDriver)
		{
			pNewDriver = pElement;
			break;
		}
	}
	if (pNewDriver.isNull())
	{
		MGlobal::displayError("Constraint has no driver at that index.");
		return MStatus::kFailure;
	}

	// D_old: what the module is receiving right now (evaluates with the current active driver).
	MPlug pOut(oConstraint, aOutParentMatrix);
	const MMatrix mOld = DagUtils::getMatrixFromPlug(pOut);

	// D_new: what the module will receive from the new driver, built the way compute builds it.
	const MMatrix mParentDelta = MathUtils::computeDeltaFromRest(
		DagUtils::getMatrixFromPlug(MPlug(oConstraint, aParentRest)),
		DagUtils::getMatrixFromPlug(MPlug(oConstraint, aParentMatrix)));
	const MMatrix mNewDelta = computeDelta(
		MPlug(oConstraint, aConstraintType).asShort(),
		DagUtils::getMatrixFromPlug(MPlug(oConstraint, aChildRest)),
		mParentDelta,
		MathUtils::computeDeltaFromRest(
			DagUtils::getMatrixFromPlug(pNewDriver.child(aDriverRest)),
			DagUtils::getMatrixFromPlug(pNewDriver.child(aDriverMatrix))),
		MPlug(oConstraint, aConstraintWeight).asDouble());

	// The control hosts the space enum that drives activeDriver. A constraint without one has a single driver,
	// so its delta never changes and there is nothing to match.
	MPlug pActive(oConstraint, aActiveDriver);
	MPlug pSource = pActive.source();
	if (!pSource.isNull())
	{
		status = RigPoseScene::matchControlToNewDelta(pSource.node(), mOld, mNewDelta, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		dagMod.newPlugValueShort(pSource, static_cast<short>(newDriver));
	}
	else if (!mOld.isEquivalent(mNewDelta))
	{
		MGlobal::displayError("Constraint has no space enum, so the control to match can't be found.");
		return MStatus::kFailure;
	}
	else
	{
		dagMod.newPlugValueInt(pActive, static_cast<int>(newDriver));
	}

	return dagMod.doIt();
}
