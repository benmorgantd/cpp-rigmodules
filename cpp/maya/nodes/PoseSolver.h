#pragma once

#include "core/Constants.h"
#include "core/FixupBlend.h"
#include "core/PoseSet.h"
#include "core/RbfSolve.h"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include <maya/MArrayDataHandle.h>
#include <maya/MDagModifier.h>
#include <maya/MDataBlock.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MPxNode.h>
#include <maya/MTypeId.h>

// One driver of a pose solver, as the builder resolved it. A matrix driver gives the plug of its world matrix and its rest, and
// optionally a space's; a float driver gives the plug of the channel.
struct PoseSolverDriverArgs
{
	std::string id;                  // "module.name" or "control.channel": the id the pose file uses
	std::string spaceId;             // matrix mode: the space's "module.name", kept on the node so the driver can be built again
	MPlug pMatrix;                   // matrix mode
	MMatrix mRest;
	MPlug pSpaceMatrix;              // matrix mode, null for no space
	MMatrix mSpaceRest;
	MPlug pValue;                    // float mode
	double weight = 1.0;
};

// Everything needed to build one pose solver node.
struct PoseSolverBuildArgs
{
	std::string name;
	int mode = 0;                    // index into PoseSolverModes::All
	int kernel = 0;                  // index into PoseSolverKernels::All
	int metric = 0;                  // index into PoseSolverMetrics::All
	double radius = 0.0;             // 0 is automatic
	double translationScale = 1.0;
	std::vector<PoseSolverDriverArgs> drivers;
	std::vector<std::string> targetIds;   // "module.childPlug", the order of the fixup outputs
	std::string poseData;            // the pose file's text, empty for no poses
	MObject oRigRoot;                // may be null
};

// A pose solver (design/rbf-and-remap.md): reads its drivers, solves one weight for each named pose with core/RbfSolve, and outputs
// the weights and one fixup matrix for each target (core/FixupBlend). It knows nothing of the controls it corrects: a rigFixup on
// each target plug applies the matrix. Stateless, so a scrub cannot fire a pose twice. The solve is built when the settings,
// driver ids, targets or pose data change, never per frame; evaluation allocates nothing once the output arrays exist.
class RigPoseSolverNode : public MPxNode
{
public:
	RigPoseSolverNode();
	virtual ~RigPoseSolverNode() override;

	MStatus compute(const MPlug& plug, MDataBlock& data) override;
	// Its solve state belongs to the instance and fMutex guards it, so two solvers never share anything and its two output plugs
	// may be pulled from different threads. compute() holds the lock only for its own check, solve and writes and reads only its own
	// data block meanwhile, so a waiting thread waits on this node's solve and nothing else. See RigModuleNodeBase::schedulingType.
	SchedulingType schedulingType() const override
	{
		return kParallel;
	}
	MStatus setDependentsDirty(const MPlug& plugBeingDirtied, MPlugArray& affectedPlugs) override;

	static void* creator();
	static MStatus initialize();

	// Makes the node, sets its settings, drivers and pose data, and wires the driver plugs. The node is named args.name. The caller
	// checks for loops first (a driver downstream of a target's plug).
	static MStatus createPoseSolver(const PoseSolverBuildArgs& args, MDagModifier& dagMod, MObject& oOutSolver);

	// A matrix driver's motion since rest, in its space's frame: what the solver measures poses on. The space is the identity when the
	// driver has none, and compute and the pose capture share this.
	static MMatrix driverMotion(const MMatrix& mWorld, const MMatrix& mRest, const MMatrix& mSpaceWorld, const MMatrix& mSpaceRest);

public:
	static MTypeId id;

	static MObject aMode;                // enum, PoseSolverModes::All
	static MObject aKernel;              // enum, PoseSolverKernels::All
	static MObject aMetric;              // enum, PoseSolverMetrics::All
	static MObject aRadius;              // 0 is automatic
	static MObject aTranslationScale;
	static MObject aDrivers;             // compound array
	static MObject aDriverId;
	static MObject aDriverMatrix;
	static MObject aDriverRest;
	static MObject aDriverSpaceMatrix;
	static MObject aDriverSpaceRest;
	static MObject aDriverSpaceId;       // string, not read by the solve
	static MObject aDriverValue;
	static MObject aDriverWeight;
	static MObject aTargetIds;           // JSON array of strings
	static MObject aPoseData;            // PoseSet::toJsonText
	static MObject aWeights;             // double array, one per pose in the pose data's order
	static MObject aFixupMatrices;       // matrix array, one per target
	static MObject aRigRoot;             // message

private:
	// Reads the settings, ids and pose data out of the data block and builds the solve. Allocates, so it runs on a change only.
	void configure(MDataBlock& data);

	// Reads the drivers' live values, solves and fills fWeights and fFixups. Both outputs are served from this one solve: it runs again
	// only after a plug of the node was dirtied (fSolveDirty), not once per output pulled.
	void evaluate(MDataBlock& data, MArrayDataHandle& hDrivers);

	// Each writes its output array (one value per pose, one matrix per target), in place when the elements already exist and through a
	// builder when they do not.
	void writeWeights(MDataBlock& data) const;
	void writeFixups(MDataBlock& data) const;

	// Guards everything below: compute() runs once per output plug, and the two may be pulled from different threads.
	std::mutex fMutex;
	std::atomic<bool> fNeedsConfigure{ true };
	std::atomic<bool> fSolveDirty{ true };
	bool fValid{ false };
	std::string fStatus;
	bool fFloatMode{ false };
	std::size_t fDriverCount{ 0 };
	std::size_t fTargetCount{ 0 };
	std::size_t fPoseCount{ 0 };
	RbfSolve::Solver fSolver;
	std::vector<FixupBlend::Vector9> fFixupVectors;   // [target * fPoseCount + pose]
	std::vector<double> fInputs;                      // scratch: what the solver reads
	std::vector<double> fWeights;                     // the last evaluation
	std::vector<MMatrix> fFixups;                     // one per target, the last evaluation
};
