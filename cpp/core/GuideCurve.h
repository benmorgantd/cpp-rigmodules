#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// The curve a `curve` chain guide places its joints on (design/skeleton-guides.md, "Chain placement"): a centripetal
// Catmull-Rom curve through the shape pins, so it passes through every pin and does not loop or overshoot when the pins are
// unevenly spaced. Joints ride it by arc length.

#include "GuideFile.h"
#include "VectorMath.h"

#include <vector>

namespace GuideCurve
{
	using VectorMath::Vec3;

	// The curve as a polyline fine enough to look smooth and measure: points in order, with the distance along the curve at each.
	struct Curve
	{
		std::vector<Vec3> points;
		std::vector<double> distances;   // distances[i] is the arc length from points[0] to points[i]

		double length() const;
	};

	// The curve of shape (two or more points): through every point (GuideFit::Through), or with the points as the control
	// vertices of a clamped cubic B-spline (GuideFit::Cv), which starts on the first and ends on the last and is pulled toward
	// the ones between without touching them. Fewer than two points give an empty curve.
	Curve build(const std::vector<Vec3>& shape, GuideFit fit);

	// The point at `distance` along the curve. Past either end the curve continues straight along its end tangent.
	Vec3 pointAt(const Curve& curve, double distance);

	struct Placement
	{
		std::vector<Vec3> joints;
		bool isShort = false;   // a non-stretching chain whose segments run past the end of the curve
	};

	// Where jointCount joints go on the curve through shape.
	// stretch on: the joints spread over the whole curve by arc length, evenly or denser at both ends (GuideSpacing).
	// stretch off: the first joint is at the start and each next one is segmentLengths[i] further along the curve (jointCount - 1
	// lengths). A joint that would pass the end continues straight along the end tangent, and isShort is set.
	Placement placeJoints(const std::vector<Vec3>& shape, GuideFit fit, int jointCount, bool isStretched, GuideSpacing spacing, const std::vector<double>& segmentLengths);

	// The segment lengths that put jointCount joints evenly over the curve through shape: what a new curve guide stores and
	// what fitRigGuideLengths stores again.
	std::vector<double> evenSegmentLengths(const std::vector<Vec3>& shape, GuideFit fit, int jointCount);

	// One point of a resampled line: where it is, and the index of the line's point at or just before it.
	struct Resampled
	{
		Vec3 position;
		int segment{ 0 };
	};

	// count points evenly spaced by length along the straight-segment line through points. The first and last stay on the
	// line's first and last point, so a chain keeps its length when its joint count changes. Empty when count is below 1, the
	// line has fewer than two points, or it has no length.
	std::vector<Resampled> resamplePolyline(const std::vector<Vec3>& points, int count);
}
