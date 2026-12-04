#include "maya/shared/GuideScene.h"
#include "core/Constants.h"
#include "core/ControlShapes.h"
#include "core/GuideCurve.h"
#include "core/RigTemplateValidation.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/nodes/RigDrawNode.h"
#include "maya/nodes/RigGuideNode.h"
#include "maya/shared/Utilities.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

#include <maya/MDagMessage.h>
#include <maya/MDagPath.h>
#include <maya/MEventMessage.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnTransform.h>
#include <maya/MItDependencyNodes.h>
#include <maya/MMatrix.h>
#include <maya/MMessage.h>
#include <maya/MObjectHandle.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MSelectionList.h>

namespace
{
	constexpr const char* kSideNames[3]{ SideNames::Center, SideNames::Left, SideNames::Right };

	// A guide's drawing is sized from the pins' display size: its axes are this fraction of it, so joint axes read smaller than
	// the pins they hang from.
	constexpr double kDrawSizeFraction{ 0.9 };

	// The side's value in the node's guideSide enum, which follows kSideNames.
	short sideIndex(const std::string& side)
	{
		for (short i = 0; i < 3; ++i)
		{
			if (side == kSideNames[i])
			{
				return i;
			}
		}
		return 0;
	}

	MPlug plugOf(const MObject& oNode, const char* name)
	{
		return MFnDependencyNode(oNode).findPlug(name, false);
	}

	std::string guideNameOf(const MObject& oGuideNode)
	{
		return plugOf(oGuideNode, GuideNodeAttr::GuideName).asString().asChar();
	}

	bool nodeExists(const std::string& name)
	{
		MSelectionList selection;
		return selection.add(name.c_str()) == MStatus::kSuccess;
	}

	// The guide's own settings from its node, in the fields each kind uses, so a guide read from the scene is the guide that
	// was made.
	void readSettings(const MObject& oGuideNode, Guide& guide)
	{
		guide.name = guideNameOf(oGuideNode);
		guide.kind = static_cast<GuideKind>(plugOf(oGuideNode, GuideNodeAttr::Kind).asShort());
		guide.side = kSideNames[std::min<short>(std::max<short>(plugOf(oGuideNode, GuideNodeAttr::Side).asShort(), 0), 2)];
		guide.isMirrored = plugOf(oGuideNode, GuideNodeAttr::Mirror).asBool();
		guide.isExported = plugOf(oGuideNode, GuideNodeAttr::Export).asBool();
		guide.isSkinned = guide.kind == GuideKind::Marker ? true : plugOf(oGuideNode, GuideNodeAttr::Skin).asBool();
		if (guide.kind == GuideKind::Chain)
		{
			guide.jointCount = plugOf(oGuideNode, GuideNodeAttr::JointCount).asInt();
			guide.isPlanar = plugOf(oGuideNode, GuideNodeAttr::Planar).asBool();
			guide.placement = plugOf(oGuideNode, GuideNodeAttr::Placement).asShort() == static_cast<short>(GuidePlacement::Curve) ? GuidePlacement::Curve : GuidePlacement::Pins;
			if (guide.placement == GuidePlacement::Curve)
			{
				guide.shapeCount = plugOf(oGuideNode, GuideNodeAttr::ShapeCount).asInt();
				guide.isStretched = plugOf(oGuideNode, GuideNodeAttr::Stretch).asBool();
				guide.spacing = plugOf(oGuideNode, GuideNodeAttr::Spacing).asShort() == static_cast<short>(GuideSpacing::Ends) ? GuideSpacing::Ends : GuideSpacing::Even;
				guide.segmentLengths = guideSegmentLengthsFromText(plugOf(oGuideNode, GuideNodeAttr::SegmentLengths).asString().asChar());
			}
		}
		if (guide.kind == GuideKind::Limb)
		{
			guide.endOrient = static_cast<GuideEndOrient>(plugOf(oGuideNode, GuideNodeAttr::EndOrient).asShort());
			guide.hasFootJoints = plugOf(oGuideNode, GuideNodeAttr::FootJoints).asBool();
		}
		if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
		{
			const nlohmann::json names = nlohmann::json::parse(plugOf(oGuideNode, GuideNodeAttr::JointNames).asString().asChar(), nullptr, false);
			if (names.is_array())
			{
				for (const nlohmann::json& name : names)
				{
					if (name.is_string())
					{
						guide.jointNames.push_back(name.get<std::string>());
					}
				}
			}
		}
	}

	// How a pin draws. A pin the solve reads the rotation of shows its axes, as a frame. Any other gives only a position, so it is
	// a small white sphere: the joints the guide solves are the drawing that should stand out.
	constexpr double kPointFraction{ 0.2 };
	constexpr float kPointColor[3]{ 1.0f, 1.0f, 1.0f };

	MStatus queuePinDisplay(const MObject& oPin, bool isFrame, double displaySize, MDagModifier& dagMod)
	{
		const double size = isFrame ? displaySize : displaySize * kPointFraction;
		MMatrix mSize;
		mSize(0, 0) = size;
		mSize(1, 1) = size;
		mSize(2, 2) = size;
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oPin, RigControlNode::aShapeType), static_cast<short>(isFrame ? ShapeType::Axis : ShapeType::Sphere)));
		MPlug pShapeTransform(oPin, RigControlNode::aShapeTransform);
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pShapeTransform, mSize, dagMod));
		if (!isFrame)
		{
			MPlug pColor(oPin, RigControlNode::aWireColor);
			for (unsigned int channel = 0; channel < 3; ++channel)
			{
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pColor.child(channel), kPointColor[channel]));
			}
		}
		return MStatus::kSuccess;
	}

	// The node a first pin or a pin plug is fed from, or a null object.
	MObject sourceNode(const MPlug& pPlug)
	{
		const MPlug pSource = pPlug.source();
		return pSource.isNull() ? MObject() : pSource.node();
	}
}

std::string GuideScene::pinNodeName(const Guide& guide, std::size_t pinIndex)
{
	return pinIndex == 0 ? guide.name : guide.name + "_" + guide.pins[pinIndex].name;
}

std::string GuideScene::anchorNodeName(const std::string& guideName, int joint)
{
	return guideName + "_anchor" + std::to_string(joint);
}

std::string GuideScene::solverNodeName(const std::string& guideName)
{
	return guideName + "_solver";
}

std::string GuideScene::drawNodeName(const std::string& guideName)
{
	return guideName + "_draw";
}

MStatus GuideScene::findGuideNodes(MObjectArray& oOutNodes)
{
	MStatus status;
	oOutNodes.clear();
	MItDependencyNodes it(MFn::kPluginDependNode, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (; !it.isDone(); it.next())
	{
		const MObject oNode = it.thisNode();
		if (MFnDependencyNode(oNode).typeId() == RigGuideNode::id)
		{
			oOutNodes.append(oNode);
		}
	}
	return MStatus::kSuccess;
}

MObject GuideScene::findGuideNode(const std::string& guideName)
{
	MObjectArray oNodes;
	if (!findGuideNodes(oNodes))
	{
		return MObject();
	}
	for (unsigned int i = 0; i < oNodes.length(); ++i)
	{
		if (guideNameOf(oNodes[i]) == guideName)
		{
			return oNodes[i];
		}
	}
	return MObject();
}

MObject GuideScene::findAnchor(const MObject& oGuideNode, int joint)
{
	if (joint < 0)
	{
		return MObject();
	}
	const MPlug pAnchors = plugOf(oGuideNode, GuideNodeAttr::AnchorMatrix);
	const MPlug pElement = pAnchors.elementByLogicalIndex(static_cast<unsigned int>(joint));
	MPlugArray destinations;
	pElement.destinations(destinations);
	for (unsigned int i = 0; i < destinations.length(); ++i)
	{
		const MObject oDestination = destinations[i].node();
		if (oDestination.hasFn(MFn::kTransform))
		{
			return oDestination;
		}
	}
	return MObject();
}

int GuideScene::anchorCount(const MObject& oGuideNode)
{
	int count = 0;
	while (!findAnchor(oGuideNode, count).isNull())
	{
		++count;
	}
	return count;
}

bool GuideScene::findAnchorOwner(const MObject& oAnchor, MObject& oOutGuideNode, int& outJoint)
{
	if (oAnchor.isNull() || !oAnchor.hasFn(MFn::kTransform))
	{
		return false;
	}
	const MPlug pSource = MFnDependencyNode(oAnchor).findPlug("offsetParentMatrix", false).source();
	if (pSource.isNull() || !pSource.isElement() || MFnDependencyNode(pSource.node()).typeId() != RigGuideNode::id)
	{
		return false;
	}
	oOutGuideNode = pSource.node();
	outJoint = static_cast<int>(pSource.logicalIndex());
	return true;
}

bool GuideScene::findAnchorByName(const std::string& text, MObject& oOutAnchor, bool& outIsEnd, std::string& outError)
{
	const std::size_t dot = text.rfind('.');
	if (dot == std::string::npos || dot == 0 || dot + 1 == text.size())
	{
		outError = "'" + text + "' is not a joint of a guide: write it as <guide>.<joint index> or <guide>.end";
		return false;
	}
	const std::string guideName = text.substr(0, dot);
	const std::string jointText = text.substr(dot + 1);
	outIsEnd = jointText == "end";
	if (!outIsEnd && jointText.find_first_not_of("0123456789") != std::string::npos)
	{
		outError = "'" + jointText + "' in '" + text + "' is neither a joint index nor 'end'";
		return false;
	}

	const MObject oGuideNode = findGuideNode(guideName);
	if (oGuideNode.isNull())
	{
		outError = "no guide named '" + guideName + "' is in the scene";
		return false;
	}
	const int joint = outIsEnd ? static_cast<int>(plugOf(oGuideNode, GuideNodeAttr::AnchorMatrix).numConnectedElements()) - 1 : std::stoi(jointText);
	oOutAnchor = findAnchor(oGuideNode, joint);
	if (oOutAnchor.isNull())
	{
		outError = "guide '" + guideName + "' has no joint '" + jointText + "' to hang a guide from";
		return false;
	}
	return true;
}

std::vector<double> GuideScene::evenSegmentLengths(const MObject& oGuideNode, int jointCount)
{
	Guide guide;
	readSettings(oGuideNode, guide);
	if (guide.kind != GuideKind::Chain || guide.placement != GuidePlacement::Curve)
	{
		return {};
	}
	const MPlug pPins = plugOf(oGuideNode, GuideNodeAttr::PinMatrix);
	std::vector<VectorMath::Vec3> shape;
	for (int i = 0; i < guide.shapeCount; ++i)
	{
		const MPlug pPin = pPins.elementByLogicalIndex(static_cast<unsigned int>(i));
		shape.push_back(VectorMath::origin(MathUtils::toMat4(DagUtils::getMatrixFromPlug(pPin))));
	}
	// The pins are in scene units: the file's lengths are the set's scale smaller.
	const double scale = VectorMath::length(VectorMath::row(MathUtils::toMat4(DagUtils::getMatrixFromPlug(pPins.elementByLogicalIndex(0))), 0));
	std::vector<double> lengths = GuideCurve::evenSegmentLengths(shape, jointCount);
	for (double& length : lengths)
	{
		length /= scale;
	}
	return lengths;
}

MStatus GuideScene::createGuides(
	const GuideSet& set,
	const MObject& oUnder,
	bool isUnderEnd,
	double displaySize,
	MDagModifier& dagMod,
	MObjectArray& oOutFirstPins,
	ValidationReport& report)
{
	MStatus status;
	const std::size_t errorCount = report.errors.size();
	validateGuides(set, report, !oUnder.isNull());
	for (const Guide& guide : set.guides)
	{
		std::vector<std::string> names{ solverNodeName(guide.name), drawNodeName(guide.name), drawNodeName(guide.name) + "Shape" };
		for (std::size_t p = 0; p < guide.pins.size(); ++p)
		{
			names.push_back(pinNodeName(guide, p));
		}
		for (int j = 0; j < guideJointCount(guide); ++j)
		{
			names.push_back(anchorNodeName(guide.name, j));
		}
		for (const std::string& name : names)
		{
			if (nodeExists(name))
			{
				report.addError(guide.name, "a node named '" + name + "' already exists. Load the guides under another name");
			}
		}
	}
	if (report.errors.size() != errorCount)
	{
		return MStatus::kFailure;
	}

	// Parents before the guides that hang from them.
	std::vector<std::size_t> order;
	std::vector<char> isPlaced(set.guides.size(), 0);
	while (order.size() < set.guides.size())
	{
		for (std::size_t i = 0; i < set.guides.size(); ++i)
		{
			const Guide& guide = set.guides[i];
			const int parentIndex = guide.parent ? findGuide(set, guide.parent->guide) : -1;
			if (!isPlaced[i] && (parentIndex < 0 || isPlaced[static_cast<std::size_t>(parentIndex)]))
			{
				isPlaced[i] = 1;
				order.push_back(i);
			}
		}
	}

	MObject oRoot;
	bool isNewRoot = false;
	if (!DagUtils::getMObjectFromName(SetRootName, oRoot) || oRoot.isNull())
	{
		oRoot = dagMod.createNode("transform", MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oRoot, SetRootName));
		isNewRoot = true;
	}

	struct Created
	{
		std::vector<MObject> pins;
		std::vector<MObject> anchors;
		MObject oSolver;
		MObject oDrawTransform;
		MObject oDraw;   // the rigDraw shape under it
	};
	std::vector<Created> created(set.guides.size());
	for (const std::size_t i : order)
	{
		const Guide& guide = set.guides[i];
		Created& nodes = created[i];
		for (std::size_t p = 0; p < guide.pins.size(); ++p)
		{
			const MObject oPin = dagMod.createNode(RigControlNode::id, MObject::kNullObj, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oPin, pinNodeName(guide, p).c_str()));
			if (p > 0)
			{
				// A joint's roll pin hangs under the shared roll pin, so its matrix is the offset from it.
				const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
				const bool isJointRoll = guideHasJointRollPins(guide) && p > sharedRoll;
				const MObject& oPinParent = isJointRoll ? nodes.pins[sharedRoll] : nodes.pins[0];
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.reparentNode(oPin, oPinParent));
			}
			nodes.pins.push_back(oPin);
		}
		for (int j = 0; j < guideJointCount(guide); ++j)
		{
			const MObject oAnchor = dagMod.createNode("transform", nodes.pins[0], &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oAnchor, anchorNodeName(guide.name, j).c_str()));
			nodes.anchors.push_back(oAnchor);
		}
		nodes.oSolver = dagMod.MDGModifier::createNode(RigGuideNode::id, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oSolver, solverNodeName(guide.name).c_str()));

		// The guide's drawing hangs under the set root, so deleting the set deletes it. Its plugs are world space, so where it
		// hangs does not move what it draws.
		nodes.oDrawTransform = dagMod.createNode("transform", oRoot, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oDrawTransform, drawNodeName(guide.name).c_str()));
		nodes.oDraw = dagMod.createNode(RigDrawNode::id, nodes.oDrawTransform, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oDraw, (drawNodeName(guide.name) + "Shape").c_str()));

		MObject oParent = oUnder.isNull() ? oRoot : oUnder;
		if (guide.parent)
		{
			const int parentIndex = findGuide(set, guide.parent->guide);
			const Guide& parentGuide = set.guides[static_cast<std::size_t>(parentIndex)];
			const int joint = guide.parent->joint == kEndJoint ? guideJointCount(parentGuide) - 1 : guide.parent->joint;
			oParent = created[static_cast<std::size_t>(parentIndex)].anchors[static_cast<std::size_t>(joint)];
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.reparentNode(nodes.pins[0], oParent));
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The nodes exist: their values, the wiring, and the children's flags on their parents' joints.
	if (isNewRoot)
	{
		for (const char* scaleName : { "scaleX", "scaleY", "scaleZ" })
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(MFnDependencyNode(oRoot).findPlug(scaleName, false), set.scale));
		}
		// Only the scale is the user's: the solve works in the root's space, with the root at the origin.
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(oRoot, dagMod, { "sx", "sy", "sz" }));
	}

	std::vector<std::vector<char>> hasChild(set.guides.size());
	for (std::size_t i = 0; i < set.guides.size(); ++i)
	{
		hasChild[i].assign(static_cast<std::size_t>(guideJointCount(set.guides[i])), 0);
	}
	for (const Guide& guide : set.guides)
	{
		if (guide.parent && guide.kind != GuideKind::Marker)
		{
			const int parentIndex = findGuide(set, guide.parent->guide);
			const Guide& parentGuide = set.guides[static_cast<std::size_t>(parentIndex)];
			const int joint = guide.parent->joint == kEndJoint ? guideJointCount(parentGuide) - 1 : guide.parent->joint;
			hasChild[static_cast<std::size_t>(parentIndex)][static_cast<std::size_t>(joint)] = 1;
		}
	}
	MObject oUnderNode;
	int underJoint = 0;
	if (!oUnder.isNull() && findAnchorOwner(oUnder, oUnderNode, underJoint))
	{
		// A marker hangs from a joint without making it a parent: only a guide that makes joints takes its leaf rule away.
		const bool isJointGuideUnder = std::any_of(set.guides.begin(), set.guides.end(), [](const Guide& guide)
		{
			return !guide.parent && guide.kind != GuideKind::Marker;
		});
		if (isJointGuideUnder)
		{
			const MPlug pHasChild = MPlug(oUnderNode, RigGuideNode::aJointHasChild).elementByLogicalIndex(static_cast<unsigned int>(underJoint));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(pHasChild, true));
		}
	}

	for (std::size_t i = 0; i < set.guides.size(); ++i)
	{
		const Guide& guide = set.guides[i];
		const Created& nodes = created[i];
		const MObject& oSolver = nodes.oSolver;

		const bool isChain = guide.kind == GuideKind::Chain;
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aGuideName), guide.name.c_str()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aKind), static_cast<short>(guide.kind)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aSide), sideIndex(guide.side)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aMirror), guide.isMirrored));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aExport), guide.isExported));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aSkin), guide.isSkinned));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aJointCount), isChain ? guide.jointCount : 1));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aPlanar), guide.isPlanar));
		if (isChain)
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aPlacement), static_cast<short>(guide.placement)));
			if (guide.placement == GuidePlacement::Curve)
			{
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aShapeCount), guide.shapeCount));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aStretch), guide.isStretched));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aSpacing), static_cast<short>(guide.spacing)));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aSegmentLengths), guideSegmentLengthsText(guide.segmentLengths).c_str()));
			}
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aEndOrient), static_cast<short>(guide.endOrient)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aFootJoints), guide.hasFootJoints));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aJointNames), nlohmann::json(guide.jointNames).dump().c_str()));
		const bool isParentEnd = guide.parent ? guide.parent->joint == kEndJoint : (!oUnder.isNull() && isUnderEnd);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aParentIsEnd), isParentEnd));
		for (std::size_t j = 0; j < hasChild[i].size(); ++j)
		{
			if (hasChild[i][j])
			{
				const MPlug pHasChild = MPlug(oSolver, RigGuideNode::aJointHasChild).elementByLogicalIndex(static_cast<unsigned int>(j));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(pHasChild, true));
			}
		}

		for (std::size_t p = 0; p < nodes.pins.size(); ++p)
		{
			const MObject& oPin = nodes.pins[p];
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueSetLocalTransform(oPin, MathUtils::toMMatrix(guide.pins[p].matrix), dagMod));
			CHECK_MSTATUS_AND_RETURN_IT(queuePinDisplay(oPin, guidePinUsesRotation(guide, p), displaySize, dagMod));

			const MPlug pWorld = MFnDagNode(oPin).findPlug("worldMatrix", false).elementByLogicalIndex(0);
			const MPlug pPinMatrix = MPlug(oSolver, RigGuideNode::aPinMatrix).elementByLogicalIndex(static_cast<unsigned int>(p));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pWorld, pPinMatrix));
		}
		const MPlug pParentMatrix = MFnDagNode(nodes.pins[0]).findPlug("parentMatrix", false).elementByLogicalIndex(0);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pParentMatrix, MPlug(oSolver, RigGuideNode::aParentMatrix)));

		for (std::size_t j = 0; j < nodes.anchors.size(); ++j)
		{
			const MPlug pAnchorMatrix = MPlug(oSolver, RigGuideNode::aAnchorMatrix).elementByLogicalIndex(static_cast<unsigned int>(j));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pAnchorMatrix, MFnDependencyNode(nodes.anchors[j]).findPlug("offsetParentMatrix", false)));
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(nodes.anchors[j], dagMod));
		}

		// The drawing: a frame per joint (a marker's one frame is element 0 of jointMatrix too), and the solver's lists.
		const MObject& oDraw = nodes.oDraw;
		const unsigned int frameCount = guide.kind == GuideKind::Marker ? 1u : static_cast<unsigned int>(guideJointCount(guide));
		for (unsigned int f = 0; f < frameCount; ++f)
		{
			const MPlug pJointMatrix = MPlug(oSolver, RigGuideNode::aJointMatrix).elementByLogicalIndex(f);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pJointMatrix, MPlug(oDraw, RigDrawNode::aFrameMatrix).elementByLogicalIndex(f)));
		}
		const std::pair<const MObject*, const MObject*> lists[]
		{
			{ &RigGuideNode::aFrameParent, &RigDrawNode::aFrameParent },
			{ &RigGuideNode::aFrameAxesOnly, &RigDrawNode::aFrameAxesOnly },
			{ &RigGuideNode::aLineEnds, &RigDrawNode::aLineEnds },
			{ &RigGuideNode::aLineColors, &RigDrawNode::aLineColors },
			{ &RigGuideNode::aPlanePoints, &RigDrawNode::aPlanePoints },
			{ &RigGuideNode::aPlaneSizes, &RigDrawNode::aPlaneSizes },
			{ &RigGuideNode::aRingPoints, &RigDrawNode::aRingPoints },
			{ &RigGuideNode::aRingColors, &RigDrawNode::aRingColors }
		};
		for (const auto& [oFrom, oTo] : lists)
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(oSolver, *oFrom), MPlug(oDraw, *oTo)));
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(MPlug(oDraw, RigDrawNode::aSize), displaySize * kDrawSizeFraction));
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(nodes.oDrawTransform, dagMod));
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutFirstPins.clear();
	for (const Created& nodes : created)
	{
		oOutFirstPins.append(nodes.pins[0]);
	}
	return MStatus::kSuccess;
}

MStatus GuideScene::readGuides(GuideSet& outSet, ValidationReport& report)
{
	MStatus status;
	GuideSet set;
	const std::size_t errorCount = report.errors.size();

	refreshParentFlags();

	MObject oRoot;
	if (DagUtils::getMObjectFromName(SetRootName, oRoot) && !oRoot.isNull())
	{
		set.scale = MFnDependencyNode(oRoot).findPlug("scaleX", false).asDouble();
	}

	MObjectArray oNodes;
	status = findGuideNodes(oNodes);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (unsigned int n = 0; n < oNodes.length(); ++n)
	{
		const MObject& oNode = oNodes[n];
		Guide guide;
		readSettings(oNode, guide);
		const std::string where = "guide '" + guide.name + "'";

		// The pins, from what feeds the solver: a pin's matrix is relative to its DAG parent, which is the first pin for every
		// pin but the first, as the file has it.
		const MPlug pPins = plugOf(oNode, GuideNodeAttr::PinMatrix);
		MObject oFirstPin;
		bool isComplete = true;
		const std::vector<std::string> pinNames = guidePinNames(guide);
		for (std::size_t p = 0; p < pinNames.size(); ++p)
		{
			const MObject oPin = sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(p)));
			if (oPin.isNull() || !oPin.hasFn(MFn::kTransform))
			{
				report.addError(where, "pin '" + pinNames[p] + "' is not connected to a pin transform");
				isComplete = false;
				continue;
			}
			if (p == 0)
			{
				oFirstPin = oPin;
			}
			GuidePin pin;
			pin.name = pinNames[p];
			pin.matrix = MathUtils::toArray(MFnTransform(oPin).transformation().asMatrix());
			guide.pins.push_back(pin);
		}
		if (!isComplete)
		{
			continue;
		}

		const MFnDagNode fnFirstPin(oFirstPin);
		const MObject oParent = fnFirstPin.parent(0);
		MObject oOwner;
		int joint = 0;
		if (oParent.hasFn(MFn::kWorld) || (!oRoot.isNull() && MObjectHandle(oParent) == MObjectHandle(oRoot)))
		{
			if (oParent.hasFn(MFn::kWorld))
			{
				report.addWarning(where, "its first pin is not under " + std::string(SetRootName) + ", so it is saved as a root guide");
			}
		}
		else if (findAnchorOwner(oParent, oOwner, joint))
		{
			const int lastJoint = static_cast<int>(plugOf(oOwner, GuideNodeAttr::AnchorMatrix).numConnectedElements()) - 1;
			const bool isEnd = plugOf(oNode, GuideNodeAttr::ParentIsEnd).asBool() && joint == lastJoint;
			guide.parent = GuideParent{ guideNameOf(oOwner), isEnd ? kEndJoint : joint };
		}
		else
		{
			report.addWarning(where, "its first pin hangs under '" + std::string(MFnDagNode(oParent).partialPathName().asChar())
				+ "', which is neither " + SetRootName + " nor a guide's joint anchor, so it is saved as a root guide");
		}
		set.guides.push_back(guide);
	}
	if (report.errors.size() != errorCount)
	{
		return MStatus::kFailure;
	}

	sortGuides(set);
	validateGuides(set, report);
	if (report.errors.size() != errorCount)
	{
		return MStatus::kFailure;
	}
	outSet = set;
	return MStatus::kSuccess;
}

namespace
{
	// What a resize changes. The shape pins are the pins before the roll pin: a pins chain has one per joint, a curve chain its
	// shapeCount.
	struct Resize
	{
		int shapeCount = 0;
		int jointCount = 0;
		std::vector<std::pair<int, std::array<double, 16>>> pinValues;   // a shape pin's new matrix in the first pin's space
		std::vector<int> jointMap;                                       // each old joint's new index, for the guides under it
		std::vector<double> segmentLengths;                              // the new lengths of a curve chain, when they change
		// A non-planar chain's joint roll pins stay as nodes, one per joint, like the shape pins: a joint that moves up or down
		// takes its roll offset from the pin it came from (newJoint, oldJoint), and an inserted joint starts at no offset.
		std::vector<std::pair<int, int>> rollCopies;
		std::vector<int> rollResets;
	};

	std::vector<MObject> childrenOf(const MObject& oParent)
	{
		const MFnDagNode fnParent(oParent);
		std::vector<MObject> children;
		for (unsigned int c = 0; c < fnParent.childCount(); ++c)
		{
			children.push_back(fnParent.child(c));
		}
		return children;
	}

	bool hasNull(const std::vector<MObject>& objects)
	{
		for (const MObject& oObject : objects)
		{
			if (oObject.isNull())
			{
				return true;
			}
		}
		return false;
	}

	// The rigGuide node a first pin feeds, or a null object.
	MObject guideNodeOfPin(const MObject& oPin)
	{
		MPlugArray destinations;
		MFnDagNode(oPin).findPlug("worldMatrix", false).elementByLogicalIndex(0).destinations(destinations);
		for (unsigned int i = 0; i < destinations.length(); ++i)
		{
			if (MFnDependencyNode(destinations[i].node()).typeId() == RigGuideNode::id)
			{
				return destinations[i].node();
			}
		}
		return MObject();
	}

	// A shape pin's matrix in the first pin's space. The first pin is that space's origin.
	std::array<double, 16> pinSpaceMatrix(const MObject& oPin, bool isFirst)
	{
		return isFirst ? MathUtils::toArray(MMatrix()) : MathUtils::toArray(MFnTransform(oPin).transformation().asMatrix());
	}

	// The matrix with its translation replaced.
	std::array<double, 16> withTranslation(std::array<double, 16> matrix, double x, double y, double z)
	{
		matrix[12] = x;
		matrix[13] = y;
		matrix[14] = z;
		return matrix;
	}

	bool isChainOf(const Guide& guide, int count, std::string& outError)
	{
		if (guide.kind != GuideKind::Chain)
		{
			outError = "'" + guide.name + "' is not a chain";
			return false;
		}
		if (count < 1)
		{
			outError = "a chain keeps at least one joint";
			return false;
		}
		return true;
	}

	// Makes the nodes a resize needs, moves what hangs from the joints, removes the nodes it drops, then sets the values and the
	// wiring, as createGuides does. Everything queues on dagMod, so one undo takes it back.
	bool resizeGuide(const MObject& oSolver, const Guide& guide, const Resize& resize, MDagModifier& dagMod, std::string& outError)
	{
		MStatus status;
		const int oldShape = guideShapePinCount(guide);
		const int oldJoint = guide.jointCount;
		const MPlug pPins = plugOf(oSolver, GuideNodeAttr::PinMatrix);

		std::vector<MObject> pins;
		for (int p = 0; p < oldShape; ++p)
		{
			pins.push_back(sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(p))));
		}
		const MObject oRoll = sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(oldShape)));
		std::vector<MObject> anchors;
		for (int j = 0; j < oldJoint; ++j)
		{
			anchors.push_back(GuideScene::findAnchor(oSolver, j));
		}
		// A non-planar chain's joint roll pins, after the shared roll pin, and the offsets they have now.
		const bool hasRolls = guideHasJointRollPins(guide);
		std::vector<MObject> rolls;
		std::vector<std::array<double, 16>> rollMatrices;
		for (int j = 0; hasRolls && j < oldJoint; ++j)
		{
			rolls.push_back(sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(oldShape + 1 + j))));
			if (rolls.back().isNull())
			{
				break;
			}
			rollMatrices.push_back(MathUtils::toArray(MFnTransform(rolls.back()).transformation().asMatrix()));
		}
		if (oRoll.isNull() || hasNull(pins) || hasNull(anchors) || hasNull(rolls))
		{
			outError = "'" + guide.name + "' is missing a pin or an anchor, so it can't be resized";
			return false;
		}
		MObject oDraw;
		{
			MPlugArray destinations;
			plugOf(oSolver, GuideNodeAttr::JointMatrix).elementByLogicalIndex(0).destinations(destinations);
			for (unsigned int i = 0; i < destinations.length(); ++i)
			{
				if (MFnDependencyNode(destinations[i].node()).typeId() == RigDrawNode::id)
				{
					oDraw = destinations[i].node();
				}
			}
		}
		const MObject oFirstPin = pins[0];
		const double displaySize = DagUtils::getMatrixFromPlug(MPlug(oFirstPin, RigControlNode::aShapeTransform))(0, 0);

		// Phase 1: the new pins and anchors.
		Guide newGuide = guide;
		newGuide.jointCount = resize.jointCount;
		newGuide.shapeCount = resize.shapeCount;
		newGuide.pins.clear();
		for (const std::string& pinName : guidePinNames(newGuide))
		{
			GuidePin pin;
			pin.name = pinName;
			newGuide.pins.push_back(pin);
		}
		for (int p = oldShape; p < resize.shapeCount; ++p)
		{
			const MObject oPin = dagMod.createNode(RigControlNode::id, MObject::kNullObj, &status);
			if (!status)
			{
				outError = "a pin could not be made";
				return false;
			}
			dagMod.renameNode(oPin, GuideScene::pinNodeName(newGuide, static_cast<std::size_t>(p)).c_str());
			dagMod.reparentNode(oPin, oFirstPin);
			pins.push_back(oPin);
		}
		for (int j = oldJoint; hasRolls && j < resize.jointCount; ++j)
		{
			const MObject oJointRoll = dagMod.createNode(RigControlNode::id, MObject::kNullObj, &status);
			if (!status)
			{
				outError = "a roll pin could not be made";
				return false;
			}
			dagMod.renameNode(oJointRoll, GuideScene::pinNodeName(newGuide, static_cast<std::size_t>(resize.shapeCount + 1 + j)).c_str());
			dagMod.reparentNode(oJointRoll, oRoll);
			rolls.push_back(oJointRoll);
		}
		for (int j = oldJoint; j < resize.jointCount; ++j)
		{
			const MObject oAnchor = dagMod.createNode("transform", oFirstPin, &status);
			if (!status)
			{
				outError = "an anchor could not be made";
				return false;
			}
			dagMod.renameNode(oAnchor, GuideScene::anchorNodeName(guide.name, j).c_str());
			anchors.push_back(oAnchor);
		}

		// Whatever hangs from a joint moves with it. A guide that hangs from the last joint whatever the count (parentIsEnd)
		// follows the last joint.
		std::vector<char> hasChild(static_cast<std::size_t>(resize.jointCount), 0);
		for (int j = 0; j < oldJoint; ++j)
		{
			for (const MObject& oChild : childrenOf(anchors[static_cast<std::size_t>(j)]))
			{
				const MObject oChildGuide = guideNodeOfPin(oChild);
				const bool isEnd = !oChildGuide.isNull() && j == oldJoint - 1 && plugOf(oChildGuide, GuideNodeAttr::ParentIsEnd).asBool();
				const int target = isEnd ? resize.jointCount - 1 : resize.jointMap[static_cast<std::size_t>(j)];
				if (target != j)
				{
					dagMod.reparentNode(oChild, anchors[static_cast<std::size_t>(target)]);
				}
				// A marker hangs from a joint without making it a parent.
				const bool isMarker = !oChildGuide.isNull() && plugOf(oChildGuide, GuideNodeAttr::Kind).asShort() == static_cast<short>(GuideKind::Marker);
				if (!isMarker)
				{
					hasChild[static_cast<std::size_t>(target)] = 1;
				}
			}
		}
		for (int j = resize.jointCount; j < oldJoint; ++j)
		{
			dagMod.deleteNode(anchors[static_cast<std::size_t>(j)]);
		}
		for (int p = resize.shapeCount; p < oldShape; ++p)
		{
			dagMod.deleteNode(pins[static_cast<std::size_t>(p)]);
		}
		for (int j = resize.jointCount; hasRolls && j < oldJoint; ++j)
		{
			dagMod.deleteNode(rolls[static_cast<std::size_t>(j)]);
		}
		status = dagMod.doIt();
		if (!status)
		{
			outError = "the nodes could not be changed";
			return false;
		}

		// Phase 2: the values and the wiring.
		for (int p = oldShape; p < resize.shapeCount; ++p)
		{
			const MObject& oPin = pins[static_cast<std::size_t>(p)];
			queuePinDisplay(oPin, guidePinUsesRotation(newGuide, static_cast<std::size_t>(p)), displaySize, dagMod);
		}
		for (const auto& [pin, matrix] : resize.pinValues)
		{
			DagUtils::queueSetLocalTransform(pins[static_cast<std::size_t>(pin)], MathUtils::toMMatrix(matrix), dagMod);
		}
		// The roll pin's plug is the one after the shape pins, so it moves when their number does.
		const auto pinPlug = [&](int index)
		{
			return pPins.elementByLogicalIndex(static_cast<unsigned int>(index));
		};
		const MPlug pRollWorld = MFnDagNode(oRoll).findPlug("worldMatrix", false).elementByLogicalIndex(0);
		// First, so no plug is asked to take a second source: the joint roll pins that stay move up or down with the shape pins.
		// The ones the resize deleted took their connections with them.
		for (int j = 0; hasRolls && oldShape != resize.shapeCount && j < std::min(oldJoint, resize.jointCount); ++j)
		{
			dagMod.disconnect(MFnDagNode(rolls[static_cast<std::size_t>(j)]).findPlug("worldMatrix", false).elementByLogicalIndex(0), pinPlug(oldShape + 1 + j));
		}
		if (resize.shapeCount != oldShape)
		{
			dagMod.disconnect(pRollWorld, pinPlug(oldShape));
			for (int p = oldShape; p < resize.shapeCount; ++p)
			{
				dagMod.connect(MFnDagNode(pins[static_cast<std::size_t>(p)]).findPlug("worldMatrix", false).elementByLogicalIndex(0), pinPlug(p));
			}
			dagMod.connect(pRollWorld, pinPlug(resize.shapeCount));
		}
		if (hasRolls)
		{
			// The joint roll pins' plugs follow the shared roll pin, so they move with the shape pins and come and go with the joints.
			const auto rollWorld = [&](int joint)
			{
				return MFnDagNode(rolls[static_cast<std::size_t>(joint)]).findPlug("worldMatrix", false).elementByLogicalIndex(0);
			};
			for (int j = 0; j < resize.jointCount; ++j)
			{
				if (j >= oldJoint)
				{
					queuePinDisplay(rolls[static_cast<std::size_t>(j)], true, displaySize, dagMod);
				}
				if (oldShape != resize.shapeCount || j >= oldJoint)
				{
					dagMod.connect(rollWorld(j), pinPlug(resize.shapeCount + 1 + j));
				}
			}
			for (const auto& [newJoint, oldJointIndex] : resize.rollCopies)
			{
				DagUtils::queueSetLocalTransform(rolls[static_cast<std::size_t>(newJoint)], MathUtils::toMMatrix(rollMatrices[static_cast<std::size_t>(oldJointIndex)]), dagMod);
			}
			for (const int joint : resize.rollResets)
			{
				DagUtils::queueSetLocalTransform(rolls[static_cast<std::size_t>(joint)], MMatrix(), dagMod);
			}
		}

		for (int j = oldJoint; j < resize.jointCount; ++j)
		{
			const MObject& oAnchor = anchors[static_cast<std::size_t>(j)];
			const MPlug pAnchorMatrix = MPlug(oSolver, RigGuideNode::aAnchorMatrix).elementByLogicalIndex(static_cast<unsigned int>(j));
			dagMod.connect(pAnchorMatrix, MFnDependencyNode(oAnchor).findPlug("offsetParentMatrix", false));
			DagUtils::queueLockAndHideTransform(oAnchor, dagMod);
			if (!oDraw.isNull())
			{
				dagMod.connect(MPlug(oSolver, RigGuideNode::aJointMatrix).elementByLogicalIndex(static_cast<unsigned int>(j)),
					MPlug(oDraw, RigDrawNode::aFrameMatrix).elementByLogicalIndex(static_cast<unsigned int>(j)));
			}
		}
		for (int j = resize.jointCount; j < oldJoint && !oDraw.isNull(); ++j)
		{
			// The element goes, not just its connection: an empty one would still draw an identity frame at the origin.
			dagMod.removeMultiInstance(MPlug(oDraw, RigDrawNode::aFrameMatrix).elementByLogicalIndex(static_cast<unsigned int>(j)), true);
		}

		if (resize.jointCount != oldJoint)
		{
			dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aJointCount), resize.jointCount);
		}
		if (guide.placement == GuidePlacement::Curve)
		{
			dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aShapeCount), resize.shapeCount);
			if (!resize.segmentLengths.empty())
			{
				dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aSegmentLengths), guideSegmentLengthsText(resize.segmentLengths).c_str());
			}
		}
		for (int j = 0; j < std::max(oldJoint, resize.jointCount); ++j)
		{
			const bool value = j < resize.jointCount && hasChild[static_cast<std::size_t>(j)];
			dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aJointHasChild).elementByLogicalIndex(static_cast<unsigned int>(j)), value);
		}
		status = dagMod.doIt();
		if (!status)
		{
			outError = "the values could not be set";
			return false;
		}
		return true;
	}

	// The guide of a node as a request reads it, and the shape pins' matrices in the first pin's space.
	bool readForResize(const MObject& oSolver, Guide& outGuide, std::vector<std::array<double, 16>>& outPins)
	{
		readSettings(oSolver, outGuide);
		const MPlug pPins = plugOf(oSolver, GuideNodeAttr::PinMatrix);
		outPins.clear();
		for (int p = 0; p < guideShapePinCount(outGuide); ++p)
		{
			const MObject oPin = sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(p)));
			if (oPin.isNull())
			{
				return false;
			}
			outPins.push_back(pinSpaceMatrix(oPin, p == 0));
		}
		return true;
	}

	std::vector<int> identityMap(int count)
	{
		std::vector<int> map(static_cast<std::size_t>(count));
		for (int j = 0; j < count; ++j)
		{
			map[static_cast<std::size_t>(j)] = j;
		}
		return map;
	}
}

void GuideScene::refreshParentFlags()
{
	MObjectArray oNodes;
	if (!findGuideNodes(oNodes))
	{
		return;
	}
	for (unsigned int n = 0; n < oNodes.length(); ++n)
	{
		const MObject& oNode = oNodes[n];
		const int count = anchorCount(oNode);
		const MPlug pHasChild = plugOf(oNode, GuideNodeAttr::JointHasChild);
		for (int j = 0; j < count; ++j)
		{
			bool hasChild = false;
			for (const MObject& oChild : childrenOf(findAnchor(oNode, j)))
			{
				// A marker hangs from a joint without making it a parent.
				const MObject oChildGuide = guideNodeOfPin(oChild);
				if (!oChildGuide.isNull() && plugOf(oChildGuide, GuideNodeAttr::Kind).asShort() != static_cast<short>(GuideKind::Marker))
				{
					hasChild = true;
				}
			}
			MPlug pElement = pHasChild.elementByLogicalIndex(static_cast<unsigned int>(j));
			if (pElement.asBool() != hasChild)
			{
				pElement.setBool(hasChild);
			}
		}

		// parentIsEnd means "hangs from the last joint whatever the count": it holds only while the guide is on that joint.
		const MObject oFirstPin = sourceNode(plugOf(oNode, GuideNodeAttr::PinMatrix).elementByLogicalIndex(0));
		bool isEnd = false;
		MObject oOwner;
		int joint = 0;
		if (!oFirstPin.isNull() && findAnchorOwner(MFnDagNode(oFirstPin).parent(0), oOwner, joint))
		{
			isEnd = plugOf(oNode, GuideNodeAttr::ParentIsEnd).asBool() && joint == anchorCount(oOwner) - 1;
		}
		MPlug pParentIsEnd = plugOf(oNode, GuideNodeAttr::ParentIsEnd);
		if (pParentIsEnd.asBool() != isEnd)
		{
			pParentIsEnd.setBool(isEnd);
		}
	}
}

namespace
{
	MCallbackId sParentWatch = 0;
	MCallbackId sIdleRefresh = 0;

	void onIdleRefresh(void*)
	{
		MMessage::removeCallback(sIdleRefresh);
		sIdleRefresh = 0;
		GuideScene::refreshParentFlags();
	}

	void onParentAdded(MDagPath& child, MDagPath&, void*)
	{
		const MObject oChild = child.node();
		if (sIdleRefresh == 0 && oChild.hasFn(MFn::kTransform) && !guideNodeOfPin(oChild).isNull())
		{
			sIdleRefresh = MEventMessage::addEventCallback("idle", onIdleRefresh);
		}
	}
}

void GuideScene::startParentWatch()
{
	MStatus status;
	sParentWatch = MDagMessage::addParentAddedCallback(onParentAdded, nullptr, &status);
	CHECK_MSTATUS(status);
}

void GuideScene::stopParentWatch()
{
	if (sIdleRefresh != 0)
	{
		MMessage::removeCallback(sIdleRefresh);
		sIdleRefresh = 0;
	}
	if (sParentWatch != 0)
	{
		MMessage::removeCallback(sParentWatch);
		sParentWatch = 0;
	}
}

bool GuideScene::setJointCount(const MObject& oGuideNode, int jointCount, MDagModifier& dagMod, std::string& outError)
{
	Guide guide;
	std::vector<std::array<double, 16>> pins;
	// A value typed into the jointCount attribute is put back first, outside the undo queue: the resize then records the
	// joint count the guide really has as the value to undo to, and undoing the typed edit lands on the same value.
	const int existing = anchorCount(oGuideNode);
	MPlug pJointCount = plugOf(oGuideNode, GuideNodeAttr::JointCount);
	if (existing > 0 && pJointCount.asInt() != existing && plugOf(oGuideNode, GuideNodeAttr::Kind).asShort() == static_cast<short>(GuideKind::Chain))
	{
		pJointCount.setInt(existing);
	}
	readSettings(oGuideNode, guide);
	const bool isCurve = guide.placement == GuidePlacement::Curve;
	if (!isChainOf(guide, jointCount, outError))
	{
		return false;
	}
	if (isCurve && jointCount < 2)
	{
		outError = "a curve chain keeps at least two joints";
		return false;
	}
	if (!readForResize(oGuideNode, guide, pins))
	{
		outError = "'" + guide.name + "' is missing a pin, so it can't be resized";
		return false;
	}
	if (jointCount == guide.jointCount)
	{
		return true;
	}

	Resize resize;
	resize.jointCount = jointCount;
	resize.shapeCount = isCurve ? guide.shapeCount : jointCount;
	for (int j = 0; j < guide.jointCount; ++j)
	{
		resize.jointMap.push_back(std::min(j, jointCount - 1));
	}
	if (isCurve)
	{
		resize.segmentLengths = evenSegmentLengths(oGuideNode, jointCount);
	}
	else
	{
		// Each new pin is one more step along the last segment.
		const std::size_t old = pins.size();
		const std::array<double, 16>& last = pins[old - 1];
		double step[3]{ DefaultPinSpacing, 0.0, 0.0 };
		if (old >= 2)
		{
			for (int axis = 0; axis < 3; ++axis)
			{
				step[axis] = last[static_cast<std::size_t>(12 + axis)] - pins[old - 2][static_cast<std::size_t>(12 + axis)];
			}
		}
		for (int p = static_cast<int>(old); p < jointCount; ++p)
		{
			const double n = static_cast<double>(p - static_cast<int>(old) + 1);
			resize.pinValues.emplace_back(p, withTranslation(last, last[12] + step[0] * n, last[13] + step[1] * n, last[14] + step[2] * n));
		}
	}
	return resizeGuide(oGuideNode, guide, resize, dagMod, outError);
}

bool GuideScene::insertPin(const MObject& oGuideNode, int index, MDagModifier& dagMod, std::string& outError)
{
	Guide guide;
	std::vector<std::array<double, 16>> pins;
	readSettings(oGuideNode, guide);
	if (!isChainOf(guide, 1, outError))
	{
		return false;
	}
	if (!readForResize(oGuideNode, guide, pins))
	{
		outError = "'" + guide.name + "' is missing a pin, so it can't be resized";
		return false;
	}
	const int count = static_cast<int>(pins.size());
	if (index < 0 || index >= count - 1)
	{
		outError = "there is no segment after pin " + std::to_string(index) + ": index must be from 0 to " + std::to_string(count - 2);
		return false;
	}

	Resize resize;
	const bool isCurve = guide.placement == GuidePlacement::Curve;
	resize.shapeCount = count + 1;
	resize.jointCount = isCurve ? guide.jointCount : count + 1;
	const std::array<double, 16>& before = pins[static_cast<std::size_t>(index)];
	const std::array<double, 16>& after = pins[static_cast<std::size_t>(index) + 1];
	resize.pinValues.emplace_back(index + 1, withTranslation(before, (before[12] + after[12]) * 0.5, (before[13] + after[13]) * 0.5, (before[14] + after[14]) * 0.5));
	for (int p = index + 2; p <= count; ++p)
	{
		resize.pinValues.emplace_back(p, pins[static_cast<std::size_t>(p) - 1]);
	}
	resize.jointMap = identityMap(guide.jointCount);
	if (!isCurve)
	{
		for (int j = index + 1; j < guide.jointCount; ++j)
		{
			resize.jointMap[static_cast<std::size_t>(j)] = j + 1;
		}
		if (guideHasJointRollPins(guide))
		{
			resize.rollResets.push_back(index + 1);
			for (int j = index + 2; j <= count; ++j)
			{
				resize.rollCopies.emplace_back(j, j - 1);
			}
		}
	}
	return resizeGuide(oGuideNode, guide, resize, dagMod, outError);
}

bool GuideScene::removePin(const MObject& oGuideNode, int index, MDagModifier& dagMod, std::string& outError)
{
	Guide guide;
	std::vector<std::array<double, 16>> pins;
	readSettings(oGuideNode, guide);
	if (!isChainOf(guide, 1, outError))
	{
		return false;
	}
	if (!readForResize(oGuideNode, guide, pins))
	{
		outError = "'" + guide.name + "' is missing a pin, so it can't be resized";
		return false;
	}
	const int count = static_cast<int>(pins.size());
	const bool isCurve = guide.placement == GuidePlacement::Curve;
	const int smallest = isCurve ? 2 : 1;
	if (index < 1 || index >= count)
	{
		outError = "index must be from 1 to " + std::to_string(count - 1) + ": the first pin is the guide";
		return false;
	}
	if (count - 1 < smallest)
	{
		outError = std::string("a ") + (isCurve ? "curve chain keeps at least two shape pins" : "chain keeps at least one joint");
		return false;
	}

	Resize resize;
	resize.shapeCount = count - 1;
	resize.jointCount = isCurve ? guide.jointCount : count - 1;
	for (int p = index; p < count - 1; ++p)
	{
		resize.pinValues.emplace_back(p, pins[static_cast<std::size_t>(p) + 1]);
	}
	resize.jointMap = identityMap(guide.jointCount);
	if (!isCurve)
	{
		for (int j = index; j < guide.jointCount; ++j)
		{
			resize.jointMap[static_cast<std::size_t>(j)] = j == index ? index - 1 : j - 1;
		}
		// The joints after the removed one take their roll offsets down with them.
		for (int j = index; guideHasJointRollPins(guide) && j < count - 1; ++j)
		{
			resize.rollCopies.emplace_back(j, j + 1);
		}
	}
	return resizeGuide(oGuideNode, guide, resize, dagMod, outError);
}
