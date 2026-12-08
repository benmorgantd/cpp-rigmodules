// core/GuideBuild: the names, markup, parents and rests a guide set makes (design/skeleton-guides.md section 10), and the
// comparison that shows what a create would change in a skeleton already in the scene.

#include "CoreTests.h"

#include "core/GuideBuild.h"
#include "core/GuideFile.h"
#include "core/RigTemplateValidation.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	std::array<double, 16> translation(double x, double y, double z)
	{
		std::array<double, 16> out{ 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, x, y, z, 1.0 };
		return out;
	}

	// A guide with every pin of its kind at the same place relative to the first, spread along X.
	Guide makeGuide(const std::string& name, GuideKind kind, const std::string& side)
	{
		Guide guide;
		guide.name = name;
		guide.kind = kind;
		guide.side = side;
		return guide;
	}

	void spreadPins(Guide& guide, double step)
	{
		guide.pins.clear();
		const std::vector<std::string> names = guidePinNames(guide);
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			GuidePin pin;
			pin.name = names[i];
			pin.matrix = i == 0 ? translation(0.0, 0.0, 0.0) : translation(step * static_cast<double>(i), 0.0, 0.0);
			guide.pins.push_back(pin);
		}
	}

	Guide makeChain(const std::string& name, const std::string& side, int jointCount)
	{
		Guide guide = makeGuide(name, GuideKind::Chain, side);
		guide.jointCount = jointCount;
		spreadPins(guide, 2.0);
		return guide;
	}

	Guide makePoint(const std::string& name, const std::string& side)
	{
		Guide guide = makeGuide(name, GuideKind::Point, side);
		spreadPins(guide, 0.0);
		return guide;
	}

	GuideSet makeSet(const std::vector<Guide>& guides)
	{
		GuideSet set;
		set.guides = guides;
		return set;
	}

	const SkeletonJoint* findJoint(const GuideBuild::Built& built, const std::string& name)
	{
		for (const SkeletonJoint& joint : built.skeleton.joints)
		{
			if (joint.name == name)
			{
				return &joint;
			}
		}
		return nullptr;
	}

	bool contains(const std::vector<std::string>& names, const std::string& name)
	{
		return std::find(names.begin(), names.end(), name) != names.end();
	}

	GuideBuild::Built buildOk(const GuideSet& set)
	{
		GuideBuild::Built built;
		ValidationReport report;
		CHECK(GuideBuild::build(set, built, report));
		CHECK(!report.hasErrors());
		return built;
	}
}

// A chain's joints are numbered along it, its usages are <name>_NN and each joint hangs from the one before.
CORE_TEST(guideBuildNamesAChainsJointsAlongIt)
{
	const GuideBuild::Built built = buildOk(makeSet({ makeChain("tail_00_L_GDE", "Left", 3) }));
	CHECK(built.skeleton.joints.size() == 3);
	const SkeletonJoint* second = findJoint(built, "tail_01_L_JNT");
	CHECK(second != nullptr);
	if (second != nullptr)
	{
		CHECK(second->markup.usage == "tail_01");
		CHECK(second->markup.side == "Left");
		CHECK(second->hasParent);
		CHECK(second->parent.usage == "tail_00");
	}
	const SkeletonJoint* first = findJoint(built, "tail_00_L_JNT");
	CHECK(first != nullptr);
	if (first != nullptr)
	{
		CHECK(!first->hasParent);
	}
}

// A chain with a startIndex numbers its joints on from it, so two chains make one run of names (a limb's ribbon is three joints
// from the shoulder and three from the elbow, armRibbon_00 to 05). Each chain's first joint hangs from its own parent.
CORE_TEST(guideBuildNumbersAChainOnFromItsStartIndex)
{
	Guide arm = makeChain("arm_00_L_GDE", "Left", 3);
	Guide upper = makeChain("armRibbon_00_L_GDE", "Left", 3);
	upper.parent = GuideParent{ "arm_00_L_GDE", 0 };
	Guide lower = makeChain("armRibbon_01_L_GDE", "Left", 3);
	lower.startIndex = 3;
	lower.parent = GuideParent{ "arm_00_L_GDE", 1 };
	const GuideBuild::Built built = buildOk(makeSet({ arm, upper, lower }));
	CHECK(built.skeleton.joints.size() == 9);
	for (const char* name : { "armRibbon_00_L_JNT", "armRibbon_01_L_JNT", "armRibbon_02_L_JNT", "armRibbon_03_L_JNT", "armRibbon_04_L_JNT", "armRibbon_05_L_JNT" })
	{
		CHECK(findJoint(built, name) != nullptr);
	}
	const SkeletonJoint* third = findJoint(built, "armRibbon_03_L_JNT");
	CHECK(third != nullptr);
	if (third != nullptr)
	{
		CHECK(third->markup.usage == "armRibbon_03");
		CHECK(third->hasParent);
		CHECK(third->parent.usage == "arm_01");   // the middle joint, not the ribbon joint before it
	}
	const SkeletonJoint* first = findJoint(built, "armRibbon_00_L_JNT");
	CHECK(first != nullptr);
	if (first != nullptr)
	{
		CHECK(first->parent.usage == "arm_00");
	}

	// Without the start index both chains make armRibbon_00 and the build refuses.
	lower.startIndex = 0;
	GuideBuild::Built clash;
	ValidationReport report;
	GuideBuild::build(makeSet({ arm, upper, lower }), clash, report);
	CHECK(report.hasErrors());
}

// A limb names its joints from jointNames, and a guide under a joint of another puts its first joint under that joint.
CORE_TEST(guideBuildHangsAGuideUnderItsParentJoint)
{
	Guide hand = makePoint("hand_00_L_GDE", "Left");
	hand.parent = GuideParent{ "arm_00_L_GDE", kEndJoint };
	Guide arm = makeChain("arm_00_L_GDE", "Left", 3);
	const GuideBuild::Built built = buildOk(makeSet({ arm, hand }));
	const SkeletonJoint* handJoint = findJoint(built, "hand_00_L_JNT");
	CHECK(handJoint != nullptr);
	if (handJoint != nullptr)
	{
		CHECK(handJoint->markup.usage == "hand_00");   // a point's usage carries its number too
		CHECK(handJoint->hasParent);
		CHECK(handJoint->parent.usage == "arm_02");
	}
}

// A marker is a marker, not a joint, and follows the joint it hangs under.
CORE_TEST(guideBuildMakesAMarkerOfAMarkerGuide)
{
	Guide marker = makeGuide("heel_00_L_GDE", GuideKind::Marker, "Left");
	spreadPins(marker, 0.0);
	marker.parent = GuideParent{ "leg_00_L_GDE", 1 };
	Guide leg = makeChain("leg_00_L_GDE", "Left", 3);
	const GuideBuild::Built built = buildOk(makeSet({ leg, marker }));
	CHECK(built.skeleton.joints.size() == 3);
	CHECK(built.markers.markers.size() == 1);
	if (built.markers.markers.size() == 1)
	{
		const Marker& made = built.markers.markers[0];
		CHECK(made.name == "heel_00_L_MRK");
		CHECK(made.markup.usage == "heel");
		CHECK(made.joint.usage == "leg_01");
	}
}

// Two guides making one (side, usage) would make a bad skeleton, so the build fails and names both.
CORE_TEST(guideBuildFailsOnASideAndUsageClash)
{
	Guide first = makePoint("spine_00_M_GDE", "Center");
	Guide second = makePoint("spine_01_M_GDE", "Center");
	GuideBuild::Built built;
	ValidationReport report;
	CHECK(!GuideBuild::build(makeSet({ first, second }), built, report));
	CHECK(report.hasErrors());
	CHECK(built.skeleton.joints.empty());
}

// Two root guides are a skeleton with two roots, which stays a warning so the guides remain light.
CORE_TEST(guideBuildWarnsOnTwoRoots)
{
	GuideBuild::Built built;
	ValidationReport report;
	CHECK(GuideBuild::build(makeSet({ makePoint("hips_00_M_GDE", "Center"), makePoint("prop_00_M_GDE", "Center") }), built, report));
	CHECK(!report.hasErrors());
	CHECK(!report.warnings.empty());
}

// The comparison matches joints by name, so a renumbered joint is the same node moved, and what only the guides lack is unguided.
CORE_TEST(guideBuildComparisonSortsJointsByWhatChanged)
{
	const GuideBuild::Built built = buildOk(makeSet({ makeChain("tail_00_L_GDE", "Left", 3) }));
	Skeleton existing = built.skeleton;
	existing.joints[1].restLocal[12] += 0.5;   // moved
	existing.joints[2].markup.isSkinned = !existing.joints[2].markup.isSkinned;   // changed
	SkeletonJoint extra = existing.joints[0];
	extra.name = "prop_00_L_JNT";
	extra.markup.usage = "prop";
	existing.joints.push_back(extra);
	existing.joints.erase(existing.joints.begin());   // tail_00 missing: created

	const GuideBuild::Changes changes = GuideBuild::compareSkeletons(existing, built.skeleton, 1.0e-3);
	CHECK(changes.created.size() == 1);
	CHECK(contains(changes.created, "tail_00_L_JNT"));
	CHECK(changes.moved.size() == 1);
	CHECK(contains(changes.moved, "tail_01_L_JNT"));
	CHECK(changes.changed.size() == 1);
	CHECK(contains(changes.changed, "tail_02_L_JNT"));
	CHECK(changes.unguided.size() == 1);
	CHECK(contains(changes.unguided, "prop_00_L_JNT"));
}

// A skeleton the guides just made differs in nothing.
CORE_TEST(guideBuildComparisonOfTheSameSkeletonIsEmpty)
{
	const GuideBuild::Built built = buildOk(makeSet({ makeChain("tail_00_L_GDE", "Left", 4) }));
	const GuideBuild::Changes changes = GuideBuild::compareSkeletons(built.skeleton, built.skeleton, 1.0e-3);
	CHECK(changes.created.empty());
	CHECK(changes.moved.empty());
	CHECK(changes.changed.empty());
	CHECK(changes.unguided.empty());
}

// A joint's export and skin come from its role unless its own entry says otherwise: an aim's target and up joints are neither,
// a limb's ankle (or wrist) and ball are skinned whatever the guide says, and the rest take the guide's flag.
CORE_TEST(guideJointFlagsFollowTheRoleAndTheExceptionList)
{
	Guide aim = makeGuide("look_00_M_GDE", GuideKind::Aim, "Center");
	CHECK(guideJointIsSkinned(aim, 0) && guideJointIsExported(aim, 0));
	CHECK(!guideJointIsSkinned(aim, 1) && !guideJointIsExported(aim, 2));

	Guide leg = makeGuide("leg_00_L_GDE", GuideKind::Limb, "Left");
	leg.hasFootJoints = true;
	leg.isSkinned = false;
	CHECK(!guideJointIsSkinned(leg, 0));   // the hip: the guide's flag
	CHECK(!guideJointIsSkinned(leg, 1));   // the knee
	CHECK(guideJointIsSkinned(leg, 2));    // the ankle
	CHECK(guideJointIsSkinned(leg, 3));    // the ball
	CHECK(!guideJointIsSkinned(leg, 4));   // the toe tip: the guide's flag
	CHECK(guideJointIsExported(leg, 1));

	leg.jointFlags = { GuideJointFlags{ 2, std::nullopt, false }, GuideJointFlags{ 1, false, true } };
	CHECK(!guideJointIsSkinned(leg, 2));   // an entry wins over the role
	CHECK(guideJointIsExported(leg, 2));   // a flag it leaves unset keeps the default
	CHECK(guideJointIsSkinned(leg, 1) && !guideJointIsExported(leg, 1));

	CHECK(guideJointFlagsFromText(guideJointFlagsText(leg.jointFlags)).size() == 2);
	CHECK(guideJointFlagsFromText("not json").empty());
}

// The exceptions reach the skeleton's markup, and a point and a limb joint have their number in the usage.
CORE_TEST(guideBuildAppliesJointFlagsAndNumbersEveryUsage)
{
	Guide arm = makeChain("arm_00_L_GDE", "Left", 3);
	arm.isSkinned = false;
	arm.jointFlags = { GuideJointFlags{ 2, std::nullopt, true } };
	Guide hip = makePoint("pelvis_00_M_GDE", "Center");
	const GuideBuild::Built built = buildOk(makeSet({ arm, hip }));
	const SkeletonJoint* pelvis = findJoint(built, "pelvis_00_M_JNT");
	CHECK(pelvis != nullptr && pelvis->markup.usage == "pelvis_00");
	const SkeletonJoint* elbow = findJoint(built, "arm_01_L_JNT");
	const SkeletonJoint* wrist = findJoint(built, "arm_02_L_JNT");
	CHECK(elbow != nullptr && !elbow->markup.isSkinned);
	CHECK(wrist != nullptr && wrist->markup.isSkinned);
}
