// core/RibbonMath stretch: 1 spreads the bind joints with the ribbon's length, 0 keeps each at its rest arc length along the live curve, and
// in between blends the two.
//
// The ribbon is straight along +X with three controls at x = 0, 2 and 4 and five bind joints one unit apart, so at rest joint i is at x = i.

#include "CoreTests.h"

#include "core/RibbonMath.h"

#include <cmath>

namespace
{
	using VectorMath::makeFrame;

	constexpr int kBinds{ 5 };

	RibbonMath::Mat4 at(double x)
	{
		return makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { x, 0.0, 0.0 });
	}

	struct Strip
	{
		RibbonMath::Setup setup;
		RibbonMath::Input input;
		RibbonMath::Output output;

		Strip()
		{
			const RibbonMath::Mat4 rest[3] = { at(0.0), at(2.0), at(4.0) };
			RibbonMath::Mat4 binds[kBinds];
			for (int i = 0; i < kBinds; ++i)
			{
				binds[i] = at(i);
			}
			const char* pReason = "";
			CHECK(RibbonMath::buildSetup(rest, 3, binds, kBinds, nullptr, 0, setup, pReason));
			input.startOPM = rest[0];
			input.endOPM = rest[2];
		}

		void evaluate(double stretch, double volumePreserve = 0.0)
		{
			RibbonMath::Params params;
			params.stretch = stretch;
			params.volumePreserve = volumePreserve;
			RibbonMath::evaluate(setup, params, input, output);
		}

		double x(int i) const
		{
			return output.bindOPM[i].m[3][0];
		}

		double distance(int a, int b) const
		{
			double sum = 0.0;
			for (int c = 0; c < 3; ++c)
			{
				const double d = output.bindOPM[a].m[3][c] - output.bindOPM[b].m[3][c];
				sum += d * d;
			}
			return std::sqrt(sum);
		}
	};
}

CORE_TEST(the_rest_pose_is_the_same_at_every_stretch)
{
	for (const double stretch : { 0.0, 0.25, 0.5, 1.0 })
	{
		Strip strip;
		strip.evaluate(stretch);
		for (int i = 0; i < kBinds; ++i)
		{
			CHECK_CLOSE(strip.x(i), static_cast<double>(i), 1.0e-9);
		}
	}
}

CORE_TEST(a_stretch_of_one_spreads_the_joints_with_the_pull)
{
	Strip strip;
	strip.input.endOPM = at(8.0);
	strip.evaluate(1.0);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), 2.0 * i, 1.0e-6);
	}
}

CORE_TEST(a_stretch_of_zero_keeps_the_joints_at_their_rest_spacing_under_a_pull)
{
	Strip strip;
	strip.input.endOPM = at(8.0);
	strip.evaluate(0.0);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), static_cast<double>(i), 1.0e-6);
	}
}

CORE_TEST(a_stretch_between_blends_the_two_spacings)
{
	Strip strip;
	strip.input.endOPM = at(8.0);
	strip.evaluate(0.5);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), 1.5 * i, 1.0e-6);
	}
}

CORE_TEST(a_stretch_of_zero_runs_the_joints_a_short_curve_cannot_hold_on_past_its_end)
{
	Strip strip;
	strip.input.endOPM = at(2.0);
	strip.evaluate(0.0);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), static_cast<double>(i), 1.0e-6);
	}
	strip.evaluate(1.0);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), 0.5 * i, 1.0e-6);
	}
}

CORE_TEST(the_joints_keep_their_order_at_every_stretch_in_a_pull_and_a_squash)
{
	for (const double end : { 8.0, 2.0 })
	{
		for (double stretch = 0.0; stretch <= 1.0; stretch += 0.125)
		{
			Strip strip;
			strip.input.endOPM = at(end);
			strip.evaluate(stretch);
			for (int i = 0; i + 1 < kBinds; ++i)
			{
				CHECK(strip.x(i + 1) > strip.x(i));
			}
		}
	}
}

CORE_TEST(a_stretch_of_zero_keeps_the_spacing_along_a_bend)
{
	// The end moves to (3, 3) and turns a quarter turn, so the curve bends and is longer than at rest: no joint overshoots.
	Strip strip;
	strip.input.endOPM = makeFrame({ 0.0, 1.0, 0.0 }, { -1.0, 0.0, 0.0 }, { 0.0, 0.0, 1.0 }, { 3.0, 3.0, 0.0 });
	strip.evaluate(0.0);
	double along = 0.0;
	for (int i = 0; i + 1 < kBinds; ++i)
	{
		// A chord is a little shorter than the arc it spans, never longer.
		CHECK(strip.distance(i, i + 1) <= 1.0 + 1.0e-6);
		CHECK(strip.distance(i, i + 1) > 0.9);
		along += strip.distance(i, i + 1);
	}
	CHECK(along > 3.9);
}

CORE_TEST(a_setup_with_no_rest_arc_ignores_the_stretch_instead_of_collapsing_the_joints)
{
	// A ribbon saved before bindRestArc existed reads it as all zeros.
	Strip strip;
	for (double& arc : strip.setup.bindRestArc)
	{
		arc = 0.0;
	}
	strip.input.endOPM = at(8.0);
	strip.evaluate(0.0);
	for (int i = 0; i < kBinds; ++i)
	{
		CHECK_CLOSE(strip.x(i), 2.0 * i, 1.0e-6);
	}
	CHECK_CLOSE(strip.output.endJointShift.x, 0.0, 1.0e-9);
}

CORE_TEST(the_end_joint_shift_is_zero_at_rest_and_at_a_stretch_of_one)
{
	for (const double end : { 4.0, 8.0, 2.0 })
	{
		Strip strip;
		strip.input.endOPM = at(end);
		strip.evaluate(1.0);
		CHECK_CLOSE(strip.output.endJointShift.x, 0.0, 1.0e-9);
		CHECK_CLOSE(strip.output.startJointShift.x, 0.0, 1.0e-9);
	}
	Strip rest;
	rest.evaluate(0.0);
	CHECK_CLOSE(rest.output.endJointShift.x, 0.0, 1.0e-6);
	CHECK_CLOSE(rest.output.startJointShift.x, 0.0, 1.0e-6);
}

CORE_TEST(the_end_joint_shift_puts_the_end_socket_on_the_last_joint_in_a_pull_and_a_squash)
{
	for (const double end : { 8.0, 2.0 })
	{
		for (const double stretch : { 0.0, 0.5 })
		{
			Strip strip;
			strip.input.endOPM = at(end);
			strip.evaluate(stretch);
			// The end control is at `end`, so control plus shift is where the last joint sits. The first joint stays on the start.
			CHECK_CLOSE(end + strip.output.endJointShift.x, strip.x(kBinds - 1), 1.0e-6);
			CHECK_CLOSE(strip.output.startJointShift.x, 0.0, 1.0e-6);
		}
	}
}

CORE_TEST(evaluateEnds_gives_the_same_end_joint_shift_as_evaluate)
{
	Strip strip;
	strip.input.endOPM = at(8.0);
	strip.evaluate(0.25);
	RibbonMath::Params params;
	params.stretch = 0.25;
	RibbonMath::Output ends;
	RibbonMath::evaluateEnds(strip.setup, params, strip.input, ends);
	CHECK_CLOSE(ends.endJointShift.x, strip.output.endJointShift.x, 1.0e-9);
	CHECK_CLOSE(ends.startJointShift.x, strip.output.startJointShift.x, 1.0e-9);
}

CORE_TEST(a_stretch_of_zero_does_not_squash_the_cross_section_that_a_pull_would)
{
	Strip pulled;
	pulled.input.endOPM = at(8.0);
	pulled.evaluate(1.0, 1.0);
	const double squashed = std::sqrt(pulled.output.bindOPM[2].m[1][0] * pulled.output.bindOPM[2].m[1][0] + pulled.output.bindOPM[2].m[1][1] * pulled.output.bindOPM[2].m[1][1]
		+ pulled.output.bindOPM[2].m[1][2] * pulled.output.bindOPM[2].m[1][2]);
	CHECK_CLOSE(squashed, std::pow(2.0, -0.5), 1.0e-6);

	Strip kept;
	kept.input.endOPM = at(8.0);
	kept.evaluate(0.0, 1.0);
	CHECK_CLOSE(kept.output.bindOPM[2].m[1][1], 1.0, 1.0e-6);
}
