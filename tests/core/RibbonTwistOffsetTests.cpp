// core/RibbonMath startTwist and endTwist: additive offsets. The twist at each end is the end control's own twist (plus the end's
// parent motion or the ik start's motion) with the offset added, and every bind joint takes the straight line from the start's total to
// the end's total at its parameter. Nothing is picked or wrapped on the way, so an offset of a full turn changes the middle.
//
// Every expected number is worked by hand. The ribbon is straight along +X with controls at x = 0, 2 and 4 and five bind joints at
// x = 0, 1, 2, 3 and 4, so the bind joints sit at u = 0, 0.25, 0.5, 0.75 and 1. A bind joint's twist reads back as the angle of its
// matrix about X, wrapped to [-pi, pi] by the swing-twist split, so the expected line is wrapped the same way.

#include "CoreTests.h"

#include "core/RibbonMath.h"

namespace
{
	constexpr double kTolerance{ 1.0e-9 };
	constexpr int kBinds{ 5 };

	using VectorMath::makeFrame;

	RibbonMath::Mat4 at(double x)
	{
		return makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { x, 0.0, 0.0 });
	}

	// A rotation about X by `angle`, no translation (row vectors: Y turns toward +Z).
	RibbonMath::Mat4 twistAboutX(double angle)
	{
		const double c = std::cos(angle);
		const double s = std::sin(angle);
		return makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, c, s }, { 0.0, -s, c }, { 0.0, 0.0, 0.0 });
	}

	struct Ribbon
	{
		RibbonMath::Setup setup;
		RibbonMath::Params params;
		RibbonMath::Input input;
		RibbonMath::Output output;

		// With an fk chain at the same places (what an fkStyle ribbon, and so an ik start, needs) or without one.
		explicit Ribbon(bool withFk)
		{
			const RibbonMath::Mat4 rest[3] = { at(0.0), at(2.0), at(4.0) };
			RibbonMath::Mat4 binds[kBinds];
			for (int i = 0; i < kBinds; ++i)
			{
				binds[i] = at(static_cast<double>(i));
			}
			const char* pReason = "";
			CHECK(RibbonMath::buildSetup(rest, 3, binds, kBinds, withFk ? rest : nullptr, withFk ? 3 : 0, setup, pReason));
			input.startOPM = rest[0];
			input.endOPM = rest[2];
		}

		void evaluate()
		{
			RibbonMath::evaluate(setup, params, input, output);
		}

		// The twist of bind joint i about X, measured against its rest (the identity here).
		double bindTwist(int i) const
		{
			return RibbonMath::extractTwist(output.bindOPM[i]);
		}

		// Every bind joint on the line from `start` to `end`, wrapped the way the read-back wraps.
		void checkLine(double start, double end) const
		{
			for (int i = 0; i < kBinds; ++i)
			{
				const double u = static_cast<double>(i) / (kBinds - 1);
				CHECK_CLOSE(bindTwist(i), RibbonMath::wrapAngle(start + (end - start) * u), kTolerance);
			}
		}
	};
}

CORE_TEST(no_offsets_and_no_roll_leave_every_bind_joint_untwisted)
{
	Ribbon ribbon(false);
	ribbon.evaluate();
	ribbon.checkLine(0.0, 0.0);
}

CORE_TEST(the_offsets_are_the_twist_at_each_end_and_run_straight_between_them)
{
	// 0.3 at the start and 0.9 at the end: 0.3, 0.45, 0.6, 0.75, 0.9 down the five joints.
	Ribbon ribbon(false);
	ribbon.params.startTwist = 0.3;
	ribbon.params.endTwist = 0.9;
	ribbon.evaluate();
	ribbon.checkLine(0.3, 0.9);
	CHECK_CLOSE(ribbon.bindTwist(0), 0.3, kTolerance);
	CHECK_CLOSE(ribbon.bindTwist(2), 0.6, kTolerance);
	CHECK_CLOSE(ribbon.bindTwist(4), 0.9, kTolerance);
}

CORE_TEST(an_end_offset_alone_blends_from_zero_at_the_start)
{
	Ribbon ribbon(false);
	ribbon.params.endTwist = 0.8;
	ribbon.evaluate();
	ribbon.checkLine(0.0, 0.8);
	CHECK_CLOSE(ribbon.bindTwist(1), 0.2, kTolerance);
}

CORE_TEST(an_offset_of_a_full_turn_leaves_the_end_and_turns_the_middle)
{
	// The end offset 0.9 + 2 pi reads as 0.9 at the end, but the line from 0.3 passes 0.3 + (0.6 + 2 pi) / 2 = 0.6 + pi at the middle,
	// which wraps to 0.6 - pi, where an end offset of 0.9 gives 0.6.
	const double fullTurn = 2.0 * 3.14159265358979323846;
	Ribbon ribbon(false);
	ribbon.params.startTwist = 0.3;
	ribbon.params.endTwist = 0.9 + fullTurn;
	ribbon.evaluate();
	ribbon.checkLine(0.3, 0.9 + fullTurn);
	CHECK_CLOSE(ribbon.bindTwist(4), 0.9, kTolerance);
	CHECK_CLOSE(ribbon.bindTwist(2), 0.6 - 3.14159265358979323846, kTolerance);
}

CORE_TEST(the_end_controls_own_roll_and_the_offset_add)
{
	// The end control rolled 0.5 with endTwist 0.4 is 0.9 at the end, and startTwist 0.1 is the start's total: 0.1 + 0.8 u.
	Ribbon ribbon(false);
	ribbon.input.local[2] = twistAboutX(0.5);
	ribbon.params.startTwist = 0.1;
	ribbon.params.endTwist = 0.4;
	ribbon.evaluate();
	ribbon.checkLine(0.1, 0.9);
}

CORE_TEST(the_start_controls_own_roll_and_the_offset_add)
{
	// The start rolled 0.2 with startTwist 0.3 is 0.5 at the start, the end holds endTwist 0.1: 0.5 - 0.4 u.
	Ribbon ribbon(false);
	ribbon.input.local[0] = twistAboutX(0.2);
	ribbon.params.startTwist = 0.3;
	ribbon.params.endTwist = 0.1;
	ribbon.evaluate();
	ribbon.checkLine(0.5, 0.1);
}

CORE_TEST(an_interior_controls_roll_adds_to_the_offsets_line_at_its_own_parameter)
{
	// The middle control rolled 0.2 on top of the line from 0.3 to 0.9 (0.6 at u = 0.5) is 0.8 at x = 2, and the joints between it and
	// each end ease along the straight lines to it: 0.3, 0.55, 0.8, 0.85, 0.9.
	Ribbon ribbon(false);
	ribbon.input.local[1] = twistAboutX(0.2);
	ribbon.params.startTwist = 0.3;
	ribbon.params.endTwist = 0.9;
	ribbon.evaluate();
	const double expected[kBinds]{ 0.3, 0.55, 0.8, 0.85, 0.9 };
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(ribbon.bindTwist(i), expected[i], kTolerance);
	}
}

CORE_TEST(an_ik_start_motions_twist_and_the_offsets_add_at_the_start)
{
	// The ik start turns the first control 0.4 about X. With startTwist 0.2 the start's total is 0.6, and endTwist 0.3 is the end's:
	// 0.6 - 0.3 u.
	Ribbon ribbon(true);
	ribbon.input.hasIkStart = true;
	ribbon.input.ikStartMotion = twistAboutX(0.4);
	ribbon.params.startTwist = 0.2;
	ribbon.params.endTwist = 0.3;
	ribbon.evaluate();
	ribbon.checkLine(0.6, 0.3);
}
