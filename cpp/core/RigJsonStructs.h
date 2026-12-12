#pragma once

#include <array>
#include <limits>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

#include "Constants.h"

// Maya-free core: no Maya headers in this file or its .cpp.

struct ValidationReport;

struct RigConstraintDriverData
{
	std::string driver;           // "module.name"
	std::string label;            // the driver's name, and its weight channel's name (space_<label>). Defaults to the driver string.
	double weight = std::numeric_limits<double>::quiet_NaN();   // 0..1, the weight when the rig is built. NaN (unset): 1 for the first driver, 0 for the rest
};

struct RigConstraintData
{
	std::string name;
	std::string type = ConstraintTypes::Parent;
	std::string target;           // "module.childPlug"
	// [side, usage] of a control with no child plug, in place of target: the drivers go on its module (a slot override). Empty for a
	// child plug target. Such a constraint builds no node, so its name only appears in messages and in a mirror's name.
	std::array<std::string, 2> targetControl;
	std::vector<RigConstraintDriverData> drivers;
	bool mirror = false;          // template key: build a copy on the other side too
	int mirrorOf = -1;            // set on a generated mirror: the template index of its source

	bool isMirror() const
	{
		return mirrorOf >= 0;
	}

	bool isSlotOverride() const
	{
		return !targetControl[1].empty();
	}
};

// One entry of the template's collisions list (design/push-out.md). PushOut is the only type: it keeps the control on
// `target` out of one capsule that follows a joint.
struct RigCollisionData
{
	std::string name;
	std::string type = CollisionTypes::PushOut;
	std::string target;                           // "module.childPlug"
	std::array<std::string, 2> follow;            // [side, usage] of the joint the capsule follows
	double radius = 1.0;
	double halfLength = 0.0;
	std::array<double, 3> translate{ 0.0, 0.0, 0.0 };   // the capsule's offset from the joint
	std::array<double, 3> rotate{ 0.0, 0.0, 0.0 };      // degrees, XYZ
	double margin = 0.0;
	double maxPush = 100.0;
	double weight = 1.0;                          // template key constraintWeight
	bool mirror = false;          // template key: build a copy on the other side too
	int mirrorOf = -1;            // set on a generated mirror: the template index of its source. Its offset is not read: the build
	                              // places the capsule where the source's is reflected across X.

	bool isMirror() const
	{
		return mirrorOf >= 0;
	}
};

// One driver of a pose solver: what its poses are measured on.
struct RigPoseSolverDriverData
{
	std::string source;           // matrix mode: "module.name" (a socket or control world); float mode: "control.channel"
	double weight = 1.0;          // scales this driver's share of a pose distance
	std::string space;            // matrix mode, optional: "module.name" whose frame the motion is measured in
};

// One entry of the template's poseSolvers list (design/rbf-and-remap.md). It makes one rigPoseSolver node and one rigFixup on every
// target.
struct RigPoseSolverData
{
	std::string name;
	std::string mode = PoseSolverModes::Matrix;
	std::vector<RigPoseSolverDriverData> drivers;
	std::vector<std::string> targets;             // "module.childPlug", each given one rigFixup
	std::string kernel = PoseSolverKernels::All[0];
	double radius = 0.0;                          // 0 is automatic (the key reads "auto" or a number above 0)
	std::string metric = PoseSolverMetrics::All[0];
	double translationScale = 1.0;
	std::string poseFile;                         // empty: no poses, everything identity
	bool mirror = false;          // template key: build a copy on the other side too
	int mirrorOf = -1;            // set on a generated mirror: the template index of its source

	bool isMirror() const
	{
		return mirrorOf >= 0;
	}
};

// One channel of a template's remaps entry: one input remapped through one curve.
struct RigRemapChannelData
{
	std::string name;
	std::string source;      // "node.attribute" the input is wired from, empty for an input left unconnected
	std::string connectTo;   // "node.attribute" the output feeds, empty for none
	double inMin = 0.0;
	double inMax = 1.0;
	double outMin = 0.0;
	double outMax = 1.0;
	bool clamp = true;
	std::string interp = "linear";   // step, linear, smooth or spline: every point of the curve gets it
	std::vector<std::array<double, 2>> curve{ { 0.0, 0.0 }, { 1.0, 1.0 } };   // [position, value]
};

// One entry of the template's remaps list: a rigRemap node and its channels.
struct RigRemapData
{
	std::string name;
	std::vector<RigRemapChannelData> channels;
};

struct RigModuleData
{
    std::string moduleType;
    std::string name;
    std::string shapeType;
    std::string side;
    int moduleVersion = 1;
    std::unordered_map<std::string, std::string> parentStructure;         // child plug -> DAG parent socket
    std::unordered_map<std::string, std::string> matrixParentStructure;   // child plug -> matrix parent socket, optional per plug
    nlohmann::json moduleArgs;
    bool mirror = false;          // template key: build a copy on the other side too
    int mirrorOf = -1;            // set on a generated mirror: the template index of its source

    // The socket a child plug's matrix comes from: its matrixParentStructure entry, else its parentStructure entry (the DAG parent).
    // Null when the plug has neither.
    const std::string* matrixParentOf(const std::string& plugName) const
    {
        const auto matrixEntry = matrixParentStructure.find(plugName);
        if (matrixEntry != matrixParentStructure.end())
        {
            return &matrixEntry->second;
        }
        const auto dagEntry = parentStructure.find(plugName);
        return dagEntry != parentStructure.end() ? &dagEntry->second : nullptr;
    }

    // Plan steps read this for args that change on the other side. The joints need nothing: selectors are already swapped.
    bool isMirror() const
    {
        return mirrorOf >= 0;
    }
};

struct RigRootData
{
    std::string rigTemplateName;
    std::string rigName;          // Optional key, defaults to rigTemplateName in snake_case. Not in the macro below, which requires every field.
    int rigVersion = -1;
    std::string rigAuthor;
    std::vector<RigModuleData> rigModules; // 1D Flat List of modules
	std::vector<RigConstraintData> rigConstraints;
	std::vector<RigCollisionData> rigCollisions;
	std::vector<RigPoseSolverData> rigPoseSolvers;
	std::vector<RigRemapData> rigRemaps;
};

// nlohmann JSON mapping macros
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RigRootData, rigTemplateName, rigVersion, rigAuthor, rigModules)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(RigModuleData, moduleType, name, shapeType, side, moduleVersion, parentStructure, moduleArgs)

void from_json(const nlohmann::json& j, RigModuleData& module);

struct UpdateTable;
// The template format's update steps. Its current version is what the formatVersion key may hold at most.
const UpdateTable& templateUpdateTable();

// Reads the file, runs the template's update steps, checks required and unknown keys, then parses. Every problem goes into the report.
// False if the template could not be parsed into the structs. Errors in the report still need checking on true.
bool loadRigTemplate(const std::string& filePath, RigRootData& rigData, ValidationReport& report);

// The same from the template's text, for a template that is not a file (validateRigTemplate). `source` is where errors that have no
// JSON path point: the file path, or a name for the text.
bool parseRigTemplate(const std::string& text, const std::string& source, RigRootData& rigData, ValidationReport& report);

// Constraints ==================================================================

inline void from_json(const nlohmann::json& jsonData, RigConstraintDriverData& driver)
{
	jsonData.at(TemplateKey::Driver).get_to(driver.driver);
	driver.label = jsonData.value(TemplateKey::DriverLabel, driver.driver);
	driver.weight = jsonData.value(TemplateKey::DriverWeight, std::numeric_limits<double>::quiet_NaN());
}

inline void to_json(nlohmann::json& jsonData, const RigConstraintDriverData& driver)
{
	jsonData = nlohmann::json{ { TemplateKey::Driver, driver.driver },{ TemplateKey::DriverLabel, driver.label } };
	if (driver.weight >= 0.0)
	{
		jsonData[TemplateKey::DriverWeight] = driver.weight;
	}
}

inline void from_json(const nlohmann::json& jsonData, RigConstraintData& constraint)
{
	jsonData.at(TemplateKey::Name).get_to(constraint.name);
	// checkKeys has already checked that exactly one of the two targets is there.
	constraint.target = jsonData.value(TemplateKey::ConstraintTarget, std::string());
	if (jsonData.contains(TemplateKey::ConstraintTargetControl))
	{
		jsonData.at(TemplateKey::ConstraintTargetControl).get_to(constraint.targetControl);
	}
	jsonData.at(TemplateKey::ConstraintDrivers).get_to(constraint.drivers);
	constraint.type = jsonData.value(TemplateKey::ConstraintType, ConstraintTypes::Parent);
	constraint.mirror = jsonData.value(TemplateKey::Mirror, false);
}

// Collisions ===================================================================

// checkCollisionKeys has already checked every key, so a missing one is not reached here. A wrong type of value throws, and
// loadRigTemplate reports it.
inline void from_json(const nlohmann::json& jsonData, RigCollisionData& collision)
{
	jsonData.at(TemplateKey::Name).get_to(collision.name);
	jsonData.at(TemplateKey::ConstraintType).get_to(collision.type);
	jsonData.at(TemplateKey::ConstraintTarget).get_to(collision.target);
	collision.margin = jsonData.value(TemplateKey::CollisionMargin, collision.margin);
	collision.maxPush = jsonData.value(TemplateKey::CollisionMaxPush, collision.maxPush);
	collision.weight = jsonData.value(TemplateKey::ConstraintWeight, collision.weight);
	collision.mirror = jsonData.value(TemplateKey::Mirror, false);

	const nlohmann::json& capsule = jsonData.at(TemplateKey::CollisionCapsule);
	capsule.at(TemplateKey::CapsuleFollow).get_to(collision.follow);
	capsule.at(TemplateKey::CapsuleRadius).get_to(collision.radius);
	collision.halfLength = capsule.value(TemplateKey::CapsuleHalfLength, collision.halfLength);
	if (capsule.contains(TemplateKey::CapsuleOffset))
	{
		const nlohmann::json& offset = capsule.at(TemplateKey::CapsuleOffset);
		collision.translate = offset.value(TemplateKey::OffsetTranslate, collision.translate);
		collision.rotate = offset.value(TemplateKey::OffsetRotate, collision.rotate);
	}
}

// Pose solvers =================================================================

// checkPoseSolverKeys has already checked every key and value type, so only the radius's two forms are read here.
inline void from_json(const nlohmann::json& jsonData, RigPoseSolverDriverData& driver)
{
	jsonData.at(TemplateKey::SolverDriverSource).get_to(driver.source);
	driver.weight = jsonData.value(TemplateKey::DriverWeight, driver.weight);
	driver.space = jsonData.value(TemplateKey::SolverDriverSpace, std::string());
}

inline void from_json(const nlohmann::json& jsonData, RigPoseSolverData& solver)
{
	jsonData.at(TemplateKey::Name).get_to(solver.name);
	jsonData.at(TemplateKey::ConstraintDrivers).get_to(solver.drivers);
	jsonData.at(TemplateKey::SolverTargets).get_to(solver.targets);
	solver.mode = jsonData.value(TemplateKey::SolverMode, solver.mode);
	solver.kernel = jsonData.value(TemplateKey::SolverKernel, solver.kernel);
	solver.metric = jsonData.value(TemplateKey::SolverMetric, solver.metric);
	solver.translationScale = jsonData.value(TemplateKey::SolverTranslationScale, solver.translationScale);
	solver.poseFile = jsonData.value(TemplateKey::SolverPoseFile, std::string());
	solver.mirror = jsonData.value(TemplateKey::Mirror, false);
	if (jsonData.contains(TemplateKey::SolverRadius) && jsonData.at(TemplateKey::SolverRadius).is_number())
	{
		solver.radius = jsonData.at(TemplateKey::SolverRadius).get<double>();
	}
}

// Remaps =======================================================================

// checkRemapKeys has already checked every key. A wrong type of value throws, and loadRigTemplate reports it.
inline void from_json(const nlohmann::json& jsonData, RigRemapChannelData& channel)
{
	jsonData.at(TemplateKey::Name).get_to(channel.name);
	channel.source = jsonData.value(TemplateKey::RemapSource, channel.source);
	channel.connectTo = jsonData.value(TemplateKey::RemapConnectTo, channel.connectTo);
	channel.inMin = jsonData.value(TemplateKey::RemapInMin, channel.inMin);
	channel.inMax = jsonData.value(TemplateKey::RemapInMax, channel.inMax);
	channel.outMin = jsonData.value(TemplateKey::RemapOutMin, channel.outMin);
	channel.outMax = jsonData.value(TemplateKey::RemapOutMax, channel.outMax);
	channel.clamp = jsonData.value(TemplateKey::RemapClamp, channel.clamp);
	channel.interp = jsonData.value(TemplateKey::RemapInterp, channel.interp);
	if (jsonData.contains(TemplateKey::RemapCurve))
	{
		jsonData.at(TemplateKey::RemapCurve).get_to(channel.curve);
	}
}

inline void from_json(const nlohmann::json& jsonData, RigRemapData& remap)
{
	jsonData.at(TemplateKey::Name).get_to(remap.name);
	jsonData.at(TemplateKey::RemapChannels).get_to(remap.channels);
}

inline void to_json(nlohmann::json& jsonData, const RigConstraintData& constraint)
{
	jsonData = nlohmann::json{ { TemplateKey::Name, constraint.name }, { TemplateKey::ConstraintType, constraint.type },
		{ TemplateKey::ConstraintDrivers, constraint.drivers } };
	if (constraint.isSlotOverride())
	{
		jsonData[TemplateKey::ConstraintTargetControl] = constraint.targetControl;
	}
	else
	{
		jsonData[TemplateKey::ConstraintTarget] = constraint.target;
	}
}