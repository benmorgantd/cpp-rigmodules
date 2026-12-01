// core/RibbonMath end follow: the twist of a follow matrix (the head) about the end control's X joins the end's twist, which ramps
// down an fkStyle ribbon.
//
// Every expected number is worked by hand. The neck is straight along +X with controls at x = 0, 2 and 4 and an fk chain at the
// same places, so the middle control is at u = 0.5. A twist T of the end gives the middle control T * 0.5 about X. The follow sits
// 1 past the end, at x = 5.

#include "CoreTests.h"

#include "core/RibbonMath.h"

namespace
{
	constexpr double kTolerance{ 1.0e-9 };
	constexpr double kTwist{ 0.6 };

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

	struct Neck
	{
		RibbonMath::Setup setup;
		RibbonMath::Input input;

		Neck()
		{
			const RibbonMath::Mat4 rest[3] = { at(0.0), at(2.0), at(4.0) };
			// The setup needs two bind joints at least: one at each end.
			const RibbonMath::Mat4 binds[2] = { at(0.0), at(4.0) };
			const char* pReason = "";
			CHECK(RibbonMath::buildSetup(rest, 3, binds, 2, rest, 3, setup, pReason));
			input.startOPM = rest[0];
			input.endOPM = rest[2];
			input.followRestWorld = at(5.0);
			input.followWorld = at(5.0);
		}

		// The middle control's twist about X.
		double middleTwist()
		{
			RibbonMath::Output output;
			RibbonMath::evaluate(setup, RibbonMath::Params{}, input, output);
			return RibbonMath::extractTwist(output.controlWorld[1]);
		}
	};
}

CORE_TEST(the_test_rotation_about_x_reads_back_as_its_angle)
{
	CHECK_CLOSE(RibbonMath::extractTwist(twistAboutX(kTwist)), kTwist, kTolerance);
}

CORE_TEST(a_follow_at_its_rest_adds_no_twist)
{
	Neck neck;
	neck.input.hasFollow = true;
	CHECK_CLOSE(neck.middleTwist(), 0.0, kTolerance);
}

CORE_TEST(a_follow_that_is_off_changes_nothing_wherever_it_is)
{
	Neck neck;
	neck.input.followWorld = RibbonMath::multiply(twistAboutX(kTwist), at(5.0));
	CHECK_CLOSE(neck.middleTwist(), 0.0, kTolerance);
}

CORE_TEST(a_follow_twisted_about_the_end_axis_twists_the_middle_by_half)
{
	Neck neck;
	neck.input.hasFollow = true;
	neck.input.followWorld = RibbonMath::multiply(twistAboutX(kTwist), at(5.0));
	CHECK_CLOSE(neck.middleTwist(), kTwist * 0.5, kTolerance);
}

CORE_TEST(a_follow_that_rides_a_twisted_end_does_not_count_the_end_twist_again)
{
	// The end's own twist is in its local. The follow rides the end world, so it carries that twist: only the end's own counts.
	Neck neck;
	neck.input.local[2] = twistAboutX(kTwist);
	const double endOnly = neck.middleTwist();
	neck.input.hasFollow = true;
	neck.input.followWorld = RibbonMath::multiply(RibbonMath::multiply(at(1.0), twistAboutX(kTwist)), at(4.0));
	CHECK_CLOSE(neck.middleTwist(), endOnly, kTolerance);
	CHECK_CLOSE(endOnly, kTwist * 0.5, kTolerance);
}

CORE_TEST(a_follow_twist_adds_to_the_end_controls_own_twist)
{
	Neck neck;
	neck.input.local[2] = twistAboutX(kTwist);
	neck.input.hasFollow = true;
	neck.input.followWorld = RibbonMath::multiply(RibbonMath::multiply(at(1.0), twistAboutX(kTwist * 2.0)), at(4.0));
	// The end has kTwist, the follow adds the other kTwist: 2 * kTwist at the end, half of it at the middle.
	CHECK_CLOSE(neck.middleTwist(), kTwist, kTolerance);
}
