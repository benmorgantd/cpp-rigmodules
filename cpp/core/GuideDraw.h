#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What a guide draws beyond its joints (design/skeleton-guides.md section 8), as plain primitives in world space: the bones'
// parents, the bend plane, the pole line, the roll arrow, a marker's frame and a warning ring. The rigDraw node draws them
// and knows nothing of guides, so a rig can use it for its own debug drawing.

#include "GuideFile.h"
#include "GuideSolve.h"
#include "VectorMath.h"

#include <vector>

namespace GuideDraw
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	struct Primitives
	{
		// One frame per joint of the guide, or the marker's frame. A frame draws its axes and, unless frameAxesOnly, a sphere
		// and a bone from its parent frame (an index into the frames, -1 for none).
		std::vector<Mat4> frames;
		std::vector<int> frameParents;
		std::vector<char> frameAxesOnly;

		// Segment ends in pairs, and one colour (r, g, b in 0 to 1) per segment.
		std::vector<Vec3> lineEnds;
		std::vector<Vec3> lineColors;

		// Flat polygons: planeSizes[i] points of planePoints, in order.
		std::vector<Vec3> planePoints;
		std::vector<int> planeSizes;

		// A ring at each point, with its colour.
		std::vector<Vec3> ringPoints;
		std::vector<Vec3> ringColors;
	};

	// The primitives of one solved guide. pinWorlds are aligned with guide.pins, as the solver reads them. hasWarnings rings
	// the first pin in red: the solver's warnings are text, so the ring says which guide to read the text of.
	Primitives build(const Guide& guide, const std::vector<Mat4>& pinWorlds, const GuideSolve::SolvedGuide& solved, bool hasWarnings);
}
