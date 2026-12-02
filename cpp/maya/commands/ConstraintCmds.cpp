#include "maya/commands/ConstraintCmds.h"
#include "core/Constants.h"
#include "core/NamingConvention.h"
#include "core/StringUtils.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <cstddef>
#include <string>
#include <vector>

#include <maya/MArgDatabase.h>
#include <maya/MArgList.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MNamespace.h>
#include <maya/MPlug.h>

namespace
{
	// Code reads flags by long name only. MSyntax::addFlag requires a short name of at most 3 letters
	// (a long name there is rejected and the flag silently never registers), so short names appear only in newSyntax().
	// -weight is one driver's weight in createRigConstraint and every driver's in setRigConstraintWeights.
	constexpr const char* kNameFlag{ "-name" };
	constexpr const char* kDriverFlag{ "-driver" };
	constexpr const char* kLabelFlag{ "-label" };
	constexpr const char* kWeightFlag{ "-weight" };
	constexpr const char* kTypeFlag{ "-type" };

	// Fills everything createConstraint needs from the control and the flags. Resolves every driver socket
	// before anything is queued, so a bad name leaves the scene untouched.
	MStatus readConstraintBuildArgs(const MArgDatabase& argData, const MString& controlName, ConstraintBuildArgs& outArgs)
	{
		MStatus status;
		if (!DagUtils::getMObjectFromName(controlName, outArgs.oControl))
		{
			MGlobal::displayError(MString("Control not found: ") + controlName);
			return MStatus::kFailure;
		}

		status = RigModuleNodeBase::resolveControlChildPlug(outArgs.oControl, outArgs.oModule, outArgs.plugIndex);
		if (!status)
		{
			return status;   // helper already reported why the control has no child plug
		}

		// Drivers are socket ids within the control's rig. From an absolute name this is ":rig", or "" for the root,
		// so "<ns>:<module>" stays absolute and does not depend on the current namespace.
		const MString rigNamespace = MNamespace::getNamespaceFromName(MFnDependencyNode(outArgs.oControl).absoluteName());

		MString type(ConstraintTypes::Parent);
		if (argData.isFlagSet(kTypeFlag))
		{
			status = argData.getFlagArgument(kTypeFlag, 0, type);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		outArgs.type = ConstraintTypes::indexOf(type.asChar());
		if (outArgs.type < 0)
		{
			MGlobal::displayError(MString("Unknown constraint -type '") + type + "' (has: "
				+ StringUtils::joinNames(ConstraintTypes::All).c_str() + ").");
			return MStatus::kFailure;
		}

		std::vector<std::string> driverIds;
		std::vector<std::string> labels;
		std::vector<double> weights;
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kDriverFlag, driverIds));
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readStringList(argData, kLabelFlag, labels));
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readDoubleList(argData, kWeightFlag, weights));
		if (driverIds.empty() || (!labels.empty() && labels.size() != driverIds.size()) || (!weights.empty() && weights.size() != driverIds.size()))
		{
			MGlobal::displayError("Give at least one -driver, and either no -label or one -label per -driver, and either no -weight or one -weight per -driver.");
			return MStatus::kFailure;
		}

		for (std::size_t i = 0; i < driverIds.size(); ++i)
		{
			ConstraintDriverInfo driver;
			if (!labels.empty())
			{
				driver.label = labels[i];
			}

			// A socket is "module.socket" and a control is its name, which has no dot.
			status = driverIds[i].find('.') == std::string::npos
				? RigConstraintNode::resolveControlDriver(driverIds[i], rigNamespace, driver)
				: RigConstraintNode::resolveSocket(driverIds[i], rigNamespace, driver);
			if (!status)
			{
				return status;   // helper already reported which driver failed
			}

			// Not given: the first driver is the whole constraint, as in a template.
			driver.weight = weights.empty() ? (i == 0 ? 1.0 : 0.0) : weights[i];
			outArgs.drivers.push_back(driver);
		}

		// The default is the control's name with the constraint kind: arm_00_L_CTRL gives arm_00_L_CON.
		NamingConvention::Name parsedControl;
		const std::string controlNodeName = MNamespace::stripNamespaceFromName(MFnDependencyNode(outArgs.oControl).name()).asChar();
		if (!NamingConvention::parse(controlNodeName, parsedControl))
		{
			MGlobal::displayError(MString("The control '") + controlNodeName.c_str() + "' is not named " + NamingConvention::Form + ", so a constraint name can't be made from it. Pass -name.");
			return MStatus::kFailure;
		}
		parsedControl.kind = NamingConvention::Kind::Constraint;
		MString name = NamingConvention::format(parsedControl).c_str();
		if (argData.isFlagSet(kNameFlag))
		{
			status = argData.getFlagArgument(kNameFlag, 0, name);
			CHECK_MSTATUS_AND_RETURN_IT(status);

			NamingConvention::Name givenName;
			const std::string givenText = MNamespace::stripNamespaceFromName(name).asChar();
			if (!NamingConvention::parse(givenText, givenName) || givenName.kind != NamingConvention::Kind::Constraint)
			{
				MGlobal::displayError(MString("The constraint name '") + givenText.c_str() + "' must be " + NamingConvention::Form + " ending in "
					+ NamingConvention::kindToken(NamingConvention::Kind::Constraint) + ".");
				return MStatus::kFailure;
			}
		}
		// An unqualified name goes in the control's rig namespace. Absolute, so redo does not depend on the current namespace.
		if (name.index(':') < 0)
		{
			name = rigNamespace + ":" + name;
		}
		outArgs.name = name.asChar();

		// Null when the module is connected to no rig root.
		outArgs.oRigRoot = RigTraversal::findModuleRigRoot(outArgs.oModule);

		return MStatus::kSuccess;
	}

}

// ------------------------------------------------------------------
// createRigConstraint
// ------------------------------------------------------------------
const char* CreateRigConstraintCmd::aCommandString = "createRigConstraint";

CreateRigConstraintCmd::CreateRigConstraintCmd()
{
}

CreateRigConstraintCmd::~CreateRigConstraintCmd()
{
}

void* CreateRigConstraintCmd::creator()
{
	return new CreateRigConstraintCmd();
}

bool CreateRigConstraintCmd::isUndoable() const
{
	return true;
}

MSyntax CreateRigConstraintCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-n", kNameFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-d", kDriverFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kDriverFlag));
	CHECK_MSTATUS(syntax.addFlag("-l", kLabelFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kLabelFlag));
	CHECK_MSTATUS(syntax.addFlag("-w", kWeightFlag, MSyntax::kDouble));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kWeightFlag));
	CHECK_MSTATUS(syntax.addFlag("-t", kTypeFlag, MSyntax::kString));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus CreateRigConstraintCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError("Error parsing createRigConstraint arguments.");
		return status;
	}

	MString controlName;
	status = CommandUtils::readSingleObject(argData, aCommandString, "node name", controlName);
	if (!status)
	{
		return status;
	}

	ConstraintBuildArgs buildArgs;
	status = readConstraintBuildArgs(argData, controlName, buildArgs);
	if (!status)
	{
		return status;
	}

	MObject oConstraint;
	status = RigConstraintNode::createConstraint(buildArgs, fDagMod, oConstraint);
	if (!status)
	{
		return status;   // createConstraint reports its own errors
	}

	setResult(MFnDependencyNode(oConstraint).name());
	return MStatus::kSuccess;
}

// createConstraint already ran both doIt stages. After an undo, doIt on the same modifier performs the operations again.
MStatus CreateRigConstraintCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus CreateRigConstraintCmd::undoIt()
{
	return fDagMod.undoIt();
}

// ------------------------------------------------------------------
// setRigConstraintWeights
// ------------------------------------------------------------------
const char* SetConstraintWeightsCmd::aCommandString = "setRigConstraintWeights";

SetConstraintWeightsCmd::SetConstraintWeightsCmd()
{
}

SetConstraintWeightsCmd::~SetConstraintWeightsCmd()
{
}

void* SetConstraintWeightsCmd::creator()
{
	return new SetConstraintWeightsCmd();
}

bool SetConstraintWeightsCmd::isUndoable() const
{
	return true;
}

MSyntax SetConstraintWeightsCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-w", kWeightFlag, MSyntax::kDouble));
	CHECK_MSTATUS(syntax.makeFlagMultiUse(kWeightFlag));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus SetConstraintWeightsCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError("Error parsing setRigConstraintWeights arguments.");
		return status;
	}

	MString constraintName;
	status = CommandUtils::readSingleObject(argData, aCommandString, "node name", constraintName);
	if (!status)
	{
		return status;
	}

	MObject oConstraint;
	if (!DagUtils::getMObjectFromName(constraintName, oConstraint)
		|| MFnDependencyNode(oConstraint).typeId() != RigConstraintNode::id)
	{
		MGlobal::displayError(constraintName + " is not a rigConstraint node.");
		return MStatus::kFailure;
	}

	std::vector<double> weights;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readDoubleList(argData, kWeightFlag, weights));
	if (weights.empty())
	{
		MGlobal::displayError("setRigConstraintWeights needs one -weight per driver.");
		return MStatus::kFailure;
	}

	return RigConstraintNode::matchToWeights(oConstraint, weights, fDagMod);
}

MStatus SetConstraintWeightsCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus SetConstraintWeightsCmd::undoIt()
{
	return fDagMod.undoIt();
}
