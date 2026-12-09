// core/GuideSolve: one test per orientation rule of design/skeleton-guides.md section 5, and the checks on the set (parents,
// scale, markers, a bad set). Pin matrices are built from world matrices, so each expected number reads off the pin positions.

#include "CoreTests.h"

#include "core/Constants.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/RigTemplateValidation.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
	using GuideSolve::SolvedGuide;
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	constexpr double Tol{ 1.0e-6 };

	std::array<double, 16> toArray(const Mat4& m)
	{
		std::array<double, 16> out{};
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				out[static_cast<std::size_t>(4 * r + c)] = m.m[r][c];
			}
		}
		return out;
	}

	Mat4 rotation(const Vec3& axis, double degrees)
	{
		const double r = VectorMath::toRadians(degrees);
		return VectorMath::makeFrame(VectorMath::rotateAboutAxis({ 1.0, 0.0, 0.0 }, axis, r), VectorMath::rotateAboutAxis({ 0.0, 1.0, 0.0 }, axis, r),
			VectorMath::rotateAboutAxis({ 0.0, 0.0, 1.0 }, axis, r), { 0.0, 0.0, 0.0 });
	}

	Mat4 at(const Vec3& p, const Mat4& rotationOnly = Mat4())
	{
		return VectorMath::makeFrame(VectorMath::row(rotationOnly, 0), VectorMath::row(rotationOnly, 1), VectorMath::row(rotationOnly, 2), p);
	}

	void checkVec(const Vec3& a, const Vec3& b)
	{
		CHECK_CLOSE(a.x, b.x, Tol);
		CHECK_CLOSE(a.y, b.y, Tol);
		CHECK_CLOSE(a.z, b.z, Tol);
	}

	void checkMat(const Mat4& a, const Mat4& b)
	{
		for (int r = 0; r < 4; ++r)
		{
			checkVec({ a.m[r][0], a.m[r][1], a.m[r][2] }, { b.m[r][0], b.m[r][1], b.m[r][2] });
		}
	}

	Vec3 axisRow(const Mat4& m, int r)
	{
		return VectorMath::row(m, r);
	}

	Guide makeGuide(const std::string& name, GuideKind kind, const std::string& side)
	{
		Guide guide;
		guide.name = name;
		guide.kind = kind;
		guide.side = side;
		return guide;
	}

	// The guide's pins from world matrices in its pin order: the first pin as it is (the guide has no parent) and the others
	// relative to it, as the file stores them. A chain's joint roll pins are relative to its shared roll pin.
	void setPins(Guide& guide, const std::vector<Mat4>& worlds)
	{
		const std::vector<std::string> names = guidePinNames(guide);
		CHECK(names.size() == worlds.size());
		const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
		// A limb's mid, ball and toeTip are relative to its plane's frame.
		const Mat4 plane = guide.kind == GuideKind::Limb ? GuideSolve::limbPlaneFrame(worlds[0], worlds[2], worlds[3]) : Mat4();
		guide.pins.clear();
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			GuidePin pin;
			pin.name = names[i];
			const bool isJointRoll = guideHasJointRollPins(guide) && i > sharedRoll;
			const Mat4& parent = guidePinIsInPlaneFrame(guide, names[i]) ? plane : worlds[isJointRoll ? sharedRoll : 0];
			pin.matrix = toArray(i == 0 ? worlds[0] : VectorMath::multiply(worlds[i], VectorMath::inverseAffine(parent)));
			guide.pins.push_back(pin);
		}
	}

	// The inverse of setPins: the world matrix of each pin of a guide that has no parent.
	std::vector<Mat4> pinWorldsOf(const Guide& guide)
	{
		const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
		std::vector<Mat4> worlds;
		for (const GuidePin& pin : guide.pins)
		{
			worlds.push_back(VectorMath::fromRowMajor(pin.matrix.data()));
		}
		const Mat4 first = worlds[0];
		for (std::size_t i = 1; i < worlds.size(); ++i)
		{
			if (guidePinIsInPlaneFrame(guide, guide.pins[i].name))
			{
				continue;
			}
			const bool isJointRoll = guideHasJointRollPins(guide) && i > sharedRoll;
			worlds[i] = VectorMath::multiply(worlds[i], isJointRoll ? worlds[sharedRoll] : first);
		}
		if (guide.kind == GuideKind::Limb)
		{
			const Mat4 plane = GuideSolve::limbPlaneFrame(first, worlds[2], worlds[3]);
			for (std::size_t i = 1; i < worlds.size(); ++i)
			{
				if (guidePinIsInPlaneFrame(guide, guide.pins[i].name))
				{
					worlds[i] = VectorMath::multiply(worlds[i], plane);
				}
			}
		}
		return worlds;
	}

	// A chain through these points. The roll pin is at the first point with the given rotation, and a non-planar chain's joint
	// roll pins sit on it (no offset) unless jointRolls gives a joint a turn about X, in degrees.
	Guide makeChain(const std::string& name, const std::string& side, bool isPlanar, const std::vector<Vec3>& points, const Mat4& roll = Mat4(),
		const std::vector<double>& jointRolls = {})
	{
		Guide guide = makeGuide(name, GuideKind::Chain, side);
		guide.jointCount = static_cast<int>(points.size());
		guide.isPlanar = isPlanar;
		std::vector<Mat4> worlds;
		for (const Vec3& p : points)
		{
			worlds.push_back(at(p));
		}
		worlds.push_back(at(points[0], roll));
		for (std::size_t j = 0; !isPlanar && j < points.size(); ++j)
		{
			const double degrees = j < jointRolls.size() ? jointRolls[j] : 0.0;
			worlds.push_back(at(points[0], VectorMath::multiply(rotation({ 1.0, 0.0, 0.0 }, degrees), roll)));
		}
		setPins(guide, worlds);
		return guide;
	}

	struct LimbPoints
	{
		Vec3 start{ 0.0, 10.0, 0.0 };
		Vec3 mid{ 0.0, 5.5, 0.5 };
		Vec3 end{ 0.0, 1.0, 0.0 };
		Vec3 pole{ 0.0, 5.0, 6.0 };
		Vec3 ball{ 0.0, 0.0, 3.0 };
		Vec3 toeTip{ 0.0, 0.0, 5.0 };
		Mat4 endFrame;   // the end pin's rotation
	};

	Guide makeLimb(const std::string& name, const std::string& side, bool hasFoot, GuideEndOrient endOrient, const LimbPoints& points)
	{
		Guide guide = makeGuide(name, GuideKind::Limb, side);
		guide.hasFootJoints = hasFoot;
		guide.endOrient = endOrient;
		guide.jointNames = { "thigh", "shin", "foot" };
		std::vector<Mat4> worlds{ at(points.start), at(points.mid), at(points.end, points.endFrame), at(points.pole) };
		if (hasFoot)
		{
			guide.jointNames.push_back("ball");
			guide.jointNames.push_back("toeTip");
			worlds.push_back(at(points.ball));
			worlds.push_back(at(points.toeTip));
		}
		setPins(guide, worlds);
		return guide;
	}

	Guide makePoint(const std::string& name, const std::string& side, GuideKind kind, const Mat4& world)
	{
		Guide guide = makeGuide(name, kind, side);
		setPins(guide, { world });
		return guide;
	}

	GuideSet makeSet(const std::vector<Guide>& guides)
	{
		GuideSet set;
		set.guides = guides;
		return set;
	}

	struct Solved
	{
		std::vector<SolvedGuide> guides;
		ValidationReport report;
	};

	Solved solveOk(const GuideSet& set)
	{
		Solved solved;
		CHECK(GuideSolve::solve(set, solved.guides, solved.report));
		CHECK(!solved.report.hasErrors());
		return solved;
	}

	bool anyContains(const std::vector<std::string>& lines, const std::string& part)
	{
		return std::any_of(lines.begin(), lines.end(), [&part](const std::string& line)
		{
			return line.find(part) != std::string::npos;
		});
	}

	void checkOrthonormal(const Mat4& m)
	{
		const Vec3 x = axisRow(m, 0);
		const Vec3 y = axisRow(m, 1);
		const Vec3 z = axisRow(m, 2);
		CHECK_CLOSE(VectorMath::length(x), 1.0, Tol);
		CHECK_CLOSE(VectorMath::length(y), 1.0, Tol);
		CHECK_CLOSE(VectorMath::length(z), 1.0, Tol);
		CHECK_CLOSE(VectorMath::dot(x, y), 0.0, Tol);
		CHECK_CLOSE(VectorMath::dot(x, z), 0.0, Tol);
		checkVec(VectorMath::cross(x, y), z);
	}

	double bendOffZ(const GuideSolve::SolvedJoint& joint)
	{
		const GuideSolve::Planarity p = GuideSolve::planarity(joint.local);
		return std::fabs(p.xDegrees) + std::fabs(p.yDegrees);
	}
}

// Rule 1: X points down the chain, toward the next joint. With no plane to keep, each joint is the one before turned by the
// shortest arc, and the last copies the one before it.
CORE_TEST(guideSolveChainXPointsDownTheChain)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 4.0, 1.0, 1.0 }, { 6.0, 3.0, 1.0 } };
	const Solved solved = solveOk(makeSet({ makeChain("tail_00_L_GDE", "Left", false, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK(joints.size() == 4);
	for (std::size_t i = 0; i < 3; ++i)
	{
		checkVec(axisRow(joints[i].world, 0), VectorMath::normalized(VectorMath::sub(points[i + 1], points[i]), {}));
	}
	for (std::size_t i = 0; i < 4; ++i)
	{
		checkVec(VectorMath::origin(joints[i].world), points[i]);
		checkOrthonormal(joints[i].world);
	}
	for (int r = 0; r < 3; ++r)
	{
		checkVec(axisRow(joints[3].world, r), axisRow(joints[2].world, r));
	}
	// A bend out of the first joint's plane turns about X or Y too: a non-planar chain doesn't hold to Z.
	CHECK(bendOffZ(joints[1]) > 1.0);
}

// Rules 2 and 3: a planar chain has a full frame on its first joint and bends on Z only after it, in the first joint's plane.
CORE_TEST(guideSolvePlanarChainBendsOnZOnly)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 1.0, 0.0, 0.0 }, { 2.0, 1.0, 0.0 }, { 2.0, 2.0, 0.0 } };
	const Solved solved = solveOk(makeSet({ makeChain("finger_00_L_GDE", "Left", true, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK(!solved.report.hasErrors() && solved.report.warnings.empty());
	for (std::size_t i = 1; i < joints.size(); ++i)
	{
		CHECK_CLOSE(joints[i].jointOrient.x, 0.0, Tol);
		CHECK_CLOSE(joints[i].jointOrient.y, 0.0, Tol);
		CHECK_CLOSE(bendOffZ(joints[i]), 0.0, Tol);
	}
	// Joint 1 aims at pin 2 (45 degrees from X), joint 2 at pin 3 (90 degrees), and the last copies joint 2: it is a leaf.
	CHECK_CLOSE(joints[1].jointOrient.z, 45.0, Tol);
	CHECK_CLOSE(joints[2].jointOrient.z, 45.0, Tol);
	CHECK_CLOSE(joints[3].jointOrient.z, 0.0, Tol);
	for (std::size_t i = 0; i < joints.size(); ++i)
	{
		checkVec(VectorMath::origin(joints[i].world), points[i]);
	}
}

// A planar chain's pins off its plane are projected onto it, with a warning, so the joints stay on the plane.
CORE_TEST(guideSolvePlanarChainProjectsOffPlanePins)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 1.0, 0.0, 0.0 }, { 2.0, 1.0, 0.5 }, { 2.0, 2.0, 0.0 } };
	const Solved solved = solveOk(makeSet({ makeChain("finger_00_L_GDE", "Left", true, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK_CLOSE(VectorMath::origin(joints[2].world).z, 0.0, Tol);
	CHECK_CLOSE(VectorMath::origin(joints[2].world).y, 1.0, Tol);
	CHECK(anyContains(solved.report.warnings, "pin2"));
	CHECK_CLOSE(bendOffZ(joints[2]), 0.0, Tol);
}

// pinMatricesFromWorlds undoes the composition: the pins' worlds of a foot limb with its pole off to the side, and of a chain
// with joint rolls, give back the matrices they were set from.
CORE_TEST(guidePinMatricesFromWorldsInvertsThePinComposition)
{
	LimbPoints points;
	points.pole = { 3.0, 5.0, 6.0 };
	const std::vector<Guide> guides{ makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Plane, points),
		makeChain("tail_00_L_GDE", "Left", false, { { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 4.0, 1.0, 0.0 } }, rotation({ 1.0, 0.0, 0.0 }, 20.0), { 0.0, 30.0, 10.0 }) };
	for (const Guide& guide : guides)
	{
		const std::vector<std::array<double, 16>> matrices = GuideSolve::pinMatricesFromWorlds(guide, pinWorldsOf(guide), Mat4());
		CHECK(matrices.size() == guide.pins.size());
		for (std::size_t p = 0; p < matrices.size() && p < guide.pins.size(); ++p)
		{
			for (std::size_t i = 0; i < 16; ++i)
			{
				CHECK_CLOSE(matrices[p][i], guide.pins[p].matrix[i], Tol);
			}
		}
	}
}

// An aim guide's first joint points X at the target and Z toward the up pin; the target and up joints sit at their pins with
// the aim joint's rotation.
CORE_TEST(guideSolveAimPointsXAtTheTargetAndZTowardUp)
{
	Guide aim = makeGuide("eye_00_L_GDE", GuideKind::Aim, "Left");
	aim.jointNames = { "eye", "eyeTarget", "eyeUp" };
	setPins(aim, { at({ 1.0, 1.0, 1.0 }), at({ 1.0, 5.0, 1.0 }), at({ 1.0, 2.0, 4.0 }) });
	const Solved solved = solveOk(makeSet({ aim }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK(joints.size() == 3);
	CHECK(solved.report.warnings.empty());
	if (joints.size() == 3)
	{
		checkVec(axisRow(joints[0].world, 0), { 0.0, 1.0, 0.0 });
		checkVec(axisRow(joints[0].world, 2), { 0.0, 0.0, 1.0 });
		checkVec(axisRow(joints[0].world, 1), { -1.0, 0.0, 0.0 });
		checkVec(VectorMath::origin(joints[1].world), { 1.0, 5.0, 1.0 });
		checkVec(VectorMath::origin(joints[2].world), { 1.0, 2.0, 4.0 });
		for (int r = 0; r < 3; ++r)
		{
			checkVec(axisRow(joints[1].world, r), axisRow(joints[0].world, r));
			checkVec(axisRow(joints[2].world, r), axisRow(joints[0].world, r));
		}
	}
}

// An up pin on the aim line gives no side: the solve warns and falls back on the origin pin's Z.
CORE_TEST(guideSolveAimWarnsWhenUpIsOnTheAimLine)
{
	Guide aim = makeGuide("eye_00_L_GDE", GuideKind::Aim, "Left");
	aim.jointNames = { "eye", "eyeTarget", "eyeUp" };
	setPins(aim, { at({ 0.0, 0.0, 0.0 }), at({ 4.0, 0.0, 0.0 }), at({ 2.0, 0.0, 0.0 }) });
	const Solved solved = solveOk(makeSet({ aim }));
	CHECK(anyContains(solved.report.warnings, "up pin"));
	checkVec(axisRow(solved.guides[0].joints[0].world, 0), { 1.0, 0.0, 0.0 });
	checkVec(axisRow(solved.guides[0].joints[0].world, 2), { 0.0, 0.0, 1.0 });
}

// Rule 4: the roll pin's Y is the joints' Y, so the up side, -Y, is the side the author set by rolling the pin.
CORE_TEST(guideSolveRollPinSetsTheUpSide)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 4.0, 0.0, 0.0 } };
	const Solved plain = solveOk(makeSet({ makeChain("neck_00_M_GDE", "Center", false, points) }));
	checkVec(axisRow(plain.guides[0].joints[0].world, 1), { 0.0, 1.0, 0.0 });
	const Solved rolled = solveOk(makeSet({ makeChain("neck_00_M_GDE", "Center", false, points, rotation({ 1.0, 0.0, 0.0 }, 90.0)) }));
	checkVec(axisRow(rolled.guides[0].joints[0].world, 1), { 0.0, 0.0, 1.0 });
	// Every joint carries the roll: no twist between joints.
	for (const GuideSolve::SolvedJoint& joint : rolled.guides[0].joints)
	{
		checkVec(axisRow(joint.world, 1), { 0.0, 0.0, 1.0 });
	}
}

// Section 6: a joint's own roll pin turns that joint alone, on top of the shared roll. The joints before it and after it (down to
// the leaf, which copies its parent) are carried without the twist, so one pin never drags the rest of the chain.
CORE_TEST(guideSolveJointRollPinTurnsOnlyThatJoint)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 2.0, 0.0, 0.0 }, { 4.0, 0.0, 0.0 }, { 6.0, 0.0, 0.0 }, { 8.0, 0.0, 0.0 } };
	const Solved plain = solveOk(makeSet({ makeChain("tail_00_M_GDE", "Center", false, points) }));
	const std::vector<double> turns{ 0.0, 0.0, 90.0, 0.0, 0.0 };
	const Solved rolled = solveOk(makeSet({ makeChain("tail_00_M_GDE", "Center", false, points, Mat4(), turns) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = rolled.guides[0].joints;
	checkVec(axisRow(joints[2].world, 1), { 0.0, 0.0, 1.0 });
	checkVec(axisRow(joints[2].world, 2), { 0.0, -1.0, 0.0 });
	for (const std::size_t j : { std::size_t{ 0 }, std::size_t{ 1 }, std::size_t{ 3 } })
	{
		checkMat(joints[j].world, plain.guides[0].joints[j].world);
	}
	// The leaf copies its parent's rotation (rule 7), so a roll on the leaf itself has nothing to turn.
	checkMat(joints[4].world, plain.guides[0].joints[4].world);

	// On top of the shared roll: 90 degrees of each is 180.
	const Solved both = solveOk(makeSet({ makeChain("tail_00_M_GDE", "Center", false, points, rotation({ 1.0, 0.0, 0.0 }, 90.0), turns) }));
	checkVec(axisRow(both.guides[0].joints[2].world, 1), { 0.0, -1.0, 0.0 });
	checkVec(axisRow(both.guides[0].joints[1].world, 1), { 0.0, 0.0, 1.0 });
}

// The mid pin is in the plane's frame, so turning the pole about the start-to-end line carries the mid joint round with the plane
// and leaves it in it, with nothing to warn about.
CORE_TEST(guideSolveLimbMidPinRollsWithThePole)
{
	const LimbPoints points;
	Guide leg = makeLimb("leg_00_L_GDE", "Left", false, GuideEndOrient::Plane, points);
	checkVec(VectorMath::origin(solveOk(makeSet({ leg })).guides[0].joints[1].world), points.mid);
	// The pole's offset from the start pin, (0, -5, 6), turned a quarter about the line from the hip to the ankle (the Y axis).
	for (GuidePin& pin : leg.pins)
	{
		if (pin.name == GuidePinName::Pole)
		{
			pin.matrix[12] = 6.0;
			pin.matrix[13] = -5.0;
			pin.matrix[14] = 0.0;
		}
	}
	const Solved turned = solveOk(makeSet({ leg }));
	checkVec(VectorMath::origin(turned.guides[0].joints[1].world), { 0.5, 5.5, 0.0 });
	CHECK(turned.report.warnings.empty());
}

// Rule 3 for a limb, and rule 4: the plane runs from the hip to the toe tip and the pole is on the joints' -Y side.
CORE_TEST(guideSolveLimbIsPlanarToTheToeTip)
{
	const LimbPoints points;
	const Solved solved = solveOk(makeSet({ makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Plane, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK(joints.size() == 5);
	const Vec3 expected[]{ points.start, points.mid, points.end, points.ball, points.toeTip };
	for (std::size_t i = 0; i < joints.size(); ++i)
	{
		checkVec(VectorMath::origin(joints[i].world), expected[i]);
		checkOrthonormal(joints[i].world);
		if (i > 0)
		{
			CHECK_CLOSE(bendOffZ(joints[i]), 0.0, Tol);
		}
	}
	checkVec(axisRow(joints[0].world, 0), VectorMath::normalized(VectorMath::sub(points.mid, points.start), {}));
	// The pole is in front (+Z), so the joints' Y points back.
	CHECK(VectorMath::dot(axisRow(joints[0].world, 1), { 0.0, 0.0, 1.0 }) < -0.9);
	// Every joint turns about the same Z, the plane's normal.
	for (const GuideSolve::SolvedJoint& joint : joints)
	{
		checkVec(axisRow(joint.world, 2), axisRow(joints[0].world, 2));
	}
	// The toe tip is a leaf: no orientation of its own.
	CHECK_CLOSE(joints[4].jointOrient.z, 0.0, Tol);
}

// The mid, ball and toe tip pins are projected onto the plane when they are off it.
CORE_TEST(guideSolveLimbProjectsOffPlanePins)
{
	LimbPoints points;
	points.mid.x = 1.0;
	points.ball.x = -0.5;
	const Solved solved = solveOk(makeSet({ makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Plane, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	CHECK_CLOSE(VectorMath::origin(joints[1].world).x, 0.0, Tol);
	CHECK_CLOSE(VectorMath::origin(joints[3].world).x, 0.0, Tol);
	CHECK(anyContains(solved.report.warnings, "mid"));
	CHECK(anyContains(solved.report.warnings, "ball"));
	for (std::size_t i = 1; i < joints.size(); ++i)
	{
		CHECK_CLOSE(bendOffZ(joints[i]), 0.0, Tol);
	}
}

// A straight limb with the pole on the start-to-end line has no side: the start pin's -Y stands in for the pole.
CORE_TEST(guideSolveStraightLimbUsesTheStartPinsMinusY)
{
	LimbPoints points;
	points.start = { 0.0, 0.0, 0.0 };
	points.mid = { 5.0, 0.0, 0.0 };
	points.end = { 10.0, 0.0, 0.0 };
	points.pole = { 5.0, 0.0, 0.0 };
	const Solved solved = solveOk(makeSet({ makeLimb("arm_00_L_GDE", "Left", false, GuideEndOrient::Plane, points) }));
	CHECK(anyContains(solved.report.warnings, "pole"));
	checkVec(axisRow(solved.guides[0].joints[0].world, 0), { 1.0, 0.0, 0.0 });
	checkVec(axisRow(solved.guides[0].joints[0].world, 1), { 0.0, 1.0, 0.0 });
}

// The end break (endOrient pin): the end joint takes its pin's full frame, and the foot lies in the end joint's own plane and
// bends on Z there.
CORE_TEST(guideSolveLimbEndBreaksThePlane)
{
	LimbPoints points;
	points.endFrame = rotation({ 0.0, 1.0, 0.0 }, 30.0);
	const Solved solved = solveOk(makeSet({ makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Pin, points) }));
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	const Mat4 pinFrame = at(points.end, points.endFrame);
	checkMat(joints[2].world, pinFrame);
	CHECK(bendOffZ(joints[2]) > 1.0);

	const Vec3 normal = axisRow(joints[2].world, 2);
	for (std::size_t i = 3; i < joints.size(); ++i)
	{
		CHECK_CLOSE(VectorMath::dot(VectorMath::sub(VectorMath::origin(joints[i].world), points.end), normal), 0.0, Tol);
		CHECK_CLOSE(bendOffZ(joints[i]), 0.0, Tol);
	}
	CHECK(anyContains(solved.report.warnings, "ball"));

	// Plane mode on the same pins keeps the end joint bend-only, whatever the end pin's rotation.
	const Solved flat = solveOk(makeSet({ makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Plane, points) }));
	CHECK_CLOSE(bendOffZ(flat.guides[0].joints[2]), 0.0, Tol);
}

// Rule 5: a root Center guide's first pin is projected onto X = 0, with a warning when it was off it. The other pins are free: they sit
// in the first pin's frame, so a guide turned about its root keeps its shape instead of being flattened onto the plane.
CORE_TEST(guideSolveCenterGuideRootLiesOnTheMidPlane)
{
	const std::vector<Vec3> points{ { 2.0, 0.0, 0.0 }, { 2.0, 3.0, 0.0 }, { 2.0, 6.0, 0.0 } };
	const Solved solved = solveOk(makeSet({ makeChain("spine_00_M_GDE", "Center", false, points) }));
	CHECK_CLOSE(VectorMath::origin(solved.guides[0].joints[0].world).x, 0.0, Tol);
	CHECK(anyContains(solved.report.warnings, "X = 0"));
}

CORE_TEST(guideSolveCenterChainTurnedAboutItsRootKeepsItsShape)
{
	// The pins are in the first pin's frame, which is turned 30 degrees about Z, so the chain leans off the plane as one piece.
	const double angle = 30.0 * 3.14159265358979323846 / 180.0;
	Guide chain = makeChain("spine_00_M_GDE", "Center", false, { { 0.0, 0.0, 0.0 }, { 0.0, 3.0, 0.0 }, { 0.0, 6.0, 0.0 } });
	chain.pins[0].matrix = [&]
	{
		const Mat4 turned = rotation({ 0.0, 0.0, 1.0 }, 30.0);
		std::array<double, 16> flat{};
		for (std::size_t r = 0; r < 4; ++r)
		{
			for (std::size_t c = 0; c < 4; ++c)
			{
				flat[4 * r + c] = turned.m[r][c];
			}
		}
		return flat;
	}();
	const Solved solved = solveOk(makeSet({ chain }));
	CHECK(!anyContains(solved.report.warnings, "X = 0"));
	const Vec3 last = VectorMath::origin(solved.guides[0].joints.back().world);
	CHECK_CLOSE(std::fabs(last.x), 6.0 * std::sin(angle), Tol);
	CHECK_CLOSE(last.y, 6.0 * std::cos(angle), Tol);
}

// Rule 5 does not reach a guide that hangs from another: a skirt joint under a pelvis that is turned about Y sits off X = 0 in the
// world, and that is not a mistake.
CORE_TEST(guideSolveCenterPointUnderAGuideIsNotHeldToTheMidPlane)
{
	Guide pelvis = makePoint("pelvis_00_M_GDE", "Center", GuideKind::Point, at({ 0.0, 5.0, 0.0 }, rotation({ 0.0, 1.0, 0.0 }, 40.0)));
	Guide skirt = makePoint("skirt_00_M_GDE", "Center", GuideKind::Point, at({ 2.0, 4.0, 0.0 }));
	skirt.parent = GuideParent{ "pelvis_00_M_GDE", 0 };
	const Solved solved = solveOk(makeSet({ pelvis, skirt }));
	CHECK(!anyContains(solved.report.warnings, "X = 0"));
	// The skirt's pin is placed in the pelvis's frame, so turning the pelvis 40 degrees about Y carries it off the plane.
	CHECK_CLOSE(VectorMath::origin(solved.guides[1].joints[0].world).x, 2.0 * std::cos(40.0 * 3.14159265358979323846 / 180.0), Tol);

	// The same point with no parent is a root guide, so its first pin is still projected, with a warning.
	const Solved root = solveOk(makeSet({ makePoint("skirt_00_M_GDE", "Center", GuideKind::Point, at({ 2.0, 4.0, 0.0 })) }));
	CHECK(anyContains(root.report.warnings, "X = 0"));
	CHECK_CLOSE(VectorMath::origin(root.guides[0].joints[0].world).x, 0.0, Tol);
}

// Rule 6: a Right guide with the mirrored pins of a Left guide makes the Left joints reflected across X = 0 with the three
// axes negated, so the same jointOrient values pose both sides mirror-wise and X points up the chain.
CORE_TEST(guideSolveRightIsTheBehaviourMirrorOfLeft)
{
	LimbPoints points;
	points.start = { 2.0, 10.0, 0.0 };
	points.mid = { 2.0, 5.5, 0.5 };
	points.end = { 2.0, 1.0, 0.0 };
	points.pole = { 2.0, 5.0, 6.0 };
	points.ball = { 2.0, 0.0, 3.0 };
	points.toeTip = { 2.0, 0.0, 5.0 };
	const Guide left = makeLimb("leg_00_L_GDE", "Left", true, GuideEndOrient::Plane, points);
	Guide right = left;
	right.name = "leg_00_R_GDE";
	right.side = "Right";
	// The left pins are relative to the first pin or the plane frame, so the mirror is taken on their world matrices.
	std::vector<Mat4> rightWorlds;
	for (const Mat4& world : pinWorldsOf(left))
	{
		rightWorlds.push_back(GuideSolve::mirrorBehaviour(world));
	}
	setPins(right, rightWorlds);

	const Solved solved = solveOk(makeSet({ left, right }));
	const std::vector<GuideSolve::SolvedJoint>& l = solved.guides[0].joints;
	const std::vector<GuideSolve::SolvedJoint>& r = solved.guides[1].joints;
	CHECK(l.size() == r.size());
	for (std::size_t i = 0; i < l.size(); ++i)
	{
		checkMat(r[i].world, GuideSolve::mirrorBehaviour(l[i].world));
		checkOrthonormal(r[i].world);
		if (i > 0)
		{
			checkVec(r[i].jointOrient, l[i].jointOrient);
			checkVec(VectorMath::origin(r[i].local), VectorMath::scale(VectorMath::origin(l[i].local), -1.0));
			// X points up the chain on the right.
			CHECK(VectorMath::dot(axisRow(r[i].world, 0), VectorMath::sub(VectorMath::origin(r[i - 1].world), VectorMath::origin(r[i].world))) > 0.0);
		}
	}
	CHECK(VectorMath::dot(axisRow(l[0].world, 0), axisRow(r[0].world, 0)) < 0.0);
}

// Rule 7: a leaf has a zero jointOrient and copies its parent's rotation. A joint with a guide under it is not a leaf and keeps
// its own frame, the pin's for a point.
CORE_TEST(guideSolveLeafCopiesItsParentsRotation)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 1.0, 0.0, 0.0 }, { 2.0, 1.0, 0.0 } };
	const Guide finger = makeChain("finger_00_L_GDE", "Left", true, points);
	Guide tip = makePoint("tip_00_L_GDE", "Left", GuideKind::Point, at({ 0.0, 0.0, 0.0 }, rotation({ 0.0, 1.0, 0.0 }, 40.0)));
	tip.parent = GuideParent{ "finger_00_L_GDE", kEndJoint };

	const Solved leaf = solveOk(makeSet({ finger, tip }));
	const GuideSolve::SolvedJoint& tipJoint = leaf.guides[1].joints[0];
	CHECK_CLOSE(tipJoint.jointOrient.x, 0.0, Tol);
	CHECK_CLOSE(tipJoint.jointOrient.y, 0.0, Tol);
	CHECK_CLOSE(tipJoint.jointOrient.z, 0.0, Tol);
	checkVec(axisRow(tipJoint.world, 0), axisRow(leaf.guides[0].joints[2].world, 0));

	// A guide under the point makes it a non-leaf: it takes the full frame of its pin.
	Guide nail = makePoint("nail_00_L_GDE", "Left", GuideKind::Point, Mat4());
	nail.parent = GuideParent{ "tip_00_L_GDE", 0 };
	const Solved inner = solveOk(makeSet({ finger, tip, nail }));
	const GuideSolve::SolvedJoint& innerTip = inner.guides[1].joints[0];
	const Mat4 expectedTip = VectorMath::multiply(rotation({ 0.0, 1.0, 0.0 }, 40.0), inner.guides[0].joints[2].world);
	for (int r = 0; r < 3; ++r)
	{
		checkVec(axisRow(innerTip.world, r), axisRow(expectedTip, r));
	}
	CHECK(bendOffZ(innerTip) > 1.0);
	// A marker under a joint doesn't make it a non-leaf: a marker is not a joint.
	Guide marker = makePoint("heel_00_L_GDE", "Left", GuideKind::Marker, Mat4());
	marker.parent = GuideParent{ "tip_00_L_GDE", 0 };
	const Solved withMarker = solveOk(makeSet({ finger, tip, marker }));
	CHECK_CLOSE(withMarker.guides[1].joints[0].jointOrient.y, 0.0, Tol);
}

// Rule 8: scale on a pin, a guide or the set root moves positions only. Joint output is orthonormal at unit scale, and a child
// guide's offsets scale with the guides above it.
CORE_TEST(guideSolveScaleMovesPositionsOnly)
{
	Guide base = makeChain("arm_00_L_GDE", "Left", false, { { 0.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 2.0, 0.0 } });
	Mat4 first = at({ 1.0, 0.0, 0.0 });
	for (int r = 0; r < 3; ++r)
	{
		for (int c = 0; c < 3; ++c)
		{
			first.m[r][c] *= 2.0;
		}
	}
	base.pins[0].matrix = toArray(first);
	Guide hand = makePoint("hand_00_L_GDE", "Left", GuideKind::Point, Mat4());
	hand.parent = GuideParent{ "arm_00_L_GDE", kEndJoint };
	hand.pins[0].matrix = toArray(at({ 1.0, 0.0, 0.0 }));
	GuideSet set = makeSet({ base, hand });
	set.scale = 3.0;

	const Solved solved = solveOk(set);
	const std::vector<GuideSolve::SolvedJoint>& joints = solved.guides[0].joints;
	// Pin 0 is at (3, 0, 0) with scale 6, and the pins under it follow that scale.
	checkVec(VectorMath::origin(joints[0].world), { 3.0, 0.0, 0.0 });
	checkVec(VectorMath::origin(joints[1].world), { 3.0, 6.0, 0.0 });
	checkVec(VectorMath::origin(joints[2].world), { 3.0, 12.0, 0.0 });
	for (const GuideSolve::SolvedJoint& joint : joints)
	{
		checkOrthonormal(joint.world);
	}
	// The hand's offset of 1 along the arm's end X is 6 once the arm's scale carries it.
	const GuideSolve::SolvedJoint& handJoint = solved.guides[1].joints[0];
	checkVec(VectorMath::origin(handJoint.world), VectorMath::add(VectorMath::origin(joints[2].world), VectorMath::scale(axisRow(joints[2].world, 0), 6.0)));
	checkOrthonormal(handJoint.world);
}

// Rule 10: a marker takes its pin's frame, and its offset from the joint it follows reproduces that frame.
CORE_TEST(guideSolveMarkerTakesItsPinsFrame)
{
	const std::vector<Vec3> points{ { 0.0, 0.0, 0.0 }, { 0.0, 4.0, 0.0 }, { 0.0, 8.0, 0.0 } };
	const Guide chain = makeChain("spine_00_M_GDE", "Center", false, points);
	const Mat4 frame = at({ 0.0, 1.0, 2.0 }, rotation({ 0.0, 0.0, 1.0 }, 25.0));
	Guide marker = makePoint("pivot_00_L_GDE", "Left", GuideKind::Marker, frame);
	marker.parent = GuideParent{ "spine_00_M_GDE", 1 };

	const Solved solved = solveOk(makeSet({ chain, marker }));
	const GuideSolve::SolvedMarker& solvedMarker = *solved.guides[1].marker;
	CHECK(solved.guides[1].joints.empty());
	CHECK(solvedMarker.joint.guide == 0 && solvedMarker.joint.joint == 1);
	const Mat4 joint = solved.guides[0].joints[1].world;
	checkMat(solvedMarker.world, VectorMath::multiply(frame, joint));
	checkMat(VectorMath::multiply(solvedMarker.offsetLocal, joint), solvedMarker.world);

	// On the Right a marker still takes its pin's frame as it is.
	Guide rightMarker = makePoint("pivot_00_R_GDE", "Right", GuideKind::Marker, at({ -3.0, 1.0, 2.0 }, rotation({ 0.0, 0.0, 1.0 }, 25.0)));
	rightMarker.parent = GuideParent{ "spine_00_M_GDE", 1 };
	const Solved right = solveOk(makeSet({ chain, rightMarker }));
	checkMat(right.guides[1].marker->world, VectorMath::multiply(at({ -3.0, 1.0, 2.0 }, rotation({ 0.0, 0.0, 1.0 }, 25.0)), joint));
}

// "End" and an index both name a parent joint, and a guide hangs from the joint's solved place.
CORE_TEST(guideSolveParentSocketsFollowTheParentGuide)
{
	const Guide arm = makeChain("arm_00_L_GDE", "Left", false, { { 0.0, 0.0, 0.0 }, { 5.0, 0.0, 0.0 }, { 10.0, 0.0, 0.0 } });
	Guide byIndex = makePoint("a_00_L_GDE", "Left", GuideKind::Point, Mat4());
	byIndex.parent = GuideParent{ "arm_00_L_GDE", 1 };
	Guide byEnd = makePoint("b_00_L_GDE", "Left", GuideKind::Point, Mat4());
	byEnd.parent = GuideParent{ "arm_00_L_GDE", kEndJoint };
	// The child is listed before its parent: the order of the set doesn't matter.
	const Solved solved = solveOk(makeSet({ byEnd, byIndex, arm }));
	checkVec(VectorMath::origin(solved.guides[0].joints[0].world), { 10.0, 0.0, 0.0 });
	checkVec(VectorMath::origin(solved.guides[1].joints[0].world), { 5.0, 0.0, 0.0 });
	CHECK(solved.guides[1].joints[0].parent.guide == 2 && solved.guides[1].joints[0].parent.joint == 1);
}

// A node that has its pins' world matrices from the scene gets the same joints solve() gives the guide, left and right.
CORE_TEST(guideSolveFromWorldsMatchesTheSetSolve)
{
	for (const char* side : { "Left", "Right" })
	{
		const Guide leg = makeLimb(std::string("leg_00_") + side[0] + "_GDE", side, true, GuideEndOrient::Plane, LimbPoints());
		const Solved solved = solveOk(makeSet({ leg }));

		const std::vector<Mat4> pinWorlds = pinWorldsOf(leg);
		ValidationReport report;
		const std::vector<char> hasChild(5, 0);
		const SolvedGuide fromWorlds = GuideSolve::solveGuideFromWorlds(leg, pinWorlds, nullptr, hasChild, report);

		CHECK(fromWorlds.joints.size() == solved.guides[0].joints.size());
		for (std::size_t j = 0; j < fromWorlds.joints.size(); ++j)
		{
			checkMat(fromWorlds.joints[j].world, solved.guides[0].joints[j].world);
			checkVec(fromWorlds.joints[j].jointOrient, solved.guides[0].joints[j].jointOrient);
		}
		CHECK(fromWorlds.joints[0].parent.guide == -1);
		CHECK(fromWorlds.joints[1].parent.joint == 0);
	}
}

// A marker needs its parent joint for its offset: the world matrix relative to it.
CORE_TEST(guideSolveFromWorldsGivesAMarkerItsOffset)
{
	const Guide heel = makePoint("heel_00_L_GDE", "Left", GuideKind::Marker, at({ 1.0, 2.0, 3.0 }));
	const Mat4 parent = at({ 1.0, 0.0, 0.0 });
	ValidationReport report;
	const SolvedGuide solved = GuideSolve::solveGuideFromWorlds(heel, { at({ 1.0, 2.0, 3.0 }) }, &parent, {}, report);
	CHECK(solved.marker.has_value());
	checkVec(VectorMath::origin(solved.marker->offsetLocal), { 0.0, 2.0, 3.0 });
}

// The planarity math, on any skeleton: zero for a Z-only bend, the X and Y parts otherwise. And the Euler read-back it rests on.
CORE_TEST(guidePlanarityReadsTheXAndYParts)
{
	const Mat4 zOnly = rotation({ 0.0, 0.0, 1.0 }, 35.0);
	CHECK_CLOSE(GuideSolve::planarity(zOnly).xDegrees, 0.0, Tol);
	CHECK_CLOSE(GuideSolve::planarity(zOnly).yDegrees, 0.0, Tol);

	// Rx * Ry * Rz with row vectors: the X turn first.
	const Mat4 turn = VectorMath::multiply(VectorMath::multiply(rotation({ 1.0, 0.0, 0.0 }, 20.0), rotation({ 0.0, 1.0, 0.0 }, 30.0)), rotation({ 0.0, 0.0, 1.0 }, 40.0));
	const VectorMath::Vec3 euler = VectorMath::eulerXyzDegrees(turn);
	CHECK_CLOSE(euler.x, 20.0, Tol);
	CHECK_CLOSE(euler.y, 30.0, Tol);
	CHECK_CLOSE(euler.z, 40.0, Tol);
	CHECK_CLOSE(GuideSolve::planarity(turn).xDegrees, 20.0, Tol);
	CHECK_CLOSE(GuideSolve::planarity(turn).yDegrees, 30.0, Tol);

	// A joint measured from its world matrices, as the skeleton command will.
	const Mat4 parent = at({ 1.0, 2.0, 3.0 }, rotation({ 0.0, 1.0, 0.0 }, 70.0));
	const Mat4 child = VectorMath::multiply(rotation({ 1.0, 0.0, 0.0 }, 12.0), parent);
	CHECK_CLOSE(GuideSolve::planarity(VectorMath::multiply(child, VectorMath::inverseAffine(parent))).xDegrees, 12.0, Tol);

	// At gimbal lock the whole turn is read as X, and it still rebuilds the matrix.
	const Mat4 locked = VectorMath::multiply(rotation({ 1.0, 0.0, 0.0 }, 25.0), rotation({ 0.0, 1.0, 0.0 }, 90.0));
	const VectorMath::Vec3 lockedAngles = VectorMath::eulerXyzDegrees(locked);
	CHECK_CLOSE(lockedAngles.y, 90.0, Tol);
	const Mat4 rebuilt = VectorMath::multiply(VectorMath::multiply(rotation({ 1.0, 0.0, 0.0 }, lockedAngles.x), rotation({ 0.0, 1.0, 0.0 }, lockedAngles.y)),
		rotation({ 0.0, 0.0, 1.0 }, lockedAngles.z));
	checkMat(rebuilt, locked);
}

// mirrorBehaviour is its own inverse and takes a proper frame to a proper frame.
CORE_TEST(guideMirrorBehaviourIsAnInvolution)
{
	const Mat4 frame = at({ 2.0, -3.0, 4.0 }, rotation(VectorMath::normalized({ 1.0, 2.0, 3.0 }, {}), 33.0));
	const Mat4 mirrored = GuideSolve::mirrorBehaviour(frame);
	checkVec(VectorMath::origin(mirrored), { -2.0, -3.0, 4.0 });
	checkOrthonormal(mirrored);
	checkMat(GuideSolve::mirrorBehaviour(mirrored), frame);
}

// A set that can't be solved is refused with every reason, and nothing is solved.
CORE_TEST(guideSolveRefusesAnInvalidSet)
{
	Guide a = makePoint("a_00_M_GDE", "Center", GuideKind::Point, Mat4());
	Guide b = makePoint("b_00_M_GDE", "Center", GuideKind::Point, Mat4());
	a.parent = GuideParent{ "b_00_M_GDE", 0 };
	b.parent = GuideParent{ "a_00_M_GDE", 0 };
	Guide lonelyMarker = makePoint("m_00_M_GDE", "Center", GuideKind::Marker, Mat4());
	Guide orphan = makePoint("c_00_M_GDE", "Center", GuideKind::Point, Mat4());
	orphan.parent = GuideParent{ "nobody", 0 };
	Guide badJoint = makePoint("d_00_M_GDE", "Center", GuideKind::Point, Mat4());
	badJoint.parent = GuideParent{ "c_00_M_GDE", 3 };

	std::vector<SolvedGuide> out;
	ValidationReport report;
	CHECK(!GuideSolve::solve(makeSet({ a, b, lonelyMarker, orphan, badJoint }), out, report));
	CHECK(anyContains(report.errors, "own ancestor"));
	CHECK(anyContains(report.errors, "needs a parent"));
	CHECK(anyContains(report.errors, "'nobody'"));
	CHECK(anyContains(report.errors, "no joint 3"));
	CHECK(out.empty());
}
