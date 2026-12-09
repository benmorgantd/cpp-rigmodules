#include "maya/shared/GuideScene.h"
#include "core/Constants.h"
#include "core/ControlShapes.h"
#include "core/GuideCurve.h"
#include "core/GuideSolve.h"
#include "core/NamingConvention.h"
#include "core/RigTemplateValidation.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/nodes/RigDrawNode.h"
#include "maya/nodes/RigGuideNode.h"
#include "maya/shared/Utilities.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <maya/MDagMessage.h>
#include <maya/MDagPath.h>
#include <maya/MEventMessage.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMatrixData.h>
#include <maya/MFnTransform.h>
#include <maya/MItDependencyNodes.h>
#include <maya/MMatrix.h>
#include <maya/MMessage.h>
#include <maya/MObjectHandle.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MPxTransform.h>
#include <maya/MSelectionList.h>

namespace
{
	constexpr const auto& kSideNames{ SideNames::All };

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
		guide.jointFlags = guideJointFlagsFromText(plugOf(oGuideNode, GuideNodeAttr::JointFlags).asString().asChar());
		if (guide.kind == GuideKind::Chain)
		{
			guide.jointCount = plugOf(oGuideNode, GuideNodeAttr::JointCount).asInt();
			guide.isPlanar = plugOf(oGuideNode, GuideNodeAttr::Planar).asBool();
			guide.startIndex = plugOf(oGuideNode, GuideNodeAttr::StartIndex).asInt();
			guide.placement = plugOf(oGuideNode, GuideNodeAttr::Placement).asShort() == static_cast<short>(GuidePlacement::Curve) ? GuidePlacement::Curve : GuidePlacement::Pins;
			if (guide.placement == GuidePlacement::Curve)
			{
				guide.shapeCount = plugOf(oGuideNode, GuideNodeAttr::ShapeCount).asInt();
				guide.isStretched = plugOf(oGuideNode, GuideNodeAttr::Stretch).asBool();
				guide.spacing = plugOf(oGuideNode, GuideNodeAttr::Spacing).asShort() == static_cast<short>(GuideSpacing::Ends) ? GuideSpacing::Ends : GuideSpacing::Even;
				guide.fit = plugOf(oGuideNode, GuideNodeAttr::Fit).asShort() == static_cast<short>(GuideFit::Cv) ? GuideFit::Cv : GuideFit::Through;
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
		// A resize can leave a flag on a joint the guide no longer makes: it means nothing, so it is not read.
		const int jointCount = guideJointCount(guide);
		guide.jointFlags.erase(std::remove_if(guide.jointFlags.begin(), guide.jointFlags.end(), [jointCount](const GuideJointFlags& flags)
		{
			return flags.joint >= jointCount;
		}), guide.jointFlags.end());
	}

	// How a pin draws. A pin the solve reads the rotation of shows its axes, as a frame. Any other gives only a position, so it is
	// a small white sphere: the joints the guide solves are the drawing that should stand out. Two pins are drawn apart from
	// the rest so the right one is the one picked where they meet at a guide's start:
	//   the handle, a chain's, limb's or aim's first pin, is a larger sphere. It is the pin that moves the whole guide, and a
	//   sphere has a volume to click where thin axes do not. The solved first joint's frame shows its orientation.
	//   a roll pin is a shorter set of axes drawn out along its own X, away from the handle, so it reads as a lever to turn.
	//   a limb's pole is a larger orange diamond: it sets the limb's plane, and next to the white spheres of the other pins it was
	//   a guess which one to move.
	constexpr double kPointFraction{ 0.2 };
	constexpr double kHandleFraction{ 0.35 };
	constexpr double kRollFraction{ 0.6 };
	constexpr double kRollOffsetFraction{ 0.5 };
	constexpr double kPoleFraction{ 0.45 };
	constexpr float kPointColor[3]{ 1.0f, 1.0f, 1.0f };
	constexpr float kPoleColor[3]{ 1.0f, 0.55f, 0.1f };

	struct PinLook
	{
		ShapeType shape{ ShapeType::Sphere };
		double scale{ 0.0 };
		double offsetX{ 0.0 };   // the shape's offset along the pin's own X
		const float* color{ kPointColor };   // null for a shape that has colours of its own (the axes)
	};

	PinLook pinLook(const Guide& guide, std::size_t pinIndex, double displaySize)
	{
		PinLook look;
		const bool isNamed = pinIndex > 0 && pinIndex < guide.pins.size();
		if (guide.kind == GuideKind::Chain && isNamed && guide.pins[pinIndex].name.rfind(GuidePinName::Roll, 0) == 0)
		{
			look = { ShapeType::Axis, displaySize * kRollFraction, displaySize * kRollOffsetFraction, nullptr };
		}
		else if (guide.kind == GuideKind::Limb && isNamed && guide.pins[pinIndex].name == GuidePinName::Pole)
		{
			look = { ShapeType::Diamond, displaySize * kPoleFraction, 0.0, kPoleColor };
		}
		else if (pinIndex == 0 && (guide.kind == GuideKind::Chain || guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim))
		{
			look.scale = displaySize * kHandleFraction;
		}
		else if (guidePinUsesRotation(guide, pinIndex))
		{
			look = { ShapeType::Axis, displaySize, 0.0, nullptr };
		}
		else
		{
			look.scale = displaySize * kPointFraction;
		}
		return look;
	}

	// A guide with the names of its pins and nothing else, for a pin's look from a guide read from the scene.
	Guide withPinNames(Guide guide)
	{
		guide.pins.clear();
		for (const std::string& name : guidePinNames(guide))
		{
			GuidePin pin;
			pin.name = name;
			guide.pins.push_back(pin);
		}
		return guide;
	}

	MStatus queuePinDisplay(const MObject& oPin, const Guide& guide, std::size_t pinIndex, double displaySize, MDagModifier& dagMod)
	{
		const PinLook look = pinLook(guide, pinIndex, displaySize);
		MMatrix mShape;
		mShape(0, 0) = look.scale;
		mShape(1, 1) = look.scale;
		mShape(2, 2) = look.scale;
		mShape(3, 0) = look.offsetX;
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oPin, RigControlNode::aShapeType), static_cast<short>(look.shape)));
		MPlug pShapeTransform(oPin, RigControlNode::aShapeTransform);
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::setMatrixPlug(pShapeTransform, mShape, dagMod));
		if (look.color)
		{
			MPlug pColor(oPin, RigControlNode::aWireColor);
			for (unsigned int channel = 0; channel < 3; ++channel)
			{
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pColor.child(channel), look.color[channel]));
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

	// The solver's own settings, from the guide it solves.
	MStatus queueSolverSettings(const MObject& oSolver, const Guide& guide, bool isParentEnd, MDagModifier& dagMod)
	{
		const bool isChain = guide.kind == GuideKind::Chain;
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aGuideName), guide.name.c_str()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aKind), static_cast<short>(guide.kind)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aSide), sideIndex(guide.side)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aMirror), guide.isMirrored));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aExport), guide.isExported));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aSkin), guide.isSkinned));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aJointCount), isChain ? guide.jointCount : 1));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aPlanar), guide.isPlanar));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aStartIndex), guide.startIndex));
		if (isChain)
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aPlacement), static_cast<short>(guide.placement)));
			if (guide.placement == GuidePlacement::Curve)
			{
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueInt(MPlug(oSolver, RigGuideNode::aShapeCount), guide.shapeCount));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aStretch), guide.isStretched));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aSpacing), static_cast<short>(guide.spacing)));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aFit), static_cast<short>(guide.fit)));
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aSegmentLengths), guideSegmentLengthsText(guide.segmentLengths).c_str()));
			}
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oSolver, RigGuideNode::aEndOrient), static_cast<short>(guide.endOrient)));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aFootJoints), guide.hasFootJoints));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aJointNames), nlohmann::json(guide.jointNames).dump().c_str()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(MPlug(oSolver, RigGuideNode::aJointFlags), guideJointFlagsText(guide.jointFlags).c_str()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oSolver, RigGuideNode::aParentIsEnd), isParentEnd));
		return MStatus::kSuccess;
	}

	// Each socket is driven by the solver's socket matrix of its joint.
	MStatus queueSocketWiring(const MObject& oSolver, const std::vector<MObject>& sockets, MDagModifier& dagMod)
	{
		for (std::size_t j = 0; j < sockets.size(); ++j)
		{
			const MPlug pSocketMatrix = MPlug(oSolver, RigGuideNode::aSocketMatrix).elementByLogicalIndex(static_cast<unsigned int>(j));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pSocketMatrix, MPlug(sockets[j], MPxTransform::offsetParentMatrix)));
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(sockets[j], dagMod));
		}
		return MStatus::kSuccess;
	}

	// The drawing: a frame per joint (a marker's one frame is element 0 of jointMatrix too), and the solver's lists.
	MStatus queueDrawWiring(const MObject& oSolver, const MObject& oDraw, const MObject& oDrawTransform, const Guide& guide, double displaySize, MDagModifier& dagMod)
	{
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
		return DagUtils::queueLockAndHideTransform(oDrawTransform, dagMod);
	}

	// A Right guide that follows a Left one has no pins. Its root is a transform at the world of what it hangs under, its sockets
	// hang from the root, and its solver reads the Left guide's pins mirrored.
	struct FollowerNodes
	{
		MObject oRoot;
		std::vector<MObject> sockets;
		MObject oSolver;
		MObject oDrawTransform;
		MObject oDraw;
	};

	// Every node name the follower of `source` takes, for the check that none exists.
	std::vector<std::string> followerNodeNames(const Guide& source, const std::string& name)
	{
		std::vector<std::string> names{ name, GuideScene::solverNodeName(name), GuideScene::drawNodeName(name), GuideScene::drawNodeName(name) + "Shape" };
		for (int j = 0; j < guideJointCount(source); ++j)
		{
			names.push_back(GuideScene::socketNodeName(name, j));
		}
		return names;
	}

	// Every node name a guide takes, its Right guide's included when it is mirrored, in an order that depends only on the guide's
	// shape: the same guide under another name gives the names that go with these, one for one, which is how a rename pairs them.
	std::vector<std::string> guideNodeNames(const Guide& guide)
	{
		std::vector<std::string> names{ GuideScene::solverNodeName(guide.name), GuideScene::drawNodeName(guide.name), GuideScene::drawNodeName(guide.name) + "Shape" };
		for (std::size_t p = 0; p < guide.pins.size(); ++p)
		{
			names.push_back(GuideScene::pinNodeName(guide, p));
		}
		for (int j = 0; j < guideJointCount(guide); ++j)
		{
			names.push_back(GuideScene::socketNodeName(guide.name, j));
		}
		if (guide.kind == GuideKind::Limb)
		{
			names.push_back(GuideScene::planeNodeName(guide.name));
		}
		if (guide.isMirrored)
		{
			const std::vector<std::string> followerNames = followerNodeNames(guide, guideMirrorName(guide.name));
			names.insert(names.end(), followerNames.begin(), followerNames.end());
		}
		return names;
	}

	// The nodes, before they exist in the scene: the values and the wiring wait for queueFollowerWiring, as createGuides does.
	MStatus queueFollowerNodes(const Guide& source, const std::string& name, const MObject& oParent, MDagModifier& dagMod, FollowerNodes& nodes)
	{
		MStatus status;
		nodes.oRoot = dagMod.createNode("transform", oParent, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oRoot, name.c_str()));
		for (int j = 0; j < guideJointCount(source); ++j)
		{
			const MObject oSocket = dagMod.createNode("transform", nodes.oRoot, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oSocket, GuideScene::socketNodeName(name, j).c_str()));
			nodes.sockets.push_back(oSocket);
		}
		nodes.oSolver = dagMod.MDGModifier::createNode(RigGuideNode::id, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oSolver, GuideScene::solverNodeName(name).c_str()));
		nodes.oDrawTransform = dagMod.createNode("transform", nodes.oRoot, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oDrawTransform, GuideScene::drawNodeName(name).c_str()));
		nodes.oDraw = dagMod.createNode(RigDrawNode::id, nodes.oDrawTransform, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return dagMod.renameNode(nodes.oDraw, (GuideScene::drawNodeName(name) + "Shape").c_str());
	}

	// The follower's values and wiring, once its nodes exist. It takes the source's pins' worlds, and the source's jointHasChild,
	// parentIsEnd and showPlane, so the two solve the same way and show the same.
	MStatus queueFollowerWiring(const Guide& source, const std::string& name, const FollowerNodes& nodes, const MObject& oSourceSolver, const std::vector<MObject>& sourcePins, double displaySize, MDagModifier& dagMod)
	{
		Guide guide = source;
		guide.name = name;
		guide.side = SideNames::Right;
		guide.isMirrored = true;
		CHECK_MSTATUS_AND_RETURN_IT(queueSolverSettings(nodes.oSolver, guide, false, dagMod));
		for (std::size_t p = 0; p < sourcePins.size(); ++p)
		{
			const MPlug pWorld = DagUtils::worldMatrixPlug(sourcePins[p]);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pWorld, MPlug(nodes.oSolver, RigGuideNode::aMirrorInput).elementByLogicalIndex(static_cast<unsigned int>(p))));
		}
		const MPlug pParentMatrix = MPlug(nodes.oRoot, MPxTransform::parentMatrix).elementByLogicalIndex(0);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pParentMatrix, MPlug(nodes.oSolver, RigGuideNode::aParentMatrix)));
		for (int j = 0; j < guideJointCount(source); ++j)
		{
			const unsigned int joint = static_cast<unsigned int>(j);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(oSourceSolver, RigGuideNode::aJointHasChild).elementByLogicalIndex(joint), MPlug(nodes.oSolver, RigGuideNode::aJointHasChild).elementByLogicalIndex(joint)));
		}
		// What shapes the joints and how the guide draws follow the source, so a resize or a typed change on the Left reaches here.
		const MObject* followed[]{ &RigGuideNode::aParentIsEnd, &RigGuideNode::aShowPlane, &RigGuideNode::aJointCount, &RigGuideNode::aPlanar, &RigGuideNode::aStartIndex,
			&RigGuideNode::aPlacement, &RigGuideNode::aShapeCount, &RigGuideNode::aStretch, &RigGuideNode::aSpacing, &RigGuideNode::aFit, &RigGuideNode::aSegmentLengths,
			&RigGuideNode::aEndOrient, &RigGuideNode::aFootJoints, &RigGuideNode::aJointFlags };
		for (const MObject* oAttr : followed)
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(oSourceSolver, *oAttr), MPlug(nodes.oSolver, *oAttr)));
		}
		CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(nodes.oRoot, dagMod));
		CHECK_MSTATUS_AND_RETURN_IT(queueSocketWiring(nodes.oSolver, nodes.sockets, dagMod));
		return queueDrawWiring(nodes.oSolver, nodes.oDraw, nodes.oDrawTransform, guide, displaySize, dagMod);
	}
}

std::string GuideScene::pinNodeName(const Guide& guide, std::size_t pinIndex)
{
	return pinIndex == 0 ? guide.name : guide.name + "_" + guide.pins[pinIndex].name;
}

std::string GuideScene::socketNodeName(const std::string& guideName, int joint)
{
	return guideName + "_socket" + std::to_string(joint);
}

std::string GuideScene::solverNodeName(const std::string& guideName)
{
	return guideName + "_solver";
}

std::string GuideScene::planeNodeName(const std::string& guideName)
{
	return guideName + "_plane";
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

MObject GuideScene::findSocket(const MObject& oGuideNode, int joint)
{
	if (joint < 0)
	{
		return MObject();
	}
	const MPlug pSockets = plugOf(oGuideNode, GuideNodeAttr::SocketMatrix);
	const MPlug pElement = pSockets.elementByLogicalIndex(static_cast<unsigned int>(joint));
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

int GuideScene::socketCount(const MObject& oGuideNode)
{
	int count = 0;
	while (!findSocket(oGuideNode, count).isNull())
	{
		++count;
	}
	return count;
}

bool GuideScene::findSocketOwner(const MObject& oSocket, MObject& oOutGuideNode, int& outJoint)
{
	if (oSocket.isNull() || !oSocket.hasFn(MFn::kTransform))
	{
		return false;
	}
	const MPlug pSource = MPlug(oSocket, MPxTransform::offsetParentMatrix).source();
	if (pSource.isNull() || !pSource.isElement() || MFnDependencyNode(pSource.node()).typeId() != RigGuideNode::id)
	{
		return false;
	}
	oOutGuideNode = pSource.node();
	outJoint = static_cast<int>(pSource.logicalIndex());
	return true;
}

bool GuideScene::findSocketByName(const std::string& text, MObject& oOutSocket, bool& outIsEnd, std::string& outError)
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
	const int joint = outIsEnd ? static_cast<int>(plugOf(oGuideNode, GuideNodeAttr::SocketMatrix).numConnectedElements()) - 1 : std::stoi(jointText);
	oOutSocket = findSocket(oGuideNode, joint);
	if (oOutSocket.isNull())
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
	std::vector<double> lengths = GuideCurve::evenSegmentLengths(shape, guide.fit, jointCount);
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
	const MirrorEditScope mirrorScope;
	const std::size_t errorCount = report.errors.size();
	validateGuides(set, report, !oUnder.isNull());
	for (const Guide& guide : set.guides)
	{
		// The parent rule of validateGuides, for a guide made under a joint that is already in the scene.
		MObject oOwner;
		int ownerJoint = 0;
		if (guide.isMirrored && !guide.parent && !oUnder.isNull() && findSocketOwner(oUnder, oOwner, ownerJoint)
			&& plugOf(oOwner, GuideNodeAttr::Side).asShort() != sideIndex(SideNames::Center))
		{
			const MObject oOwnerFollower = findGuideNode(guideMirrorName(guideNameOf(oOwner)));
			if (oOwnerFollower.isNull() || !isFollower(oOwnerFollower))
			{
				report.addError("guide '" + guide.name + "'", "is mirrored, but its parent '" + guideNameOf(oOwner) + "' is not: the Right guide would hang from a joint on the Left. Mirror the parent too");
			}
		}
		for (const std::string& name : guideNodeNames(guide))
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
			int parentIndex = guide.parent ? findGuide(set, guide.parent->guide) : -1;
			if (parentIndex < 0 && guide.parent)
			{
				// A Right guide under a follower waits for the guide the follower is made with.
				parentIndex = findMirrorSource(set, guide.parent->guide);
			}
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
		std::vector<MObject> sockets;
		MObject oPlane;   // a limb's plane frame, the parent of its mid, ball and toeTip pins
		MObject oSolver;
		MObject oDrawTransform;
		MObject oDraw;   // the rigDraw shape under it
		bool hasFollower = false;   // a mirrored guide's Right guide
		FollowerNodes follower;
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
				// A joint's roll pin hangs under the shared roll pin, so its matrix is the offset from it. A limb's mid, ball and
				// toeTip hang under its plane frame, so they roll with the plane when the pole moves.
				const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
				const bool isJointRoll = guideHasJointRollPins(guide) && p > sharedRoll;
				const bool isInPlane = guidePinIsInPlaneFrame(guide, guide.pins[p].name);
				const MObject& oPinParent = isInPlane ? nodes.oPlane : isJointRoll ? nodes.pins[sharedRoll] : nodes.pins[0];
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.reparentNode(oPin, oPinParent));
			}
			nodes.pins.push_back(oPin);
			if (p == 0 && guide.kind == GuideKind::Limb)
			{
				nodes.oPlane = dagMod.createNode("transform", oPin, &status);
				CHECK_MSTATUS_AND_RETURN_IT(status);
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oPlane, planeNodeName(guide.name).c_str()));
			}
		}
		for (int j = 0; j < guideJointCount(guide); ++j)
		{
			const MObject oSocket = dagMod.createNode("transform", nodes.pins[0], &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oSocket, socketNodeName(guide.name, j).c_str()));
			nodes.sockets.push_back(oSocket);
		}
		nodes.oSolver = dagMod.MDGModifier::createNode(RigGuideNode::id, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oSolver, solverNodeName(guide.name).c_str()));

		// The guide's drawing hangs under its first pin, so deleting the pin deletes it. The draw node undoes its own world matrix,
		// so where it hangs does not move what it draws.
		nodes.oDrawTransform = dagMod.createNode("transform", nodes.pins[0], &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oDrawTransform, drawNodeName(guide.name).c_str()));
		nodes.oDraw = dagMod.createNode(RigDrawNode::id, nodes.oDrawTransform, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(nodes.oDraw, (drawNodeName(guide.name) + "Shape").c_str()));

		MObject oParent = oUnder.isNull() ? oRoot : oUnder;
		MObject oFollowerParent = oParent;
		if (guide.parent)
		{
			const int fileParentIndex = findGuide(set, guide.parent->guide);
			// A parent that is not in the file is the Right guide of a mirrored one (validateGuides): this guide hangs from that
			// follower's joint, and is not mirrored itself.
			const int parentIndex = fileParentIndex >= 0 ? fileParentIndex : findMirrorSource(set, guide.parent->guide);
			const Guide& parentGuide = set.guides[static_cast<std::size_t>(parentIndex)];
			const Created& parentNodes = created[static_cast<std::size_t>(parentIndex)];
			const int joint = guide.parent->joint == kEndJoint ? guideJointCount(parentGuide) - 1 : guide.parent->joint;
			oParent = fileParentIndex >= 0 ? parentNodes.sockets[static_cast<std::size_t>(joint)] : parentNodes.follower.sockets[static_cast<std::size_t>(joint)];
			// The Right guide hangs from the same joint on the Right when the parent is mirrored too, and from the same joint when
			// it is on the centre line (validateGuides allows no other).
			oFollowerParent = parentNodes.hasFollower ? parentNodes.follower.sockets[static_cast<std::size_t>(joint)] : oParent;
		}
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.reparentNode(nodes.pins[0], oParent));
		if (guide.isMirrored)
		{
			nodes.hasFollower = true;
			MObject oUnderOwner;
			int underOwnerJoint = 0;
			if (!guide.parent && !oUnder.isNull() && findSocketOwner(oUnder, oUnderOwner, underOwnerJoint))
			{
				// Made under a joint of a guide already in the scene: its Right guide goes under the same joint of that guide's own
				// Right guide when it has one.
				const MObject oOwnerFollower = findGuideNode(guideMirrorName(guideNameOf(oUnderOwner)));
				if (!oOwnerFollower.isNull() && isFollower(oOwnerFollower))
				{
					oFollowerParent = findSocket(oOwnerFollower, underOwnerJoint);
				}
			}
			CHECK_MSTATUS_AND_RETURN_IT(queueFollowerNodes(guide, guideMirrorName(guide.name), oFollowerParent, dagMod, nodes.follower));
		}
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The nodes exist: their values, the wiring, and the children's flags on their parents' joints.
	if (isNewRoot)
	{
		const MPlug pScale(oRoot, MPxTransform::scale);
		for (unsigned int axis = 0; axis < 3; ++axis)
		{
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pScale.child(axis), set.scale));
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
			if (parentIndex < 0)
			{
				// Under a follower: its flags are wired from its Left guide, which has no child there.
				continue;
			}
			const Guide& parentGuide = set.guides[static_cast<std::size_t>(parentIndex)];
			const int joint = guide.parent->joint == kEndJoint ? guideJointCount(parentGuide) - 1 : guide.parent->joint;
			hasChild[static_cast<std::size_t>(parentIndex)][static_cast<std::size_t>(joint)] = 1;
		}
	}
	MObject oUnderNode;
	int underJoint = 0;
	// A follower's flags are wired from its Left guide, which already has the child.
	if (!oUnder.isNull() && findSocketOwner(oUnder, oUnderNode, underJoint) && !isFollower(oUnderNode))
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

		const bool isParentEnd = guide.parent ? guide.parent->joint == kEndJoint : (!oUnder.isNull() && isUnderEnd);
		CHECK_MSTATUS_AND_RETURN_IT(queueSolverSettings(oSolver, guide, isParentEnd, dagMod));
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
			CHECK_MSTATUS_AND_RETURN_IT(queuePinDisplay(oPin, guide, p, displaySize, dagMod));

			const MPlug pWorld = DagUtils::worldMatrixPlug(oPin);
			const MPlug pPinMatrix = MPlug(oSolver, RigGuideNode::aPinMatrix).elementByLogicalIndex(static_cast<unsigned int>(p));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pWorld, pPinMatrix));
		}
		const MPlug pParentMatrix = MPlug(nodes.pins[0], MPxTransform::parentMatrix).elementByLogicalIndex(0);
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pParentMatrix, MPlug(oSolver, RigGuideNode::aParentMatrix)));

		if (guide.kind == GuideKind::Limb)
		{
			// The plane frame comes from start, end and pole only: wired to its own input so the pins that hang under it (which feed
			// pinMatrix) make no loop with it.
			const std::size_t planePins[]{ 0, 2, 3 };
			for (std::size_t k = 0; k < 3; ++k)
			{
				const MPlug pWorld = DagUtils::worldMatrixPlug(nodes.pins[planePins[k]]);
				CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(pWorld, MPlug(oSolver, RigGuideNode::aPlaneInput).elementByLogicalIndex(static_cast<unsigned int>(k))));
			}
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.connect(MPlug(oSolver, RigGuideNode::aPlaneMatrix), MPlug(nodes.oPlane, MPxTransform::offsetParentMatrix)));
			CHECK_MSTATUS_AND_RETURN_IT(DagUtils::queueLockAndHideTransform(nodes.oPlane, dagMod));
		}

		CHECK_MSTATUS_AND_RETURN_IT(queueSocketWiring(oSolver, nodes.sockets, dagMod));
		CHECK_MSTATUS_AND_RETURN_IT(queueDrawWiring(oSolver, nodes.oDraw, nodes.oDrawTransform, guide, displaySize, dagMod));
		if (nodes.hasFollower)
		{
			CHECK_MSTATUS_AND_RETURN_IT(queueFollowerWiring(guide, guideMirrorName(guide.name), nodes.follower, oSolver, nodes.pins, displaySize, dagMod));
		}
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

namespace
{
	int sMirrorEdits = 0;
}

GuideScene::MirrorEditScope::MirrorEditScope()
{
	++sMirrorEdits;
}

GuideScene::MirrorEditScope::~MirrorEditScope()
{
	--sMirrorEdits;
}

bool GuideScene::MirrorEditScope::isActive()
{
	return sMirrorEdits > 0;
}

bool GuideScene::isFollower(const MObject& oGuideNode)
{
	return plugOf(oGuideNode, GuideNodeAttr::MirrorInput).numConnectedElements() > 0;
}

namespace
{
	MMatrix matrixOfPlug(const MPlug& pMatrix)
	{
		return MFnMatrixData(pMatrix.asMObject()).matrix();
	}

	// A follower as the guide it is while it follows: its Right pins are its source's mirrored, written the way a file stores
	// them under the parent it hangs from. False when a pin is not wired.
	bool readFollowerPins(const MObject& oNode, Guide& guide)
	{
		const MPlug pMirror = plugOf(oNode, GuideNodeAttr::MirrorInput);
		std::vector<VectorMath::Mat4> worlds;
		for (std::size_t p = 0; p < guidePinNames(guide).size(); ++p)
		{
			const MPlug pElement = pMirror.elementByLogicalIndex(static_cast<unsigned int>(p));
			if (!pElement.isConnected())
			{
				return false;
			}
			worlds.push_back(GuideSolve::mirrorBehaviour(MathUtils::toMat4(matrixOfPlug(pElement))));
		}
		for (const std::string& name : guidePinNames(guide))
		{
			GuidePin pin;
			pin.name = name;
			guide.pins.push_back(pin);
		}
		const std::vector<std::array<double, 16>> matrices = GuideSolve::pinMatricesFromWorlds(guide, worlds, MathUtils::toMat4(matrixOfPlug(plugOf(oNode, GuideNodeAttr::ParentMatrix))));
		for (std::size_t p = 0; p < matrices.size(); ++p)
		{
			guide.pins[p].matrix = matrices[p];
		}
		return true;
	}
}

MStatus GuideScene::readGuides(GuideSet& outSet, ValidationReport& report, bool expandFollowers)
{
	MStatus status;
	GuideSet set;
	const std::size_t errorCount = report.errors.size();

	refreshParentFlags();

	MObject oRoot;
	if (DagUtils::getMObjectFromName(SetRootName, oRoot) && !oRoot.isNull())
	{
		set.scale = MPlug(oRoot, MPxTransform::scale).child(0).asDouble();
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

		// A following Right guide is stored by its Left guide's mirror flag. A caller that builds from the guides takes it as
		// the guide it would be on its own.
		MObject oFirstPin;
		bool isComplete = true;
		if (expandFollowers)
		{
			// Every Right guide is in the set, so the flag that makes one has nothing left to do.
			guide.isMirrored = false;
		}
		if (isFollower(oNode))
		{
			if (!expandFollowers)
			{
				continue;
			}
			if (!readFollowerPins(oNode, guide) || !DagUtils::getMObjectFromName(MString(guide.name.c_str()), oFirstPin) || oFirstPin.isNull())
			{
				report.addError(where, "follows a guide, but its mirror input or its root '" + guide.name + "' is missing");
				continue;
			}
		}
		else
		{
			// The pins, from what feeds the solver: a pin's matrix is relative to its DAG parent, which is the first pin for every
			// pin but the first, as the file has it.
			const MPlug pPins = plugOf(oNode, GuideNodeAttr::PinMatrix);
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
		else if (findSocketOwner(oParent, oOwner, joint))
		{
			const int lastJoint = static_cast<int>(plugOf(oOwner, GuideNodeAttr::SocketMatrix).numConnectedElements()) - 1;
			const bool isEnd = plugOf(oNode, GuideNodeAttr::ParentIsEnd).asBool() && joint == lastJoint;
			guide.parent = GuideParent{ guideNameOf(oOwner), isEnd ? kEndJoint : joint };
		}
		else
		{
			report.addWarning(where, "its first pin hangs under '" + std::string(MFnDagNode(oParent).partialPathName().asChar())
				+ "', which is neither " + SetRootName + " nor a guide's joint socket, so it is saved as a root guide");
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

	// The rigGuide node a first pin, or a following guide's root, hangs under: the one whose parentMatrix it feeds. Null for
	// anything else.
	MObject guideNodeOfPin(const MObject& oPin)
	{
		MPlugArray destinations;
		MPlug(oPin, MPxTransform::parentMatrix).elementByLogicalIndex(0).destinations(destinations);
		for (unsigned int i = 0; i < destinations.length(); ++i)
		{
			if (MFnDependencyNode(destinations[i].node()).typeId() == RigGuideNode::id && destinations[i].attribute() == RigGuideNode::aParentMatrix)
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

	// The rigDraw node a solver feeds, or a null object.
	MObject drawNodeOf(const MObject& oSolver)
	{
		MPlugArray destinations;
		plugOf(oSolver, GuideNodeAttr::JointMatrix).elementByLogicalIndex(0).destinations(destinations);
		for (unsigned int i = 0; i < destinations.length(); ++i)
		{
			if (MFnDependencyNode(destinations[i].node()).typeId() == RigDrawNode::id)
			{
				return destinations[i].node();
			}
		}
		return MObject();
	}

	// After a mirrored guide is resized, its follower gets the same joints. What makes the joints (jointCount, shapeCount and so
	// on) is wired from the source, so what is left is the follower's sockets, its mirror input, its drawing, and the guides
	// that hang from its joints, which move as the ones under the source did.
	bool syncFollower(const MObject& oSourceSolver, const Guide& source, const Resize& resize, MDagModifier& dagMod, std::string& outError)
	{
		const std::string name = guideMirrorName(source.name);
		const MObject oSolver = GuideScene::findGuideNode(name);
		if (oSolver.isNull())
		{
			return true;
		}
		MStatus status;
		const int oldJoint = GuideScene::socketCount(oSolver);
		const int newJoint = resize.jointCount;
		std::vector<MObject> sockets;
		for (int j = 0; j < oldJoint; ++j)
		{
			sockets.push_back(GuideScene::findSocket(oSolver, j));
		}
		if (sockets.empty() || hasNull(sockets))
		{
			outError = "'" + name + "' is missing a socket, so it can't follow the resize";
			return false;
		}
		const MObject oRoot = MFnDagNode(sockets[0]).parent(0);
		for (int j = oldJoint; j < newJoint; ++j)
		{
			const MObject oSocket = dagMod.createNode("transform", oRoot, &status);
			if (!status)
			{
				outError = "a socket could not be made";
				return false;
			}
			dagMod.renameNode(oSocket, GuideScene::socketNodeName(name, j).c_str());
			sockets.push_back(oSocket);
		}
		for (int j = 0; j < oldJoint; ++j)
		{
			for (const MObject& oChild : childrenOf(sockets[static_cast<std::size_t>(j)]))
			{
				const MObject oChildGuide = guideNodeOfPin(oChild);
				const bool isEnd = !oChildGuide.isNull() && j == oldJoint - 1 && plugOf(oChildGuide, GuideNodeAttr::ParentIsEnd).asBool();
				const int target = isEnd ? newJoint - 1 : resize.jointMap[static_cast<std::size_t>(j)];
				if (target != j)
				{
					dagMod.reparentNode(oChild, sockets[static_cast<std::size_t>(target)]);
				}
			}
		}
		for (int j = newJoint; j < oldJoint; ++j)
		{
			dagMod.deleteNode(sockets[static_cast<std::size_t>(j)]);
		}
		status = dagMod.doIt();
		if (!status)
		{
			outError = "the follower's nodes could not be changed";
			return false;
		}

		// The mirror input takes the source's pins as they are now: the shape pins moved up or down with the resize.
		const MPlug pMirror = plugOf(oSolver, GuideNodeAttr::MirrorInput);
		const MPlug pSourcePins = plugOf(oSourceSolver, GuideNodeAttr::PinMatrix);
		const unsigned int oldCount = pMirror.numElements();
		const unsigned int newCount = pSourcePins.numConnectedElements();
		for (unsigned int p = 0; p < std::min(oldCount, newCount); ++p)
		{
			const MPlug pElement = pMirror.elementByLogicalIndex(p);
			if (pElement.isConnected())
			{
				dagMod.disconnect(pElement.source(), pElement);
			}
		}
		for (unsigned int p = 0; p < newCount; ++p)
		{
			dagMod.connect(pSourcePins.elementByLogicalIndex(p).source(), pMirror.elementByLogicalIndex(p));
		}
		for (unsigned int p = newCount; p < oldCount; ++p)
		{
			dagMod.removeMultiInstance(pMirror.elementByLogicalIndex(p), true);
		}

		const MObject oDraw = drawNodeOf(oSolver);
		const MPlug pSourceHasChild = plugOf(oSourceSolver, GuideNodeAttr::JointHasChild);
		const MPlug pHasChild = plugOf(oSolver, GuideNodeAttr::JointHasChild);
		for (int j = oldJoint; j < newJoint; ++j)
		{
			const unsigned int joint = static_cast<unsigned int>(j);
			dagMod.connect(MPlug(oSolver, RigGuideNode::aSocketMatrix).elementByLogicalIndex(joint), MPlug(sockets[joint], MPxTransform::offsetParentMatrix));
			DagUtils::queueLockAndHideTransform(sockets[joint], dagMod);
			dagMod.connect(pSourceHasChild.elementByLogicalIndex(joint), pHasChild.elementByLogicalIndex(joint));
			if (!oDraw.isNull())
			{
				dagMod.connect(MPlug(oSolver, RigGuideNode::aJointMatrix).elementByLogicalIndex(joint), MPlug(oDraw, RigDrawNode::aFrameMatrix).elementByLogicalIndex(joint));
			}
		}
		for (int j = newJoint; j < oldJoint; ++j)
		{
			const unsigned int joint = static_cast<unsigned int>(j);
			dagMod.removeMultiInstance(pHasChild.elementByLogicalIndex(joint), true);
			if (!oDraw.isNull())
			{
				dagMod.removeMultiInstance(MPlug(oDraw, RigDrawNode::aFrameMatrix).elementByLogicalIndex(joint), true);
			}
		}
		status = dagMod.doIt();
		if (!status)
		{
			outError = "the follower's wiring could not be changed";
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
		std::vector<MObject> sockets;
		for (int j = 0; j < oldJoint; ++j)
		{
			sockets.push_back(GuideScene::findSocket(oSolver, j));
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
		if (oRoll.isNull() || hasNull(pins) || hasNull(sockets) || hasNull(rolls))
		{
			outError = "'" + guide.name + "' is missing a pin or a socket, so it can't be resized";
			return false;
		}
		const MObject oDraw = drawNodeOf(oSolver);
		const MObject oFirstPin = pins[0];
		const double displaySize = DagUtils::getMatrixFromPlug(MPlug(oFirstPin, RigControlNode::aShapeTransform))(0, 0);

		// Phase 1: the new pins and sockets.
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
			const MObject oSocket = dagMod.createNode("transform", oFirstPin, &status);
			if (!status)
			{
				outError = "a socket could not be made";
				return false;
			}
			dagMod.renameNode(oSocket, GuideScene::socketNodeName(guide.name, j).c_str());
			sockets.push_back(oSocket);
		}

		// Whatever hangs from a joint moves with it. A guide that hangs from the last joint whatever the count (parentIsEnd)
		// follows the last joint.
		std::vector<char> hasChild(static_cast<std::size_t>(resize.jointCount), 0);
		for (int j = 0; j < oldJoint; ++j)
		{
			for (const MObject& oChild : childrenOf(sockets[static_cast<std::size_t>(j)]))
			{
				const MObject oChildGuide = guideNodeOfPin(oChild);
				const bool isEnd = !oChildGuide.isNull() && j == oldJoint - 1 && plugOf(oChildGuide, GuideNodeAttr::ParentIsEnd).asBool();
				const int target = isEnd ? resize.jointCount - 1 : resize.jointMap[static_cast<std::size_t>(j)];
				if (target != j)
				{
					dagMod.reparentNode(oChild, sockets[static_cast<std::size_t>(target)]);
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
			dagMod.deleteNode(sockets[static_cast<std::size_t>(j)]);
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
			queuePinDisplay(oPin, newGuide, static_cast<std::size_t>(p), displaySize, dagMod);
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
		const MPlug pRollWorld = DagUtils::worldMatrixPlug(oRoll);
		// First, so no plug is asked to take a second source: the joint roll pins that stay move up or down with the shape pins.
		// The ones the resize deleted took their connections with them.
		for (int j = 0; hasRolls && oldShape != resize.shapeCount && j < std::min(oldJoint, resize.jointCount); ++j)
		{
			dagMod.disconnect(DagUtils::worldMatrixPlug(rolls[static_cast<std::size_t>(j)]), pinPlug(oldShape + 1 + j));
		}
		if (resize.shapeCount != oldShape)
		{
			dagMod.disconnect(pRollWorld, pinPlug(oldShape));
			for (int p = oldShape; p < resize.shapeCount; ++p)
			{
				dagMod.connect(DagUtils::worldMatrixPlug(pins[static_cast<std::size_t>(p)]), pinPlug(p));
			}
			dagMod.connect(pRollWorld, pinPlug(resize.shapeCount));
		}
		if (hasRolls)
		{
			// The joint roll pins' plugs follow the shared roll pin, so they move with the shape pins and come and go with the joints.
			const auto rollWorld = [&](int joint)
			{
				return DagUtils::worldMatrixPlug(rolls[static_cast<std::size_t>(joint)]);
			};
			for (int j = 0; j < resize.jointCount; ++j)
			{
				if (j >= oldJoint)
				{
					queuePinDisplay(rolls[static_cast<std::size_t>(j)], newGuide, static_cast<std::size_t>(resize.shapeCount + 1 + j), displaySize, dagMod);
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
			const MObject& oSocket = sockets[static_cast<std::size_t>(j)];
			const MPlug pSocketMatrix = MPlug(oSolver, RigGuideNode::aSocketMatrix).elementByLogicalIndex(static_cast<unsigned int>(j));
			dagMod.connect(pSocketMatrix, MPlug(oSocket, MPxTransform::offsetParentMatrix));
			DagUtils::queueLockAndHideTransform(oSocket, dagMod);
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
		return !guide.isMirrored || syncFollower(oSolver, guide, resize, dagMod, outError);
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
		if (isFollower(oNode))
		{
			// Its flags are wired from its Left guide's.
			continue;
		}
		const int count = socketCount(oNode);
		const MPlug pHasChild = plugOf(oNode, GuideNodeAttr::JointHasChild);
		for (int j = 0; j < count; ++j)
		{
			bool hasChild = false;
			for (const MObject& oChild : childrenOf(findSocket(oNode, j)))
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
		bool isOnSocket = false;
		MObject oOwner;
		int joint = 0;
		if (!oFirstPin.isNull() && findSocketOwner(MFnDagNode(oFirstPin).parent(0), oOwner, joint))
		{
			isOnSocket = true;
			isEnd = plugOf(oNode, GuideNodeAttr::ParentIsEnd).asBool() && joint == socketCount(oOwner) - 1;
		}
		// The solver reads this flag instead of walking the DAG in compute(), and the solve skips the Center plane rule for it.
		MPlug pParentIsSocket = plugOf(oNode, GuideNodeAttr::ParentIsSocket);
		if (pParentIsSocket.asBool() != isOnSocket)
		{
			pParentIsSocket.setBool(isOnSocket);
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

bool GuideScene::refuseFollower(const MObject& oGuideNode, std::string& outError)
{
	if (!isFollower(oGuideNode))
	{
		return false;
	}
	outError = "'" + guideNameOf(oGuideNode) + "' follows its Left guide, so it has no pins of its own: change the Left guide, or turn its mirror off to make it a guide of its own";
	return true;
}

double GuideScene::displaySize()
{
	MObjectArray oNodes;
	for (unsigned int n = 0; findGuideNodes(oNodes) && n < oNodes.length(); ++n)
	{
		const MObject oDraw = drawNodeOf(oNodes[n]);
		if (!oDraw.isNull())
		{
			return MPlug(oDraw, RigDrawNode::aSize).asDouble() / kDrawSizeFraction;
		}
	}
	return DefaultDisplaySize;
}

bool GuideScene::setDisplaySize(double size, MDagModifier& dagMod, std::string& outError)
{
	if (!(size > 0.0))
	{
		outError = "the display size must be more than 0";
		return false;
	}
	MObjectArray oNodes;
	if (!findGuideNodes(oNodes))
	{
		return true;
	}
	for (unsigned int n = 0; n < oNodes.length(); ++n)
	{
		const MObject oDraw = drawNodeOf(oNodes[n]);
		if (!oDraw.isNull())
		{
			dagMod.newPlugValueDouble(MPlug(oDraw, RigDrawNode::aSize), size * kDrawSizeFraction);
		}
		// A follower has no pins of its own: its plugs are fed from the Left guide's.
		Guide guide;
		readSettings(oNodes[n], guide);
		guide = withPinNames(guide);
		const MPlug pPins = plugOf(oNodes[n], GuideNodeAttr::PinMatrix);
		for (unsigned int e = 0; e < pPins.numElements(); ++e)
		{
			const MObject oPin = sourceNode(pPins.elementByPhysicalIndex(e));
			if (oPin.isNull() || !oPin.hasFn(MFn::kTransform))
			{
				continue;
			}
			const PinLook look = pinLook(guide, pPins.elementByPhysicalIndex(e).logicalIndex(), size);
			MMatrix mShape;
			mShape(0, 0) = look.scale;
			mShape(1, 1) = look.scale;
			mShape(2, 2) = look.scale;
			mShape(3, 0) = look.offsetX;
			MPlug pShapeTransform(oPin, RigControlNode::aShapeTransform);
			if (DagUtils::setMatrixPlug(pShapeTransform, mShape, dagMod) != MStatus::kSuccess)
			{
				outError = "a pin could not be resized";
				return false;
			}
		}
	}
	return true;
}

bool GuideScene::setJointCount(const MObject& oGuideNode, int jointCount, MDagModifier& dagMod, std::string& outError)
{
	if (refuseFollower(oGuideNode, outError))
	{
		return false;
	}
	Guide guide;
	std::vector<std::array<double, 16>> pins;
	// A value typed into the jointCount attribute is put back first, outside the undo queue: the resize then records the
	// joint count the guide really has as the value to undo to, and undoing the typed edit lands on the same value.
	const int existing = socketCount(oGuideNode);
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
		const std::size_t old = pins.size();
		// The chain keeps its length: the new pins are spread evenly by length along the line through the old ones, so the ends
		// stay and the pins in between move. The first pin is the origin of the others' space.
		std::vector<VectorMath::Vec3> line{ {} };
		for (std::size_t p = 1; p < old; ++p)
		{
			line.push_back({ pins[p][12], pins[p][13], pins[p][14] });
		}
		const std::vector<GuideCurve::Resampled> spread = GuideCurve::resamplePolyline(line, jointCount);
		if (!spread.empty())
		{
			const int oldJoints = guide.jointCount;
			for (int p = 1; p < jointCount; ++p)
			{
				const GuideCurve::Resampled& at = spread[static_cast<std::size_t>(p)];
				// Pin 0's matrix is in its parent's space, so a pin on the first segment takes pin 1's turn.
				const std::array<double, 16>& base = pins[static_cast<std::size_t>(std::max(at.segment, 1))];
				resize.pinValues.emplace_back(p, withTranslation(base, at.position.x, at.position.y, at.position.z));
			}
			// What hangs from a joint, and a joint's roll, go to the nearest joint of the new spread.
			for (int j = 0; j < oldJoints; ++j)
			{
				resize.jointMap[static_cast<std::size_t>(j)] = (jointCount > 1 && oldJoints > 1) ? static_cast<int>(std::lround(static_cast<double>(j) * (jointCount - 1) / (oldJoints - 1))) : 0;
			}
			for (int j = 0; guideHasJointRollPins(guide) && j < jointCount; ++j)
			{
				resize.rollCopies.emplace_back(j, (jointCount > 1 && oldJoints > 1) ? static_cast<int>(std::lround(static_cast<double>(j) * (oldJoints - 1) / (jointCount - 1))) : 0);
			}
			return resizeGuide(oGuideNode, guide, resize, dagMod, outError);
		}
		// Each new pin is one more step along the last segment.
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
	if (refuseFollower(oGuideNode, outError))
	{
		return false;
	}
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
	if (refuseFollower(oGuideNode, outError))
	{
		return false;
	}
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

namespace
{
	std::string joinErrors(const ValidationReport& report)
	{
		std::string text;
		for (const std::string& error : report.errors)
		{
			text += text.empty() ? "" : "; ";
			text += error;
		}
		return text;
	}

	// A follower becomes a guide of its own: the pins it was solving become real ones under the parent it hangs from, the guides
	// under its joints move to the new sockets, and its Left guide stops mirroring. Everything queues on dagMod.
	bool bakeFollower(const MObject& oFollower, MDagModifier& dagMod, std::string& outError)
	{
		Guide guide;
		readSettings(oFollower, guide);
		guide.isMirrored = false;
		MObject oRoot;
		MObject oSetRoot;
		if (!readFollowerPins(oFollower, guide) || !DagUtils::getMObjectFromName(MString(guide.name.c_str()), oRoot) || oRoot.isNull()
			|| !DagUtils::getMObjectFromName(GuideScene::SetRootName, oSetRoot) || oSetRoot.isNull())
		{
			outError = "'" + guide.name + "' is missing a pin of its Left guide, its root or the set root, so it can't become a guide of its own";
			return false;
		}
		const MObject oParent = MFnDagNode(oRoot).parent(0);
		const bool isParentEnd = plugOf(oFollower, GuideNodeAttr::ParentIsEnd).asBool();
		const MObject oDraw = drawNodeOf(oFollower);
		const double displaySize = oDraw.isNull() ? GuideScene::DefaultDisplaySize : MPlug(oDraw, RigDrawNode::aSize).asDouble() / kDrawSizeFraction;

		// The guides under its joints go to the set root while the follower's nodes are deleted, and back under the new sockets.
		std::vector<std::pair<int, MObject>> children;
		for (int j = 0; j < GuideScene::socketCount(oFollower); ++j)
		{
			for (const MObject& oChild : childrenOf(GuideScene::findSocket(oFollower, j)))
			{
				children.emplace_back(j, oChild);
				dagMod.reparentNode(oChild, oSetRoot);
			}
		}
		const MObject oSourcePin = MPlug(oFollower, RigGuideNode::aMirrorInput).elementByLogicalIndex(0).source().node();
		const MObject oSource = guideNodeOfPin(oSourcePin);
		MStatus status;
		const auto runStep = [&](const char* what)
		{
			status = dagMod.doIt();
			if (!status)
			{
				outError = std::string("the follower's nodes could not be removed (") + what + "): " + status.errorString().asChar();
			}
			return static_cast<bool>(status);
		};
		if (!oSource.isNull())
		{
			dagMod.newPlugValueBool(MPlug(oSource, RigGuideNode::aMirror), false);
			if (!runStep("mirror flag"))
			{
				return false;
			}
		}
		if (!oDraw.isNull())
		{
			dagMod.deleteNode(MFnDagNode(oDraw).parent(0));
			if (!runStep("drawing"))
			{
				return false;
			}
		}
		dagMod.deleteNode(oRoot);
		if (!runStep("root"))
		{
			return false;
		}
		// Deleting the root took the solver with it (its sockets and drawing were the solver's outputs), so there is nothing left
		// to delete unless a scene keeps it by some other connection.
		const std::string solverName = GuideScene::solverNodeName(guide.name);
		if (nodeExists(solverName))
		{
			dagMod.commandToExecute(MString("delete ") + MelUtils::quoted(solverName.c_str()));
			if (!runStep("solver"))
			{
				return false;
			}
		}

		GuideSet set;
		set.guides.push_back(guide);
		ValidationReport report;
		MObjectArray oFirstPins;
		const bool isUnderSetRoot = MObjectHandle(oParent) == MObjectHandle(oSetRoot);
		if (GuideScene::createGuides(set, isUnderSetRoot ? MObject() : oParent, isParentEnd, displaySize, dagMod, oFirstPins, report) != MStatus::kSuccess)
		{
			outError = joinErrors(report);
			return false;
		}
		const MObject oNew = GuideScene::findGuideNode(guide.name);
		for (const auto& [joint, oChild] : children)
		{
			dagMod.reparentNode(oChild, GuideScene::findSocket(oNew, joint));
		}
		status = dagMod.doIt();
		if (!status)
		{
			outError = "the guides under its joints could not be moved";
			return false;
		}
		return true;
	}
}

bool GuideScene::setMirror(const MObject& oGuideNode, bool isMirrored, MDagModifier& dagMod, std::string& outError)
{
	MStatus status;
	const MirrorEditScope mirrorScope;
	Guide guide;
	readSettings(oGuideNode, guide);
	const bool isFollowing = isFollower(oGuideNode);
	const MObject oFollowerOfGuide = isFollowing ? oGuideNode : findGuideNode(guideMirrorName(guide.name));
	// The flag is not consulted: a typed mirror off has already cleared it when this runs, and the follower is still there.
	const bool hasFollower = isFollowing || (!oFollowerOfGuide.isNull() && isFollower(oFollowerOfGuide));

	if (!isMirrored)
	{
		if (hasFollower)
		{
			return bakeFollower(oFollowerOfGuide, dagMod, outError);
		}
		dagMod.newPlugValueBool(MPlug(oGuideNode, RigGuideNode::aMirror), false);
		return static_cast<bool>(dagMod.doIt());
	}
	if (hasFollower)
	{
		return true;
	}

	// Turning mirror on: the set as it would be must be valid (a Left guide, a free Right name, a parent that is mirrored or in the middle).
	GuideSet set;
	ValidationReport report;
	if (readGuides(set, report) != MStatus::kSuccess)
	{
		outError = joinErrors(report);
		return false;
	}
	const int index = findGuide(set, guide.name);
	if (index < 0)
	{
		outError = "'" + guide.name + "' is not a guide of the scene";
		return false;
	}
	set.guides[static_cast<std::size_t>(index)].isMirrored = true;
	validateGuides(set, report, true);
	if (report.hasErrors())
	{
		outError = joinErrors(report);
		return false;
	}

	const std::string name = guideMirrorName(guide.name);
	for (const std::string& nodeName : followerNodeNames(guide, name))
	{
		if (nodeExists(nodeName))
		{
			outError = "a node named '" + nodeName + "' already exists";
			return false;
		}
	}
	std::vector<MObject> pins;
	const MPlug pPins = plugOf(oGuideNode, GuideNodeAttr::PinMatrix);
	for (std::size_t p = 0; p < guidePinNames(guide).size(); ++p)
	{
		pins.push_back(sourceNode(pPins.elementByLogicalIndex(static_cast<unsigned int>(p))));
	}
	MObject oSetRoot;
	if (hasNull(pins) || !DagUtils::getMObjectFromName(SetRootName, oSetRoot) || oSetRoot.isNull())
	{
		outError = "'" + guide.name + "' is missing a pin or the set root";
		return false;
	}
	const MObject oParent = MFnDagNode(pins[0]).parent(0);
	MObject oFollowerParent = oParent;
	MObject oOwner;
	int joint = 0;
	if (findSocketOwner(oParent, oOwner, joint))
	{
		const MObject oOwnerFollower = findGuideNode(guideMirrorName(guideNameOf(oOwner)));
		if (!oOwnerFollower.isNull() && isFollower(oOwnerFollower))
		{
			oFollowerParent = findSocket(oOwnerFollower, joint);
		}
	}
	const double displaySize = DagUtils::getMatrixFromPlug(MPlug(pins[0], RigControlNode::aShapeTransform))(0, 0);

	FollowerNodes nodes;
	status = queueFollowerNodes(guide, name, oFollowerParent, dagMod, nodes);
	if (status != MStatus::kSuccess || dagMod.doIt() != MStatus::kSuccess)
	{
		outError = "the nodes of '" + name + "' could not be made";
		return false;
	}
	dagMod.newPlugValueBool(MPlug(oGuideNode, RigGuideNode::aMirror), true);
	if (queueFollowerWiring(guide, name, nodes, oGuideNode, pins, displaySize, dagMod) != MStatus::kSuccess || dagMod.doIt() != MStatus::kSuccess)
	{
		outError = "'" + name + "' could not be wired to '" + guide.name + "'";
		return false;
	}
	return true;
}

bool GuideScene::duplicateGuide(const MObject& oGuideNode, const std::string& newName, MDagModifier& dagMod, std::vector<std::string>& outNames, std::string& outError)
{
	if (refuseFollower(oGuideNode, outError))
	{
		return false;
	}
	GuideSet set;
	ValidationReport report;
	if (readGuides(set, report) != MStatus::kSuccess)
	{
		outError = joinErrors(report);
		return false;
	}
	const std::string topName = guideNameOf(oGuideNode);

	// The guide and every guide under it, in the order of the file.
	std::vector<std::string> names{ topName };
	for (bool isGrowing = true; isGrowing;)
	{
		isGrowing = false;
		for (const Guide& guide : set.guides)
		{
			const bool isIn = std::find(names.begin(), names.end(), guide.name) != names.end();
			if (!isIn && guide.parent && std::find(names.begin(), names.end(), guide.parent->guide) != names.end())
			{
				names.push_back(guide.name);
				isGrowing = true;
			}
		}
	}
	GuideSet copy;
	if (!extractGuides(set, names, copy, report))
	{
		outError = joinErrors(report);
		return false;
	}

	// New names: the top guide's is the one asked for, the others take the lowest free index. A mirrored guide's Right name must be
	// free too, so it is counted as taken.
	std::set<std::string> taken;
	for (const Guide& guide : set.guides)
	{
		taken.insert(guide.name);
		if (guide.isMirrored)
		{
			taken.insert(guideMirrorName(guide.name));
		}
	}
	std::map<std::string, std::string> renamed;
	for (const Guide& guide : copy.guides)
	{
		std::string name = guide.name == topName && !newName.empty() ? newName : guideFreeName(guide.name, taken);
		while (!name.empty() && guide.isMirrored && taken.count(guideMirrorName(name)) != 0)
		{
			taken.insert(name);
			name = guideFreeName(guide.name, taken);
		}
		if (name.empty())
		{
			outError = "'" + guide.name + "' has no name in the form <name>_##_<L|R|M>_GDE to copy from";
			return false;
		}
		taken.insert(name);
		if (guide.isMirrored)
		{
			taken.insert(guideMirrorName(name));
		}
		renamed[guide.name] = name;
	}
	for (Guide& guide : copy.guides)
	{
		guide.name = renamed[guide.name];
		if (guide.parent && renamed.count(guide.parent->guide) != 0)
		{
			guide.parent->guide = renamed[guide.parent->guide];
		}
		outNames.push_back(guide.name);
	}

	// It hangs from the same joint as the original: the guide whose parent was outside the copy keeps the offsets it had.
	const MObject oFirstPin = sourceNode(plugOf(oGuideNode, GuideNodeAttr::PinMatrix).elementByLogicalIndex(0));
	MObject oSetRoot;
	if (oFirstPin.isNull() || !DagUtils::getMObjectFromName(SetRootName, oSetRoot) || oSetRoot.isNull())
	{
		outError = "'" + topName + "' is missing its first pin or the set root";
		return false;
	}
	const MObject oParent = MFnDagNode(oFirstPin).parent(0);
	const bool isUnderSetRoot = MObjectHandle(oParent) == MObjectHandle(oSetRoot) || oParent.hasFn(MFn::kWorld);
	const double displaySize = DagUtils::getMatrixFromPlug(MPlug(oFirstPin, RigControlNode::aShapeTransform))(0, 0);
	MObjectArray oFirstPins;
	if (createGuides(copy, isUnderSetRoot ? MObject() : oParent, plugOf(oGuideNode, GuideNodeAttr::ParentIsEnd).asBool(), displaySize, dagMod, oFirstPins, report) != MStatus::kSuccess)
	{
		outError = joinErrors(report);
		return false;
	}
	return true;
}

namespace
{
	// Whether any ancestor of the node is one of the roots.
	bool hasAncestorIn(const MObject& oNode, const std::vector<MObjectHandle>& roots)
	{
		MObject oCurrent = oNode;
		for (;;)
		{
			const MFnDagNode fnCurrent(oCurrent);
			if (fnCurrent.parentCount() == 0)
			{
				return false;
			}
			oCurrent = fnCurrent.parent(0);
			if (oCurrent.hasFn(MFn::kWorld))
			{
				return false;
			}
			if (std::find(roots.begin(), roots.end(), MObjectHandle(oCurrent)) != roots.end())
			{
				return true;
			}
		}
	}

	// The transform a guide hangs from: its first pin, or a Right guide's root. Both are named for the guide. A null object when
	// it is gone, as it is for a guide whose pins were deleted by hand.
	MObject rootOfGuide(const MObject& oGuideNode)
	{
		MObject oRoot;
		if (!DagUtils::getMObjectFromName(MString(guideNameOf(oGuideNode).c_str()), oRoot))
		{
			return MObject();
		}
		return oRoot;
	}
}

bool GuideScene::deleteGuide(const MObject& oGuideNode, MDagModifier& dagMod, std::vector<std::string>& outNames, std::string& outError)
{
	if (isFollower(oGuideNode))
	{
		outError = "'" + guideNameOf(oGuideNode) + "' is a Right guide that follows its Left guide: delete the Left guide, or turn its mirror off first";
		return false;
	}
	MObjectArray oAll;
	if (!findGuideNodes(oAll))
	{
		outError = "the guides of the scene could not be listed";
		return false;
	}

	// The guide, its Right guide, and every guide that hangs from any of them: they would be left with nothing to hang from.
	std::vector<MObject> doomed;
	const auto isDoomed = [&doomed](const MObject& oNode)
	{
		return std::any_of(doomed.begin(), doomed.end(), [&oNode](const MObject& oDoomed)
		{
			return MObjectHandle(oDoomed) == MObjectHandle(oNode);
		});
	};
	const auto addWithFollower = [&](const MObject& oNode)
	{
		doomed.push_back(oNode);
		const MObject oFollower = findGuideNode(guideMirrorName(guideNameOf(oNode)));
		if (!oFollower.isNull() && isFollower(oFollower) && !isDoomed(oFollower))
		{
			doomed.push_back(oFollower);
		}
	};
	addWithFollower(oGuideNode);
	for (bool isGrowing = true; isGrowing;)
	{
		isGrowing = false;
		std::vector<MObjectHandle> roots;
		for (const MObject& oDoomed : doomed)
		{
			const MObject oRoot = rootOfGuide(oDoomed);
			if (!oRoot.isNull())
			{
				roots.emplace_back(oRoot);
			}
		}
		for (unsigned int n = 0; n < oAll.length(); ++n)
		{
			const MObject oRoot = isDoomed(oAll[n]) ? MObject() : rootOfGuide(oAll[n]);
			if (!oRoot.isNull() && hasAncestorIn(oRoot, roots))
			{
				addWithFollower(oAll[n]);
				isGrowing = true;
			}
		}
	}

	// A root under another doomed root goes with it. The draw transform hangs under the root, so it goes with the pins.
	std::vector<MObjectHandle> roots;
	for (const MObject& oDoomed : doomed)
	{
		const MObject oRoot = rootOfGuide(oDoomed);
		if (!oRoot.isNull())
		{
			roots.emplace_back(oRoot);
		}
	}
	for (const MObject& oDoomed : doomed)
	{
		const std::string name = guideNameOf(oDoomed);
		outNames.push_back(name);
		const MObject oRoot = rootOfGuide(oDoomed);
		if (!oRoot.isNull() && !hasAncestorIn(oRoot, roots))
		{
			if (dagMod.deleteNode(oRoot) != MStatus::kSuccess)
			{
				outError = "the guide '" + name + "' could not be queued for deletion";
				return false;
			}
		}
	}
	const MStatus status = dagMod.doIt();
	if (status != MStatus::kSuccess)
	{
		outError = std::string("the nodes could not be deleted (") + status.errorString().asChar() + ")";
		return false;
	}
	return true;
}

bool GuideScene::renameGuide(const MObject& oGuideNode, const std::string& newName, MDagModifier& dagMod, std::string& outError)
{
	if (isFollower(oGuideNode))
	{
		outError = "'" + guideNameOf(oGuideNode) + "' is a Right guide that follows its Left guide: rename the Left guide";
		return false;
	}
	Guide guide;
	readSettings(oGuideNode, guide);
	guide = withPinNames(guide);
	if (newName == guide.name)
	{
		outError = "the guide is already named '" + newName + "'";
		return false;
	}

	// The name keeps the guide's side: it is <name>_##_<L|R|M>_GDE with the letter the side has.
	constexpr const char* kSuffix{ "_GDE" };
	constexpr std::size_t kSuffixLength{ 4 };
	NamingConvention::Name parsed;
	const bool isGuideName = newName.size() > kSuffixLength && newName.compare(newName.size() - kSuffixLength, kSuffixLength, kSuffix) == 0;
	if (!isGuideName || !NamingConvention::parse(newName.substr(0, newName.size() - kSuffixLength) + "_JNT", parsed) || parsed.side != guide.side)
	{
		outError = "'" + newName + "' is not a name in the form <name>_##_" + NamingConvention::sideToken(guide.side) + "_GDE, which is what a " + guide.side + " guide takes";
		return false;
	}

	Guide renamed = guide;
	renamed.name = newName;
	const std::vector<std::string> from = guideNodeNames(guide);
	const std::vector<std::string> to = guideNodeNames(renamed);
	for (const std::string& name : to)
	{
		if (nodeExists(name))
		{
			outError = "a node named '" + name + "' already exists";
			return false;
		}
	}
	std::vector<MObject> nodes;
	for (const std::string& name : from)
	{
		MObject oNode;
		if (!DagUtils::getMObjectFromName(MString(name.c_str()), oNode) || oNode.isNull())
		{
			outError = "the guide's node '" + name + "' is missing";
			return false;
		}
		nodes.push_back(oNode);
	}
	for (std::size_t i = 0; i < nodes.size(); ++i)
	{
		if (dagMod.renameNode(nodes[i], to[i].c_str()) != MStatus::kSuccess)
		{
			outError = "the node '" + from[i] + "' could not be queued for a rename";
			return false;
		}
	}
	MStatus status = dagMod.newPlugValueString(MPlug(oGuideNode, RigGuideNode::aGuideName), newName.c_str());
	if (status == MStatus::kSuccess && guide.isMirrored)
	{
		const MObject oFollower = findGuideNode(guideMirrorName(guide.name));
		if (!oFollower.isNull())
		{
			status = dagMod.newPlugValueString(MPlug(oFollower, RigGuideNode::aGuideName), guideMirrorName(newName).c_str());
		}
	}
	if (status != MStatus::kSuccess || dagMod.doIt() != MStatus::kSuccess)
	{
		outError = "the nodes could not be renamed";
		return false;
	}
	return true;
}
