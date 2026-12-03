#include "maya/modules/SingleJointModule.h"
#include "core/NamingConvention.h"
#include "core/RigJsonStructs.h"
#include "maya/modules/FkChainModule.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/shared/ModuleInverse.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/Side.h"
#include "maya/shared/Utilities.h"

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDGModifier.h>
#include <maya/MFnMatrixData.h>
#include <maya/MFnTransform.h>
#include <maya/MMatrix.h>
#include <maya/MPlug.h>
#include <maya/MTransformationMatrix.h>

// ------------------------------------------------------------------
// SingleJointModuleNode Implementation
// ------------------------------------------------------------------

MTypeId SingleJointModuleNode::id(0x002197);

SingleJointModuleNode::SingleJointModuleNode()
{
}
SingleJointModuleNode::~SingleJointModuleNode()
{
}

void* SingleJointModuleNode::creator()
{
	return new SingleJointModuleNode();
}

MStatus SingleJointModuleNode::initialize()
{
	MStatus status = initializeSharedAttributes();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	declareStandardAffects();

	return MStatus::kSuccess;
}

// The FK chain solve. It writes a joint OPM for every slot, and only the last is connected to a joint.
MStatus SingleJointModuleNode::compute(const MPlug& plug, MDataBlock& data)
{
	const MObject oOutputAttr = plug.attribute();

	if (oOutputAttr == aControlOPM || oOutputAttr == aJointOPM || oOutputAttr == aOutputSocketMatrix || isDriverCatalogOutput(oOutputAttr))
	{
		return computeChainOutputs(plug, data, aJointOPM);
	}

	return MStatus::kUnknownParameter;
}

ModuleInverseResult SingleJointModuleNode::inverse(const ModuleInverseContext& context, const ModuleInverseInput& input)
{
	return ModuleInverse::solveChain(context, input, true, static_cast<unsigned int>(context.controlRestWorld.size()) - 1);
}

RigModuleBuildResult SingleJointModuleNode::createModule(
	const MString& moduleName,
	const Side& side,
	const ShapeType& shapeType,
	const MObject& oJoint,
	const MMatrix& mJointRestWorld,
	const std::vector<std::string>& leadNames,
	const std::vector<ControlMarkup>& controlMarkups,
	MObject& oRigRoot,
	MDagModifier& dagMod)
{
	RigModuleBuildResult result;

	MObject oModule = dagMod.MDGModifier::createNode(SingleJointModuleNode::id);
	dagMod.renameNode(oModule, moduleName);

	MPlug pSide(oModule, SingleJointModuleNode::aSide);
	dagMod.newPlugValueShort(pSide, getShortFromSide(side));
	result.moduleNode = oModule;

	const unsigned int leadCount = static_cast<unsigned int>(leadNames.size());
	const unsigned int count = leadCount + 1;
	const unsigned int jointSlot = leadCount;

	MStatus jointStatus = wireJoint(oModule, oJoint, jointSlot, mJointRestWorld, dagMod);
	if (!jointStatus)
	{
		result.status = jointStatus;
		return result;
	}

	MObject oPreviousControl;
	for (unsigned int i = 0; i < count; ++i)
	{
		const bool isJointControl = i == jointSlot;
		MString baseName = isJointControl ? MFnTransform(oJoint).name() : MString(leadNames[i].c_str());
		MObject oControl = RigControlNode::createRigControl(dagMod, baseName, shapeType, side, controlMarkups[i], MEulerRotation::kXYZ);

		// Every control rests at the joint, so each lead is drawn larger than the one after it to stay reachable.
		if (!isJointControl)
		{
			const double scaleValue = 1.0 + 0.25 * (leadCount - i);
			const double matrixScale[3] = { scaleValue, scaleValue, scaleValue };
			MTransformationMatrix tShapeTransform;
			tShapeTransform.setScale(matrixScale, MSpace::kObject);

			MFnMatrixData fnShapeTransform;
			MObject oShapeTransform = fnShapeTransform.create(tShapeTransform.asMatrix());
			MPlug pShapeTransform(oControl, RigControlNode::aShapeTransform);
			dagMod.newPlugValue(pShapeTransform, oShapeTransform);
		}

		RigModuleSocketInfo socketInfo;
		socketInfo.oTransform = oControl;
		socketInfo.mRestWorld = mJointRestWorld;
		socketInfo.outputIndex = i;

		const std::vector<std::string> socketNames = FkChainModuleNode::socketNamesAt(i, count);
		for (const std::string& socketName : socketNames)
		{
			result.parentSockets[socketName] = socketInfo;
		}
		DagPlugAndSocketUtils::setParentSocketNames(oModule, i, socketNames, dagMod);
		std::string driverName;
		DagPlugAndSocketUtils::setDriverName(oModule, i, baseName, getFullSideName(side), driverName, dagMod);
		result.catalog[driverName] = socketInfo;

		if (i == 0)
		{
			result.childPlugs[PlugAndSocketNames::Start] = RigModuleChildPlugInfo{ oControl, 0 };
			DagPlugAndSocketUtils::setChildPlugName(oModule, 0, PlugAndSocketNames::Start, dagMod);
		}
		else
		{
			dagMod.reparentNode(oControl, oPreviousControl);
		}

		MStatus wireStatus = wireControl(oModule, oControl, i, mJointRestWorld, dagMod);
		if (!wireStatus)
		{
			result.status = wireStatus;
			return result;
		}
		oPreviousControl = oControl;
	}

	if (!oRigRoot.isNull())
	{
		RigModuleNodeBase::connectModuleToRigRoot(oRigRoot, dagMod, oModule, aRigRoot);
	}

	result.dagParentCallback = SingleJointModuleNode::reparentChildPlugToSocket;
	result.status = MS::kSuccess;
	return result;
}

bool SingleJointModuleNode::planFromJson(const nlohmann::json& args, PlanContext& ctx, ModulePlan& outPlan)
{
	SingleJointArgs singleJointArgs;
	if (!readModuleArgs(args, { SingleJointArgs::JointKey }, ctx, singleJointArgs, { SingleJointArgs::LeadControlsKey }))
	{
		return false;
	}

	const std::string argsPath = ctx.where + "." + TemplateKey::ModuleArgs;

	// Name every bad lead at once, as the joint claim does for its selector.
	bool namesValid = true;
	for (const std::string& leadName : singleJointArgs.leadControls)
	{
		if (!NamingConvention::isValidBase(leadName))
		{
			ctx.report.addError(argsPath + "." + SingleJointArgs::LeadControlsKey,
				"'" + leadName + "' is not camelCase (a lowercase letter, then letters and digits)");
			namesValid = false;
		}
	}

	MObject oJoint;
	MMatrix mJointRestWorld;
	if (!claimJoint(ctx, singleJointArgs.joint, oJoint, mJointRestWorld) || !namesValid)
	{
		return false;
	}

	// The leads take the joint's side, and the last control its (side, usage), as an FkChain's does.
	std::vector<ControlMarkup> controlMarkups;
	for (const std::string& leadName : singleJointArgs.leadControls)
	{
		controlMarkups.push_back(makeControlMarkup(singleJointArgs.joint.side, leadName));
	}
	controlMarkups.push_back(makeControlMarkup(singleJointArgs.joint.side, singleJointArgs.joint.usage));

	outPlan.moduleInterface = FkChainModuleNode::makeInterface(static_cast<unsigned int>(controlMarkups.size()));
	outPlan.moduleInterface.controls = controlMarkups;
	for (const std::string& leadName : singleJointArgs.leadControls)
	{
		outPlan.moduleInterface.drivers.push_back(DagPlugAndSocketUtils::driverNameFor(leadName.c_str(), ctx.moduleData.side));
	}
	outPlan.moduleInterface.drivers.push_back(DagPlugAndSocketUtils::driverNameFor(MFnTransform(oJoint).name(), ctx.moduleData.side));

	const MString moduleName = ctx.moduleData.name.c_str();
	const Side side = getSideFromString(ctx.moduleData.side);
	const ShapeType shapeType = getShapeTypeFromString(ctx.moduleData.shapeType);
	const std::vector<std::string> leadNames = singleJointArgs.leadControls;
	outPlan.build = [moduleName, side, shapeType, oJoint, mJointRestWorld, leadNames, controlMarkups](MObject& oRigRoot, MDagModifier& dagMod)
	{
		return SingleJointModuleNode::createModule(moduleName, side, shapeType, oJoint, mJointRestWorld, leadNames, controlMarkups, oRigRoot, dagMod);
	};
	return true;
}
