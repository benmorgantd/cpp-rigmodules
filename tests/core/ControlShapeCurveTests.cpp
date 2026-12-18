// core/ControlShapes: a shape's wire traced as native curves (design/native-curve-controls.md).

#include "CoreTests.h"

#include "core/ControlShapeFile.h"
#include "core/ControlShapes.h"
#include "core/RigTemplateValidation.h"

#include <array>
#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using Key = std::array<double, 3>;

	Key keyOf(const ShapePoint& point)
	{
		return { point.x, point.y, point.z };
	}

	// An edge as an unordered pair of positions, so a mesh edge and a curve segment compare equal in either direction.
	std::pair<Key, Key> edgeOf(const ShapePoint& a, const ShapePoint& b)
	{
		const Key keyA = keyOf(a);
		const Key keyB = keyOf(b);
		return keyA < keyB ? std::make_pair(keyA, keyB) : std::make_pair(keyB, keyA);
	}

	std::set<std::pair<Key, Key>> meshEdges(const ShapeMesh& mesh)
	{
		std::set<std::pair<Key, Key>> edges;
		for (std::size_t i = 0; i + 1 < mesh.wireIndices.size(); i += 2)
		{
			edges.insert(edgeOf(mesh.points[mesh.wireIndices[i]], mesh.points[mesh.wireIndices[i + 1]]));
		}
		return edges;
	}

	std::set<std::pair<Key, Key>> curveEdges(const std::vector<ShapeCurve>& curves)
	{
		std::set<std::pair<Key, Key>> edges;
		for (const ShapeCurve& curve : curves)
		{
			for (std::size_t i = 0; i + 1 < curve.points.size(); ++i)
			{
				edges.insert(edgeOf(curve.points[i], curve.points[i + 1]));
			}
		}
		return edges;
	}
}

CORE_TEST(everyShapeHasCurvesOfAtLeastTwoPoints)
{
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const std::vector<ShapeCurve>& curves = getShapeCurves(static_cast<ShapeType>(i));
		CHECK(!curves.empty());
		for (const ShapeCurve& curve : curves)
		{
			CHECK(curve.points.size() >= 2);
		}
	}
}

CORE_TEST(theCurvesDrawExactlyTheMeshWire)
{
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const ShapeType shapeType = static_cast<ShapeType>(i);
		// Every mesh edge is on a curve, and no curve segment is an edge the mesh doesn't have.
		CHECK(curveEdges(getShapeCurves(shapeType)) == meshEdges(getShapeMesh(shapeType)));
	}
}

CORE_TEST(aRingIsOneClosedLoop)
{
	const std::vector<ShapeCurve>& curves = getShapeCurves(ShapeType::Circle);
	CHECK(curves.size() == 1);
	const std::vector<ShapePoint>& points = curves[0].points;
	CHECK(keyOf(points.front()) == keyOf(points.back()));
	// One point for each edge, plus the point that closes the loop.
	CHECK(points.size() == getShapeMesh(ShapeType::Circle).wireIndices.size() / 2 + 1);
}

CORE_TEST(mostShapesAreOneCurveAndTheRestHaveTheirParts)
{
	// Each connected part of a shape is its own curve, so a shape built from separate pieces has several. Every other shape is one.
	const std::pair<ShapeType, std::size_t> multiPart[] =
	{
		{ ShapeType::ArchedDoubleArrow, 3 },
		{ ShapeType::CircleArrow, 2 },
		{ ShapeType::CircleStick, 2 },
		{ ShapeType::Pivot, 3 },
		{ ShapeType::Axis, 6 }
	};
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const ShapeType shapeType = static_cast<ShapeType>(i);
		std::size_t expected = 1;
		for (const auto& [multiType, count] : multiPart)
		{
			if (multiType == shapeType)
			{
				expected = count;
			}
		}
		CHECK(getShapeCurves(shapeType).size() == expected);
	}
}

CORE_TEST(onlyTheAxisArrowsHaveTheirOwnColors)
{
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const ShapeType shapeType = static_cast<ShapeType>(i);
		for (const ShapeCurve& curve : getShapeCurves(shapeType))
		{
			CHECK(curve.hasColor == (shapeType == ShapeType::Axis));
		}
	}

	const std::vector<ShapeCurve>& axis = getShapeCurves(ShapeType::Axis);
	// A shaft and a cone for each of the three axes.
	CHECK(axis.size() == 6);
	std::set<std::array<float, 3>> colors;
	for (const ShapeCurve& curve : axis)
	{
		colors.insert({ curve.color.r, curve.color.g, curve.color.b });
	}
	CHECK(colors.size() == 3);
}

CORE_TEST(theCurvesAreTheSameEveryCall)
{
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const ShapeType shapeType = static_cast<ShapeType>(i);
		CHECK(&getShapeCurves(shapeType) == &getShapeCurves(shapeType));
	}
	CHECK(getShapeCurves(static_cast<ShapeType>(ShapeType::Count)).empty());
}

// The shape file stores a type and a matrix, and the curves are derived from them.

CORE_TEST(curvePointsThroughTheIdentityAreTheLibraryPoints)
{
	const ShapeMatrix identity{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	for (int i = 0; i < ShapeType::Count; ++i)
	{
		const ShapeType shapeType = static_cast<ShapeType>(i);
		const std::vector<ShapeCurve>& library = getShapeCurves(shapeType);
		const ShapeCurvePoints curves = getShapeCurvePoints(shapeType, identity);
		CHECK(curves.size() == library.size());
		for (std::size_t c = 0; c < curves.size(); ++c)
		{
			CHECK(curves[c].size() == library[c].points.size());
			for (std::size_t p = 0; p < curves[c].size(); ++p)
			{
				CHECK(curves[c][p] == keyOf(library[c].points[p]));
			}
		}
	}
}

CORE_TEST(aPointIsARowVectorThroughTheMatrix)
{
	// Scale 2 and a translation of (1, 2, 3) in the last row: p * m is 2p + t.
	const ShapeMatrix transform{ 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 1, 2, 3, 1 };
	const std::vector<ShapeCurve>& library = getShapeCurves(ShapeType::Box);
	const ShapeCurvePoints curves = getShapeCurvePoints(ShapeType::Box, transform);
	CHECK(curves.size() == library.size());
	const ShapePoint& source = library[0].points[0];
	CHECK(curves[0][0] == (Key{ 2 * source.x + 1, 2 * source.y + 2, 2 * source.z + 3 }));
}

CORE_TEST(aShapeStateRoundTripsAndABadOneIsRefused)
{
	const ShapeMatrix transform{ 1, 0, 0, 0, 0, 2, 0, 0, 0, 0, 3, 0, 4, 5, 6, 1 };
	ShapeMatrix read{};
	CHECK(parseShapeState(serializeShapeState(transform), read));
	CHECK(read == transform);

	// A text that is not a shape state leaves the output alone.
	const ShapeMatrix before = read;
	CHECK(!parseShapeState("", read));
	CHECK(!parseShapeState("not json", read));
	CHECK(!parseShapeState("{\"transform\":[1,2,3]}", read));
	CHECK(!parseShapeState("{\"other\":1}", read));
	CHECK(read == before);
}

CORE_TEST(aVersion3FileLoadsAndItsFilledFlagIsDropped)
{
	const std::string v3 = R"({"formatVersion":3,"controls":{"Left":{"arm":{"shapeType":"Circle","shapeTransform":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1],"filled":true,"xray":false,"wireframeAlpha":0.5}}}})";
	ControlShapeMap shapes;
	ValidationReport report;
	deserializeControlShapes(v3, shapes, report);
	CHECK(!report.hasErrors());
	CHECK(shapes["Left"]["arm"].shapeType == "Circle");
	CHECK(!shapes["Left"]["arm"].xray);
	CHECK(shapes["Left"]["arm"].wireframeAlpha == 0.5);

	// Saved again it is a version 4 file with no fill and no points.
	const std::string saved = serializeControlShapes(shapes);
	CHECK(saved.find("\"formatVersion\": 4") != std::string::npos);
	CHECK(saved.find("filled") == std::string::npos);
	CHECK(saved.find("curves") == std::string::npos);
}

CORE_TEST(theMatrixIsSavedToFourPlaces)
{
	ControlShapeMap shapes;
	ControlShape shape;
	shape.shapeType = "Circle";
	shape.transform[12] = 0.123456;
	shapes["Left"]["arm"] = shape;

	ControlShapeMap loaded;
	ValidationReport report;
	deserializeControlShapes(serializeControlShapes(shapes), loaded, report);
	CHECK(!report.hasErrors());
	CHECK(loaded["Left"]["arm"].transform[12] == 0.1235);
}
