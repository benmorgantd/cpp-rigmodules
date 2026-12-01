#include "maya/shared/SkinWeightScene.h"
#include "core/Constants.h"
#include "core/Hash64.h"
#include "core/SkinWeightFold.h"
#include "core/SkinWeightSmooth.h"
#include "core/SkinWeightTable.h"
#include "maya/shared/JointMarkupScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/SkeletonScene.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include <maya/MBoundingBox.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMatrixData.h>
#include <maya/MFnMesh.h>
#include <maya/MFnSingleIndexedComponent.h>
#include <maya/MFnSkinCluster.h>
#include <maya/MGlobal.h>
#include <maya/MItDag.h>
#include <maya/MItMeshVertex.h>
#include <maya/MMatrix.h>
#include <maya/MNamespace.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>
#include <maya/MUuid.h>

namespace
{
	// The native skinCluster's attributes, read by name (core/Constants.h, MayaAttr, says when a name is file-local).
	constexpr const char* kSkinningMethodAttr = "skinningMethod";
	constexpr const char* kBindPreMatrixAttr = "bindPreMatrix";
	constexpr const char* kMatrixAttr = "matrix";
	constexpr const char* kNormalizeWeightsAttr = "normalizeWeights";
	constexpr const char* kMaintainMaxInfluencesAttr = "maintainMaxInfluences";
	constexpr const char* kMaxInfluencesAttr = "maxInfluences";
	constexpr const char* kInputAttr = "input";
	constexpr const char* kInputGeometryAttr = "inputGeometry";
	constexpr const char* kGeomMatrixAttr = "geomMatrix";

	// The skinCluster nearest the mesh shape in its history, or a null object.
	MObject nearestSkinCluster(const MDagPath& shape)
	{
		return DagUtils::findUpstreamNode(shape.node(), MFn::kSkinClusterFilter);
	}

	MStatus readTopology(const MDagPath& shape, unsigned int& outVertexCount, unsigned int& outFaceCount, std::uint64_t& outHash)
	{
		MStatus status;
		MFnMesh fnMesh(shape, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MIntArray polygonCounts;
		MIntArray polygonConnects;
		status = fnMesh.getVertices(polygonCounts, polygonConnects);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		std::vector<int> counts(polygonCounts.length());
		polygonCounts.get(counts.data());
		std::vector<int> connects(polygonConnects.length());
		polygonConnects.get(connects.data());

		outVertexCount = static_cast<unsigned int>(fnMesh.numVertices());
		outFaceCount = static_cast<unsigned int>(fnMesh.numPolygons());
		outHash = topologyHash(outVertexCount, counts, connects);
		return MStatus::kSuccess;
	}

	// Reads rest vertex positions from a classic-linear skinCluster's input geometry in world space (geomMatrix).
	MStatus readLinearRestPositions(
		const MFnSkinCluster& fnSkin,
		const MDagPath& mesh,
		unsigned int vertexCount,
		const char* methodErrorAction,
		std::vector<double>& outRest
	)
	{
		if (fnSkin.findPlug(kSkinningMethodAttr, false).asShort() != 0)
		{
			MGlobal::displayError(mesh.partialPathName() + " must use classic linear skinning (skinningMethod 0) " + methodErrorAction + ".");
			return MStatus::kFailure;
		}
		MStatus status;
		const MPlug pInputElement = fnSkin.findPlug(kInputAttr, false).elementByLogicalIndex(0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MObject oInputGeometryAttr = fnSkin.attribute(kInputGeometryAttr, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const MPlug pInputGeometry = pInputElement.child(oInputGeometryAttr, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const MObject oInputGeometry = pInputGeometry.asMObject();
		MFnMesh fnInput(oInputGeometry, &status);
		if (!status)
		{
			MGlobal::displayError(mesh.partialPathName() + ": the skinCluster's input is not a mesh.");
			return status;
		}
		MPointArray points;
		status = fnInput.getPoints(points, MSpace::kObject);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (points.length() != vertexCount)
		{
			MGlobal::displayError(mesh.partialPathName() + ": the skinCluster's input has a different vertex count than the mesh.");
			return MStatus::kFailure;
		}
		MFnMatrixData fnGeometryMatrix(fnSkin.findPlug(kGeomMatrixAttr, false).asMObject(), &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const MMatrix geometryMatrix = fnGeometryMatrix.matrix();
		outRest.resize(3 * static_cast<std::size_t>(points.length()));
		for (unsigned int v = 0; v < points.length(); ++v)
		{
			const MPoint world = points[v] * geometryMatrix;
			outRest[3 * v] = world.x;
			outRest[3 * v + 1] = world.y;
			outRest[3 * v + 2] = world.z;
		}
		return MStatus::kSuccess;
	}

	// Turns the skinCluster's normalizeWeights off for its lifetime, then puts it back. With interactive
	// normalization on, setWeights normalizes partway through a vertex and warns, though the values it is given
	// already sum to one. The plug is set and restored directly, so the scene ends unchanged and needs no undo.
	class ScopedNormalizeOff
	{
	public:
		explicit ScopedNormalizeOff(const MFnSkinCluster& fnSkin)
			: fPlug(fnSkin.findPlug(kNormalizeWeightsAttr, false))
		{
			fOriginal = fPlug.asShort();
			fPlug.setShort(0);
		}

		~ScopedNormalizeOff()
		{
			fPlug.setShort(fOriginal);
		}

	private:
		MPlug fPlug;
		short fOriginal = 0;
	};

	// The physical index of each path in the skinCluster's influence list, or false if one is missing.
	bool influenceIndices(const MFnSkinCluster& fnSkin, const MDagPathArray& influences, MIntArray& outIndices)
	{
		MDagPathArray clusterInfluences;
		fnSkin.influenceObjects(clusterInfluences);
		outIndices.clear();
		for (unsigned int i = 0; i < influences.length(); ++i)
		{
			int found = -1;
			for (unsigned int c = 0; c < clusterInfluences.length() && found < 0; ++c)
			{
				if (clusterInfluences[c] == influences[i])
				{
					found = static_cast<int>(c);
				}
			}
			if (found < 0)
			{
				return false;
			}
			outIndices.append(found);
		}
		return true;
	}
}

MStatus SkinWeightScene::getMeshId(const MDagPath& mesh, std::string& outId)
{
	MStatus status;
	MFnDependencyNode fnMesh(mesh.node(), &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	outId.clear();
	if (!fnMesh.hasAttribute(RigAttr::MeshId))
	{
		return MStatus::kSuccess;
	}
	const MString id = fnMesh.findPlug(RigAttr::MeshId, false, &status).asString();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	outId = id.asChar();
	return MStatus::kSuccess;
}

MStatus SkinWeightScene::queueNewMeshId(const MDagPath& mesh, MDGModifier& dgMod, std::string& outId)
{
	MUuid uuid;
	MStatus status = uuid.generate();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	outId = uuid.asString().asChar();

	// MEL keeps the attribute add and the value set in one undoable modifier: a plug for an attribute the
	// modifier adds doesn't exist until it runs.
	const MString node = MelUtils::quoted(mesh.fullPathName());
	if (!MFnDependencyNode(mesh.node()).hasAttribute(RigAttr::MeshId))
	{
		status = dgMod.commandToExecute(MString("addAttr -longName ") + RigAttr::MeshId + " -dataType \"string\" " + node);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return dgMod.commandToExecute(MString("setAttr -type \"string\" ") + MelUtils::quoted(mesh.fullPathName() + "." + RigAttr::MeshId)
		+ " " + MelUtils::quoted(outId.c_str()));
}

MStatus SkinWeightScene::readSkinWeights(const MDagPath& mesh, SkinWeights& outWeights)
{
	MStatus status;
	const MString meshName = mesh.partialPathName();
	status = getMeshId(mesh, outWeights.meshId);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (outWeights.meshId.empty())
	{
		MGlobal::displayError(meshName + " has no meshId. Give it one with setRigMeshId.");
		return MStatus::kFailure;
	}

	// Two meshes with one id in one namespace would load each other's weights, so the duplicate has to get a new id
	// first. Another namespace may hold the same mesh legitimately (a second instance of the asset). MItDag over mesh
	// shapes visits only meshes, and the id lives on each shape's parent transform.
	const MString meshNamespace = DagUtils::getAbsoluteNamespace(mesh.node());
	for (MItDag itDag(MItDag::kDepthFirst, MFn::kMesh, &status); status && !itDag.isDone(); itDag.next())
	{
		MDagPath otherPath;
		itDag.getPath(otherPath);
		otherPath.pop();
		if (otherPath.node() == mesh.node() || DagUtils::getAbsoluteNamespace(otherPath.node()) != meshNamespace)
		{
			continue;
		}
		std::string otherId;
		if (getMeshId(otherPath, otherId) && otherId == outWeights.meshId)
		{
			MGlobal::displayError(meshName + " and " + otherPath.partialPathName() + " share meshId " + otherId.c_str()
				+ ". Give the duplicate a new one with setRigMeshId(newId=True).");
			return MStatus::kFailure;
		}
	}

	MDagPath shape;
	status = MeshUtils::getMeshShape(mesh, shape);
	if (!status)
	{
		return status;
	}
	MObject oSkinCluster = nearestSkinCluster(shape);
	if (oSkinCluster.isNull())
	{
		MGlobal::displayError(meshName + " has no skinCluster.");
		return MStatus::kFailure;
	}
	MFnSkinCluster fnSkin(oSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MDagPathArray influences;
	fnSkin.influenceObjects(influences, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	bool hasErrors = false;
	std::set<std::pair<std::string, std::string>> seen;   // (side, usage)
	outWeights.influences.clear();
	for (unsigned int i = 0; i < influences.length(); ++i)
	{
		bool hasMarkup = false;
		JointMarkup markup;
		const MString influenceName = influences[i].partialPathName();
		if (!JointMarkupScene::readMarkup(influences[i].node(), hasMarkup, markup) || !hasMarkup)
		{
			MGlobal::displayError(MString("Influence ") + influenceName + " has no joint markup. Mark it with rigJointMarkup.");
			hasErrors = true;
			continue;
		}
		if (!markup.isSkinned)
		{
			MGlobal::displayError(MString("Influence ") + influenceName + " is marked skin: false.");
			hasErrors = true;
		}
		if (!seen.insert({ markup.side, markup.usage }).second)
		{
			MGlobal::displayError(MString("Two influences share the markup ") + formatJointSelector({ markup.side, markup.usage }).c_str() + ".");
			hasErrors = true;
		}
		outWeights.influences.push_back({ markup.side, markup.usage });
	}
	if (hasErrors)
	{
		MGlobal::displayError(meshName + "'s weights were not saved.");
		return MStatus::kFailure;
	}

	// The skeleton the weights belong to is the rig's, so a look swap can match the file to a rig by its stamp.
	MObjectArray oInfluences;
	for (unsigned int i = 0; i < influences.length(); ++i)
	{
		oInfluences.append(influences[i].node());
	}
	MObject oRigRoot;
	status = RigTraversal::findSharedRigRoot(oInfluences, oRigRoot);
	if (!status)
	{
		MGlobal::displayError(meshName + "'s weights were not saved.");
		return status;
	}
	if (oRigRoot.isNull())
	{
		outWeights.skeletonHash.clear();
		MGlobal::displayWarning(meshName + "'s influences belong to no rig, so its weight file records no skeleton hash.");
	}
	else
	{
		outWeights.skeletonHash = MFnDependencyNode(oRigRoot).findPlug(RigAttr::SkeletonHash, false).asString().asChar();
	}

	// The skeleton's structure, so a joint that is gone later can fold into its parent. A save never fails over it.
	Skeleton skeleton;
	ValidationReport skeletonReport;
	SkeletonScene::readNamespaceSkeleton(meshNamespace, skeleton, skeletonReport);
	outWeights.skeleton.clear();
	if (skeletonReport.hasErrors())
	{
		ReportUtils::displayReport(skeletonReport);
		MGlobal::displayError(meshName + "'s weights were not saved: the joints of namespace " + meshNamespace + " are not one skeleton.");
		return MStatus::kFailure;
	}
	outWeights.skeleton = skeletonLinks(skeleton);

	status = readTopology(shape, outWeights.vertexCount, outWeights.faceCount, outWeights.topologyHash);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	outWeights.meshName = MNamespace::stripNamespaceFromName(MFnDependencyNode(mesh.node()).name()).asChar();

	const MObject oVertices = MeshUtils::createAllVerticesComponent(outWeights.vertexCount);
	MDoubleArray weights;
	unsigned int influenceCount = 0;
	status = fnSkin.getWeights(shape, oVertices, weights, influenceCount);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Copied out once: MDoubleArray's operator[] is an exported call per element.
	std::vector<double> table(weights.length());
	weights.get(table.data());
	outWeights.weights.assign(outWeights.vertexCount, {});
	for (unsigned int v = 0; v < outWeights.vertexCount; ++v)
	{
		for (unsigned int i = 0; i < influenceCount; ++i)
		{
			const double weight = table[static_cast<std::size_t>(v) * influenceCount + i];
			if (weight > 0.0)
			{
				outWeights.weights[v].emplace_back(i, weight);
			}
		}
	}

	const short methodIndex = fnSkin.findPlug(kSkinningMethodAttr, false, &status).asShort();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (methodIndex < 0 || methodIndex >= static_cast<short>(SkinMethods::All.size()))
	{
		MGlobal::displayError(fnSkin.name() + " has an unknown skinningMethod.");
		return MStatus::kFailure;
	}
	outWeights.skinMethod = SkinMethods::All[methodIndex];

	outWeights.blendWeights.clear();
	if (outWeights.skinMethod == SkinMethods::WeightBlended)
	{
		MDoubleArray blend;
		status = fnSkin.getBlendWeights(shape, oVertices, blend);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		for (unsigned int v = 0; v < blend.length(); ++v)
		{
			outWeights.blendWeights.push_back(blend[v]);
		}
	}

	// Saving never changes a weight, so unnormalized weights are an error for the rigger to fix, not something to
	// normalize here. Pruning and normalizing are separate tools.
	const std::vector<unsigned int> unnormalized = findUnnormalizedVertices(outWeights);
	if (!unnormalized.empty())
	{
		MGlobal::displayError(meshName + ": " + describeUnnormalizedVertices(outWeights, unnormalized).c_str() + ". Normalize them, then save again.");
		return MStatus::kFailure;
	}

	sortSkinInfluences(outWeights);
	return MStatus::kSuccess;
}

MStatus SkinWeightScene::makeRigidSkinWeights(const MDagPath& mesh, const JointSelector& influence, const std::string& skeletonHash, SkinWeights& outWeights)
{
	MStatus status = getMeshId(mesh, outWeights.meshId);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (outWeights.meshId.empty())
	{
		MGlobal::displayError(mesh.partialPathName() + " has no meshId. Give it one with setRigMeshId.");
		return MStatus::kFailure;
	}
	MDagPath shape;
	status = MeshUtils::getMeshShape(mesh, shape);
	if (!status)
	{
		return status;
	}
	status = readTopology(shape, outWeights.vertexCount, outWeights.faceCount, outWeights.topologyHash);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	outWeights.meshName = MNamespace::stripNamespaceFromName(MFnDependencyNode(mesh.node()).name()).asChar();
	outWeights.skeletonHash = skeletonHash;
	setRigidSkinWeights(outWeights, influence);
	return MStatus::kSuccess;
}

bool SkinWeightScene::topologyMatches(const MDagPath& mesh, const SkinWeights& weights)
{
	MDagPath shape;
	unsigned int vertexCount = 0;
	unsigned int faceCount = 0;
	std::uint64_t hash = 0;
	return MeshUtils::getMeshShape(mesh, shape) && readTopology(shape, vertexCount, faceCount, hash)
		&& vertexCount == weights.vertexCount && faceCount == weights.faceCount && hash == weights.topologyHash;
}

MStatus SkinWeightLoad::prepare(const MDagPath& mesh, const SkinWeights& weights)
{
	MStatus status;
	fMesh = mesh;
	fWeights = weights;
	const MString meshName = mesh.partialPathName();
	const auto fail = [&meshName]()
	{
		MGlobal::displayError(meshName + ": the weight file doesn't match, so nothing was loaded.");
		return MStatus::kFailure;
	};

	std::string meshId;
	status = SkinWeightScene::getMeshId(mesh, meshId);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (meshId.empty())
	{
		MGlobal::displayError(meshName + " has no meshId. Give it one with setRigMeshId.");
		return fail();
	}
	if (meshId != weights.meshId)
	{
		MGlobal::displayError(MString("The file is for meshId ") + weights.meshId.c_str() + " ('" + weights.meshName.c_str()
			+ "'), and " + meshName + " has " + meshId.c_str() + ".");
		return fail();
	}

	MDagPath shape;
	status = MeshUtils::getMeshShape(mesh, shape);
	if (!status)
	{
		return status;
	}
	unsigned int vertexCount = 0;
	unsigned int faceCount = 0;
	std::uint64_t hash = 0;
	status = readTopology(shape, vertexCount, faceCount, hash);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (vertexCount != weights.vertexCount || faceCount != weights.faceCount || hash != weights.topologyHash)
	{
		const std::string saved = std::to_string(weights.vertexCount) + " vertices and " + std::to_string(weights.faceCount)
			+ " faces (" + Hash64::format(weights.topologyHash) + ")";
		const std::string scene = std::to_string(vertexCount) + " and " + std::to_string(faceCount) + " (" + Hash64::format(hash) + ")";
		MGlobal::displayError(MString("The topology changed: the file has ") + saved.c_str() + ", " + meshName + " has " + scene.c_str() + ".");
		return fail();
	}

	const MString meshNamespace = DagUtils::getAbsoluteNamespace(mesh.node());
	fMeshNamespace = StringUtils::trim(meshNamespace.asChar(), ':').c_str();
	MarkedJointSet joints;
	ValidationReport jointReport;
	JointMarkupScene::collectNamespaceJoints(meshNamespace, joints, jointReport);
	bool hasErrors = jointReport.hasErrors();
	for (const std::string& error : jointReport.errors)
	{
		MGlobal::displayError(MString("Namespace ") + meshNamespace + ": " + error.c_str());
	}

	fInfluences.clear();
	for (const JointSelector& influence : weights.influences)
	{
		std::size_t entry = 0;
		if (!joints.index.find(influence, entry))
		{
			MGlobal::displayError(MString("No joint in namespace ") + meshNamespace + " is marked " + formatJointSelector(influence).c_str() + ".");
			hasErrors = true;
			continue;
		}
		fInfluences.append(joints.dagPaths[static_cast<unsigned int>(entry)]);
	}
	if (hasErrors)
	{
		return fail();
	}

	// A file made for another skeleton is stale, not wrong: its influences resolved, so it loads, and saving the
	// weights again clears the warning.
	MObjectArray oInfluences;
	for (unsigned int i = 0; i < fInfluences.length(); ++i)
	{
		oInfluences.append(fInfluences[i].node());
	}
	MObject oRigRoot;
	status = RigTraversal::findSharedRigRoot(oInfluences, oRigRoot);
	if (!status)
	{
		return fail();
	}
	if (!oRigRoot.isNull())
	{
		const MFnDependencyNode fnRigRoot(oRigRoot);
		const std::string rigHash = fnRigRoot.findPlug(RigAttr::SkeletonHash, false).asString().asChar();
		if (weights.skeletonHash.empty())
		{
			MGlobal::displayWarning(meshName + ": the weight file records no skeleton hash, so it can't be checked against " + fnRigRoot.name() + ".");
		}
		else if (weights.skeletonHash != rigHash)
		{
			MGlobal::displayWarning(MString("The weight file is for skeleton ") + weights.skeletonHash.c_str() + ", and " + fnRigRoot.name()
				+ " has " + rigHash.c_str() + ". Loading it anyway: save the weights again to clear this.");
		}
	}

	// Queue the influence changes. MEL, because the API can't create a skinCluster or edit its influence list.
	MObject oExisting = nearestSkinCluster(shape);
	fCreatesSkinCluster = oExisting.isNull();
	fBindAtRest.assign(fInfluences.length(), fCreatesSkinCluster);
	const int methodIndex = SkinMethods::indexOf(weights.skinMethod);
	if (fCreatesSkinCluster)
	{
		// -weightDistribution 1 is "neighbors" (0 is "distance"). Maximum influences is 4 with maintain off, so the cluster
		// never limits a stroke or a load by itself: pruneToMaxInfluences is the explicit way to limit.
		MString command = MString("skinCluster -toSelectedBones -bindMethod 0 -normalizeWeights 1 -weightDistribution 1 -maximumInfluences 4 -obeyMaxInfluences false -skinMethod ")
			+ std::to_string(methodIndex).c_str();
		for (unsigned int i = 0; i < fInfluences.length(); ++i)
		{
			command += " " + MelUtils::quoted(fInfluences[i].fullPathName());
		}
		command += " " + MelUtils::quoted(mesh.fullPathName());
		return fInfluenceMod.commandToExecute(command);
	}

	MFnSkinCluster fnSkin(oExisting, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const MString cluster = MelUtils::quoted(fnSkin.name());
	MDagPathArray clusterInfluences;
	fnSkin.influenceObjects(clusterInfluences);
	for (unsigned int i = 0; i < fInfluences.length(); ++i)
	{
		bool isPresent = false;
		for (unsigned int c = 0; c < clusterInfluences.length() && !isPresent; ++c)
		{
			isPresent = clusterInfluences[c] == fInfluences[i];
		}
		if (!isPresent)
		{
			fBindAtRest[i] = true;
			status = fInfluenceMod.commandToExecute(MString("skinCluster -edit -addInfluence ") + MelUtils::quoted(fInfluences[i].fullPathName())
				+ " -weight 0 " + cluster);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	for (unsigned int c = 0; c < clusterInfluences.length(); ++c)
	{
		bool isListed = false;
		for (unsigned int i = 0; i < fInfluences.length() && !isListed; ++i)
		{
			isListed = clusterInfluences[c] == fInfluences[i];
		}
		if (!isListed)
		{
			status = fInfluenceMod.commandToExecute(MString("skinCluster -edit -removeInfluence ") + MelUtils::quoted(clusterInfluences[c].fullPathName())
				+ " " + cluster);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightLoad::findSkinCluster(MObject& oOutSkinCluster) const
{
	MDagPath shape;
	MStatus status = MeshUtils::getMeshShape(fMesh, shape);
	if (!status)
	{
		return status;
	}
	oOutSkinCluster = nearestSkinCluster(shape);
	if (oOutSkinCluster.isNull())
	{
		MGlobal::displayError(fMesh.partialPathName() + " has no skinCluster after the influence changes.");
		return MStatus::kFailure;
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightLoad::apply()
{
	fSkinCluster = MObject::kNullObj;
	fSettingsMod.reset();
	fOldWeights.clear();
	fOldBlendWeights.clear();
	MStatus status;
	{
		// The skinCluster command makes its cluster, set, groupId, groupParts and tweak in the current namespace, so
		// make it the mesh's: otherwise they land in the root namespace beside the rig's. The scope restores the
		// namespace that was current.
		ScopedRigNamespace scopedNamespace(fMeshNamespace);
		CHECK_MSTATUS_AND_RETURN_IT(scopedNamespace.status());
		status = fInfluenceMod.doIt();
	}
	CHECK_MSTATUS_AND_RETURN_IT(status);

	status = findSkinCluster(fSkinCluster);
	if (!status)
	{
		return status;
	}
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (!influenceIndices(fnSkin, fInfluences, fInfluenceIndices))
	{
		MGlobal::displayError(fnSkin.name() + " is missing an influence after the influence changes.");
		return MStatus::kFailure;
	}

	// Bind new influences at rest and set the skinning method, through a modifier so undo restores both.
	fSettingsMod = std::make_unique<MDGModifier>();
	MPlug pBindPreMatrix = fnSkin.findPlug(kBindPreMatrixAttr, false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (unsigned int i = 0; i < fInfluences.length(); ++i)
	{
		if (!fBindAtRest[i])
		{
			continue;
		}
		MMatrix mRestWorld;
		status = RigTraversal::getJointRestWorld(fInfluences[i], mRestWorld);
		if (!status)
		{
			return status;
		}
		MFnMatrixData fnMatrixData;
		MObject oMatrixData = fnMatrixData.create(mRestWorld.inverse(), &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const unsigned int logicalIndex = fnSkin.indexForInfluenceObject(fInfluences[i], &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MPlug pElement = pBindPreMatrix.elementByLogicalIndex(logicalIndex, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = fSettingsMod->newPlugValue(pElement, oMatrixData);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	MPlug pSkinningMethod = fnSkin.findPlug(kSkinningMethodAttr, false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = fSettingsMod->newPlugValueShort(pSkinningMethod, static_cast<short>(SkinMethods::indexOf(fWeights.skinMethod)));
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = fSettingsMod->doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Every influence gets a value on every vertex, exactly as the file has it (0 where the file leaves one out), so
	// nothing keeps an old weight. The file was checked as normalized, so nothing is rescaled.
	MDagPath shape;
	status = MeshUtils::getMeshShape(fMesh, shape);
	if (!status)
	{
		return status;
	}
	// The whole table, built in a plain array (MDoubleArray's operator[] is an exported call per element), then
	// written for every vertex and every influence in one setWeights call.
	const unsigned int influenceCount = fInfluences.length();
	std::vector<double> table(static_cast<std::size_t>(fWeights.vertexCount) * influenceCount, 0.0);
	for (unsigned int v = 0; v < fWeights.vertexCount; ++v)
	{
		for (const auto& [index, weight] : fWeights.weights[v])
		{
			table[static_cast<std::size_t>(v) * influenceCount + index] = weight;
		}
	}
	MDoubleArray values(table.data(), static_cast<unsigned int>(table.size()));
	const MObject oVertices = MeshUtils::createAllVerticesComponent(fWeights.vertexCount);
	{
		// A skinCluster this load created goes away on undo, so its old weights aren't needed. Skipping the copy
		// is about 15% of the setWeights time on a dense mesh.
		ScopedNormalizeOff normalizeOff(fnSkin);
		status = fnSkin.setWeights(shape, oVertices, fInfluenceIndices, values, false, fCreatesSkinCluster ? nullptr : &fOldWeights);
	}
	CHECK_MSTATUS_AND_RETURN_IT(status);

	if (!fWeights.blendWeights.empty())
	{
		status = fnSkin.getBlendWeights(shape, oVertices, fOldBlendWeights);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MDoubleArray blend(static_cast<unsigned int>(fWeights.blendWeights.size()));
		for (unsigned int v = 0; v < blend.length(); ++v)
		{
			blend[v] = fWeights.blendWeights[v];
		}
		status = fnSkin.setBlendWeights(shape, oVertices, blend);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightLoad::undo()
{
	MStatus status;
	// A skinCluster this load created goes away with the influence modifier, weights and all.
	if (!fCreatesSkinCluster && !fSkinCluster.isNull() && fOldWeights.length() != 0)
	{
		MFnSkinCluster fnSkin(fSkinCluster, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MDagPath shape;
		status = MeshUtils::getMeshShape(fMesh, shape);
		if (!status)
		{
			return status;
		}
		const MObject oVertices = MeshUtils::createAllVerticesComponent(fWeights.vertexCount);
		{
			ScopedNormalizeOff normalizeOff(fnSkin);
			status = fnSkin.setWeights(shape, oVertices, fInfluenceIndices, fOldWeights, false);
		}
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (fOldBlendWeights.length() != 0)
		{
			status = fnSkin.setBlendWeights(shape, oVertices, fOldBlendWeights);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	if (fSettingsMod)
	{
		status = fSettingsMod->undoIt();
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return fInfluenceMod.undoIt();
}

MString SkinWeightLoad::skinClusterName() const
{
	return fSkinCluster.isNull() ? MString() : MFnDependencyNode(fSkinCluster).name();
}

MStatus SkinWeightPrune::prepare(const MDagPath& mesh, unsigned int maxInfluences)
{
	MStatus status = MeshUtils::getMeshShape(mesh, fShape);
	if (!status)
	{
		return status;
	}
	fSkinCluster = nearestSkinCluster(fShape);
	if (fSkinCluster.isNull())
	{
		MGlobal::displayError(mesh.partialPathName() + " has no skinCluster.");
		return MStatus::kFailure;
	}
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnMesh fnMesh(fShape, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The whole table in one call: every vertex, every influence.
	MDoubleArray weights;
	unsigned int influenceCount = 0;
	status = fnSkin.getWeights(fShape, MeshUtils::createAllVerticesComponent(static_cast<unsigned int>(fnMesh.numVertices())), weights, influenceCount);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Work in plain arrays: MDoubleArray's operator[] is an exported call per element.
	std::vector<double> original(weights.length());
	weights.get(original.data());
	std::vector<double> table = original;
	const std::vector<unsigned int> changed = pruneToMaxInfluences(table, influenceCount, maxInfluences);
	fChangedCount = static_cast<unsigned int>(changed.size());

	// Only the changed rows are written back, old and new, as one component.
	std::vector<int> changedIndices(changed.begin(), changed.end());
	std::vector<double> newRows;
	std::vector<double> oldRows;
	newRows.reserve(changed.size() * influenceCount);
	oldRows.reserve(changed.size() * influenceCount);
	for (const unsigned int row : changed)
	{
		const std::size_t start = static_cast<std::size_t>(row) * influenceCount;
		newRows.insert(newRows.end(), table.begin() + start, table.begin() + start + influenceCount);
		oldRows.insert(oldRows.end(), original.begin() + start, original.begin() + start + influenceCount);
	}
	fNewValues = MDoubleArray(newRows.data(), static_cast<unsigned int>(newRows.size()));
	fOldValues = MDoubleArray(oldRows.data(), static_cast<unsigned int>(oldRows.size()));

	MFnSingleIndexedComponent fnComponent;
	fChangedVertices = fnComponent.create(MFn::kMeshVertComponent, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MIntArray changedVertexIndices(changedIndices.data(), fChangedCount);
	status = fnComponent.addElements(changedVertexIndices);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	fInfluenceIndices.setLength(influenceCount);
	for (unsigned int i = 0; i < influenceCount; ++i)
	{
		fInfluenceIndices[i] = static_cast<int>(i);
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightPrune::write(MDoubleArray& values)
{
	if (fChangedCount == 0)
	{
		return MStatus::kSuccess;
	}
	MStatus status;
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	ScopedNormalizeOff normalizeOff(fnSkin);
	return fnSkin.setWeights(fShape, fChangedVertices, fInfluenceIndices, values, false);
}

MStatus SkinWeightPrune::apply()
{
	return write(fNewValues);
}

MStatus SkinWeightPrune::undo()
{
	return write(fOldValues);
}

unsigned int SkinWeightPrune::changedVertexCount() const
{
	return fChangedCount;
}

MStatus SkinWeightPass::bindCluster(const MDagPath& mesh)
{
	MStatus status = MeshUtils::getMeshShape(mesh, fShape);
	if (!status)
	{
		return status;
	}
	fSkinCluster = nearestSkinCluster(fShape);
	if (fSkinCluster.isNull())
	{
		MGlobal::displayError(mesh.partialPathName() + " has no skinCluster.");
		return MStatus::kFailure;
	}
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnMesh fnMesh(fShape, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	fVertexCount = static_cast<unsigned int>(fnMesh.numVertices());

	// A joint's lockInfluenceWeights is what Maya's own weight tools respect.
	MDagPathArray influences;
	fnSkin.influenceObjects(influences, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	fInfluenceCount = influences.length();
	fLocked.assign(fInfluenceCount, false);
	for (unsigned int i = 0; i < fInfluenceCount; ++i)
	{
		const MFnDependencyNode fnJoint(influences[i].node());
		fLocked[i] = fnJoint.hasAttribute(MayaAttr::LockInfluenceWeights) && fnJoint.findPlug(MayaAttr::LockInfluenceWeights, false).asBool();
	}

	fMaxInfluences = 0;
	if (fnSkin.findPlug(kMaintainMaxInfluencesAttr, false).asBool())
	{
		const int maxInfluences = fnSkin.findPlug(kMaxInfluencesAttr, false).asInt();
		fMaxInfluences = maxInfluences > 0 ? static_cast<unsigned int>(maxInfluences) : 0;
	}
	return MStatus::kSuccess;
}

WeightFetch SkinWeightPass::makeWeightFetch(MStatus& status) const
{
	const unsigned int vertexCount = fVertexCount;
	return [this, vertexCount, &status](const std::vector<unsigned int>& working, std::vector<double>& table)
	{
		table.clear();
		MObject oVertices;
		if (working.size() == vertexCount)
		{
			oVertices = MeshUtils::createAllVerticesComponent(vertexCount);
		}
		else
		{
			MFnSingleIndexedComponent fnComponent;
			oVertices = fnComponent.create(MFn::kMeshVertComponent, &status);
			if (!status)
			{
				return;
			}
			const std::vector<int> ids(working.begin(), working.end());
			MIntArray elements(ids.data(), static_cast<unsigned int>(ids.size()));
			status = fnComponent.addElements(elements);
			if (!status)
			{
				return;
			}
		}
		MFnSkinCluster fnSkin(fSkinCluster, &status);
		if (!status)
		{
			return;
		}
		MDoubleArray weights;
		unsigned int count = 0;
		status = fnSkin.getWeights(fShape, oVertices, weights, count);
		if (!status)
		{
			return;
		}
		table.resize(weights.length());
		weights.get(table.data());
	};
}

void SkinWeightPass::clearPrepared()
{
	fSmoothed = SmoothedWeights();
	fChangedVertices = MObject::kNullObj;
	fInfluenceIndices.clear();
}

MStatus SkinWeightPass::keepPrepared(SmoothedWeights&& result)
{
	fSmoothed = std::move(result);
	if (fSmoothed.vertices.empty())
	{
		return MStatus::kSuccess;
	}

	MStatus status;
	MFnSingleIndexedComponent fnChanged;
	fChangedVertices = fnChanged.create(MFn::kMeshVertComponent, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const std::vector<int> changedIds(fSmoothed.vertices.begin(), fSmoothed.vertices.end());
	MIntArray changedElements(changedIds.data(), static_cast<unsigned int>(changedIds.size()));
	status = fnChanged.addElements(changedElements);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	fInfluenceIndices.setLength(static_cast<unsigned int>(fSmoothed.influences.size()));
	for (unsigned int i = 0; i < fInfluenceIndices.length(); ++i)
	{
		fInfluenceIndices[i] = static_cast<int>(fSmoothed.influences[i]);
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightSmooth::bind(const MDagPath& mesh)
{
	return bindCluster(mesh);
}

MStatus SkinWeightSmooth::prepare(const std::vector<unsigned int>* vertices, unsigned int iterations, double strength, const std::vector<double>* vertexScale, const MeshAdjacency* adjacency)
{
	clearPrepared();
	if (iterations < 1 || !(strength > 0.0 && strength <= 1.0))
	{
		MGlobal::displayError("Smoothing needs iterations of at least 1 and a strength above 0 and at most 1.");
		return MStatus::kInvalidParameter;
	}

	MStatus status = MStatus::kSuccess;
	const unsigned int vertexCount = fVertexCount;
	const WeightFetch fetch = makeWeightFetch(status);

	// Every vertex: the polygon loops give the whole map at once. Some: ask the mesh for just those vertices' neighbors.
	MeshAdjacency bulk;
	const NeighborFetch fetchNeighbors = [this, vertexCount, adjacency, &status, &bulk](const std::vector<unsigned int>& targets, std::vector<unsigned int>& offsets, std::vector<unsigned int>& neighbors)
	{
		if (adjacency)
		{
			neighborsFromAdjacency(*adjacency)(targets, offsets, neighbors);
			return;
		}
		if (targets.size() == vertexCount)
		{
			const MFnMesh fnShape(fShape, &status);
			if (!status)
			{
				return;
			}
			status = MeshUtils::getAdjacency(fnShape, bulk);
			if (!status)
			{
				return;
			}
			neighborsFromAdjacency(bulk)(targets, offsets, neighbors);
			return;
		}
		offsets.assign(1, 0);
		neighbors.clear();
		MItMeshVertex itVertex(fShape, MObject::kNullObj, &status);
		if (!status)
		{
			offsets.clear();
			return;
		}
		MIntArray connected;
		for (const unsigned int v : targets)
		{
			int previous = 0;
			status = itVertex.setIndex(static_cast<int>(v), previous);
			if (!status)
			{
				offsets.clear();
				return;
			}
			itVertex.getConnectedVertices(connected);
			const std::size_t rowStart = neighbors.size();
			for (unsigned int c = 0; c < connected.length(); ++c)
			{
				neighbors.push_back(static_cast<unsigned int>(connected[c]));
			}
			std::sort(neighbors.begin() + rowStart, neighbors.end());
			neighbors.erase(std::unique(neighbors.begin() + rowStart, neighbors.end()), neighbors.end());
			offsets.push_back(static_cast<unsigned int>(neighbors.size()));
		}
	};

	SkinSmoothSettings settings;
	settings.iterations = iterations;
	settings.strength = strength;
	settings.maxInfluences = fMaxInfluences;
	settings.locked = fLocked;
	if (vertexScale)
	{
		settings.vertexScale = *vertexScale;
	}
	SmoothedWeights smoothed = smoothSkinWeights(vertexCount, vertices, fInfluenceCount, settings, fetchNeighbors, fetch);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return keepPrepared(std::move(smoothed));
}

MStatus SkinWeightPass::write(const std::vector<double>& rows)
{
	if (fSmoothed.vertices.empty())
	{
		return MStatus::kSuccess;
	}
	MStatus status;
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MDoubleArray values(rows.data(), static_cast<unsigned int>(rows.size()));
	// Not normalized by Maya: each row keeps its total, and the influences left out hold no weight on these vertices.
	ScopedNormalizeOff normalizeOff(fnSkin);
	return fnSkin.setWeights(fShape, fChangedVertices, fInfluenceIndices, values, false);
}

MStatus SkinWeightPass::apply()
{
	return write(fSmoothed.newRows);
}

MStatus SkinWeightPass::undo()
{
	return write(fSmoothed.oldRows);
}

unsigned int SkinWeightPass::changedVertexCount() const
{
	return static_cast<unsigned int>(fSmoothed.vertices.size());
}

const SmoothedWeights& SkinWeightPass::smoothed() const
{
	return fSmoothed;
}

MStatus SkinWeightDeltaMushBake::bind(const MDagPath& mesh, const Skeleton& skeleton)
{
	fSkeleton = &skeleton;
	MStatus status = bindCluster(mesh);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	status = readLinearRestPositions(fnSkin, mesh, fVertexCount, "to bake Delta Mush weights", fRest);
	if (!status)
	{
		return status;
	}

	const MFnMesh fnShape(fShape, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = MeshUtils::getAdjacency(fnShape, fAdjacency);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Map each skinCluster influence to its corresponding joint in the rig's Skeleton via markup.
	MDagPathArray influences;
	fnSkin.influenceObjects(influences, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	fInfluenceJoints.assign(influences.length(), -1);
	bool anyMapped = false;
	for (unsigned int i = 0; i < influences.length(); ++i)
	{
		bool hasMarkup = false;
		JointMarkup markup;
		if (JointMarkupScene::readMarkup(influences[i].node(), hasMarkup, markup) && hasMarkup)
		{
			const int jointIndex = findSkeletonJoint(*fSkeleton, { markup.side, markup.usage });
			fInfluenceJoints[i] = jointIndex;
			anyMapped = anyMapped || jointIndex >= 0;
		}
	}
	if (!anyMapped)
	{
		MGlobal::displayError(mesh.partialPathName() + " has no influences matching the rig skeleton.");
		return MStatus::kFailure;
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightDeltaMushBake::prepare(
	unsigned int smoothingIterations,
	double smoothingStep,
	double envelope,
	double weightSmoothness,
	double poseAngleDegrees
)
{
	clearPrepared();
	if (!fSkeleton)
	{
		return MStatus::kFailure;
	}

	MStatus status = MStatus::kSuccess;
	const WeightFetch fetch = makeWeightFetch(status);

	DeltaMushBakeSettings settings;
	settings.smoothingIterations = smoothingIterations;
	settings.smoothingStep = smoothingStep;
	settings.envelope = envelope;
	settings.weightSmoothness = weightSmoothness;
	settings.poseAngleDegrees = poseAngleDegrees;
	settings.maxInfluences = fMaxInfluences;
	settings.locked = fLocked;

	DeltaMushBakeSkin skin;
	skin.restPositions = &fRest;
	skin.adjacency = &fAdjacency;
	skin.skeleton = fSkeleton;
	skin.influenceJointIndices = &fInfluenceJoints;

	SmoothedWeights solved = bakeDeltaMushWeights(fVertexCount, fInfluenceCount, settings, skin, fetch);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return keepPrepared(std::move(solved));
}

MStatus SkinWeightRestMatch::bind(const MDagPath& mesh, RestTarget target)
{
	fTarget = target;
	MStatus status = bindCluster(mesh);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	status = readLinearRestPositions(fnSkin, mesh, fVertexCount, "to paint towards its rest shape", fRest);
	if (!status)
	{
		return status;
	}

	status = refreshPose();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return verifyModel();
}

MStatus SkinWeightRestMatch::refreshPose()
{
	MStatus status;
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MDagPathArray influences;
	fnSkin.influenceObjects(influences, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const MPlug pBindPre = fnSkin.findPlug(kBindPreMatrixAttr, false);
	const MPlug pMatrix = fnSkin.findPlug(kMatrixAttr, false);
	fMatrices.assign(kRestMatrixSize * influences.length(), 0.0);
	for (unsigned int i = 0; i < influences.length(); ++i)
	{
		const unsigned int logical = fnSkin.indexForInfluenceObject(influences[i], &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MFnMatrixData fnBindPre(pBindPre.elementByLogicalIndex(logical).asMObject(), &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MFnMatrixData fnJoint(pMatrix.elementByLogicalIndex(logical).asMObject(), &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const MMatrix combined = fnBindPre.matrix() * fnJoint.matrix();
		double* out = fMatrices.data() + i * kRestMatrixSize;
		for (unsigned int row = 0; row < 3; ++row)
		{
			for (unsigned int column = 0; column < 3; ++column)
			{
				out[3 * row + column] = combined[row][column];
			}
		}
		out[9] = combined[3][0];
		out[10] = combined[3][1];
		out[11] = combined[3][2];
	}
	return MStatus::kSuccess;
}

// The linear blend model has to be the skin the mesh really has, or the solve paints towards the wrong pose. Compares
// it with the deformed mesh on a sample of vertices, in world space.
MStatus SkinWeightRestMatch::verifyModel()
{
	constexpr unsigned int kSampleCount = 2000;
	constexpr double kRelativeTolerance = 1.0e-3;

	MStatus status;
	MFnMesh fnMesh(fShape, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MPointArray deformed;
	status = fnMesh.getPoints(deformed, MSpace::kWorld);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (deformed.length() != fVertexCount || fVertexCount == 0)
	{
		return MStatus::kFailure;
	}

	std::vector<unsigned int> sample;
	const unsigned int stride = fVertexCount / kSampleCount + 1;
	for (unsigned int v = 0; v < fVertexCount; v += stride)
	{
		sample.push_back(v);
	}
	std::vector<double> table;
	const WeightFetch fetch = makeWeightFetch(status);
	fetch(sample, table);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (table.size() != sample.size() * fInfluenceCount)
	{
		return MStatus::kFailure;
	}

	RestMatchSkin skin;
	skin.restPositions = &fRest;
	skin.matrices = &fMatrices;
	MBoundingBox bounds;
	for (unsigned int v = 0; v < deformed.length(); ++v)
	{
		bounds.expand(deformed[v]);
	}
	const double tolerance = kRelativeTolerance * std::max(bounds.width(), std::max(bounds.height(), bounds.depth())) + 1.0e-9;
	for (std::size_t s = 0; s < sample.size(); ++s)
	{
		double position[3];
		restMatchPosition(skin, table.data() + s * fInfluenceCount, fInfluenceCount, sample[s], position);
		const MPoint& actual = deformed[sample[s]];
		const double error = std::max(std::abs(position[0] - actual.x), std::max(std::abs(position[1] - actual.y), std::abs(position[2] - actual.z)));
		if (error > tolerance)
		{
			MGlobal::displayError(MFnDagNode(fShape).partialPathName() + ": the skin is not plain linear blend skinning of its input (a deformer after the skinCluster, or a bind that does not match the rest pose), so its weights cannot be painted towards a rest shape.");
			return MStatus::kFailure;
		}
	}
	return MStatus::kSuccess;
}

MStatus SkinWeightRestMatch::prepare(const std::vector<unsigned int>& vertices, double strength, double smoothness, const std::vector<double>& vertexScale, const MeshAdjacency& adjacency)
{
	clearPrepared();
	if (!(strength > 0.0 && strength <= 1.0) || !(smoothness >= 0.0 && smoothness <= 1.0))
	{
		MGlobal::displayError("Painting towards the rest shape needs a strength above 0 and at most 1 and a smoothness from 0 to 1.");
		return MStatus::kInvalidParameter;
	}

	MStatus status = MStatus::kSuccess;
	const WeightFetch fetch = makeWeightFetch(status);
	RestMatchSettings settings;
	settings.target = fTarget;
	settings.strength = strength;
	settings.smoothness = smoothness;
	settings.maxInfluences = fMaxInfluences;
	settings.locked = fLocked;
	settings.vertexScale = vertexScale;
	RestMatchSkin skin;
	skin.restPositions = &fRest;
	skin.matrices = &fMatrices;
	SmoothedWeights solved = matchRestWeights(fVertexCount, vertices, fInfluenceCount, settings, skin, neighborsFromAdjacency(adjacency), fetch);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return keepPrepared(std::move(solved));
}

bool SkinWeightRows::isSkinned(const MDagPath& mesh)
{
	MDagPath shape;
	return MeshUtils::getMeshShape(mesh, shape) && !nearestSkinCluster(shape).isNull();
}

MStatus SkinWeightRows::bind(const MDagPath& mesh)
{
	MStatus status = MeshUtils::getMeshShape(mesh, fShape);
	if (!status)
	{
		return status;
	}
	fSkinCluster = nearestSkinCluster(fShape);
	if (fSkinCluster.isNull())
	{
		MGlobal::displayError(mesh.partialPathName() + " has no skinCluster.");
		return MStatus::kFailure;
	}
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnMesh fnMesh(fShape, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MDagPathArray influences;
	fnSkin.influenceObjects(influences, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	fInfluenceCount = influences.length();
	fVertexCount = static_cast<unsigned int>(fnMesh.numVertices());
	fShapeHandle = MObjectHandle(fShape.node());
	fSkinClusterHandle = MObjectHandle(fSkinCluster);
	return MStatus::kSuccess;
}

bool SkinWeightRows::isAlive() const
{
	// isValid, not isAlive: a deleted node waiting on the undo queue is alive but not in the scene.
	if (!fShapeHandle.isValid() || !fSkinClusterHandle.isValid())
	{
		return false;
	}
	MStatus status;
	MFnMesh fnMesh(fShape, &status);
	return status && static_cast<unsigned int>(fnMesh.numVertices()) == fVertexCount;
}

unsigned int SkinWeightRows::influenceCount() const
{
	return fInfluenceCount;
}

unsigned int SkinWeightRows::vertexCount() const
{
	return fVertexCount;
}

MObject SkinWeightRows::component(const std::vector<unsigned int>& sortedVertices, MStatus& status) const
{
	MFnSingleIndexedComponent fnComponent;
	MObject oVertices = fnComponent.create(MFn::kMeshVertComponent, &status);
	if (!status)
	{
		return MObject::kNullObj;
	}
	const std::vector<int> ids(sortedVertices.begin(), sortedVertices.end());
	MIntArray elements(ids.data(), static_cast<unsigned int>(ids.size()));
	status = fnComponent.addElements(elements);
	return oVertices;
}

MStatus SkinWeightRows::read(const std::vector<unsigned int>& sortedVertices, std::vector<double>& rows) const
{
	rows.clear();
	if (sortedVertices.empty())
	{
		return MStatus::kSuccess;
	}
	MStatus status;
	const MObject oVertices = component(sortedVertices, status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MDoubleArray weights;
	unsigned int count = 0;
	status = fnSkin.getWeights(fShape, oVertices, weights, count);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	rows.resize(weights.length());
	weights.get(rows.data());
	return MStatus::kSuccess;
}

MStatus SkinWeightRows::write(const std::vector<unsigned int>& sortedVertices, const std::vector<double>& rows) const
{
	if (sortedVertices.empty())
	{
		return MStatus::kSuccess;
	}
	MStatus status;
	const MObject oVertices = component(sortedVertices, status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnSkinCluster fnSkin(fSkinCluster, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MIntArray influenceIndices(fInfluenceCount);
	for (unsigned int i = 0; i < fInfluenceCount; ++i)
	{
		influenceIndices[i] = static_cast<int>(i);
	}
	MDoubleArray values(rows.data(), static_cast<unsigned int>(rows.size()));
	ScopedNormalizeOff normalizeOff(fnSkin);
	return fnSkin.setWeights(fShape, oVertices, influenceIndices, values, false);
}
