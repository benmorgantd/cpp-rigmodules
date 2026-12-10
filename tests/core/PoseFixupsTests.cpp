// core/PoseFixups: the combo product and the fixup vectors every reader of a pose set shares (design/rbf-and-remap.md).
//
// Hand-worked: a combo of A and B with weights 0.5 and 0.4 has weight 0.2. Three poses and two targets lay out as
// [target * 3 + pose], so target 1 of pose 2 is element 5.

#include "CoreTests.h"

#include "core/PoseFixups.h"

#include <string>
#include <vector>

namespace
{
	constexpr double kTolerance{ 1.0e-12 };

	Pose basePose(const std::string& name)
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Base;
		return pose;
	}

	Pose comboOf(const std::string& name, std::vector<std::string> parents)
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Combo;
		pose.parents = std::move(parents);
		return pose;
	}
}

CORE_TEST(poseFixupsComboWeightIsTheProductOfItsParents)
{
	PoseSet set;
	set.poses = { basePose("a"), basePose("b"), comboOf("ab", { "a", "b" }), basePose("c"), comboOf("abc", { "a", "b", "c" }) };
	PoseFixups::ComboTable table;
	std::string error;
	CHECK(PoseFixups::comboTable(set, table, error));
	CHECK(table.size() == 2);

	std::vector<double> weights{ 0.5, 0.4, 99.0, 0.5, 99.0 };
	PoseFixups::applyCombos(table, weights.data());
	CHECK_CLOSE(weights[2], 0.2, kTolerance);
	CHECK_CLOSE(weights[4], 0.1, kTolerance);
	// The base poses are left as they were.
	CHECK_CLOSE(weights[0], 0.5, kTolerance);
	CHECK_CLOSE(weights[3], 0.5, kTolerance);
}

CORE_TEST(poseFixupsComboTableRefusesAComboOfAMissingOrNonBasePose)
{
	PoseSet set;
	set.poses = { basePose("a"), comboOf("bad", { "a", "nowhere" }) };
	PoseFixups::ComboTable table;
	std::string error;
	CHECK(!PoseFixups::comboTable(set, table, error));
	CHECK(error.find("'nowhere'") != std::string::npos);
	CHECK(table.empty());

	set.poses = { basePose("a"), comboOf("ab", { "a", "a2" }), comboOf("again", { "a", "ab" }) };
	set.poses.insert(set.poses.begin() + 1, basePose("a2"));
	CHECK(!PoseFixups::comboTable(set, table, error));
	CHECK(error.find("'ab'") != std::string::npos);
}

CORE_TEST(poseFixupsAPoseSetWithNoCombosHasAnEmptyTable)
{
	PoseSet set;
	set.poses = { basePose("a"), basePose("b") };
	PoseFixups::ComboTable table;
	std::string error;
	CHECK(PoseFixups::comboTable(set, table, error));
	CHECK(table.empty());
	std::vector<double> weights{ 0.3, 0.7 };
	PoseFixups::applyCombos(table, weights.data());
	CHECK_CLOSE(weights[0], 0.3, kTolerance);
	CHECK_CLOSE(weights[1], 0.7, kTolerance);
}

CORE_TEST(poseFixupsVectorsAreLaidOutTargetThenPose)
{
	PoseSet set;
	Pose first = basePose("first");
	first.fixups["t_00_M_MOD.one"].translate = { 1.0, 0.0, 0.0 };
	Pose second = basePose("second");
	second.fixups["t_00_M_MOD.two"].translate = { 0.0, 2.0, 0.0 };
	set.poses = { first, second, basePose("third") };

	const std::vector<FixupBlend::Vector9> vectors = PoseFixups::fixupVectors(set, { "t_00_M_MOD.one", "t_00_M_MOD.two" });
	CHECK(vectors.size() == 6);
	CHECK_CLOSE(vectors[0][0], 1.0, kTolerance);   // target one, pose first: translate X
	CHECK_CLOSE(vectors[1][0], 0.0, kTolerance);   // target one, pose second: the identity
	CHECK_CLOSE(vectors[3 + 1][1], 2.0, kTolerance);   // target two, pose second: translate Y
	CHECK_CLOSE(vectors[3][1], 0.0, kTolerance);       // target two, pose first: the identity
}

CORE_TEST(poseFixupsAnyReaderBlendsWeightsIntoAFixup)
{
	// A reader with no locations at all: base poses with empty drivers, weights set by hand.
	PoseSet set;
	Pose raise = basePose("raise");
	raise.fixups["t_00_M_MOD.one"].translate = { 0.0, 4.0, 0.0 };
	Pose forward = basePose("forward");
	forward.fixups["t_00_M_MOD.one"].translate = { 0.0, 0.0, 2.0 };
	set.poses = { raise, forward, comboOf("both", { "raise", "forward" }) };
	set.poses[2].fixups["t_00_M_MOD.one"].translate = { 1.0, 0.0, 0.0 };
	std::string error;
	CHECK(set.validate(error));

	PoseFixups::ComboTable table;
	CHECK(PoseFixups::comboTable(set, table, error));
	std::vector<double> weights{ 0.5, 1.0, 0.0 };
	PoseFixups::applyCombos(table, weights.data());
	CHECK_CLOSE(weights[2], 0.5, kTolerance);

	const std::vector<FixupBlend::Vector9> vectors = PoseFixups::fixupVectors(set, { "t_00_M_MOD.one" });
	const FixupBlend::Vector9 blended = FixupBlend::blend(weights.data(), vectors.data(), set.poses.size());
	// 0.5 * (0, 4, 0) + 1.0 * (0, 0, 2) + 0.5 * (1, 0, 0)
	CHECK_CLOSE(blended[0], 0.5, kTolerance);
	CHECK_CLOSE(blended[1], 2.0, kTolerance);
	CHECK_CLOSE(blended[2], 2.0, kTolerance);
}
