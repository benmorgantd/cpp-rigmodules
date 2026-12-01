#include "maya/commands/SkinWeightCmds.h"
#include "core/SkeletonFile.h"
#include "core/SkinWeightFile.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/SkeletonScene.h"
#include "maya/shared/Utilities.h"

#include <string>

#include <maya/MArgDatabase.h>
#include <maya/MDagPath.h>
#include <maya/MFnSkinCluster.h>
#include <maya/MGlobal.h>
#include <maya/MSelectionList.h>
#include <maya/MStringArray.h>

namespace
{
	// Code reads flags by long name only. Short names appear only in newSyntax().
	constexpr const char* kFileFlag{ "-file" };
	// Not "-new": Maya rejects a three-letter long name, and the flag silently never registers.
	constexpr const char* kNewIdFlag{ "-newId" };
	constexpr const char* kMaxInfluencesFlag{ "-maxInfluences" };
	constexpr const char* kIterationsFlag{ "-iterations" };
	constexpr const char* kStrengthFlag{ "-strength" };
	constexpr const char* kRigRootFlag{ "-rigRoot" };
	constexpr const char* kSmoothingIterationsFlag{ "-smoothingIterations" };
	constexpr const char* kSmoothingStepFlag{ "-smoothingStep" };
	constexpr const char* kEnvelopeFlag{ "-envelope" };
	constexpr const char* kWeightSmoothnessFlag{ "-weightSmoothness" };
	constexpr const char* kPoseAngleFlag{ "-poseAngle" };

	// The one mesh the save and load commands take, plus their file.
	MStatus readMeshAndFile(const MArgList& args, const MSyntax& syntax, const char* commandName, MDagPath& outMesh, MString& outPath)
	{
		MStatus status;
		MArgDatabase argData(syntax, args, &status);
		if (!status)
		{
			MGlobal::displayError(MString("Error parsing ") + commandName + " arguments.");
			return status;
		}

		MString meshName;
		status = CommandUtils::readSingleObject(argData, commandName, "mesh", meshName);
		if (!status)
		{
			return status;
		}
		status = DagUtils::getDagPathFromName(meshName, outMesh, DagUtils::NodeKind::kMesh);
		if (!status)
		{
			return status;
		}
		return CommandUtils::readFilePath(argData, kFileFlag, commandName, outPath);
	}

	MSyntax meshAndFileSyntax()
	{
		MSyntax syntax;
		CHECK_MSTATUS(syntax.addFlag("-f", kFileFlag, MSyntax::kString));
		syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
		syntax.useSelectionAsDefault(false);
		return syntax;
	}
}

// setRigMeshId -----------------------------------------------------------------------------------
const char* SetRigMeshIdCmd::aCommandString = "setRigMeshId";

void* SetRigMeshIdCmd::creator()
{
	return new SetRigMeshIdCmd();
}

bool SetRigMeshIdCmd::isUndoable() const
{
	return true;
}

MSyntax SetRigMeshIdCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-ni", kNewIdFlag, MSyntax::kBoolean));
	syntax.setObjectType(MSyntax::kStringObjects, 0);
	// Read by hand in doIt, filtered to meshes, so a selection that includes joints or controls still works.
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus SetRigMeshIdCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	bool isNew = false;
	if (argData.isFlagSet(kNewIdFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kNewIdFlag, 0, isNew));
	}

	MDagPathArray meshes;
	status = CommandUtils::readMeshesOrSelection(argData, aCommandString, meshes);
	if (!status)
	{
		return status;
	}

	MStringArray ids;
	for (unsigned int i = 0; i < meshes.length(); ++i)
	{
		std::string id;
		status = SkinWeightScene::getMeshId(meshes[i], id);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (id.empty() || isNew)
		{
			status = SkinWeightScene::queueNewMeshId(meshes[i], fDGMod, id);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		ids.append(id.c_str());
	}

	setResult(ids);
	return redoIt();
}

MStatus SetRigMeshIdCmd::redoIt()
{
	return fDGMod.doIt();
}

MStatus SetRigMeshIdCmd::undoIt()
{
	return fDGMod.undoIt();
}

// saveRigSkinWeights -----------------------------------------------------------------------------
const char* SaveRigSkinWeightsCmd::aCommandString = "saveRigSkinWeights";

void* SaveRigSkinWeightsCmd::creator()
{
	return new SaveRigSkinWeightsCmd();
}

bool SaveRigSkinWeightsCmd::isUndoable() const
{
	return false;
}

MSyntax SaveRigSkinWeightsCmd::newSyntax()
{
	return meshAndFileSyntax();
}

MStatus SaveRigSkinWeightsCmd::doIt(const MArgList& args)
{
	MDagPath mesh;
	MString path;
	MStatus status = readMeshAndFile(args, syntax(), aCommandString, mesh, path);
	if (!status)
	{
		return status;
	}

	SkinWeights weights;
	status = SkinWeightScene::readSkinWeights(mesh, weights);
	if (!status)
	{
		return status;
	}

	status = CommandUtils::writeTextFile(path, "weight", serializeSkinWeights(weights));
	if (!status)
	{
		return status;
	}

	setResult(static_cast<int>(weights.influences.size()));
	return MStatus::kSuccess;
}

// loadRigSkinWeights -----------------------------------------------------------------------------
const char* LoadRigSkinWeightsCmd::aCommandString = "loadRigSkinWeights";

void* LoadRigSkinWeightsCmd::creator()
{
	return new LoadRigSkinWeightsCmd();
}

bool LoadRigSkinWeightsCmd::isUndoable() const
{
	return true;
}

MSyntax LoadRigSkinWeightsCmd::newSyntax()
{
	return meshAndFileSyntax();
}

MStatus LoadRigSkinWeightsCmd::doIt(const MArgList& args)
{
	MDagPath mesh;
	MString path;
	MStatus status = readMeshAndFile(args, syntax(), aCommandString, mesh, path);
	if (!status)
	{
		return status;
	}

	std::string text;
	status = CommandUtils::readTextFile(path, "weight", text);
	if (!status)
	{
		return status;
	}

	// Validate the whole file before queueing anything, so a bad file changes nothing.
	SkinWeights weights;
	ValidationReport report;
	deserializeSkinWeights(text, weights, report);
	if (report.hasErrors())
	{
		ReportUtils::displayReport(report);
		MGlobal::displayError(MString("The weight file failed validation, so nothing was loaded: ") + path);
		return MStatus::kFailure;
	}

	status = fLoad.prepare(mesh, weights);
	if (!status)
	{
		return status;
	}
	status = redoIt();
	if (status)
	{
		setResult(fLoad.skinClusterName());
	}
	return status;
}

MStatus LoadRigSkinWeightsCmd::redoIt()
{
	MStatus status = fLoad.apply();
	if (!status)
	{
		// A failed command never reaches the undo queue, so take back whatever part of it ran.
		fLoad.undo();
		MGlobal::displayError(MString("loadRigSkinWeights failed to apply: ") + status.errorString());
	}
	return status;
}

MStatus LoadRigSkinWeightsCmd::undoIt()
{
	return fLoad.undo();
}

// pruneToMaxInfluences ---------------------------------------------------------------------------
const char* PruneToMaxInfluencesCmd::aCommandString = "pruneToMaxInfluences";

void* PruneToMaxInfluencesCmd::creator()
{
	return new PruneToMaxInfluencesCmd();
}

bool PruneToMaxInfluencesCmd::isUndoable() const
{
	return true;
}

MSyntax PruneToMaxInfluencesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-mi", kMaxInfluencesFlag, MSyntax::kLong));
	syntax.setObjectType(MSyntax::kStringObjects, 0);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus PruneToMaxInfluencesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	int maxInfluences = 0;
	if (!argData.isFlagSet(kMaxInfluencesFlag) || !argData.getFlagArgument(kMaxInfluencesFlag, 0, maxInfluences) || maxInfluences < 1)
	{
		MGlobal::displayError(MString(aCommandString) + " needs -maxInfluences of at least 1.");
		return MStatus::kFailure;
	}

	MDagPathArray meshes;
	status = CommandUtils::readMeshesOrSelection(argData, aCommandString, meshes);
	if (!status)
	{
		return status;
	}

	// Every mesh is checked and pruned in memory before any is written, so one without a skinCluster changes nothing.
	fPrunes.assign(meshes.length(), SkinWeightPrune());
	int changedCount = 0;
	for (unsigned int i = 0; i < meshes.length(); ++i)
	{
		status = fPrunes[i].prepare(meshes[i], static_cast<unsigned int>(maxInfluences));
		if (!status)
		{
			return status;
		}
		changedCount += static_cast<int>(fPrunes[i].changedVertexCount());
	}

	setResult(changedCount);
	return redoIt();
}

MStatus PruneToMaxInfluencesCmd::redoIt()
{
	for (SkinWeightPrune& prune : fPrunes)
	{
		MStatus status = prune.apply();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

MStatus PruneToMaxInfluencesCmd::undoIt()
{
	for (auto it = fPrunes.rbegin(); it != fPrunes.rend(); ++it)
	{
		MStatus status = it->undo();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

// smoothSkinWeights ------------------------------------------------------------------------------
const char* SmoothSkinWeightsCmd::aCommandString = "smoothSkinWeights";

void* SmoothSkinWeightsCmd::creator()
{
	return new SmoothSkinWeightsCmd();
}

bool SmoothSkinWeightsCmd::isUndoable() const
{
	return true;
}

MSyntax SmoothSkinWeightsCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-it", kIterationsFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-st", kStrengthFlag, MSyntax::kDouble));
	syntax.setObjectType(MSyntax::kStringObjects, 0);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus SmoothSkinWeightsCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	int iterations = 3;
	double strength = 1.0;
	if (argData.isFlagSet(kIterationsFlag))
	{
		argData.getFlagArgument(kIterationsFlag, 0, iterations);
	}
	if (argData.isFlagSet(kStrengthFlag))
	{
		argData.getFlagArgument(kStrengthFlag, 0, strength);
	}
	if (iterations < 1 || !(strength > 0.0 && strength <= 1.0))
	{
		MGlobal::displayError(MString(aCommandString) + " needs -iterations of at least 1 and -strength above 0 and at most 1.");
		return MStatus::kFailure;
	}

	// The named objects, each checked to be a mesh or mesh components, or the selection.
	MSelectionList picked;
	MStringArray objects;
	argData.getObjects(objects);
	if (objects.length() == 0)
	{
		MGlobal::getActiveSelectionList(picked);
	}
	for (unsigned int i = 0; i < objects.length(); ++i)
	{
		MSelectionList one;
		status = one.add(objects[i]);
		if (!status)
		{
			MGlobal::displayError(objects[i] + " does not exist.");
			return status;
		}
		std::vector<MeshVertexTarget> check;
		MeshUtils::getVertexTargets(one, check);
		if (check.empty())
		{
			MGlobal::displayError(objects[i] + " is not a mesh or mesh components.");
			return MStatus::kFailure;
		}
		picked.merge(one);
	}

	std::vector<MeshVertexTarget> targets;
	status = MeshUtils::getVertexTargets(picked, targets);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (targets.empty())
	{
		MGlobal::displayError(MString(aCommandString) + " needs meshes or vertices: name them or select them.");
		return MStatus::kFailure;
	}

	// Every mesh is checked and worked out in memory before any is written, so one without a skinCluster changes nothing.
	fSmooths.assign(targets.size(), SkinWeightSmooth());
	unsigned int changedCount = 0;
	for (std::size_t i = 0; i < targets.size(); ++i)
	{
		status = fSmooths[i].bind(targets[i].mesh);
		if (status)
		{
			status = fSmooths[i].prepare(targets[i].allVertices ? nullptr : &targets[i].vertices, static_cast<unsigned int>(iterations), strength);
		}
		if (!status)
		{
			return status;
		}
		changedCount += fSmooths[i].changedVertexCount();
	}

	setResult(static_cast<int>(changedCount));
	return redoIt();
}

MStatus SmoothSkinWeightsCmd::redoIt()
{
	for (SkinWeightSmooth& smooth : fSmooths)
	{
		MStatus status = smooth.apply();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

MStatus SmoothSkinWeightsCmd::undoIt()
{
	for (auto it = fSmooths.rbegin(); it != fSmooths.rend(); ++it)
	{
		MStatus status = it->undo();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

// bakeDeltaMushToSkinCluster ---------------------------------------------------------------------
const char* BakeDeltaMushToSkinClusterCmd::aCommandString = "bakeDeltaMushToSkinCluster";

void* BakeDeltaMushToSkinClusterCmd::creator()
{
	return new BakeDeltaMushToSkinClusterCmd();
}

bool BakeDeltaMushToSkinClusterCmd::isUndoable() const
{
	return true;
}

MSyntax BakeDeltaMushToSkinClusterCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-rr", kRigRootFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-si", kSmoothingIterationsFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-ss", kSmoothingStepFlag, MSyntax::kDouble));
	CHECK_MSTATUS(syntax.addFlag("-en", kEnvelopeFlag, MSyntax::kDouble));
	CHECK_MSTATUS(syntax.addFlag("-ws", kWeightSmoothnessFlag, MSyntax::kDouble));
	CHECK_MSTATUS(syntax.addFlag("-pa", kPoseAngleFlag, MSyntax::kDouble));
	syntax.setObjectType(MSyntax::kStringObjects, 0);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus BakeDeltaMushToSkinClusterCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	int smoothingIterations = 10;
	double smoothingStep = 0.5;
	double envelope = 1.0;
	double weightSmoothness = 0.25;
	double poseAngle = 30.0;

	if (argData.isFlagSet(kSmoothingIterationsFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSmoothingIterationsFlag, 0, smoothingIterations));
	}
	if (argData.isFlagSet(kSmoothingStepFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSmoothingStepFlag, 0, smoothingStep));
	}
	if (argData.isFlagSet(kEnvelopeFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kEnvelopeFlag, 0, envelope));
	}
	if (argData.isFlagSet(kWeightSmoothnessFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kWeightSmoothnessFlag, 0, weightSmoothness));
	}
	if (argData.isFlagSet(kPoseAngleFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kPoseAngleFlag, 0, poseAngle));
	}

	if (smoothingIterations < 1 || !(smoothingStep > 0.0 && smoothingStep <= 1.0)
		|| !(envelope > 0.0 && envelope <= 1.0) || !(weightSmoothness >= 0.0 && weightSmoothness <= 1.0)
		|| !(poseAngle > 0.0 && poseAngle < 180.0))
	{
		MGlobal::displayError(
			MString(aCommandString) + " requires -smoothingIterations >= 1, -smoothingStep in (0, 1], -envelope in (0, "
									  "1], -weightSmoothness in [0, 1], and -poseAngle in (0, 180)."
		);
		return MStatus::kFailure;
	}

	MDagPathArray meshes;
	status = CommandUtils::readMeshesOrSelection(argData, aCommandString, meshes);
	if (!status)
	{
		return status;
	}

	// Resolve the rig root either from -rigRoot or from the meshes' skinCluster influences.
	MObject oRigRoot;
	if (argData.isFlagSet(kRigRootFlag))
	{
		MString rigRootName;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kRigRootFlag, 0, rigRootName));
		status = RigTraversal::getRigRoot(rigRootName, oRigRoot);
		if (!status)
		{
			return status;
		}
	}
	else
	{
		MObjectArray oAllInfluences;
		for (unsigned int i = 0; i < meshes.length(); ++i)
		{
			MDagPath shape;
			status = MeshUtils::getMeshShape(meshes[i], shape);
			if (!status)
			{
				return status;
			}
			const MObject oSkin = DagUtils::findUpstreamNode(shape.node(), MFn::kSkinClusterFilter);
			if (oSkin.isNull())
			{
				MGlobal::displayError(meshes[i].partialPathName() + " has no skinCluster.");
				return MStatus::kFailure;
			}
			MFnSkinCluster fnSkin(oSkin, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			MDagPathArray influences;
			fnSkin.influenceObjects(influences, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			for (unsigned int j = 0; j < influences.length(); ++j)
			{
				oAllInfluences.append(influences[j].node());
			}
		}
		status = RigTraversal::findSharedRigRoot(oAllInfluences, oRigRoot);
		if (!status)
		{
			return status;
		}
		if (oRigRoot.isNull())
		{
			MGlobal::displayError(MString(aCommandString) + ": influences belong to no rig. Specify -rigRoot.");
			return MStatus::kFailure;
		}
	}

	// Read the rig's rest skeleton once from the rig root's namespace, so a posed rig gives the same bake as rest.
	Skeleton skeleton;
	ValidationReport skeletonReport;
	const MString rigNamespace = DagUtils::getAbsoluteNamespace(oRigRoot);
	SkeletonScene::readNamespaceSkeleton(rigNamespace, skeleton, skeletonReport, true);
	if (skeletonReport.hasErrors())
	{
		ReportUtils::displayReport(skeletonReport);
		MGlobal::displayError(
			MString(aCommandString) + ": could not read a valid skeleton from namespace " + rigNamespace + "."
		);
		return MStatus::kFailure;
	}

	// Solve every mesh in memory before writing any skinCluster, so a failure on one mesh changes nothing.
	fBakes.assign(meshes.length(), SkinWeightDeltaMushBake());
	unsigned int changedCount = 0;
	for (unsigned int i = 0; i < meshes.length(); ++i)
	{
		status = fBakes[i].bind(meshes[i], skeleton);
		if (status)
		{
			status = fBakes[i].prepare(
				static_cast<unsigned int>(smoothingIterations), smoothingStep, envelope, weightSmoothness, poseAngle
			);
		}
		if (!status)
		{
			return status;
		}
		changedCount += fBakes[i].changedVertexCount();
	}

	setResult(static_cast<int>(changedCount));
	return redoIt();
}

MStatus BakeDeltaMushToSkinClusterCmd::redoIt()
{
	for (SkinWeightDeltaMushBake& bake : fBakes)
	{
		MStatus status = bake.apply();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

MStatus BakeDeltaMushToSkinClusterCmd::undoIt()
{
	for (auto it = fBakes.rbegin(); it != fBakes.rend(); ++it)
	{
		MStatus status = it->undo();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}