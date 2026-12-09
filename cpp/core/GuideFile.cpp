#include "GuideFile.h"
#include "Constants.h"
#include "FormatUpdate.h"
#include "JointMarkup.h"
#include "NamingConvention.h"
#include "RigTemplateValidation.h"

#include <algorithm>
#include <charconv>
#include <set>
#include <utility>

namespace
{
	constexpr const char* EndKeyword{ "end" };

	constexpr GuideKind AllKinds[]{ GuideKind::Point, GuideKind::Chain, GuideKind::Limb, GuideKind::Aim, GuideKind::Marker };

	std::string kindList()
	{
		std::string list;
		for (const GuideKind kind : AllKinds)
		{
			list += list.empty() ? "" : ", ";
			list += guideKindName(kind);
		}
		return list;
	}

	std::string numberText(double value)
	{
		char buffer[32];
		const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
		return std::string(buffer, result.ptr);
	}

	std::string jsonText(const std::string& text)
	{
		return nlohmann::json(text).dump();
	}

	std::string keyText(const char* name)
	{
		return jsonText(name) + ": ";
	}

	const char* boolText(bool value)
	{
		return value ? "true" : "false";
	}
}

const UpdateTable& guideUpdateTable()
{
	// Add a step here, and nowhere else, when the guide file changes shape or meaning.
	static const UpdateTable table{ 1, {} };
	return table;
}

const char* guideKindName(GuideKind kind)
{
	switch (kind)
	{
	case GuideKind::Point:
		return "point";
	case GuideKind::Chain:
		return "chain";
	case GuideKind::Limb:
		return "limb";
	case GuideKind::Aim:
		return "aim";
	case GuideKind::Marker:
		return "marker";
	}
	return "point";
}

const char* guideEndOrientName(GuideEndOrient endOrient)
{
	return endOrient == GuideEndOrient::Pin ? "pin" : "plane";
}

const char* guidePlacementName(GuidePlacement placement)
{
	return placement == GuidePlacement::Curve ? "curve" : "pins";
}

const char* guideSpacingName(GuideSpacing spacing)
{
	return spacing == GuideSpacing::Ends ? "ends" : "even";
}

const char* guideFitName(GuideFit fit)
{
	return fit == GuideFit::Cv ? "cv" : "through";
}

bool guidePinUsesRotation(const Guide& guide, std::size_t pinIndex)
{
	// The first pin is the guide's own frame, a point or a marker is that frame, the roll pins (the shared one and a joint's own)
	// set the up side, and a limb's end pin can give its end joint the frame of the pin.
	if (pinIndex == 0 || pinIndex >= guide.pins.size() || guide.kind == GuideKind::Point || guide.kind == GuideKind::Marker)
	{
		return true;
	}
	const std::string& name = guide.pins[pinIndex].name;
	if (guide.kind == GuideKind::Chain)
	{
		return name.rfind(GuidePinName::Roll, 0) == 0;
	}
	return guide.kind == GuideKind::Limb && name == GuidePinName::End;
}

std::string guideSegmentLengthsText(const std::vector<double>& lengths)
{
	return nlohmann::json(lengths).dump();
}

std::vector<double> guideSegmentLengthsFromText(const std::string& text)
{
	const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
	std::vector<double> lengths;
	if (!parsed.is_array())
	{
		return lengths;
	}
	for (const nlohmann::json& value : parsed)
	{
		if (!value.is_number())
		{
			return {};
		}
		lengths.push_back(value.get<double>());
	}
	return lengths;
}

namespace
{
	// The jointFlags list of a file or of the node's text. Every problem goes into the report.
	bool parseJointFlags(const nlohmann::json& list, const std::string& where, std::vector<GuideJointFlags>& outFlags, ValidationReport& report)
	{
		if (!list.is_array())
		{
			report.addError(where, "must be a list");
			return false;
		}
		const std::size_t errorCount = report.errors.size();
		for (std::size_t i = 0; i < list.size(); ++i)
		{
			const nlohmann::json& entry = list[i];
			const std::string at = where + "[" + std::to_string(i) + "]";
			const auto jointIt = entry.is_object() ? entry.find(GuideFileKey::Joint) : entry.end();
			if (!entry.is_object() || jointIt == entry.end() || !jointIt->is_number_integer() || jointIt->get<int>() < 0)
			{
				report.addError(at, std::string("must be an object with a \"") + GuideFileKey::Joint + "\" that is a whole number, 0 or more");
				continue;
			}
			GuideJointFlags flags;
			flags.joint = jointIt->get<int>();
			for (const auto& item : entry.items())
			{
				const bool isExport = item.key() == GuideFileKey::Export;
				if (item.key() == GuideFileKey::Joint)
				{
					continue;
				}
				if (!isExport && item.key() != GuideFileKey::Skin)
				{
					report.addError(at, "has the unknown key \"" + item.key() + "\"");
				}
				else if (!item.value().is_boolean())
				{
					report.addError(at + "." + item.key(), "must be true or false");
				}
				else
				{
					(isExport ? flags.isExported : flags.isSkinned) = item.value().get<bool>();
				}
			}
			outFlags.push_back(flags);
		}
		return report.errors.size() == errorCount;
	}
}

std::string guideJointFlagsText(const std::vector<GuideJointFlags>& flags)
{
	nlohmann::json list = nlohmann::json::array();
	for (const GuideJointFlags& entry : flags)
	{
		nlohmann::json item{ { GuideFileKey::Joint, entry.joint } };
		if (entry.isExported)
		{
			item[GuideFileKey::Export] = *entry.isExported;
		}
		if (entry.isSkinned)
		{
			item[GuideFileKey::Skin] = *entry.isSkinned;
		}
		list.push_back(item);
	}
	return list.dump();
}

std::vector<GuideJointFlags> guideJointFlagsFromText(const std::string& text)
{
	std::vector<GuideJointFlags> flags;
	ValidationReport report;
	if (!parseJointFlags(nlohmann::json::parse(text, nullptr, false), GuideFileKey::JointFlags, flags, report))
	{
		return {};
	}
	return flags;
}

bool guideJointIsExported(const Guide& guide, int joint)
{
	for (const GuideJointFlags& flags : guide.jointFlags)
	{
		if (flags.joint == joint && flags.isExported)
		{
			return *flags.isExported;
		}
	}
	return guide.isExported && (guide.kind != GuideKind::Aim || joint == 0);
}

bool guideJointIsSkinned(const Guide& guide, int joint)
{
	for (const GuideJointFlags& flags : guide.jointFlags)
	{
		if (flags.joint == joint && flags.isSkinned)
		{
			return *flags.isSkinned;
		}
	}
	if (guide.kind == GuideKind::Limb && (joint == 2 || (guide.hasFootJoints && joint == 3)))
	{
		return true;
	}
	return guide.isSkinned && (guide.kind != GuideKind::Aim || joint == 0);
}

std::string chainPinName(int index)
{
	return "pin" + std::to_string(index);
}

std::string jointRollPinName(int index)
{
	return std::string(GuidePinName::Roll) + std::to_string(index);
}

bool guideHasJointRollPins(const Guide& guide)
{
	return guide.kind == GuideKind::Chain && !guide.isPlanar;
}

bool guidePinIsInPlaneFrame(const Guide& guide, const std::string& pinName)
{
	return guide.kind == GuideKind::Limb && (pinName == GuidePinName::Mid || pinName == GuidePinName::Ball || pinName == GuidePinName::ToeTip);
}

int guideShapePinCount(const Guide& guide)
{
	switch (guide.kind)
	{
	case GuideKind::Point:
	case GuideKind::Marker:
		return 1;
	case GuideKind::Chain:
		return guide.placement == GuidePlacement::Curve ? guide.shapeCount : guide.jointCount;
	case GuideKind::Limb:
	case GuideKind::Aim:
		return 0;
	}
	return 0;
}

int guideJointCount(const Guide& guide)
{
	switch (guide.kind)
	{
	case GuideKind::Point:
		return 1;
	case GuideKind::Chain:
		return guide.jointCount;
	case GuideKind::Limb:
		return guide.hasFootJoints ? 5 : 3;
	case GuideKind::Aim:
		return 3;
	case GuideKind::Marker:
		return 0;
	}
	return 0;
}

std::vector<std::string> guidePinNames(const Guide& guide)
{
	std::vector<std::string> names;
	switch (guide.kind)
	{
	case GuideKind::Point:
	case GuideKind::Marker:
		names.push_back(chainPinName(0));
		break;
	case GuideKind::Chain:
		for (int i = 0; i < guideShapePinCount(guide); ++i)
		{
			names.push_back(chainPinName(i));
		}
		names.push_back(GuidePinName::Roll);
		if (guideHasJointRollPins(guide))
		{
			for (int i = 0; i < guide.jointCount; ++i)
			{
				names.push_back(jointRollPinName(i));
			}
		}
		break;
	case GuideKind::Limb:
		names = { GuidePinName::Start, GuidePinName::Mid, GuidePinName::End, GuidePinName::Pole };
		if (guide.hasFootJoints)
		{
			names.push_back(GuidePinName::Ball);
			names.push_back(GuidePinName::ToeTip);
		}
		break;
	case GuideKind::Aim:
		names = { GuidePinName::Origin, GuidePinName::Target, GuidePinName::Up };
		break;
	}
	return names;
}

const GuidePin* findPin(const Guide& guide, const std::string& name)
{
	for (const GuidePin& pin : guide.pins)
	{
		if (pin.name == name)
		{
			return &pin;
		}
	}
	return nullptr;
}

int findGuide(const GuideSet& set, const std::string& name)
{
	for (std::size_t i = 0; i < set.guides.size(); ++i)
	{
		if (set.guides[i].name == name)
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

std::string guideMirrorName(const std::string& name)
{
	constexpr const char* kSuffix{ "_GDE" };
	constexpr std::size_t kSuffixLength{ 4 };
	if (name.size() <= kSuffixLength || name.compare(name.size() - kSuffixLength, kSuffixLength, kSuffix) != 0)
	{
		return std::string();
	}
	// NamingConvention has no guide kind token, so the name is swapped as a joint's and the token put back.
	const std::string swapped = NamingConvention::swapSide(name.substr(0, name.size() - kSuffixLength) + "_JNT");
	return swapped.empty() ? swapped : swapped.substr(0, swapped.size() - 4) + kSuffix;
}

int findMirrorSource(const GuideSet& set, const std::string& followerName)
{
	for (std::size_t i = 0; i < set.guides.size(); ++i)
	{
		if (set.guides[i].isMirrored && guideMirrorName(set.guides[i].name) == followerName)
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

std::string guideFreeName(const std::string& name, const std::set<std::string>& taken)
{
	constexpr const char* kSuffix{ "_GDE" };
	constexpr std::size_t kSuffixLength{ 4 };
	if (name.size() <= kSuffixLength || name.compare(name.size() - kSuffixLength, kSuffixLength, kSuffix) != 0)
	{
		return std::string();
	}
	NamingConvention::Name parsed;
	if (!NamingConvention::parse(name.substr(0, name.size() - kSuffixLength) + "_JNT", parsed))
	{
		return std::string();
	}
	for (int index = 0;; ++index)
	{
		parsed.index = index;
		const std::string joint = NamingConvention::format(parsed);
		const std::string candidate = joint.substr(0, joint.size() - 4) + kSuffix;
		if (taken.count(candidate) == 0)
		{
			return candidate;
		}
	}
}

void sortGuides(GuideSet& set)
{
	std::sort(set.guides.begin(), set.guides.end(), [](const Guide& a, const Guide& b)
	{
		return a.name < b.name;
	});
}

void validateGuides(const GuideSet& set, ValidationReport& report, bool hasExternalParent)
{
	std::set<std::string> seen;
	for (const Guide& guide : set.guides)
	{
		const std::string where = "guide '" + guide.name + "'";
		if (guide.name.empty())
		{
			report.addError("guide", "has an empty name");
		}
		else if (!seen.insert(guide.name).second)
		{
			report.addError(where, "is listed twice");
		}
		if (!isValidSideName(guide.side))
		{
			report.addError(where, std::string("side must be one of ") + SideNames::Center + ", " + SideNames::Left + ", " + SideNames::Right);
		}

		if (guide.isMirrored)
		{
			// The Right guide that follows a mirrored guide is named from it and is not in the file, so its name must be free.
			const std::string counterpart = guideMirrorName(guide.name);
			if (guide.side != SideNames::Left || counterpart.empty())
			{
				report.addError(where, "mirror is for a guide on the Left side with a name in the form <name>_##_L_GDE: its Right guide follows it");
			}
			else if (findGuide(set, counterpart) >= 0)
			{
				report.addError(where, "is mirrored, but the guide '" + counterpart + "' its Right side would take is in the file");
			}
		}

		if (guide.kind == GuideKind::Chain && guide.jointCount < 1)
		{
			report.addError(where, "jointCount must be 1 or more");
		}
		if (guide.kind == GuideKind::Chain && guide.placement == GuidePlacement::Curve)
		{
			if (guide.shapeCount < 2)
			{
				report.addError(where, "shapeCount must be 2 or more");
			}
			const std::size_t expectedLengths = guide.jointCount > 1 ? static_cast<std::size_t>(guide.jointCount - 1) : 0;
			const bool isEachPositive = std::all_of(guide.segmentLengths.begin(), guide.segmentLengths.end(), [](double length)
			{
				return length > 0.0;
			});
			if (guide.segmentLengths.size() != expectedLengths || !isEachPositive)
			{
				report.addError(where, "segmentLengths must be " + std::to_string(expectedLengths) + " lengths, each more than 0");
			}
		}
		if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
		{
			const std::size_t expected = static_cast<std::size_t>(guideJointCount(guide));
			const std::set<std::string> distinct(guide.jointNames.begin(), guide.jointNames.end());
			if (guide.jointNames.size() != expected || distinct.size() != expected || distinct.count(std::string()) != 0)
			{
				report.addError(where, "jointNames must be " + std::to_string(expected) + " different names");
			}
		}

		std::set<int> flaggedJoints;
		for (const GuideJointFlags& flags : guide.jointFlags)
		{
			if (flags.joint < 0 || flags.joint >= guideJointCount(guide))
			{
				report.addError(where, "jointFlags names joint " + std::to_string(flags.joint) + ", but the guide makes " + std::to_string(guideJointCount(guide)) + " joints");
			}
			else if (!flaggedJoints.insert(flags.joint).second)
			{
				report.addError(where, "jointFlags names joint " + std::to_string(flags.joint) + " twice");
			}
		}

		const std::vector<std::string> expectedPins = guidePinNames(guide);
		std::vector<std::string> pinNames;
		for (const GuidePin& pin : guide.pins)
		{
			pinNames.push_back(pin.name);
		}
		if (pinNames != expectedPins)
		{
			std::string list;
			for (const std::string& name : expectedPins)
			{
				list += list.empty() ? "" : ", ";
				list += name;
			}
			report.addError(where, std::string("a ") + guideKindName(guide.kind) + " must have exactly the pins " + list);
		}

		if (!guide.parent)
		{
			if (guide.kind == GuideKind::Marker && !hasExternalParent)
			{
				report.addError(where, "a marker needs a parent: the joint it follows");
			}
			continue;
		}
		const int parentIndex = findGuide(set, guide.parent->guide);
		if (parentIndex < 0)
		{
			// The Right guide of a mirrored guide is not in the file, but a guide on the Right may hang from it.
			const int sourceIndex = findMirrorSource(set, guide.parent->guide);
			if (sourceIndex < 0)
			{
				report.addError(where, "parent '" + guide.parent->guide + "' is not a guide in the file");
			}
			else if (guide.side != SideNames::Right || guide.isMirrored)
			{
				report.addError(where, "parent '" + guide.parent->guide + "' is the Right guide of a mirrored guide, so only a guide on the Right that is not mirrored can hang from it");
			}
			else
			{
				const Guide& sourceGuide = set.guides[static_cast<std::size_t>(sourceIndex)];
				if (sourceGuide.kind == GuideKind::Marker)
				{
					report.addError(where, "parent '" + guide.parent->guide + "' is a marker, which has no joint");
				}
				else if (guide.parent->joint != kEndJoint && (guide.parent->joint < 0 || guide.parent->joint >= guideJointCount(sourceGuide)))
				{
					report.addError(where, "parent '" + guide.parent->guide + "' has no joint " + std::to_string(guide.parent->joint));
				}
			}
			continue;
		}
		const Guide& parentGuide = set.guides[static_cast<std::size_t>(parentIndex)];
		if (parentGuide.kind == GuideKind::Marker)
		{
			report.addError(where, "parent '" + parentGuide.name + "' is a marker, which has no joint");
		}
		else if (guide.parent->joint != kEndJoint && (guide.parent->joint < 0 || guide.parent->joint >= guideJointCount(parentGuide)))
		{
			report.addError(where, "parent '" + parentGuide.name + "' has no joint " + std::to_string(guide.parent->joint));
		}
		if (guide.isMirrored && parentGuide.side != SideNames::Center && !parentGuide.isMirrored)
		{
			report.addError(where, "is mirrored, but its parent '" + parentGuide.name + "' is not: the Right guide would hang from a joint on the Left. Mirror the parent too");
		}

		// A parent chain longer than the guide count has gone round.
		const Guide* walker = &guide;
		for (std::size_t steps = 0; walker->parent && steps <= set.guides.size(); ++steps)
		{
			const int next = findGuide(set, walker->parent->guide);
			if (next < 0)
			{
				break;
			}
			walker = &set.guides[static_cast<std::size_t>(next)];
			if (walker == &guide)
			{
				report.addError(where, "is its own ancestor");
				break;
			}
		}
	}
}

std::string serializeGuides(const GuideSet& set)
{
	GuideSet sorted = set;
	sortGuides(sorted);

	std::string out = "{\n";
	out += "    " + keyText(GuideFileKey::FormatVersion) + std::to_string(guideUpdateTable().currentVersion()) + ",\n";
	out += "    " + keyText(GuideFileKey::SkeletonHash) + jsonText(sorted.skeletonHash) + ",\n";
	out += "    " + keyText(GuideFileKey::Scale) + numberText(sorted.scale) + ",\n";
	out += "    " + keyText(GuideFileKey::Guides) + "[";
	for (std::size_t i = 0; i < sorted.guides.size(); ++i)
	{
		const Guide& guide = sorted.guides[i];
		out += i == 0 ? "\n        {" : ",\n        {";
		out += keyText(GuideFileKey::Name) + jsonText(guide.name) + ", ";
		out += keyText(GuideFileKey::Kind) + jsonText(guideKindName(guide.kind)) + ", ";
		out += keyText(GuideFileKey::Side) + jsonText(guide.side) + ", ";
		out += keyText(GuideFileKey::Parent);
		if (guide.parent)
		{
			out += "[" + jsonText(guide.parent->guide) + ", "
				+ (guide.parent->joint == kEndJoint ? jsonText(EndKeyword) : std::to_string(guide.parent->joint)) + "], ";
		}
		else
		{
			out += "null, ";
		}
		out += keyText(GuideFileKey::Mirror) + boolText(guide.isMirrored) + ", ";
		out += keyText(GuideFileKey::Export) + boolText(guide.isExported) + ", ";
		if (guide.kind != GuideKind::Marker)
		{
			out += keyText(GuideFileKey::Skin) + boolText(guide.isSkinned) + ", ";
		}
		if (guide.kind == GuideKind::Chain)
		{
			out += keyText(GuideFileKey::Placement) + jsonText(guidePlacementName(guide.placement)) + ", ";
			out += keyText(GuideFileKey::JointCount) + std::to_string(guide.jointCount) + ", ";
			out += keyText(GuideFileKey::Planar) + boolText(guide.isPlanar) + ", ";
			if (guide.startIndex != 0)
			{
				out += keyText(GuideFileKey::StartIndex) + std::to_string(guide.startIndex) + ", ";
			}
			if (guide.placement == GuidePlacement::Curve)
			{
				out += keyText(GuideFileKey::ShapeCount) + std::to_string(guide.shapeCount) + ", ";
				out += keyText(GuideFileKey::Stretch) + boolText(guide.isStretched) + ", ";
				out += keyText(GuideFileKey::Spacing) + jsonText(guideSpacingName(guide.spacing)) + ", ";
				if (guide.fit != GuideFit::Through)
				{
					out += keyText(GuideFileKey::Fit) + jsonText(guideFitName(guide.fit)) + ", ";
				}
				out += keyText(GuideFileKey::SegmentLengths) + "[";
				for (std::size_t s = 0; s < guide.segmentLengths.size(); ++s)
				{
					out += (s == 0 ? "" : ", ") + numberText(guide.segmentLengths[s]);
				}
				out += "], ";
			}
		}
		if (guide.kind == GuideKind::Limb)
		{
			out += keyText(GuideFileKey::FootJoints) + boolText(guide.hasFootJoints) + ", ";
			out += keyText(GuideFileKey::EndOrient) + jsonText(guideEndOrientName(guide.endOrient)) + ", ";
		}
		if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
		{
			out += keyText(GuideFileKey::JointNames) + nlohmann::json(guide.jointNames).dump() + ", ";
		}
		if (!guide.jointFlags.empty())
		{
			out += keyText(GuideFileKey::JointFlags) + guideJointFlagsText(guide.jointFlags) + ", ";
		}
		out += keyText(GuideFileKey::Pins) + "{";
		for (std::size_t p = 0; p < guide.pins.size(); ++p)
		{
			out += p == 0 ? "" : ", ";
			out += keyText(guide.pins[p].name.c_str()) + "[";
			for (std::size_t v = 0; v < guide.pins[p].matrix.size(); ++v)
			{
				out += v == 0 ? "" : ", ";
				out += numberText(guide.pins[p].matrix[v]);
			}
			out += "]";
		}
		out += "}}";
	}
	out += sorted.guides.empty() ? "]" : "\n    ]";
	out += "\n}\n";
	return out;
}

namespace
{
	bool isMatrix(const nlohmann::json& value)
	{
		return value.is_array() && value.size() == 16 && std::all_of(value.begin(), value.end(), [](const nlohmann::json& v)
		{
			return v.is_number();
		});
	}

	bool readBool(const nlohmann::json& entry, const char* key, const std::string& where, bool& outValue, ValidationReport& report)
	{
		const auto it = entry.find(key);
		if (it == entry.end())
		{
			return true;   // optional keys keep their default
		}
		if (!it->is_boolean())
		{
			report.addError(where + "." + key, "must be true or false");
			return false;
		}
		outValue = it->get<bool>();
		return true;
	}

	void parseParent(const nlohmann::json& value, const std::string& where, std::optional<GuideParent>& outParent, ValidationReport& report)
	{
		if (value.is_null())
		{
			return;
		}
		const bool isEnd = value.is_array() && value.size() == 2 && value[1].is_string() && value[1].get<std::string>() == EndKeyword;
		const bool isIndex = value.is_array() && value.size() == 2 && value[1].is_number_integer();
		if (!isEnd && !isIndex)
		{
			report.addError(where, std::string("must be null or [guide name, joint index or \"") + EndKeyword + "\"]");
			return;
		}
		if (!value[0].is_string())
		{
			report.addError(where, "the guide name must be a string");
			return;
		}
		GuideParent parent;
		parent.guide = value[0].get<std::string>();
		parent.joint = isEnd ? kEndJoint : value[1].get<int>();
		outParent = parent;
	}

	// One entry of "guides". False, with every problem reported, when the guide can't be used.
	bool parseGuide(const nlohmann::json& entry, const std::string& where, Guide& outGuide, ValidationReport& report)
	{
		const std::size_t errorCount = report.errors.size();
		std::optional<GuideKind> kindFound;
		const auto kindIt = entry.is_object() ? entry.find(GuideFileKey::Kind) : entry.end();
		if (entry.is_object() && kindIt != entry.end() && kindIt->is_string())
		{
			for (const GuideKind kind : AllKinds)
			{
				if (kindIt->get<std::string>() == guideKindName(kind))
				{
					kindFound = kind;
				}
			}
		}
		if (!kindFound)
		{
			report.addError(where + "." + GuideFileKey::Kind, "must be one of " + kindList());
			return false;
		}
		Guide guide;
		guide.kind = *kindFound;

		switch (guide.kind)
		{
		case GuideKind::Point:
			RigTemplateValidation::checkKeys(entry, { GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins },
				{ GuideFileKey::Mirror, GuideFileKey::Export, GuideFileKey::Skin, GuideFileKey::JointFlags }, where, report);
			break;
		case GuideKind::Marker:
			guide.isExported = false;
			RigTemplateValidation::checkKeys(entry, { GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins },
				{ GuideFileKey::Mirror, GuideFileKey::Export }, where, report);
			break;
		case GuideKind::Chain:
		{
			// The curve keys are required with placement "curve" and unknown (an error) with "pins".
			const auto placementIt = entry.find(GuideFileKey::Placement);
			const bool isCurve = placementIt != entry.end() && *placementIt == guidePlacementName(GuidePlacement::Curve);
			if (isCurve)
			{
				RigTemplateValidation::checkKeys(entry,
					{ GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins, GuideFileKey::Placement,
						GuideFileKey::JointCount, GuideFileKey::Planar, GuideFileKey::ShapeCount, GuideFileKey::Stretch, GuideFileKey::Spacing,
						GuideFileKey::SegmentLengths },
					{ GuideFileKey::Mirror, GuideFileKey::Export, GuideFileKey::Skin, GuideFileKey::StartIndex, GuideFileKey::JointFlags, GuideFileKey::Fit }, where, report);
			}
			else
			{
				RigTemplateValidation::checkKeys(entry,
					{ GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins, GuideFileKey::Placement,
						GuideFileKey::JointCount, GuideFileKey::Planar },
					{ GuideFileKey::Mirror, GuideFileKey::Export, GuideFileKey::Skin, GuideFileKey::StartIndex, GuideFileKey::JointFlags }, where, report);
			}
			break;
		}
		case GuideKind::Limb:
			RigTemplateValidation::checkKeys(entry,
				{ GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins, GuideFileKey::FootJoints,
					GuideFileKey::EndOrient, GuideFileKey::JointNames },
				{ GuideFileKey::Mirror, GuideFileKey::Export, GuideFileKey::Skin, GuideFileKey::JointFlags }, where, report);
			break;
		case GuideKind::Aim:
			RigTemplateValidation::checkKeys(entry,
				{ GuideFileKey::Name, GuideFileKey::Kind, GuideFileKey::Side, GuideFileKey::Parent, GuideFileKey::Pins, GuideFileKey::JointNames },
				{ GuideFileKey::Mirror, GuideFileKey::Export, GuideFileKey::Skin, GuideFileKey::JointFlags }, where, report);
			break;
		}
		if (report.errors.size() != errorCount)
		{
			return false;
		}
		const auto path = [&where](const char* key)
		{
			return where + "." + key;
		};

		const nlohmann::json& name = entry.at(GuideFileKey::Name);
		const nlohmann::json& side = entry.at(GuideFileKey::Side);
		if (!name.is_string() || name.get<std::string>().empty())
		{
			report.addError(path(GuideFileKey::Name), "must be a non-empty string");
		}
		else
		{
			guide.name = name.get<std::string>();
		}
		if (!side.is_string())
		{
			report.addError(path(GuideFileKey::Side), "must be a string");
		}
		else
		{
			guide.side = side.get<std::string>();
		}
		parseParent(entry.at(GuideFileKey::Parent), path(GuideFileKey::Parent), guide.parent, report);
		readBool(entry, GuideFileKey::Mirror, where, guide.isMirrored, report);
		readBool(entry, GuideFileKey::Export, where, guide.isExported, report);
		readBool(entry, GuideFileKey::Skin, where, guide.isSkinned, report);
		const auto flagsIt = entry.find(GuideFileKey::JointFlags);
		if (flagsIt != entry.end())
		{
			parseJointFlags(*flagsIt, path(GuideFileKey::JointFlags), guide.jointFlags, report);
		}

		if (guide.kind == GuideKind::Chain)
		{
			const nlohmann::json& placement = entry.at(GuideFileKey::Placement);
			if (placement == guidePlacementName(GuidePlacement::Pins))
			{
				guide.placement = GuidePlacement::Pins;
			}
			else if (placement == guidePlacementName(GuidePlacement::Curve))
			{
				guide.placement = GuidePlacement::Curve;
			}
			else
			{
				report.addError(path(GuideFileKey::Placement), std::string("must be \"") + guidePlacementName(GuidePlacement::Pins) + "\" or \""
					+ guidePlacementName(GuidePlacement::Curve) + "\"");
			}
			const nlohmann::json& count = entry.at(GuideFileKey::JointCount);
			if (!count.is_number_integer() || count.get<int>() < 1)
			{
				report.addError(path(GuideFileKey::JointCount), "must be a whole number, 1 or more");
			}
			else
			{
				guide.jointCount = count.get<int>();
			}
			const nlohmann::json& planar = entry.at(GuideFileKey::Planar);
			if (!planar.is_boolean())
			{
				report.addError(path(GuideFileKey::Planar), "must be true or false");
			}
			else
			{
				guide.isPlanar = planar.get<bool>();
			}
			const auto startIt = entry.find(GuideFileKey::StartIndex);
			if (startIt != entry.end())
			{
				if (!startIt->is_number_integer() || startIt->get<int>() < 0)
				{
					report.addError(path(GuideFileKey::StartIndex), "must be a whole number, 0 or more");
				}
				else
				{
					guide.startIndex = startIt->get<int>();
				}
			}
			if (guide.placement == GuidePlacement::Curve)
			{
				const nlohmann::json& shapeCount = entry.at(GuideFileKey::ShapeCount);
				if (!shapeCount.is_number_integer() || shapeCount.get<int>() < 2)
				{
					report.addError(path(GuideFileKey::ShapeCount), "must be a whole number, 2 or more");
				}
				else
				{
					guide.shapeCount = shapeCount.get<int>();
				}
				const nlohmann::json& stretch = entry.at(GuideFileKey::Stretch);
				if (!stretch.is_boolean())
				{
					report.addError(path(GuideFileKey::Stretch), "must be true or false");
				}
				else
				{
					guide.isStretched = stretch.get<bool>();
				}
				const nlohmann::json& spacing = entry.at(GuideFileKey::Spacing);
				if (spacing == guideSpacingName(GuideSpacing::Even))
				{
					guide.spacing = GuideSpacing::Even;
				}
				else if (spacing == guideSpacingName(GuideSpacing::Ends))
				{
					guide.spacing = GuideSpacing::Ends;
				}
				else
				{
					report.addError(path(GuideFileKey::Spacing), std::string("must be \"") + guideSpacingName(GuideSpacing::Even) + "\" or \""
						+ guideSpacingName(GuideSpacing::Ends) + "\"");
				}
				const auto fitIt = entry.find(GuideFileKey::Fit);
				if (fitIt != entry.end())
				{
					if (*fitIt == guideFitName(GuideFit::Cv))
					{
						guide.fit = GuideFit::Cv;
					}
					else if (*fitIt != guideFitName(GuideFit::Through))
					{
						report.addError(path(GuideFileKey::Fit), std::string("must be \"") + guideFitName(GuideFit::Through) + "\" or \""
							+ guideFitName(GuideFit::Cv) + "\"");
					}
				}
				const nlohmann::json& lengths = entry.at(GuideFileKey::SegmentLengths);
				if (!lengths.is_array() || !std::all_of(lengths.begin(), lengths.end(), [](const nlohmann::json& n)
					{
						return n.is_number();
					}))
				{
					report.addError(path(GuideFileKey::SegmentLengths), "must be a list of numbers");
				}
				else
				{
					guide.segmentLengths = lengths.get<std::vector<double>>();
				}
			}
		}
		if (guide.kind == GuideKind::Limb)
		{
			const nlohmann::json& foot = entry.at(GuideFileKey::FootJoints);
			if (!foot.is_boolean())
			{
				report.addError(path(GuideFileKey::FootJoints), "must be true or false");
			}
			else
			{
				guide.hasFootJoints = foot.get<bool>();
			}
			const nlohmann::json& endOrient = entry.at(GuideFileKey::EndOrient);
			if (endOrient == guideEndOrientName(GuideEndOrient::Plane))
			{
				guide.endOrient = GuideEndOrient::Plane;
			}
			else if (endOrient == guideEndOrientName(GuideEndOrient::Pin))
			{
				guide.endOrient = GuideEndOrient::Pin;
			}
			else
			{
				report.addError(path(GuideFileKey::EndOrient), std::string("must be \"") + guideEndOrientName(GuideEndOrient::Plane) + "\" or \""
					+ guideEndOrientName(GuideEndOrient::Pin) + "\"");
			}
		}
		if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
		{
			const nlohmann::json& names = entry.at(GuideFileKey::JointNames);
			if (!names.is_array() || !std::all_of(names.begin(), names.end(), [](const nlohmann::json& n)
				{
					return n.is_string();
				}))
			{
				report.addError(path(GuideFileKey::JointNames), "must be a list of strings");
			}
			else
			{
				guide.jointNames = names.get<std::vector<std::string>>();
			}
		}

		// The pins come last: which ones a guide needs depends on its kind, jointCount and footJoints.
		const nlohmann::json& pins = entry.at(GuideFileKey::Pins);
		if (!pins.is_object())
		{
			report.addError(path(GuideFileKey::Pins), "must be an object of pin names to 16 numbers");
		}
		else
		{
			const std::vector<std::string> expected = guidePinNames(guide);
			for (const std::string& pinName : expected)
			{
				const auto it = pins.find(pinName);
				if (it == pins.end() || !isMatrix(*it))
				{
					report.addError(path(GuideFileKey::Pins) + "." + pinName, it == pins.end() ? "is missing" : "must be 16 numbers");
					continue;
				}
				GuidePin pin;
				pin.name = pinName;
				for (std::size_t v = 0; v < pin.matrix.size(); ++v)
				{
					pin.matrix[v] = (*it)[v].get<double>();
				}
				guide.pins.push_back(pin);
			}
			for (const auto& [pinName, value] : pins.items())
			{
				if (std::find(expected.begin(), expected.end(), pinName) == expected.end())
				{
					report.addError(path(GuideFileKey::Pins) + "." + pinName, "is not a pin of a " + std::string(guideKindName(guide.kind)));
				}
			}
		}

		if (report.errors.size() != errorCount)
		{
			return false;
		}
		outGuide = std::move(guide);
		return true;
	}
}

void deserializeGuides(const std::string& text, GuideSet& outSet, ValidationReport& report)
{
	const std::string where = "guides file";
	nlohmann::json file;
	try
	{
		file = nlohmann::json::parse(text);
	}
	catch (const nlohmann::json::exception& e)
	{
		report.addError(where, e.what());
		return;
	}

	const auto path = [&where](const char* key)
	{
		return where + "." + key;
	};

	// The update steps run before the key check, so the check sees the current shape.
	if (!file.is_object() || !file.contains(GuideFileKey::FormatVersion))
	{
		report.addError(where, std::string("must be a JSON object with ") + GuideFileKey::FormatVersion);
		return;
	}
	const nlohmann::json& version = file.at(GuideFileKey::FormatVersion);
	if (!version.is_number_integer())
	{
		report.addError(path(GuideFileKey::FormatVersion), "must be a whole number, not " + version.dump());
		return;
	}
	if (!FormatUpdate::runUpdates(guideUpdateTable(), version.get<int>(), file, path(GuideFileKey::FormatVersion), report))
	{
		return;
	}

	const std::size_t errorCount = report.errors.size();
	RigTemplateValidation::checkKeys(file,
		{ GuideFileKey::FormatVersion, GuideFileKey::SkeletonHash, GuideFileKey::Scale, GuideFileKey::Guides }, {}, where, report);
	if (report.errors.size() != errorCount)
	{
		return;
	}

	GuideSet set;
	const nlohmann::json& hash = file.at(GuideFileKey::SkeletonHash);
	if (!hash.is_string())
	{
		report.addError(path(GuideFileKey::SkeletonHash), "must be a string");
	}
	else
	{
		set.skeletonHash = hash.get<std::string>();
	}
	const nlohmann::json& scale = file.at(GuideFileKey::Scale);
	if (!scale.is_number() || !(scale.get<double>() > 0.0))
	{
		report.addError(path(GuideFileKey::Scale), "must be a number above 0");
	}
	else
	{
		set.scale = scale.get<double>();
	}

	const nlohmann::json& guides = file.at(GuideFileKey::Guides);
	const std::string guidesPath = path(GuideFileKey::Guides);
	if (!guides.is_array())
	{
		report.addError(guidesPath, "must be a list of guides");
		return;
	}
	for (std::size_t i = 0; i < guides.size(); ++i)
	{
		Guide guide;
		if (parseGuide(guides[i], guidesPath + "[" + std::to_string(i) + "]", guide, report))
		{
			set.guides.push_back(std::move(guide));
		}
	}
	if (report.errors.size() != errorCount)
	{
		return;
	}

	validateGuides(set, report);
	if (report.errors.size() != errorCount)
	{
		return;
	}
	sortGuides(set);
	outSet = std::move(set);
}

bool extractGuides(const GuideSet& source, const std::vector<std::string>& names, GuideSet& outSet, ValidationReport& report)
{
	const std::size_t errorCount = report.errors.size();
	std::set<std::string> wanted(names.begin(), names.end());
	for (const std::string& name : names)
	{
		if (findGuide(source, name) < 0)
		{
			report.addError("guides file", "has no guide '" + name + "'");
		}
	}
	if (report.errors.size() != errorCount)
	{
		return false;
	}

	GuideSet set;
	set.scale = source.scale;
	set.skeletonHash = source.skeletonHash;
	for (const Guide& guide : source.guides)
	{
		if (!wanted.empty() && wanted.count(guide.name) == 0)
		{
			continue;
		}
		set.guides.push_back(guide);
		if (set.guides.back().parent && !wanted.empty() && wanted.count(set.guides.back().parent->guide) == 0)
		{
			set.guides.back().parent.reset();
		}
	}
	outSet = std::move(set);
	return true;
}
