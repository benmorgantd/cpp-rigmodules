#include "maya/shared/PoseSolverScene.h"
#include "core/Constants.h"
#include "core/JsonUtils.h"
#include "core/PoseSolverConfig.h"
#include "core/StringUtils.h"
#include "maya/nodes/Constraints.h"
#include "maya/nodes/Fixup.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/nodes/RigDrawNode.h"
#include "maya/shared/PushOutScene.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cmath>

#include <maya/MAngle.h>
#include <maya/MFnAttribute.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnIntArrayData.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnStringArrayData.h>
#include <maya/MFnTransform.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MIntArray.h>
#include <maya/MItDependencyNodes.h>
#include <maya/MNamespace.h>
#include <maya/MObjectHandle.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MPxTransform.h>
#include <maya/MSelectionList.h>
#include <maya/MStringArray.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>

namespace
{
	// The control and the plug of a float driver's "control.channel".
	MStatus resolveChannel(const MString& rigNamespace, const std::string& driverId, MPlug& outPlug)
	{
		std::string controlName;
		std::string channelName;
		if (!StringUtils::splitIdentifier(driverId, controlName, channelName))
		{
			MGlobal::displayError(MString("Driver '") + driverId.c_str() + "' must be 'control.channel'.");
			return MStatus::kFailure;
		}
		MObject oControl;
		CHECK_MSTATUS_AND_RETURN_IT(RigTraversal::getRigControl(DagUtils::qualifyName(rigNamespace, controlName), oControl));
		MStatus status;
		outPlug = MFnDependencyNode(oControl).findPlug(channelName.c_str(), false, &status);
		if (!status || outPlug.isNull())
		{
			MGlobal::displayError(MString("Driver '") + driverId.c_str() + "': the control has no channel '" + channelName.c_str() + "'.");
			return MStatus::kFailure;
		}
		return MStatus::kSuccess;
	}

	// The plug of a matrix driver's world matrix and its rest, as a constraint's driver resolves them.
	MStatus resolveMatrix(const MString& rigNamespace, const std::string& driverId, MPlug& outPlug, MMatrix& outRest)
	{
		ConstraintDriverInfo info;
		CHECK_MSTATUS_AND_RETURN_IT(RigConstraintNode::resolveDriver(driverId, rigNamespace, info));
		outPlug = RigConstraintNode::getDriverMatrixPlug(info);
		outRest = info.mRestWorld;
		return MStatus::kSuccess;
	}
}

void PoseSolverScene::checkPoseFiles(const std::vector<RigPoseSolverData>& solvers, const MString& templatePath, ValidationReport& report)
{
	for (std::size_t s = 0; s < solvers.size(); ++s)
	{
		const RigPoseSolverData& solver = solvers[s];
		if (solver.poseFile.empty())
		{
			continue;
		}
		const RigPoseSolverData* pSource = solver.isMirror() ? &solvers[static_cast<std::size_t>(solver.mirrorOf)] : nullptr;
		PoseSet poses;
		std::vector<std::string> warnings;
		std::string error;
		const std::string where = RigTemplateValidation::poseSolverPath(s, solver) + "." + TemplateKey::SolverPoseFile;
		const auto negatesNothing = [](const std::string&)
		{
			return false;
		};
		if (!PoseSolverConfig::poseSetFor(solver, pSource, templatePath.asChar(), negatesNothing, poses, warnings, error))
		{
			report.addError(where, error);
			continue;
		}
		for (const std::string& warning : warnings)
		{
			report.addWarning(where, warning);
		}
	}
}

bool PoseSolverScene::channelNegates(const MString& rigNamespace, const std::string& driverId)
{
	std::string controlName;
	std::string channelName;
	MObject oControl;
	if (!StringUtils::splitIdentifier(driverId, controlName, channelName) || !RigTraversal::getRigControl(DagUtils::qualifyName(rigNamespace, controlName), oControl))
	{
		return false;
	}
	std::vector<RigPoseScene::Channel> channels;
	if (!RigPoseScene::getControlChannels(oControl, channels))
	{
		return false;
	}
	const auto found = std::find_if(channels.begin(), channels.end(), [&channelName](const RigPoseScene::Channel& channel)
		{
			return channel.info.name == channelName;
		});
	return found != channels.end() && found->info.negate;
}

MStatus PoseSolverScene::build(const std::vector<RigPoseSolverData>& solvers, const MString& rigNamespace, const MString& templatePath,
	const MObject& oRigRoot, MDagModifier& dagMod, const std::string* pPoseData)
{
	for (const RigPoseSolverData& solver : solvers)
	{
		const bool isFloat = solver.mode == PoseSolverModes::Float;
		PoseSolverBuildArgs args;
		args.name = solver.name;
		args.mode = enumIndexOf(PoseSolverModes::All, solver.mode);
		args.kernel = enumIndexOf(PoseSolverKernels::All, solver.kernel);
		args.metric = enumIndexOf(PoseSolverMetrics::All, solver.metric);
		args.radius = solver.radius;
		args.translationScale = solver.translationScale;
		args.targetIds = solver.targets;
		args.oRigRoot = oRigRoot;

		std::vector<MPlug> driverPlugs;
		for (const RigPoseSolverDriverData& driver : solver.drivers)
		{
			PoseSolverDriverArgs driverArgs;
			driverArgs.id = driver.source;
			driverArgs.spaceId = driver.space;
			driverArgs.weight = driver.weight;
			if (isFloat)
			{
				CHECK_MSTATUS_AND_RETURN_IT(resolveChannel(rigNamespace, driver.source, driverArgs.pValue));
				driverPlugs.push_back(driverArgs.pValue);
			}
			else
			{
				CHECK_MSTATUS_AND_RETURN_IT(resolveMatrix(rigNamespace, driver.source, driverArgs.pMatrix, driverArgs.mRest));
				driverPlugs.push_back(driverArgs.pMatrix);
				if (!driver.space.empty())
				{
					CHECK_MSTATUS_AND_RETURN_IT(resolveMatrix(rigNamespace, driver.space, driverArgs.pSpaceMatrix, driverArgs.mSpaceRest));
					driverPlugs.push_back(driverArgs.pSpaceMatrix);
				}
			}
			args.drivers.push_back(driverArgs);
		}

		if (pPoseData != nullptr)
		{
			args.poseData = *pPoseData;
		}
		else
		{
			// The pose file, reflected for a mirror. A float driver that mirrors negated is a mirrorNegate channel of the control.
			const RigPoseSolverData* pSource = solver.isMirror() ? &solvers[static_cast<std::size_t>(solver.mirrorOf)] : nullptr;
			PoseSet poses;
			std::vector<std::string> warnings;
			std::string error;
			const auto negatesFloat = [&rigNamespace](const std::string& id)
			{
				return channelNegates(rigNamespace, id);
			};
			if (!PoseSolverConfig::poseSetFor(solver, pSource, templatePath.asChar(), negatesFloat, poses, warnings, error))
			{
				MGlobal::displayError(MString("Pose solver ") + solver.name.c_str() + ": " + error.c_str());
				return MStatus::kFailure;
			}
			for (const std::string& warning : warnings)
			{
				MGlobal::displayWarning(MString("Pose solver ") + solver.name.c_str() + ": " + warning.c_str());
			}
			args.poseData = poses.poses.empty() ? std::string() : poses.toJsonText();
		}

		MObject oSolver;
		CHECK_MSTATUS_AND_RETURN_IT(RigPoseSolverNode::createPoseSolver(args, dagMod, oSolver));

		// One fixup on each target plug. Its name comes from the target, so two plugs of one module have two names.
		for (std::size_t t = 0; t < solver.targets.size(); ++t)
		{
			MObject oModule;
			RigModuleChildPlugInfo plugInfo;
			CHECK_MSTATUS_AND_RETURN_IT(resolveTarget(rigNamespace, solver.targets[t], oModule, plugInfo));
			if (plugInfo.oTransform.isNull())
			{
				MGlobal::displayError(MString("Pose solver target has no control to correct: ") + solver.targets[t].c_str());
				return MStatus::kFailure;
			}

			FixupBuildArgs fixupArgs;
			if (!PoseSolverConfig::fixupName(solver.targets[t], fixupArgs.name))
			{
				MGlobal::displayError(MString("No fixup name can be made from ") + solver.targets[t].c_str());
				return MStatus::kFailure;
			}
			fixupArgs.oModule = oModule;
			fixupArgs.plugIndex = plugInfo.plugIndex;
			fixupArgs.oControl = plugInfo.oTransform;
			fixupArgs.pFixupMatrix = MPlug(oSolver, RigPoseSolverNode::aFixupMatrices).elementByLogicalIndex(static_cast<unsigned int>(t));
			fixupArgs.driverPlugs = driverPlugs;
			fixupArgs.oRigRoot = oRigRoot;
			MObject oFixup;
			CHECK_MSTATUS_AND_RETURN_IT(RigFixupNode::createFixup(fixupArgs, dagMod, oFixup));
		}
	}
	return MStatus::kSuccess;
}

void PoseSolverScene::findSolvers(const MString& absNamespace, MObjectArray& oOutSolvers)
{
	oOutSolvers.clear();
	for (MItDependencyNodes it; !it.isDone(); it.next())
	{
		const MObject oNode = it.thisNode();
		if (MFnDependencyNode(oNode).typeId() == RigPoseSolverNode::id && DagUtils::getAbsoluteNamespace(oNode) == absNamespace)
		{
			oOutSolvers.append(oNode);
		}
	}
}

MStatus PoseSolverScene::readSolver(const MObject& oSolver, PoseSolverInfo& outInfo)
{
	if (oSolver.isNull() || MFnDependencyNode(oSolver).typeId() != RigPoseSolverNode::id)
	{
		MGlobal::displayError("The node is not a rigPoseSolver.");
		return MStatus::kFailure;
	}

	outInfo = PoseSolverInfo();
	outInfo.oSolver = oSolver;
	outInfo.name = MFnDependencyNode(oSolver).name().asChar();
	const int mode = MPlug(oSolver, RigPoseSolverNode::aMode).asShort();
	outInfo.isFloat = mode == PoseSolverModes::FloatIndex;
	outInfo.settings = PoseSolverConfig::makeSettings(mode, MPlug(oSolver, RigPoseSolverNode::aKernel).asShort(),
		MPlug(oSolver, RigPoseSolverNode::aMetric).asShort(), MPlug(oSolver, RigPoseSolverNode::aRadius).asDouble(),
		MPlug(oSolver, RigPoseSolverNode::aTranslationScale).asDouble());

	const MPlug pDrivers(oSolver, RigPoseSolverNode::aDrivers);
	for (unsigned int d = 0; d < pDrivers.numElements(); ++d)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
		outInfo.driverIds.push_back(pDriver.child(RigPoseSolverNode::aDriverId).asString().asChar());
		outInfo.driverWeights.push_back(pDriver.child(RigPoseSolverNode::aDriverWeight).asDouble());
		outInfo.driverSpaceIds.push_back(pDriver.child(RigPoseSolverNode::aDriverSpaceId).asString().asChar());
	}

	std::string error;
	const std::string targetText = MPlug(oSolver, RigPoseSolverNode::aTargetIds).asString().asChar();
	if (!targetText.empty() && !JsonUtils::readJsonString(targetText, outInfo.targetIds, error))
	{
		MGlobal::displayError(MString("Pose solver ") + outInfo.name.c_str() + ": targetIds: " + error.c_str());
		return MStatus::kFailure;
	}

	const std::string poseText = MPlug(oSolver, RigPoseSolverNode::aPoseData).asString().asChar();
	if (!poseText.empty() && !PoseSet::fromJsonText(poseText, outInfo.poses, error))
	{
		MGlobal::displayError(MString("Pose solver ") + outInfo.name.c_str() + ": poseData: " + error.c_str());
		return MStatus::kFailure;
	}

	RbfSolve::Solver trial;
	if (!trial.configure(outInfo.poses, outInfo.driverIds, outInfo.driverWeights, outInfo.settings, error))
	{
		outInfo.status = error;
	}
	return MStatus::kSuccess;
}

std::vector<double> PoseSolverScene::liveWeights(const MObject& oSolver, std::size_t poseCount)
{
	std::vector<double> weights;
	MPlug pWeights(oSolver, RigPoseSolverNode::aWeights);
	for (std::size_t i = 0; i < poseCount; ++i)
	{
		weights.push_back(pWeights.elementByLogicalIndex(static_cast<unsigned int>(i)).asDouble());
	}
	return weights;
}

MStatus PoseSolverScene::writePoses(const MObject& oSolver, const PoseSolverInfo& info, const PoseSet& poses, MDagModifier& dagMod)
{
	PoseSet stamped = poses;
	stamped.stampIds(info.driverIds, info.targetIds);
	return dagMod.newPlugValueString(MPlug(oSolver, RigPoseSolverNode::aPoseData), MString(stamped.toJsonText().c_str()));
}

namespace
{
	// A driver's motion since rest, read from the solver's plugs the way compute reads them.
	MMatrix liveMotion(const MPlug& pDriver)
	{
		return RigPoseSolverNode::driverMotion(DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverMatrix)),
			DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverRest)),
			DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverSpaceMatrix)),
			DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverSpaceRest)));
	}
}

MStatus PoseSolverScene::readLocation(const PoseSolverInfo& info, std::map<std::string, DriverValue>& outDrivers)
{
	outDrivers.clear();
	const MPlug pDrivers(info.oSolver, RigPoseSolverNode::aDrivers);
	for (unsigned int d = 0; d < pDrivers.numElements() && d < info.driverIds.size(); ++d)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
		DriverValue value;
		if (info.isFloat)
		{
			value.isFloat = true;
			value.number = pDriver.child(RigPoseSolverNode::aDriverValue).asDouble();
			if (value.number != 0.0)
			{
				outDrivers[info.driverIds[d]] = value;
			}
			continue;
		}
		const VectorMath::Mat4 motion = MathUtils::toMat4(liveMotion(pDriver));
		if (!VectorMath::isIdentity(motion))
		{
			value.motion = FixupBlend::fromMatrix(motion);
			outDrivers[info.driverIds[d]] = value;
		}
	}
	return MStatus::kSuccess;
}

MStatus PoseSolverScene::readLiveInputs(const PoseSolverInfo& info, std::vector<double>& outInputs)
{
	outInputs.clear();
	const MPlug pDrivers(info.oSolver, RigPoseSolverNode::aDrivers);
	for (unsigned int d = 0; d < pDrivers.numElements() && d < info.driverIds.size(); ++d)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
		if (info.isFloat)
		{
			outInputs.push_back(pDriver.child(RigPoseSolverNode::aDriverValue).asDouble());
			continue;
		}
		const MMatrix mMotion = liveMotion(pDriver);
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				outInputs.push_back(mMotion[r][c]);
			}
		}
	}
	return MStatus::kSuccess;
}

bool PoseSolverScene::capturePose(const PoseSolverInfo& info, const std::string& poseName, const std::vector<std::string>& parents,
	const std::map<std::string, FixupBlend::Trs>* pPosed, PoseSet& poses, std::string& outError)
{
	PoseSet working = poses;
	const bool isCombo = !parents.empty();
	int index = working.indexOf(poseName);
	if (index < 0)
	{
		Pose created;
		created.name = poseName;
		working.poses.push_back(created);
		index = static_cast<int>(working.poses.size()) - 1;
	}
	Pose& pose = working.poses[static_cast<std::size_t>(index)];
	if (pose.kind != PoseKind::Undefined && (pose.kind == PoseKind::Combo) != isCombo)
	{
		outError = "pose '" + poseName + "' is " + (isCombo ? "a base pose, not a combo" : "a combo, and a combo has no location to capture");
		return false;
	}

	pose.kind = isCombo ? PoseKind::Combo : PoseKind::Base;
	pose.drivers.clear();
	pose.parents.clear();
	if (isCombo)
	{
		pose.parents = parents;
	}
	else if (!readLocation(info, pose.drivers))
	{
		outError = "the drivers could not be read";
		return false;
	}

	if (!working.validate(outError))
	{
		return false;
	}

	if (pPosed != nullptr)
	{
		RbfSolve::Solver solver;
		if (!solver.configure(working, info.driverIds, info.driverWeights, info.settings, outError))
		{
			return false;
		}
		std::vector<double> inputs;
		readLiveInputs(info, inputs);
		if (inputs.size() != solver.inputCount())
		{
			outError = "the solver's drivers are not all there";
			return false;
		}
		std::vector<double> weights(solver.poseCount(), 0.0);
		solver.evaluate(inputs.data(), weights.data());

		for (const auto& [targetId, ignored] : *pPosed)
		{
			if (std::find(info.targetIds.begin(), info.targetIds.end(), targetId) == info.targetIds.end())
			{
				outError = "'" + targetId + "' is not a target of this solver";
				return false;
			}
		}

		for (const std::string& targetId : info.targetIds)
		{
			const auto posedIt = pPosed->find(targetId);
			const FixupBlend::Vector9 posed = FixupBlend::toVector(posedIt == pPosed->end() ? FixupBlend::Trs() : posedIt->second);
			std::vector<FixupBlend::Vector9> stored;
			for (const Pose& other : working.poses)
			{
				stored.push_back(FixupBlend::toVector(other.fixupFor(targetId)));
			}
			FixupBlend::Vector9 residual{};
			if (!RbfSolve::captureResidual(posed, weights.data(), stored, static_cast<std::size_t>(index), residual))
			{
				outError = "pose '" + poseName + "' has a weight under " + std::to_string(RbfSolve::kMinCaptureWeight)
					+ " where the drivers are now, so its fixup cannot be read from here: put the drivers on the pose first";
				return false;
			}
			const bool isZero = std::all_of(residual.begin(), residual.end(), [](double value)
				{
					return std::fabs(value) < 1.0e-12;
				});
			if (isZero)
			{
				pose.fixups.erase(targetId);
			}
			else
			{
				pose.fixups[targetId] = FixupBlend::toTrs(residual);
			}
		}
	}

	RbfSolve::Solver check;
	if (!working.validate(outError) || !check.configure(working, info.driverIds, info.driverWeights, info.settings, outError))
	{
		return false;
	}
	poses = std::move(working);
	return true;
}

nlohmann::json PoseSolverScene::snapshotControls(const PoseSolverInfo& info)
{
	const MString rigNamespace = DagUtils::getTrimmedNamespace(info.oSolver);
	MObjectArray oControls;
	for (const std::string& driverId : info.driverIds)
	{
		std::string first;
		std::string second;
		if (!StringUtils::splitIdentifier(driverId, first, second))
		{
			continue;
		}
		if (info.isFloat)
		{
			MObject oControl;
			if (RigTraversal::getRigControl(DagUtils::qualifyName(rigNamespace, first), oControl))
			{
				oControls.append(oControl);
			}
			continue;
		}
		MObject oModule;
		MObjectArray oModuleControls;
		if (RigModuleNodeBase::findModuleByName(DagUtils::qualifyName(rigNamespace, first), oModule) && RigTraversal::getModuleControls(oModule, oModuleControls))
		{
			for (unsigned int c = 0; c < oModuleControls.length(); ++c)
			{
				oControls.append(oModuleControls[c]);
			}
		}
	}

	nlohmann::json snapshot = nlohmann::json::object();
	for (unsigned int c = 0; c < oControls.length(); ++c)
	{
		const std::string controlName = MNamespace::stripNamespaceFromName(MFnDependencyNode(oControls[c]).name()).asChar();
		std::vector<RigPoseScene::Channel> channels;
		if (snapshot.contains(controlName) || !RigPoseScene::getControlChannels(oControls[c], channels))
		{
			continue;
		}
		nlohmann::json values = nlohmann::json::object();
		for (const RigPoseScene::Channel& channel : channels)
		{
			values[channel.info.name] = RigPoseScene::toUiUnits(channel, RigPoseScene::getChannelValue(channel));
		}
		snapshot[controlName] = values;
	}
	return snapshot;
}

// The temporary authoring display ------------------------------------------------------------------
namespace
{
	constexpr const char* kMultMatrixType{ "multMatrix" };
	constexpr const char* kComposeMatrixType{ "composeMatrix" };

	// The ghosts are orange, apart from the push-out displays' blue and the rig's controls.
	constexpr float kGhostColor[3]{ 1.0f, 0.6f, 0.1f };
	// Every control shape fits a cube from -1 to 1 at scale 1, so a ghost of radius 1 is as big as a control with no scaling: it marks
	// the target without hiding the control it stands for. (2.0 drew several times the size of a rig's controls.)
	constexpr double kGhostSize{ 1.0 };
	// A rigDraw's axis length, a bar's length.
	constexpr double kDrawSize{ 4.0 };
	// A float driver's bars: the largest value of the driver sits this far along the control's X, and each driver is a row this far
	// further along its Z.
	constexpr double kBarSpan{ 10.0 };
	constexpr double kBarRowSpacing{ 4.0 };

	bool isNodeOfType(const MObject& oNode, const char* typeName)
	{
		return !oNode.isNull() && MFnDependencyNode(oNode).typeName() == typeName;
	}

	// The node on the other end of a plug's connection, or a null object.
	MObject sourceNodeOf(const MPlug& pPlug)
	{
		const MPlug pSource = pPlug.source();
		return pSource.isNull() ? MObject::kNullObj : pSource.node();
	}

	// The rigFixup that the solver's fixup output for target `index` feeds, or a null object.
	MObject fixupOf(const MObject& oSolver, unsigned int index)
	{
		MPlugArray destinations;
		MPlug(oSolver, RigPoseSolverNode::aFixupMatrices).elementByLogicalIndex(index).destinations(destinations);
		for (unsigned int d = 0; d < destinations.length(); ++d)
		{
			if (MFnDependencyNode(destinations[d].node()).typeId() == RigFixupNode::id)
			{
				return destinations[d].node();
			}
		}
		return MObject::kNullObj;
	}

	// The solver and the target index a ghost was made for, by following its wiring: ghost, multMatrix, fixup, solver's output.
	bool ghostOrigin(const MObject& oGhost, MObject& oOutSolver, unsigned int& outIndex)
	{
		const MObject oMult = sourceNodeOf(MPlug(oGhost, MPxTransform::offsetParentMatrix));
		if (!isNodeOfType(oMult, kMultMatrixType))
		{
			return false;
		}
		MStatus status;
		const MPlug pMatrixIn = MFnDependencyNode(oMult).findPlug("matrixIn", false, &status);
		if (!status)
		{
			return false;
		}
		const MObject oFixup = sourceNodeOf(pMatrixIn.elementByLogicalIndex(1));
		if (oFixup.isNull() || MFnDependencyNode(oFixup).typeId() != RigFixupNode::id)
		{
			return false;
		}
		const MPlug pSolverOut = MPlug(oFixup, RigFixupNode::aFixupMatrix).source();
		if (pSolverOut.isNull() || MFnDependencyNode(pSolverOut.node()).typeId() != RigPoseSolverNode::id)
		{
			return false;
		}
		oOutSolver = pSolverOut.node();
		outIndex = pSolverOut.logicalIndex();
		return true;
	}

	// The ghosts of one solver, by target index.
	std::map<unsigned int, MObject> ghostsOf(const MObject& oSolver)
	{
		std::map<unsigned int, MObject> byTarget;
		MObjectArray oGhosts;
		PoseSolverScene::findGhosts(DagUtils::getAbsoluteNamespace(oSolver), oGhosts);
		for (unsigned int g = 0; g < oGhosts.length(); ++g)
		{
			MObject oOwner;
			unsigned int index = 0;
			if (ghostOrigin(oGhosts[g], oOwner, index) && MObjectHandle(oOwner) == MObjectHandle(oSolver))
			{
				byTarget[index] = oGhosts[g];
			}
		}
		return byTarget;
	}

	// The rigDraw shape of a solver's display, or a null object.
	MObject drawOf(const MObject& oSolver)
	{
		MObjectArray oDraws;
		PoseSolverScene::findPoseDraws(DagUtils::getAbsoluteNamespace(oSolver), oDraws);
		const std::string solverName = MFnDependencyNode(oSolver).name().asChar();
		for (unsigned int d = 0; d < oDraws.length(); ++d)
		{
			MStatus status;
			const MPlug pMarker = MFnDependencyNode(oDraws[d]).findPlug(RigAttr::PoseDraw, false, &status);
			if (status && pMarker.asString().asChar() == solverName)
			{
				return oDraws[d];
			}
		}
		return MObject::kNullObj;
	}

	// A frame of a solver's draw, before it exists in the scene.
	struct DrawFrame
	{
		MMatrix mStatic;        // placed in the frame of mFollow below, or the world when mFollow is null
		MPlug pFollow;          // the world matrix the static matrix hangs from, or a null plug
		int style{ 0 };         // frameAxesOnly
		int poseIndex{ 0 };     // whose live weight dims it
		std::string label;
	};

	// The frames a solver's poses are drawn as (see queueCreateDisplays).
	std::vector<DrawFrame> poseFrames(const PoseSolverInfo& info)
	{
		std::vector<DrawFrame> frames;
		const MPlug pDrivers(info.oSolver, RigPoseSolverNode::aDrivers);
		const MString rigNamespace = DagUtils::getTrimmedNamespace(info.oSolver);

		// A float driver's bars are scaled by the largest value any pose gives it.
		std::vector<double> span(info.driverIds.size(), 0.0);
		for (const Pose& pose : info.poses.poses)
		{
			for (std::size_t d = 0; d < info.driverIds.size(); ++d)
			{
				const auto found = pose.drivers.find(info.driverIds[d]);
				if (found != pose.drivers.end())
				{
					span[d] = std::max(span[d], std::fabs(found->second.number));
				}
			}
		}

		for (std::size_t p = 0; p < info.poses.poses.size(); ++p)
		{
			const Pose& pose = info.poses.poses[p];
			if (pose.kind != PoseKind::Base)
			{
				continue;
			}
			for (std::size_t d = 0; d < info.driverIds.size() && d < pDrivers.numElements(); ++d)
			{
				const auto found = pose.drivers.find(info.driverIds[d]);
				if (found == pose.drivers.end())
				{
					continue;
				}
				DrawFrame frame;
				frame.poseIndex = static_cast<int>(p);
				frame.label = pose.name;
				const MPlug pDriver = pDrivers.elementByPhysicalIndex(static_cast<unsigned int>(d));
				if (info.isFloat)
				{
					MPlug pChannel;
					if (!resolveChannel(rigNamespace, info.driverIds[d], pChannel))
					{
						continue;
					}
					MTransformationMatrix mBar;
					mBar.setTranslation(MVector(span[d] > 0.0 ? found->second.number / span[d] * kBarSpan : 0.0, 0.0, kBarRowSpacing * static_cast<double>(d)), MSpace::kTransform);
					frame.mStatic = mBar.asMatrix();
					frame.pFollow = DagUtils::worldMatrixPlug(pChannel.node());
					frame.style = DrawNodeAttr::FrameStyleBar;
				}
				else
				{
					// The driver's world at the pose: its rest in the space's frame, moved by the pose's motion, put back in the world by the
					// space's live matrix. Without a space both are the identity.
					const MMatrix mRest = DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverRest));
					const MMatrix mSpaceRest = DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverSpaceRest));
					frame.pFollow = pDriver.child(RigPoseSolverNode::aDriverSpaceMatrix).source();
					if (frame.pFollow.isNull())
					{
						// No space: the solver measures the driver in the world, so the pose has no frame to hang from. Its label (and axes) sit at
						// the driver's live world matrix instead, so they follow the driver when a parent of it moves; the poses of a driver
						// share that place, and each is as bright as its weight.
						frame.mStatic = MMatrix::identity;
						frame.pFollow = pDriver.child(RigPoseSolverNode::aDriverMatrix).source();
					}
					else
					{
						frame.mStatic = mRest * mSpaceRest.inverse() * MathUtils::toMMatrix(FixupBlend::toMatrix(found->second.motion));
					}
					frame.style = DrawNodeAttr::FrameStyleAxes;
				}
				frames.push_back(frame);
			}
		}
		return frames;
	}
}

void PoseSolverScene::findGhosts(const MString& absNamespace, MObjectArray& oOutGhosts)
{
	oOutGhosts.clear();
	for (MItDependencyNodes it; !it.isDone(); it.next())
	{
		const MObject oNode = it.thisNode();
		const MFnDependencyNode fnNode(oNode);
		if (fnNode.typeId() == RigControlNode::id && fnNode.hasAttribute(RigAttr::PoseGhost) && DagUtils::getAbsoluteNamespace(oNode) == absNamespace)
		{
			oOutGhosts.append(oNode);
		}
	}
}

void PoseSolverScene::findPoseDraws(const MString& absNamespace, MObjectArray& oOutDraws)
{
	oOutDraws.clear();
	for (MItDependencyNodes it; !it.isDone(); it.next())
	{
		const MObject oNode = it.thisNode();
		const MFnDependencyNode fnNode(oNode);
		if (fnNode.typeId() == RigDrawNode::id && fnNode.hasAttribute(RigAttr::PoseDraw) && DagUtils::getAbsoluteNamespace(oNode) == absNamespace)
		{
			oOutDraws.append(oNode);
		}
	}
}

MStatus PoseSolverScene::queueCreateDisplays(const MObjectArray& oSolvers, MDagModifier& dagMod, MObjectArray& oOutDisplays, std::string& outError)
{
	MStatus status;
	outError.clear();
	oOutDisplays.clear();
	MGlobal::executeCommand("loadPlugin -quiet \"matrixNodes\"", false, false);

	struct GhostParts
	{
		MObject oGhost;
		MObject oMult;
		MObject oCompose;
		MObject oFixup;
		MObject oRadius;
		MObject oMarker;
		std::string targetId;
	};
	struct DrawParts
	{
		MObject oSolver;
		MObject oTransform;
		MObject oDraw;
		MObject oMarker;
		std::vector<DrawFrame> frames;
		std::vector<MObject> mults;   // one per frame that follows a matrix, null for one that does not
	};
	std::vector<GhostParts> ghosts;
	std::vector<DrawParts> draws;

	// The nodes, before they exist in the scene. An old draw goes first, so the new one can take its name.
	for (unsigned int s = 0; s < oSolvers.length(); ++s)
	{
		PoseSolverInfo info;
		if (!readSolver(oSolvers[s], info))
		{
			outError = std::string("the pose data of ") + MFnDependencyNode(oSolvers[s]).name().asChar() + " could not be read";
			return MStatus::kFailure;
		}
		const std::map<unsigned int, MObject> existing = ghostsOf(oSolvers[s]);
		for (unsigned int t = 0; t < info.targetIds.size(); ++t)
		{
			if (existing.count(t) != 0)
			{
				oOutDisplays.append(existing.at(t));
				continue;
			}
			GhostParts ghost;
			ghost.oFixup = fixupOf(oSolvers[s], t);
			if (ghost.oFixup.isNull())
			{
				outError = "the target " + info.targetIds[t] + " of " + info.name + " has no rigFixup";
				return MStatus::kFailure;
			}
			ghost.targetId = info.targetIds[t];
			const MString ghostName = MNamespace::stripNamespaceFromName(MFnDependencyNode(ghost.oFixup).name()) + "_ghost";
			MSelectionList taken;
			const MString absNamespace = DagUtils::getAbsoluteNamespace(oSolvers[s]);
			if (taken.add((absNamespace == ":" ? MString(":") : absNamespace + ":") + ghostName) == MStatus::kSuccess)
			{
				outError = std::string("a node named '") + ghostName.asChar() + "' already exists: hide the pose solvers first";
				return MStatus::kFailure;
			}
			ghost.oGhost = dagMod.createNode(RigControlNode::id, MObject::kNullObj, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(ghost.oGhost, ghostName));
			ghost.oMult = dagMod.MDGModifier::createNode(MString(kMultMatrixType), &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(ghost.oMult, ghostName + "Frame"));
			ghost.oCompose = dagMod.MDGModifier::createNode(MString(kComposeMatrixType), &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(ghost.oCompose, ghostName + "Size"));
			ghosts.push_back(ghost);
		}

		DrawParts draw;
		draw.oSolver = oSolvers[s];
		draw.frames = poseFrames(info);
		const MObject oOldDraw = drawOf(oSolvers[s]);
		if (!oOldDraw.isNull())
		{
			MObjectArray oOld;
			oOld.append(oOldDraw);
			CHECK_MSTATUS_AND_RETURN_IT(queueDeleteDisplays(oOld, dagMod));
		}
		if (!draw.frames.empty())
		{
			const MString drawName = MString(info.name.c_str()) + "_poseDraw";
			draw.oTransform = dagMod.createNode("transform", MObject::kNullObj, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(draw.oTransform, drawName));
			draw.oDraw = dagMod.createNode(RigDrawNode::id, draw.oTransform, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(draw.oDraw, drawName + "Shape"));
			for (const DrawFrame& frame : draw.frames)
			{
				MObject oMult;
				if (!frame.pFollow.isNull())
				{
					oMult = dagMod.MDGModifier::createNode(MString(kMultMatrixType), &status);
					CHECK_MSTATUS_AND_RETURN_IT(status);
				}
				draw.mults.push_back(oMult);
			}
			draws.push_back(draw);
		}
	}
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.doIt());

	// Attributes before their connections: a ghost's size and its marker, and the marker of a draw.
	MFnNumericAttribute nAttr;
	MFnTypedAttribute tAttr;
	for (GhostParts& ghost : ghosts)
	{
		ghost.oRadius = nAttr.create(RigAttr::DisplayRadius, RigAttr::DisplayRadius, MFnNumericData::kDouble, kGhostSize, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nAttr.setMin(1.0e-6);
		nAttr.setStorable(true);
		nAttr.setChannelBox(true);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(ghost.oGhost, ghost.oRadius));
		ghost.oMarker = tAttr.create(RigAttr::PoseGhost, RigAttr::PoseGhost, MFnData::kString, MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		tAttr.setHidden(true);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(ghost.oGhost, ghost.oMarker));
	}
	for (DrawParts& draw : draws)
	{
		draw.oMarker = tAttr.create(RigAttr::PoseDraw, RigAttr::PoseDraw, MFnData::kString, MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		tAttr.setHidden(true);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(draw.oDraw, draw.oMarker));
	}
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.doIt());

	for (const GhostParts& ghost : ghosts)
	{
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(ghost.oGhost, ghost.oMarker), MString(ghost.targetId.c_str())));
		CHECK_MSTATUS_AND_RETURN_IT(PushOutScene::queueDisplayStyle(ghost.oGhost, static_cast<short>(ShapeType::Sphere), kGhostColor, dagMod));

		const MFnDependencyNode fnCompose(ghost.oCompose);
		const MPlug pRadius(ghost.oGhost, ghost.oRadius);
		for (const char* scaleName : { "inputScaleX", "inputScaleY", "inputScaleZ" })
		{
			MPlug pScale = fnCompose.findPlug(scaleName, false, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pRadius, pScale));
		}
		MPlug pComposed = fnCompose.findPlug("outputMatrix", false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pComposed, MPlug(ghost.oGhost, RigControlNode::aShapeTransform)));

		// The ghost's frame is where the control would be with no animation on it: its rest, then the delta the fixup passes on.
		const MFnDependencyNode fnMult(ghost.oMult);
		MPlug pMatrixIn = fnMult.findPlug("matrixIn", false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MPlug pRestIn = pMatrixIn.elementByLogicalIndex(0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pRestIn, DagUtils::getMatrixFromPlug(MPlug(ghost.oFixup, RigFixupNode::aChildRest)), dagMod));
		MPlug pDeltaIn = pMatrixIn.elementByLogicalIndex(1, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(ghost.oFixup, RigFixupNode::aOutParentMatrix), pDeltaIn));
		MPlug pPlace = fnMult.findPlug("matrixSum", false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pPlace, MPlug(ghost.oGhost, MPxTransform::offsetParentMatrix)));
		oOutDisplays.append(ghost.oGhost);
	}

	for (const DrawParts& draw : draws)
	{
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(draw.oDraw, draw.oMarker), MFnDependencyNode(draw.oSolver).name()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(MPlug(draw.oDraw, RigDrawNode::aSize), kDrawSize));

		MIntArray styles;
		MStringArray labels;
		const MPlug pFrames(draw.oDraw, RigDrawNode::aFrameMatrix);
		const MPlug pFrameWeights(draw.oDraw, RigDrawNode::aFrameWeight);
		for (std::size_t f = 0; f < draw.frames.size(); ++f)
		{
			const DrawFrame& frame = draw.frames[f];
			const unsigned int index = static_cast<unsigned int>(f);
			styles.append(frame.style);
			labels.append(MString(frame.label.c_str()));
			MPlug pFrame = pFrames.elementByLogicalIndex(index, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			if (draw.mults[f].isNull())
			{
				CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pFrame, frame.mStatic, dagMod));
			}
			else
			{
				const MFnDependencyNode fnMult(draw.mults[f]);
				MPlug pMatrixIn = fnMult.findPlug("matrixIn", false, &status);
				CHECK_MSTATUS_AND_RETURN_IT(status);
				MPlug pStaticIn = pMatrixIn.elementByLogicalIndex(0, &status);
				CHECK_MSTATUS_AND_RETURN_IT(status);
				CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pStaticIn, frame.mStatic, dagMod));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(frame.pFollow, pMatrixIn.elementByLogicalIndex(1, &status)));
				MPlug pFramePlace = fnMult.findPlug("matrixSum", false, &status);
				CHECK_MSTATUS_AND_RETURN_IT(status);
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pFramePlace, pFrame));
			}
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(draw.oSolver, RigPoseSolverNode::aWeights).elementByLogicalIndex(static_cast<unsigned int>(frame.poseIndex)),
				pFrameWeights.elementByLogicalIndex(index, &status)));
		}
		MFnIntArrayData fnStyles;
		MFnStringArrayData fnLabels;
		MObject oStyles = fnStyles.create(styles);
		MObject oLabels = fnLabels.create(labels);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValue(MPlug(draw.oDraw, RigDrawNode::aFrameAxesOnly), oStyles));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValue(MPlug(draw.oDraw, RigDrawNode::aFrameLabel), oLabels));
		oOutDisplays.append(draw.oDraw);
	}
	return dagMod.doIt();
}

MStatus PoseSolverScene::queueDeleteDisplays(const MObjectArray& oDisplays, MDagModifier& dagMod)
{
	for (unsigned int i = 0; i < oDisplays.length(); ++i)
	{
		const MFnDependencyNode fnNode(oDisplays[i]);
		if (fnNode.typeId() == RigControlNode::id)
		{
			// A ghost is built like a push-out display: a multMatrix for its place, a composeMatrix for its size.
			MObjectArray oGhost;
			oGhost.append(oDisplays[i]);
			CHECK_MSTATUS_AND_RETURN_IT(PushOutScene::queueDeleteDisplays(oGhost, dagMod));
			continue;
		}
		// A draw: the multMatrix of each frame that follows a matrix, then its transform, which takes the shape with it.
		const MPlug pFrames(oDisplays[i], RigDrawNode::aFrameMatrix);
		for (unsigned int f = 0; f < pFrames.numElements(); ++f)
		{
			const MObject oMult = sourceNodeOf(pFrames.elementByPhysicalIndex(f));
			if (isNodeOfType(oMult, kMultMatrixType))
			{
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.deleteNode(oMult));
			}
		}
		const MFnDagNode fnDraw(oDisplays[i]);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.deleteNode(fnDraw.parent(0)));
	}
	return MStatus::kSuccess;
}

void PoseSolverScene::readGhostFixups(const PoseSolverInfo& info, std::map<std::string, FixupBlend::Trs>& outPosed, MObjectArray& oOutGhosts)
{
	outPosed.clear();
	oOutGhosts.clear();
	for (const auto& [index, oGhost] : ghostsOf(info.oSolver))
	{
		if (index >= info.targetIds.size())
		{
			continue;
		}
		// The ghost sits at (offset * the frame the fixup now makes), and the frame is (fixup * the rest of the plug): the fixup the
		// animator wants is the offset times the one that is live.
		const MMatrix mOffset = MFnTransform(oGhost).transformation().asMatrix();
		const MMatrix mLive = DagUtils::getMatrixFromPlug(MPlug(info.oSolver, RigPoseSolverNode::aFixupMatrices).elementByLogicalIndex(index));
		outPosed[info.targetIds[index]] = FixupBlend::fromMatrix(MathUtils::toMat4(mOffset * mLive));
		oOutGhosts.append(oGhost);
	}
}

namespace
{
	// How far from the identity an offset must be to count as moved: the noise of a matrix that went through a decomposition.
	constexpr double kMovedTolerance{ 1.0e-6 };
}

bool PoseSolverScene::readControlFixups(const PoseSolverInfo& info, std::map<std::string, FixupBlend::Trs>& inOutPosed, MObjectArray& oOutControls, std::string& outError)
{
	oOutControls.clear();
	const MString rigNamespace = DagUtils::getTrimmedNamespace(info.oSolver);
	const std::map<unsigned int, MObject> ghosts = ghostsOf(info.oSolver);
	for (unsigned int t = 0; t < info.targetIds.size(); ++t)
	{
		const std::string& targetId = info.targetIds[t];
		MObject oModule;
		RigModuleChildPlugInfo plugInfo;
		if (!resolveTarget(rigNamespace, targetId, oModule, plugInfo) || plugInfo.oTransform.isNull())
		{
			outError = "'" + targetId + "' has no control to read";
			return false;
		}

		// The control's own matrix is its offset from the frame it hangs on, which is the frame the fixup makes.
		const MMatrix mOffset = DagUtils::getMatrixFromPlug(MPlug(plugInfo.oTransform, MPxTransform::matrix));
		const MMatrix mLive = DagUtils::getMatrixFromPlug(MPlug(info.oSolver, RigPoseSolverNode::aFixupMatrices).elementByLogicalIndex(t));
		const auto ghost = ghosts.find(t);
		if (mOffset.isEquivalent(MMatrix::identity, kMovedTolerance))
		{
			if (ghost == ghosts.end())
			{
				// Left out, a target is read as the identity, which would clear the fixup it has now.
				inOutPosed[targetId] = FixupBlend::fromMatrix(MathUtils::toMat4(mLive));
			}
			continue;
		}

		if (ghost != ghosts.end() && !MFnTransform(ghost->second).transformation().asMatrix().isEquivalent(MMatrix::identity, kMovedTolerance))
		{
			outError = "'" + targetId + "': both its control and its ghost are moved. Put one of them back first.";
			return false;
		}
		// The offset goes into the fixup and the control goes back to rest. One that cannot go back would be counted twice.
		for (const TransformAttrEntry& transform : kDefaultTransformValues)
		{
			const MPlug pChannel(plugInfo.oTransform, transform.attr);
			if (std::fabs(pChannel.asDouble() - transform.value) > 1.0e-9 && (pChannel.isLocked() || pChannel.isDestination()))
			{
				outError = std::string("the control of '") + targetId + "' is moved on " + MFnDependencyNode(plugInfo.oTransform).name().asChar() + "."
					+ MFnAttribute(transform.attr).name().asChar() + ", which is locked, keyed or driven, so it cannot go back to rest after the capture";
				return false;
			}
		}
		inOutPosed[targetId] = FixupBlend::fromMatrix(MathUtils::toMat4(mOffset * mLive));
		oOutControls.append(plugInfo.oTransform);
	}
	return true;
}

MStatus PoseSolverScene::queueResetOffsets(const MObjectArray& oTransforms, MDagModifier& dagMod)
{
	for (unsigned int i = 0; i < oTransforms.length(); ++i)
	{
		for (const TransformAttrEntry& transform : kDefaultTransformValues)
		{
			const MPlug pChannel(oTransforms[i], transform.attr);
			if (pChannel.isLocked() || pChannel.isDestination())
			{
				continue;
			}
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pChannel, transform.value));
		}
	}
	return MStatus::kSuccess;
}

MStatus PoseSolverScene::resolveTarget(const MString& rigNamespace, const std::string& targetId, MObject& oOutModule, RigModuleChildPlugInfo& outPlug)
{
	std::string moduleName;
	std::string plugName;
	if (!StringUtils::splitIdentifier(targetId, moduleName, plugName))
	{
		MGlobal::displayError(MString("Target '") + targetId.c_str() + "' must be 'module.childPlug'.");
		return MStatus::kFailure;
	}
	CHECK_MSTATUS_AND_RETURN_IT(RigModuleNodeBase::findModuleByName(DagUtils::qualifyName(rigNamespace, moduleName), oOutModule));
	const MStatus status = RigModuleNodeBase::resolveChildPlug(oOutModule, plugName.c_str(), outPlug);
	if (!status)
	{
		MGlobal::displayError(MString("Target '") + targetId.c_str() + "': the module has no child plug '" + plugName.c_str() + "'.");
	}
	return status;
}

namespace
{
	// One sentence for a driver a fixup on the target would loop with, used by the target list and the driver list so they say the same.
	std::string loopReason(const std::string& driverId, const std::string& targetId)
	{
		return "driver " + driverId + " depends on " + targetId + "'s child plug or is on its module, so a fixup there would make a dependency cycle";
	}

	// The module name of a "module.name" driver id, "" when it has no dot.
	std::string moduleNameOf(const std::string& id)
	{
		std::string moduleName;
		std::string rest;
		return StringUtils::splitIdentifier(id, moduleName, rest) ? moduleName : std::string();
	}
}

MStatus PoseSolverScene::listTargetCandidates(const MString& rigNamespace, const std::vector<std::string>& driverIds, bool isFloat,
	const MObject& oIgnoreSolver, std::vector<TargetCandidate>& outCandidates)
{
	outCandidates.clear();
	std::vector<MPlug> driverPlugs;
	for (const std::string& driverId : driverIds)
	{
		MPlug pDriver;
		MMatrix mRest;
		CHECK_MSTATUS_AND_RETURN_IT(isFloat ? resolveChannel(rigNamespace, driverId, pDriver) : resolveMatrix(rigNamespace, driverId, pDriver, mRest));
		driverPlugs.push_back(pDriver);
	}

	const MString absNamespace = rigNamespace.length() == 0 ? MString(":") : MString(":") + rigNamespace;
	std::map<std::string, std::string> solverOf;
	MObjectArray oSolvers;
	findSolvers(absNamespace, oSolvers);
	for (unsigned int s = 0; s < oSolvers.length(); ++s)
	{
		PoseSolverInfo info;
		if (!oIgnoreSolver.isNull() && MObjectHandle(oSolvers[s]) == MObjectHandle(oIgnoreSolver))
		{
			continue;
		}
		if (readSolver(oSolvers[s], info))
		{
			for (const std::string& targetId : info.targetIds)
			{
				solverOf[targetId] = info.name;
			}
		}
	}

	for (MItDependencyNodes it; !it.isDone(); it.next())
	{
		const MObject oModule = it.thisNode();
		if (!RigModuleNodeBase::isRigModule(oModule) || DagUtils::getAbsoluteNamespace(oModule) != absNamespace)
		{
			continue;
		}
		MFnDependencyNode fnModule(oModule);
		const std::string moduleName = MNamespace::stripNamespaceFromName(fnModule.name()).asChar();
		const MPlug pChildPlugs = fnModule.findPlug(RigAttr::ChildPlugs, false);
		MObject oChildPlugName = fnModule.attribute(RigAttr::ChildPlugName);
		for (unsigned int e = 0; e < pChildPlugs.numElements(); ++e)
		{
			const MString plugName = pChildPlugs.elementByPhysicalIndex(e).child(oChildPlugName).asString();
			RigModuleChildPlugInfo plugInfo;
			MPlug pParentMatrix;
			MPlug pParentRest;
			if (plugName.length() == 0 || !RigModuleNodeBase::resolveChildPlug(oModule, plugName, plugInfo) || plugInfo.oTransform.isNull()
				|| !RigModuleNodeBase::getChildPlugMatrixPlugs(oModule, plugInfo.plugIndex, pParentMatrix, pParentRest) || pParentMatrix.source().isNull())
			{
				continue;
			}
			TargetCandidate candidate;
			candidate.id = moduleName + "." + plugName.asChar();
			candidate.oControl = plugInfo.oTransform;
			const auto found = solverOf.find(candidate.id);
			candidate.solver = found == solverOf.end() ? std::string() : found->second;
			DownstreamPlugs downstream;
			downstream.add(pParentMatrix);
			for (std::size_t d = 0; d < driverPlugs.size(); ++d)
			{
				// A driver on the target's own module loops too: the module reads this plug, and its sockets and controls read the module.
				if (downstream.contains(driverPlugs[d]) || (!isFloat && moduleNameOf(driverIds[d]) == moduleName))
				{
					candidate.loopsWith.push_back(driverIds[d]);
					candidate.reason += (candidate.reason.empty() ? "" : "; ") + loopReason(driverIds[d], candidate.id);
				}
			}
			outCandidates.push_back(std::move(candidate));
		}
	}
	std::sort(outCandidates.begin(), outCandidates.end(), [](const TargetCandidate& a, const TargetCandidate& b)
		{
			return a.id < b.id;
		});
	return MStatus::kSuccess;
}

MStatus PoseSolverScene::listDriverCandidates(const MString& rigNamespace, const std::vector<std::string>& targetIds, std::vector<std::string>& outDriverIds,
	std::vector<BlockedDriver>* pOutBlocked)
{
	outDriverIds.clear();
	if (pOutBlocked != nullptr)
	{
		pOutBlocked->clear();
	}
	bool isFirst = true;
	for (const std::string& targetId : targetIds)
	{
		MObject oModule;
		RigModuleChildPlugInfo plugInfo;
		CHECK_MSTATUS_AND_RETURN_IT(resolveTarget(rigNamespace, targetId, oModule, plugInfo));
		MPlug pParentMatrix;
		MPlug pParentRest;
		if (plugInfo.oTransform.isNull() || !RigModuleNodeBase::getChildPlugMatrixPlugs(oModule, plugInfo.plugIndex, pParentMatrix, pParentRest))
		{
			MGlobal::displayError(MString("Target '") + targetId.c_str() + "' has no control to correct.");
			return MStatus::kFailure;
		}
		DownstreamPlugs downstream;
		downstream.add(pParentMatrix);
		std::vector<ConstraintCandidate> candidates;
		CHECK_MSTATUS_AND_RETURN_IT(RigConstraintNode::listCandidates(plugInfo.oTransform, oModule, downstream, 0, candidates));
		std::vector<std::string> ids;
		for (const ConstraintCandidate& candidate : candidates)
		{
			ids.push_back(candidate.id);
		}
		if (pOutBlocked != nullptr)
		{
			// What the same listing gives with nothing downstream, less what it gave: the drivers this target's plug feeds.
			std::vector<ConstraintCandidate> everything;
			CHECK_MSTATUS_AND_RETURN_IT(RigConstraintNode::listCandidates(plugInfo.oTransform, oModule, DownstreamPlugs(), 0, everything));
			for (const ConstraintCandidate& candidate : everything)
			{
				const auto taken = [&candidate](const BlockedDriver& blocked)
				{
					return blocked.id == candidate.id;
				};
				if (std::find(ids.begin(), ids.end(), candidate.id) == ids.end() && std::none_of(pOutBlocked->begin(), pOutBlocked->end(), taken))
				{
					pOutBlocked->push_back({ candidate.id, targetId, loopReason(candidate.id, targetId) });
				}
			}
		}
		if (isFirst)
		{
			outDriverIds = std::move(ids);
			isFirst = false;
			continue;
		}
		// Kept in the first target's order: a driver is a candidate only when no target's plug feeds it.
		outDriverIds.erase(std::remove_if(outDriverIds.begin(), outDriverIds.end(), [&ids](const std::string& id)
			{
				return std::find(ids.begin(), ids.end(), id) == ids.end();
			}), outDriverIds.end());
	}
	return MStatus::kSuccess;
}

MStatus PoseSolverScene::queueDeleteSolver(const MObject& oSolver, MDagModifier& dagMod, std::vector<std::string>& outDeleted, std::vector<std::string>& outWarnings)
{
	outDeleted.clear();
	outWarnings.clear();
	if (oSolver.isNull() || MFnDependencyNode(oSolver).typeId() != RigPoseSolverNode::id)
	{
		MGlobal::displayError("The node is not a rigPoseSolver.");
		return MStatus::kFailure;
	}

	// The display first: a ghost reads its fixup's output, so the fixup can only be taken out once the ghost is gone.
	MObjectArray oDisplays;
	for (const auto& [index, oGhost] : ghostsOf(oSolver))
	{
		oDisplays.append(oGhost);
	}
	const MObject oDraw = drawOf(oSolver);
	if (!oDraw.isNull())
	{
		oDisplays.append(oDraw);
	}
	for (unsigned int i = 0; i < oDisplays.length(); ++i)
	{
		outDeleted.push_back(DagUtils::getPartialPathName(oDisplays[i]).asChar());
	}
	if (oDisplays.length() > 0)
	{
		CHECK_MSTATUS_AND_RETURN_IT(queueDeleteDisplays(oDisplays, dagMod));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.doIt());
	}

	// The fixups, found by what the solver's matrix outputs feed (the solver's pose data may be unreadable, so the target list is not used).
	const MPlug pFixupMatrices(oSolver, RigPoseSolverNode::aFixupMatrices);
	std::vector<MObject> fixups;
	for (unsigned int e = 0; e < pFixupMatrices.numElements(); ++e)
	{
		const MObject oFixup = fixupOf(oSolver, pFixupMatrices.elementByPhysicalIndex(e).logicalIndex());
		if (!oFixup.isNull())
		{
			fixups.push_back(oFixup);
		}
	}

	// Whatever else reads the solver is left unconnected: say so.
	for (const MPlug& pArray : { MPlug(oSolver, RigPoseSolverNode::aWeights), pFixupMatrices })
	{
		for (unsigned int e = 0; e < pArray.numElements(); ++e)
		{
			MPlugArray destinations;
			pArray.elementByPhysicalIndex(e).destinations(destinations);
			for (unsigned int d = 0; d < destinations.length(); ++d)
			{
				if (MFnDependencyNode(destinations[d].node()).typeId() != RigFixupNode::id)
				{
					outWarnings.push_back(std::string(destinations[d].name().asChar()) + " reads the solver and is now unconnected");
				}
			}
		}
	}

	for (const MObject& oFixup : fixups)
	{
		outDeleted.push_back(MFnDependencyNode(oFixup).name().asChar());
		CHECK_MSTATUS_AND_RETURN_IT(RigFixupNode::spliceOut(oFixup, dagMod));
	}

	// The solver goes first and the fixups after, each only if it is still there: deleting a fixup first took the solver with it.
	outDeleted.push_back(MFnDependencyNode(oSolver).name().asChar());
	std::vector<MObject> nodes{ oSolver };
	nodes.insert(nodes.end(), fixups.begin(), fixups.end());
	for (const MObject& oNode : nodes)
	{
		if (MObjectHandle(oNode).isValid())
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.MDGModifier::deleteNode(oNode));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.doIt());
		}
	}
	return MStatus::kSuccess;
}

namespace
{
	bool contains(const std::vector<std::string>& ids, const std::string& id)
	{
		return std::find(ids.begin(), ids.end(), id) != ids.end();
	}

	// The ids of `from` that `to` lacks.
	std::vector<std::string> missingFrom(const std::vector<std::string>& from, const std::vector<std::string>& to)
	{
		std::vector<std::string> missing;
		for (const std::string& id : from)
		{
			if (!contains(to, id))
			{
				missing.push_back(id);
			}
		}
		return missing;
	}

	bool hasRepeat(const std::vector<std::string>& ids)
	{
		for (std::size_t i = 0; i < ids.size(); ++i)
		{
			if (std::find(ids.begin() + static_cast<std::ptrdiff_t>(i) + 1, ids.end(), ids[i]) != ids.end())
			{
				return true;
			}
		}
		return false;
	}
}

MStatus PoseSolverScene::queueEditSolver(const MObject& oSolver, const SolverEdit& edit, MDagModifier& dagMod, SolverEditResult& outResult)
{
	outResult = SolverEditResult();
	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(readSolver(oSolver, info));
	const MString solverName = MNamespace::stripNamespaceFromName(MFnDependencyNode(oSolver).name());
	const MString rigNamespace = DagUtils::getTrimmedNamespace(oSolver);
	const auto fail = [&solverName](const std::string& why)
	{
		MGlobal::displayError(MString("Pose solver ") + solverName + ": " + why.c_str());
		return MStatus::kFailure;
	};

	// The solver as the template would write it, with the lists the edit gives.
	RigPoseSolverData solver;
	solver.name = solverName.asChar();
	solver.mode = info.isFloat ? PoseSolverModes::Float : PoseSolverModes::Matrix;
	solver.kernel = PoseSolverKernels::All[static_cast<std::size_t>(MPlug(oSolver, RigPoseSolverNode::aKernel).asShort())];
	solver.metric = PoseSolverMetrics::All[static_cast<std::size_t>(MPlug(oSolver, RigPoseSolverNode::aMetric).asShort())];
	solver.radius = MPlug(oSolver, RigPoseSolverNode::aRadius).asDouble();
	solver.translationScale = MPlug(oSolver, RigPoseSolverNode::aTranslationScale).asDouble();
	if (edit.setDrivers)
	{
		solver.drivers = edit.drivers;
	}
	else
	{
		for (std::size_t d = 0; d < info.driverIds.size(); ++d)
		{
			solver.drivers.push_back({ info.driverIds[d], info.driverWeights[d], info.driverSpaceIds[d] });
		}
	}
	solver.targets = edit.setTargets ? edit.targets : info.targetIds;

	std::vector<std::string> driverIds;
	std::vector<double> driverWeights;
	for (const RigPoseSolverDriverData& driver : solver.drivers)
	{
		driverIds.push_back(driver.source);
		driverWeights.push_back(driver.weight);
		if (info.isFloat && !driver.space.empty())
		{
			return fail("driver " + driver.source + ": a float driver has no space.");
		}
	}
	if (driverIds.empty() || solver.targets.empty())
	{
		return fail("a solver needs at least one driver and one target.");
	}
	if (hasRepeat(driverIds) || hasRepeat(solver.targets))
	{
		return fail("a driver or a target is listed twice.");
	}

	// A plug is the target of one solver at most.
	MObjectArray oOthers;
	findSolvers(DagUtils::getAbsoluteNamespace(oSolver), oOthers);
	for (unsigned int s = 0; s < oOthers.length(); ++s)
	{
		PoseSolverInfo other;
		if (MObjectHandle(oOthers[s]) == MObjectHandle(oSolver) || !readSolver(oOthers[s], other))
		{
			continue;
		}
		for (const std::string& target : solver.targets)
		{
			if (contains(other.targetIds, target))
			{
				return fail("the target " + target + " is already corrected by " + other.name + ".");
			}
		}
	}

	// The poses fitted to the new lists, as a pose file load fits them. It has to stay solvable, unless it was not before.
	PoseSet poses = info.poses;
	outResult.droppedDrivers = missingFrom(info.driverIds, driverIds);
	outResult.droppedTargets = missingFrom(info.targetIds, solver.targets);
	bool driversChanged = !outResult.droppedDrivers.empty() || !missingFrom(driverIds, info.driverIds).empty();
	for (std::size_t d = 0; d < info.driverIds.size() && !driversChanged; ++d)
	{
		for (const RigPoseSolverDriverData& driver : solver.drivers)
		{
			// The same driver in another space is another location.
			driversChanged = driversChanged || (driver.source == info.driverIds[d] && driver.space != info.driverSpaceIds[d]);
		}
	}
	PoseSolverConfig::reconcileIds(poses, driverIds, solver.targets, outResult.warnings);
	if (driversChanged)
	{
		for (const Pose& pose : poses.poses)
		{
			if (pose.kind == PoseKind::Base)
			{
				outResult.recapture.push_back(pose.name);
			}
		}
	}
	if (!poses.poses.empty())
	{
		RbfSolve::Solver trial;
		std::string error;
		if (!trial.configure(poses, driverIds, driverWeights, info.settings, error))
		{
			if (info.status.empty())
			{
				return fail("the poses could not be solved with these drivers and targets (" + error + "). Remove or recapture those poses first.");
			}
			outResult.warnings.push_back("the poses still cannot be solved: " + error);
		}
	}
	poses.stampIds(driverIds, solver.targets);
	const std::string poseData = poses.poses.empty() ? std::string() : poses.toJsonText();

	// The rig root is read before the node goes: the new solver is listed on it as the old one was.
	const MPlug pRigRoot = MPlug(oSolver, RigPoseSolverNode::aRigRoot).source();
	const MObject oRigRoot = pRigRoot.isNull() ? MObject::kNullObj : pRigRoot.node();

	std::vector<std::string> deleted;
	std::vector<std::string> consumers;
	CHECK_MSTATUS_AND_RETURN_IT(queueDeleteSolver(oSolver, dagMod, deleted, consumers));
	for (const std::string& consumer : consumers)
	{
		outResult.warnings.push_back(consumer);
	}
	return build({ solver }, rigNamespace, MString(), oRigRoot, dagMod, &poseData);
}
