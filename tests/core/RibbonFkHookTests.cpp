// core/RibbonMath fk hook: a control of the fk chain may take an offset parent matrix of its own (a driver on it) in place of the one the
// chain would compose, and a later control composes on it.
//
// The neck is straight along +X with ik controls and fk controls at x = 0, 2 and 4, and a bind joint at each end.

#include "CoreTests.h"

#include "core/RibbonMath.h"

#include <cmath>
#include <vector>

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

	// Gives control `target` the matrix `replacement` and keeps a record of what it was asked.
	struct RecordingHook : RibbonMath::FkParentHook
	{
		int target{ -1 };
		RibbonMath::Mat4 replacement;
		std::vector<int> asked;
		std::vector<int> solvedOrder;

		RibbonMath::Mat4 fkOPM(int k, const RibbonMath::Mat4&, const RibbonMath::Mat4& natural) override
		{
			asked.push_back(k);
			return k == target ? replacement : natural;
		}

		void solved(int k, const RibbonMath::Mat4&, const RibbonMath::Mat4&) override
		{
			solvedOrder.push_back(k);
		}
	};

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
	};
}

CORE_TEST(a_hook_that_keeps_the_natural_matrix_changes_nothing)
{
	Neck plain;
	plain.evaluate();
	Neck hooked;
	RecordingHook hook;
	hooked.input.pFkHook = &hook;
	hooked.evaluate();
	for (int k = 0; k < 3; ++k)
	{
		for (int row = 0; row < 4; ++row)
		{
			for (int column = 0; column < 4; ++column)
			{
				CHECK_CLOSE(hooked.output.fkWorld[k].m[row][column], plain.output.fkWorld[k].m[row][column], kTolerance);
			}
		}
	}
	CHECK_CLOSE(hooked.output.controlOPM[1].m[3][1], plain.output.controlOPM[1].m[3][1], kTolerance);
}

CORE_TEST(the_hook_is_asked_for_every_fk_control_after_the_first_and_told_each_world_in_order)
{
	Neck neck;
	RecordingHook hook;
	neck.input.pFkHook = &hook;
	neck.evaluate();
	CHECK(hook.asked == (std::vector<int>{ 1, 2 }));
	CHECK(hook.solvedOrder == (std::vector<int>{ 0, 1, 2 }));
}

CORE_TEST(a_control_takes_the_matrix_the_hook_gives_it)
{
	Neck neck;
	RecordingHook hook;
	hook.target = 1;
	hook.replacement = lift(1.0);
	hook.replacement.m[3][0] = 2.0;   // its own rest position, lifted
	neck.input.pFkHook = &hook;
	neck.evaluate();
	CHECK_CLOSE(neck.output.fkWorld[1].m[3][1], 1.0, kTolerance);
	CHECK_CLOSE(neck.output.fkWorld[0].m[3][1], 0.0, kTolerance);
}

CORE_TEST(a_later_control_composes_on_the_one_the_hook_moved)
{
	Neck neck;
	RecordingHook hook;
	hook.target = 1;
	hook.replacement = lift(1.0);
	hook.replacement.m[3][0] = 2.0;
	neck.input.pFkHook = &hook;
	neck.evaluate();
	CHECK_CLOSE(neck.output.fkWorld[2].m[3][1], 1.0, kTolerance);
}
