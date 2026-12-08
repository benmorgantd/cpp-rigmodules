// core/GuideFile: the file's read and write, every parse error, validation, partial load and its version table
// (design/skeleton-guides.md section 11).

#include "CoreTests.h"

#include "core/FormatUpdate.h"
#include "core/GuideFile.h"
#include "core/RigTemplateValidation.h"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
	// A guide with every pin its kind needs, at distinct places whose numbers (0.1 steps) are not exact in binary.
	Guide makeGuide(const std::string& name, GuideKind kind, const std::string& side, int jointCount = 0, bool hasFootJoints = false)
	{
		Guide guide;
		guide.name = name;
		guide.kind = kind;
		guide.side = side;
		guide.jointCount = jointCount;
		guide.hasFootJoints = hasFootJoints;
		for (const std::string& pinName : guidePinNames(guide))
		{
			GuidePin pin;
			pin.name = pinName;
			pin.matrix[12] = 0.1 * static_cast<double>(guide.pins.size() + 1);
			pin.matrix[13] = 0.3 + static_cast<double>(guide.pins.size());
			guide.pins.push_back(pin);
		}
		return guide;
	}

	// Deliberately not in name order, one guide of each kind, a foot limb under a chain and a marker under the limb.
	GuideSet makeSet()
	{
		const Guide spine = makeGuide("spine_00_M_GDE", GuideKind::Chain, "Center", 3);

		Guide leg = makeGuide("leg_00_L_GDE", GuideKind::Limb, "Left", 0, true);
		leg.jointNames = { "thigh", "shin", "foot", "ball", "toeTip" };
		leg.endOrient = GuideEndOrient::Pin;
		leg.isMirrored = true;
		leg.parent = GuideParent{ "spine_00_M_GDE", 0 };

		Guide heel = makeGuide("heel_00_L_GDE", GuideKind::Marker, "Left");
		heel.parent = GuideParent{ "leg_00_L_GDE", 2 };
		heel.isExported = true;

		Guide jaw = makeGuide("jaw_00_M_GDE", GuideKind::Point, "Center");
		jaw.parent = GuideParent{ "spine_00_M_GDE", kEndJoint };
		jaw.isSkinned = false;

		GuideSet set;
		set.scale = 1.25;
		set.skeletonHash = "727fc558f44954b9";
		set.guides = { spine, leg, heel, jaw };
		return set;
	}

	struct Parsed
	{
		GuideSet set;
		ValidationReport report;
	};

	Parsed parse(const std::string& text)
	{
		Parsed parsed;
		deserializeGuides(text, parsed.set, parsed.report);
		return parsed;
	}

	bool anyContains(const std::vector<std::string>& lines, const std::string& part)
	{
		return std::any_of(lines.begin(), lines.end(), [&part](const std::string& line)
		{
			return line.find(part) != std::string::npos;
		});
	}

	std::string replaceOnce(std::string text, const std::string& from, const std::string& to)
	{
		const std::size_t at = text.find(from);
		CHECK(at != std::string::npos);
		return text.replace(at, from.size(), to);
	}

	void checkSameGuide(const Guide& a, const Guide& b)
	{
		CHECK(a.name == b.name);
		CHECK(a.kind == b.kind);
		CHECK(a.side == b.side);
		CHECK(a.parent.has_value() == b.parent.has_value());
		if (a.parent)
		{
			CHECK(a.parent->guide == b.parent->guide);
			CHECK(a.parent->joint == b.parent->joint);
		}
		CHECK(a.isMirrored == b.isMirrored);
		CHECK(a.isExported == b.isExported);
		CHECK(a.isSkinned == b.isSkinned || a.kind == GuideKind::Marker);
		CHECK(a.jointCount == b.jointCount);
		CHECK(a.isPlanar == b.isPlanar);
		CHECK(a.startIndex == b.startIndex);
		CHECK(a.endOrient == b.endOrient);
		CHECK(a.hasFootJoints == b.hasFootJoints);
		CHECK(a.jointNames == b.jointNames);
		CHECK(a.pins.size() == b.pins.size());
		for (std::size_t i = 0; i < a.pins.size(); ++i)
		{
			CHECK(a.pins[i].name == b.pins[i].name);
			CHECK(a.pins[i].matrix == b.pins[i].matrix);   // exact: the file writes the shortest text that reads back as the same double
		}
	}
}

// Every kind, parent, flag and pin survives a save and a load exactly, and the guides come back sorted.
CORE_TEST(guideFileRoundTrip)
{
	const GuideSet set = makeSet();
	const std::string text = serializeGuides(set);
	const Parsed parsed = parse(text);
	CHECK(!parsed.report.hasErrors());
	CHECK(parsed.set.scale == 1.25);
	CHECK(parsed.set.skeletonHash == "727fc558f44954b9");
	CHECK(parsed.set.guides.size() == 4);

	GuideSet sorted = set;
	sortGuides(sorted);
	CHECK(sorted.guides[0].name == "heel_00_L_GDE");
	for (std::size_t i = 0; i < sorted.guides.size(); ++i)
	{
		checkSameGuide(sorted.guides[i], parsed.set.guides[i]);
	}
	CHECK(serializeGuides(parsed.set) == text);
}

// A chain's startIndex is written only when it is not 0, so a file made before it is byte for byte the same, and it reads back. It is
// a chain's key only, and must be a whole number, 0 or more.
CORE_TEST(guideFileStartIndexIsWrittenOnlyWhenSetAndChecked)
{
	GuideSet set = makeSet();
	CHECK(serializeGuides(set).find("startIndex") == std::string::npos);
	set.guides[0].startIndex = 3;   // the spine, a chain
	const std::string text = serializeGuides(set);
	CHECK(text.find("\"startIndex\": 3") != std::string::npos);
	const Parsed parsed = parse(text);
	CHECK(!parsed.report.hasErrors());
	CHECK(parsed.set.guides.size() == 4);
	const int spine = findGuide(parsed.set, "spine_00_M_GDE");
	CHECK(spine >= 0);
	if (spine >= 0)
	{
		CHECK(parsed.set.guides[static_cast<std::size_t>(spine)].startIndex == 3);
	}

	for (const char* bad : { "-1", "1.5", "\"3\"", "true" })
	{
		std::string broken = text;
		broken.replace(broken.find("\"startIndex\": 3"), 15, std::string("\"startIndex\": ") + bad);
		const Parsed rejected = parse(broken);
		CHECK(anyContains(rejected.report.errors, "startIndex"));
	}

	// A limb has no such key.
	std::string onLimb = serializeGuides(makeSet());
	const std::size_t at = onLimb.find("\"footJoints\"");
	CHECK(at != std::string::npos);
	onLimb.insert(at, "\"startIndex\": 2, ");
	CHECK(anyContains(parse(onLimb).report.errors, "startIndex"));
}

// One guide per line, sorted by name, so an edit to one guide is a one-line diff.
CORE_TEST(guideFileWritesOneSortedGuidePerLine)
{
	const std::string text = serializeGuides(makeSet());
	std::vector<std::size_t> at;
	for (const char* name : { "heel_00_L_GDE", "jaw_00_M_GDE", "leg_00_L_GDE", "spine_00_M_GDE" })
	{
		at.push_back(text.find(std::string("\"name\": \"") + name));
		CHECK(at.back() != std::string::npos);
	}
	CHECK(std::is_sorted(at.begin(), at.end()));
	// The opening brace and three header lines, the guides list's opening line and its four guides, then its close and the brace.
	CHECK(std::count(text.begin(), text.end(), '\n') == 11);
	CHECK(text.find("\"formatVersion\": 1") != std::string::npos);
}

// A file with no guides, and a set that has not made a skeleton yet (an empty hash), are valid.
CORE_TEST(guideFileAcceptsAnEmptySet)
{
	const std::string text = serializeGuides(GuideSet());
	const Parsed parsed = parse(text);
	CHECK(!parsed.report.hasErrors());
	CHECK(parsed.set.guides.empty());
	CHECK(parsed.set.skeletonHash.empty());
	CHECK(parsed.set.scale == 1.0);
}

// Every problem in a file is reported together, with where it is, and nothing is loaded.
CORE_TEST(guideFileReportsEveryError)
{
	const std::string good = serializeGuides(makeSet());
	std::string bad = replaceOnce(good, "\"kind\": \"point\"", "\"kind\": \"blob\"");
	bad = replaceOnce(bad, "\"footJoints\": true", "\"footJoints\": 1");
	bad = replaceOnce(bad, "\"planar\": false", "\"planar\": false, \"extra\": 3");
	bad = replaceOnce(bad, "\"placement\": \"pins\"", "\"placement\": \"curve\"");
	Parsed parsed = parse(bad);
	CHECK(anyContains(parsed.report.errors, "guides[0]") || anyContains(parsed.report.errors, ".kind"));
	CHECK(anyContains(parsed.report.errors, "footJoints"));
	CHECK(anyContains(parsed.report.errors, "extra"));
	CHECK(anyContains(parsed.report.errors, "placement"));
	CHECK(parsed.set.guides.empty());

	CHECK(parse("not json").report.hasErrors());
	CHECK(parse("[]").report.hasErrors());
	CHECK(parse("{\"formatVersion\": \"one\"}").report.hasErrors());
	CHECK(parse(replaceOnce(good, "\"scale\": 1.25", "\"scale\": 0")).report.hasErrors());
	CHECK(parse(replaceOnce(good, "\"skeletonHash\": \"727fc558f44954b9\"", "\"skeletonHash\": 5")).report.hasErrors());
}

// A pin that is missing, extra or not 16 numbers, and a limb with the wrong keys, are errors.
CORE_TEST(guideFileChecksPinsAndKindKeys)
{
	const std::string good = serializeGuides(makeSet());
	CHECK(anyContains(parse(replaceOnce(good, "\"roll\"", "\"spin\"")).report.errors, "roll"));
	CHECK(anyContains(parse(replaceOnce(good, "\"pole\"", "\"polish\"")).report.errors, "pole"));
	CHECK(anyContains(parse(replaceOnce(good, "\"toeTip\": [", "\"toeTip\": [9, ")).report.errors, "toeTip"));
	CHECK(anyContains(parse(replaceOnce(good, "\"footJoints\"", "\"jointCount\": 2, \"footJoints\"")).report.errors, "jointCount"));
	// A marker has no skin.
	CHECK(anyContains(parse(replaceOnce(good, "\"mirror\": false, \"export\": true, \"pins\": {\"pin0\"", "\"mirror\": false, \"export\": true, \"skin\": true, \"pins\": {\"pin0\"")).report.errors,
		"skin"));
}

// The parent is null, [guide, index] or [guide, "end"]; anything else is an error.
CORE_TEST(guideFileParsesTheParent)
{
	const std::string good = serializeGuides(makeSet());
	CHECK(good.find("[\"spine_00_M_GDE\", \"end\"]") != std::string::npos);
	CHECK(good.find("[\"spine_00_M_GDE\", 0]") != std::string::npos);
	CHECK(good.find("\"parent\": null") != std::string::npos);
	CHECK(anyContains(parse(replaceOnce(good, "[\"spine_00_M_GDE\", \"end\"]", "[\"spine_00_M_GDE\", \"mid\"]")).report.errors, "parent"));
	CHECK(anyContains(parse(replaceOnce(good, "[\"spine_00_M_GDE\", \"end\"]", "\"spine_00_M_GDE\"")).report.errors, "parent"));
}

// validateGuides: what no set may have, whether it came from a file or a scene.
CORE_TEST(guideValidateRefusesABadSet)
{
	const auto errorsOf = [](const GuideSet& set)
	{
		ValidationReport report;
		validateGuides(set, report);
		return report.errors;
	};
	CHECK(errorsOf(makeSet()).empty());

	GuideSet twice = makeSet();
	twice.guides.push_back(twice.guides[0]);
	CHECK(anyContains(errorsOf(twice), "listed twice"));

	GuideSet badSide = makeSet();
	badSide.guides[0].side = "Middle";
	CHECK(anyContains(errorsOf(badSide), "side"));

	GuideSet noParent = makeSet();
	noParent.guides[2].parent.reset();
	CHECK(anyContains(errorsOf(noParent), "needs a parent"));

	GuideSet cycle = makeSet();
	cycle.guides[0].parent = GuideParent{ "jaw_00_M_GDE", 0 };
	CHECK(anyContains(errorsOf(cycle), "own ancestor"));

	GuideSet outOfRange = makeSet();
	outOfRange.guides[3].parent = GuideParent{ "spine_00_M_GDE", 3 };   // the spine has joints 0 to 2
	CHECK(anyContains(errorsOf(outOfRange), "no joint 3"));

	GuideSet underMarker = makeSet();
	underMarker.guides[3].parent = GuideParent{ "heel_00_L_GDE", 0 };
	CHECK(anyContains(errorsOf(underMarker), "is a marker"));

	GuideSet missingPin = makeSet();
	missingPin.guides[0].pins.pop_back();
	CHECK(anyContains(errorsOf(missingPin), "exactly the pins"));

	GuideSet shortNames = makeSet();
	shortNames.guides[1].jointNames.pop_back();
	CHECK(anyContains(errorsOf(shortNames), "jointNames"));

	GuideSet noJoints = makeSet();
	noJoints.guides[0].jointCount = 0;
	CHECK(anyContains(errorsOf(noJoints), "jointCount"));
}

// A mirrored guide is a Left guide whose Right guide follows it: the Right name is the Left one swapped, and only a guide in
// the form <name>_##_<L|R>_GDE has one.
CORE_TEST(guideMirrorNameSwapsTheSide)
{
	CHECK(guideMirrorName("leg_00_L_GDE") == "leg_00_R_GDE");
	CHECK(guideMirrorName("upperArm_02_R_GDE") == "upperArm_02_L_GDE");
	CHECK(guideMirrorName("spine_00_M_GDE").empty());
	CHECK(guideMirrorName("leg_00_L_JNT").empty());
	CHECK(guideMirrorName("leg").empty());
}

// A copy of a guide takes the lowest free index of its base and side.
CORE_TEST(guideFreeNameTakesTheLowestFreeIndex)
{
	CHECK(guideFreeName("leg_00_L_GDE", {}) == "leg_00_L_GDE");
	CHECK(guideFreeName("leg_00_L_GDE", { "leg_00_L_GDE" }) == "leg_01_L_GDE");
	CHECK(guideFreeName("leg_00_L_GDE", { "leg_00_L_GDE", "leg_01_L_GDE", "leg_03_L_GDE" }) == "leg_02_L_GDE");
	CHECK(guideFreeName("leg_05_L_GDE", { "leg_00_L_GDE", "leg_05_L_GDE" }) == "leg_01_L_GDE");
	CHECK(guideFreeName("spine_00_M_GDE", { "spine_00_M_GDE" }) == "spine_01_M_GDE");
	CHECK(guideFreeName("leg_00_L_JNT", {}).empty());
}

// mirror is for a Left guide whose Right name is free, and whose parent is on the centre line or mirrored too: the Right guide
// would otherwise hang from a joint on the Left.
CORE_TEST(guideValidateChecksMirror)
{
	const auto errorsOf = [](const GuideSet& set)
	{
		ValidationReport report;
		validateGuides(set, report);
		return report.errors;
	};
	CHECK(errorsOf(makeSet()).empty());   // the leg is mirrored, under the Center spine

	GuideSet centerMirror = makeSet();
	centerMirror.guides[0].isMirrored = true;
	CHECK(anyContains(errorsOf(centerMirror), "mirror is for a guide on the Left"));

	GuideSet rightMirror = makeSet();
	rightMirror.guides[1].side = "Right";
	rightMirror.guides[1].name = "leg_00_R_GDE";
	rightMirror.guides[2].parent = GuideParent{ "leg_00_R_GDE", 2 };
	CHECK(anyContains(errorsOf(rightMirror), "mirror is for a guide on the Left"));

	GuideSet taken = makeSet();
	Guide rightLeg = taken.guides[1];
	rightLeg.name = "leg_00_R_GDE";
	rightLeg.side = "Right";
	rightLeg.isMirrored = false;
	taken.guides.push_back(rightLeg);
	CHECK(anyContains(errorsOf(taken), "its Right side would take"));

	// A mirrored guide under a Left joint that is not mirrored: the heel's own child is mirrored, the leg is not.
	GuideSet leftParent = makeSet();
	leftParent.guides[1].isMirrored = false;
	leftParent.guides[2].isMirrored = true;
	leftParent.guides[2].kind = GuideKind::Marker;
	CHECK(anyContains(errorsOf(leftParent), "Mirror the parent too"));
}

// The Right guide of a mirrored guide is not in the file, but a Right guide that is not mirrored may hang from one of its joints
// (a prop on the right leg only).
CORE_TEST(guideValidateAcceptsAParentThatIsAFollower)
{
	const auto errorsOf = [](const GuideSet& set)
	{
		ValidationReport report;
		validateGuides(set, report);
		return report.errors;
	};
	const auto withHorn = [](const std::string& side, int joint)
	{
		GuideSet set = makeSet();
		Guide horn = makeGuide(side == "Right" ? "horn_00_R_GDE" : "horn_00_L_GDE", GuideKind::Point, side);
		horn.parent = GuideParent{ "leg_00_R_GDE", joint };
		set.guides.push_back(horn);
		return set;
	};
	CHECK(errorsOf(withHorn("Right", 1)).empty());
	CHECK(errorsOf(withHorn("Right", kEndJoint)).empty());
	CHECK(anyContains(errorsOf(withHorn("Right", 9)), "has no joint 9"));
	CHECK(anyContains(errorsOf(withHorn("Left", 1)), "only a guide on the Right"));

	GuideSet mirroredHorn = withHorn("Right", 1);
	mirroredHorn.guides.back().isMirrored = true;
	CHECK(anyContains(errorsOf(mirroredHorn), "only a guide on the Right that is not mirrored"));

	GuideSet notMirrored = withHorn("Right", 1);
	notMirrored.guides[1].isMirrored = false;
	CHECK(anyContains(errorsOf(notMirrored), "is not a guide in the file"));
}

// Partial load: the named guides in file order, a guide whose parent is left out becomes a root and keeps its offsets, an
// unknown name is an error, and no names takes everything.
CORE_TEST(guideFilePartialLoad)
{
	GuideSet source = makeSet();
	sortGuides(source);   // heel, jaw, leg, spine

	GuideSet picked;
	ValidationReport report;
	CHECK(extractGuides(source, { "spine_00_M_GDE", "leg_00_L_GDE", "heel_00_L_GDE" }, picked, report));
	CHECK(!report.hasErrors());
	CHECK(picked.guides.size() == 3);
	CHECK(picked.guides[0].name == "heel_00_L_GDE");   // file order, not the order asked for
	CHECK(picked.guides[1].name == "leg_00_L_GDE");
	CHECK(picked.guides[0].parent && picked.guides[0].parent->guide == "leg_00_L_GDE");
	CHECK(picked.scale == 1.25);

	// The leg without the spine is a root with the same offset.
	GuideSet leg;
	CHECK(extractGuides(source, { "leg_00_L_GDE", "heel_00_L_GDE" }, leg, report));
	const Guide& root = leg.guides[1];
	CHECK(!root.parent);
	CHECK(root.pins[0].matrix == source.guides[2].pins[0].matrix);
	ValidationReport kept;
	validateGuides(leg, kept);
	CHECK(!kept.hasErrors());

	GuideSet all;
	CHECK(extractGuides(source, {}, all, report));
	CHECK(all.guides.size() == 4);

	GuideSet none;
	ValidationReport unknown;
	CHECK(!extractGuides(source, { "tail_00_M_GDE" }, none, unknown));
	CHECK(anyContains(unknown.errors, "tail_00_M_GDE"));
	CHECK(none.guides.empty());
}

// The format has no steps yet: version 1 is current, so 0 is below the minimum and 2 is from a newer build.
CORE_TEST(guideFileVersionTable)
{
	CHECK(guideUpdateTable().minVersion == 1);
	CHECK(guideUpdateTable().currentVersion() == 1);
	const std::string good = serializeGuides(makeSet());
	CHECK(anyContains(parse(replaceOnce(good, "\"formatVersion\": 1", "\"formatVersion\": 0")).report.errors, "formatVersion"));
	CHECK(anyContains(parse(replaceOnce(good, "\"formatVersion\": 1", "\"formatVersion\": 2")).report.errors, "formatVersion"));
}

// jointFlags is written only when a guide has some, reads back, and a joint the guide does not make or names twice is an error.
CORE_TEST(guideFileKeepsJointFlagsAndChecksThem)
{
	GuideSet set = makeSet();
	CHECK(serializeGuides(set).find("jointFlags") == std::string::npos);

	set.guides[1].jointFlags = { GuideJointFlags{ 2, std::nullopt, false } };
	const std::string text = serializeGuides(set);
	CHECK(text.find("\"jointFlags\": [{\"joint\":2,\"skin\":false}]") != std::string::npos);
	const Parsed parsed = parse(text);
	CHECK(parsed.report.errors.empty());
	const int legIndex = findGuide(parsed.set, "leg_00_L_GDE");   // the file sorts its guides by name
	CHECK(legIndex >= 0);
	const std::vector<GuideJointFlags>& readFlags = parsed.set.guides[static_cast<std::size_t>(legIndex)].jointFlags;
	CHECK(readFlags.size() == 1);
	CHECK(readFlags.size() == 1 && !readFlags[0].isExported.has_value());
	CHECK(readFlags.size() == 1 && readFlags[0].isSkinned.has_value() && !*readFlags[0].isSkinned);

	ValidationReport report;
	set.guides[1].jointFlags = { GuideJointFlags{ 9, true, std::nullopt } };
	validateGuides(set, report);
	CHECK(anyContains(report.errors, "jointFlags names joint 9"));
	report = ValidationReport();
	set.guides[1].jointFlags = { GuideJointFlags{ 1, true, std::nullopt }, GuideJointFlags{ 1, std::nullopt, true } };
	validateGuides(set, report);
	CHECK(anyContains(report.errors, "twice"));
	CHECK(anyContains(parse(replaceOnce(text, "\"jointFlags\": [{\"joint\":2,\"skin\":false}]", "\"jointFlags\": [{\"joint\":2,\"skin\":\"no\"}]")).report.errors, "must be true or false"));
}
