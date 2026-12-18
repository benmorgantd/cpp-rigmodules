#include "FootSolve.h"
#include "Constants.h"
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

	std::string pivotSocketName(Role role)
	{
		const std::string name = roleName(role);
		return role == Role::Toe || role == Role::ToeTip ? name + PlugAndSocketNames::PivotSuffix : name;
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

	Peel splitPeel(double footRoll, double breakAngle, double ballUnwind)
	{
		const double breakAt = std::max(breakAngle, 0.0);
		Peel peel;
		peel.heel = std::max(-footRoll, 0.0);
		peel.ball = std::clamp(footRoll, 0.0, breakAt) - ballUnwind;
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
		return VectorMath::rotationAboutLine(point, unitAxis, VectorMath::toRadians(angleDegrees));
	}

	Mat4 foldChain(std::span<const Pivot> chain, std::size_t count, const Frame& frame, const Channels& channels)
	{
		const Peel peel = splitPeel(channels.footRoll, channels.breakAngle, channels.ballUnwind);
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

	// Within reach, with a relative tolerance, so a footRoll that already carries the ankle to the reach (the inverse writes one) adds nothing.
	static bool withinReach(double distance, double reach)
	{
		constexpr double kReachTolerance{ 1.0e-6 };
		return distance <= reach * (1.0 + kReachTolerance);
	}

	// The smallest extra roll in [0, maxExtra] for which distanceAt(extra) is within reach, or the roll of the closest approach when none is.
	// distanceAt dips once over the range.
	template <typename DistanceAt>
	static double searchRoll(const DistanceAt& distanceAt, double reach, double maxExtra)
	{
		const double start = distanceAt(0.0);
		if (withinReach(start, reach))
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

	// The ball peel (degrees, below 0 for a foot that bends the other way) at which the ankle, the ball and the toe tip are in one line, as
	// seen from the side. Turning the ankle about the ball by it lays the ankle opposite the toe tip. 0 when the chain has no toe or toe tip
	// pivot, which leaves the foot as stiff as it was at rest.
	static double straightBallPeel(std::span<const Pivot> chain, const Frame& frame, const Vec3& ankleRestPosition)
	{
		const int toe = findPivot(chain, Role::Toe);
		const int tip = findPivot(chain, Role::ToeTip);
		if (toe < 0 || tip < 0)
		{
			return 0.0;
		}
		const Vec3 ball = chain[static_cast<std::size_t>(toe)].position;
		// Only the side view counts, so the lateral part of each leg of the foot is dropped.
		const auto sideDirection = [&](const Vec3& to)
		{
			Vec3 along = VectorMath::sub(to, ball);
			const double lateral = VectorMath::dot(along, frame.lateral);
			along = { along.x - frame.lateral.x * lateral, along.y - frame.lateral.y * lateral, along.z - frame.lateral.z * lateral };
			return VectorMath::normalized(along, frame.forward);
		};
		const Vec3 towardAnkle = sideDirection(ankleRestPosition);
		const Vec3 awayFromTip = VectorMath::scale(sideDirection(chain[static_cast<std::size_t>(tip)].position), -1.0);
		const double between = VectorMath::toDegrees(std::acos(std::clamp(VectorMath::dot(towardAnkle, awayFromTip), -1.0, 1.0)));
		// Which way round is read off the rotation itself, so the sign never depends on a convention.
		const auto alignment = [&](double angle)
		{
			const Vec3 turned = VectorMath::normalized(VectorMath::sub(transformPoint(rotationAbout(ball, frame.lateral, angle), ankleRestPosition), ball), frame.forward);
			return VectorMath::dot(turned, awayFromTip);
		};
		return alignment(between) >= alignment(-between) ? between : -between;
	}

	// How far the foot reaches from the ankle: the distance to its farthest pivot, the size to judge what its roll can win against.
	static double footLength(std::span<const Pivot> chain, const Vec3& ankleRestPosition)
	{
		double length = 0.0;
		for (const Pivot& pivot : chain)
		{
			length = std::max(length, VectorMath::length(VectorMath::sub(pivot.position, ankleRestPosition)));
		}
		return length;
	}

	// The share of the foot's length that the roll must be able to win for the foot to turn the whole way. A roll that can win less
	// than that (a hip pulled back, not up) turns the foot less, smoothly. Half the length is about what rolling up to the hang wins
	// for a hip straight above.
	static constexpr double kFootShareForFullRoll{ 0.5 };

	// How far past the leg's reach the roll aims the ankle, as a share of the reach. The ankle at exactly the reach is where the knee
	// begins to fold, and a roll that dips under it (the search is only so fine) bends it for a frame.
	static constexpr double kReachMargin{ 1.01 };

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
		const double startDistance = distanceOf(channels);
		if (withinReach(startDistance, reach))
		{
			return result;
		}
		// The foot has one way to lift, a single roll psi that runs through two regimes. First the heel lifts about the ball, the toe
		// planted, for as long as that brings the ankle closer. That regime runs on past the break angle (the break is the animator's, the
		// reach is the leg's), up to the roll where the ankle is closest to the hip.
		Channels base = channels;
		double ballMax = 0.0;
		const bool hasBallRegime = channels.footRoll < channels.breakAngle;
		Channels ballOnly = channels;
		ballOnly.breakAngle = kBallOnlyBreak;
		const auto ballDistanceAt = [&](double extra)
		{
			Channels turned = ballOnly;
			turned.footRoll += extra;
			return distanceOf(turned);
		};
		if (hasBallRegime)
		{
			ballMax = searchRoll(ballDistanceAt, -1.0, kMaxAutoRoll);
			base.footRoll += ballMax;
			// The ball itself lifts and the toe tip stays planted, so the toe tip regime starts where the ball regime ends.
			base.breakAngle = base.footRoll;
		}
		// Then the toe tip takes over, the ball lifting about it, up to the roll where the ankle is closest. As it does, the ball's peel
		// eases off until the foot is straight: ankle, ball and tip in one line. The unwind is a smoothstep of the extra roll over the
		// span the ball has to unwind, so it starts and ends with no slope and the foot never pops. Rotating the straight foot about
		// the tip then ends where the hip, ankle and tip are in one line, the foot hanging down the leg.
		const double ballPeel = std::clamp(base.footRoll, 0.0, std::max(base.breakAngle, 0.0));
		const double span = ballPeel - straightBallPeel(chain, frame, ankleRestPosition);
		const auto unwindAt = [&](double extra)
		{
			if (span <= VectorMath::kTiny)
			{
				return 0.0;
			}
			const double t = std::clamp(extra / span, 0.0, 1.0);
			return span * t * t * (3.0 - 2.0 * t);
		};
		const auto tipDistanceAt = [&](double extra)
		{
			Channels turned = base;
			turned.footRoll += extra;
			turned.ballUnwind = unwindAt(extra);
			return distanceOf(turned);
		};
		// The cap is on the foot's pitch, the roll less what the ball unwound, so the unwound span is room on top of it.
		const double tipMax = std::max(kMaxAutoRoll - ballMax, 0.0) + std::max(span, 0.0);
		const double tipClosest = searchRoll(tipDistanceAt, -1.0, tipMax);
		const double fullRoll = ballMax + tipClosest;

		// How far to go along that roll is not found by solving for the roll that reaches: that roll swings wildly where the distance is
		// flat (as the hip nears the hanging line, and wherever the reach is only just lost) and asks for a lot of turn for a hip pulled back,
		// where turning barely helps. It is a share of the full roll instead, set by two smooth things. How much of what the roll can win the
		// leg still needs (x, 1 once the hang can't win it) and how much it can win at all, against the size of the foot (w: a hip pulled
		// straight back is won by almost nothing, so the foot hardly turns). Both are smooth in the hip, so the roll is too, and the ankle
		// that falls short of the reach is the limb's stretch and the foot's carry to take up.
		const double reduction = startDistance - tipDistanceAt(tipClosest);
		const double footSize = footLength(chain, ankleRestPosition);
		if (fullRoll <= VectorMath::kTiny || reduction <= VectorMath::kTiny || footSize <= VectorMath::kTiny)
		{
			return result;
		}
		const double needed = std::clamp((startDistance - reach) / reduction, 0.0, 1.0);
		const double won = std::clamp(reduction / (kFootShareForFullRoll * footSize), 0.0, 1.0);
		double roll = fullRoll * (needed + needed * needed * (1.0 - needed)) * won * won * (3.0 - 2.0 * won);
		// The share is never more than the roll that just reaches. More lifts the ankle higher than the hip's rise needs, which puts it
		// closer to the hip than the leg's reach and bends the knee as the hips go up. Less leaves the leg straight, and the carry takes
		// up the shortfall. Where that exact roll swings wildly (the hang, the first loss of reach) the share is the smaller one.
		// It aims a hair past the reach, not at it, so the leg stays fully extended with the ankle clear of where it would start to fold.
		double reaching = fullRoll;
		const double aim = reach * kReachMargin;
		const double ballReaching = hasBallRegime ? searchRoll(ballDistanceAt, aim, kMaxAutoRoll) : 0.0;
		if (hasBallRegime && withinReach(ballDistanceAt(ballReaching), aim))
		{
			reaching = ballReaching;
		}
		else
		{
			const double tipReaching = searchRoll(tipDistanceAt, aim, tipMax);
			if (withinReach(tipDistanceAt(tipReaching), aim))
			{
				reaching = ballMax + tipReaching;
			}
		}
		roll = std::min(roll, reaching);

		if (roll <= ballMax)
		{
			result.extraRoll = roll;
			result.breakAngle = std::max(channels.breakAngle, channels.footRoll + roll);
			return result;
		}
		const double tipRoll = roll - ballMax;
		result.extraRoll = roll;
		result.breakAngle = base.breakAngle;
		result.ballUnwind = unwindAt(tipRoll);
		return result;
	}
}
