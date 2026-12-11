#include "maya/commands/PoseSolverCmds.h"
#include "core/Constants.h"
#include "core/PoseSet.h"
#include "core/PoseSolverConfig.h"
#include "core/RigTemplateValidation.h"
#include "core/StringUtils.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/shared/PoseSolverScene.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <maya/MArgDatabase.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MObjectArray.h>
#include <maya/MStringArray.h>

namespace
{
	constexpr const char* kPoseFlag{ "-pose" };
	constexpr const char* kCaptureFlag{ "-capture" };
	constexpr const char* kComboFlag{ "-combo" };
	constexpr const char* kFixupsFlag{ "-fixups" };
	constexpr const char* kControlPoseFlag{ "-controlPose" };
	constexpr const char* kFromControlsFlag{ "-fromControls" };
	constexpr const char* kTargetFlag{ "-target" };
	constexpr const char* kDriverFlag{ "-driver" };
	constexpr const char* kSpaceFlag{ "-space" };
	constexpr const char* kSolverFlag{ "-solver" };
	constexpr const char* kModeFlag{ "-mode" };
	constexpr const char* kNameFlag{ "-name" };
	constexpr const char* kToFlag{ "-toSolver" };
	constexpr const char* kFileFlag{ "-file" };
	constexpr const char* kSolversFlag{ "-solvers" };
	constexpr const char* kNamespaceFlag{ "-namespace" };
	constexpr const char* kTemplateFlag{ "-templateFile" };

	// The solver the command's one object names, read back.
	MStatus openSolver(const MArgDatabase& argData, const char* commandName, PoseSolverInfo& outInfo)
	{
		MString solverName;
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readSingleObject(argData, commandName, "pose solver", solverName));
		MObject oSolver;
		if (!DagUtils::getMObjectFromName(solverName, oSolver) || MFnDependencyNode(oSolver).typeId() != RigPoseSolverNode::id)
		{
			MGlobal::displayError(solverName + " is not a rigPoseSolver node.");
			return MStatus::kFailure;
		}
		return PoseSolverScene::readSolver(oSolver, outInfo);
	}

	// The poses as they would be saved must hold together and have a solve, or nothing is written.
	bool isSolvable(const PoseSolverInfo& info, const PoseSet& poses, std::string& outError)
	{
		RbfSolve::Solver trial;
		return poses.validate(outError) && trial.configure(poses, info.driverIds, info.driverWeights, info.settings, outError);
	}

	MStatus commit(const PoseSolverInfo& info, const PoseSet& poses, MDagModifier& dagMod, const char* commandName)
	{
		std::string error;
		if (!isSolvable(info, poses, error))
		{
			MGlobal::displayError(MString(commandName) + ": " + error.c_str());
			return MStatus::kFailure;
		}
		CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::writePoses(info.oSolver, info, poses, dagMod));
		return dagMod.doIt();
	}
}

// PoseSolverEditCmd ------------------------------------------------------------------------------
MStatus PoseSolverEditCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus PoseSolverEditCmd::undoIt()
{
	return fDagMod.undoIt();
}

bool PoseSolverEditCmd::isUndoable() const
{
	return true;
}

// setRigPose -------------------------------------------------------------------------------------
const char* SetRigPoseCmd::aCommandString = "setRigPose";

void* SetRigPoseCmd::creator()
{
	return new SetRigPoseCmd();
}

MSyntax SetRigPoseCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-p", kPoseFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-cap", kCaptureFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-cmb", kComboFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kComboFlag));
	CHECK_MSTATUS(syntax.addFlag("-fx", kFixupsFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-cp", kControlPoseFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-fc", kFromControlsFlag, MSyntax::kBoolean));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus SetRigPoseCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));
	std::string poseName;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kPoseFlag, aCommandString, poseName));

	bool capture = false;
	if (argData.isFlagSet(kCaptureFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kCaptureFlag, 0, capture));
	}
	std::vector<std::string> combo;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kComboFlag, combo));
	if (!capture && (!combo.empty() || argData.isFlagSet(kFixupsFlag)))
	{
		MGlobal::displayError(MString(aCommandString) + ": -combo and -fixups need -capture.");
		return MStatus::kFailure;
	}

	bool fromControls = false;
	if (argData.isFlagSet(kFromControlsFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kFromControlsFlag, 0, fromControls));
	}
	if (fromControls && (!capture || argData.isFlagSet(kFixupsFlag)))
	{
		MGlobal::displayError(MString(aCommandString) + ": -fromControls needs -capture, and reads the scene, so it does not go with -fixups.");
		return MStatus::kFailure;
	}

	PoseSet poses = info.poses;
	std::string error;
	MObjectArray oGhosts;
	MObjectArray oControls;
	if (!capture)
	{
		if (poses.indexOf(poseName) >= 0)
		{
			MGlobal::displayError(MString(aCommandString) + ": the solver already has a pose '" + poseName.c_str() + "'.");
			return MStatus::kFailure;
		}
		Pose undefinedPose;
		undefinedPose.name = poseName;
		poses.poses.push_back(undefinedPose);
	}
	else
	{
		std::map<std::string, FixupBlend::Trs> posed;
		bool hasFixups = false;
		if (argData.isFlagSet(kFixupsFlag))
		{
			std::string text;
			CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kFixupsFlag, aCommandString, text));
			if (!PoseSet::fixupsFromJsonText(text, posed, error))
			{
				MGlobal::displayError(MString(aCommandString) + ": " + error.c_str());
				return MStatus::kFailure;
			}
			hasFixups = true;
		}
		else
		{
			// With no fixups given, the ghosts (showRigPoseSolvers) say what the rig should do here. A solver with none is captured
			// for its location only.
			PoseSolverScene::readGhostFixups(info, posed, oGhosts);
			hasFixups = oGhosts.length() > 0;
			if (fromControls)
			{
				if (!PoseSolverScene::readControlFixups(info, posed, oControls, error))
				{
					MGlobal::displayError(MString(aCommandString) + ": " + error.c_str());
					return MStatus::kFailure;
				}
				hasFixups = true;
			}
		}
		if (!PoseSolverScene::capturePose(info, poseName, combo, hasFixups ? &posed : nullptr, poses, error))
		{
			MGlobal::displayError(MString(aCommandString) + ": " + error.c_str());
			return MStatus::kFailure;
		}
		if (!argData.isFlagSet(kControlPoseFlag))
		{
			nlohmann::json snapshot = PoseSolverScene::snapshotControls(info);
			if (!snapshot.empty())
			{
				poses.poses[static_cast<std::size_t>(poses.indexOf(poseName))].controlPose = std::move(snapshot);
			}
		}
	}

	if (argData.isFlagSet(kControlPoseFlag))
	{
		std::string text;
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kControlPoseFlag, aCommandString, text));
		const nlohmann::json controlPose = nlohmann::json::parse(text, nullptr, false);
		if (!controlPose.is_object())
		{
			MGlobal::displayError(MString(aCommandString) + ": -controlPose must be a JSON object of control names to channel values.");
			return MStatus::kFailure;
		}
		const int index = poses.indexOf(poseName);
		poses.poses[static_cast<std::size_t>(index)].controlPose = controlPose;
	}

	// The fixup output moves to where the ghosts and the controls were, so they start again from the new frame: a control left offset
	// would be moved by its own channels and by the fixup both.
	CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::queueResetOffsets(oGhosts, fDagMod));
	CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::queueResetOffsets(oControls, fDagMod));
	CHECK_MSTATUS_AND_RETURN_IT(commit(info, poses, fDagMod, aCommandString));
	setResult(MString(poseName.c_str()));
	return MStatus::kSuccess;
}

// removeRigPose ----------------------------------------------------------------------------------
const char* RemoveRigPoseCmd::aCommandString = "removeRigPose";

void* RemoveRigPoseCmd::creator()
{
	return new RemoveRigPoseCmd();
}

MSyntax RemoveRigPoseCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-p", kPoseFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus RemoveRigPoseCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));
	std::string poseName;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kPoseFlag, aCommandString, poseName));

	PoseSet poses = info.poses;
	const int index = poses.indexOf(poseName);
	if (index < 0)
	{
		MGlobal::displayError(MString(aCommandString) + ": the solver has no pose '" + poseName.c_str() + "'.");
		return MStatus::kFailure;
	}
	for (const Pose& pose : poses.poses)
	{
		if (std::find(pose.parents.begin(), pose.parents.end(), poseName) != pose.parents.end())
		{
			MGlobal::displayError(MString(aCommandString) + ": the combo '" + pose.name.c_str() + "' names '" + poseName.c_str() + "'. Remove it first.");
			return MStatus::kFailure;
		}
	}
	poses.poses.erase(poses.poses.begin() + index);
	return commit(info, poses, fDagMod, aCommandString);
}

// renameRigPose ----------------------------------------------------------------------------------
const char* RenameRigPoseCmd::aCommandString = "renameRigPose";

void* RenameRigPoseCmd::creator()
{
	return new RenameRigPoseCmd();
}

MSyntax RenameRigPoseCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-p", kPoseFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-n", kNameFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus RenameRigPoseCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));
	std::string poseName;
	std::string newName;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kPoseFlag, aCommandString, poseName));
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kNameFlag, aCommandString, newName));

	PoseSet poses = info.poses;
	const int index = poses.indexOf(poseName);
	if (index < 0)
	{
		MGlobal::displayError(MString(aCommandString) + ": the solver has no pose '" + poseName.c_str() + "'.");
		return MStatus::kFailure;
	}
	poses.poses[static_cast<std::size_t>(index)].name = newName;
	for (Pose& pose : poses.poses)
	{
		std::replace(pose.parents.begin(), pose.parents.end(), poseName, newName);
	}
	CHECK_MSTATUS_AND_RETURN_IT(commit(info, poses, fDagMod, aCommandString));
	setResult(MString(newName.c_str()));
	return MStatus::kSuccess;
}

// mirrorRigSolverPose ----------------------------------------------------------------------------------
const char* MirrorRigSolverPoseCmd::aCommandString = "mirrorRigSolverPose";

void* MirrorRigSolverPoseCmd::creator()
{
	return new MirrorRigSolverPoseCmd();
}

MSyntax MirrorRigSolverPoseCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-p", kPoseFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-ts", kToFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus MirrorRigSolverPoseCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo source;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, source));
	std::string poseName;
	std::string otherName;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kPoseFlag, aCommandString, poseName));
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kToFlag, aCommandString, otherName));

	MObject oOther;
	PoseSolverInfo other;
	if (!DagUtils::getMObjectFromName(otherName.c_str(), oOther))
	{
		MGlobal::displayError(MString(aCommandString) + ": no node " + otherName.c_str() + ".");
		return MStatus::kFailure;
	}
	CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::readSolver(oOther, other));

	if (source.isFloat != other.isFloat || source.driverIds.size() != other.driverIds.size() || source.targetIds.size() != other.targetIds.size())
	{
		MGlobal::displayError(MString(aCommandString) + ": the two solvers must have the same mode and the same number of drivers and targets.");
		return MStatus::kFailure;
	}
	const int index = source.poses.indexOf(poseName);
	if (index < 0)
	{
		MGlobal::displayError(MString(aCommandString) + ": the solver has no pose '" + poseName.c_str() + "'.");
		return MStatus::kFailure;
	}

	// The two solvers' ids pair by position, the way a template's mirror pairs them.
	const MString sourceNamespace = DagUtils::getTrimmedNamespace(source.oSolver);
	const PoseSet reflected = source.poses.mirrored(
		PoseSolverConfig::pairedIdMapper(source.driverIds, other.driverIds, source.targetIds, other.targetIds),
		[&sourceNamespace](const std::string& id)
		{
			return PoseSolverScene::channelNegates(sourceNamespace, id);
		});

	PoseSet poses = other.poses;
	const Pose& mirroredPose = reflected.poses[static_cast<std::size_t>(index)];
	const int existing = poses.indexOf(poseName);
	if (existing >= 0)
	{
		poses.poses[static_cast<std::size_t>(existing)] = mirroredPose;
	}
	else
	{
		poses.poses.push_back(mirroredPose);
	}
	CHECK_MSTATUS_AND_RETURN_IT(commit(other, poses, fDagMod, aCommandString));
	setResult(MString(poseName.c_str()));
	return MStatus::kSuccess;
}

// saveRigSolverPoses -----------------------------------------------------------------------------------
const char* SaveRigSolverPosesCmd::aCommandString = "saveRigSolverPoses";

void* SaveRigSolverPosesCmd::creator()
{
	return new SaveRigSolverPosesCmd();
}

bool SaveRigSolverPosesCmd::isUndoable() const
{
	return false;
}

MSyntax SaveRigSolverPosesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-f", kFileFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus SaveRigSolverPosesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));
	MString path;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readFilePath(argData, kFileFlag, aCommandString, path));

	PoseSet stamped = info.poses;
	stamped.stampIds(info.driverIds, info.targetIds);
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::writeTextFile(path, "pose", stamped.toJsonText()));
	setResult(path);
	return MStatus::kSuccess;
}

// loadRigSolverPoses -----------------------------------------------------------------------------------
const char* LoadRigSolverPosesCmd::aCommandString = "loadRigSolverPoses";

void* LoadRigSolverPosesCmd::creator()
{
	return new LoadRigSolverPosesCmd();
}

MSyntax LoadRigSolverPosesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-f", kFileFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus LoadRigSolverPosesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));
	MString path;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readFilePath(argData, kFileFlag, aCommandString, path));
	std::string text;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readTextFile(path, "pose", text));

	PoseSet poses;
	std::string error;
	if (!PoseSet::fromJsonText(text, poses, error))
	{
		MGlobal::displayError(MString(aCommandString) + ": " + path + ": " + error.c_str());
		return MStatus::kFailure;
	}
	std::vector<std::string> warnings;
	const bool mismatch = PoseSolverConfig::reconcileIds(poses, info.driverIds, info.targetIds, warnings);
	for (const std::string& warning : warnings)
	{
		MGlobal::displayWarning(MString(aCommandString) + ": " + warning.c_str());
	}

	CHECK_MSTATUS_AND_RETURN_IT(commit(info, poses, fDagMod, aCommandString));
	setResult(MString(mismatch ? "idMismatch" : "ok"));
	return MStatus::kSuccess;
}

// getRigPoseSolver -------------------------------------------------------------------------------
const char* GetRigPoseSolverCmd::aCommandString = "getRigPoseSolver";

void* GetRigPoseSolverCmd::creator()
{
	return new GetRigPoseSolverCmd();
}

bool GetRigPoseSolverCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigPoseSolverCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus GetRigPoseSolverCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	PoseSolverInfo info;
	CHECK_MSTATUS_AND_RETURN_IT(openSolver(argData, aCommandString, info));

	nlohmann::json report = nlohmann::json::object();
	report[PoseSolverReport::Name] = info.name;
	report[PoseSolverReport::Mode] = info.isFloat ? PoseSolverModes::Float : PoseSolverModes::Matrix;
	report[PoseSolverReport::Drivers] = info.driverIds;
	nlohmann::json driverSpecs = nlohmann::json::array();
	for (std::size_t d = 0; d < info.driverIds.size(); ++d)
	{
		nlohmann::json spec = nlohmann::json::object();
		spec[TemplateKey::SolverDriverSource] = info.driverIds[d];
		spec[TemplateKey::SolverDriverSpace] = info.driverSpaceIds[d];
		spec[TemplateKey::DriverWeight] = info.driverWeights[d];
		driverSpecs.push_back(spec);
	}
	report[PoseSolverReport::DriverSpecs] = driverSpecs;
	report[PoseSolverReport::Targets] = info.targetIds;
	report[PoseSolverReport::Status] = info.status;
	nlohmann::json weights = nlohmann::json::object();
	const std::vector<double> live = PoseSolverScene::liveWeights(info.oSolver, info.poses.poses.size());
	for (std::size_t i = 0; i < live.size(); ++i)
	{
		weights[info.poses.poses[i].name] = live[i];
	}
	report[PoseSolverReport::Weights] = weights;
	report[PoseSolverReport::Poses] =nlohmann::json::parse(info.poses.toJsonText());
	setResult(MString(report.dump().c_str()));
	return MStatus::kSuccess;
}

// getRigPoseSolverCandidates ---------------------------------------------------------------------
const char* GetRigPoseSolverCandidatesCmd::aCommandString = "getRigPoseSolverCandidates";

void* GetRigPoseSolverCandidatesCmd::creator()
{
	return new GetRigPoseSolverCandidatesCmd();
}

bool GetRigPoseSolverCandidatesCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigPoseSolverCandidatesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-ns", kNamespaceFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-tg", kTargetFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kTargetFlag));
	CHECK_MSTATUS(syntax.addFlag("-drv", kDriverFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kDriverFlag));
	CHECK_MSTATUS(syntax.addFlag("-spc", kSpaceFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kSpaceFlag));
	CHECK_MSTATUS(syntax.addFlag("-sv", kSolverFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-md", kModeFlag, MSyntax::kString));
	return syntax;
}

MStatus GetRigPoseSolverCandidatesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MString rigNamespace;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readNamespace(argData, kNamespaceFlag, rigNamespace));
	std::vector<std::string> targetIds;
	std::vector<std::string> driverIds;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kTargetFlag, targetIds));
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kDriverFlag, driverIds));

	// A solver being edited: its own targets are not taken, and it names the mode unless the flag does.
	MObject oSolver;
	bool isFloat = false;
	if (argData.isFlagSet(kSolverFlag))
	{
		MString solverName;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSolverFlag, 0, solverName));
		if (!DagUtils::getMObjectFromName(solverName, oSolver) || MFnDependencyNode(oSolver).typeId() != RigPoseSolverNode::id)
		{
			MGlobal::displayError(solverName + " is not a rigPoseSolver node.");
			return MStatus::kFailure;
		}
		isFloat = MPlug(oSolver, RigPoseSolverNode::aMode).asShort() == PoseSolverModes::FloatIndex;
	}
	if (argData.isFlagSet(kModeFlag))
	{
		MString mode;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kModeFlag, 0, mode));
		if (enumIndexOf(PoseSolverModes::All, mode.asChar()) < 0)
		{
			MGlobal::displayError(MString(aCommandString) + ": mode must be 'matrix' or 'float'.");
			return MStatus::kFailure;
		}
		isFloat = mode == PoseSolverModes::Float;
	}
	// A driver's space is read by the solver like the driver is, so it loops where the driver does.
	std::vector<std::string> spaceIds;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kSpaceFlag, spaceIds));
	driverIds.insert(driverIds.end(), spaceIds.begin(), spaceIds.end());

	std::vector<PoseSolverScene::TargetCandidate> candidates;
	CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::listTargetCandidates(rigNamespace, driverIds, isFloat, oSolver, candidates));

	nlohmann::json report = nlohmann::json::object();
	nlohmann::json targets = nlohmann::json::array();
	for (const PoseSolverScene::TargetCandidate& candidate : candidates)
	{
		nlohmann::json entry = nlohmann::json::object();
		entry[PoseCandidateReport::Id] = candidate.id;
		entry[PoseCandidateReport::Control] = std::string(DagUtils::getPartialPathName(candidate.oControl).asChar());
		entry[PoseCandidateReport::Solver] = candidate.solver;
		entry[PoseCandidateReport::LoopsWith] = candidate.loopsWith;
		entry[PoseCandidateReport::Reason] = candidate.reason;
		targets.push_back(entry);
	}
	report[PoseCandidateReport::Targets] = targets;

	if (!targetIds.empty())
	{
		std::vector<std::string> candidateDrivers;
		std::vector<PoseSolverScene::BlockedDriver> blocked;
		CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::listDriverCandidates(rigNamespace, targetIds, candidateDrivers, &blocked));
		report[PoseCandidateReport::Drivers] = candidateDrivers;
		nlohmann::json blockedList = nlohmann::json::array();
		for (const PoseSolverScene::BlockedDriver& driver : blocked)
		{
			nlohmann::json entry = nlohmann::json::object();
			entry[PoseCandidateReport::Id] = driver.id;
			entry[PoseCandidateReport::Target] = driver.target;
			entry[PoseCandidateReport::Reason] = driver.reason;
			blockedList.push_back(entry);
		}
		report[PoseCandidateReport::BlockedDrivers] = blockedList;
	}
	setResult(MString(report.dump().c_str()));
	return MStatus::kSuccess;
}

// showRigPoseSolvers -----------------------------------------------------------------------------
const char* ShowRigPoseSolversCmd::aCommandString = "showRigPoseSolvers";

void* ShowRigPoseSolversCmd::creator()
{
	return new ShowRigPoseSolversCmd();
}

MSyntax ShowRigPoseSolversCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-ns", kNamespaceFlag, MSyntax::kString));
	return syntax;
}

MStatus ShowRigPoseSolversCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readNamespace(argData, kNamespaceFlag, fNamespace));

	MObjectArray oSolvers;
	PoseSolverScene::findSolvers(MString(":") + fNamespace, oSolvers);
	if (oSolvers.length() == 0)
	{
		MGlobal::displayWarning(MString(aCommandString) + ": there are no pose solvers in the namespace '" + fNamespace + "'.");
		setResult(MStringArray());
		return MStatus::kSuccess;
	}

	// Nodes are created relative to the current namespace, so it is the rig's while they are made.
	ScopedRigNamespace scopedNamespace(fNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	MObjectArray oDisplays;
	std::string error;
	status = PoseSolverScene::queueCreateDisplays(oSolvers, fDagMod, oDisplays, error);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": " + (error.empty() ? "the displays could not be made" : error.c_str()));
		fDagMod.undoIt();
		return MStatus::kFailure;
	}
	MStringArray names;
	for (unsigned int i = 0; i < oDisplays.length(); ++i)
	{
		names.append(DagUtils::getPartialPathName(oDisplays[i]));
	}
	setResult(names);
	return MStatus::kSuccess;
}

MStatus ShowRigPoseSolversCmd::redoIt()
{
	ScopedRigNamespace scopedNamespace(fNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	return fDagMod.doIt();
}

// hideRigPoseSolvers -----------------------------------------------------------------------------
const char* HideRigPoseSolversCmd::aCommandString = "hideRigPoseSolvers";

void* HideRigPoseSolversCmd::creator()
{
	return new HideRigPoseSolversCmd();
}

MSyntax HideRigPoseSolversCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-ns", kNamespaceFlag, MSyntax::kString));
	return syntax;
}

MStatus HideRigPoseSolversCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MString rigNamespace;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readNamespace(argData, kNamespaceFlag, rigNamespace));

	MObjectArray oGhosts;
	MObjectArray oDraws;
	PoseSolverScene::findGhosts(MString(":") + rigNamespace, oGhosts);
	PoseSolverScene::findPoseDraws(MString(":") + rigNamespace, oDraws);
	MObjectArray oAll;
	MStringArray names;
	for (const MObjectArray* pList : { &oGhosts, &oDraws })
	{
		for (unsigned int i = 0; i < pList->length(); ++i)
		{
			oAll.append((*pList)[i]);
			names.append(DagUtils::getPartialPathName((*pList)[i]));
		}
	}
	CHECK_MSTATUS_AND_RETURN_IT(PoseSolverScene::queueDeleteDisplays(oAll, fDagMod));
	CHECK_MSTATUS_AND_RETURN_IT(fDagMod.doIt());
	setResult(names);
	return MStatus::kSuccess;
}

// createRigPoseSolvers ---------------------------------------------------------------------------
const char* CreateRigPoseSolversCmd::aCommandString = "createRigPoseSolvers";

void* CreateRigPoseSolversCmd::creator()
{
	return new CreateRigPoseSolversCmd();
}

MSyntax CreateRigPoseSolversCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-sl", kSolversFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-ns", kNamespaceFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-tf", kTemplateFlag, MSyntax::kString));
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus CreateRigPoseSolversCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	std::string text;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kSolversFlag, aCommandString, text));
	MString rigNamespace;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readNamespace(argData, kNamespaceFlag, rigNamespace));
	MString templatePath;
	if (argData.isFlagSet(kTemplateFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kTemplateFlag, 0, templatePath));
	}

	const nlohmann::json list = nlohmann::json::parse(text, nullptr, false);
	ValidationReport report;
	if (list.is_discarded())
	{
		report.addError(kSolversFlag, "is not valid JSON");
	}
	else
	{
		RigTemplateValidation::checkPoseSolverList(list, report);
	}
	std::vector<RigPoseSolverData> solvers;
	if (!report.hasErrors())
	{
		try
		{
			solvers = list.get<std::vector<RigPoseSolverData>>();
		}
		catch (const std::exception& e)
		{
			report.addError(kSolversFlag, std::string("a value has the wrong type: ") + e.what());
		}
	}
	for (const RigPoseSolverData& solver : solvers)
	{
		if (solver.mirror)
		{
			report.addError(solver.name, "'mirror' is expanded by a template build: list both sides here");
		}
	}
	if (!report.hasErrors())
	{
		PoseSolverScene::checkPoseFiles(solvers, templatePath, report);
	}
	ReportUtils::displayReport(report);
	if (report.hasErrors())
	{
		return MStatus::kFailure;
	}

	// Nodes are created in the current namespace, so it is the rig's while they are made.
	fNamespace = rigNamespace;
	ScopedRigNamespace scopedNamespace(rigNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	status = PoseSolverScene::build(solvers, rigNamespace, templatePath, MObject::kNullObj, fDagMod);
	if (!status)
	{
		fDagMod.undoIt();
		return status;
	}

	MStringArray names;
	for (const RigPoseSolverData& solver : solvers)
	{
		names.append(rigNamespace.length() == 0 ? MString(solver.name.c_str()) : rigNamespace + ":" + solver.name.c_str());
	}
	setResult(names);
	return MStatus::kSuccess;
}

MStatus CreateRigPoseSolversCmd::redoIt()
{
	ScopedRigNamespace scopedNamespace(fNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	return fDagMod.doIt();
}
