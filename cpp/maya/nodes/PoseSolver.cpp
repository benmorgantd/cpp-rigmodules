#include "maya/nodes/PoseSolver.h"
#include "core/JsonUtils.h"
#include "core/PoseFixups.h"
#include "core/PoseSolverConfig.h"
#include "maya/shared/Utilities.h"

#include <algorithm>

#include <maya/MArrayDataBuilder.h>
#include <maya/MArrayDataHandle.h>
#include <maya/MFnCompoundAttribute.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>

MTypeId RigPoseSolverNode::id(0x00219A);

MObject RigPoseSolverNode::aMode;
MObject RigPoseSolverNode::aKernel;
MObject RigPoseSolverNode::aMetric;
MObject RigPoseSolverNode::aRadius;
MObject RigPoseSolverNode::aTranslationScale;
MObject RigPoseSolverNode::aDrivers;
MObject RigPoseSolverNode::aDriverId;
MObject RigPoseSolverNode::aDriverMatrix;
MObject RigPoseSolverNode::aDriverRest;
MObject RigPoseSolverNode::aDriverSpaceMatrix;
MObject RigPoseSolverNode::aDriverSpaceRest;
MObject RigPoseSolverNode::aDriverSpaceId;
MObject RigPoseSolverNode::aDriverValue;
MObject RigPoseSolverNode::aDriverWeight;
MObject RigPoseSolverNode::aTargetIds;
MObject RigPoseSolverNode::aPoseData;
MObject RigPoseSolverNode::aWeights;
MObject RigPoseSolverNode::aFixupMatrices;
MObject RigPoseSolverNode::aRigRoot;

RigPoseSolverNode::RigPoseSolverNode()
{
}
RigPoseSolverNode::~RigPoseSolverNode()
{
}

void* RigPoseSolverNode::creator()
{
	return new RigPoseSolverNode();
}

MStatus RigPoseSolverNode::initialize()
{
	MStatus status;
	MFnMatrixAttribute mAttr;
	MFnNumericAttribute nAttr;
	MFnTypedAttribute tAttr;
	MFnEnumAttribute eAttr;
	MFnCompoundAttribute cAttr;
	MFnMessageAttribute msgAttr;

	// Rig-builder data (the template's poseSolvers entry), not animator channels: not keyable, so they stay out of poses. These helpers
	// create and configure an attribute only: the caller adds it, because the driver's children are added to their compound instead.
	const auto addEnum = [&](MObject& oAttr, const char* name, const auto& names)
	{
		oAttr = eAttr.create(name, name, 0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(names[i], static_cast<short>(i)));
		}
		eAttr.setStorable(true);
		eAttr.setKeyable(false);
		return status;
	};
	CHECK_MSTATUS_AND_RETURN_IT(addEnum(aMode, PoseSolverAttr::Mode, PoseSolverModes::All));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aMode));
	CHECK_MSTATUS_AND_RETURN_IT(addEnum(aKernel, PoseSolverAttr::Kernel, PoseSolverKernels::All));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aKernel));
	CHECK_MSTATUS_AND_RETURN_IT(addEnum(aMetric, PoseSolverAttr::Metric, PoseSolverMetrics::All));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aMetric));

	const auto addSetting = [&](MObject& oAttr, const char* name, double defaultValue, double minimum, double maximum)
	{
		oAttr = nAttr.create(name, name, MFnNumericData::kDouble, defaultValue, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nAttr.setMin(minimum);
		nAttr.setMax(maximum);
		nAttr.setStorable(true);
		nAttr.setKeyable(false);
		return status;
	};
	CHECK_MSTATUS_AND_RETURN_IT(addSetting(aRadius, PoseSolverAttr::Radius, 0.0, 0.0, 1.0e6));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aRadius));
	CHECK_MSTATUS_AND_RETURN_IT(addSetting(aTranslationScale, PoseSolverAttr::TranslationScale, 1.0, 1.0e-6, 1.0e6));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aTranslationScale));

	const auto addString = [&](MObject& oAttr, const char* name)
	{
		oAttr = tAttr.create(name, name, MFnData::kString, MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		tAttr.setStorable(true);
		return status;
	};
	const auto addMatrix = [&](MObject& oAttr, const char* name, bool storable)
	{
		oAttr = mAttr.create(name, name, MFnMatrixAttribute::kDouble, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		mAttr.setStorable(storable);
		mAttr.setArray(false);
		return status;
	};

	CHECK_MSTATUS_AND_RETURN_IT(addString(aDriverId, PoseSolverAttr::DriverId));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aDriverMatrix, PoseSolverAttr::DriverMatrix, false));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aDriverRest, PoseSolverAttr::DriverRest, true));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aDriverSpaceMatrix, PoseSolverAttr::DriverSpaceMatrix, false));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aDriverSpaceRest, PoseSolverAttr::DriverSpaceRest, true));
	CHECK_MSTATUS_AND_RETURN_IT(addString(aDriverSpaceId, PoseSolverAttr::DriverSpaceId));
	aDriverValue = nAttr.create(PoseSolverAttr::DriverValue, PoseSolverAttr::DriverValue, MFnNumericData::kDouble, 0.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	aDriverWeight = nAttr.create(PoseSolverAttr::DriverWeight, PoseSolverAttr::DriverWeight, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(1.0e-6);
	nAttr.setStorable(true);
	nAttr.setKeyable(false);

	aDrivers = cAttr.create(PoseSolverAttr::Drivers, PoseSolverAttr::Drivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	// aDriverSpaceId is a label that compute never reads, so it has no attributeAffects.
	const MObject driverChildren[]{ aDriverId, aDriverMatrix, aDriverRest, aDriverSpaceMatrix, aDriverSpaceRest, aDriverSpaceId, aDriverValue, aDriverWeight };
	for (const MObject& oChild : driverChildren)
	{
		CHECK_MSTATUS_AND_RETURN_IT(cAttr.addChild(oChild));
	}
	cAttr.setArray(true);
	cAttr.setUsesArrayDataBuilder(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aDrivers));

	CHECK_MSTATUS_AND_RETURN_IT(addString(aTargetIds, PoseSolverAttr::TargetIds));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aTargetIds));
	CHECK_MSTATUS_AND_RETURN_IT(addString(aPoseData, PoseSolverAttr::PoseData));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aPoseData));

	aWeights = nAttr.create(PoseSolverAttr::Weights, PoseSolverAttr::Weights, MFnNumericData::kDouble, 0.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setArray(true);
	nAttr.setUsesArrayDataBuilder(true);
	nAttr.setWritable(false);
	nAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aWeights));

	CHECK_MSTATUS_AND_RETURN_IT(addMatrix(aFixupMatrices, PoseSolverAttr::FixupMatrices, false));
	mAttr.setArray(true);   // still the attribute just created: addMatrix does not add it to the node
	mAttr.setUsesArrayDataBuilder(true);
	mAttr.setWritable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aFixupMatrices));

	aRigRoot = msgAttr.create(PoseSolverAttr::RigRoot, PoseSolverAttr::RigRoot, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aRigRoot));

	// AFFECTS RELATIONSHIPS: every input reaches both outputs, since a fixup is the weights blended.
	const MObject* inputs[]{ &aMode, &aKernel, &aMetric, &aRadius, &aTranslationScale, &aDrivers, &aDriverId, &aDriverMatrix, &aDriverRest,
		&aDriverSpaceMatrix, &aDriverSpaceRest, &aDriverValue, &aDriverWeight, &aTargetIds, &aPoseData };
	for (const MObject* oInput : inputs)
	{
		if (oInput != &aTargetIds)
		{
			CHECK_MSTATUS_AND_RETURN_IT(attributeAffects(*oInput, aWeights));
		}
		CHECK_MSTATUS_AND_RETURN_IT(attributeAffects(*oInput, aFixupMatrices));
	}

	return MStatus::kSuccess;
}

// A change to anything the solve is built from means it has to be built again. A live driver value is not one of them.
MStatus RigPoseSolverNode::setDependentsDirty(const MPlug& plugBeingDirtied, MPlugArray& affectedPlugs)
{
	fSolveDirty = true;
	const MObject oAttr = plugBeingDirtied.attribute();
	const MObject* configAttrs[]{ &aMode, &aKernel, &aMetric, &aRadius, &aTranslationScale, &aDriverId, &aDriverWeight, &aTargetIds, &aPoseData };
	for (const MObject* oConfig : configAttrs)
	{
		if (oAttr == *oConfig)
		{
			fNeedsConfigure = true;
			break;
		}
	}
	return MPxNode::setDependentsDirty(plugBeingDirtied, affectedPlugs);
}

// The driver's world in the space's local frame, against the same at rest. With no space both are identity (an unconnected matrix
// and its stored rest), and this is rest^-1 * world.
MMatrix RigPoseSolverNode::driverMotion(const MMatrix& mWorld, const MMatrix& mRest, const MMatrix& mSpaceWorld, const MMatrix& mSpaceRest)
{
	const MMatrix mLocal = mWorld * mSpaceWorld.inverse();
	const MMatrix mLocalRest = mRest * mSpaceRest.inverse();
	return mLocalRest.inverse() * mLocal;
}

void RigPoseSolverNode::configure(MDataBlock& data)
{
	fNeedsConfigure = false;
	fValid = false;
	fStatus.clear();
	fPoseCount = 0;
	fFixupVectors.clear();

	// Targets first: the fixup outputs exist (as the identity) even when the poses are bad.
	std::vector<std::string> targetIds;
	std::string error;
	const std::string targetText = data.inputValue(aTargetIds).asString().asChar();
	if (!targetText.empty() && !JsonUtils::readJsonString(targetText, targetIds, error))
	{
		fStatus = "targetIds: " + error;
		targetIds.clear();
	}
	fTargetCount = targetIds.size();

	std::vector<std::string> driverIds;
	std::vector<double> driverWeights;
	MArrayDataHandle hDrivers = data.inputArrayValue(aDrivers);
	for (unsigned int d = 0; d < hDrivers.elementCount(); ++d)
	{
		hDrivers.jumpToArrayElement(d);
		MDataHandle hDriver = hDrivers.inputValue();
		driverIds.push_back(hDriver.child(aDriverId).asString().asChar());
		driverWeights.push_back(hDriver.child(aDriverWeight).asDouble());
	}
	fDriverCount = driverIds.size();

	const int mode = data.inputValue(aMode).asShort();
	fFloatMode = mode == PoseSolverModes::FloatIndex;

	PoseSet poses;
	const std::string poseText = data.inputValue(aPoseData).asString().asChar();
	if (!poseText.empty() && !PoseSet::fromJsonText(poseText, poses, error))
	{
		fStatus = "poseData: " + error;
		poses = PoseSet();
	}
	fPoseCount = poses.poses.size();

	fWeights.assign(fPoseCount, 0.0);
	fFixups.assign(fTargetCount, MMatrix::identity);
	fInputs.assign(fFloatMode ? fDriverCount : fDriverCount * 16, 0.0);

	if (!fStatus.empty())
	{
		return;
	}

	const RbfSolve::Settings settings = PoseSolverConfig::makeSettings(mode, data.inputValue(aKernel).asShort(),
		data.inputValue(aMetric).asShort(), data.inputValue(aRadius).asDouble(), data.inputValue(aTranslationScale).asDouble());
	if (!fSolver.configure(poses, driverIds, driverWeights, settings, error))
	{
		fStatus = error;
		return;
	}

	fFixupVectors = PoseFixups::fixupVectors(poses, targetIds);
	fValid = true;
}

void RigPoseSolverNode::evaluate(MDataBlock& data, MArrayDataHandle& hDrivers)
{
	if (!fValid)
	{
		return;
	}

	// The same physical order configure() read the drivers in, so a sparse array reads the same elements in both.
	for (std::size_t d = 0; d < fDriverCount; ++d)
	{
		if (!hDrivers.jumpToArrayElement(static_cast<unsigned int>(d)))
		{
			continue;
		}
		MDataHandle hDriver = hDrivers.inputValue();
		if (fFloatMode)
		{
			fInputs[d] = hDriver.child(aDriverValue).asDouble();
			continue;
		}

		// The driver's motion since rest in its space's frame: the driver's world in the space's local frame, against the same at rest.
		// With no space both are identity, and this is rest^-1 * world.
		const MMatrix mMotion = driverMotion(hDriver.child(aDriverMatrix).asMatrix(), hDriver.child(aDriverRest).asMatrix(),
			hDriver.child(aDriverSpaceMatrix).asMatrix(), hDriver.child(aDriverSpaceRest).asMatrix());
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				fInputs[d * 16 + static_cast<std::size_t>(4 * r + c)] = mMotion[r][c];
			}
		}
	}

	fSolver.evaluate(fInputs.data(), fWeights.data());

	// At rest no pose has weight, and the blend of nothing is the identity: skip the exp, sin and cos of the conversion.
	const bool anyWeight = std::any_of(fWeights.begin(), fWeights.end(), [](double weight)
	{
		return weight != 0.0;
	});
	for (std::size_t t = 0; t < fTargetCount; ++t)
	{
		if (!anyWeight)
		{
			fFixups[t] = MMatrix::identity;
			continue;
		}
		const FixupBlend::Vector9 blended = FixupBlend::blend(fWeights.data(), fFixupVectors.data() + t * fPoseCount, fPoseCount);
		fFixups[t] = MMatrix(FixupBlend::toMatrix(blended).m);
	}
}

void RigPoseSolverNode::writeWeights(MDataBlock& data) const
{
	MArrayDataHandle hWeights = data.outputArrayValue(aWeights);
	if (hWeights.elementCount() == fPoseCount)
	{
		for (unsigned int i = 0; i < fPoseCount; ++i)
		{
			hWeights.jumpToArrayElement(i);
			hWeights.outputValue().setDouble(fWeights[i]);
		}
	}
	else
	{
		MArrayDataBuilder builder = hWeights.builder();
		for (unsigned int i = 0; i < fPoseCount; ++i)
		{
			builder.addElement(i).setDouble(fWeights[i]);
		}
		hWeights.set(builder);
	}
	hWeights.setAllClean();
}

void RigPoseSolverNode::writeFixups(MDataBlock& data) const
{
	MArrayDataHandle hFixups = data.outputArrayValue(aFixupMatrices);
	if (hFixups.elementCount() == fTargetCount)
	{
		for (unsigned int i = 0; i < fTargetCount; ++i)
		{
			hFixups.jumpToArrayElement(i);
			hFixups.outputValue().setMMatrix(fFixups[i]);
		}
	}
	else
	{
		MArrayDataBuilder builder = hFixups.builder();
		for (unsigned int i = 0; i < fTargetCount; ++i)
		{
			builder.addElement(i).setMMatrix(fFixups[i]);
		}
		hFixups.set(builder);
	}
	hFixups.setAllClean();
}

MStatus RigPoseSolverNode::compute(const MPlug& plug, MDataBlock& data)
{
	const MObject oAttr = plug.attribute();
	if (oAttr != aWeights && oAttr != aFixupMatrices)
	{
		return MStatus::kUnknownParameter;
	}

	// The two outputs share the members below, and a solve is published to the second output through fSolveDirty, so the whole
	// sequence of checking, solving and writing is one critical section. Uncontended, the lock costs nanoseconds.
	const std::lock_guard<std::mutex> lock(fMutex);

	// A driver added or removed changes the array's size without dirtying a plug this node watches (the array plug itself fires on every
	// live driver change, so it is not watched), so the size is compared here.
	// configure() allocates and parses JSON, which compute() otherwise never does: it runs on a change to the poses or settings only.
	MArrayDataHandle hDrivers = data.inputArrayValue(aDrivers);
	const bool needsConfigure = fNeedsConfigure.exchange(false) || hDrivers.elementCount() != fDriverCount;
	if (needsConfigure)
	{
		configure(data);
	}
	// The weights and the fixup matrices come from one solve: whichever output is pulled first runs it, and the other reads its result.
	if (fSolveDirty.exchange(false) || needsConfigure)
	{
		evaluate(data, hDrivers);
	}

	if (oAttr == aWeights)
	{
		writeWeights(data);
	}
	else
	{
		writeFixups(data);
	}
	data.setClean(plug);
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Creation
// ------------------------------------------------------------------
MStatus RigPoseSolverNode::createPoseSolver(const PoseSolverBuildArgs& args, MDagModifier& dagMod, MObject& oOutSolver)
{
	MStatus status;

	if (args.drivers.empty())
	{
		MGlobal::displayError(MString("Pose solver ") + args.name.c_str() + " needs at least one driver.");
		return MStatus::kFailure;
	}

	MObject oSolver = dagMod.MDGModifier::createNode(RigPoseSolverNode::id);
	status = dagMod.renameNode(oSolver, args.name.c_str());
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, aMode), static_cast<short>(args.mode)));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, aKernel), static_cast<short>(args.kernel)));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, aMetric), static_cast<short>(args.metric)));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(MPlug(oSolver, aRadius), args.radius));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(MPlug(oSolver, aTranslationScale), args.translationScale));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, aTargetIds), MString(JsonUtils::writeJsonString(args.targetIds).c_str())));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, aPoseData), MString(args.poseData.c_str())));

	MPlug pDrivers(oSolver, aDrivers);
	for (unsigned int i = 0; i < args.drivers.size(); ++i)
	{
		const PoseSolverDriverArgs& driver = args.drivers[i];
		MPlug pDriver = pDrivers.elementByLogicalIndex(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(pDriver.child(aDriverId), MString(driver.id.c_str())));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pDriver.child(aDriverWeight), driver.weight));
		if (args.mode == PoseSolverModes::FloatIndex)
		{
			status = dagMod.connect(driver.pValue, pDriver.child(aDriverValue));
			CHECK_MSTATUS_AND_RETURN_IT(status);
			continue;
		}

		MPlug pRest = pDriver.child(aDriverRest);
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pRest, driver.mRest, dagMod));
		status = dagMod.connect(driver.pMatrix, pDriver.child(aDriverMatrix));
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (!driver.pSpaceMatrix.isNull())
		{
			MPlug pSpaceRest = pDriver.child(aDriverSpaceRest);
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pSpaceRest, driver.mSpaceRest, dagMod));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(pDriver.child(aDriverSpaceId), MString(driver.spaceId.c_str())));
			status = dagMod.connect(driver.pSpaceMatrix, pDriver.child(aDriverSpaceMatrix));
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}

	// The output arrays' elements exist once their plugs do, so compute writes them in place from the first evaluation.
	MPlug pFixups(oSolver, aFixupMatrices);
	for (unsigned int i = 0; i < args.targetIds.size(); ++i)
	{
		pFixups.elementByLogicalIndex(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}

	if (!args.oRigRoot.isNull())
	{
		MPlug pRigRootSolvers = MFnDependencyNode(args.oRigRoot).findPlug(RigAttr::PoseSolvers, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const unsigned int slot = pRigRootSolvers.evaluateNumElements(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MPlug pSlot = pRigRootSolvers.elementByLogicalIndex(slot, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.connect(pSlot, MPlug(oSolver, aRigRoot));
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}

	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutSolver = oSolver;
	return MStatus::kSuccess;
}
