#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// A rig's control shape file: one JSON file per rig holding each control's shape, keyed by its markup.
// {
//     "formatVersion": 4,
//     "controls": {
//         "Left": { "upperArm": { "shapeType": "Circle", "curves": [ [[x, y, z], [x, y, z], ...], ... ], "wireframeAlpha": 1.0 } }
//     }
// }
// Each curve is the control points of one degree 1 curve shape of the control, in the control's own space. A shape of
// several parts has several curves. shapeType names the library shape the curves began as, for the shape tools.
// Color is not stored: it follows the side of the module a control is built on. Alpha is not part of that, so it is.
// Version 1 had no wireframeAlpha. The update step adds it as 1.0, the attribute's default.
// Version 2 had no xray. Version 3 held a shapeTransform, filled and xray, for controls drawn by a draw override. Version 4
// holds the curves instead: the update step makes them from the library shape through shapeTransform, which draws the
// same wire, and drops the fill and xray.

#include "ControlShapes.h"
#include "RigTemplateValidation.h"

#include <array>
#include <map>
#include <string>
#include <vector>

struct UpdateTable;

const UpdateTable& controlShapeUpdateTable();

struct ControlShape
{
	std::string shapeType;
	std::vector<std::vector<std::array<double, 3>>> curves;   // One list of control points for each curve shape
	double wireframeAlpha = 1.0;   // 0 to 1
};

// A shape as the library draws it: the curves of the shape type at unit size, with the given alpha.
ControlShape makeLibraryControlShape(ShapeType shapeType, double wireframeAlpha);

// side -> usage -> shape. Ordered maps keep saved files stable, so they diff cleanly in version control.
using ControlShapeMap = std::map<std::string, std::map<std::string, ControlShape>>;

// Pretty-printed JSON for a shape file.
std::string serializeControlShapes(const ControlShapeMap& shapes);

// Every problem goes into report: bad JSON, a missing or unknown key, an unknown formatVersion,
// a side outside SideNames, an empty usage, a shapeType that is not a shape, a curve that is not a list of at least
// two [x, y, z] points, no curves, or a wireframeAlpha outside 0 to 1. An older formatVersion is updated first.
// outShapes holds only the entries that parsed, and the caller should apply nothing when report has errors.
void deserializeControlShapes(const std::string& text, ControlShapeMap& outShapes, ValidationReport& report);
