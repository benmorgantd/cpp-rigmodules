#include "GuideSolve.h"
#include "Constants.h"
#include "GuideCurve.h"
#include "RigTemplateValidation.h"

#include <cmath>
#include <string>

namespace GuideSolve
{
	using namespace VectorMath;

	namespace
	{
		// Scene units. A pin this far from its plane, or two pins this close, is worth a warning.
		constexpr double PlaneTolerance{ 1.0e-3 };
		constexpr double CoincidentTolerance{ 1.0e-6 };
		// sin of the angle between the start-to-end line and the pole below which the pole has no side.
		constexpr double StraightPoleSine{ 1.0e-6 };

		// The frame with its axes made orthonormal: X kept, Y made perpendicular to it, Z = X x Y. Scale and shear go.
		Mat4 orthonormalFrame(const Mat4& a)
		{
			const Vec3 x = normalized(row(a, 0), { 1.0, 0.0, 0.0 });
			const Vec3 yRaw = row(a, 1);
			const Vec3 y = normalized(sub(yRaw, scale(x, dot(yRaw, x))), anyPerpendicular(x));
			return makeFrame(x, y, cross(x, y), origin(a));
		}

		Mat4 withOrigin(const Mat4& frame, const Vec3& o)
		{
			return makeFrame(row(frame, 0), row(frame, 1), row(frame, 2), o);
		}

		Mat4 scaledFrame(const Mat4& frame, double s)
		{
			return makeFrame(VectorMath::scale(row(frame, 0), s), VectorMath::scale(row(frame, 1), s), VectorMath::scale(row(frame, 2), s), origin(frame));
		}

		Vec3 projectOntoPlane(const Vec3& p, const Vec3& planeOrigin, const Vec3& normal)
		{
			return sub(p, VectorMath::scale(normal, dot(sub(p, planeOrigin), normal)));
		}

		// Which way a limb's pole is, and the normal of the plane through start, end and pole. A pole on the line from start to
		// end has no side, so the start pin's -Y stands in for it, and failing that any perpendicular.
		struct LimbSide
		{
			Vec3 poleDirection;
			Vec3 normal;
			bool isStraight = false;
		};

		LimbSide limbSide(const Vec3& start, const Vec3& end, const Vec3& pole, const Mat4& startPin)
		{
			LimbSide side;
			const Vec3 axis = sub(end, start);
			side.poleDirection = sub(pole, start);
			side.normal = cross(axis, side.poleDirection);
			if (length(side.normal) <= StraightPoleSine * length(axis) * length(side.poleDirection) || length(side.normal) < kTiny)
			{
				side.isStraight = true;
				side.poleDirection = VectorMath::scale(normalized(row(startPin, 1), { 0.0, 1.0, 0.0 }), -1.0);
				side.normal = cross(axis, side.poleDirection);
				if (length(side.normal) < kTiny)
				{
					side.poleDirection = anyPerpendicular(axis);
					side.normal = cross(axis, side.poleDirection);
				}
			}
			return side;
		}

		// base turned by `radians` about its own X, at its own origin: a joint's roll.
		Mat4 rolledFrame(const Mat4& base, double radians)
		{
			const double c = std::cos(radians);
			const double s = std::sin(radians);
			const Vec3 y = add(VectorMath::scale(row(base, 1), c), VectorMath::scale(row(base, 2), s));
			const Vec3 z = add(VectorMath::scale(row(base, 1), -s), VectorMath::scale(row(base, 2), c));
			return makeFrame(row(base, 0), y, z, origin(base));
		}

		// The turn about X that a joint roll pin has over the shared roll pin, both in world space.
		double rollOffset(const Mat4& jointRoll, const Mat4& sharedRoll)
		{
			const Mat4 local = multiply(jointRoll, inverseAffine(sharedRoll));
			const Vec3 y = row(local, 1);
			return std::atan2(y.z, y.y);
		}

		// base turned by `radians` about its own Z, at `o`: the bend of a planar chain.
		Mat4 bendFrame(const Mat4& base, double radians, const Vec3& o)
		{
			const double c = std::cos(radians);
			const double s = std::sin(radians);
			const Vec3 x = add(VectorMath::scale(row(base, 0), c), VectorMath::scale(row(base, 1), s));
			const Vec3 y = add(VectorMath::scale(row(base, 0), -s), VectorMath::scale(row(base, 1), c));
			return makeFrame(x, y, row(base, 2), o);
		}

		// The angle about base's Z that takes its X axis to the direction d (d is in the XY plane, or projected onto it).
		double bendAngle(const Mat4& base, const Vec3& d)
		{
			return std::atan2(dot(d, row(base, 1)), dot(d, row(base, 0)));
		}

		// One guide from its pin worlds: the rules of the header, with no idea where the pins came from.
		class PinSolver
		{
		public:
			explicit PinSolver(ValidationReport& validationReport)
				: report(validationReport)
			{
			}

			// pins are world frames aligned with guide.pins (scale included). parentWorld is the joint the guide hangs
			// from, null for none. hasChild is per joint of this guide: some other guide hangs under it. The first
			// joint's parent ref is left for the caller, a later joint's is {guideIndex, previous joint}.
			SolvedGuide solve(const Guide& guide, std::vector<Mat4> pins, const Mat4* parentWorld, const std::vector<char>& hasChild, int guideIndex)
			{
				// Only a Center guide's first pin, its root, is held to the world's X = 0 plane, and only when the guide hangs from no
				// other guide. The other pins are placed in the first pin's frame (and a hanging guide in its parent's), so turning the
				// root, or a parent such as a pelvis, carries them off the plane on purpose: projecting them would flatten a rotated
				// guide and its curve instead of turning it as one piece.
				// (The scene node passes the set root as parentWorld for a root guide, so the guide's own parent says which it is.)
				const bool onPlane = guide.side == SideNames::Center && !guide.parent;
				for (std::size_t p = 0; p < pins.size(); ++p)
				{
					if (onPlane && p == 0)
					{
						if (std::fabs(pins[p].m[3][0]) > PlaneTolerance)
						{
							warn(guide, "pin '" + guide.pins[p].name + "' is off the X = 0 plane and is projected onto it");
						}
						pins[p].m[3][0] = 0.0;
					}
					if (guide.side == SideNames::Right)
					{
						pins[p] = mirrorBehaviour(pins[p]);
					}
				}

				std::vector<Mat4> worlds;
				switch (guide.kind)
				{
				case GuideKind::Point:
				case GuideKind::Marker:
					worlds = { orthonormalFrame(pins[0]) };
					break;
				case GuideKind::Chain:
					worlds = solveChain(guide, pins);
					break;
				case GuideKind::Limb:
					worlds = solveLimb(guide, pins);
					break;
				case GuideKind::Aim:
					worlds = solveAim(guide, pins);
					break;
				}
				if (guide.side == SideNames::Right)
				{
					for (Mat4& world : worlds)
					{
						world = mirrorBehaviour(world);
					}
				}

				SolvedGuide solved;
				if (guide.kind == GuideKind::Marker)
				{
					SolvedMarker marker;
					marker.world = worlds[0];
					marker.offsetLocal = parentWorld ? multiply(marker.world, inverseAffine(*parentWorld)) : marker.world;
					solved.marker = marker;
					return solved;
				}

				for (std::size_t j = 0; j < worlds.size(); ++j)
				{
					SolvedJoint joint;
					joint.world = worlds[j];
					const Mat4* above = parentWorld;
					if (j > 0)
					{
						// An aim's target and up joints both hang from its aim joint, a chain's joint from the one before it.
						const std::size_t aboveIndex = guide.kind == GuideKind::Aim ? 0 : j - 1;
						joint.parent = { guideIndex, static_cast<int>(aboveIndex) };
						above = &solved.joints[aboveIndex].world;
					}

					// Rule 7: a leaf copies its parent's rotation, or the world's when it has no parent. An aim's target and up
					// joints are both ends.
					const bool isEnd = guide.kind == GuideKind::Aim ? j > 0 : j + 1 == worlds.size();
					const bool isLeaf = isEnd && !hasChild[j];
					if (isLeaf)
					{
						const Mat4 rotation = above ? *above : Mat4();
						joint.world = makeFrame(row(rotation, 0), row(rotation, 1), row(rotation, 2), origin(joint.world));
					}
					joint.local = above ? multiply(joint.world, inverseAffine(*above)) : joint.world;
					joint.jointOrient = eulerXyzDegrees(joint.local);
					solved.joints.push_back(joint);
				}
				return solved;
			}

		private:
			ValidationReport& report;

			void warn(const Guide& guide, const std::string& text)
			{
				report.addWarning("guide '" + guide.name + "'", text);
			}

			void warnOffPlane(const Guide& guide, const char* pinName, const Vec3& p, const Vec3& planeOrigin, const Vec3& normal, const char* planeName)
			{
				if (std::fabs(dot(sub(p, planeOrigin), normal)) > PlaneTolerance)
				{
					warn(guide, std::string("pin '") + pinName + "' is off " + planeName + " and is projected onto it, so the joint is not at the pin");
				}
			}

			// The solve functions take pin worlds in Left space, aligned with guide.pins, and return the joints' worlds.
			std::vector<Mat4> solveChain(const Guide& guide, const std::vector<Mat4>& pins)
			{
				const std::size_t n = static_cast<std::size_t>(guide.jointCount);
				const std::size_t pinCount = static_cast<std::size_t>(guideShapePinCount(guide));
				const Mat4& roll = pins[pinCount];
				std::vector<Vec3> pinPoints;
				for (std::size_t i = 0; i < pinCount; ++i)
				{
					pinPoints.push_back(origin(pins[i]));
				}
				for (std::size_t i = 0; i + 1 < pinCount; ++i)
				{
					if (length(sub(pinPoints[i + 1], pinPoints[i])) < CoincidentTolerance)
					{
						warn(guide, "pins " + std::to_string(i) + " and " + std::to_string(i + 1) + " are in the same place");
					}
				}

				// The joints are at the pins, or on the curve the pins shape.
				std::vector<Vec3> p = pinPoints;
				if (guide.placement == GuidePlacement::Curve)
				{
					const GuideCurve::Placement placed = GuideCurve::placeJoints(pinPoints, guide.fit, guide.jointCount, guide.isStretched, guide.spacing, guide.segmentLengths);
					p = placed.joints;
					if (placed.isShort)
					{
						warn(guide, "its segments are longer than the curve, so the last joints continue straight past its end");
					}
				}
				// A non-planar chain's roll pin per joint turns that joint alone, on top of the shared roll.
				std::vector<double> rolls(n, 0.0);
				if (guideHasJointRollPins(guide))
				{
					for (std::size_t i = 0; i < n; ++i)
					{
						rolls[i] = rollOffset(pins[pinCount + 1 + i], roll);
					}
				}
				if (n == 1)
				{
					return { rolledFrame(withOrigin(orthonormalFrame(roll), p[0]), rolls[0]) };
				}

				// The first joint: X toward the next pin, Y from the roll pin's Y made perpendicular to it.
				const Vec3 x0 = normalized(sub(p[1], p[0]), normalized(row(roll, 0), { 1.0, 0.0, 0.0 }));
				const Vec3 rollY = row(roll, 1);
				const Vec3 y0 = normalized(sub(rollY, VectorMath::scale(x0, dot(rollY, x0))), anyPerpendicular(x0));
				const Mat4 first = makeFrame(x0, y0, cross(x0, y0), p[0]);

				std::vector<Mat4> frames{ first };
				if (guide.isPlanar)
				{
					const Vec3 normal = row(first, 2);
					for (std::size_t i = 1; i < pinCount; ++i)
					{
						warnOffPlane(guide, chainPinName(static_cast<int>(i)).c_str(), pinPoints[i], p[0], normal, "the chain's plane");
					}
					for (std::size_t i = 1; i < n; ++i)
					{
						p[i] = projectOntoPlane(p[i], p[0], normal);
					}
					for (std::size_t i = 1; i + 1 < n; ++i)
					{
						frames.push_back(bendFrame(first, bendAngle(first, sub(p[i + 1], p[i])), p[i]));
					}
				}
				else
				{
					// No plane to keep: each joint is the one before turned by the shortest arc, so no twist builds up. The
					// frames carried along are without the joints' own rolls, so one joint's roll turns only that joint.
					for (std::size_t i = 1; i + 1 < n; ++i)
					{
						const Mat4& previous = frames.back();
						const Vec3 x = normalized(sub(p[i + 1], p[i]), row(previous, 0));
						const Vec3 y = rotateByArc(row(previous, 1), row(previous, 0), x);
						frames.push_back(makeFrame(x, y, cross(x, y), p[i]));
					}
				}
				frames.push_back(withOrigin(frames.back(), p[n - 1]));
				for (std::size_t i = 0; i < n; ++i)
				{
					frames[i] = rolledFrame(frames[i], rolls[i]);
				}
				return frames;
			}

			// The aim joint's X points at the target and its Z toward the up pin, which is what the Aim module rests on. The
			// target and up joints sit at their pins with the aim joint's rotation.
			std::vector<Mat4> solveAim(const Guide& guide, const std::vector<Mat4>& pins)
			{
				const Vec3 from = origin(pins[0]);
				const Vec3 target = origin(pins[1]);
				const Vec3 up = origin(pins[2]);
				const Vec3 aim = sub(target, from);
				if (length(aim) < CoincidentTolerance)
				{
					warn(guide, "the target is in the same place as the origin: the origin pin's X stands in for the aim");
				}
				const Vec3 x = normalized(aim, normalized(row(pins[0], 0), { 1.0, 0.0, 0.0 }));
				const Vec3 upDirection = sub(up, from);
				const Vec3 sideOfUp = sub(upDirection, VectorMath::scale(x, dot(upDirection, x)));
				if (length(sideOfUp) < CoincidentTolerance)
				{
					warn(guide, "the up pin is on the aim line: the origin pin's Z stands in for it");
				}
				const Vec3 pinZ = row(pins[0], 2);
				const Vec3 z = normalized(sideOfUp, normalized(sub(pinZ, VectorMath::scale(x, dot(pinZ, x))), anyPerpendicular(x)));
				const Mat4 first = makeFrame(x, cross(z, x), z, from);
				return { first, withOrigin(first, target), withOrigin(first, up) };
			}

			std::vector<Mat4> solveLimb(const Guide& guide, const std::vector<Mat4>& pins)
			{
				const Vec3 start = origin(pins[0]);
				const Vec3 mid = origin(pins[1]);
				const Vec3 end = origin(pins[2]);
				const Vec3 pole = origin(pins[3]);

				// The plane runs through start, end and pole, and the pole is on the -Y side of the joints.
				const Vec3 axis = sub(end, start);
				const LimbSide side = limbSide(start, end, pole, pins[0]);
				if (side.isStraight)
				{
					warn(guide, "the pole is on the line from start to end: the start pin's -Y stands in for it");
				}
				const Vec3 poleDirection = side.poleDirection;
				const Vec3 planeNormal = normalized(side.normal, { 0.0, 0.0, 1.0 });

				warnOffPlane(guide, GuidePinName::Mid, mid, start, planeNormal, "the limb's plane");
				const Vec3 midOnPlane = projectOntoPlane(mid, start, planeNormal);
				const Vec3 x1 = normalized(sub(midOnPlane, start), normalized(axis, { 1.0, 0.0, 0.0 }));
				const Vec3 sideOfPole = sub(poleDirection, VectorMath::scale(x1, dot(poleDirection, x1)));
				const Vec3 y1 = VectorMath::scale(normalized(sideOfPole, anyPerpendicular(x1)), -1.0);
				const Mat4 first = makeFrame(x1, y1, cross(x1, y1), start);

				std::vector<Mat4> frames{ first, bendFrame(first, bendAngle(first, sub(end, midOnPlane)), midOnPlane) };
				const bool isPinned = guide.endOrient == GuideEndOrient::Pin;
				if (isPinned)
				{
					frames.push_back(withOrigin(orthonormalFrame(pins[2]), end));
				}
				else if (!guide.hasFootJoints)
				{
					frames.push_back(withOrigin(frames[1], end));
				}
				if (!guide.hasFootJoints)
				{
					return frames;
				}

				// The foot lies in the plane of the end joint's own frame once that breaks the limb's plane.
				const Mat4& footBase = isPinned ? frames[2] : first;
				const Vec3 footOrigin = isPinned ? end : start;
				const Vec3 footNormal = row(footBase, 2);
				warnOffPlane(guide, GuidePinName::Ball, origin(pins[4]), footOrigin, footNormal, "the foot's plane");
				warnOffPlane(guide, GuidePinName::ToeTip, origin(pins[5]), footOrigin, footNormal, "the foot's plane");
				const Vec3 ball = projectOntoPlane(origin(pins[4]), footOrigin, footNormal);
				const Vec3 toeTip = projectOntoPlane(origin(pins[5]), footOrigin, footNormal);
				if (!isPinned)
				{
					frames.push_back(bendFrame(first, bendAngle(first, sub(ball, end)), end));
				}
				frames.push_back(bendFrame(footBase, bendAngle(footBase, sub(toeTip, ball)), ball));
				frames.push_back(withOrigin(frames.back(), toeTip));
				return frames;
			}

		};

		class Solver
		{
		public:
			Solver(const GuideSet& guideSet, std::vector<SolvedGuide>& outGuides, ValidationReport& validationReport)
				: set(guideSet)
				, out(outGuides)
				, pinSolver(validationReport)
			{
			}

			void run()
			{
				const std::size_t count = set.guides.size();
				out.assign(count, SolvedGuide());
				done.assign(count, 0);
				guideScale.assign(count, 1.0);
				hasChild.assign(count, {});
				for (std::size_t i = 0; i < count; ++i)
				{
					hasChild[i].assign(static_cast<std::size_t>(guideJointCount(set.guides[i])), 0);
				}
				for (const Guide& guide : set.guides)
				{
					if (guide.parent && guide.kind != GuideKind::Marker)
					{
						const int parentIndex = findGuide(set, guide.parent->guide);
						hasChild[static_cast<std::size_t>(parentIndex)][static_cast<std::size_t>(parentJoint(parentIndex, *guide.parent))] = 1;
					}
				}
				for (std::size_t i = 0; i < count; ++i)
				{
					solveGuide(static_cast<int>(i));
				}
			}

		private:
			const GuideSet& set;
			std::vector<SolvedGuide>& out;
			PinSolver pinSolver;
			std::vector<char> done;
			std::vector<double> guideScale;           // each guide's first pin scale, its parents' included
			std::vector<std::vector<char>> hasChild;   // per joint: some other guide hangs under it

			int parentJoint(int parentIndex, const GuideParent& parent) const
			{
				return parent.joint == kEndJoint ? guideJointCount(set.guides[static_cast<std::size_t>(parentIndex)]) - 1 : parent.joint;
			}

			void solveGuide(int index)
			{
				const std::size_t i = static_cast<std::size_t>(index);
				if (done[i])
				{
					return;
				}
				done[i] = 1;
				const Guide& guide = set.guides[i];

				// The joint this guide hangs from, and its place with the scale of every guide above carried along.
				JointRef parentRef;
				Mat4 socket = scaledFrame(Mat4(), set.scale);
				const Mat4* parentWorld = nullptr;
				if (guide.parent)
				{
					const int parentIndex = findGuide(set, guide.parent->guide);
					solveGuide(parentIndex);
					parentRef = { parentIndex, parentJoint(parentIndex, *guide.parent) };
					parentWorld = &out[static_cast<std::size_t>(parentIndex)].joints[static_cast<std::size_t>(parentRef.joint)].world;
					socket = scaledFrame(*parentWorld, guideScale[static_cast<std::size_t>(parentIndex)]);
				}

				// Pin worlds: the first pin sits under the socket and every other pin under the first, except a joint's roll pin,
				// which is under the shared roll pin, and a limb's mid, ball and toeTip, which are in the limb plane's frame.
				std::vector<Mat4> pins;
				const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
				for (std::size_t p = 0; p < guide.pins.size(); ++p)
				{
					const Mat4 local = fromRowMajor(guide.pins[p].matrix.data());
					const bool isJointRoll = guideHasJointRollPins(guide) && p > sharedRoll;
					pins.push_back(multiply(local, p == 0 ? socket : pins[isJointRoll ? sharedRoll : 0]));
				}
				if (guide.kind == GuideKind::Limb)
				{
					// The plane frame comes from start, end and pole, which are under the first pin, so the pins that sit in it
					// are placed second.
					const Mat4 plane = limbPlaneFrame(pins[0], pins[2], pins[3]);
					const Mat4 scaledPlane = scaledFrame(plane, length(row(pins[0], 0)));
					for (std::size_t p = 0; p < guide.pins.size(); ++p)
					{
						if (guidePinIsInPlaneFrame(guide, guide.pins[p].name))
						{
							pins[p] = multiply(fromRowMajor(guide.pins[p].matrix.data()), scaledPlane);
						}
					}
				}
				guideScale[i] = length(row(pins[0], 0));

				SolvedGuide solved = pinSolver.solve(guide, pins, parentWorld, hasChild[i], index);
				if (solved.marker)
				{
					solved.marker->joint = parentRef;
				}
				else
				{
					solved.joints[0].parent = parentRef;
				}
				out[i] = std::move(solved);
			}
		};
	}

	Mat4 limbPlaneFrame(const Mat4& start, const Mat4& end, const Mat4& pole)
	{
		const Vec3 from = origin(start);
		const Vec3 x = normalized(sub(origin(end), from), { 1.0, 0.0, 0.0 });
		const LimbSide side = limbSide(from, origin(end), origin(pole), start);
		const Vec3 sideOfPole = sub(side.poleDirection, VectorMath::scale(x, dot(side.poleDirection, x)));
		const Vec3 y = VectorMath::scale(normalized(sideOfPole, anyPerpendicular(x)), -1.0);
		return makeFrame(x, y, cross(x, y), from);
	}

	std::vector<std::array<double, 16>> pinMatricesFromWorlds(const Guide& guide, const std::vector<Mat4>& pinWorlds, const Mat4& socket)
	{
		// The inverse of the composition solve() makes: the first pin under the socket, every other pin under the first, except a
		// joint's roll pin under the shared roll pin and a limb's mid, ball and toeTip in its plane's frame.
		const std::size_t sharedRoll = static_cast<std::size_t>(guideShapePinCount(guide));
		Mat4 scaledPlane;
		if (guide.kind == GuideKind::Limb && pinWorlds.size() >= 4)
		{
			scaledPlane = scaledFrame(limbPlaneFrame(pinWorlds[0], pinWorlds[2], pinWorlds[3]), length(row(pinWorlds[0], 0)));
		}
		std::vector<std::array<double, 16>> matrices;
		for (std::size_t p = 0; p < pinWorlds.size(); ++p)
		{
			const bool isJointRoll = guideHasJointRollPins(guide) && p > sharedRoll;
			const Mat4& parent = p == 0 ? socket : guidePinIsInPlaneFrame(guide, guide.pins[p].name) ? scaledPlane : pinWorlds[isJointRoll ? sharedRoll : 0];
			const Mat4 local = multiply(pinWorlds[p], inverseAffine(parent));
			std::array<double, 16> flat{};
			for (std::size_t r = 0; r < 4; ++r)
			{
				for (std::size_t c = 0; c < 4; ++c)
				{
					flat[4 * r + c] = local.m[r][c];
				}
			}
			matrices.push_back(flat);
		}
		return matrices;
	}

	SolvedGuide solveGuideFromWorlds(
		const Guide& guide,
		const std::vector<Mat4>& pinWorlds,
		const Mat4* parentWorld,
		const std::vector<char>& jointHasChild,
		ValidationReport& report
	)
	{
		return PinSolver(report).solve(guide, pinWorlds, parentWorld, jointHasChild, 0);
	}

	Mat4 mirrorBehaviour(const Mat4& frame)
	{
		Mat4 result;
		for (int r = 0; r < 3; ++r)
		{
			result.m[r][0] = frame.m[r][0];
			result.m[r][1] = -frame.m[r][1];
			result.m[r][2] = -frame.m[r][2];
		}
		result.m[3][0] = -frame.m[3][0];
		result.m[3][1] = frame.m[3][1];
		result.m[3][2] = frame.m[3][2];
		return result;
	}

	Planarity planarity(const Mat4& localOrientation)
	{
		const Vec3 angles = eulerXyzDegrees(localOrientation);
		return { angles.x, angles.y };
	}

	bool solve(const GuideSet& set, std::vector<SolvedGuide>& outGuides, ValidationReport& report)
	{
		const std::size_t errorCount = report.errors.size();
		validateGuides(set, report);
		if (report.errors.size() != errorCount)
		{
			return false;
		}
		Solver(set, outGuides, report).run();
		return true;
	}
}
