#pragma once

#include "maya/nodes/RigControlNode.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/Side.h"

#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDataBlock.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MTypeId.h>

// A stack of controls that drives one joint: the lead controls (a COG, say) and, last, the control that drives the joint (the pelvis).
// Each control rides the one before, as in an FkChain, and every control rests at the joint. One child plug, start (the first control's
// parent). A socket per control: index_N, start on the first and end on the last, the same names an FkChain gives.
class SingleJointModuleNode : public RigModuleWithJointsNode<SingleJointModuleNode>
{
public:
	SingleJointModuleNode();
	virtual ~SingleJointModuleNode() override;

	static void* creator();
	static MStatus initialize();
	virtual MStatus compute(const MPlug& plug, MDataBlock& data) override;

public:
	static MTypeId id;

public:
	// oJoint belongs to the last control. leadNames name the controls before it, in order, and controlMarkups has one entry per control
	// (the leads, then the joint's).
	static RigModuleBuildResult createModule(
		const MString& moduleName,
		const Side& side,
		const ShapeType& shapeType,
		const MObject& oJoint,
		const MMatrix& mJointRestWorld,
		const std::vector<std::string>& leadNames,
		const std::vector<ControlMarkup>& controlMarkups,
		MObject& oRigRoot,
		MDagModifier& dagMod
	);
	static bool planFromJson(const nlohmann::json& args, PlanContext& ctx, ModulePlan& outPlan);
	// The chain inverse. Only the last control has a joint, so the leads keep their sidecar or rest values.
	static ModuleInverseResult inverse(const ModuleInverseContext& context, const ModuleInverseInput& input);
};

// "joint": ["Center", "pelvis"], "leadControls": ["cog"]. The controls are the leads in order, then the joint's.
struct SingleJointArgs
{
	static constexpr const char* JointKey{ "joint" };   // Must match the field names the macro below maps.
	static constexpr const char* LeadControlsKey{ "leadControls" };
	JointSelector joint;
	std::vector<std::string> leadControls;
};
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(SingleJointArgs, joint, leadControls)
