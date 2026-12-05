// core/GuideDraw: the primitives a guide draws beyond its joints (design/skeleton-guides.md section 8).

#include "CoreTests.h"

#include "core/GuideDraw.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/RigTemplateValidation.h"

#include <string>
#include <vector>

namespace
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	Mat4 translated(double x, double y, double z)
	{
		Mat4 out;
		out.m[3][0] = x;
		out.m[3][1] = y;
		out.m[3][2] = z;
		return out;
	}

	Guide makeGuide(const std::string& name, GuideKind kind, int jointCount)
	{
		Guide guide;
		guide.name = name;
		guide.kind = kind;
		guide.side = "Left";
		guide.jointCount = jointCount;
		for (const std::string& pinName : guidePinNames(guide))
		{
			GuidePin pin;
			pin.name = pinName;
			guide.pins.push_back(pin);
		}
		return guide;
	}

	GuideDraw::Primitives drawOf(const Guide& guide, const std::vector<Mat4>& pinWorlds, bool hasWarnings = false)
	{
		ValidationReport report;
		const GuideSolve::SolvedGuide solved = GuideSolve::solveGuideFromWorlds(guide, pinWorlds, nullptr, std::vector<char>(static_cast<std::size_t>(guideJointCount(guide)), 0), report);
		CHECK(!report.hasErrors());
		return GuideDraw::build(guide, pinWorlds, solved, hasWarnings);
	}

	// A chain along X with its pins two apart, then the roll pin, then a roll pin per joint with no offset from it.
	std::vector<Mat4> chainPins(int jointCount)
	{
		std::vector<Mat4> pins;
		for (int i = 0; i < jointCount; ++i)
		{
			pins.push_back(translated(2.0 * i, 0.0, 0.0));
		}
		for (int i = 0; i <= jointCount; ++i)
		{
			pins.push_back(translated(0.0, 0.0, 0.0));
		}
		return pins;
	}
}

// Each joint is a frame whose bone comes from the joint before it, and the first joint has none.
CORE_TEST(guideDrawChainFramesHangFromEachOther)
{
	const GuideDraw::Primitives draw = drawOf(makeGuide("tail_00_L_GDE", GuideKind::Chain, 3), chainPins(3));
	CHECK(draw.frames.size() == 3);
	CHECK(draw.frameParents == std::vector<int>({ -1, 0, 1 }));
	CHECK(draw.frameAxesOnly == std::vector<char>({ 0, 0, 0 }));
}

// A chain draws its roll pin's -Y as an arrow with a head: three strokes, in the roll colour.
CORE_TEST(guideDrawChainDrawsTheRollArrow)
{
	const GuideDraw::Primitives draw = drawOf(makeGuide("tail_00_L_GDE", GuideKind::Chain, 3), chainPins(3));
	CHECK(draw.lineEnds.size() == 6);
	CHECK(draw.lineColors.size() == 3);
	if (draw.lineEnds.size() == 6)
	{
		// Half the first segment, straight down the roll pin's -Y.
		CHECK_CLOSE(draw.lineEnds[1].y - draw.lineEnds[0].y, -1.0, 1.0e-9);
	}
}

// A marker is one frame with axes only: it makes no joint to put a sphere or a bone on.
CORE_TEST(guideDrawMarkerIsAnAxesOnlyFrame)
{
	Guide leg = makeGuide("heel_00_L_GDE", GuideKind::Marker, 0);
	ValidationReport report;
	const std::vector<Mat4> pins{ translated(1.0, 2.0, 3.0) };
	const Mat4 parent = translated(0.0, 0.0, 0.0);
	const GuideSolve::SolvedGuide solved = GuideSolve::solveGuideFromWorlds(leg, pins, &parent, {}, report);
	const GuideDraw::Primitives draw = GuideDraw::build(leg, pins, solved, false);
	CHECK(draw.frames.size() == 1);
	CHECK(draw.frameAxesOnly == std::vector<char>({ 1 }));
	CHECK(draw.frameParents == std::vector<int>({ -1 }));
	CHECK(draw.lineEnds.empty());
}

// A limb draws its bend plane through start, the pole and the third joint, with the pole projected onto the plane, and a line
// from the mid joint to the pole pin.
CORE_TEST(guideDrawLimbDrawsItsPlaneAndPoleLine)
{
	const Guide arm = makeGuide("arm_00_L_GDE", GuideKind::Limb, 0);
	const std::vector<Mat4> pins{ translated(0.0, 10.0, 0.0), translated(0.0, 5.0, 1.0), translated(0.0, 0.0, 0.0), translated(3.0, 5.0, 8.0) };
	const GuideDraw::Primitives draw = drawOf(arm, pins);
	CHECK(draw.planePoints.size() == 3);
	CHECK(draw.planeSizes == std::vector<int>({ 3 }));
	CHECK(draw.lineEnds.size() == 2);
	if (draw.planePoints.size() == 3 && draw.lineEnds.size() == 2)
	{
		// The pole line ends on the pole pin itself, and the plane's point for it does not.
		CHECK_CLOSE(draw.lineEnds[1].x, 3.0, 1.0e-9);
		CHECK_CLOSE(draw.lineEnds[1].z, 8.0, 1.0e-9);
		const GuideSolve::SolvedGuide solved = [&]
		{
			ValidationReport report;
			return GuideSolve::solveGuideFromWorlds(arm, pins, nullptr, { 0, 0, 0 }, report);
		}();
		const Vec3 normal = VectorMath::row(solved.joints.front().world, 2);
		const Vec3 start = VectorMath::origin(solved.joints.front().world);
		CHECK_CLOSE(VectorMath::dot(VectorMath::sub(draw.planePoints[1], start), normal), 0.0, 1.0e-9);
	}
}

// A leg with foot joints still draws its bend plane to the ankle (its third joint), not to the toe tip that hangs past it.
CORE_TEST(guideDrawFootLimbPlaneEndsAtTheAnkle)
{
	Guide leg;
	leg.name = "leg_00_L_GDE";
	leg.kind = GuideKind::Limb;
	leg.side = "Left";
	leg.hasFootJoints = true;
	for (const std::string& pinName : guidePinNames(leg))
	{
		GuidePin pin;
		pin.name = pinName;
		leg.pins.push_back(pin);
	}
	// start, mid, end (the ankle), pole, ball, toe tip
	const std::vector<Mat4> pins{ translated(0.0, 10.0, 0.0), translated(0.0, 5.0, 1.0), translated(0.0, 0.0, 0.0), translated(3.0, 5.0, 8.0),
		translated(0.0, -1.0, 3.0), translated(0.0, -1.0, 5.0) };
	const GuideDraw::Primitives draw = drawOf(leg, pins);
	CHECK(draw.planePoints.size() == 3);
	if (draw.planePoints.size() == 3)
	{
		CHECK_CLOSE(draw.planePoints[2].y, 0.0, 1.0e-9);
		CHECK_CLOSE(draw.planePoints[2].z, 0.0, 1.0e-9);
	}
}

// A planar chain draws one polygon through its joints. A chain that is not planar draws none.
CORE_TEST(guideDrawPlanarChainDrawsAPolygon)
{
	Guide finger = makeGuide("index_00_L_GDE", GuideKind::Chain, 3);
	// Three pins, the roll pin, and a roll pin per joint (a planar chain ignores the last three).
	std::vector<Mat4> pins{ translated(0.0, 0.0, 0.0), translated(2.0, 0.0, 0.0), translated(4.0, 1.0, 0.0), translated(0.0, 0.0, 0.0),
		translated(0.0, 0.0, 0.0), translated(0.0, 0.0, 0.0), translated(0.0, 0.0, 0.0) };
	CHECK(drawOf(finger, pins).planeSizes.empty());
	finger.isPlanar = true;
	const GuideDraw::Primitives draw = drawOf(finger, pins);
	CHECK(draw.planeSizes == std::vector<int>({ 3 }));
	CHECK(draw.planePoints.size() == 3);
}

// A curve chain draws its curve as short strokes. The part past its last joint is dimmed unless the joints stretch over it.
CORE_TEST(guideDrawCurveChainDrawsItsCurveDimmedPastTheLastJoint)
{
	Guide tail;
	tail.name = "tail_00_L_GDE";
	tail.kind = GuideKind::Chain;
	tail.side = "Left";
	tail.jointCount = 3;
	tail.placement = GuidePlacement::Curve;
	tail.shapeCount = 3;
	tail.segmentLengths = { 1.0, 1.0 };
	for (const std::string& pinName : guidePinNames(tail))
	{
		GuidePin pin;
		pin.name = pinName;
		tail.pins.push_back(pin);
	}
	const std::vector<Mat4> pins{ translated(0.0, 0.0, 0.0), translated(5.0, 0.0, 0.0), translated(10.0, 0.0, 0.0), translated(0.0, 0.0, 0.0),
		translated(0.0, 0.0, 0.0), translated(0.0, 0.0, 0.0), translated(0.0, 0.0, 0.0) };

	const GuideDraw::Primitives short_ = drawOf(tail, pins);
	// The strokes of the curve come before the roll arrow's three, so look at the curve's own.
	const std::size_t curveStrokes = short_.lineColors.size() - 3;
	CHECK(curveStrokes > 10);
	CHECK(short_.lineColors.front().x != short_.lineColors[curveStrokes - 1].x);

	tail.isStretched = true;
	const GuideDraw::Primitives stretched = drawOf(tail, pins);
	CHECK(stretched.lineColors.size() == short_.lineColors.size());
	CHECK(stretched.lineColors.front().x == stretched.lineColors[curveStrokes - 1].x);
}

// An aim guide draws a line from its origin to the target and one to the up pin, in different colours. Other kinds draw none.
CORE_TEST(guideDrawAimDrawsItsAimAndUpLines)
{
	const Guide aim = makeGuide("eye_00_L_GDE", GuideKind::Aim, 0);
	const std::vector<Mat4> pins{ translated(1.0, 1.0, 1.0), translated(1.0, 5.0, 1.0), translated(1.0, 2.0, 4.0) };
	const GuideDraw::Primitives draw = drawOf(aim, pins);
	CHECK(draw.lineEnds.size() == 4);
	CHECK(draw.lineColors.size() == 2);
	if (draw.lineEnds.size() == 4 && draw.lineColors.size() == 2)
	{
		CHECK_CLOSE(draw.lineEnds[0].y, 1.0, 1.0e-9);
		CHECK_CLOSE(draw.lineEnds[1].y, 5.0, 1.0e-9);
		CHECK_CLOSE(draw.lineEnds[2].y, 1.0, 1.0e-9);
		CHECK_CLOSE(draw.lineEnds[3].z, 4.0, 1.0e-9);
		CHECK(draw.lineColors[0].x != draw.lineColors[1].x);
	}
	// The target and up joints hang their bones from the aim joint.
	CHECK(draw.frameParents == std::vector<int>({ -1, 0, 0 }));
}

// A guide with a warning rings its first pin in red. Without one nothing rings.
CORE_TEST(guideDrawRingsTheFirstPinOfAGuideWithWarnings)
{
	const Guide tail = makeGuide("tail_00_L_GDE", GuideKind::Chain, 2);
	const std::vector<Mat4> pins = chainPins(2);
	CHECK(drawOf(tail, pins, false).ringPoints.empty());
	const GuideDraw::Primitives draw = drawOf(tail, pins, true);
	CHECK(draw.ringPoints.size() == 1);
	CHECK(draw.ringColors.size() == 1);
	if (draw.ringColors.size() == 1)
	{
		CHECK(draw.ringColors[0].x > draw.ringColors[0].y);
	}
}
