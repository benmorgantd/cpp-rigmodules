// core/PoseSolverConfig: the names, ids and files a template's pose solver is built from (design/rbf-and-remap.md).
//
// Worked by hand: "armTwist_00_L_MOD.start" is the module "armTwist" (index 00, side L) and its plug "start", so its fixup is
// "armTwistStartFixup_00_L_CON"; a plug "index_0" joins as "Index0".

#include "CoreTests.h"

#include "core/PoseSolverConfig.h"

#include <string>
#include <vector>

namespace
{
	Pose makePose(const std::string& name, const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds)
	{
		Pose pose;
		pose.name = name;
		for (const std::string& id : driverIds)
		{
			pose.drivers[id] = DriverValue();
		}
		for (const std::string& id : targetIds)
		{
			pose.fixups[id] = FixupBlend::Trs();
		}
		return pose;
	}
}

CORE_TEST(poseSolverConfigFixupNameJoinsThePlugOntoTheBase)
{
	std::string name;
	CHECK(PoseSolverConfig::fixupName("armTwist_00_L_MOD.start", name));
	CHECK(name == "armTwistStartFixup_00_L_CON");
	CHECK(PoseSolverConfig::fixupName("arm_01_R_MOD.index_0", name));
	CHECK(name == "armIndex0Fixup_01_R_CON");
}

CORE_TEST(poseSolverConfigFixupNameRefusesAnIdOutsideTheConvention)
{
	std::string name;
	CHECK(!PoseSolverConfig::fixupName("armTwist", name));
	CHECK(!PoseSolverConfig::fixupName("notAModule.start", name));
}

CORE_TEST(poseSolverConfigReconcileDropsIdsTheSolverLacksAndReportsThem)
{
	PoseSet poses;
	poses.poses.push_back(makePose("raised", { "a_00_M_MOD.end", "gone_00_M_MOD.end" }, { "b_00_M_MOD.start", "lost_00_M_MOD.start" }));
	std::vector<std::string> warnings;
	const bool mismatch = PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }, warnings);

	CHECK(!mismatch);   // no hash in the file, so no mismatch
	CHECK(warnings.size() == 2);
	CHECK(poses.poses[0].drivers.size() == 1);
	CHECK(poses.poses[0].fixups.size() == 1);
	CHECK(poses.idHash == PoseSet::idListHash({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }));
}

CORE_TEST(poseSolverConfigReconcileReportsADifferentIdHash)
{
	PoseSet poses;
	poses.idHash = PoseSet::idListHash({ "old_00_M_MOD.end" }, { "old_00_M_MOD.start" });
	std::vector<std::string> warnings;
	CHECK(PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }, warnings));
	CHECK(poses.idHash == PoseSet::idListHash({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }));

	std::vector<std::string> again;
	CHECK(!PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }, again));
}

CORE_TEST(poseSolverConfigReconcileComparesTheSeparateHashes)
{
	PoseSet poses;
	poses.stampIds({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" });
	std::vector<std::string> warnings;
	CHECK(!PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }, warnings));
	// Other drivers, same targets: a mismatch. Same drivers, other targets: a mismatch.
	CHECK(PoseSolverConfig::reconcileIds(poses, { "other_00_M_MOD.end" }, { "b_00_M_MOD.start" }, warnings));
	poses.stampIds({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" });
	CHECK(PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "other_00_M_MOD.start" }, warnings));
}

CORE_TEST(poseSolverConfigReconcileForAReaderWithNoDriversComparesTheTargetsOnly)
{
	PoseSet poses;
	poses.stampIds({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" });   // written by an RBF solver
	std::vector<std::string> warnings;
	CHECK(!PoseSolverConfig::reconcileIds(poses, {}, { "b_00_M_MOD.start" }, warnings));
	CHECK(poses.driverHash.empty());
	CHECK(poses.targetHash == PoseSet::singleListHash({ "b_00_M_MOD.start" }));

	CHECK(PoseSolverConfig::reconcileIds(poses, {}, { "other_00_M_MOD.start" }, warnings));
}

CORE_TEST(poseSolverConfigReconcileReadsAFileWithOnlyTheCombinedHash)
{
	PoseSet poses;
	poses.idHash = PoseSet::idListHash({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" });
	std::vector<std::string> warnings;
	CHECK(!PoseSolverConfig::reconcileIds(poses, { "a_00_M_MOD.end" }, { "b_00_M_MOD.start" }, warnings));
	CHECK(!poses.targetHash.empty());   // restamped with the separate ones

	PoseSet old;
	old.idHash = PoseSet::idListHash({ "a_00_M_MOD.end" }, { "b_00_M_MOD.start" });
	CHECK(!PoseSolverConfig::reconcileIds(old, {}, { "anything_00_M_MOD.start" }, warnings));   // nothing to compare for no drivers
}

CORE_TEST(poseSolverConfigResolvePoseFileReadsFromTheAssetFolder)
{
	CHECK(PoseSolverConfig::resolvePoseFile("C:/assets/hero/rigs/body/template.json", "poses/shoulder.rigposes.json")
		== "C:/assets/hero/poses/shoulder.rigposes.json");
	CHECK(PoseSolverConfig::resolvePoseFile("C:/assets/hero/rigs/body/template.json", "C:/elsewhere/s.rigposes.json")
		== "C:/elsewhere/s.rigposes.json");
}

CORE_TEST(poseSolverConfigMakeSettingsMapsTheEnumIndexes)
{
	const RbfSolve::Settings settings = PoseSolverConfig::makeSettings(1, 2, 0, 0.5, 3.0);
	CHECK(static_cast<int>(settings.mode) == 1);
	CHECK(static_cast<int>(settings.kernel) == 2);
	CHECK(static_cast<int>(settings.metric) == 0);
	CHECK_CLOSE(settings.radius, 0.5, 1.0e-12);
	CHECK_CLOSE(settings.translationScale, 3.0, 1.0e-12);
}

CORE_TEST(poseSolverConfigPairedIdMapperPairsByPositionAndKeepsOtherIds)
{
	const auto mapper = PoseSolverConfig::pairedIdMapper({ "shoulder_00_L_CTRL.rotateX", "arm_00_L_MOD.hand" }, { "shoulder_00_R_CTRL.rotateX", "arm_00_R_MOD.hand" },
		{ "armTwist_00_L_MOD.start" }, { "armTwist_00_R_MOD.start" });
	CHECK(mapper("shoulder_00_L_CTRL.rotateX") == "shoulder_00_R_CTRL.rotateX");
	CHECK(mapper("arm_00_L_MOD.hand") == "arm_00_R_MOD.hand");
	CHECK(mapper("armTwist_00_L_MOD.start") == "armTwist_00_R_MOD.start");
	CHECK(mapper("spine_00_M_MOD.end") == "spine_00_M_MOD.end");   // no pair: itself
}

CORE_TEST(poseSolverConfigPairedIdMapperStopsAtTheShorterList)
{
	const auto mapper = PoseSolverConfig::pairedIdMapper({ "a.x", "b.x" }, { "c.x" }, {}, {});
	CHECK(mapper("a.x") == "c.x");
	CHECK(mapper("b.x") == "b.x");
}
