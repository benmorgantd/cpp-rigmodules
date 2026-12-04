#include "maya/nodes/RigGuideNode.h"
#include "core/Constants.h"
#include "core/GuideDraw.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/RigTemplateValidation.h"
#include "maya/shared/GuideScene.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <string>
#include <vector>

#include <maya/MArrayDataBuilder.h>
#include <maya/MArrayDataHandle.h>
#include <maya/MFileIO.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MMatrix.h>
#include <maya/MNodeMessage.h>

MTypeId RigGuideNode::id(0x002198);

MObject RigGuideNode::aGuideName;
MObject RigGuideNode::aKind;
MObject RigGuideNode::aSide;
MObject RigGuideNode::aMirror;
MObject RigGuideNode::aExport;
MObject RigGuideNode::aSkin;
MObject RigGuideNode::aPlacement;
MObject RigGuideNode::aJointCount;
MObject RigGuideNode::aPlanar;
MObject RigGuideNode::aShapeCount;
MObject RigGuideNode::aStretch;
MObject RigGuideNode::aSpacing;
MObject RigGuideNode::aSegmentLengths;
MObject RigGuideNode::aEndOrient;
MObject RigGuideNode::aFootJoints;
MObject RigGuideNode::aJointNames;
MObject RigGuideNode::aParentIsEnd;
MObject RigGuideNode::aJointHasChild;
MObject RigGuideNode::aPinMatrix;
MObject RigGuideNode::aParentMatrix;
MObject RigGuideNode::aJointMatrix;
MObject RigGuideNode::aLocalMatrix;
MObject RigGuideNode::aAnchorMatrix;
MObject RigGuideNode::aGuideScale;
MObject RigGuideNode::aWarnings;
MObject RigGuideNode::aFrameParent;
MObject RigGuideNode::aFrameAxesOnly;
MObject RigGuideNode::aLineEnds;
MObject RigGuideNode::aLineColors;
MObject RigGuideNode::aPlanePoints;
MObject RigGuideNode::aPlaneSizes;
MObject RigGuideNode::aRingPoints;
MObject RigGuideNode::aRingColors;

namespace
{
	constexpr const char* kSideNames[3]{ SideNames::Center, SideNames::Left, SideNames::Right };

	// Every attribute compute() writes: each is affected by every input.
	std::vector<const MObject*> outputAttributes()
	{
		return { &RigGuideNode::aJointMatrix, &RigGuideNode::aLocalMatrix, &RigGuideNode::aAnchorMatrix, &RigGuideNode::aGuideScale,
			&RigGuideNode::aWarnings, &RigGuideNode::aFrameParent, &RigGuideNode::aFrameAxesOnly, &RigGuideNode::aLineEnds,
			&RigGuideNode::aLineColors, &RigGuideNode::aPlanePoints, &RigGuideNode::aPlaneSizes, &RigGuideNode::aRingPoints,
			&RigGuideNode::aRingColors };
	}

	// Elements that are not connected stay the identity.
	std::vector<MMatrix> readMatrixArray(MDataBlock& data, const MObject& oAttr, std::size_t count)
	{
		std::vector<MMatrix> result(count);
		MArrayDataHandle hArray = data.inputArrayValue(oAttr);
		for (std::size_t i = 0; i < count; ++i)
		{
			if (hArray.jumpToElement(static_cast<unsigned int>(i)) == MStatus::kSuccess)
			{
				result[i] = hArray.inputValue().asMatrix();
			}
		}
		return result;
	}

	MStatus writeMatrixArray(MDataBlock& data, const MObject& oAttr, const std::vector<MMatrix>& values)
	{
		MStatus status;
		MArrayDataHandle hArray = data.outputArrayValue(oAttr, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MArrayDataBuilder builder(&data, oAttr, static_cast<unsigned int>(values.size()), &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		for (std::size_t i = 0; i < values.size(); ++i)
		{
			MDataHandle hElement = builder.addElement(static_cast<unsigned int>(i), &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			hElement.setMMatrix(values[i]);
		}
		status = hArray.set(builder);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return hArray.setAllClean();
	}

	// The matrix with its three axes made unit length: what a parent anchor's world is once the scale it carries for the
	// guides under it is taken off, so it is the parent joint's own world.
	VectorMath::Mat4 withoutScale(const VectorMath::Mat4& m)
	{
		using namespace VectorMath;
		return makeFrame(normalized(row(m, 0), { 1.0, 0.0, 0.0 }), normalized(row(m, 1), { 0.0, 1.0, 0.0 }), normalized(row(m, 2), { 0.0, 0.0, 1.0 }), origin(m));
	}
}

RigGuideNode::RigGuideNode()
{
}

RigGuideNode::~RigGuideNode()
{
}

void* RigGuideNode::creator()
{
	return new RigGuideNode();
}

MStatus RigGuideNode::initialize()
{
	MStatus status;
	MFnEnumAttribute eAttr;
	MFnMatrixAttribute mAttr;
	MFnNumericAttribute nAttr;
	MFnTypedAttribute tAttr;

	// Settings: authoring data, saved with the scene, never animated.
	aGuideName = tAttr.create(GuideNodeAttr::GuideName, GuideNodeAttr::GuideName, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aGuideName));

	aKind = eAttr.create(GuideNodeAttr::Kind, GuideNodeAttr::Kind, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (short kind = 0; kind <= static_cast<short>(GuideKind::Marker); ++kind)
	{
		CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guideKindName(static_cast<GuideKind>(kind)), kind));
	}
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aKind));

	aSide = eAttr.create(GuideNodeAttr::Side, GuideNodeAttr::Side, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (short side = 0; side < 3; ++side)
	{
		CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(kSideNames[side], side));
	}
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aSide));

	const auto addFlag = [&](MObject& oAttr, const char* name, bool defaultValue)
	{
		oAttr = nAttr.create(name, name, MFnNumericData::kBoolean, defaultValue, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nAttr.setKeyable(false);
		return addAttribute(oAttr);
	};
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aMirror, GuideNodeAttr::Mirror, false));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aExport, GuideNodeAttr::Export, true));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aSkin, GuideNodeAttr::Skin, true));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aPlanar, GuideNodeAttr::Planar, false));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aStretch, GuideNodeAttr::Stretch, false));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aFootJoints, GuideNodeAttr::FootJoints, false));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aParentIsEnd, GuideNodeAttr::ParentIsEnd, false));

	aJointCount = nAttr.create(GuideNodeAttr::JointCount, GuideNodeAttr::JointCount, MFnNumericData::kInt, 1, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(1);
	nAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aJointCount));

	aPlacement = eAttr.create(GuideNodeAttr::Placement, GuideNodeAttr::Placement, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guidePlacementName(GuidePlacement::Pins), static_cast<short>(GuidePlacement::Pins)));
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guidePlacementName(GuidePlacement::Curve), static_cast<short>(GuidePlacement::Curve)));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aPlacement));

	aSpacing = eAttr.create(GuideNodeAttr::Spacing, GuideNodeAttr::Spacing, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guideSpacingName(GuideSpacing::Even), static_cast<short>(GuideSpacing::Even)));
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guideSpacingName(GuideSpacing::Ends), static_cast<short>(GuideSpacing::Ends)));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aSpacing));

	aShapeCount = nAttr.create(GuideNodeAttr::ShapeCount, GuideNodeAttr::ShapeCount, MFnNumericData::kInt, 2, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(2);
	nAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aShapeCount));

	aSegmentLengths = tAttr.create(GuideNodeAttr::SegmentLengths, GuideNodeAttr::SegmentLengths, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aSegmentLengths));

	aEndOrient = eAttr.create(GuideNodeAttr::EndOrient, GuideNodeAttr::EndOrient, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guideEndOrientName(GuideEndOrient::Plane), 0));
	CHECK_MSTATUS_AND_RETURN_IT(eAttr.addField(guideEndOrientName(GuideEndOrient::Pin), 1));
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aEndOrient));

	aJointNames = tAttr.create(GuideNodeAttr::JointNames, GuideNodeAttr::JointNames, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aJointNames));

	aJointHasChild = nAttr.create(GuideNodeAttr::JointHasChild, GuideNodeAttr::JointHasChild, MFnNumericData::kBoolean, false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setArray(true);
	nAttr.setKeyable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aJointHasChild));

	// Inputs
	aPinMatrix = mAttr.create(GuideNodeAttr::PinMatrix, GuideNodeAttr::PinMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setArray(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aPinMatrix));

	aParentMatrix = mAttr.create(GuideNodeAttr::ParentMatrix, GuideNodeAttr::ParentMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aParentMatrix));

	// Outputs
	const auto addMatrixOutput = [&](MObject& oAttr, const char* name)
	{
		oAttr = mAttr.create(name, name, MFnMatrixAttribute::kDouble, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		mAttr.setArray(true);
		mAttr.setUsesArrayDataBuilder(true);
		mAttr.setWritable(false);
		mAttr.setStorable(false);
		return addAttribute(oAttr);
	};
	CHECK_MSTATUS_AND_RETURN_IT(addMatrixOutput(aJointMatrix, GuideNodeAttr::JointMatrix));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrixOutput(aLocalMatrix, GuideNodeAttr::LocalMatrix));
	CHECK_MSTATUS_AND_RETURN_IT(addMatrixOutput(aAnchorMatrix, GuideNodeAttr::AnchorMatrix));

	aGuideScale = nAttr.create(GuideNodeAttr::GuideScale, GuideNodeAttr::GuideScale, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setWritable(false);
	nAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aGuideScale));

	aWarnings = tAttr.create(GuideNodeAttr::Warnings, GuideNodeAttr::Warnings, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	tAttr.setWritable(false);
	tAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aWarnings));

	const auto addDrawOutput = [&](MObject& oAttr, const char* name, MFnData::Type type)
	{
		oAttr = tAttr.create(name, name, type, MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		tAttr.setWritable(false);
		tAttr.setStorable(false);
		return addAttribute(oAttr);
	};
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aFrameParent, GuideNodeAttr::FrameParent, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aFrameAxesOnly, GuideNodeAttr::FrameAxesOnly, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aLineEnds, GuideNodeAttr::LineEnds, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aLineColors, GuideNodeAttr::LineColors, MFnData::kVectorArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aPlanePoints, GuideNodeAttr::PlanePoints, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aPlaneSizes, GuideNodeAttr::PlaneSizes, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aRingPoints, GuideNodeAttr::RingPoints, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addDrawOutput(aRingColors, GuideNodeAttr::RingColors, MFnData::kVectorArray));

	// AFFECTS RELATIONSHIPS
	const MObject* inputs[]{ &aGuideName, &aKind, &aSide, &aPlacement, &aJointCount, &aPlanar, &aShapeCount, &aStretch, &aSpacing, &aSegmentLengths, &aEndOrient, &aFootJoints, &aJointHasChild, &aPinMatrix, &aParentMatrix };
	for (const MObject* oInput : inputs)
	{
		for (const MObject* oOutput : outputAttributes())
		{
			CHECK_MSTATUS_AND_RETURN_IT(attributeAffects(*oInput, *oOutput));
		}
	}
	return MStatus::kSuccess;
}

void RigGuideNode::postConstructor()
{
	// The edit is watched with an attribute-changed callback, which Maya drops with the node.
	MStatus status;
	MObject oThis = thisMObject();
	MNodeMessage::addAttributeChangedCallback(oThis, onAttributeChanged, nullptr, &status);
	CHECK_MSTATUS(status);
}

void RigGuideNode::onAttributeChanged(MNodeMessage::AttributeMessage message, MPlug& plug, MPlug&, void*)
{
	// A jointCount that no longer matches the joints the chain has was typed by hand. Undo, redo and a file load set it too,
	// but then the scene is being put back as it was and the joints follow.
	if (!(message & MNodeMessage::kAttributeSet) || plug.attribute() != aJointCount || MGlobal::isUndoing() || MGlobal::isRedoing()
		|| MFileIO::isReadingFile() || MFileIO::isOpeningFile())
	{
		return;
	}
	const MObject oNode = plug.node();
	const int value = plug.asInt();
	const int existing = GuideScene::anchorCount(oNode);
	// A guide being made has its count set before its anchors exist: that is not an edit.
	if (existing > 0 && value != existing && MPlug(oNode, aKind).asShort() == static_cast<short>(GuideKind::Chain))
	{
		// The command puts the typed value back and resizes, so the edit is one undo step. It runs on idle because the graph
		// can't be changed from inside the callback.
		// evalDeferred, not executeCommandOnIdle: it is the queue a script can flush, which the tests do.
		const MString command = MString("evalDeferred \"setRigGuideJointCount -jointCount ") + value + " \\\"" + MPlug(oNode, aGuideName).asString() + "\\\"\"";
		MGlobal::executeCommand(command, false, false);
	}
}

MStatus RigGuideNode::compute(const MPlug& plug, MDataBlock& data)
{
	const MObject oAttr = plug.attribute();
	const std::vector<const MObject*> outputs = outputAttributes();
	const bool isOutput = std::any_of(outputs.begin(), outputs.end(), [&](const MObject* oOutput)
	{
		return *oOutput == oAttr;
	});
	if (!isOutput)
	{
		return MStatus::kUnknownParameter;
	}
	MStatus status;

	Guide guide;
	guide.name = data.inputValue(aGuideName).asString().asChar();
	guide.kind = static_cast<GuideKind>(data.inputValue(aKind).asShort());
	guide.side = kSideNames[std::min<short>(std::max<short>(data.inputValue(aSide).asShort(), 0), 2)];
	guide.jointCount = data.inputValue(aJointCount).asInt();
	guide.isPlanar = data.inputValue(aPlanar).asBool();
	guide.placement = data.inputValue(aPlacement).asShort() == static_cast<short>(GuidePlacement::Curve) ? GuidePlacement::Curve : GuidePlacement::Pins;
	guide.shapeCount = data.inputValue(aShapeCount).asInt();
	guide.isStretched = data.inputValue(aStretch).asBool();
	guide.spacing = data.inputValue(aSpacing).asShort() == static_cast<short>(GuideSpacing::Ends) ? GuideSpacing::Ends : GuideSpacing::Even;
	guide.segmentLengths = guideSegmentLengthsFromText(data.inputValue(aSegmentLengths).asString().asChar());
	guide.endOrient = static_cast<GuideEndOrient>(data.inputValue(aEndOrient).asShort());
	guide.hasFootJoints = data.inputValue(aFootJoints).asBool();

	const std::vector<std::string> pinNames = guidePinNames(guide);
	for (const std::string& pinName : pinNames)
	{
		GuidePin pin;
		pin.name = pinName;
		guide.pins.push_back(pin);
	}
	const std::size_t jointCount = static_cast<std::size_t>(guideJointCount(guide));

	const std::vector<MMatrix> pinWorlds = readMatrixArray(data, aPinMatrix, pinNames.size());
	std::vector<VectorMath::Mat4> pins;
	for (const MMatrix& mPin : pinWorlds)
	{
		pins.push_back(MathUtils::toMat4(mPin));
	}

	std::vector<char> hasChild(jointCount, 0);
	MArrayDataHandle hHasChild = data.inputArrayValue(aJointHasChild);
	for (std::size_t j = 0; j < jointCount; ++j)
	{
		if (hHasChild.jumpToElement(static_cast<unsigned int>(j)) == MStatus::kSuccess)
		{
			hasChild[j] = hHasChild.inputValue().asBool() ? 1 : 0;
		}
	}

	// A guide hangs from a joint anchor or from the set's root: either way the first pin's parent is the world its pins are
	// relative to, so its unscaled form is the parent joint for the rest and offsets.
	const VectorMath::Mat4 parentWorld = withoutScale(MathUtils::toMat4(data.inputValue(aParentMatrix).asMatrix()));
	ValidationReport report;
	// The segment lengths are stored in the file's units, and the pins are in the scene's, which the set's scale (the first
	// pin's world scale) turns the file's into.
	const double guideScale = VectorMath::length(VectorMath::row(pins[0], 0));
	for (double& length : guide.segmentLengths)
	{
		length *= guideScale;
	}
	const GuideSolve::SolvedGuide solved = GuideSolve::solveGuideFromWorlds(guide, pins, &parentWorld, hasChild, report);

	const MMatrix mFirstPinInverse = pinWorlds[0].inverse();
	std::vector<MMatrix> worlds;
	std::vector<MMatrix> locals;
	std::vector<MMatrix> anchors;
	if (solved.marker)
	{
		worlds.push_back(MathUtils::toMMatrix(solved.marker->world));
		locals.push_back(MathUtils::toMMatrix(solved.marker->offsetLocal));
	}
	for (const GuideSolve::SolvedJoint& joint : solved.joints)
	{
		worlds.push_back(MathUtils::toMMatrix(joint.world));
		locals.push_back(MathUtils::toMMatrix(joint.local));
		VectorMath::Mat4 scaled = joint.world;
		for (int r = 0; r < 3; ++r)
		{
			scaled.m[r][0] *= guideScale;
			scaled.m[r][1] *= guideScale;
			scaled.m[r][2] *= guideScale;
		}
		anchors.push_back(MathUtils::toMMatrix(scaled) * mFirstPinInverse);
	}

	status = writeMatrixArray(data, aJointMatrix, worlds);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = writeMatrixArray(data, aLocalMatrix, locals);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = writeMatrixArray(data, aAnchorMatrix, anchors);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	std::string warnings;
	for (const std::string& warning : report.warnings)
	{
		warnings += warning;
		warnings += '\n';
	}
	data.outputValue(aGuideScale).setDouble(guideScale);
	data.outputValue(aWarnings).setString(warnings.c_str());
	data.setClean(aGuideScale);
	data.setClean(aWarnings);

	const GuideDraw::Primitives draw = GuideDraw::build(guide, pins, solved, !report.warnings.empty());
	const auto writeInts = [&](const MObject& oOutput, const std::vector<int>& values)
	{
		MDataHandle hOutput = data.outputValue(oOutput);
		const MStatus writeStatus = ArrayDataUtils::setInts(hOutput, values);
		data.setClean(oOutput);
		return writeStatus;
	};
	const auto writePoints = [&](const MObject& oOutput, const std::vector<VectorMath::Vec3>& values)
	{
		MDataHandle hOutput = data.outputValue(oOutput);
		const MStatus writeStatus = ArrayDataUtils::setPoints(hOutput, values);
		data.setClean(oOutput);
		return writeStatus;
	};
	const auto writeVectors = [&](const MObject& oOutput, const std::vector<VectorMath::Vec3>& values)
	{
		MDataHandle hOutput = data.outputValue(oOutput);
		const MStatus writeStatus = ArrayDataUtils::setVectors(hOutput, values);
		data.setClean(oOutput);
		return writeStatus;
	};
	CHECK_MSTATUS_AND_RETURN_IT(writeInts(aFrameParent, draw.frameParents));
	CHECK_MSTATUS_AND_RETURN_IT(writeInts(aFrameAxesOnly, std::vector<int>(draw.frameAxesOnly.begin(), draw.frameAxesOnly.end())));
	CHECK_MSTATUS_AND_RETURN_IT(writePoints(aLineEnds, draw.lineEnds));
	CHECK_MSTATUS_AND_RETURN_IT(writeVectors(aLineColors, draw.lineColors));
	CHECK_MSTATUS_AND_RETURN_IT(writePoints(aPlanePoints, draw.planePoints));
	CHECK_MSTATUS_AND_RETURN_IT(writeInts(aPlaneSizes, draw.planeSizes));
	CHECK_MSTATUS_AND_RETURN_IT(writePoints(aRingPoints, draw.ringPoints));
	CHECK_MSTATUS_AND_RETURN_IT(writeVectors(aRingColors, draw.ringColors));
	return MStatus::kSuccess;
}
