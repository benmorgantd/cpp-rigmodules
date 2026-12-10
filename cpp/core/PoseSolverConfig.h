#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What the pose solver nodes and the template's `poseSolvers` list share: how the template's strings become solver settings,
// the name a fixup node takes from its target, and where a pose file is looked for.

#include "PoseSet.h"
#include "RbfSolve.h"
#include "RigJsonStructs.h"

#include <functional>
#include <string>
#include <vector>

namespace PoseSolverConfig
{
	// The core's settings for the node's enum indexes (PoseSolverModes, PoseSolverKernels and PoseSolverMetrics, in the order the
	// core's enums have). A radius of 0 is automatic.
	RbfSolve::Settings makeSettings(int mode, int kernel, int metric, double radius, double translationScale);

	// The name of the rigFixup on a target id: "armTwist_00_L_MOD.start" gives "armTwistStartFixup_00_L_CON", the module's index and
	// side kept and the plug's name joined onto its base (underscores in the plug name are dropped, "index_0" is "Index0"). False
	// when the id is not "module.plug" with a module name in the convention.
	bool fixupName(const std::string& targetId, std::string& outName);

	// Fits a pose set to the solver it is loaded into: a driver or a target the solver does not have is dropped from every pose with a
	// message in outWarnings, and an id the solver has and the poses lack is already the identity. The set's idHash becomes the
	// solver's. True when the set carried a hash that differs from the solver's (the file was made for other id lists), which the
	// caller reports as a status and not an error. A set with no hash never mismatches.
	bool reconcileIds(PoseSet& poses, const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds,
		std::vector<std::string>& outWarnings);

	// The pose set a template's pose solver starts with: its `poseFile` read (an empty one gives an empty set), reflected across X for a
	// mirror (pSource is the solver it copies, whose `poseFile` the mirror shares), fitted to the solver's ids (reconcileIds, whose
	// messages go to outWarnings) and tried against the solve, so a file whose poses coincide fails here and not in the scene.
	// negatesFloat says whether a float driver's channel is mirrorNegate, for the id the source solver uses. False with outError
	// set when the file is missing or bad, or the solve would have no answer.
	bool poseSetFor(const RigPoseSolverData& solver, const RigPoseSolverData* pSource, const std::string& templatePath,
		const std::function<bool(const std::string&)>& negatesFloat, PoseSet& outPoses, std::vector<std::string>& outWarnings,
		std::string& outError);

	// Maps an id of a source solver to the id of the same position in its mirror, drivers with drivers and targets with targets: the
	// two lists are the same length entry for entry (the shorter bounds the pairing). An id with no pair maps to itself.
	std::function<std::string(const std::string&)> pairedIdMapper(const std::vector<std::string>& sourceDriverIds,
		const std::vector<std::string>& driverIds, const std::vector<std::string>& sourceTargetIds, const std::vector<std::string>& targetIds);

	// The ids the pose file keys a solver's drivers and targets by, in the template's order.
	std::vector<std::string> driverIds(const RigPoseSolverData& solver);

	// The path a template's `poseFile` names. An absolute path is used as it is. A relative one is read from the asset folder, which
	// is the folder that holds the `rigs` folder the template is in (`<asset>/rigs/<rig>/template.json`), so "poses/shoulder.rigposes.json"
	// is `<asset>/poses/shoulder.rigposes.json`. A template that is not under a folder named `rigs` has its own folder as the asset folder.
	std::string resolvePoseFile(const std::string& templatePath, const std::string& poseFile);
}
