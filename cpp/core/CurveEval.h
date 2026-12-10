#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// A 1D curve through points, evaluated the way Maya's curve ramp widget draws it, so a rigger who sculpts the ramp in the
// Attribute Editor sees the curve the node computes. The ramp widget has four interpolations and the numbers here are
// fitted to them (see tests/maya/nodes/test_remap.py, which compares both at 100 positions per type).

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace CurveEval
{
	// The values are MRampAttribute::MInterpolation (kNone, kLinear, kSmooth, kSpline), which the ramp stores per point.
	// A point's interpolation shapes the segment from that point to the next one.
	enum class Interp
	{
		Step = 0,     // holds the point's value until the next point
		Linear = 1,
		Smooth = 2,   // cosine ease between the two points
		Spline = 3    // Catmull-Rom through the points: smooth, and it may overshoot between them like the widget does
	};

	struct Point
	{
		double position = 0.0;
		double value = 0.0;
		Interp interp = Interp::Linear;
	};

	// Most points a curve may have. compute() keeps them in a fixed array, so this is the cap, and a template that has more is an error.
	constexpr std::size_t MaxPoints = 32;

	// Names as the template writes them: "step", "linear", "smooth", "spline".
	const char* interpName(Interp interp);
	bool parseInterp(std::string_view name, Interp& outInterp);
	std::string interpNames();   // "step, linear, smooth, spline", for messages

	// Orders points by position (insertion sort: a few points, no allocation).
	void sortByPosition(Point* points, std::size_t count);

	// The curve at `position`, for points sorted by position. Before the first point and after the last it holds their values. No points
	// give 0, one point gives its value. Points at one position make a jump.
	double evaluate(const Point* points, std::size_t count, double position);

	// The whole remap of one channel: t = (x - inMin) / (inMax - inMin), clamped to 0..1 when `clamp`, y = curve(t), out = outMin + y * (outMax - outMin).
	// An inverted pair (inMin above inMax) works, and an empty range gives t = 0.
	struct Range
	{
		double inMin = 0.0;
		double inMax = 1.0;
		double outMin = 0.0;
		double outMax = 1.0;
		bool clamp = true;
	};
	double remap(const Point* points, std::size_t count, const Range& range, double x);

	// Template-side check of a curve given as [position, value] pairs: 2 to MaxPoints points, finite, positions in 0..1 and strictly
	// increasing. Returns false and says what is wrong in `error`.
	bool validate(const std::vector<std::array<double, 2>>& curve, std::string& error);
}
