#include "maya/commands/ConstraintCmds.h"
#include "core/Constants.h"
#include "core/NamingConvention.h"
#include "core/StringUtils.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/SlotOverrideScene.h"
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

	// One driver from its id: a socket is "module.socket" and a control is its name, which has no dot. An empty label takes the id.
	MStatus resolveDriver(const std::string& driverId, const std::string& label, double weight, const MString& rigNamespace, ConstraintDriverInfo& outDriver)
	{
		outDriver.label = label;
		outDriver.weight = weight;
		return driverId.find('.') == std::string::npos
			? RigConstraintNode::resolveControlDriver(driverId, rigNamespace, outDriver)
			: RigConstraintNode::resolveSocket(driverId, rigNamespace, outDriver);
	}

	// The constraint on a control, by the control's name, for the commands that extend one. A control with no child plug has none: its
	// drivers are on its module, and outIsSlot is set with oOutConstraint left null.
	MStatus readControlConstraint(const MArgDatabase& argData, const char* commandName, MObject& oOutControl, MObject& oOutConstraint, bool& outIsSlot)
	{
		MString controlName;
		MStatus status = CommandUtils::readSingleObject(argData, commandName, "control name", controlName);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = RigTraversal::getRigControl(controlName, oOutControl);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		outIsSlot = false;
		if (RigConstraintNode::findControlConstraint(oOutControl, oOutConstraint))
		{
			return MStatus::kSuccess;
		}
		if (SlotOverrideScene::hasOverride(oOutControl))
		{
			outIsSlot = true;
			return MStatus::kSuccess;
		}
		MGlobal::displayError(controlName + " has no constraint. Make one with createRigConstraint.");
		return MStatus::kFailure;
	}

	// Fills everything createConstraint needs from the control and the flags. Resolves every driver socket
	// before anything is queued, so a bad name leaves the scene untouched.
	// A control with no child plug of its own is a slot target (outIsSlot): oModule and plugIndex (its slot) are set, and the name is not read.
	MStatus readConstraintBuildArgs(const MArgDatabase& argData, const MString& controlName, ConstraintBuildArgs& outArgs, bool& outIsSlot)
	{
		MStatus status;
		if (!DagUtils::getMObjectFromName(controlName, outArgs.oControl))
		{
			MGlobal::displayError(MString("Control not found: ") + controlName);
			return MStatus::kFailure;
		}

		outIsSlot = SlotOverrideScene::findSlotTarget(outArgs.oControl, outArgs.oModule, outArgs.plugIndex);
		if (!outIsSlot)
		{
			status = RigModuleNodeBase::resolveControlChildPlug(outArgs.oControl, outArgs.oModule, outArgs.plugIndex);
			if (!status)
			{
				return status;   // helper already reported why the control has no child plug
			}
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
			// Not given: the first driver is the whole constraint, as in a template.
			ConstraintDriverInfo driver;
			status = resolveDriver(driverIds[i], labels.empty() ? std::string() : labels[i], weights.empty() ? (i == 0 ? 1.0 : 0.0) : weights[i],
				rigNamespace, driver);
			if (!status)
			{
				return status;   // helper already reported which driver failed
			}
			outArgs.drivers.push_back(driver);
		}

		if (outIsSlot)
		{
			if (argData.isFlagSet(kNameFlag))
			{
				MGlobal::displayError(MString(kNameFlag) + " does not apply to " + controlName + ": a control with no child plug has no constraint node to name.");
				return MStatus::kFailure;
			}
			return MStatus::kSuccess;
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
	bool isSlot = false;
	status = readConstraintBuildArgs(argData, controlName, buildArgs, isSlot);
	if (!status)
	{
		return status;
	}

	if (isSlot)
	{
		SlotOverrideBuildArgs slotArgs;
		slotArgs.oControl = buildArgs.oControl;
		slotArgs.type = buildArgs.type;
		slotArgs.drivers = buildArgs.drivers;
		fSlotModule = buildArgs.oModule;
		fFirstElement = SlotOverrideScene::nextElementIndex(fSlotModule);
		fElementCount = static_cast<unsigned int>(slotArgs.drivers.size());
		status = SlotOverrideScene::create(slotArgs, fDagMod);
		if (!status)
		{
			fSlotModule = MObject();
			return status;   // create reports its own errors
		}
		setResult(MFnDependencyNode(buildArgs.oControl).name());
		return MStatus::kSuccess;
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

// Undoing the modifier takes the connections and the channels back, but the drivers' array elements, which making the connections created,
// stay as empty drivers on a control with no child plug. Redo makes them again by connecting to them.
MStatus CreateRigConstraintCmd::undoIt()
{
	const MStatus status = fDagMod.undoIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (!fSlotModule.isNull())
	{
		for (unsigned int i = 0; i < fElementCount; ++i)
		{
			SlotOverrideScene::removeEmptyElement(fSlotModule, fFirstElement + i);
		}
	}
	return MStatus::kSuccess;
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

	// A constraint node, or the control that has the drivers (the only name a control with no child plug has).
	MObject oNode;
	if (!DagUtils::getMObjectFromName(constraintName, oNode))
	{
		MGlobal::displayError(constraintName + " is not a rigConstraint node or a rig control.");
		return MStatus::kFailure;
	}
	const MTypeId nodeType = MFnDependencyNode(oNode).typeId();
	const bool isControl = nodeType == RigControlNode::id;
	if (nodeType != RigConstraintNode::id && !isControl)
	{
		MGlobal::displayError(constraintName + " is not a rigConstraint node or a rig control.");
		return MStatus::kFailure;
	}

	std::vector<double> weights;
	CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readDoubleList(argData, kWeightFlag, weights));
	if (weights.empty())
	{
		MGlobal::displayError("setRigConstraintWeights needs one -weight per driver.");
		return MStatus::kFailure;
	}

	if (isControl)
	{
		MObject oConstraint;
		if (RigConstraintNode::findControlConstraint(oNode, oConstraint))
		{
			// A control whose constraint is a node is named by that node: only a slot override is named by its control.
			MGlobal::displayError(constraintName + " is not a rigConstraint node. Name its constraint.");
			return MStatus::kFailure;
		}
		if (!SlotOverrideScene::hasOverride(oNode))
		{
			MGlobal::displayError(constraintName + " has no constraint.");
			return MStatus::kFailure;
		}
		return SlotOverrideScene::matchToWeights(oNode, weights, fDagMod);
	}
	return RigConstraintNode::matchToWeights(oNode, weights, fDagMod);
}

MStatus SetConstraintWeightsCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus SetConstraintWeightsCmd::undoIt()
{
	return fDagMod.undoIt();
}

// ------------------------------------------------------------------
// addRigConstraintDriver
// ------------------------------------------------------------------
const char* AddConstraintDriverCmd::aCommandString = "addRigConstraintDriver";

void* AddConstraintDriverCmd::creator()
{
	return new AddConstraintDriverCmd();
}

bool AddConstraintDriverCmd::isUndoable() const
{
	return true;
}

MSyntax AddConstraintDriverCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-d", kDriverFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-l", kLabelFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-w", kWeightFlag, MSyntax::kDouble));
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus AddConstraintDriverCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MObject oControl;
	MObject oConstraint;
	bool isSlot = false;
	status = readControlConstraint(argData, aCommandString, oControl, oConstraint, isSlot);
	if (!status)
	{
		return status;
	}

	MString driverId;
	if (!argData.isFlagSet(kDriverFlag))
	{
		MGlobal::displayError("addRigConstraintDriver needs a -driver: a socket as 'module.socket' or a control's name.");
		return MStatus::kFailure;
	}
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kDriverFlag, 0, driverId));

	MString label;
	if (argData.isFlagSet(kLabelFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kLabelFlag, 0, label));
	}
	// The new driver starts at 0, so adding it changes nothing until the animator or a script gives it weight.
	double weight = 0.0;
	if (argData.isFlagSet(kWeightFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kWeightFlag, 0, weight));
	}

	const MString rigNamespace = MNamespace::getNamespaceFromName(MFnDependencyNode(oControl).absoluteName());
	ConstraintDriverInfo driver;
	status = resolveDriver(driverId.asChar(), label.asChar(), weight, rigNamespace, driver);
	if (!status)
	{
		return status;
	}

	fIsSlot = isSlot;
	if (isSlot)
	{
		fConstraint = RigTraversal::getNodeModule(oControl);
		fDriverIndex = SlotOverrideScene::nextElementIndex(fConstraint);
		status = SlotOverrideScene::addDriver(oControl, driver, fDagMod);
		if (!status)
		{
			return status;   // addDriver reports its own errors
		}
		setResult(MFnDependencyNode(oControl).name());
		return MStatus::kSuccess;
	}

	fConstraint = oConstraint;
	fDriverIndex = MPlug(oConstraint, RigConstraintNode::aDrivers).numElements();
	status = RigConstraintNode::addDriver(oConstraint, driver, fDagMod);
	if (!status)
	{
		return status;   // addDriver reports its own errors
	}
	setResult(MFnDependencyNode(oConstraint).name());
	return MStatus::kSuccess;
}

MStatus AddConstraintDriverCmd::redoIt()
{
	return fDagMod.doIt();
}

// Undoing the modifier takes the connections and the channels back, but the driver's array element, which making the connections created,
// stays as an empty driver. Redo makes it again by connecting to it.
MStatus AddConstraintDriverCmd::undoIt()
{
	MStatus status = fDagMod.undoIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	if (fIsSlot)
	{
		SlotOverrideScene::removeEmptyElement(fConstraint, fDriverIndex);
		return MStatus::kSuccess;
	}

	MDGModifier cleanup;
	MPlug pElement = MPlug(fConstraint, RigConstraintNode::aDrivers).elementByLogicalIndex(fDriverIndex, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = cleanup.removeMultiInstance(pElement, true);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return cleanup.doIt();
}

// ------------------------------------------------------------------
// removeRigConstraintDriver
// ------------------------------------------------------------------
const char* RemoveConstraintDriverCmd::aCommandString = "removeRigConstraintDriver";

void* RemoveConstraintDriverCmd::creator()
{
	return new RemoveConstraintDriverCmd();
}

bool RemoveConstraintDriverCmd::isUndoable() const
{
	return true;
}

MSyntax RemoveConstraintDriverCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus RemoveConstraintDriverCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MObject oControl;
	MObject oConstraint;
	bool isSlot = false;
	status = readControlConstraint(argData, aCommandString, oControl, oConstraint, isSlot);
	if (!status)
	{
		return status;
	}

	if (isSlot)
	{
		status = SlotOverrideScene::removeLastDriver(oControl, fDagMod);
		if (status)
		{
			setResult(MFnDependencyNode(oControl).name());
		}
		return status;   // removeLastDriver reports its own errors
	}

	status = RigConstraintNode::removeLastDriver(oConstraint, fDagMod);
	if (!status)
	{
		return status;   // removeLastDriver reports its own errors
	}
	setResult(MFnDependencyNode(oConstraint).name());
	return MStatus::kSuccess;
}

MStatus RemoveConstraintDriverCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus RemoveConstraintDriverCmd::undoIt()
{
	return fDagMod.undoIt();
}

// ------------------------------------------------------------------
// getRigConstraintCandidates
// ------------------------------------------------------------------
const char* GetRigConstraintCandidatesCmd::aCommandString = "getRigConstraintCandidates";

void* GetRigConstraintCandidatesCmd::creator()
{
	return new GetRigConstraintCandidatesCmd();
}

bool GetRigConstraintCandidatesCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigConstraintCandidatesCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus GetRigConstraintCandidatesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MString controlName;
	status = CommandUtils::readSingleObject(argData, aCommandString, "control name", controlName);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MObject oControl;
	status = RigTraversal::getRigControl(controlName, oControl);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	std::vector<ConstraintCandidate> candidates;
	status = RigConstraintNode::getCandidates(oControl, candidates);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	setResult(MString(serializeConstraintCandidates(candidates).c_str()));
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// getRigConstraints
// ------------------------------------------------------------------
const char* GetRigConstraintsCmd::aCommandString = "getRigConstraints";

void* GetRigConstraintsCmd::creator()
{
	return new GetRigConstraintsCmd();
}

bool GetRigConstraintsCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigConstraintsCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus GetRigConstraintsCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	MObject oRigRoot;
	status = CommandUtils::readRigRoot(argData, status, aCommandString, oRigRoot);
	if (!status)
	{
		return status;
	}

	std::vector<ConstraintReport> reports;
	RigConstraintNode::getRigConstraints(oRigRoot, reports);
	setResult(MString(serializeConstraintReports(reports).c_str()));
	return MStatus::kSuccess;
}
