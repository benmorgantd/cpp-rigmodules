#pragma once

#include "core/PoseSet.h"
#include "core/RbfSolve.h"
#include "core/RigJsonStructs.h"
#include "core/RigTemplateValidation.h"

#include <map>
#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MObject.h>
#include <maya/MObjectArray.h>
#include <maya/MStatus.h>
#include <maya/MString.h>

// What a pose solver node holds, read back from its plugs.
struct PoseSolverInfo
{
	MObject oSolver;
	std::string name;
	bool isFloat = false;
	std::vector<std::string> driverIds;
	std::vector<double> driverWeights;
	std::vector<std::string> targetIds;
	RbfSolve::Settings settings;
	PoseSet poses;
	std::string status;   // why the solve is not running, "" when it is
};

// Scene side of the pose solver: building the template's `poseSolvers` list in a rig or outside one, reading a solver back, and the
// edits the pose commands make to its pose data. The pose data is one string attribute holding the pose file's text, so every edit is
// a plug value the caller's modifier can undo. Every function displays its own errors.
class PoseSolverScene
{
public:
	// Read phase: the pose file of every solver that names one is found, parses and solves (a mirror reads its source's file). Needs no
	// scene. Mirrored float drivers are checked as copy, which the solve's answer does not depend on.
	static void checkPoseFiles(const std::vector<RigPoseSolverData>& solvers, const MString& templatePath, ValidationReport& report);

	// Write phase: one rigPoseSolver node for each entry and one rigFixup on each of its targets, after the constraints so a plug's
	// chain is constraint, fixup, push out. Ids resolve in rigNamespace (a driver "module.name", a target "module.childPlug", a float
	// driver's "control.channel"), so it builds in a rig or on any modules and controls that exist. oRigRoot may be null: the nodes are
	// then not listed on a rig root. templatePath is what a relative `poseFile` is read against ("" for none). Fails, with the reason
	// displayed, when an id does not resolve, a driver depends on a target's chain, or a pose file is bad. The caller undoes the
	// modifier on failure.
	static MStatus build(const std::vector<RigPoseSolverData>& solvers, const MString& rigNamespace, const MString& templatePath,
		const MObject& oRigRoot, MDagModifier& dagMod);

	// Every rigPoseSolver node in the namespace (absolute, without colons at its ends, "" for the root).
	static void findSolvers(const MString& absNamespace, MObjectArray& oOutSolvers);

	// The solver's drivers, targets, settings and poses. Fails for a node that is not a pose solver, or whose pose data does not parse.
	static MStatus readSolver(const MObject& oSolver, PoseSolverInfo& outInfo);

	// The live weight of each pose, in the pose data's order.
	static std::vector<double> liveWeights(const MObject& oSolver, std::size_t poseCount);

	// Queues the pose data (with the solver's id hash stamped) onto the node. The caller runs the modifier.
	static MStatus writePoses(const MObject& oSolver, const PoseSolverInfo& info, const PoseSet& poses, MDagModifier& dagMod);

	// Where the drivers are now, in the form a pose stores: each matrix driver's motion as translate, rotate and scale, and each float
	// driver's value in the channel's stored units (radians for an angle). A driver at rest is left out.
	static MStatus readLocation(const PoseSolverInfo& info, std::map<std::string, DriverValue>& outDrivers);

	// What the solver reads now, in RbfSolve::Solver::evaluate's layout.
	static MStatus readLiveInputs(const PoseSolverInfo& info, std::vector<double>& outInputs);

	// Sets a pose in `poses` from the live drivers: a base pose takes the drivers' location, a combo (parents given) takes none, and
	// when `posed` is given each target's stored fixup becomes the residual that makes the solver output that value here, so a combo is
	// never counted twice (RbfSolve::captureResidual). A pose that exists keeps what is not given. False with outError set when the
	// result cannot be solved (a pose on the rest, two poses together) or the live weight is too small to read a residual from.
	static bool capturePose(const PoseSolverInfo& info, const std::string& poseName, const std::vector<std::string>& parents,
		const std::map<std::string, FixupBlend::Trs>* pPosed, PoseSet& poses, std::string& outError);

	// Whether a control channel is mirrorNegate, for a float driver id "control.channel" in rigNamespace. A channel it cannot find copies.
	static bool channelNegates(const MString& rigNamespace, const std::string& driverId);
};
