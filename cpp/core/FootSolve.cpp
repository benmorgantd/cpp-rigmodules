#include "FootSolve.h"
#include "RibbonMath.h"

#include <algorithm>
#include <cmath>

namespace FootSolve
{
	namespace
	{
		struct RoleName
		{
			Role role;
			const char* name;
		};

		// The one table of role names. chainOrder, not this table, is the order of the chain.
		constexpr RoleName kRoles[]
		{
			{ Role::Heel, "heel" },
			{ Role::BankOut, "bankOut" },
			{ Role::BankIn, "bankIn" },
			{ Role::ToeTip, "toeTip" },
			{ Role::Toe, "toe" },
		};

		// The turns of one pivot, innermost first: roll about forward, then pitch about lateral, then swivel about up, the same
		// order decomposeRotation reads them back in.
		Mat4 pivotMotion(const Pivot& pivot, bool isBankPivot, const Frame& frame, const Channels& channels, const Peel& peel)
		{
			double pitch = 0.0;
			double swivel = 0.0;
			double roll = 0.0;
			switch (pivot.role)
			{
				case Role::Heel:
					pitch = -(peel.heel + channels.heelRaise);
					swivel = channels.heelSwivel;
					break;
				case Role::Toe:
					// The toe pivot is the ball of the foot. Its swivel is outermost, so it is also the one turn of it that carries the toe
					// bone (toeCarry). toeTap is not here: it turns the toe bone alone (toeMotion).
					pitch = peel.ball + channels.ballRaise;
					swivel = channels.ballSwivel;
					roll = -channels.ballRoll;
					break;
				case Role::BankOut:
				case Role::BankIn:
					roll = isBankPivot ? -channels.bank : 0.0;
					break;
				case Role::ToeTip:
					pitch = peel.toeTip + channels.toeRaise;
					swivel = channels.toeSwivel;
					break;
			}
			Mat4 motion = rotationAbout(pivot.position, frame.forward, roll);
			motion = RibbonMath::multiply(motion, rotationAbout(pivot.position, frame.lateral, pitch));
			return RibbonMath::multiply(motion, rotationAbout(pivot.position, frame.up, swivel));
		}

		// What carries the toe bone, before its tap: ballSwivel about the toe pivot, then the pivots before the toe. The swivel turns the
		// whole foot, toe tip included, about the ball (author, 2026-11-25); the toe pivot's pitch and roll turn the ankle only, so the
		// toe stays planted for them. An index past the chain has no toe pivot, so no swivel.
		Mat4 toeCarry(std::span<const Pivot> chain, std::size_t toeIndex, const Frame& frame, const Channels& channels)
		{
			const Mat4 before = foldChain(chain, toeIndex, frame, channels);
			if (toeIndex >= chain.size())
			{
				return before;
			}
			return RibbonMath::multiply(rotationAbout(chain[toeIndex].position, frame.up, channels.ballSwivel), before);
		}
	}

	const char* roleName(Role role)
	{
		for (const RoleName& entry : kRoles)
		{
			if (entry.role == role)
			{
				return entry.name;
			}
		}
		return "";
	}

	const std::array<Role, kRoleCount>& chainOrder()
	{
		static constexpr std::array<Role, kRoleCount> order{ Role::Heel, Role::ToeTip, Role::BankOut, Role::BankIn, Role::Toe };
		return order;
	}

	int findPivot(std::span<const Pivot> chain, Role role)
	{
		for (std::size_t i = 0; i < chain.size(); ++i)
		{
			if (chain[i].role == role)
			{
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	Frame footFrame(std::span<const Pivot> chain)
	{
		Frame frame;
		if (chain.size() < 2)
		{
			return frame;
		}
		const int heel = findPivot(chain, Role::Heel);
		const int tip = findPivot(chain, Role::ToeTip);
		const Vec3 from = chain[heel >= 0 ? static_cast<std::size_t>(heel) : 0].position;
		const Vec3 to = chain[tip >= 0 ? static_cast<std::size_t>(tip) : chain.size() - 1].position;
		Vec3 along = VectorMath::sub(to, from);
		along.y = 0.0;
		frame.forward = VectorMath::normalized(along, frame.forward);
		frame.lateral = VectorMath::cross(frame.up, frame.forward);
		return frame;
	}

	Peel splitPeel(double footRoll, double breakAngle)
	{
		const double breakAt = std::max(breakAngle, 0.0);
		Peel peel;
		peel.heel = std::max(-footRoll, 0.0);
		peel.ball = std::clamp(footRoll, 0.0, breakAt);
		peel.toeTip = std::max(footRoll - breakAt, 0.0);
		return peel;
	}

	int bankPivotIndex(std::span<const Pivot> chain, const Frame& frame, double bank)
	{
		if (bank == 0.0)
		{
			return -1;
		}
		int best = -1;
		double bestSide = 0.0;
		for (std::size_t i = 0; i < chain.size(); ++i)
		{
			if (chain[i].role != Role::BankOut && chain[i].role != Role::BankIn)
			{
				continue;
			}
			// A positive bank turns about the pivot with the most lateral position, a negative one about the least.
			const double side = VectorMath::dot(chain[i].position, frame.lateral) * (bank > 0.0 ? 1.0 : -1.0);
			if (best < 0 || side > bestSide)
			{
				best = static_cast<int>(i);
				bestSide = side;
			}
		}
		return best;
	}

	Mat4 rotationAbout(const Vec3& point, const Vec3& axis, double angleDegrees)
	{
		const Vec3 unitAxis = VectorMath::normalized(axis, { 0.0, 1.0, 0.0 });
		if (angleDegrees == 0.0)
		{
			return Mat4();
		}
		const double angle = VectorMath::toRadians(angleDegrees);
		const Vec3 x = VectorMath::rotateAboutAxis({ 1.0, 0.0, 0.0 }, unitAxis, angle);
		const Vec3 y = VectorMath::rotateAboutAxis({ 0.0, 1.0, 0.0 }, unitAxis, angle);
		const Vec3 z = VectorMath::rotateAboutAxis({ 0.0, 0.0, 1.0 }, unitAxis, angle);
		// p' = point + R(p - point), so the translation row is point - R(point).
		const Vec3 turned = VectorMath::rotateAboutAxis(point, unitAxis, angle);
		return VectorMath::makeFrame(x, y, z, VectorMath::sub(point, turned));
	}

	Vec3 transformPoint(const Mat4& motion, const Vec3& point)
	{
		Vec3 result;
		result.x = point.x * motion.m[0][0] + point.y * motion.m[1][0] + point.z * motion.m[2][0] + motion.m[3][0];
		result.y = point.x * motion.m[0][1] + point.y * motion.m[1][1] + point.z * motion.m[2][1] + motion.m[3][1];
		result.z = point.x * motion.m[0][2] + point.y * motion.m[1][2] + point.z * motion.m[2][2] + motion.m[3][2];
		return result;
	}

	Mat4 foldChain(std::span<const Pivot> chain, std::size_t count, const Frame& frame, const Channels& channels)
	{
		const Peel peel = splitPeel(channels.footRoll, channels.breakAngle);
		const int bankIndex = bankPivotIndex(chain, frame, channels.bank);
		Mat4 motion;
		// Ankle' = Rot_0(Rot_1(... Rot_n(ankle))): the last pivot moves a point first, so each earlier pivot goes on the left.
		for (std::size_t i = 0; i < count && i < chain.size(); ++i)
		{
			motion = RibbonMath::multiply(pivotMotion(chain[i], static_cast<int>(i) == bankIndex, frame, channels, peel), motion);
		}
		return motion;
	}

	Mat4 ankleMotion(std::span<const Pivot> chain, const Frame& frame, const Channels& channels)
	{
		return foldChain(chain, chain.size(), frame, channels);
	}

	Mat4 toeMotion(std::span<const Pivot> chain, std::size_t toeIndex, const Frame& frame, const Channels& channels)
	{
		if (toeIndex >= chain.size())
		{
			return Mat4();
		}
		// The toe bone is the toe pivot's child: it turns by toeTap about the toe pivot first, then the ball swivel and the pivots before
		// the toe carry it.
		const Mat4 tap = rotationAbout(chain[toeIndex].position, frame.lateral, channels.toeTap);
		return RibbonMath::multiply(tap, toeCarry(chain, toeIndex, frame, channels));
	}

	Euler decomposeRotation(const Mat4& scaledMotion, const Frame& frame)
	{
		// A rig scaled through its Layout scales the joints, so the motion read off them is a rotation times a uniform scale: each
		// row is divided by its length so only the rotation is read.
		Mat4 motion = scaledMotion;
		for (int r = 0; r < 3; ++r)
		{
			const double length = std::sqrt(motion.m[r][0] * motion.m[r][0] + motion.m[r][1] * motion.m[r][1] + motion.m[r][2] * motion.m[r][2]);
			if (length > VectorMath::kTiny)
			{
				for (int c = 0; c < 3; ++c)
				{
					motion.m[r][c] /= length;
				}
			}
		}
		// The rotation in the foot's own axes: Ml = B * R * B^T with B's rows lateral, up, forward.
		const Vec3 axes[3]{ frame.lateral, frame.up, frame.forward };
		double basis[3][3]{};
		for (int a = 0; a < 3; ++a)
		{
			basis[a][0] = axes[a].x;
			basis[a][1] = axes[a].y;
			basis[a][2] = axes[a].z;
		}
		double local[3][3]{};
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				double sum = 0.0;
				for (int i = 0; i < 3; ++i)
				{
					for (int j = 0; j < 3; ++j)
					{
						sum += basis[r][i] * motion.m[i][j] * basis[c][j];
					}
				}
				local[r][c] = sum;
			}
		}
		// Rot_up(yaw) * Rot_lateral(pitch) * Rot_forward(roll) read off as a Y X Z Euler decomposition.
		Euler euler;
		euler.pitch = VectorMath::toDegrees(std::asin(std::clamp(-local[2][1], -1.0, 1.0)));
		euler.yaw = VectorMath::toDegrees(std::atan2(local[2][0], local[2][2]));
		euler.roll = VectorMath::toDegrees(std::atan2(local[0][1], local[1][1]));
		return euler;
	}

	Channels solveAnkleChannels(std::span<const Pivot> chain, const Frame& frame, const Channels& given, const Mat4& ankleMotionSinceRest)
	{
		// The pitch and roll the given channels miss go into footRoll and bank. A heading after them (the handle's) leaves the pitch and
		// roll as they are, so given channels that already make the ankle's turn come back unchanged, and with footRoll and bank at zero
		// the two take the whole pitch and roll beyond the raises, swivels and ballRoll.
		const Euler whole = decomposeRotation(ankleMotionSinceRest, frame);
		const Euler fromGiven = decomposeRotation(ankleMotion(chain, frame, given), frame);
		Channels solved = given;
		solved.footRoll = given.footRoll + whole.pitch - fromGiven.pitch;
		solved.bank = given.bank - (whole.roll - fromGiven.roll);
		return solved;
	}

	double solveToeTap(std::span<const Pivot> chain, std::size_t toeIndex, const Frame& frame, const Channels& channels, const Mat4& toeMotionSinceRest)
	{
		// toeMotion = tap * carried, where carried is the ball swivel and the pivots before the toe. Only rotations are read, so the tap's
		// rotation is the toe's times the transpose of the carried rotation.
		const Mat4 carried = toeCarry(chain, toeIndex, frame, channels);
		Mat4 tap;
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				double sum = 0.0;
				for (int k = 0; k < 3; ++k)
				{
					sum += toeMotionSinceRest.m[r][k] * carried.m[c][k];
				}
				tap.m[r][c] = sum;
			}
		}
		return decomposeRotation(tap, frame).pitch;
	}

	// The smallest extra roll in [0, maxExtra] for which distanceAt(extra) is within reach, or the roll of the closest approach when none is.
	// distanceAt dips once over the range.
	template <typename DistanceAt>
	static double searchRoll(const DistanceAt& distanceAt, double reach, double maxExtra)
	{
		// A relative tolerance, so a footRoll that already carries the ankle to the reach (the inverse writes one) adds nothing.
		constexpr double kReachTolerance{ 1.0e-6 };
		const double start = distanceAt(0.0);
		if (start <= reach * (1.0 + kReachTolerance))
		{
			return 0.0;
		}
		// Walk the roll up in steps until the ankle is within reach, keeping the closest angle as the answer when it never is. The distance
		// need not fall all the way (the ankle swings forward past a point), so a bisection from the far end alone could pick the wrong side.
		constexpr double kStep{ 2.0 };
		double best = 0.0;
		double bestDistance = start;
		double previous = 0.0;
		for (double angle = kStep; angle <= maxExtra + 1.0e-9; angle += kStep)
		{
			const double distance = distanceAt(angle);
			if (distance <= reach)
			{
				double low = previous;
				double high = angle;
				for (int i = 0; i < 16; ++i)
				{
					const double middle = 0.5 * (low + high);
					(distanceAt(middle) <= reach ? high : low) = middle;
				}
				return high;
			}
			if (distance < bestDistance)
			{
				bestDistance = distance;
				best = angle;
			}
			previous = angle;
		}
		// Nothing reaches. The closest angle is only known to a step, and a roll that moves in steps pops the foot as the handle moves, so
		// narrow it by golden section inside the steps either side of it (the distance about it is a single dip).
		constexpr double kGolden{ 0.6180339887498949 };
		double low = std::max(best - kStep, 0.0);
		double high = std::min(best + kStep, maxExtra);
		double inner1 = high - kGolden * (high - low);
		double inner2 = low + kGolden * (high - low);
		double d1 = distanceAt(inner1);
		double d2 = distanceAt(inner2);
		for (int i = 0; i < 30; ++i)
		{
			if (d1 <= d2)
			{
				high = inner2;
				inner2 = inner1;
				d2 = d1;
				inner1 = high - kGolden * (high - low);
				d1 = distanceAt(inner1);
			}
			else
			{
				low = inner1;
				inner1 = inner2;
				d1 = d2;
				inner2 = low + kGolden * (high - low);
				d2 = distanceAt(inner2);
			}
		}
		return 0.5 * (low + high);
	}

	AutoRoll autoRoll(std::span<const Pivot> chain, const Frame& frame, const Channels& channels, const Vec3& ankleRestPosition, const Mat4& handleDelta, const Vec3& hip, double reach)
	{
		constexpr double kBallOnlyBreak{ 1.0e6 };   // a break no roll reaches: the whole roll turns about the ball
		AutoRoll result;
		result.breakAngle = channels.breakAngle;
		if (reach <= VectorMath::kTiny)
		{
			return result;
		}
		const auto distanceOf = [&](const Channels& turned)
		{
			const Vec3 ankle = transformPoint(handleDelta, transformPoint(ankleMotion(chain, frame, turned), ankleRestPosition));
			return VectorMath::length(VectorMath::sub(ankle, hip));
		};
		// A relative tolerance, so a footRoll that already carries the ankle to the reach (the inverse writes one) adds nothing.
		constexpr double kReachTolerance{ 1.0e-6 };
		if (distanceOf(channels) <= reach * (1.0 + kReachTolerance))
		{
			return result;
		}
		Channels base = channels;
		double used = 0.0;
		// First the heel lifts about the ball, the toe planted, for as long as that brings the ankle closer. The ball regime runs on past the
		// break angle for that (the break is the animator's, the reach is the leg's), up to the roll where the ankle is closest to the hip.
		if (channels.footRoll < channels.breakAngle)
		{
			Channels ballOnly = channels;
			ballOnly.breakAngle = kBallOnlyBreak;
			const auto distanceAt = [&](double extra)
			{
				Channels turned = ballOnly;
				turned.footRoll += extra;
				return distanceOf(turned);
			};
			used = searchRoll(distanceAt, reach, kMaxAutoRoll);
			base.footRoll += used;
			base.breakAngle = std::max(channels.breakAngle, base.footRoll);
			result.extraRoll = used;
			result.breakAngle = base.breakAngle;
			if (distanceOf(base) <= reach * (1.0 + kReachTolerance))
			{
				return result;
			}
			// The ball can't lift the heel further: the ball itself lifts and the toe tip stays planted, so the toe tip regime starts here.
			base.breakAngle = base.footRoll;
			result.breakAngle = base.breakAngle;
		}
		// Then the toe tip takes over, the ball lifting about it, up to the roll where the ankle is closest.
		const auto distanceAt = [&](double extra)
		{
			Channels turned = base;
			turned.footRoll += extra;
			return distanceOf(turned);
		};
		result.extraRoll = used + searchRoll(distanceAt, reach, std::max(kMaxAutoRoll - used, 0.0));
		return result;
	}
}
