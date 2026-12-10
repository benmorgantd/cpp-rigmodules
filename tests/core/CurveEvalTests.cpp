// core/CurveEval: the 1D curve and the remap around it. The comparison against Maya's own ramp is in
// tests/maya/nodes/test_remap.py, because only Maya can evaluate a ramp.
//
// Hand-worked numbers, with the points (0, 0) and (1, 1) unless a test says otherwise:
//   linear at 0.25 is 0.25
//   smooth at 0.25 is (1 - cos(pi / 4)) / 2
//   spline through two points has the chord's half slope at both ends, so at 0.5 it is 0.5 and at 0.1 it is
//   s(0.1) + 0.5 * 0.1 * (2 * 0.1 - 1) * (0.1 - 1) = 0.028 + 0.036 = 0.064

#include "CoreTests.h"

#include "core/CurveEval.h"

#include <array>
#include <string>
#include <vector>

namespace
{
	using CurveEval::Interp;
	using CurveEval::Point;
	using CurveEval::Range;

	constexpr double kTolerance{ 1.0e-9 };

	std::array<Point, 2> twoPoints(Interp interp)
	{
		return { Point{ 0.0, 0.0, interp }, Point{ 1.0, 1.0, interp } };
	}
}

CORE_TEST(curveEvalLinearIsALerp)
{
	const auto points = twoPoints(Interp::Linear);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.25), 0.25, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 1.0), 1.0, kTolerance);
}

CORE_TEST(curveEvalHoldsTheEndValuesOutsideTheCurve)
{
	const std::array<Point, 2> points{ Point{ 0.2, 0.3, Interp::Linear }, Point{ 0.8, 0.9, Interp::Linear } };
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.0), 0.3, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 1.0), 0.9, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.5), 0.6, kTolerance);
}

CORE_TEST(curveEvalSmoothIsACosineEase)
{
	const auto points = twoPoints(Interp::Smooth);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.25), (1.0 - std::cos(3.14159265358979323846 / 4.0)) / 2.0, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.5), 0.5, kTolerance);
}

CORE_TEST(curveEvalSplineEndsTakeHalfTheChordSlope)
{
	const auto points = twoPoints(Interp::Spline);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.1), 0.064, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 2, 0.5), 0.5, kTolerance);
}

CORE_TEST(curveEvalSplinePassesThroughItsPointsAndMayOvershoot)
{
	const std::array<Point, 4> points{ Point{ 0.0, 0.0, Interp::Spline }, Point{ 0.3, 0.1, Interp::Spline },
		Point{ 0.6, 0.9, Interp::Spline }, Point{ 1.0, 1.0, Interp::Spline } };
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 4, 0.3), 0.1, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 4, 0.6), 0.9, kTolerance);
	// The widget's own curve rises above 1 near the last point (about 1.008), and so does this one.
	CHECK(CurveEval::evaluate(points.data(), 4, 0.8) > 1.0);
}

CORE_TEST(curveEvalStepHoldsUntilTheNextPoint)
{
	const std::array<Point, 3> points{ Point{ 0.0, 0.0, Interp::Step }, Point{ 0.5, 0.4, Interp::Step }, Point{ 1.0, 1.0, Interp::Step } };
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 3, 0.49), 0.0, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 3, 0.5), 0.4, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 3, 0.99), 0.4, kTolerance);
}

CORE_TEST(curveEvalEachPointShapesTheSegmentAfterIt)
{
	const std::array<Point, 3> points{ Point{ 0.0, 0.0, Interp::Step }, Point{ 0.5, 1.0, Interp::Linear }, Point{ 1.0, 0.0, Interp::Linear } };
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 3, 0.25), 0.0, kTolerance);
	CHECK_CLOSE(CurveEval::evaluate(points.data(), 3, 0.75), 0.5, kTolerance);
}

CORE_TEST(curveEvalDegenerateCurves)
{
	CHECK_CLOSE(CurveEval::evaluate(nullptr, 0, 0.5), 0.0, kTolerance);
	const Point one{ 0.5, 0.7, Interp::Spline };
	CHECK_CLOSE(CurveEval::evaluate(&one, 1, 0.1), 0.7, kTolerance);
}

CORE_TEST(curveEvalSortsPointsByPosition)
{
	std::array<Point, 3> points{ Point{ 1.0, 3.0 }, Point{ 0.0, 1.0 }, Point{ 0.5, 2.0 } };
	CurveEval::sortByPosition(points.data(), 3);
	CHECK_CLOSE(points[0].value, 1.0, kTolerance);
	CHECK_CLOSE(points[1].value, 2.0, kTolerance);
	CHECK_CLOSE(points[2].value, 3.0, kTolerance);
}

CORE_TEST(curveEvalRemapNormalisesAndClamps)
{
	const auto points = twoPoints(Interp::Linear);
	Range range;
	range.inMin = 10.0;
	range.inMax = 20.0;
	range.outMin = -1.0;
	range.outMax = 1.0;
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, 15.0), 0.0, kTolerance);
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, 30.0), 1.0, kTolerance);
	range.clamp = false;
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, 30.0), 1.0, kTolerance);   // the curve holds its end value
}

CORE_TEST(curveEvalRemapTakesAnInvertedPair)
{
	const auto points = twoPoints(Interp::Linear);
	Range range;
	range.inMin = 0.0;
	range.inMax = -1.0;
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, -0.25), 0.25, kTolerance);
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, 3.0), 0.0, kTolerance);
}

CORE_TEST(curveEvalRemapOfAnEmptyRangeIsTheCurveStart)
{
	const auto points = twoPoints(Interp::Linear);
	Range range;
	range.inMin = 2.0;
	range.inMax = 2.0;
	range.outMin = 5.0;
	range.outMax = 7.0;
	CHECK_CLOSE(CurveEval::remap(points.data(), 2, range, 2.0), 5.0, kTolerance);
}

CORE_TEST(curveEvalInterpNamesRoundTrip)
{
	for (Interp interp : { Interp::Step, Interp::Linear, Interp::Smooth, Interp::Spline })
	{
		Interp parsed = Interp::Step;
		CHECK(CurveEval::parseInterp(CurveEval::interpName(interp), parsed));
		CHECK(parsed == interp);
	}
	Interp unused = Interp::Linear;
	CHECK(!CurveEval::parseInterp("cubic", unused));
}

CORE_TEST(curveEvalValidateRejectsABadCurve)
{
	std::string error;
	CHECK(CurveEval::validate({ { 0.0, 0.0 }, { 1.0, 1.0 } }, error));
	CHECK(!CurveEval::validate({ { 0.0, 0.0 } }, error));
	CHECK(!CurveEval::validate({ { 0.0, 0.0 }, { 0.0, 1.0 } }, error));
	CHECK(!CurveEval::validate({ { 0.0, 0.0 }, { 1.5, 1.0 } }, error));
	CHECK(!CurveEval::validate(std::vector<std::array<double, 2>>(CurveEval::MaxPoints + 1, { 0.5, 0.0 }), error));
}
