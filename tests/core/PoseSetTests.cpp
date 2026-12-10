// core/PoseSet: the pose file, version 1 (design/rbf-and-remap.md): the round trip, every strict error, the duplicate-key check
// and the mirror reflection.
//
// A reflection across X negates a translation's X and the Y and Z of an XYZ Euler rotation (a turn about X survives it, a turn
// about Y or Z reverses), so translate (1, 2, 3) rotate (10, 20, 30) becomes translate (-1, 2, 3) rotate (10, -20, -30).

#include "CoreTests.h"

#include "core/PoseSet.h"

#include <map>
#include <string>

namespace
{
	constexpr double kTolerance{ 1.0e-12 };

	const char* const kValid = R"({
		"version": 1,
		"poses": [
			{ "name": "raise90",
			  "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 0, 90] } },
			  "controlPose": { "armFk_00_L_CTRL": { "rotateZ": 90 } },
			  "fixups": { "deltoid_00_L_MOD.start": { "translate": [0, 0.4, 0], "rotate": [0, 10, 0] } } },
			{ "name": "forward90", "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 90, 0], "translate": [1, 0, 0] } } },
			{ "name": "raiseForward", "combo": ["raise90", "forward90"],
			  "fixups": { "deltoid_00_L_MOD.start": { "translate": [0, 0.1, 0], "scale": [1, 1.1, 1] } } },
			{ "name": "sketch" } ] })";

	// The text with `from` replaced by `to`, so one test case is the valid file with one change.
	std::string changed(const std::string& from, const std::string& to)
	{
		std::string text = kValid;
		const std::size_t at = text.find(from);
		CHECK(at != std::string::npos);
		text.replace(at, from.size(), to);
		return text;
	}

	void checkRejected(const std::string& text, const std::string& fragment)
	{
		PoseSet set;
		std::string error;
		CHECK(!PoseSet::fromJsonText(text, set, error));
		CHECK(error.find(fragment) != std::string::npos);
		CHECK(set.poses.empty());
	}

	PoseSet load(const std::string& text)
	{
		PoseSet set;
		std::string error;
		CHECK(PoseSet::fromJsonText(text, set, error));
		return set;
	}
}

CORE_TEST(poseSetReadsTheFileFormat)
{
	const PoseSet set = load(kValid);
	CHECK(set.poses.size() == 4);
	CHECK(set.poses[0].kind == PoseKind::Base);
	CHECK(set.poses[2].kind == PoseKind::Combo);
	CHECK(set.poses[3].kind == PoseKind::Undefined);
	CHECK(set.poses[2].parents.size() == 2);
	CHECK_CLOSE(set.poses[0].drivers.at("armFk_00_L_MOD.start").motion.rotateDegrees.z, 90.0, kTolerance);
	CHECK_CLOSE(set.poses[0].fixupFor("deltoid_00_L_MOD.start").translate.y, 0.4, kTolerance);
	CHECK(set.poses[0].controlPose.contains("armFk_00_L_CTRL"));
	// A target a pose leaves out is the identity.
	CHECK_CLOSE(set.poses[1].fixupFor("deltoid_00_L_MOD.start").scale.y, 1.0, kTolerance);
}

CORE_TEST(poseSetRoundTripsThroughItsText)
{
	PoseSet set = load(kValid);
	set.idHash = PoseSet::idListHash({ "armFk_00_L_MOD.start" }, { "deltoid_00_L_MOD.start" });
	// A float driver reads back as a number.
	DriverValue value;
	value.isFloat = true;
	value.number = 0.25;
	Pose floatPose;
	floatPose.name = "blink";
	floatPose.kind = PoseKind::Base;
	floatPose.drivers["lid_00_L_CTRL.translateY"] = value;
	PoseSet floats;
	floats.poses.push_back(floatPose);

	for (const PoseSet* original : { &set, &floats })
	{
		const std::string text = original->toJsonText();
		const PoseSet again = load(text);
		CHECK(again.idHash == original->idHash);
		CHECK(again.toJsonText() == text);
		CHECK(again.poses.size() == original->poses.size());
	}
	const PoseSet again = load(set.toJsonText());
	CHECK(again.poses[2].parents == set.poses[2].parents);
	CHECK_CLOSE(again.poses[2].fixupFor("deltoid_00_L_MOD.start").scale.y, 1.1, kTolerance);
	CHECK(again.poses[3].kind == PoseKind::Undefined);
	const PoseSet floatsAgain = load(floats.toJsonText());
	CHECK(floatsAgain.poses[0].drivers.at("lid_00_L_CTRL.translateY").isFloat);
	CHECK_CLOSE(floatsAgain.poses[0].drivers.at("lid_00_L_CTRL.translateY").number, 0.25, kTolerance);
}

CORE_TEST(poseSetReadsFixupsKeyedByTargetId)
{
	std::map<std::string, FixupBlend::Trs> fixups;
	std::string error;
	CHECK(PoseSet::fixupsFromJsonText(R"({ "arm_00_L_MOD.start": { "translate": [0, 1, 0], "rotate": [0, 0, 90] } })", fixups, error));
	CHECK(fixups.size() == 1);
	CHECK_CLOSE(fixups.at("arm_00_L_MOD.start").translate.y, 1.0, kTolerance);
	CHECK_CLOSE(fixups.at("arm_00_L_MOD.start").rotateDegrees.z, 90.0, kTolerance);
}

CORE_TEST(poseSetFixupsRejectABadIdAKeyAndNonObjects)
{
	std::map<std::string, FixupBlend::Trs> fixups;
	std::string error;
	CHECK(!PoseSet::fixupsFromJsonText(R"({ "notAnId": {} })", fixups, error));
	CHECK(error.find("notAnId") != std::string::npos);
	CHECK(fixups.empty());
	CHECK(!PoseSet::fixupsFromJsonText(R"({ "a_00_M_MOD.start": { "shear": [0, 0, 0] } })", fixups, error));
	CHECK(error.find("shear") != std::string::npos);
	CHECK(fixups.empty());
	CHECK(!PoseSet::fixupsFromJsonText("[]", fixups, error));
	CHECK(!PoseSet::fixupsFromJsonText("{ not json", fixups, error));
}

CORE_TEST(poseSetRejectsBadJsonAndABadVersion)
{
	checkRejected("{ not json", "not valid JSON");
	checkRejected("[]", "JSON object");
	checkRejected(R"({ "poses": [] })", "version");
	checkRejected(changed("\"version\": 1", "\"version\": 2"), "version 2");
	checkRejected(changed("\"version\": 1", "\"version\": \"1\""), "version");
}

CORE_TEST(poseSetRejectsUnknownKeys)
{
	checkRejected(changed("\"version\": 1,", "\"version\": 1, \"extra\": 1,"), "'extra'");
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"sketch\", \"weight\": 1 }"), "'weight'");
	checkRejected(changed("\"translate\": [0, 0.4, 0]", "\"translate\": [0, 0.4, 0], \"shear\": [0, 0, 0]"), "'shear'");
	checkRejected(changed("\"rotate\": [0, 0, 90]", "\"rotation\": [0, 0, 90]"), "'rotation'");
}

CORE_TEST(poseSetRejectsADuplicateKey)
{
	checkRejected(changed("\"version\": 1,", "\"version\": 1, \"version\": 1,"), "'version'");
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"sketch\", \"name\": \"other\" }"), "'name'");
	checkRejected(changed("\"rotate\": [0, 0, 90]", "\"rotate\": [0, 0, 90], \"rotate\": [0, 0, 0]"), "'rotate'");
	checkRejected(changed("\"fixups\": { \"deltoid_00_L_MOD.start\": { \"translate\": [0, 0.4, 0]",
					  "\"fixups\": { \"deltoid_00_L_MOD.start\": { \"translate\": [0, 0, 0], \"translate\": [0, 0.4, 0]"),
		"'translate'");
	// The same key in two different objects is fine.
	CHECK(load(kValid).poses.size() == 4);
}

CORE_TEST(poseSetRejectsBadIds)
{
	checkRejected(changed("\"armFk_00_L_MOD.start\": { \"rotate\": [0, 0, 90] }", "\"armFk\": { \"rotate\": [0, 0, 90] }"), "bad driver id 'armFk'");
	checkRejected(changed("\"armFk_00_L_MOD.start\": { \"rotate\": [0, 0, 90] }", "\"a.b.c\": { \"rotate\": [0, 0, 90] }"), "'a.b.c'");
	checkRejected(changed("\"deltoid_00_L_MOD.start\": { \"translate\": [0, 0.4", "\"deltoid 00.start\": { \"translate\": [0, 0.4"), "bad target id");
	checkRejected(changed("\"version\": 1,", "\"version\": 1, \"idHash\": \"nothex\","), "idHash");
}

CORE_TEST(poseSetRejectsBadValues)
{
	checkRejected(changed("[0, 0, 90]", "[0, 90]"), "three numbers");
	checkRejected(changed("\"scale\": [1, 1.1, 1]", "\"scale\": [1, 0, 1]"), "scale above 0");
	checkRejected(changed("\"rotate\": [0, 0, 90]", "\"rotate\": [0, 0, \"x\"]"), "three numbers");
}

CORE_TEST(poseSetRejectsAComboThatNamesTheWrongPoses)
{
	checkRejected(changed("[\"raise90\", \"forward90\"]", "[\"raise90\", \"nowhere\"]"), "'nowhere', which does not exist");
	checkRejected(changed("[\"raise90\", \"forward90\"]", "[\"raise90\", \"sketch\"]"), "'sketch', which is not a base pose");
	checkRejected(changed("[\"raise90\", \"forward90\"]", "[\"raise90\", \"raiseForward\"]"), "not a base pose");
	checkRejected(changed("[\"raise90\", \"forward90\"]", "[\"raise90\"]"), "takes 2 to 4");
	checkRejected(changed("[\"raise90\", \"forward90\"]", "[\"raise90\", \"raise90\"]"), "same parent twice");
}

CORE_TEST(poseSetAcceptsTwoToFourDistinctParents)
{
	PoseSet set;
	for (const char* name : { "a", "b", "c", "d", "e" })
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Base;
		set.poses.push_back(pose);
	}
	std::string error;
	for (const std::vector<std::string>& parents : std::vector<std::vector<std::string>>{ { "a", "b" }, { "a", "b", "c" }, { "a", "b", "c", "d" } })
	{
		PoseSet trial = set;
		Pose combo;
		combo.name = "combo";
		combo.kind = PoseKind::Combo;
		combo.parents = parents;
		trial.poses.push_back(combo);
		CHECK(trial.validate(error));
	}
	Pose five;
	five.name = "combo";
	five.kind = PoseKind::Combo;
	five.parents = { "a", "b", "c", "d", "e" };
	set.poses.push_back(five);
	CHECK(!set.validate(error));
}

CORE_TEST(poseSetRejectsTwoCombosWithTheSameParents)
{
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"again\", \"combo\": [\"forward90\", \"raise90\"] }"), "same parents as another combo");
}

CORE_TEST(poseSetRejectsRepeatedAndEmptyPoseNames)
{
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"raise90\" }"), "'raise90' is used twice");
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"\" }"), "no name");
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"drivers\": {} }"), "needs a text 'name'");
}

CORE_TEST(poseSetLeavesMixedDriversToTheReaderAndRejectsAnUndefinedPoseWithFixups)
{
	// Whether float and matrix drivers fit together is the reader's check (RbfSolve::Solver::configure), not the file's.
	CHECK(load(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"blink\", \"drivers\": { \"lid_00_L_CTRL.translateY\": 0.5 } }")).poses.size() == 4);
	checkRejected(changed("{ \"name\": \"sketch\" }", "{ \"name\": \"sketch\", \"fixups\": { \"a.b\": {} } }"), "undefined");
	checkRejected(changed("\"name\": \"forward90\",", "\"name\": \"forward90\", \"combo\": [\"raise90\", \"x\"],"), "both 'drivers' and 'combo'");
}

CORE_TEST(poseSetMirrorReflectsAcrossX)
{
	PoseSet set;
	Pose pose;
	pose.name = "raise";
	pose.kind = PoseKind::Base;
	DriverValue matrixDriver;
	matrixDriver.motion.translate = { 1.0, 2.0, 3.0 };
	matrixDriver.motion.rotateDegrees = { 10.0, 20.0, 30.0 };
	matrixDriver.motion.scale = { 1.0, 2.0, 3.0 };
	pose.drivers["arm_00_L_MOD.start"] = matrixDriver;
	pose.fixups["helper_00_L_MOD.start"] = matrixDriver.motion;
	pose.controlPose = nlohmann::json::object();
	set.poses.push_back(pose);

	const auto swapSide = [](const std::string& id)
	{
		std::string result = id;
		const std::size_t at = result.find("_L_");
		return at == std::string::npos ? result : result.replace(at, 3, "_R_");
	};
	const PoseSet other = set.mirrored(swapSide, [](const std::string&) { return false; });

	CHECK(other.poses[0].drivers.count("arm_00_R_MOD.start") == 1);
	CHECK(other.poses[0].drivers.count("arm_00_L_MOD.start") == 0);
	const FixupBlend::Trs& driver = other.poses[0].drivers.at("arm_00_R_MOD.start").motion;
	CHECK_CLOSE(driver.translate.x, -1.0, kTolerance);
	CHECK_CLOSE(driver.translate.y, 2.0, kTolerance);
	CHECK_CLOSE(driver.translate.z, 3.0, kTolerance);
	CHECK_CLOSE(driver.rotateDegrees.x, 10.0, kTolerance);
	CHECK_CLOSE(driver.rotateDegrees.y, -20.0, kTolerance);
	CHECK_CLOSE(driver.rotateDegrees.z, -30.0, kTolerance);
	CHECK_CLOSE(driver.scale.y, 2.0, kTolerance);
	const FixupBlend::Trs fixup = other.poses[0].fixupFor("helper_00_R_MOD.start");
	CHECK_CLOSE(fixup.translate.x, -1.0, kTolerance);
	CHECK_CLOSE(fixup.rotateDegrees.z, -30.0, kTolerance);
	CHECK(other.poses[0].controlPose.is_null());
	// Mirroring twice gives the original back.
	const PoseSet back = other.mirrored([](const std::string& id) { return id; }, [](const std::string&) { return false; });
	CHECK_CLOSE(back.poses[0].drivers.at("arm_00_R_MOD.start").motion.translate.x, 1.0, kTolerance);
	CHECK_CLOSE(back.poses[0].drivers.at("arm_00_R_MOD.start").motion.rotateDegrees.y, 20.0, kTolerance);
}

CORE_TEST(poseSetMirrorFollowsTheFloatChannelsMirrorMode)
{
	PoseSet set;
	Pose pose;
	pose.name = "blink";
	pose.kind = PoseKind::Base;
	DriverValue value;
	value.isFloat = true;
	value.number = 0.5;
	pose.drivers["lid_00_L_CTRL.translateX"] = value;
	pose.drivers["lid_00_L_CTRL.translateY"] = value;
	set.poses.push_back(pose);

	const PoseSet other = set.mirrored([](const std::string& id) { return id; }, [](const std::string& id) { return id == "lid_00_L_CTRL.translateX"; });
	CHECK_CLOSE(other.poses[0].drivers.at("lid_00_L_CTRL.translateX").number, -0.5, kTolerance);
	CHECK_CLOSE(other.poses[0].drivers.at("lid_00_L_CTRL.translateY").number, 0.5, kTolerance);
}

CORE_TEST(poseSetStampsAndRoundTripsTheSeparateHashes)
{
	PoseSet set = load(kValid);
	set.stampIds({ "armFk_00_L_MOD.start" }, { "deltoid_00_L_MOD.start" });
	CHECK(set.idHash == PoseSet::idListHash({ "armFk_00_L_MOD.start" }, { "deltoid_00_L_MOD.start" }));
	CHECK(set.targetHash == PoseSet::singleListHash({ "deltoid_00_L_MOD.start" }));
	CHECK(set.driverHash == PoseSet::singleListHash({ "armFk_00_L_MOD.start" }));

	const PoseSet again = load(set.toJsonText());
	CHECK(again.idHash == set.idHash);
	CHECK(again.targetHash == set.targetHash);
	CHECK(again.driverHash == set.driverHash);

	// A reader with no drivers has no driver hash to write.
	set.stampIds({}, { "deltoid_00_L_MOD.start" });
	CHECK(set.driverHash.empty());
	CHECK(!set.targetHash.empty());
	CHECK(load(set.toJsonText()).driverHash.empty());
}

CORE_TEST(poseSetReadsAFileWithOnlyTheCombinedHash)
{
	const PoseSet set = load(changed("\"version\": 1,", "\"version\": 1, \"idHash\": \"0123456789abcdef\","));
	CHECK(set.idHash == "0123456789abcdef");
	CHECK(set.targetHash.empty());
	CHECK(set.driverHash.empty());
}

CORE_TEST(poseSetRejectsBadSeparateHashes)
{
	checkRejected(changed("\"version\": 1,", "\"version\": 1, \"targetHash\": \"nothex\","), "targetHash");
	checkRejected(changed("\"version\": 1,", "\"version\": 1, \"driverHash\": 7,"), "driverHash");
}

CORE_TEST(poseSetSingleListHashIgnoresOrderAndSeesChanges)
{
	const std::string base = PoseSet::singleListHash({ "a.x", "b.y" });
	CHECK(base.size() == 16);
	CHECK(PoseSet::singleListHash({ "b.y", "a.x" }) == base);
	CHECK(PoseSet::singleListHash({ "a.x", "b.z" }) != base);
	CHECK(PoseSet::singleListHash({ "a.x" }) != base);
}

CORE_TEST(poseSetIdHashIgnoresOrderAndSeesChanges)
{
	const std::string base = PoseSet::idListHash({ "a.x", "b.y" }, { "t.u" });
	CHECK(base.size() == 16);
	CHECK(PoseSet::idListHash({ "b.y", "a.x" }, { "t.u" }) == base);
	CHECK(PoseSet::idListHash({ "a.x", "b.y" }, { "t.v" }) != base);
	CHECK(PoseSet::idListHash({ "a.x" }, { "b.y", "t.u" }) != base);
}
