// core/GuideCurve and curve placement in the guide file and solve (design/skeleton-guides.md, "Chain placement").

#include "CoreTests.h"

#include "core/GuideCurve.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/RigTemplateValidation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	constexpr double Tol{ 1.0e-6 };

	// An arc of a circle's worth of shape points in the XY plane, so the curve has a known bend.
	const std::vector<Vec3> kBentShape{ { 0.0, 0.0, 0.0 }, { 3.0, 1.0, 0.0 }, { 5.0, 4.0, 0.0 }, { 5.0, 8.0, 0.0 } };
	const std::vector<Vec3> kStraightShape{ { 0.0, 0.0, 0.0 }, { 10.0, 0.0, 0.0 } };

	double distanceBetween(const Vec3& a, const Vec3& b)
	{
		return VectorMath::length(VectorMath::sub(a, b));
	}

	Mat4 translatedFrame(const Vec3& p)
	{
		Mat4 out;
		out.m[3][0] = p.x;
		out.m[3][1] = p.y;
		out.m[3][2] = p.z;
		return out;
	}

	// A curve chain whose shape pins are at these points (the guide has no parent, so the first pin is its world frame and the
	// others are relative to it, as the file stores them).
	Guide makeCurveChain(const std::vector<Vec3>& shape, int jointCount, bool isStretched)
	{
		Guide guide;
		guide.name = "tail_00_L_GDE";
		guide.kind = GuideKind::Chain;
		guide.side = "Left";
		guide.placement = GuidePlacement::Curve;
		guide.jointCount = jointCount;
		guide.shapeCount = static_cast<int>(shape.size());
		guide.isStretched = isStretched;
		guide.segmentLengths = GuideCurve::evenSegmentLengths(shape, guide.fit, jointCount);

		const std::vector<std::string> names = guidePinNames(guide);
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			const Vec3 p = i < shape.size() ? shape[i] : shape[0];
			const Mat4 relative = i == 0 ? translatedFrame(p) : translatedFrame(VectorMath::sub(p, shape[0]));
			GuidePin pin;
			pin.name = names[i];
			for (int r = 0; r < 4; ++r)
			{
				for (int c = 0; c < 4; ++c)
				{
					pin.matrix[static_cast<std::size_t>(4 * r + c)] = relative.m[r][c];
				}
			}
			guide.pins.push_back(pin);
		}
		return guide;
	}

	bool anyContains(const std::vector<std::string>& lines, const std::string& part)
	{
		return std::any_of(lines.begin(), lines.end(), [&part](const std::string& line)
		{
			return line.find(part) != std::string::npos;
		});
	}
}

// The curve passes through every shape point, so a pin the user drags is on the curve it shapes.
CORE_TEST(guideCurvePassesThroughTheShapePoints)
{
	const GuideCurve::Curve curve = GuideCurve::build(kBentShape, GuideFit::Through);
	for (const Vec3& p : kBentShape)
	{
		double nearest = 1.0e9;
		for (const Vec3& sample : curve.points)
		{
			nearest = std::min(nearest, distanceBetween(sample, p));
		}
		CHECK_CLOSE(nearest, 0.0, Tol);
	}
	CHECK(curve.length() > 8.0);
}

// Two shape points give a straight line, and the curve continues along it past either end.
CORE_TEST(guideCurveOfTwoPointsIsStraightAndContinues)
{
	const GuideCurve::Curve curve = GuideCurve::build(kStraightShape, GuideFit::Through);
	CHECK_CLOSE(curve.length(), 10.0, Tol);
	CHECK_CLOSE(GuideCurve::pointAt(curve, 4.0).x, 4.0, Tol);
	CHECK_CLOSE(GuideCurve::pointAt(curve, 13.0).x, 13.0, Tol);
	CHECK_CLOSE(GuideCurve::pointAt(curve, -2.0).x, -2.0, Tol);
}

// Stretch on: the joints spread over the whole curve, the first and last on its ends.
CORE_TEST(guideCurveStretchSpreadsJointsEvenly)
{
	const GuideCurve::Placement placed = GuideCurve::placeJoints(kStraightShape, GuideFit::Through, 5, true, GuideSpacing::Even, {});
	CHECK(placed.joints.size() == 5);
	CHECK(!placed.isShort);
	for (std::size_t i = 0; i < 5; ++i)
	{
		CHECK_CLOSE(placed.joints[i].x, 2.5 * static_cast<double>(i), Tol);
	}
}

// Ends spacing puts the joints closer together at both ends than in the middle, and keeps the ends and the middle in place.
CORE_TEST(guideCurveEndsSpacingIsDenserAtTheEnds)
{
	const GuideCurve::Placement placed = GuideCurve::placeJoints(kStraightShape, GuideFit::Through, 5, true, GuideSpacing::Ends, {});
	CHECK_CLOSE(placed.joints[0].x, 0.0, Tol);
	CHECK_CLOSE(placed.joints[2].x, 5.0, Tol);
	CHECK_CLOSE(placed.joints[4].x, 10.0, Tol);
	const double endGap = placed.joints[1].x - placed.joints[0].x;
	const double middleGap = placed.joints[2].x - placed.joints[1].x;
	CHECK(endGap < middleGap);
	CHECK_CLOSE(placed.joints[1].x - placed.joints[0].x, placed.joints[4].x - placed.joints[3].x, Tol);
}

// Stretch off: each joint is its stored segment length further along the curve, and moving a shape pin leaves the lengths alone.
CORE_TEST(guideCurveWithoutStretchKeepsSegmentLengths)
{
	const std::vector<double> lengths{ 3.0, 2.0, 1.0 };
	const GuideCurve::Placement placed = GuideCurve::placeJoints(kStraightShape, GuideFit::Through, 4, false, GuideSpacing::Even, lengths);
	CHECK(!placed.isShort);
	CHECK_CLOSE(placed.joints[1].x, 3.0, Tol);
	CHECK_CLOSE(placed.joints[2].x, 5.0, Tol);
	CHECK_CLOSE(placed.joints[3].x, 6.0, Tol);

	// A curve shorter than the lengths: the joints run on straight past the end, and the placement says so.
	const GuideCurve::Placement shortCurve = GuideCurve::placeJoints({ { 0.0, 0.0, 0.0 }, { 4.0, 0.0, 0.0 } }, GuideFit::Through, 4, false, GuideSpacing::Even, lengths);
	CHECK(shortCurve.isShort);
	CHECK_CLOSE(shortCurve.joints[3].x, 6.0, Tol);
}

// Even segment lengths are the curve's length over the segments: what a new guide stores.
CORE_TEST(guideCurveEvenSegmentLengths)
{
	const std::vector<double> lengths = GuideCurve::evenSegmentLengths(kStraightShape, GuideFit::Through, 5);
	CHECK(lengths.size() == 4);
	for (const double length : lengths)
	{
		CHECK_CLOSE(length, 2.5, Tol);
	}
	CHECK(GuideCurve::evenSegmentLengths(kStraightShape, GuideFit::Through, 1).empty());
}

// A line resampled to a new count keeps its first and last point and spaces the rest evenly by length, across a bend.
CORE_TEST(guideCurveResamplePolylineKeepsTheEndsAndSpacesByLength)
{
	const std::vector<GuideCurve::Vec3> line{ { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 2.0, 2.0, 0.0 } };   // length 4, bent at 2
	const std::vector<GuideCurve::Resampled> five = GuideCurve::resamplePolyline(line, 5);
	CHECK(five.size() == 5);
	if (five.size() == 5)
	{
		CHECK_CLOSE(five[0].position.x, 0.0, Tol);
		CHECK_CLOSE(five[1].position.x, 1.0, Tol);
		CHECK_CLOSE(five[2].position.x, 2.0, Tol);
		CHECK_CLOSE(five[2].position.y, 0.0, Tol);
		CHECK_CLOSE(five[3].position.y, 1.0, Tol);
		CHECK_CLOSE(five[4].position.y, 2.0, Tol);
		CHECK(five[1].segment == 0);
		CHECK(five[3].segment == 1);
	}
	const std::vector<GuideCurve::Resampled> two = GuideCurve::resamplePolyline(line, 2);
	CHECK(two.size() == 2);
	if (two.size() == 2)
	{
		CHECK_CLOSE(two[1].position.y, 2.0, Tol);
	}
	CHECK(GuideCurve::resamplePolyline(line, 0).empty());
	CHECK(GuideCurve::resamplePolyline({ { 1.0, 1.0, 1.0 }, { 1.0, 1.0, 1.0 } }, 3).empty());
	CHECK(GuideCurve::resamplePolyline({ { 1.0, 1.0, 1.0 } }, 3).empty());
}

// The solve puts a curve chain's joints on its curve, X points down the chain and the chain has the joint count, not the pin count.
CORE_TEST(guideSolveCurveChainRidesTheCurve)
{
	GuideSet set;
	set.guides = { makeCurveChain(kBentShape, 6, true) };
	std::vector<GuideSolve::SolvedGuide> solved;
	ValidationReport report;
	CHECK(GuideSolve::solve(set, solved, report));
	CHECK(!report.hasErrors());
	CHECK(report.warnings.empty());
	const std::vector<GuideSolve::SolvedJoint>& joints = solved[0].joints;
	CHECK(joints.size() == 6);

	const GuideCurve::Placement expected = GuideCurve::placeJoints(kBentShape, GuideFit::Through, 6, true, GuideSpacing::Even, {});
	for (std::size_t i = 0; i < joints.size(); ++i)
	{
		const Vec3 p = VectorMath::origin(joints[i].world);
		CHECK_CLOSE(distanceBetween(p, expected.joints[i]), 0.0, Tol);
	}
	for (std::size_t i = 0; i + 1 < joints.size(); ++i)
	{
		const Vec3 toNext = VectorMath::normalized(VectorMath::sub(expected.joints[i + 1], expected.joints[i]), {});
		const Vec3 x = VectorMath::row(joints[i].world, 0);
		CHECK_CLOSE(distanceBetween(x, toNext), 0.0, Tol);
	}
}

// A curve chain whose segments run past its curve is still solved, with a warning.
CORE_TEST(guideSolveCurveChainWarnsWhenShort)
{
	Guide guide = makeCurveChain(kStraightShape, 4, false);
	guide.segmentLengths = { 5.0, 5.0, 5.0 };
	GuideSet set;
	set.guides = { guide };
	std::vector<GuideSolve::SolvedGuide> solved;
	ValidationReport report;
	CHECK(GuideSolve::solve(set, solved, report));
	CHECK(solved[0].joints.size() == 4);
	CHECK(anyContains(report.warnings, "longer than the curve"));
}

// A cv curve starts on the first pin and ends on the last, but is pulled toward the pins between and does not touch them.
CORE_TEST(guideCvCurveStartsAndEndsOnTheEndPinsAndSkipsTheMiddleOnes)
{
	const GuideCurve::Curve curve = GuideCurve::build(kBentShape, GuideFit::Cv);
	CHECK(curve.points.size() > 2);
	CHECK_CLOSE(distanceBetween(curve.points.front(), kBentShape.front()), 0.0, Tol);
	CHECK_CLOSE(distanceBetween(curve.points.back(), kBentShape.back()), 0.0, Tol);
	for (std::size_t i = 1; i + 1 < kBentShape.size(); ++i)
	{
		double nearest = 1.0e9;
		for (const Vec3& sample : curve.points)
		{
			nearest = std::min(nearest, distanceBetween(sample, kBentShape[i]));
		}
		CHECK(nearest > 0.1);
	}
	// It stays inside the box of its pins (the convex hull property), and is shorter than the line through them.
	for (const Vec3& sample : curve.points)
	{
		CHECK(sample.x >= -Tol && sample.x <= 5.0 + Tol && sample.y >= -Tol && sample.y <= 8.0 + Tol);
	}
	CHECK(curve.length() < GuideCurve::build(kBentShape, GuideFit::Through).length());
}

// Pins in a row give a straight cv curve, and two or three pins still make a curve (a line, a parabola).
CORE_TEST(guideCvCurveOfCollinearPinsIsStraightAndFewPinsWork)
{
	const std::vector<Vec3> row{ { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 4.0, 0.0, 0.0 }, { 6.0, 0.0, 0.0 }, { 8.0, 0.0, 0.0 } };
	const GuideCurve::Curve straight = GuideCurve::build(row, GuideFit::Cv);
	CHECK_CLOSE(straight.length(), 8.0, Tol);
	for (const Vec3& sample : straight.points)
	{
		CHECK_CLOSE(sample.y, 0.0, Tol);
	}
	CHECK_CLOSE(GuideCurve::build(kStraightShape, GuideFit::Cv).length(), 10.0, Tol);
	const GuideCurve::Curve parabola = GuideCurve::build({ { 0.0, 0.0, 0.0 }, { 2.0, 4.0, 0.0 }, { 4.0, 0.0, 0.0 } }, GuideFit::Cv);
	CHECK_CLOSE(distanceBetween(parabola.points.back(), { 4.0, 0.0, 0.0 }), 0.0, Tol);
	double top = 0.0;
	for (const Vec3& sample : parabola.points)
	{
		top = std::max(top, sample.y);
	}
	CHECK_CLOSE(top, 2.0, 1.0e-3);   // a quadratic B-spline peaks half way to its middle control vertex
}

// The solve rides the joints on the cv curve, and the file keeps fit only when it is not through.
CORE_TEST(guideSolveAndFileKeepACvFit)
{
	Guide guide = makeCurveChain(kBentShape, 6, true);
	guide.fit = GuideFit::Cv;
	GuideSet set;
	set.guides = { guide };
	std::vector<GuideSolve::SolvedGuide> solved;
	ValidationReport solveReport;
	CHECK(GuideSolve::solve(set, solved, solveReport));
	const GuideCurve::Placement expected = GuideCurve::placeJoints(kBentShape, GuideFit::Cv, 6, true, GuideSpacing::Even, {});
	for (std::size_t i = 0; i < solved[0].joints.size(); ++i)
	{
		CHECK_CLOSE(distanceBetween(VectorMath::origin(solved[0].joints[i].world), expected.joints[i]), 0.0, Tol);
	}

	const std::string text = serializeGuides(set);
	CHECK(text.find("\"fit\": \"cv\"") != std::string::npos);
	GuideSet loaded;
	ValidationReport report;
	deserializeGuides(text, loaded, report);
	CHECK(!report.hasErrors());
	CHECK(loaded.guides.size() == 1 && loaded.guides[0].fit == GuideFit::Cv);
	CHECK(serializeGuides(loaded) == text);

	GuideSet through;
	through.guides = { makeCurveChain(kBentShape, 6, true) };
	CHECK(serializeGuides(through).find("\"fit\"") == std::string::npos);

	std::string bad = text;
	bad.replace(bad.find("\"cv\""), 4, "\"nurbs\"");
	GuideSet rejected;
	ValidationReport badReport;
	deserializeGuides(bad, rejected, badReport);
	CHECK(badReport.hasErrors());
}

// The file keeps a curve chain's own fields, and a pins chain's text is unchanged by them.
CORE_TEST(guideFileRoundTripsCurvePlacement)
{
	Guide guide = makeCurveChain(kBentShape, 5, false);
	guide.spacing = GuideSpacing::Ends;
	guide.segmentLengths = { 1.5, 2.0, 2.5, 3.0 };
	GuideSet set;
	set.guides = { guide };

	const std::string text = serializeGuides(set);
	CHECK(text.find("\"placement\": \"curve\"") != std::string::npos);
	GuideSet loaded;
	ValidationReport report;
	deserializeGuides(text, loaded, report);
	CHECK(!report.hasErrors());
	CHECK(loaded.guides.size() == 1);
	const Guide& back = loaded.guides[0];
	CHECK(back.placement == GuidePlacement::Curve);
	CHECK(back.shapeCount == 4);
	CHECK(back.jointCount == 5);
	CHECK(!back.isStretched);
	CHECK(back.spacing == GuideSpacing::Ends);
	CHECK(back.segmentLengths == guide.segmentLengths);
	CHECK(back.pins.size() == 10);   // four shape pins, the roll pin and a roll pin for each of the five joints
	CHECK(serializeGuides(loaded) == text);
}

// Curve keys are required with placement "curve", and an error with "pins".
CORE_TEST(guideFileChecksCurveKeys)
{
	Guide curve = makeCurveChain(kBentShape, 4, true);
	GuideSet set;
	set.guides = { curve };
	std::string text = serializeGuides(set);

	std::string missing = text;
	const std::size_t at = missing.find("\"shapeCount\": 4, ");
	CHECK(at != std::string::npos);
	missing.erase(at, std::string("\"shapeCount\": 4, ").size());
	GuideSet loaded;
	ValidationReport report;
	deserializeGuides(missing, loaded, report);
	CHECK(report.hasErrors());

	Guide pins = curve;
	pins.placement = GuidePlacement::Pins;
	pins.jointCount = 4;
	pins.isPlanar = true;   // no joint roll pins, so five pins are exactly right and shapeCount is the only fault
	pins.pins.resize(5);
	pins.pins[4].name = GuidePinName::Roll;
	for (int i = 0; i < 4; ++i)
	{
		pins.pins[static_cast<std::size_t>(i)].name = chainPinName(i);
	}
	GuideSet pinsSet;
	pinsSet.guides = { pins };
	std::string pinsText = serializeGuides(pinsSet);
	CHECK(pinsText.find("shapeCount") == std::string::npos);
	pinsText.replace(pinsText.find("\"planar\""), 0, "\"shapeCount\": 4, ");
	ValidationReport pinsReport;
	GuideSet pinsLoaded;
	deserializeGuides(pinsText, pinsLoaded, pinsReport);
	CHECK(pinsReport.hasErrors());
}

// A curve chain with too few shape pins or a wrong number of segment lengths is invalid.
CORE_TEST(guideValidateRejectsBadCurveFields)
{
	Guide guide = makeCurveChain(kBentShape, 4, true);
	guide.segmentLengths = { 1.0, 2.0 };
	GuideSet set;
	set.guides = { guide };
	ValidationReport report;
	validateGuides(set, report);
	CHECK(anyContains(report.errors, "segmentLengths"));

	Guide tooFew = makeCurveChain(kBentShape, 4, true);
	tooFew.shapeCount = 1;
	GuideSet fewSet;
	fewSet.guides = { tooFew };
	ValidationReport fewReport;
	validateGuides(fewSet, fewReport);
	CHECK(anyContains(fewReport.errors, "shapeCount"));
}
