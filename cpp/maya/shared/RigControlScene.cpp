#include "maya/shared/RigControlScene.h"
#include "core/Constants.h"
#include "core/ControlShapeFile.h"
#include "core/NamingConvention.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/shared/Utilities.h"

#include <string>

#include <maya/MColor.h>
#include <maya/MDoubleArray.h>
#include <maya/MFnDagNode.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnNurbsCurve.h>
#include <maya/MFnNurbsCurveData.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MNamespace.h>
#include <maya/MNodeClass.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>

namespace
{
	// Maya's own attributes of a nurbsCurve, looked up once from the node class, which needs no node.
	struct CurveShapeAttrs
	{
		MObject create;   // The curve's geometry when nothing is connected to it
		MObject visibility;
		MObject overrideEnabled;
		MObject overrideRGBColors;
		MObject overrideColorRGB;
		MObject overrideColorA;
		MObject alwaysDrawOnTop;
	};

	const CurveShapeAttrs& getCurveShapeAttrs()
	{
		static const CurveShapeAttrs attrs = []()
		{
			const MNodeClass nodeClass("nurbsCurve");
			CurveShapeAttrs found;
			found.create = nodeClass.attribute("create");
			found.visibility = nodeClass.attribute("visibility");
			found.overrideEnabled = nodeClass.attribute("overrideEnabled");
			found.overrideRGBColors = nodeClass.attribute("overrideRGBColors");
			found.overrideColorRGB = nodeClass.attribute("overrideColorRGB");
			found.overrideColorA = nodeClass.attribute("overrideColorA");
			found.alwaysDrawOnTop = nodeClass.attribute("alwaysDrawOnTop");
			return found;
		}();
		return attrs;
	}
}

MStatus RigControlScene::queueCurvePoints(MDagModifier& dagMod, const MObject& oShape, const MPointArray& points)
{
	// Degree 1: one knot for each CV, spaced by 1.
	MStatus status;
	MDoubleArray knots;
	for (unsigned int i = 0; i < points.length(); ++i)
	{
		knots.append(static_cast<double>(i));
	}
	MFnNurbsCurveData fnData;
	MObject oData = fnData.create(&status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MFnNurbsCurve fnCurve;
	fnCurve.create(points, knots, 1, MFnNurbsCurve::kOpen, false, false, oData, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return dagMod.newPlugValue(MPlug(oShape, getCurveShapeAttrs().create), oData);
}

MStatus RigControlScene::queueCurveShape(
	MDagModifier& dagMod,
	const MObject& oControl,
	const MPointArray& points,
	const MColor& color,
	float alpha,
	bool xray,
	const MString& shapeName)
{
	MStatus status;
	const CurveShapeAttrs& attrs = getCurveShapeAttrs();

	const MObject oShape = dagMod.createNode("nurbsCurve", oControl, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (shapeName.length() > 0)
	{
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.renameNode(oShape, shapeName));
	}

	CHECK_MSTATUS_AND_RETURN_IT(queueCurvePoints(dagMod, oShape, points));

	// Drawn in the control's color, and in front of meshes when xray.
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(MPlug(oShape, attrs.overrideEnabled), true));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(MPlug(oShape, attrs.overrideRGBColors), 1));
	CHECK_MSTATUS_AND_RETURN_IT(queueCurveColor(dagMod, oShape, color, alpha));
	CHECK_MSTATUS_AND_RETURN_IT(queueCurveXray(dagMod, oShape, xray));

	// The control's shown, which a module drives, decides whether the curve draws.
	return dagMod.connect(RigControlScene::getShownPlug(oControl), MPlug(oShape, attrs.visibility));
}

MStatus RigControlScene::queueCurveColor(MDagModifier& dagMod, const MObject& oShape, const MColor& color, float alpha)
{
	const CurveShapeAttrs& attrs = getCurveShapeAttrs();
	const MPlug pColor(oShape, attrs.overrideColorRGB);
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pColor.child(0), color.r));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pColor.child(1), color.g));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pColor.child(2), color.b));
	return dagMod.newPlugValueFloat(MPlug(oShape, attrs.overrideColorA), alpha);
}

MColor RigControlScene::getCurveColor(const MObject& oShape)
{
	const MPlug pColor(oShape, getCurveShapeAttrs().overrideColorRGB);
	return MColor(pColor.child(0).asFloat(), pColor.child(1).asFloat(), pColor.child(2).asFloat());
}

float RigControlScene::getCurveAlpha(const MObject& oShape)
{
	return MPlug(oShape, getCurveShapeAttrs().overrideColorA).asFloat();
}

ShapeMatrix RigControlScene::toShapeMatrix(const MMatrix& matrix)
{
	ShapeMatrix out;
	for (unsigned int k = 0; k < 16; ++k)
	{
		out[k] = matrix(k / 4, k % 4);
	}
	return out;
}

MPointArray RigControlScene::toPointArray(const std::vector<std::array<double, 3>>& points)
{
	MPointArray out;
	for (const std::array<double, 3>& p : points)
	{
		out.append(MPoint(p[0], p[1], p[2]));
	}
	return out;
}

MMatrix RigControlScene::toMatrix(const ShapeMatrix& matrix)
{
	MMatrix out;
	for (unsigned int k = 0; k < 16; ++k)
	{
		out[k / 4][k % 4] = matrix[k];
	}
	return out;
}

MStatus RigControlScene::queueCurveXray(MDagModifier& dagMod, const MObject& oShape, bool xray)
{
	return dagMod.newPlugValueBool(MPlug(oShape, getCurveShapeAttrs().alwaysDrawOnTop), xray);
}

MStatus RigControlScene::queueCurveLock(MDagModifier& dagMod, const MString& shapePath)
{
	return dagMod.commandToExecute(MString("setAttr -lock true ") + MelUtils::quoted(shapePath + ".controlPoints"));
}

bool RigControlScene::getCurveXray(const MObject& oShape)
{
	return MPlug(oShape, getCurveShapeAttrs().alwaysDrawOnTop).asBool();
}

// Fresh attribute objects for each control, as the other scene helpers do: an attribute object is added to one node.
MStatus RigControlScene::addControlAttributes(MDagModifier& dagMod, const MObject& oControl)
{
	MStatus status;
	MFnMessageAttribute msgAttr;
	MFnTypedAttribute tAttr;
	MFnNumericAttribute nAttr;

	MObject oRigModule = msgAttr.create(RigControlNodeAttr::RigModule, RigControlNodeAttr::RigModule, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(oControl, oRigModule));

	MObject oMarkup = tAttr.create(RigControlNodeAttr::ControlMarkup, RigControlNodeAttr::ControlMarkup, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(tAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(oControl, oMarkup));

	// A name, not an enum, so the file does not store every shape name on every control.
	MObject oShapeType = tAttr.create(RigControlNodeAttr::ShapeType, RigControlNodeAttr::ShapeType, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(tAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(oControl, oShapeType));

	// The placement of the library shape, so a tool that changes the shape type can place the new one the same way.
	MObject oShapeState = tAttr.create(RigControlNodeAttr::ShapeState, RigControlNodeAttr::ShapeState, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(tAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(dagMod.addAttribute(oControl, oShapeState));

	MObject oShown = nAttr.create(RigControlNodeAttr::Shown, RigControlNodeAttr::Shown, MFnNumericData::kBoolean, true, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
	return dagMod.addAttribute(oControl, oShown);
}

bool RigControlScene::isRigControl(const MObject& oNode)
{
	if (oNode.isNull() || !oNode.hasFn(MFn::kTransform))
	{
		return false;
	}
	const MFnDependencyNode fnNode(oNode);
	return fnNode.typeId() != RigControlNode::id && fnNode.hasAttribute(RigControlNodeAttr::ControlMarkup);
}

MPlug RigControlScene::getModulePlug(const MObject& oControl)
{
	return MFnDependencyNode(oControl).findPlug(RigControlNodeAttr::RigModule, false);
}

MPlug RigControlScene::getMarkupPlug(const MObject& oControl)
{
	return MFnDependencyNode(oControl).findPlug(RigControlNodeAttr::ControlMarkup, false);
}

MPlug RigControlScene::getShapeTypePlug(const MObject& oControl)
{
	return MFnDependencyNode(oControl).findPlug(RigControlNodeAttr::ShapeType, false);
}

MPlug RigControlScene::getShapeStatePlug(const MObject& oControl)
{
	return MFnDependencyNode(oControl).findPlug(RigControlNodeAttr::ShapeState, false);
}

MPlug RigControlScene::getShownPlug(const MObject& oControl)
{
	return MFnDependencyNode(oControl).findPlug(RigControlNodeAttr::Shown, false);
}

MObjectArray RigControlScene::getCurveShapes(const MObject& oControl)
{
	MObjectArray oShapes;
	const MFnDagNode fnControl(oControl);
	for (unsigned int i = 0; i < fnControl.childCount(); ++i)
	{
		const MObject oChild = fnControl.child(i);
		if (oChild.hasFn(MFn::kNurbsCurve))
		{
			oShapes.append(oChild);
		}
	}
	return oShapes;
}

MObject RigControlScene::createRigControl(
	MDagModifier& dagMod,
	const MString& baseName,
	ShapeType shapeType,
	Side side,
	const ControlMarkup& markup,
	MEulerRotation::RotationOrder rotateOrder,
	const MMatrix& shapeTransform)
{
	MStatus status;
	const MObject oControl = dagMod.createNode("transform", MObject::kNullObj, &status);
	if (!status)
	{
		MGlobal::displayError("Cannot create a control transform.");
		return MObject::kNullObj;
	}

	// All transforms on rig controls get ignored and calculated by modules instead
	if (!DagUtils::setInheritsTransform(oControl, false, dagMod))
	{
		MGlobal::displayError("Cannot turn off inheritsTransform on a control.");
		return MObject::kNullObj;
	}

	// Input joints can sit in another namespace when modules are built. The control belongs in the current (rig) namespace.
	// The name comes from a joint name or a usage. The build checked both in its read phase, so a failure here is a
	// module that skipped that check. The control keeps Maya's default name and the error says which.
	const MString source = MNamespace::stripNamespaceFromName(baseName);
	std::string ctrlName;
	if (NamingConvention::controlName(source.asChar(), getFullSideName(side), ctrlName))
	{
		if (!dagMod.renameNode(oControl, ctrlName.c_str()))
		{
			MGlobal::displayError(MString("Cannot rename a control to ") + ctrlName.c_str() + ".");
			return MObject::kNullObj;
		}
	}
	else
	{
		MGlobal::displayError(MString("Cannot name a control from '") + source + "'. Expected " + NamingConvention::Form + ".");
	}

	if (!addControlAttributes(dagMod, oControl))
	{
		MGlobal::displayError("Cannot add the rig control attributes.");
		return MObject::kNullObj;
	}
	// A plug cannot be built for an attribute the node does not have yet, so the modifier runs here to add them, and the
	// values are queued on plugs found by name. Modules flush the modifier after each control already.
	status = dagMod.doIt();
	if (!status)
	{
		MGlobal::displayError("Cannot add the rig control attributes.");
		return MObject::kNullObj;
	}
	const ShapeMatrix transform = toShapeMatrix(shapeTransform);
	const bool attributesSet = static_cast<bool>(dagMod.newPlugValueString(getMarkupPlug(oControl), serializeControlMarkup(markup).c_str()))
		&& static_cast<bool>(dagMod.newPlugValueString(getShapeTypePlug(oControl), getShapeTypeString(shapeType)))
		&& static_cast<bool>(dagMod.newPlugValueString(getShapeStatePlug(oControl), serializeShapeState(transform).c_str()))
		&& static_cast<bool>(dagMod.newPlugValueShort(MPlug(oControl, MPxTransform::rotateOrder), static_cast<short>(rotateOrder)));
	if (!attributesSet)
	{
		MGlobal::displayError("Cannot set the rig control attributes.");
		return MObject::kNullObj;
	}

	// The curves. Color follows the module's side, except for a part with a color of its own.
	const MColor sideColor = getColorFromSide(side);
	const std::vector<ShapeCurve>& curves = getShapeCurves(shapeType);
	const ShapeCurvePoints curvePoints = getShapeCurvePoints(shapeType, transform);
	for (std::size_t i = 0; i < curves.size(); ++i)
	{
		const ShapeCurve& curve = curves[i];
		const MColor color = curve.hasColor ? MColor(curve.color.r, curve.color.g, curve.color.b) : sideColor;
		MString shapeName;
		if (!ctrlName.empty())
		{
			shapeName = MString(ctrlName.c_str()) + "Shape" + (i == 0 ? MString() : MString(std::to_string(i).c_str()));
		}
		status = queueCurveShape(dagMod, oControl, toPointArray(curvePoints[i]), color, 1.0f, true, shapeName);
		if (!status)
		{
			MGlobal::displayError(MString("Cannot create a curve shape for ") + ctrlName.c_str() + ".");
			return MObject::kNullObj;
		}
	}
	return oControl;
}
