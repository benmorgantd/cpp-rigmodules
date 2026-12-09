#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What a guide set makes (design/skeleton-guides.md sections 4 and 5): every joint and marker's place and orientation, from
// the guides' pins alone. The rules are the skeleton convention, so every guided skeleton is oriented alike:
//   1. X points down the chain, toward the child. 2. Z is the bend axis.
//   3. A planar chain (a finger, a limb to its toe tip) has a full frame on its first joint and bends on Z only after it:
//      every later joint's jointOrient is a turn about Z, so the chain lies in the first joint's XY plane. A limb's end
//      joint may break the plane (endOrient pin), and the joints after it bend on Z in the end joint's plane.
//   4. The pole, or a chain's up side, is the joints' -Y side. 5. A root Center guide's first pin lies on X = 0; its other pins are free, so a turned guide stays in one piece.
//   6. A Right joint is its Left source reflected across X = 0 with all three axes then negated (mirrorBehaviour), so the
//      same rotate values pose both sides mirror-wise and X points up the chain on the right.
//   7. A leaf joint (no joint hangs under it anywhere in the set) has a zero jointOrient: it copies its parent's rotation.
//   8. Joint output is orthonormal, unit scale, no shear. Scale only moves positions.
//   10. A marker takes its pin's frame.
// A non-leaf last joint with nothing in its own guide to aim at keeps the rotation of the joint before it: it can't aim at
// a child guide, because that guide's pins hang under this joint and would move with it.
//
// Matrices are row-major with row vectors (VectorMath.h). A Right guide is solved by mirroring its pins into Left space with
// mirrorBehaviour, applying the Left rules and mirroring the joints back, so a Right guide's pin frames mean what they say:
// a Right point or marker takes its pin's frame as it is.

#include "GuideFile.h"
#include "VectorMath.h"

#include <array>
#include <optional>
#include <vector>

struct ValidationReport;

namespace GuideSolve
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	// A joint of the solved set: the guide's index in GuideSet::guides and the joint's index in its guide. guide -1 is none.
	struct JointRef
	{
		int guide = -1;
		int joint = -1;
	};

	struct SolvedJoint
	{
		JointRef parent;   // none for a joint under the set's root
		Mat4 world;        // orthonormal, unit scale
		Mat4 local;        // relative to the parent joint (the world matrix when there is none): the rest a skeleton file stores
		Vec3 jointOrient;  // degrees, Rx * Ry * Rz of local's rotation. rotate is zero at rest
	};

	struct SolvedMarker
	{
		JointRef joint;   // the joint it follows
		Mat4 world;
		Mat4 offsetLocal; // world relative to the joint's world, what a marker file stores
	};

	// What one guide makes: its joints in order, or for a marker its one marker.
	struct SolvedGuide
	{
		std::vector<SolvedJoint> joints;
		std::optional<SolvedMarker> marker;
	};

	// Solves every guide, outGuides aligned with set.guides. False when the set is invalid (validateGuides' errors go into
	// the report) or nothing can be solved. A guide that is merely awkward still solves, and the report gets a warning
	// naming it: a Center pin off X = 0 (projected), a planar chain or limb pin off its plane (projected), two pins in the same
	// place, a pole on the line from start to end (the start pin's -Y stands in for it).
	bool solve(const GuideSet& set, std::vector<SolvedGuide>& outGuides, ValidationReport& report);

	// Solves one guide from its pins' world frames, for a node that has them from the scene. pinWorlds are aligned with
	// guide.pins and carry the guide's scale; parentWorld is the joint the guide hangs from (null for none, a marker needs
	// one); jointHasChild is per joint, true when another guide hangs under it (rule 7). The result is the same one solve()
	// gives that guide. Joint refs are not filled in except inside the guide: joint j's parent is {0, j - 1}, and the first
	// joint's and a marker's are left as none. Warnings go into the report.
	SolvedGuide solveGuideFromWorlds(
		const Guide& guide,
		const std::vector<Mat4>& pinWorlds,
		const Mat4* parentWorld,
		const std::vector<char>& jointHasChild,
		ValidationReport& report
	);

	// The matrices a guide file stores for pins at these world frames (aligned with guide.pins, scale included): the inverse of
	// the composition solve() makes from a file's pins. socket is the frame the first pin sits under, scale included: the
	// parent joint's world with the scale of the guides above carried along. guide.pins must be named.
	std::vector<std::array<double, 16>> pinMatricesFromWorlds(const Guide& guide, const std::vector<Mat4>& pinWorlds, const Mat4& socket);

	// A limb's plane frame, from the world frames of its start, end and pole pins: origin at start, X toward end, Y on the side
	// away from the pole (the joints' Y), Z = X x Y. Orthonormal, with no scale. The limb's mid, ball and toeTip pins are stored
	// relative to it (scaled by the guide's scale), so they roll with the plane when the pole moves. It does not read the mid
	// pin, so the scene can feed it to the node those pins hang under without a loop.
	Mat4 limbPlaneFrame(const Mat4& start, const Mat4& end, const Mat4& pole);

	// Rule 6: the frame reflected across X = 0 with its three axes then negated. Its own inverse.
	Mat4 mirrorBehaviour(const Mat4& frame);

	// How far a joint is from bending on Z only: the X and Y angles, in degrees, of its local orientation. Both are zero for
	// a joint that bends on Z only.
	struct Planarity
	{
		double xDegrees = 0.0;
		double yDegrees = 0.0;
	};

	// localOrientation is the joint's rest relative to its parent (an orthonormal rotation, any translation is ignored). Works
	// on any skeleton, guided or not.
	Planarity planarity(const Mat4& localOrientation);
}
