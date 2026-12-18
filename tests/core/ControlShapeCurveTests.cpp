// core/ControlShapes: a shape's wire traced as native curves (design/native-curve-controls.md).

#include "CoreTests.h"

#include "core/ControlShapes.h"

#include <array>
#include <cstddef>
#include <set>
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
