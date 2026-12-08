#include "GuideDraw.h"
#include "GuideCurve.h"

#include <cstddef>
#include <numeric>

namespace
{
	using GuideDraw::Mat4;
	using GuideDraw::Primitives;
	using GuideDraw::Vec3;

	const Vec3 kPoleColor{ 0.87, 0.87, 0.87 };
	const Vec3 kRollColor{ 0.95, 0.79, 0.30 };
	const Vec3 kWarningColor{ 1.0, 0.32, 0.32 };
	const Vec3 kAimColor{ 0.95, 0.45, 0.35 };
	const Vec3 kUpColor{ 0.45, 0.85, 0.45 };
	const Vec3 kCurveColor{ 0.35, 0.80, 0.95 };
	// The part of a curve the joints do not reach.
	const Vec3 kCurveSpareColor{ 0.22, 0.30, 0.33 };
	const Vec3 kHullColor{ 0.45, 0.50, 0.55 };   // the line through a cv curve's pins, which the curve does not touch

	// The arrow's head: two short strokes back from the tip, spread about the arrow's direction.
	void addArrow(Primitives& out, const Vec3& from, const Vec3& direction, double length, const Vec3& color)
	{
		const Vec3 tip = VectorMath::add(from, VectorMath::scale(direction, length));
		const Vec3 side = VectorMath::scale(VectorMath::normalized(VectorMath::anyPerpendicular(direction), { 0.0, 1.0, 0.0 }), length * 0.15);
		const Vec3 back = VectorMath::sub(tip, VectorMath::scale(direction, length * 0.25));
		const Vec3 ends[6]{ from, tip, tip, VectorMath::add(back, side), tip, VectorMath::sub(back, side) };
		for (const Vec3& end : ends)
		{
			out.lineEnds.push_back(end);
		}
		for (int stroke = 0; stroke < 3; ++stroke)
		{
			out.lineColors.push_back(color);
		}
	}
}

GuideDraw::Primitives GuideDraw::build(const Guide& guide, const std::vector<Mat4>& pinWorlds, const GuideSolve::SolvedGuide& solved, bool hasWarnings)
{
	Primitives out;
	if (solved.marker)
	{
		out.frames.push_back(solved.marker->world);
		out.frameParents.push_back(-1);
		out.frameAxesOnly.push_back(1);
	}
	for (const GuideSolve::SolvedJoint& joint : solved.joints)
	{
		out.frames.push_back(joint.world);
		out.frameParents.push_back(joint.parent.guide == 0 ? joint.parent.joint : -1);
		out.frameAxesOnly.push_back(0);
	}

	const std::size_t jointCount = solved.joints.size();
	if (guide.kind == GuideKind::Limb && jointCount >= 3)
	{
		// The plane runs through start, end and pole, with Z the bend axis. The pole's pin is not on it, so it is projected.
		const Vec3 start = VectorMath::origin(solved.joints.front().world);
		const Vec3 normal = VectorMath::normalized(VectorMath::row(solved.joints.front().world, 2), { 0.0, 0.0, 1.0 });
		for (std::size_t p = 0; p < guide.pins.size() && p < pinWorlds.size(); ++p)
		{
			if (guide.pins[p].name != GuidePinName::Pole)
			{
				continue;
			}
			const Vec3 pole = VectorMath::origin(pinWorlds[p]);
			const Vec3 projected = VectorMath::sub(pole, VectorMath::scale(normal, VectorMath::dot(VectorMath::sub(pole, start), normal)));
			// The plane ends at the third joint (the ankle or hand), not the last: a foot's ball and toe tip hang past it.
			out.planePoints = { start, projected, VectorMath::origin(solved.joints[2].world) };
			out.planeSizes = { 3 };
			out.lineEnds.push_back(VectorMath::origin(solved.joints[1].world));
			out.lineEnds.push_back(pole);
			out.lineColors.push_back(kPoleColor);
		}
		// A foot that breaks the plane (endOrient pin) lies in its own: through the ankle, ball and toe tip.
		if (guide.endOrient == GuideEndOrient::Pin && jointCount >= 5)
		{
			for (std::size_t j = 2; j < 5; ++j)
			{
				out.planePoints.push_back(VectorMath::origin(solved.joints[j].world));
			}
			out.planeSizes.push_back(3);
		}
	}
	else if (guide.kind == GuideKind::Chain && guide.isPlanar && jointCount >= 3)
	{
		for (const GuideSolve::SolvedJoint& joint : solved.joints)
		{
			out.planePoints.push_back(VectorMath::origin(joint.world));
		}
		out.planeSizes = { static_cast<int>(jointCount) };
	}

	if (guide.kind == GuideKind::Chain && guide.placement == GuidePlacement::Curve && pinWorlds.size() >= static_cast<std::size_t>(guide.shapeCount))
	{
		// The curve the joints ride. Without stretch the joints stop where their segments end, so the rest of it is dimmed.
		std::vector<Vec3> shape;
		for (int i = 0; i < guide.shapeCount; ++i)
		{
			shape.push_back(VectorMath::origin(pinWorlds[static_cast<std::size_t>(i)]));
		}
		const GuideCurve::Curve curve = GuideCurve::build(shape, guide.fit);
		const double reach = guide.isStretched ? curve.length() : std::accumulate(guide.segmentLengths.begin(), guide.segmentLengths.end(), 0.0);
		for (std::size_t i = 0; i + 1 < curve.points.size(); ++i)
		{
			out.lineEnds.push_back(curve.points[i]);
			out.lineEnds.push_back(curve.points[i + 1]);
			out.lineColors.push_back(curve.distances[i] < reach ? kCurveColor : kCurveSpareColor);
		}
		if (guide.fit == GuideFit::Cv)
		{
			for (std::size_t i = 0; i + 1 < shape.size(); ++i)
			{
				out.lineEnds.push_back(shape[i]);
				out.lineEnds.push_back(shape[i + 1]);
				out.lineColors.push_back(kHullColor);
			}
		}
	}

	if (guide.kind == GuideKind::Chain && jointCount > 0)
	{
		// The shared roll pin's -Y, so the up side of the chain shows. Short: half the first segment.
		for (std::size_t p = 0; p < guide.pins.size() && p < pinWorlds.size(); ++p)
		{
			if (guide.pins[p].name != GuidePinName::Roll)
			{
				continue;
			}
			const Vec3 start = VectorMath::origin(solved.joints.front().world);
			const double segment = jointCount > 1 ? VectorMath::length(VectorMath::sub(VectorMath::origin(solved.joints[1].world), start))
												   : VectorMath::length(VectorMath::row(pinWorlds[0], 0));
			const Vec3 down = VectorMath::normalized(VectorMath::scale(VectorMath::row(pinWorlds[p], 1), -1.0), { 0.0, -1.0, 0.0 });
			addArrow(out, start, down, segment * 0.5, kRollColor);
		}
	}

	if (guide.kind == GuideKind::Aim && pinWorlds.size() >= 3)
	{
		// The aim line runs from the origin to the target and the up line to the up pin, in their own colours, so which pin
		// aims and which gives the up side reads without selecting anything. They are the pins, not the solved joints: the up
		// pin off the aim's plane is still drawn where it is.
		const Vec3 from = VectorMath::origin(pinWorlds[0]);
		out.lineEnds.push_back(from);
		out.lineEnds.push_back(VectorMath::origin(pinWorlds[1]));
		out.lineColors.push_back(kAimColor);
		out.lineEnds.push_back(from);
		out.lineEnds.push_back(VectorMath::origin(pinWorlds[2]));
		out.lineColors.push_back(kUpColor);
	}

	if (hasWarnings && !pinWorlds.empty())
	{
		out.ringPoints.push_back(VectorMath::origin(pinWorlds[0]));
		out.ringColors.push_back(kWarningColor);
	}
	return out;
}
