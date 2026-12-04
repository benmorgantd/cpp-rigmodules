#include "GuideBuild.h"
#include "GuideSolve.h"
#include "NamingConvention.h"
#include "RigTemplateValidation.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace
{
	using GuideSolve::JointRef;
	using GuideSolve::Mat4;

	std::array<double, 16> toArray(const Mat4& matrix)
	{
		std::array<double, 16> result;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				result[static_cast<std::size_t>(4 * r + c)] = matrix.m[r][c];
			}
		}
		return result;
	}

	// The guide's name without its index, side and kind: "spine" for spine_00_M_GDE.
	std::string guideBase(const std::string& guideName)
	{
		return guideName.substr(0, guideName.find('_'));
	}

	std::string indexedUsage(const std::string& base, int index)
	{
		std::string digits = std::to_string(index);
		if (digits.size() < 2)
		{
			digits.insert(0, 2 - digits.size(), '0');
		}
		return base + "_" + digits;
	}

	// The usage and name each joint of a guide takes, or an error.
	bool nameJoints(const Guide& guide, std::vector<std::string>& outUsages, std::vector<std::string>& outBases, std::vector<int>& outIndices, std::string& outError)
	{
		const std::string base = guideBase(guide.name);
		const int count = guideJointCount(guide);
		for (int j = 0; j < count; ++j)
		{
			std::string usage;
			std::string jointBase = base;
			int index = 0;
			if (guide.kind == GuideKind::Chain)
			{
				usage = indexedUsage(base, guide.startIndex + j);
				index = guide.startIndex + j;
			}
			else if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
			{
				jointBase = guide.jointNames[static_cast<std::size_t>(j)];
				usage = jointBase;
			}
			else
			{
				usage = base;
			}
			if (!NamingConvention::isValidBase(jointBase))
			{
				outError = "'" + jointBase + "' is not a joint name in the convention (a lowercase letter, then letters and digits, no underscore)";
				return false;
			}
			outUsages.push_back(usage);
			outBases.push_back(jointBase);
			outIndices.push_back(index);
		}
		return true;
	}

	double largestDifference(const std::array<double, 16>& a, const std::array<double, 16>& b)
	{
		double largest = 0.0;
		for (std::size_t i = 0; i < 16; ++i)
		{
			largest = std::max(largest, std::abs(a[i] - b[i]));
		}
		return largest;
	}

	bool sameSelector(const SkeletonJoint& a, const SkeletonJoint& b)
	{
		return a.hasParent == b.hasParent && (!a.hasParent || (a.parent.side == b.parent.side && a.parent.usage == b.parent.usage));
	}
}

bool GuideBuild::build(const GuideSet& set, Built& outBuilt, ValidationReport& report)
{
	std::vector<GuideSolve::SolvedGuide> solved;
	if (!GuideSolve::solve(set, solved, report))
	{
		return false;
	}

	const std::size_t errorCount = report.errors.size();
	// Each guide's joints' (side, usage), so a parent reference becomes a selector.
	std::vector<std::vector<JointSelector>> selectors(set.guides.size());
	Built built;
	std::map<std::pair<std::string, std::string>, std::string> jointOwners;
	for (std::size_t g = 0; g < set.guides.size(); ++g)
	{
		const Guide& guide = set.guides[g];
		if (guide.kind == GuideKind::Marker)
		{
			continue;
		}
		std::vector<std::string> usages;
		std::vector<std::string> bases;
		std::vector<int> indices;
		std::string error;
		if (!nameJoints(guide, usages, bases, indices, error))
		{
			report.addError(guide.name, error);
			continue;
		}
		for (std::size_t j = 0; j < usages.size(); ++j)
		{
			selectors[g].push_back({ guide.side, usages[j] });
			const auto inserted = jointOwners.emplace(std::make_pair(guide.side, usages[j]), guide.name);
			if (!inserted.second)
			{
				report.addError(guide.name, "makes the joint [" + guide.side + ", " + usages[j] + "] that " + inserted.first->second
					+ " makes too. Rename one of the guides, or give one a different side");
			}
		}
	}
	if (report.errors.size() != errorCount)
	{
		return false;
	}

	std::map<std::pair<std::string, std::string>, std::string> markerOwners;
	int rootCount = 0;
	for (std::size_t g = 0; g < set.guides.size(); ++g)
	{
		const Guide& guide = set.guides[g];
		const GuideSolve::SolvedGuide& solvedGuide = solved[g];
		if (guide.kind == GuideKind::Marker)
		{
			const std::string base = guideBase(guide.name);
			Marker marker;
			NamingConvention::Name name{ base, 0, guide.side, NamingConvention::Kind::Marker };
			if (!NamingConvention::isValidBase(base))
			{
				report.addError(guide.name, "'" + base + "' is not a marker name in the convention");
				continue;
			}
			marker.name = NamingConvention::format(name);
			marker.markup = { guide.side, base };
			const JointRef joint = solvedGuide.marker->joint;
			marker.joint = selectors[static_cast<std::size_t>(joint.guide)][static_cast<std::size_t>(joint.joint)];
			marker.isExported = guide.isExported;
			marker.offsetLocal = toArray(solvedGuide.marker->offsetLocal);
			const auto inserted = markerOwners.emplace(std::make_pair(guide.side, base), guide.name);
			if (!inserted.second)
			{
				report.addError(guide.name, "makes the marker [" + guide.side + ", " + base + "] that " + inserted.first->second + " makes too");
				continue;
			}
			built.markers.markers.push_back(marker);
			continue;
		}

		std::vector<std::string> usages;
		std::vector<std::string> bases;
		std::vector<int> indices;
		std::string error;
		nameJoints(guide, usages, bases, indices, error);
		for (std::size_t j = 0; j < usages.size(); ++j)
		{
			SkeletonJoint joint;
			joint.markup.usage = usages[j];
			joint.markup.side = guide.side;
			// An aim's target and up joints only steer the Aim module, so they stay out of the export.
			joint.markup.isExported = guide.isExported && (guide.kind != GuideKind::Aim || j == 0);
			joint.markup.isSkinned = guide.isSkinned && (guide.kind != GuideKind::Aim || j == 0);
			joint.name = NamingConvention::format({ bases[j], indices[j], guide.side, NamingConvention::Kind::Joint });
			const JointRef parent = solvedGuide.joints[j].parent;
			if (j > 0)
			{
				joint.hasParent = true;
				joint.parent = selectors[g][static_cast<std::size_t>(parent.joint)];
			}
			else if (parent.guide >= 0)
			{
				joint.hasParent = true;
				joint.parent = selectors[static_cast<std::size_t>(parent.guide)][static_cast<std::size_t>(parent.joint)];
			}
			else
			{
				++rootCount;
			}
			joint.restLocal = toArray(solvedGuide.joints[j].local);
			built.skeleton.joints.push_back(joint);
		}
	}
	if (report.errors.size() != errorCount)
	{
		return false;
	}
	if (rootCount > 1)
	{
		report.addWarning("guides", std::to_string(rootCount) + " guides hang from the set's root, so the skeleton has " + std::to_string(rootCount)
			+ " root joints. A rig build takes one: hang the others under a guide joint");
	}
	outBuilt = std::move(built);
	return true;
}

GuideBuild::Changes GuideBuild::compareSkeletons(const Skeleton& existing, const Skeleton& guided, double tolerance)
{
	Changes changes;
	std::map<std::string, const SkeletonJoint*> existingByName;
	for (const SkeletonJoint& joint : existing.joints)
	{
		existingByName[joint.name] = &joint;
	}
	std::set<std::string> guidedNames;
	for (const SkeletonJoint& joint : guided.joints)
	{
		guidedNames.insert(joint.name);
		const auto found = existingByName.find(joint.name);
		if (found == existingByName.end())
		{
			changes.created.push_back(joint.name);
			continue;
		}
		const SkeletonJoint& current = *found->second;
		if (largestDifference(current.restLocal, joint.restLocal) > tolerance)
		{
			changes.moved.push_back(joint.name);
		}
		else if (!sameSelector(current, joint) || current.markup.side != joint.markup.side || current.markup.usage != joint.markup.usage
			|| current.markup.isExported != joint.markup.isExported || current.markup.isSkinned != joint.markup.isSkinned
			|| current.rotateOrder != joint.rotateOrder)
		{
			changes.changed.push_back(joint.name);
		}
	}
	for (const SkeletonJoint& joint : existing.joints)
	{
		if (guidedNames.count(joint.name) == 0)
		{
			changes.unguided.push_back(joint.name);
		}
	}
	return changes;
}
