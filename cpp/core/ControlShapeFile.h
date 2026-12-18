#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// A rig's control shape file: one JSON file per rig holding each control's shape, keyed by its markup.
// {
//     "formatVersion": 4,
//     "controls": {
//         "Left": { "upperArm": { "shapeType": "Circle", "shapeTransform": [16 numbers, row-major], "xray": true, "wireframeAlpha": 1.0 } }
//     }
// }
// A control's curves are its library shape (shapeType) through shapeTransform, so the file holds those two and never the
// points: a curve edited by hand is not saved, and the build locks the control points. xray is whether the curves draw in
// front of meshes.
// Color is not stored: it follows the side of the module a control is built on. Alpha is not part of that, so it is.
// Version 1 had no wireframeAlpha. The update step adds it as 1.0, the attribute's default.
// Version 2 had no xray. The update step adds it as true, which is how every control drew.
// Version 3 had a filled flag. Version 4 draws no fill, so the update step drops it.

#include "ControlShapes.h"
#include "RigTemplateValidation.h"

#include <array>
#include <map>
#include <string>
#include <vector>

struct UpdateTable;

const UpdateTable& controlShapeUpdateTable();

// A row-major 4x4, the layout of Maya's MMatrix: a point is a row vector, so p * m.
using ShapeMatrix = std::array<double, 16>;

struct ControlShape
{
	std::string shapeType;
	// The matrix the library shape goes through to make the curves. The file holds this and the type, never the points.
	ShapeMatrix transform{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	bool xray = true;   // drawn in front of meshes
	double wireframeAlpha = 1.0;   // 0 to 1
};

// One list of points for each curve shape of a control, in the control's own space.
using ShapeCurvePoints = std::vector<std::vector<std::array<double, 3>>>;

// The curves of a library shape through a matrix: what a control with that shapeType and transform draws.
ShapeCurvePoints getShapeCurvePoints(ShapeType shapeType, const ShapeMatrix& transform);

// The JSON a control's shapeState attribute holds: { "transform": [16 numbers] }.
std::string serializeShapeState(const ShapeMatrix& transform);

// Reads a shapeState. False, with outTransform unchanged, for text that is not one.
bool parseShapeState(const std::string& text, ShapeMatrix& outTransform);

// side -> usage -> shape. Ordered maps keep saved files stable, so they diff cleanly in version control.
using ControlShapeMap = std::map<std::string, std::map<std::string, ControlShape>>;

// Pretty-printed JSON for a shape file.
std::string serializeControlShapes(const ControlShapeMap& shapes);

// Every problem goes into report: bad JSON, a missing or unknown key, an unknown formatVersion,
// a side outside SideNames, an empty usage, a shapeType that is not a shape, a shapeTransform that is not 16 numbers,
// an xray that is not true or false, or a wireframeAlpha outside 0 to 1. An older formatVersion is updated first.
// outShapes holds only the entries that parsed, and the caller should apply nothing when report has errors.
void deserializeControlShapes(const std::string& text, ControlShapeMap& outShapes, ValidationReport& report);
