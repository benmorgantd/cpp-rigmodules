#include "maya/shared/SkeletonScene.h"
#include "core/Constants.h"
#include "core/RigTemplateValidation.h"
#include "maya/shared/JointMarkupScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <maya/MAngle.h>
#include <maya/MDagPath.h>
#include <maya/MDistance.h>
#include <maya/MEulerRotation.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnTransform.h>
#include <maya/MGlobal.h>
#include <maya/MItDag.h>
#include <maya/MMatrix.h>
#include <maya/MNamespace.h>
#include <maya/MPlug.h>
#include <maya/MPxTransform.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>

void SkeletonScene::readSkeleton(const MDagPathArray& joints, Skeleton& outSkeleton, ValidationReport& report, bool useRigRest)
{
	MarkedJointSet markedJoints;
	JointMarkupScene::collectMarkedJoints(joints, markedJoints, report);
	if (report.hasErrors())
	{
		return;
	}

	const MDagPathArray& paths = markedJoints.dagPaths;
	std::map<std::string, unsigned int> indexByPath;
	for (unsigned int i = 0; i < paths.length(); ++i)
	{
		indexByPath[paths[i].fullPathName().asChar()] = i;
	}

	Skeleton skeleton;
	skeleton.joints.resize(paths.length());
	std::vector<int> parentIndex(paths.length(), -1);
	for (unsigned int i = 0; i < paths.length(); ++i)
	{
		const std::string where = paths[i].fullPathName().asChar();
		SkeletonJoint& joint = skeleton.joints[i];

		bool hasMarkup = false;
		MStatus status = JointMarkupScene::readMarkup(paths[i].node(), hasMarkup, joint.markup);
		if (!status || !hasMarkup)
		{
			report.addError(where, "could not read rigMarkup");
			continue;
		}

		MFnTransform fnJoint(paths[i], &status);
		if (!status)
		{
			report.addError(where, "is not a transform");
			continue;
		}
		joint.name = MNamespace::stripNamespaceFromName(fnJoint.name()).asChar();

		// MTransformationMatrix's orders start at kXYZ = 1, one past the rotateOrder attribute's enum.
		const MTransformationMatrix::RotationOrder order = fnJoint.rotationOrder(&status);
		if (!status || order < MTransformationMatrix::kXYZ || order > MTransformationMatrix::kZYX)
		{
			report.addError(where, "has no valid rotate order");
			continue;
		}
		joint.rotateOrder = static_cast<int>(order) - static_cast<int>(MTransformationMatrix::kXYZ);

		MDagPath ancestor(paths[i]);
		while (ancestor.pop() && ancestor.length() > 0)
		{
			const auto found = indexByPath.find(ancestor.fullPathName().asChar());
			if (found != indexByPath.end())
			{
				parentIndex[i] = static_cast<int>(found->second);
				break;
			}
		}
	}
	if (report.hasErrors())
	{
		return;
	}

	std::vector<MMatrix> worldMatrices(paths.length());
	for (unsigned int i = 0; i < paths.length(); ++i)
	{
		if (useRigRest)
		{
			MStatus status = RigTraversal::getJointRestWorld(paths[i], worldMatrices[i]);
			if (!status)
			{
				report.addError(paths[i].fullPathName().asChar(), "could not read joint rest world");
				continue;
			}
		}
		else
		{
			worldMatrices[i] = paths[i].inclusiveMatrix();
		}
	}
	if (report.hasErrors())
	{
		return;
	}

	for (unsigned int i = 0; i < paths.length(); ++i)
	{
		SkeletonJoint& joint = skeleton.joints[i];
		MMatrix mRestLocal = worldMatrices[i];
		if (parentIndex[i] >= 0)
		{
			const SkeletonJoint& parent = skeleton.joints[static_cast<std::size_t>(parentIndex[i])];
			joint.hasParent = true;
			joint.parent = JointSelector{ parent.markup.side, parent.markup.usage };
			mRestLocal = mRestLocal * worldMatrices[static_cast<std::size_t>(parentIndex[i])].inverse();
		}
		for (unsigned int row = 0; row < 4; ++row)
		{
			for (unsigned int column = 0; column < 4; ++column)
			{
				joint.restLocal[row * 4 + column] = mRestLocal(row, column);
			}
		}
	}

	sortSkeletonJoints(skeleton);
	outSkeleton = std::move(skeleton);
}

void SkeletonScene::readNamespaceSkeleton(const MString& absoluteNamespace, Skeleton& outSkeleton, ValidationReport& report, bool useRigRest)
{
	MarkedJointSet joints;
	JointMarkupScene::collectNamespaceJoints(absoluteNamespace, joints, report);
	if (!report.hasErrors())
	{
		readSkeleton(joints.dagPaths, outSkeleton, report, useRigRest);
	}
	if (report.hasErrors())
	{
		return;
	}
	// A skeleton has one root joint (author 2026-11-22): the structure a weight file stores, and the fold up it,
	// need a hierarchy. The root need not be a skin joint.
	std::string roots;
	std::size_t rootCount = 0;
	for (const SkeletonJoint& joint : outSkeleton.joints)
	{
		if (!joint.hasParent)
		{
			roots += (roots.empty() ? "" : ", ") + formatJointSelector({ joint.markup.side, joint.markup.usage });
			++rootCount;
		}
	}
	if (rootCount > 1)
	{
		report.addError(std::string("namespace ") + absoluteNamespace.asChar(),
			"the joints have " + std::to_string(rootCount) + " roots (" + roots + "), and a skeleton has one root joint, which need not be a skin joint");
	}
}

MStatus SkeletonScene::findTopSkinJoint(const MString& absoluteNamespace, JointSelector& outJoint)
{
	ValidationReport report;
	Skeleton skeleton;
	readNamespaceSkeleton(absoluteNamespace, skeleton, report);
	if (report.hasErrors())
	{
		ReportUtils::displayReport(report);
		MGlobal::displayError(MString("The joints in namespace ") + absoluteNamespace + " could not be read, so there is no skin joint to bind to.");
		return MStatus::kFailure;
	}

	const std::vector<std::size_t> tops = findTopSkinJoints(skeleton);
	for (const SkeletonJoint& joint : skeleton.joints)
	{
		if (!joint.hasParent && !joint.markup.isSkinned && !tops.empty())
		{
			MGlobal::displayWarning(MString("The root joint ") + formatJointSelector({ joint.markup.side, joint.markup.usage }).c_str()
				+ " is not a skin joint, so meshes with no weights are bound to the first skin joint below it.");
		}
	}
	if (tops.empty())
	{
		MGlobal::displayError(MString("No joint in namespace ") + absoluteNamespace + " is marked skin, so there is no joint to bind to.");
		return MStatus::kFailure;
	}
	const auto selectorOf = [&skeleton](std::size_t index)
	{
		const JointMarkup& markup = skeleton.joints[index].markup;
		return JointSelector{ markup.side, markup.usage };
	};
	outJoint = selectorOf(tops.front());
	if (tops.size() > 1)
	{
		std::string names;
		for (const std::size_t index : tops)
		{
			names += (names.empty() ? "" : ", ") + formatJointSelector(selectorOf(index));
		}
		MGlobal::displayWarning(MString("Namespace ") + absoluteNamespace + " has more than one top skin joint (" + names.c_str()
			+ "). Meshes with no weights are bound to the first, " + formatJointSelector(outJoint).c_str() + ".");
	}
	return MStatus::kSuccess;
}

namespace
{
	// Queues one joint's rest as channel values: restLocal = scale * shear * jointOrient * translate, with rotate and
	// rotateAxis at their zero defaults.
	MStatus queueJointRest(MObject& oJoint, const SkeletonJoint& joint, MDagModifier& dagMod)
	{
		MStatus status;
		MMatrix mRestLocal;
		for (unsigned int row = 0; row < 4; ++row)
		{
			for (unsigned int column = 0; column < 4; ++column)
			{
				mRestLocal(row, column) = joint.restLocal[row * 4 + column];
			}
		}
		const MTransformationMatrix restTransform(mRestLocal);
		const MVector translation = restTransform.getTranslation(MSpace::kTransform, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		// jointOrient is always in xyz order, whatever the joint's rotate order.
		const MEulerRotation orient = restTransform.rotation().asEulerRotation();
		double scale[3]{ 1.0, 1.0, 1.0 };
		status = restTransform.getScale(scale, MSpace::kTransform);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		double shear[3]{ 0.0, 0.0, 0.0 };
		status = restTransform.getShear(shear, MSpace::kTransform);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		const MObject* translateAttrs[3]{ &MPxTransform::translateX, &MPxTransform::translateY, &MPxTransform::translateZ };
		const MObject* scaleAttrs[3]{ &MPxTransform::scaleX, &MPxTransform::scaleY, &MPxTransform::scaleZ };
		const MObject* shearAttrs[3]{ &MPxTransform::shearXY, &MPxTransform::shearXZ, &MPxTransform::shearYZ };
		const char* orientNames[3]{ MayaAttr::JointOrientX, MayaAttr::JointOrientY, MayaAttr::JointOrientZ };
		const double orientValues[3]{ orient.x, orient.y, orient.z };
		MFnDependencyNode fnJoint(oJoint, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		for (unsigned int axis = 0; axis < 3; ++axis)
		{
			status = dagMod.newPlugValueMDistance(MPlug(oJoint, *translateAttrs[axis]), MDistance(translation[axis], MDistance::internalUnit()));
			CHECK_MSTATUS_AND_RETURN_IT(status);
			status = dagMod.newPlugValueDouble(MPlug(oJoint, *scaleAttrs[axis]), scale[axis]);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			status = dagMod.newPlugValueDouble(MPlug(oJoint, *shearAttrs[axis]), shear[axis]);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			MPlug pOrient = fnJoint.findPlug(orientNames[axis], false, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			status = dagMod.newPlugValueMAngle(pOrient, MAngle(orientValues[axis], MAngle::kRadians));
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}

		// The rotateOrder attribute's enum is the file's index (RotateOrders::All).
		status = dagMod.newPlugValueShort(MPlug(oJoint, MPxTransform::rotateOrder), static_cast<short>(joint.rotateOrder));
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return DagUtils::setSegmentScaleCompensate(oJoint, false, dagMod);
	}
}

MStatus SkeletonScene::createSkeleton(const Skeleton& skeleton, MDagModifier& dagMod, MObjectArray& oOutJoints)
{
	MStatus status;
	const std::size_t count = skeleton.joints.size();
	std::vector<MObject> oJoints(count);
	for (const std::size_t index : skeletonParentsFirst(skeleton))
	{
		const SkeletonJoint& joint = skeleton.joints[index];
		MObject oParent;
		if (joint.hasParent)
		{
			oParent = oJoints[static_cast<std::size_t>(findSkeletonJoint(skeleton, joint.parent))];
		}
		oJoints[index] = dagMod.createNode(MayaNodeType::Joint, oParent, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.renameNode(oJoints[index], joint.name.c_str());
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	for (std::size_t i = 0; i < count; ++i)
	{
		const MString name = MNamespace::stripNamespaceFromName(MFnDependencyNode(oJoints[i]).name());
		if (name != skeleton.joints[i].name.c_str())
		{
			dagMod.undoIt();
			MGlobal::displayError(MString("A node named '") + skeleton.joints[i].name.c_str() + "' already exists in the namespace '"
				+ MNamespace::currentNamespace() + "', so the joint can't have its name. Load the skeleton into another namespace.");
			return MStatus::kFailure;
		}
	}

	MObjectArray oMarkupAttrs;
	for (std::size_t i = 0; i < count; ++i)
	{
		status = queueJointRest(oJoints[i], skeleton.joints[i], dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MObject oMarkupAttr;
		status = JointMarkupScene::queueAddMarkupAttribute(oJoints[i], dagMod, oMarkupAttr);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		oMarkupAttrs.append(oMarkupAttr);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	for (std::size_t i = 0; i < count; ++i)
	{
		MPlug pMarkup(oJoints[i], oMarkupAttrs[static_cast<unsigned int>(i)]);
		status = dagMod.newPlugValueString(pMarkup, serializeJointMarkup(skeleton.joints[i].markup).c_str());
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutJoints.clear();
	for (const MObject& oJoint : oJoints)
	{
		oOutJoints.append(oJoint);
	}
	return MStatus::kSuccess;
}

namespace
{
	// The joints of a namespace that a create matches or leaves alone: every marked joint and every joint a skeleton joint
	// names, read as the Skeleton a compare needs. nodes is by name without namespace.
	struct ExistingJoints
	{
		Skeleton skeleton;
		std::map<std::string, MObject> nodes;
	};

	// The parent a joint reads as: its DAG parent when that is a marked joint, else none.
	void readParentSelector(const MObject& oJoint, SkeletonJoint& outJoint)
	{
		const MFnDagNode fnJoint(oJoint);
		if (fnJoint.parentCount() == 0)
		{
			return;
		}
		const MObject oParent = fnJoint.parent(0);
		JointMarkup parentMarkup;
		bool hasMarkup = false;
		if (oParent.hasFn(MFn::kJoint) && JointMarkupScene::readMarkup(oParent, hasMarkup, parentMarkup) && hasMarkup)
		{
			outJoint.hasParent = true;
			outJoint.parent = JointSelector{ parentMarkup.side, parentMarkup.usage };
		}
	}

	// Reads the existing joints and finds what would make a bad skeleton. The errors go into report.
	void collectExisting(const Skeleton& guided, const MString& namespaceName, ExistingJoints& outExisting, ValidationReport& report)
	{
		std::set<std::string> guidedNames;
		std::map<std::pair<std::string, std::string>, std::string> guidedMarkups;
		for (const SkeletonJoint& joint : guided.joints)
		{
			guidedNames.insert(joint.name);
			guidedMarkups[std::make_pair(joint.markup.side, joint.markup.usage)] = joint.name;
		}

		for (const std::string& name : guidedNames)
		{
			MObject oNode;
			if (DagUtils::getMObjectFromName(DagUtils::getAbsoluteName(namespaceName, name.c_str()), oNode) == MStatus::kSuccess
				&& !oNode.hasFn(MFn::kJoint))
			{
				report.addError(name, "a node named '" + name + "' that is not a joint already exists in the namespace '" + namespaceName.asChar()
					+ "', so the joint can't have its name");
			}
		}

		MStatus status;
		const MString absoluteNamespace = DagUtils::toAbsoluteNamespace(namespaceName);
		for (MItDag itDag(MItDag::kDepthFirst, MFn::kJoint, &status); status && !itDag.isDone(); itDag.next())
		{
			MDagPath jointPath;
			itDag.getPath(jointPath);
			if (jointPath.instanceNumber() != 0 || DagUtils::getAbsoluteNamespace(jointPath.node()) != absoluteNamespace)
			{
				continue;
			}
			const MObject oJoint = jointPath.node();
			bool hasMarkup = false;
			JointMarkup markup;
			if (!JointMarkupScene::readMarkup(oJoint, hasMarkup, markup))
			{
				hasMarkup = false;
			}
			const std::string name = DagUtils::getShortName(oJoint);
			if (!hasMarkup && guidedNames.count(name) == 0)
			{
				continue;
			}

			SkeletonJoint joint;
			joint.name = name;
			if (hasMarkup)
			{
				joint.markup = markup;
			}
			readParentSelector(oJoint, joint);
			const MFnDependencyNode fnJoint(oJoint);
			joint.rotateOrder = MPlug(oJoint, MPxTransform::rotateOrder).asShort();
			const MMatrix mLocal = DagUtils::getMatrixFromPlug(fnJoint.findPlug("matrix", false));
			for (unsigned int row = 0; row < 4; ++row)
			{
				for (unsigned int column = 0; column < 4; ++column)
				{
					joint.restLocal[row * 4 + column] = mLocal(row, column);
				}
			}
			outExisting.skeleton.joints.push_back(joint);
			outExisting.nodes[name] = oJoint;

			// A joint kept under another name with a (side, usage) a guide joint needs is a second joint with it.
			const auto needed = guidedMarkups.find(std::make_pair(markup.side, markup.usage));
			if (hasMarkup && needed != guidedMarkups.end() && needed->second != name)
			{
				report.addError(name, "has the markup " + formatJointSelector(JointSelector{ markup.side, markup.usage }) + " that the guide joint "
					+ needed->second + " needs. Rename, re-mark or delete it");
			}
		}
	}

	MStatus queueZeroRotate(const MObject& oJoint, MDagModifier& dagMod)
	{
		const MObject* rotateAttrs[3]{ &MPxTransform::rotateX, &MPxTransform::rotateY, &MPxTransform::rotateZ };
		for (const MObject* pAttr : rotateAttrs)
		{
			const MStatus status = dagMod.newPlugValueMAngle(MPlug(oJoint, *pAttr), MAngle(0.0));
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		return MStatus::kSuccess;
	}

	// The DAG parent to hang children on when their own parent is deleted: the nearest one that is kept. kNullObj is the world.
	MObject nearestKeptParent(const MObject& oNode, const std::set<std::string>& deleted)
	{
		MObject oParent = MFnDagNode(oNode).parent(0);
		while (oParent.hasFn(MFn::kJoint) && deleted.count(DagUtils::getShortName(oParent)) != 0)
		{
			oParent = MFnDagNode(oParent).parent(0);
		}
		return oParent.hasFn(MFn::kWorld) ? MObject::kNullObj : oParent;
	}
}

void SkeletonScene::compareToScene(const Skeleton& skeleton, const MString& namespaceName, GuideBuild::Changes& outChanges, ValidationReport& report)
{
	ExistingJoints existing;
	collectExisting(skeleton, namespaceName, existing, report);
	outChanges = GuideBuild::compareSkeletons(existing.skeleton, skeleton, SkeletonFileFormat::RestGrid);
}

MStatus SkeletonScene::updateSkeleton(
	const Skeleton& skeleton,
	const MString& namespaceName,
	bool removeUnguided,
	MDagModifier& dagMod,
	MObjectArray& oOutJoints,
	GuideBuild::Changes& outChanges,
	ValidationReport& report)
{
	MStatus status;
	const std::size_t errorCount = report.errors.size();
	ExistingJoints existing;
	collectExisting(skeleton, namespaceName, existing, report);
	if (report.errors.size() != errorCount)
	{
		return MStatus::kFailure;
	}
	outChanges = GuideBuild::compareSkeletons(existing.skeleton, skeleton, SkeletonFileFormat::RestGrid);

	const std::size_t count = skeleton.joints.size();
	std::vector<MObject> oJoints(count);
	std::vector<char> isNew(count, 0);
	for (const std::size_t index : skeletonParentsFirst(skeleton))
	{
		const SkeletonJoint& joint = skeleton.joints[index];
		const auto found = existing.nodes.find(joint.name);
		if (found != existing.nodes.end())
		{
			oJoints[index] = found->second;
			continue;
		}
		MObject oParent;
		if (joint.hasParent)
		{
			oParent = oJoints[static_cast<std::size_t>(findSkeletonJoint(skeleton, joint.parent))];
		}
		oJoints[index] = dagMod.createNode(MayaNodeType::Joint, oParent, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.renameNode(oJoints[index], joint.name.c_str());
		CHECK_MSTATUS_AND_RETURN_IT(status);
		isNew[index] = 1;
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// renameNode makes a clashing name unique, and a renamed joint is another skeleton, so a clash undoes everything.
	for (std::size_t i = 0; i < count; ++i)
	{
		if (isNew[i] != 0 && DagUtils::getShortName(oJoints[i]) != skeleton.joints[i].name)
		{
			dagMod.undoIt();
			report.addError(skeleton.joints[i].name, "a node with this name already exists in the namespace '" + std::string(namespaceName.asChar())
				+ "', so the joint can't have it");
			return MStatus::kFailure;
		}
	}

	for (std::size_t i = 0; i < count; ++i)
	{
		const SkeletonJoint& joint = skeleton.joints[i];
		status = queueJointRest(oJoints[i], joint, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (isNew[i] == 0)
		{
			status = queueZeroRotate(oJoints[i], dagMod);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			if (joint.hasParent)
			{
				const MObject oTarget = oJoints[static_cast<std::size_t>(findSkeletonJoint(skeleton, joint.parent))];
				const MObject oCurrentParent = MFnDagNode(oJoints[i]).parent(0);
				if (MFnDagNode(oCurrentParent).fullPathName() != MFnDagNode(oTarget).fullPathName())
				{
					status = dagMod.reparentNode(oJoints[i], oTarget);
					CHECK_MSTATUS_AND_RETURN_IT(status);
				}
			}
		}
		if (!MFnDependencyNode(oJoints[i]).hasAttribute(RigAttr::JointMarkup))
		{
			MObject oMarkupAttr;
			status = JointMarkupScene::queueAddMarkupAttribute(oJoints[i], dagMod, oMarkupAttr);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}

	if (removeUnguided)
	{
		const std::set<std::string> deleted(outChanges.unguided.begin(), outChanges.unguided.end());
		std::map<std::string, bool> guidedHasParent;
		for (const SkeletonJoint& joint : skeleton.joints)
		{
			guidedHasParent[joint.name] = joint.hasParent;
		}
		for (const std::string& name : outChanges.unguided)
		{
			const MObject oNode = existing.nodes.at(name);
			const MObject oKept = nearestKeptParent(oNode, deleted);
			const MFnDagNode fnNode(oNode);
			for (unsigned int c = 0; c < fnNode.childCount(); ++c)
			{
				const MObject oChild = fnNode.child(c);
				const std::string childName = DagUtils::getShortName(oChild);
				const auto guidedChild = guidedHasParent.find(childName);
				// A guide joint with a parent is moved under that parent above. Everything else moves up.
				if (!oChild.hasFn(MFn::kTransform) || deleted.count(childName) != 0 || (guidedChild != guidedHasParent.end() && guidedChild->second))
				{
					continue;
				}
				status = dagMod.reparentNode(oChild, oKept);
				CHECK_MSTATUS_AND_RETURN_IT(status);
			}
			status = dagMod.deleteNode(oNode);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	for (std::size_t i = 0; i < count; ++i)
	{
		const MPlug pMarkup = MFnDependencyNode(oJoints[i]).findPlug(RigAttr::JointMarkup, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = dagMod.newPlugValueString(pMarkup, serializeJointMarkup(skeleton.joints[i].markup).c_str());
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutJoints.clear();
	for (const MObject& oJoint : oJoints)
	{
		oOutJoints.append(oJoint);
	}
	return MStatus::kSuccess;
}
