#include "CurveEval.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
	constexpr double kMinSpan = 1.0e-12;

	// The slope at point k, from its neighbours. The curve has no point before the first or after the last, so those are the end
	// point itself and the same distance beyond it, which gives the ends half the slope of their chord. The widget does the same.
	double splineSlope(const CurveEval::Point* points, std::size_t count, std::size_t k)
	{
		const double previousPosition = k > 0 ? points[k - 1].position : points[0].position - (points[1].position - points[0].position);
		const double previousValue = k > 0 ? points[k - 1].value : points[0].value;
		const double nextPosition = k + 1 < count ? points[k + 1].position : points[count - 1].position + (points[count - 1].position - points[count - 2].position);
		const double nextValue = k + 1 < count ? points[k + 1].value : points[count - 1].value;
		const double span = nextPosition - previousPosition;
		return span > kMinSpan ? (nextValue - previousValue) / span : 0.0;
	}

	double evaluateSegment(const CurveEval::Point* points, std::size_t count, std::size_t i, double position)
	{
		const CurveEval::Point& a = points[i];
		const CurveEval::Point& b = points[i + 1];
		const double span = b.position - a.position;
		if (span <= kMinSpan)
		{
			return b.value;
		}
		const double u = (position - a.position) / span;

		switch (a.interp)
		{
		case CurveEval::Interp::Step:
			return a.value;
		case CurveEval::Interp::Smooth:
			return a.value + (b.value - a.value) * (1.0 - std::cos(u * 3.14159265358979323846)) * 0.5;
		case CurveEval::Interp::Spline:
		{
			const double u2 = u * u;
			const double u3 = u2 * u;
			const double m0 = splineSlope(points, count, i) * span;
			const double m1 = splineSlope(points, count, i + 1) * span;
			return (2.0 * u3 - 3.0 * u2 + 1.0) * a.value + (u3 - 2.0 * u2 + u) * m0 + (-2.0 * u3 + 3.0 * u2) * b.value + (u3 - u2) * m1;
		}
		case CurveEval::Interp::Linear:
		default:
			return a.value + (b.value - a.value) * u;
		}
	}
}

namespace CurveEval
{
	const char* interpName(Interp interp)
	{
		switch (interp)
		{
		case Interp::Step:
			return "step";
		case Interp::Smooth:
			return "smooth";
		case Interp::Spline:
			return "spline";
		case Interp::Linear:
		default:
			return "linear";
		}
	}

	bool parseInterp(std::string_view name, Interp& outInterp)
	{
		for (Interp candidate : { Interp::Step, Interp::Linear, Interp::Smooth, Interp::Spline })
		{
			if (name == interpName(candidate))
			{
				outInterp = candidate;
				return true;
			}
		}
		return false;
	}

	std::string interpNames()
	{
		return "step, linear, smooth, spline";
	}

	void sortByPosition(Point* points, std::size_t count)
	{
		for (std::size_t i = 1; i < count; ++i)
		{
			for (std::size_t j = i; j > 0 && points[j].position < points[j - 1].position; --j)
			{
				std::swap(points[j], points[j - 1]);
			}
		}
	}

	double evaluate(const Point* points, std::size_t count, double position)
	{
		if (count == 0)
		{
			return 0.0;
		}
		if (count == 1 || position <= points[0].position)
		{
			return points[0].value;
		}
		if (position >= points[count - 1].position)
		{
			return points[count - 1].value;
		}

		std::size_t i = 0;
		while (i + 2 < count && position >= points[i + 1].position)
		{
			++i;
		}
		return evaluateSegment(points, count, i, position);
	}

	double remap(const Point* points, std::size_t count, const Range& range, double x)
	{
		const double span = range.inMax - range.inMin;
		double t = std::abs(span) > kMinSpan ? (x - range.inMin) / span : 0.0;
		if (range.clamp)
		{
			t = std::clamp(t, 0.0, 1.0);
		}
		return range.outMin + evaluate(points, count, t) * (range.outMax - range.outMin);
	}

	bool validate(const std::vector<std::array<double, 2>>& curve, std::string& error)
	{
		if (curve.size() < 2 || curve.size() > MaxPoints)
		{
			error = "needs 2 to " + std::to_string(MaxPoints) + " points, has " + std::to_string(curve.size());
			return false;
		}
		for (std::size_t i = 0; i < curve.size(); ++i)
		{
			if (!std::isfinite(curve[i][0]) || !std::isfinite(curve[i][1]))
			{
				error = "point " + std::to_string(i) + " is not finite";
				return false;
			}
			if (curve[i][0] < 0.0 || curve[i][0] > 1.0)
			{
				error = "point " + std::to_string(i) + " has a position outside 0..1";
				return false;
			}
			if (i > 0 && curve[i][0] <= curve[i - 1][0])
			{
				error = "point " + std::to_string(i) + " is not after the point before it: positions must increase";
				return false;
			}
		}
		return true;
	}
}
