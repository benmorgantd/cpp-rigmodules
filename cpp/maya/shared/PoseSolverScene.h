#pragma once

#include "core/PoseSet.h"
#include "core/RbfSolve.h"
#include "core/RigJsonStructs.h"
#include "core/RigTemplateValidation.h"
#include "maya/shared/RigModule.h"

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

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
	std::vector<std::string> driverSpaceIds;   // one per driver, "" for none (a solver made before the id was kept has none)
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
	// modifier on failure. pPoseData, when given, is the pose data text of the one solver in `solvers`, in place of its pose file.
	static MStatus build(const std::vector<RigPoseSolverData>& solvers, const MString& rigNamespace, const MString& templatePath,
		const MObject& oRigRoot, MDagModifier& dagMod, const std::string* pPoseData = nullptr);

	// Every rigPoseSolver node in the namespace (absolute, without colons at its ends, "" for the root).
	static void findSolvers(const MString& absNamespace, MObjectArray& oOutSolvers);

	// The rigPoseSolver node a name resolves to. Reports "<name> is not a rigPoseSolver node." and fails for any other node or a miss.
	static MStatus getSolverFromName(const MString& solverName, MObject& oOutSolver);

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

	// The channels of the controls the solver's drivers belong to (a float driver's control, or every control of a matrix driver's
	// module), as a pose's `controlPose`: control name (no namespace) to channel name to value in the units a pose file holds.
	static nlohmann::json snapshotControls(const PoseSolverInfo& info);

	// The temporary authoring display (design/rbf-and-remap.md section 8), not part of the rig: nothing refers to it.
	// - A ghost per fixup target: a rigControlNode that follows the target's frame as it is now (the rest placement times the fixup's
	//   output, so the live pose weights are in it) through its offsetParentMatrix. The animator moves it, and capture reads how far it
	//   moved. Its transform is the offset from the live frame.
	// - A rigDraw per solver with one frame per pose and driver (base poses only): a matrix driver's pose is a frame placed where the
	//   driver is at that pose, in its space's frame, and a float driver's pose is a bar along the X of its control (a row of bars per
	//   driver). Each is labelled with its pose's name and dimmed by the pose's live weight.
	// The draw is a snapshot of the poses: after a pose edit, show again (a ghost that exists is kept where it is, the draw is rebuilt).
	static void findGhosts(const MString& absNamespace, MObjectArray& oOutGhosts);
	static void findPoseDraws(const MString& absNamespace, MObjectArray& oOutDraws);

	// Queues a ghost for each target of each solver that has none, and replaces each solver's draw. Runs the modifier's doIt itself,
	// because attributes must exist before they are connected. The matrixNodes plugin is loaded if it is not. outDisplays lists every
	// ghost and draw of the solvers. False, with the reason in outError, when a solver cannot be read or a target has no fixup.
	static MStatus queueCreateDisplays(const MObjectArray& oSolvers, MDagModifier& dagMod, MObjectArray& oOutDisplays, std::string& outError);

	// Queues the deletion of ghosts and draws (the nodes findGhosts and findPoseDraws return) and the utility nodes behind them.
	static MStatus queueDeleteDisplays(const MObjectArray& oDisplays, MDagModifier& dagMod);

	// What the solver's ghosts say the fixups should be: for each target with a ghost, the fixup now (its live matrix) moved by the
	// ghost's transform, as translate, rotate and scale. oOutGhosts lists the ghosts read. Empty when the solver has no ghost.
	static void readGhostFixups(const PoseSolverInfo& info, std::map<std::string, FixupBlend::Trs>& outPosed, MObjectArray& oOutGhosts);

	// What the targets' own controls say the fixups should be, merged into outPosed (which readGhostFixups filled, or is empty). A control
	// hangs from its plug's delta, so its local matrix is its offset from the frame the fixup now makes, the same thing a ghost's
	// transform is: a moved control's fixup is that offset times the live one. A target whose control is at rest and that has no ghost is
	// given its live fixup, so a capture leaves it as it is. oOutControls lists the controls that were moved, for queueResetOffsets.
	// False, with outError set, when a target has no control, when a ghost and a control of one target are both moved (which of the two
	// to believe is the animator's to say), or when a moved control has a locked, keyed or driven transform channel off its rest: it could
	// not go back to rest, so the offset would be counted twice.
	static bool readControlFixups(const PoseSolverInfo& info, std::map<std::string, FixupBlend::Trs>& inOutPosed, MObjectArray& oOutControls, std::string& outError);

	// Queues each transform's translate, rotate and scale back to no offset: a ghost after a capture (the fixup output has moved to where
	// it was, so it starts again), or a control after readControlFixups (the fixup now holds its offset). A locked or driven channel is
	// left alone.
	static MStatus queueResetOffsets(const MObjectArray& oTransforms, MDagModifier& dagMod);

	// The module and child plug a target id "module.childPlug" names, in rigNamespace (without colons at its ends). outPlug.oTransform is the
	// control the plug's fixup corrects, null when the plug has none. Displays its own error.
	static MStatus resolveTarget(const MString& rigNamespace, const std::string& targetId, MObject& oOutModule, RigModuleChildPlugInfo& outPlug);

	// A child plug a pose solver could correct.
	struct TargetCandidate
	{
		std::string id;                       // "module.childPlug"
		MObject oControl;
		std::string solver;                   // the solver that corrects it already, "" for none
		std::vector<std::string> loopsWith;   // the drivers given that already depend on the plug, or sit on its module
		std::string reason;                   // loopsWith in words, "" when it is empty
	};

	// A driver that listDriverCandidates leaves out, and the target whose plug it depends on.
	struct BlockedDriver
	{
		std::string id;
		std::string target;
		std::string reason;
	};

	// Every child plug in the namespace that has a control and a parent feeding it (what createRigPoseSolvers needs of a target). For each
	// driver id given (a "module.name" matrix driver, or a "control.channel" when isFloat), loopsWith lists the plugs it already depends
	// on or sits on the module of, which a fixup there would make a dependency cycle through. oIgnoreSolver, when not null, is a solver
	// being edited: its own targets are not reported as taken. Fails, with the reason displayed, when a driver id does not resolve.
	static MStatus listTargetCandidates(const MString& rigNamespace, const std::vector<std::string>& driverIds, bool isFloat,
		const MObject& oIgnoreSolver, std::vector<TargetCandidate>& outCandidates);

	// The matrix driver ids ("module.name") a solver on these targets may read: every socket and control of the rig that depends on none
	// of the targets' plugs and is on none of their modules, as getRigConstraintCandidates lists for one control. outBlocked, when given,
	// lists the ones that depend on a target's plug, each with the target and why.
	static MStatus listDriverCandidates(const MString& rigNamespace, const std::vector<std::string>& targetIds, std::vector<std::string>& outDriverIds,
		std::vector<BlockedDriver>* pOutBlocked = nullptr);

	// What an edit changes: a list left unset stays as it is. The mode never changes.
	struct SolverEdit
	{
		bool setDrivers = false;
		std::vector<RigPoseSolverDriverData> drivers;
		bool setTargets = false;
		std::vector<std::string> targets;
	};

	// What an edit did to the poses, for the tool to show.
	struct SolverEditResult
	{
		std::vector<std::string> warnings;
		std::vector<std::string> recapture;        // base poses to capture again: their drivers are not the ones they were made with
		std::vector<std::string> droppedDrivers;
		std::vector<std::string> droppedTargets;
	};

	// Deletes the solver and everything made for it: its ghosts and draw, and each fixup, which is taken out of its plug's chain (the
	// plug is fed as it was before the solver). The pose data goes with the node, so undo is how it comes back. Runs the modifier's doIt
	// itself. outWarnings lists what else read the solver's outputs, which is now unconnected.
	static MStatus queueDeleteSolver(const MObject& oSolver, MDagModifier& dagMod, std::vector<std::string>& outDeleted, std::vector<std::string>& outWarnings);

	// Changes the solver's drivers or targets by deleting it and building it again under the same name, with its settings and its poses
	// fitted to the new lists (the fit a pose file load makes). Fails, with the reason displayed and nothing changed, when a target is
	// another solver's, an id does not resolve, a driver depends on a target's chain, or the fitted poses cannot be solved. Run it with the
	// solver's namespace as the current one. Runs the modifier's doIt itself.
	static MStatus queueEditSolver(const MObject& oSolver, const SolverEdit& edit, MDagModifier& dagMod, SolverEditResult& outResult);
};
