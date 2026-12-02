// core/RibbonMath ikStart: the first ik control of an fkStyle ribbon takes a motion of its own, so the ribbon bends near its start while
// the fk chain and the other ik controls stay where the start put them.
//
// The neck is straight along +X with ik controls and fk controls at x = 0, 2 and 4, and a bind joint at each end. The motion given is a
// plain lift of 1 along +Y.

#include "CoreTests.h"

#include "core/RibbonMath.h"

#include <cmath>

namespace
{
	constexpr double kTolerance{ 1.0e-9 };

	using VectorMath::makeFrame;

	RibbonMath::Mat4 at(double x)
	{
		return makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { x, 0.0, 0.0 });
	}

	RibbonMath::Mat4 lift(double y)
	{
		return makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { 0.0, y, 0.0 });
	}

	struct Neck
	{
		RibbonMath::Setup setup;
		RibbonMath::Input input;
		RibbonMath::Output output;

		Neck()
		{
			const RibbonMath::Mat4 rest[3] = { at(0.0), at(2.0), at(4.0) };
			const RibbonMath::Mat4 binds[2] = { at(0.0), at(4.0) };
			const char* pReason = "";
			CHECK(RibbonMath::buildSetup(rest, 3, binds, 2, rest, 3, setup, pReason));
			input.startOPM = rest[0];
			input.endOPM = rest[2];
		}

		void evaluate()
		{
			RibbonMath::evaluate(setup, RibbonMath::Params{}, input, output);
		}

		double height(const RibbonMath::Mat4& matrix) const
		{
			return matrix.m[3][1];
		}
	};
}

CORE_TEST(an_ik_start_that_is_off_changes_nothing_whatever_it_holds)
{
	Neck off;
	off.evaluate();
	Neck held;
	held.input.ikStartMotion = lift(1.0);
	held.evaluate();
	CHECK_CLOSE(held.height(held.output.controlOPM[0]), off.height(off.output.controlOPM[0]), kTolerance);
	CHECK_CLOSE(held.height(held.output.bindOPM[0]), off.height(off.output.bindOPM[0]), kTolerance);
}

CORE_TEST(an_ik_start_with_no_motion_changes_nothing)
{
	Neck off;
	off.evaluate();
	Neck still;
	still.input.hasIkStart = true;
	still.input.ikStartMotion = lift(0.0);
	still.evaluate();
	CHECK_CLOSE(still.height(still.output.controlOPM[0]), off.height(off.output.controlOPM[0]), kTolerance);
	CHECK_CLOSE(still.height(still.output.bindOPM[0]), off.height(off.output.bindOPM[0]), kTolerance);
}

CORE_TEST(an_ik_start_motion_lifts_the_first_ik_control_by_the_motion)
{
	Neck neck;
	neck.input.hasIkStart = true;
	neck.input.ikStartMotion = lift(1.0);
	neck.evaluate();
	CHECK_CLOSE(neck.height(neck.output.controlWorld[0]), 1.0, kTolerance);
}

CORE_TEST(an_ik_start_motion_leaves_the_fk_chain_and_the_other_ik_controls_alone)
{
	Neck neck;
	neck.input.hasIkStart = true;
	neck.input.ikStartMotion = lift(1.0);
	neck.evaluate();
	for (int k = 0; k < 3; ++k)
	{
		CHECK_CLOSE(neck.height(neck.output.fkWorld[k]), 0.0, kTolerance);
	}
	CHECK_CLOSE(neck.height(neck.output.controlWorld[1]), 0.0, kTolerance);
	CHECK_CLOSE(neck.height(neck.output.controlWorld[2]), 0.0, kTolerance);
}

CORE_TEST(an_ik_start_motion_bends_the_ribbon_at_its_start_and_not_at_its_end)
{
	Neck neck;
	neck.input.hasIkStart = true;
	neck.input.ikStartMotion = lift(1.0);
	neck.evaluate();
	// The first bind joint sits at the first ik control, so it lifts with it. The last sits at the last ik control and stays.
	CHECK_CLOSE(neck.height(neck.output.bindOPM[0]), 1.0, 1.0e-6);
	CHECK_CLOSE(neck.height(neck.output.bindOPM[1]), 0.0, 1.0e-6);
}

CORE_TEST(an_ik_start_motion_that_rolls_about_the_ribbon_twists_the_bind_joints_with_the_first_ik_control)
{
	// A roll about the ribbon's axis turns the first ik control's offset parent matrix, not its local matrix, so the twist has to be
	// taken from the motion itself. The first bind joint sits at the first control and turns with it, the last one stays.
	const double angle = 0.6;
	const double c = std::cos(angle);
	const double s = std::sin(angle);
	Neck neck;
	neck.input.hasIkStart = true;
	neck.input.ikStartMotion = makeFrame({ 1.0, 0.0, 0.0 }, { 0.0, c, s }, { 0.0, -s, c }, { 0.0, 0.0, 0.0 });
	neck.evaluate();
	const RibbonMath::Mat4& control = neck.output.controlWorld[0];
	CHECK_CLOSE(control.m[1][1], c, kTolerance);
	CHECK_CLOSE(control.m[1][2], s, kTolerance);
	CHECK_CLOSE(neck.output.bindOPM[0].m[1][1], control.m[1][1], 1.0e-6);
	CHECK_CLOSE(neck.output.bindOPM[0].m[1][2], control.m[1][2], 1.0e-6);
	CHECK_CLOSE(neck.output.bindOPM[1].m[1][1], 1.0, 1.0e-6);
	CHECK_CLOSE(neck.output.bindOPM[1].m[1][2], 0.0, 1.0e-6);
}

CORE_TEST(the_ends_evaluation_gives_the_first_ik_control_the_same_motion)
{
	Neck full;
	full.input.hasIkStart = true;
	full.input.ikStartMotion = lift(1.0);
	full.evaluate();
	Neck ends;
	ends.input = full.input;
	RibbonMath::evaluateEnds(ends.setup, RibbonMath::Params{}, ends.input, ends.output);
	CHECK_CLOSE(ends.height(ends.output.controlOPM[0]), full.height(full.output.controlOPM[0]), kTolerance);
	CHECK_CLOSE(ends.height(ends.output.controlOPM[2]), full.height(full.output.controlOPM[2]), kTolerance);
}
