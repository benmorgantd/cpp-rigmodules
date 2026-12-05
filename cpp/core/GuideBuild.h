#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What a guide set makes as files (design/skeleton-guides.md sections 10 and 11): the skeleton and the marker set its guides
// describe, named, marked, parented and at rest. The plugin layer turns them into joints and locators.

#include "GuideFile.h"
#include "MarkerFile.h"
#include "SkeletonFile.h"

#include <string>
#include <vector>

struct ValidationReport;

namespace GuideBuild
{
	struct Built
	{
		Skeleton skeleton;   // one joint per guide joint, in guide order
		MarkerSet markers;   // one marker per marker guide
	};

	// Solves the set and names every joint and marker by the rules of section 10: a chain's joints are <name>_00 to
	// <name>_<n-1>, a limb's are its jointNames, a point and a marker take the guide's name. The joint a guide's first joint
	// hangs from is its parent, and a marker follows the joint it is parented under. Every joint is exported and skinned as its
	// guide says, a marker is exported as its guide says.
	// False, with every problem in report, when the set is invalid or two joints (or two markers) share a (side, usage), which
	// would make a bad skeleton. A set with more than one root joint is a warning: it is a skeleton the rig build rejects, but
	// the guides stay light.
	bool build(const GuideSet& set, Built& outBuilt, ValidationReport& report);

	// How a skeleton already in a scene differs from the one the guides make, joints matched by name.
	struct Changes
	{
		std::vector<std::string> created;     // a guide joint the scene has none named
		std::vector<std::string> moved;       // its rest differs by more than the tolerance
		std::vector<std::string> changed;     // its parent, markup, rotate order, export or skin differs
		std::vector<std::string> unguided;    // in the scene, and no guide makes it
	};

	// tolerance is the largest difference in any of a joint's 16 rest values that still counts as the same rest, in scene units.
	Changes compareSkeletons(const Skeleton& existing, const Skeleton& guided, double tolerance);
}
