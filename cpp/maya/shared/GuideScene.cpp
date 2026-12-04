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
#include <string>
#include <utility>
#include <vector>

#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnTransform.h>
#include <maya/MItDependencyNodes.h>
#include <maya/MMatrix.h>
#include <maya/MObjectHandle.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MSelectionList.h>

namespace
{
	constexpr const char* kSideNames[3]{ SideNames::Center, SideNames::Left, SideNames::Right };

	// A guide's drawing is sized from the pins' display size: its axes are this fraction of it, so joint axes read smaller than
	// the pins they hang from.
	constexpr double kDrawSizeFraction{ 0.6 };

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

std::vector<double> GuideScene::evenSegmentLengths(const MObject& oGuideNode)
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
	std::vector<double> lengths = GuideCurve::evenSegmentLengths(shape, guide.jointCount);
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
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.reparentNode(oPin, nodes.pins[0]));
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

	MMatrix mDisplaySize;
	mDisplaySize(0, 0) = displaySize;
	mDisplaySize(1, 1) = displaySize;
	mDisplaySize(2, 2) = displaySize;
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
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oPin, RigControlNode::aShapeType), static_cast<short>(ShapeType::Axis)));
			MPlug pShapeTransform(oPin, RigControlNode::aShapeTransform);
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pShapeTransform, mDisplaySize, dagMod));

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
