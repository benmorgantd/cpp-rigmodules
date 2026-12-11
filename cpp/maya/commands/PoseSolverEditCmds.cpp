#include "maya/commands/PoseSolverEditCmds.h"
#include "core/Constants.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/shared/PoseSolverScene.h"
#include "maya/shared/Utilities.h"

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <maya/MArgDatabase.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MNamespace.h>
#include <maya/MStringArray.h>

namespace
{
	constexpr const char* kDriversFlag{ "-drivers" };
	constexpr const char* kTargetFlag{ "-target" };

	// The rigPoseSolver node the command's one object names.
	MStatus findSolver(const MArgDatabase& argData, const char* commandName, MObject& oOutSolver)
	{
		MString solverName;
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readSingleObject(argData, commandName, "pose solver", solverName));
		if (!DagUtils::getMObjectFromName(solverName, oOutSolver) || MFnDependencyNode(oOutSolver).typeId() != RigPoseSolverNode::id)
		{
			MGlobal::displayError(solverName + " is not a rigPoseSolver node.");
			return MStatus::kFailure;
		}
		return MStatus::kSuccess;
	}

	// The namespace a node is in, without the colons at its ends ("" for the root).
	MString namespaceOf(const MObject& oNode)
	{
		const MString absolute = DagUtils::getAbsoluteNamespace(oNode);
		return absolute.length() > 1 ? absolute.substring(1, absolute.length() - 1) : MString();
	}
}

// deleteRigPoseSolver ----------------------------------------------------------------------------
const char* DeleteRigPoseSolverCmd::aCommandString = "deleteRigPoseSolver";

void* DeleteRigPoseSolverCmd::creator()
{
	return new DeleteRigPoseSolverCmd();
}

MSyntax DeleteRigPoseSolverCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus DeleteRigPoseSolverCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MObject oSolver;
	CHECK_MSTATUS_AND_RETURN_IT(findSolver(argData, aCommandString, oSolver));

	std::vector<std::string> deleted;
	std::vector<std::string> warnings;
	status = PoseSolverScene::queueDeleteSolver(oSolver, fDagMod, deleted, warnings);
	if (!status)
	{
		fDagMod.undoIt();
		return status;
	}
	for (const std::string& warning : warnings)
	{
		MGlobal::displayWarning(MString(aCommandString) + ": " + warning.c_str());
	}
	MStringArray names;
	for (const std::string& name : deleted)
	{
		names.append(name.c_str());
	}
	setResult(names);
	return MStatus::kSuccess;
}

// editRigPoseSolver ------------------------------------------------------------------------------
const char* EditRigPoseSolverCmd::aCommandString = "editRigPoseSolver";

void* EditRigPoseSolverCmd::creator()
{
	return new EditRigPoseSolverCmd();
}

MSyntax EditRigPoseSolverCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-drs", kDriversFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-tg", kTargetFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kTargetFlag));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus EditRigPoseSolverCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MObject oSolver;
	CHECK_MSTATUS_AND_RETURN_IT(findSolver(argData, aCommandString, oSolver));

	PoseSolverScene::SolverEdit edit;
	if (argData.isFlagSet(kDriversFlag))
	{
		std::string text;
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringFlag(argData, kDriversFlag, aCommandString, text));
		const nlohmann::json list = nlohmann::json::parse(text, nullptr, false);
		if (list.is_discarded() || !list.is_array())
		{
			MGlobal::displayError(MString(aCommandString) + ": drivers must be a JSON list of {\"source\": ..., \"weight\": ..., \"space\": ...}.");
			return MStatus::kFailure;
		}
		try
		{
			edit.drivers = list.get<std::vector<RigPoseSolverDriverData>>();
		}
		catch (const std::exception& e)
		{
			MGlobal::displayError(MString(aCommandString) + ": a driver has the wrong type: " + e.what());
			return MStatus::kFailure;
		}
		edit.setDrivers = true;
	}
	if (argData.isFlagSet(kTargetFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kTargetFlag, edit.targets));
		edit.setTargets = true;
	}
	if (!edit.setDrivers && !edit.setTargets)
	{
		MGlobal::displayError(MString(aCommandString) + ": give drivers, target, or both.");
		return MStatus::kFailure;
	}

	// The new nodes are made in the solver's namespace, so it is the current one while they are.
	fNamespace = namespaceOf(oSolver);
	ScopedRigNamespace scopedNamespace(fNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	const std::string name = MNamespace::stripNamespaceFromName(MFnDependencyNode(oSolver).name()).asChar();
	PoseSolverScene::SolverEditResult result;
	status = PoseSolverScene::queueEditSolver(oSolver, edit, fDagMod, result);
	if (!status)
	{
		fDagMod.undoIt();
		return status;
	}
	for (const std::string& warning : result.warnings)
	{
		MGlobal::displayWarning(MString(aCommandString) + ": " + warning.c_str());
	}

	nlohmann::json report = nlohmann::json::object();
	report[PoseEditReport::Name] = name;
	report[PoseEditReport::Warnings] = result.warnings;
	report[PoseEditReport::Recapture] = result.recapture;
	report[PoseEditReport::DroppedDrivers] = result.droppedDrivers;
	report[PoseEditReport::DroppedTargets] = result.droppedTargets;
	setResult(MString(report.dump().c_str()));
	return MStatus::kSuccess;
}

MStatus EditRigPoseSolverCmd::redoIt()
{
	ScopedRigNamespace scopedNamespace(fNamespace);
	CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
	return fDagMod.doIt();
}
