#include "maya/commands/RemapCmds.h"
#include "maya/nodes/Remap.h"
#include "maya/shared/Utilities.h"

#include <string>

#include <maya/MArgDatabase.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>

// getRigRemap -------------------------------------------------------------------------------------
const char* GetRigRemapCmd::aCommandString = "getRigRemap";

void* GetRigRemapCmd::creator()
{
	return new GetRigRemapCmd();
}

bool GetRigRemapCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigRemapCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus GetRigRemapCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MString nodeName;
	status = CommandUtils::readSingleObject(argData, aCommandString, "rigRemap node", nodeName);
	if (!status)
	{
		return status;
	}
	MObject oRemap;
	status = DagUtils::getMObjectFromName(nodeName, oRemap);
	if (!status || MFnDependencyNode(oRemap).typeId() != RigRemapNode::id)
	{
		MGlobal::displayError(MString(aCommandString) + ": " + nodeName + " is not a rigRemap node.");
		return MStatus::kFailure;
	}

	std::string json;
	status = RigRemapNode::readChannelsJson(oRemap, json);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": could not read the channels of " + nodeName + ".");
		return status;
	}
	setResult(MString(json.c_str()));
	return MStatus::kSuccess;
}
