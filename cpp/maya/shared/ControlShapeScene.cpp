#include "maya/shared/ControlShapeScene.h"
#include "core/ControlShapes.h"
#include "maya/shared/RigControlScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Side.h"
#include "maya/shared/Utilities.h"

#include <array>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <maya/MColor.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MMatrix.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>

namespace
{
	const ControlShape* findShape(const ControlShapeMap& shapes, const ControlMarkup& markup)
	{
		auto sideIt = shapes.find(markup.side);
		if (sideIt == shapes.end())
		{
			return nullptr;
		}
		auto usageIt = sideIt->second.find(markup.usage);
		return usageIt != sideIt->second.end() ? &usageIt->second : nullptr;
	}
}

ControlShape ControlShapeScene::getControlShape(const MObject& oControl)
{
	ControlShape shape;
	shape.shapeType = RigControlScene::getShapeTypePlug(oControl).asString().asChar();

	const MObjectArray oShapes = RigControlScene::getCurveShapes(oControl);
	if (oShapes.length() > 0)
	{
		shape.wireframeAlpha = RigControlScene::getCurveAlpha(oShapes[0]);
		shape.xray = RigControlScene::getCurveXray(oShapes[0]);
	}
	// A control with no state, or a bad one, was placed with the identity.
	const MPlug pState = RigControlScene::getShapeStatePlug(oControl);
	if (!pState.isNull())
	{
		parseShapeState(pState.asString().asChar(), shape.transform);
	}
	return shape;
}

MStatus ControlShapeScene::setControlShape(const MObject& oControl, const ControlShape& shape, MDagModifier& dagMod)
{
	MStatus status;
	ShapeType shapeType = ShapeType::Box;
	if (!findShapeType(shape.shapeType, shapeType))
	{
		MGlobal::displayError(MString("Unknown shape type '") + shape.shapeType.c_str() + "' for " + DagUtils::getPartialPathName(oControl));
		return MStatus::kFailure;
	}

	// A control keeps its first curves and only their points change, so a transform is never left without a shape. The points
	// go to the curve's `create` input, since its control points are locked. A file with
	// more curves than the control has adds shapes, and one with fewer deletes the extra ones. Every curve is colored again,
	// by the control's side except for a part with a color of its own (Axis), so a change of shape type never leaves a
	// curve in the old shape's part color. A control with no readable markup keeps the color of its first curve.
	const MObjectArray oOldShapes = RigControlScene::getCurveShapes(oControl);
	const MString controlName = MFnDependencyNode(oControl).name();
	MColor sideColor(1.0f, 1.0f, 1.0f);
	ControlMarkup markup;
	if (RigTraversal::getControlMarkup(oControl, markup))
	{
		sideColor = getColorFromSide(getSideFromString(markup.side));
	}
	else if (oOldShapes.length() > 0)
	{
		sideColor = RigControlScene::getCurveColor(oOldShapes[0]);
	}

	const std::vector<ShapeCurve>& shapeCurves = getShapeCurves(shapeType);
	const ShapeCurvePoints curves = getShapeCurvePoints(shapeType, shape.transform);
	for (std::size_t c = 0; c < curves.size(); ++c)
	{
		const MPointArray points = RigControlScene::toPointArray(curves[c]);
		const ShapeCurve& part = shapeCurves[c];
		const MColor color = part.hasColor ? MColor(part.color.r, part.color.g, part.color.b) : sideColor;
		const float alpha = static_cast<float>(shape.wireframeAlpha);
		if (c < oOldShapes.length())
		{
			const MObject& oOld = oOldShapes[static_cast<unsigned int>(c)];
			CHECK_MSTATUS_AND_RETURN_IT(RigControlScene::queueCurvePoints(dagMod, oOld, points));
			CHECK_MSTATUS_AND_RETURN_IT(RigControlScene::queueCurveColor(dagMod, oOld, color, alpha));
			CHECK_MSTATUS_AND_RETURN_IT(RigControlScene::queueCurveXray(dagMod, oOld, shape.xray));
		}
		else
		{
			// The path is known now: the control exists and the shape is named under it, so no collision renames it.
			const MString shapeName = controlName + "Shape" + MString(std::to_string(c).c_str());
			CHECK_MSTATUS_AND_RETURN_IT(RigControlScene::queueCurveShape(dagMod, oControl, points, color, alpha, shape.xray, shapeName));
			CHECK_MSTATUS_AND_RETURN_IT(RigControlScene::queueCurveLock(dagMod, MFnDagNode(oControl).fullPathName() + "|" + shapeName));
		}
	}
	for (unsigned int c = static_cast<unsigned int>(curves.size()); c < oOldShapes.length(); ++c)
	{
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.deleteNode(oOldShapes[c]));
	}
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(RigControlScene::getShapeTypePlug(oControl), getShapeTypeString(shapeType)));
	// A control from before the attribute existed has none. It is added when the rig is rebuilt, so there is nothing to keep.
	const MPlug pState = RigControlScene::getShapeStatePlug(oControl);
	if (!pState.isNull())
	{
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(pState, serializeShapeState(shape.transform).c_str()));
	}
	return MStatus::kSuccess;
}

MStatus ControlShapeScene::getRigControlShapes(const MObject& oRigRoot, ControlShapeMap& outShapes, MStringArray& outControlNames)
{
	MObjectArray oControls;
	MStatus status = RigTraversal::getRigControls(oRigRoot, RigControlFilter{}, oControls);
	if (!status)
	{
		return status;
	}

	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		ControlMarkup markup;
		status = RigTraversal::getControlMarkup(oControls[i], markup);
		if (!status)
		{
			return status;
		}
		outShapes[markup.side][markup.usage] = getControlShape(oControls[i]);
		outControlNames.append(DagUtils::getPartialPathName(oControls[i]));
	}
	return MStatus::kSuccess;
}

MStatus ControlShapeScene::setRigControlShapes(const MObject& oRigRoot, const ControlShapeMap& shapes, MDagModifier& dgMod, MStringArray& outAppliedNames)
{
	MObjectArray oControls;
	MStatus status = RigTraversal::getRigControls(oRigRoot, RigControlFilter{}, oControls);
	if (!status)
	{
		return status;
	}

	std::set<std::pair<std::string, std::string>> usedEntries;
	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		ControlMarkup markup;
		status = RigTraversal::getControlMarkup(oControls[i], markup);
		if (!status)
		{
			return status;
		}

		const ControlShape* pShape = findShape(shapes, markup);
		if (pShape == nullptr)
		{
			MGlobal::displayWarning(DagUtils::getPartialPathName(oControls[i]) + " (" + markup.side.c_str() + ", " + markup.usage.c_str()
				+ ") has no entry in the shape file, so it keeps its shape.");
			continue;
		}

		status = setControlShape(oControls[i], *pShape, dgMod);
		if (!status)
		{
			return status;
		}
		usedEntries.insert({ markup.side, markup.usage });
		outAppliedNames.append(DagUtils::getPartialPathName(oControls[i]));
	}

	for (const auto& [side, usages] : shapes)
	{
		for (const auto& [usage, shape] : usages)
		{
			if (usedEntries.count({ side, usage }) == 0)
			{
				MGlobal::displayWarning(MString("The shape file has an entry for (") + side.c_str() + ", " + usage.c_str()
					+ "), but the rig has no control with that markup.");
			}
		}
	}
	return MStatus::kSuccess;
}

MStatus ControlShapeScene::mirrorRigControlShapes(const MObject& oRigRoot, const std::string& sourceSide, MDagModifier& dgMod, MStringArray& outChangedNames)
{
	MObjectArray oSources;
	MObjectArray oMirrors;
	MStatus status = RigTraversal::getMirrorControlPairs(oRigRoot, sourceSide, oSources, oMirrors);
	if (!status)
	{
		return status;
	}

	// Reflection across world X = 0.
	MMatrix mReflect;
	mReflect[0][0] = -1.0;

	for (unsigned int i = 0; i < oSources.length(); ++i)
	{
		const MObject& oMirror = oMirrors[i];

		MMatrix mSourceRest;
		MMatrix mMirrorRest;
		status = RigTraversal::getControlRestWorld(oSources[i], mSourceRest);
		if (status)
		{
			status = RigTraversal::getControlRestWorld(oMirror, mMirrorRest);
		}
		if (!status)
		{
			return status;
		}

		// A point p of the source sits at p * W_source in world. The mirror's point lands on it reflected: p' * W_mirror == p * W_source * R.
		const MMatrix mToMirror = mSourceRest * mReflect * mMirrorRest.inverse();

		ControlShape shape = getControlShape(oSources[i]);
		// The curves are the library shape through the transform, so through the mirror as well they are the same library
		// shape through both matrices. The shape's type, xray and alpha come across as they are.
		shape.transform = RigControlScene::toShapeMatrix(RigControlScene::toMatrix(shape.transform) * mToMirror);

		status = setControlShape(oMirror, shape, dgMod);
		if (!status)
		{
			return status;
		}
		outChangedNames.append(DagUtils::getPartialPathName(oMirror));
	}
	return MStatus::kSuccess;
}
