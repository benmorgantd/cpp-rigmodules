#pragma once
#include "core/ControlMarkup.h"
#include "core/ControlShapeFile.h"
#include "core/ControlShapes.h"
#include "maya/shared/Side.h"

#include <array>
#include <vector>

#include <maya/MColor.h>
#include <maya/MDagModifier.h>
#include <maya/MEulerRotation.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPointArray.h>
#include <maya/MStatus.h>
#include <maya/MString.h>

// A rig control is a native transform with native degree-1 nurbsCurve shapes, one for each connected part of its shape.
// Maya draws it, so selection, layers and isolate select work as they do for any curve, and a control costs a transform
// and a curve in the viewport instead of a draw override (design/native-curve-controls.md).
//
// The transform carries five attributes of its own: rigModule (the message its module connects to), controlMarkup,
// shapeType (the library shape the curves came from, a label for the shape tools), shapeState (JSON: the matrix that took
// that library shape to the curves) and shown. Color and alpha are the curve's drawing overrides, and xray is its
// alwaysDrawOnTop. `shown` is connected to each curve's visibility,
// because a module hides a control through it and the transform's own visibility would hide the controls parented
// under it.
//
// rigControlNode is no longer a rig control. It stays for guide pins, marker nodes and pose ghosts.
class RigControlScene
{
public:
	// Adds the five attributes, each a fresh object. Queued: the modifier must run before plugs can be found.
	static MStatus addControlAttributes(MDagModifier& dagMod, const MObject& oControl);

	// A transform carrying controlMarkup that is not a rigControlNode.
	static bool isRigControl(const MObject& oNode);

	// The control's own plugs, by name. Null when the node is not a rig control.
	static MPlug getModulePlug(const MObject& oControl);
	static MPlug getMarkupPlug(const MObject& oControl);
	static MPlug getShapeTypePlug(const MObject& oControl);
	static MPlug getShapeStatePlug(const MObject& oControl);
	static MPlug getShownPlug(const MObject& oControl);

	// The control's nurbsCurve shapes in the order they were made.
	static MObjectArray getCurveShapes(const MObject& oControl);

	// Queues the points of an existing curve shape as its geometry (degree 1).
	static MStatus queueCurvePoints(MDagModifier& dagMod, const MObject& oShape, const MPointArray& points);

	// Queues one degree 1 curve shape under the control: drawn in color at alpha, in front of meshes when xray, and visible when
	// the control's shown is. The control must already have its attributes (createRigControl runs the modifier once to add them).
	static MStatus queueCurveShape(
		MDagModifier& dagMod,
		const MObject& oControl,
		const MPointArray& points,
		const MColor& color,
		float alpha,
		bool xray,
		const MString& shapeName);

	// Queues a lock on a curve shape's control points, so a hand edit in the viewport cannot leave the control's shapeState
	// saying something the curve no longer is. The tools change a shape through its `create` input, which the lock leaves
	// alone. shapePath is the shape's path, which must name it when the queued command runs. Queued as a command because
	// MDagModifier has no lock call, and so that undo and redo replay it.
	static MStatus queueCurveLock(MDagModifier& dagMod, const MString& shapePath);

	// Queues a curve shape's drawing color and alpha (its overrideColorRGB and overrideColorA).
	static MStatus queueCurveColor(MDagModifier& dagMod, const MObject& oShape, const MColor& color, float alpha);

	// A curve shape's drawing color and alpha.
	static MColor getCurveColor(const MObject& oShape);
	static float getCurveAlpha(const MObject& oShape);

	// A control's shape matrix between Maya's matrix and the Maya-free row-major array the shape file and shapeState use.
	static ShapeMatrix toShapeMatrix(const MMatrix& matrix);
	static MMatrix toMatrix(const ShapeMatrix& matrix);

	// One curve of getShapeCurvePoints as the points a curve shape takes.
	static MPointArray toPointArray(const std::vector<std::array<double, 3>>& points);

	// Queues a curve shape's xray, which is its alwaysDrawOnTop.
	static MStatus queueCurveXray(MDagModifier& dagMod, const MObject& oShape, bool xray);

	// Whether a curve shape draws in front of meshes.
	static bool getCurveXray(const MObject& oShape);

	// Creates the control, names it from baseName (a joint name or a usage) and side, colors its curves by side
	// (a shape with parts of its own colors, Axis, keeps them), and writes its markup and rotate order. The module
	// owns the rotate order, so it has no default. The build locks it afterwards. shapeTransform is applied to the
	// shape's points, for a control that is bigger or turned from the library shape. The caller wires it to its module.
	static MObject createRigControl(
		MDagModifier& dagMod,
		const MString& baseName,
		ShapeType shapeType,
		Side side,
		const ControlMarkup& markup,
		MEulerRotation::RotationOrder rotateOrder,
		const MMatrix& shapeTransform = MMatrix::identity
	);
};
