#include "GuideCurve.h"

#include <algorithm>
#include <cmath>

namespace
{
	using VectorMath::Vec3;

	constexpr int SamplesPerSpan{ 32 };
	constexpr double MinKnotStep{ 1e-9 };
	constexpr double Pi{ 3.14159265358979323846 };

	// Centripetal knots: the step between points is the square root of their distance. Two points in the same place get a
	// tiny step instead of zero, which would divide by zero below.
	double knotStep(const Vec3& a, const Vec3& b)
	{
		return std::max(std::sqrt(VectorMath::length(VectorMath::sub(b, a))), MinKnotStep);
	}

	Vec3 blend(const Vec3& a, const Vec3& b, double ta, double tb, double t)
	{
		return VectorMath::lerp(a, b, (t - ta) / (tb - ta));
	}

	// The point t of the way (0 to 1) from p1 to p2 on the Catmull-Rom span that p0 and p3 shape (Barry and Goldman's pyramid).
	Vec3 spanPoint(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3, double t)
	{
		const double t0 = 0.0;
		const double t1 = t0 + knotStep(p0, p1);
		const double t2 = t1 + knotStep(p1, p2);
		const double t3 = t2 + knotStep(p2, p3);
		const double at = t1 + t * (t2 - t1);
		const Vec3 a1 = blend(p0, p1, t0, t1, at);
		const Vec3 a2 = blend(p1, p2, t1, t2, at);
		const Vec3 a3 = blend(p2, p3, t2, t3, at);
		const Vec3 b1 = blend(a1, a2, t0, t2, at);
		const Vec3 b2 = blend(a2, a3, t1, t3, at);
		return blend(b1, b2, t1, t2, at);
	}

	// The point at parameter t of the clamped uniform B-spline of the given degree with these control vertices (de Boor). The knots
	// are 0 repeated degree + 1 times, then 1, 2, ..., then the last value repeated degree + 1 times, so the curve starts on the
	// first cv and ends on the last.
	Vec3 deBoor(const std::vector<Vec3>& cvs, int degree, double t)
	{
		const int n = static_cast<int>(cvs.size());
		const double last = static_cast<double>(n - degree);
		const auto knot = [&](int i)
		{
			if (i <= degree)
			{
				return 0.0;
			}
			return i >= n ? last : static_cast<double>(i - degree);
		};
		int span = degree;
		while (span < n - 1 && t >= knot(span + 1))
		{
			++span;
		}
		std::vector<Vec3> d;
		for (int j = 0; j <= degree; ++j)
		{
			d.push_back(cvs[static_cast<std::size_t>(span - degree + j)]);
		}
		for (int r = 1; r <= degree; ++r)
		{
			for (int j = degree; j >= r; --j)
			{
				const int i = span - degree + j;
				const double alpha = (t - knot(i)) / (knot(i + degree - r + 1) - knot(i));
				d[static_cast<std::size_t>(j)] = VectorMath::lerp(d[static_cast<std::size_t>(j - 1)], d[static_cast<std::size_t>(j)], alpha);
			}
		}
		return d[static_cast<std::size_t>(degree)];
	}

	Vec3 endTangent(const GuideCurve::Curve& curve, bool atStart)
	{
		const std::size_t n = curve.points.size();
		const Vec3 along = atStart ? VectorMath::sub(curve.points[0], curve.points[1]) : VectorMath::sub(curve.points[n - 1], curve.points[n - 2]);
		return VectorMath::normalized(along, { 1.0, 0.0, 0.0 });
	}
}

namespace GuideCurve
{
	double Curve::length() const
	{
		return distances.empty() ? 0.0 : distances.back();
	}

	Curve build(const std::vector<Vec3>& shape, GuideFit fit)
	{
		Curve curve;
		if (shape.size() < 2)
		{
			return curve;
		}
		if (shape.size() == 2)
		{
			curve.points = shape;
		}
		else if (fit == GuideFit::Cv)
		{
			// Cubic where there are four cvs or more, else as high a degree as the cvs allow (three cvs: a parabola).
			const int degree = std::min(3, static_cast<int>(shape.size()) - 1);
			const double end = static_cast<double>(static_cast<int>(shape.size()) - degree);
			const int samples = SamplesPerSpan * (static_cast<int>(shape.size()) - 1);
			for (int k = 0; k <= samples; ++k)
			{
				curve.points.push_back(deBoor(shape, degree, end * k / samples));
			}
		}
		else
		{
			// A phantom point past each end, mirrored, so the end spans leave the first and last pin along the chain's direction.
			std::vector<Vec3> padded;
			padded.push_back(VectorMath::sub(VectorMath::scale(shape[0], 2.0), shape[1]));
			padded.insert(padded.end(), shape.begin(), shape.end());
			padded.push_back(VectorMath::sub(VectorMath::scale(shape.back(), 2.0), shape[shape.size() - 2]));

			curve.points.push_back(shape[0]);
			for (std::size_t span = 0; span + 1 < shape.size(); ++span)
			{
				for (int k = 1; k <= SamplesPerSpan; ++k)
				{
					curve.points.push_back(spanPoint(padded[span], padded[span + 1], padded[span + 2], padded[span + 3], static_cast<double>(k) / SamplesPerSpan));
				}
			}
		}

		curve.distances.push_back(0.0);
		for (std::size_t i = 1; i < curve.points.size(); ++i)
		{
			curve.distances.push_back(curve.distances.back() + VectorMath::length(VectorMath::sub(curve.points[i], curve.points[i - 1])));
		}
		return curve;
	}

	Vec3 pointAt(const Curve& curve, double distance)
	{
		if (curve.points.size() < 2)
		{
			return curve.points.empty() ? Vec3{} : curve.points[0];
		}
		if (distance <= 0.0)
		{
			return VectorMath::add(curve.points[0], VectorMath::scale(endTangent(curve, true), -distance));
		}
		if (distance >= curve.length())
		{
			return VectorMath::add(curve.points.back(), VectorMath::scale(endTangent(curve, false), distance - curve.length()));
		}
		const auto upper = std::upper_bound(curve.distances.begin(), curve.distances.end(), distance);
		const std::size_t i = static_cast<std::size_t>(upper - curve.distances.begin());
		const double span = curve.distances[i] - curve.distances[i - 1];
		const double t = span > 0.0 ? (distance - curve.distances[i - 1]) / span : 0.0;
		return VectorMath::lerp(curve.points[i - 1], curve.points[i], t);
	}

	Placement placeJoints(const std::vector<Vec3>& shape, GuideFit fit, int jointCount, bool isStretched, GuideSpacing spacing, const std::vector<double>& segmentLengths)
	{
		Placement placement;
		if (shape.empty() || jointCount < 1)
		{
			return placement;
		}
		const Curve curve = build(shape, fit);
		const double total = curve.length();
		const int last = jointCount - 1;

		std::vector<double> distances(static_cast<std::size_t>(jointCount), 0.0);
		for (std::size_t i = 1; i < distances.size(); ++i)
		{
			if (isStretched)
			{
				const double t = static_cast<double>(i) / last;
				// Ends spacing: the cosine ease puts joints close together at both ends and far apart in the middle.
				distances[i] = total * (spacing == GuideSpacing::Ends ? 0.5 * (1.0 - std::cos(Pi * t)) : t);
			}
			else
			{
				const double segment = i - 1 < segmentLengths.size() ? segmentLengths[i - 1] : 0.0;
				distances[i] = distances[i - 1] + segment;
			}
		}
		placement.isShort = !isStretched && distances.back() > total * (1.0 + 1e-9) + 1e-9;
		for (const double distance : distances)
		{
			placement.joints.push_back(pointAt(curve, distance));
		}
		return placement;
	}

	std::vector<Resampled> resamplePolyline(const std::vector<Vec3>& points, int count)
	{
		std::vector<double> reach{ 0.0 };
		for (std::size_t i = 1; i < points.size(); ++i)
		{
			reach.push_back(reach.back() + VectorMath::length(VectorMath::sub(points[i], points[i - 1])));
		}
		if (count < 1 || points.size() < 2 || reach.back() < VectorMath::kTiny)
		{
			return {};
		}
		std::vector<Resampled> result;
		std::size_t segment = 0;
		for (int i = 0; i < count; ++i)
		{
			const double at = count == 1 ? 0.0 : reach.back() * i / (count - 1);
			while (segment + 2 < points.size() && reach[segment + 1] < at)
			{
				++segment;
			}
			const double span = reach[segment + 1] - reach[segment];
			const double t = span < VectorMath::kTiny ? 0.0 : std::min(1.0, std::max(0.0, (at - reach[segment]) / span));
			const Vec3 position = VectorMath::add(points[segment], VectorMath::scale(VectorMath::sub(points[segment + 1], points[segment]), t));
			result.push_back({ position, static_cast<int>(segment) });
		}
		return result;
	}

	std::vector<double> evenSegmentLengths(const std::vector<Vec3>& shape, GuideFit fit, int jointCount)
	{
		if (jointCount < 2)
		{
			return {};
		}
		return std::vector<double>(static_cast<std::size_t>(jointCount - 1), build(shape, fit).length() / (jointCount - 1));
	}
}
