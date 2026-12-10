#include "maya/shared/PoseSolverScene.h"
#include "core/Constants.h"
#include "core/JsonUtils.h"
#include "core/PoseSolverConfig.h"
#include "core/StringUtils.h"
#include "maya/nodes/Constraints.h"
#include "maya/nodes/Fixup.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cmath>

#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MItDependencyNodes.h>
#include <maya/MPlug.h>

namespace
{
	// An id's module or control name in the rig's namespace, unless it already has one.
	MString qualified(const MString& rigNamespace, const std::string& name)
	{
		if (name.find(':') != std::string::npos || rigNamespace.length() == 0)
		{
			return name.c_str();
		}
		return rigNamespace + ":" + name.c_str();
	}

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
		CHECK_MSTATUS_AND_RETURN_IT(RigTraversal::getRigControl(qualified(rigNamespace, controlName), oControl));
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

	double plugNumber(const MPlug& pPlug)
	{
		return pPlug.asDouble();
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
	if (!StringUtils::splitIdentifier(driverId, controlName, channelName) || !RigTraversal::getRigControl(qualified(rigNamespace, controlName), oControl))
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
	const MObject& oRigRoot, MDagModifier& dagMod)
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

		MObject oSolver;
		CHECK_MSTATUS_AND_RETURN_IT(RigPoseSolverNode::createPoseSolver(args, dagMod, oSolver));

		// One fixup on each target plug. Its name comes from the target, so two plugs of one module have two names.
		for (std::size_t t = 0; t < solver.targets.size(); ++t)
		{
			std::string moduleName;
			std::string plugName;
			StringUtils::splitIdentifier(solver.targets[t], moduleName, plugName);
			MObject oModule;
			RigModuleChildPlugInfo plugInfo;
			CHECK_MSTATUS_AND_RETURN_IT(RigModuleNodeBase::findModuleByName(qualified(rigNamespace, moduleName), oModule));
			CHECK_MSTATUS_AND_RETURN_IT(RigModuleNodeBase::resolveChildPlug(oModule, plugName.c_str(), plugInfo));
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
		MPlug(oSolver, RigPoseSolverNode::aMetric).asShort(), plugNumber(MPlug(oSolver, RigPoseSolverNode::aRadius)),
		plugNumber(MPlug(oSolver, RigPoseSolverNode::aTranslationScale)));

	const MPlug pDrivers(oSolver, RigPoseSolverNode::aDrivers);
	for (unsigned int d = 0; d < pDrivers.numElements(); ++d)
	{
		const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
		outInfo.driverIds.push_back(pDriver.child(RigPoseSolverNode::aDriverId).asString().asChar());
		outInfo.driverWeights.push_back(plugNumber(pDriver.child(RigPoseSolverNode::aDriverWeight)));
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
	stamped.idHash = PoseSet::idListHash(info.driverIds, info.targetIds);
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

	bool isIdentity(const VectorMath::Mat4& matrix)
	{
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				if (std::fabs(matrix.m[r][c] - (r == c ? 1.0 : 0.0)) > 1.0e-9)
				{
					return false;
				}
			}
		}
		return true;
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
		if (!isIdentity(motion))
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
