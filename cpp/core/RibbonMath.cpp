#include "RibbonMath.h"
#include "ControlPlacement.h"
#include "SwingTwist.h"

#include <algorithm>
#include <cmath>

namespace RibbonMath
{
	namespace
	{
		constexpr double kPi{ 3.14159265358979323846 };
		// A chord this short has no direction: the rest frame stands in for it (Q-e).
		constexpr double kMinChord{ 1.0e-4 };
		// The volume exponent clamps the length ratio so an extreme pull can't zero or explode the scale (Q-e).
		constexpr double kMinLengthRatio{ 0.25 };
		constexpr double kMaxLengthRatio{ 4.0 };
		// The step of the central difference that turns the displaced curve into a tangent.
		constexpr double kTangentStep{ 1.0e-3 };
		// How much of an interior control's own X axis sets the tangent of the curve through it (the rest is the
		// finite difference of its neighbours).
		constexpr double kControlTangentBlend{ 0.5 };
		// Two control parameters closer than this are the same place on the curve.
		constexpr double kKnotTolerance{ 1.0e-6 };
		// An arc length past the curve's end by less than this share of its length is the end: float error, not overshoot.
		constexpr double kArcTolerance{ 1.0e-9 };

		using VectorMath::add;
		using VectorMath::anyPerpendicular;
		using VectorMath::cross;
		using VectorMath::dot;
		using VectorMath::length;
		using VectorMath::lerp;
		using VectorMath::makeFrame;
		using VectorMath::normalized;
		using VectorMath::origin;
		using VectorMath::rotateByArc;
		using VectorMath::row;
		using VectorMath::scale;
		using VectorMath::sub;

		double clamp01(double v)
		{
			return std::min(1.0, std::max(0.0, v));
		}

		double smoothstep(double t)
		{
			const double s = clamp01(t);
			return s * s * (3.0 - 2.0 * s);
		}

		// ---- the spline ----

		struct Spline
		{
			int count{ 0 };
			double u[MaxControls]{};
			Vec3 p[MaxControls];
			Vec3 m[MaxControls];   // dP/du at each knot, leaving it
			// With `split` the tangent arriving at a knot is mIn, not m, so a knot can be a corner (an anchored Ribbon's elbow). Without it a
			// knot has one tangent, and mIn is not read.
			bool split{ false };
			Vec3 mIn[MaxControls];
		};

		// Segment k at t (0 to 1 across it, and past either end the polynomial carries on).
		void evalSegment(const Spline& s, int k, double t, Vec3& outPos, Vec3& outDerivative)
		{
			const double h = s.u[k + 1] - s.u[k];
			const double t2 = t * t;
			const double t3 = t2 * t;
			const double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
			const double h10 = t3 - 2.0 * t2 + t;
			const double h01 = -2.0 * t3 + 3.0 * t2;
			const double h11 = t3 - t2;
			const Vec3& mEnd = s.split ? s.mIn[k + 1] : s.m[k + 1];
			outPos = add(add(scale(s.p[k], h00), scale(s.m[k], h10 * h)), add(scale(s.p[k + 1], h01), scale(mEnd, h11 * h)));
			const double d00 = (6.0 * t2 - 6.0 * t) / h;
			const double d10 = 3.0 * t2 - 4.0 * t + 1.0;
			const double d01 = (-6.0 * t2 + 6.0 * t) / h;
			const double d11 = 3.0 * t2 - 2.0 * t;
			outDerivative = add(add(scale(s.p[k], d00), scale(s.m[k], d10)), add(scale(s.p[k + 1], d01), scale(mEnd, d11)));
		}

		// The segment u falls in. At a knot it is the one arriving there.
		int segmentAt(const Spline& s, double u)
		{
			int k = 0;
			while (k < s.count - 2 && u > s.u[k + 1])
			{
				++k;
			}
			return k;
		}

		void evalSpline(const Spline& s, double u, Vec3& outPos, Vec3& outDerivative)
		{
			// Past either end the end segment's polynomial carries on, so a central difference at an end stays central.
			const int k = segmentAt(s, u);
			evalSegment(s, k, (u - s.u[k]) / (s.u[k + 1] - s.u[k]), outPos, outDerivative);
		}

		// ---- parallel transport ----

		// The normals carried along a spline at FrameSamples steps. The normal at a u is read back by interpolation and made
		// perpendicular to the exact tangent, so the frame is smooth and no state outlives the evaluation.
		//
		// A spline with corners (split) is sampled segment by segment instead, SegmentSamples steps each, because the tangent jumps
		// at a corner and projecting the normal onto the new tangent's plane flips it when the corner turns more than a quarter turn. The
		// normal goes through a corner by the shortest rotation that takes the arriving tangent to the leaving one.
		constexpr int SegmentSamples{ 16 };
		struct FrameTable
		{
			Vec3 n[(MaxControls - 1) * (SegmentSamples + 1)];
		};

		void buildFrameTable(const Spline& spline, const Vec3& up0, FrameTable& table)
		{
			Vec3 pos;
			Vec3 d;
			if (spline.split)
			{
				Vec3 normal;
				Vec3 endTangent{ 1.0, 0.0, 0.0 };
				for (int k = 0; k + 1 < spline.count; ++k)
				{
					evalSegment(spline, k, 0.0, pos, d);
					Vec3 tangent = normalized(d, endTangent);
					normal = k == 0 ? normalized(sub(up0, scale(tangent, dot(up0, tangent))), anyPerpendicular(tangent))
						: normalized(rotateByArc(normal, endTangent, tangent), normal);
					table.n[k * (SegmentSamples + 1)] = normal;
					for (int i = 1; i <= SegmentSamples; ++i)
					{
						evalSegment(spline, k, static_cast<double>(i) / SegmentSamples, pos, d);
						tangent = normalized(d, tangent);
						normal = normalized(sub(normal, scale(tangent, dot(normal, tangent))), normal);
						table.n[k * (SegmentSamples + 1) + i] = normal;
					}
					endTangent = tangent;
				}
				return;
			}
			evalSpline(spline, spline.u[0], pos, d);
			Vec3 tangent = normalized(d, { 1.0, 0.0, 0.0 });
			Vec3 normal = normalized(sub(up0, scale(tangent, dot(up0, tangent))), anyPerpendicular(tangent));
			table.n[0] = normal;
			const double span = spline.u[spline.count - 1] - spline.u[0];
			for (int i = 1; i <= FrameSamples; ++i)
			{
				evalSpline(spline, spline.u[0] + span * i / FrameSamples, pos, d);
				tangent = normalized(d, tangent);
				normal = normalized(sub(normal, scale(tangent, dot(normal, tangent))), normal);
				table.n[i] = normal;
			}
		}

		// The curve's length so far at SegmentSamples steps in every segment (a corner is a segment end, so the table sees it). The stretch
		// blend reads it both ways: the arc length at a parameter, and the parameter at an arc length.
		struct ArcTable
		{
			int count{ 0 };
			double u[(MaxControls - 1) * SegmentSamples + 1]{};
			double s[(MaxControls - 1) * SegmentSamples + 1]{};
		};

		void buildArcTable(const Spline& spline, ArcTable& table)
		{
			Vec3 previous;
			Vec3 pos;
			Vec3 d;
			evalSegment(spline, 0, 0.0, previous, d);
			table.u[0] = spline.u[0];
			table.s[0] = 0.0;
			int n = 1;
			for (int k = 0; k + 1 < spline.count; ++k)
			{
				for (int i = 1; i <= SegmentSamples; ++i)
				{
					const double t = static_cast<double>(i) / SegmentSamples;
					evalSegment(spline, k, t, pos, d);
					table.u[n] = i == SegmentSamples ? spline.u[k + 1] : spline.u[k] + (spline.u[k + 1] - spline.u[k]) * t;
					table.s[n] = table.s[n - 1] + length(sub(pos, previous));
					previous = pos;
					++n;
				}
			}
			table.count = n;
		}

		double arcAt(const ArcTable& table, double u)
		{
			int i = 0;
			while (i < table.count - 2 && u > table.u[i + 1])
			{
				++i;
			}
			return table.s[i] + (table.s[i + 1] - table.s[i]) * clamp01((u - table.u[i]) / (table.u[i + 1] - table.u[i]));
		}

		// The parameter at an arc length. Past the curve's end it is the end's parameter, and outExcess is how far past in distance.
		double uAtArc(const ArcTable& table, double arc, double& outExcess)
		{
			outExcess = 0.0;
			const double total = table.s[table.count - 1];
			if (arc >= total)
			{
				outExcess = arc - total;
				return table.u[table.count - 1];
			}
			int i = 0;
			while (i < table.count - 2 && arc > table.s[i + 1])
			{
				++i;
			}
			const double ds = table.s[i + 1] - table.s[i];
			if (ds < 1.0e-12)
			{
				return table.u[i];
			}
			return table.u[i] + (table.u[i + 1] - table.u[i]) * clamp01((arc - table.s[i]) / ds);
		}

		// The frame at t across segment k of a split spline: its tangent and the carried normal.
		void splitFrameAt(const Spline& spline, const FrameTable& table, int k, double t, Vec3& outTangent, Vec3& outNormal)
		{
			Vec3 pos;
			Vec3 d;
			evalSegment(spline, k, t, pos, d);
			outTangent = normalized(d, { 1.0, 0.0, 0.0 });
			const double f = clamp01(t) * SegmentSamples;
			const int i = std::min(static_cast<int>(f), SegmentSamples - 1);
			const int base = k * (SegmentSamples + 1) + i;
			const Vec3 blended = lerp(table.n[base], table.n[base + 1], f - i);
			outNormal = normalized(sub(blended, scale(outTangent, dot(blended, outTangent))), anyPerpendicular(outTangent));
		}

		// The frame's tangent and normal at u (u in the spline's own range). At a corner it is the frame arriving there.
		void frameAt(const Spline& spline, const FrameTable& table, double u, Vec3& outTangent, Vec3& outNormal)
		{
			if (spline.split)
			{
				const int k = segmentAt(spline, u);
				splitFrameAt(spline, table, k, (u - spline.u[k]) / (spline.u[k + 1] - spline.u[k]), outTangent, outNormal);
				return;
			}
			Vec3 pos;
			Vec3 d;
			evalSpline(spline, u, pos, d);
			outTangent = normalized(d, { 1.0, 0.0, 0.0 });
			const double span = spline.u[spline.count - 1] - spline.u[0];
			const double f = clamp01((u - spline.u[0]) / span) * FrameSamples;
			const int k = std::min(static_cast<int>(f), FrameSamples - 1);
			const Vec3 blended = lerp(table.n[k], table.n[k + 1], f - k);
			outNormal = normalized(sub(blended, scale(outTangent, dot(blended, outTangent))), anyPerpendicular(outTangent));
		}

		// The carried frame at u, turned about its tangent by `angle`.
		Mat4 frameMatrix(const Spline& spline, const FrameTable& table, double u, double angle)
		{
			Vec3 tangent;
			Vec3 normal;
			frameAt(spline, table, u, tangent, normal);
			Vec3 pos;
			Vec3 d;
			evalSpline(spline, u, pos, d);
			const Vec3 binormal = cross(tangent, normal);
			const double c = std::cos(angle);
			const double s = std::sin(angle);
			return makeFrame(tangent, add(scale(normal, c), scale(binormal, s)), sub(scale(binormal, c), scale(normal, s)), pos);
		}

		// The total twist of the start and end controls (4.1). Every control between them carries the same ramp, so the ends'
		// twist runs along the whole chain and not only to the next control.
		struct EndTwists
		{
			double start{ 0.0 };
			double end{ 0.0 };

			double at(double u) const
			{
				return start + (end - start) * u;
			}
		};

		// The twist of the ik start's motion about the first ik control's X. The motion turns the control's offset parent matrix, so
		// the control's own local matrix has none of it, and without it the ramp and the bind joints would stay untwisted while the
		// control turns. Takes the control's moved world, which is its unmoved world times the motion, so
		// world * motion * world^-1 equals unmoved * motion * unmoved^-1: the motion in the control's own axes.
		double ikStartTwist(const Input& input, const Mat4& startWorld)
		{
			if (!input.hasIkStart)
			{
				return 0.0;
			}
			return extractTwist(multiply(multiply(startWorld, input.ikStartMotion), inverseRigid(startWorld)));
		}

		// The start's frame is its parent's, so its twist is its own control's alone, plus the ik start's motion when there is one.
		// The end also follows the twist of its plug's motion relative to the start's, so the end plug's parent can twist the
		// ribbon. The animator's startTwist and endTwist are added to those totals, so the offset fades linearly from the start's
		// value to the end's along the ribbon and is not wrapped: an offset past a half turn turns the ribbon that far.
		EndTwists endTwists(const Params& params, const Input& input, int controlCount, double startMotionTwist, double followTwist)
		{
			return { extractTwist(input.local[0]) + startMotionTwist + params.startTwist,
				extractTwist(input.local[controlCount - 1]) + extractTwist(input.endDelta) + followTwist + params.endTwist };
		}

		// The follow's twist about the end control's X: where the follow sits relative to the end now, against at rest, as a rotation
		// in the end's axes. A follow that rides the end gives the rest relative, so 0, and a follow rotated about the end's axis by T
		// gives T. The end's world is read from the end control, so it already has its own twist in it.
		double followTwist(const Input& input, const Mat4& endWorld, const Mat4& endRestWorld)
		{
			if (!input.hasFollow)
			{
				return 0.0;
			}
			const Mat4 relativeNow = multiply(input.followWorld, inverseRigid(endWorld));
			const Mat4 relativeRest = multiply(input.followRestWorld, inverseRigid(endRestWorld));
			return extractTwist(multiply(inverseRigid(relativeRest), relativeNow));
		}

		// ---- the base curve: start and end only ----

		struct Base
		{
			Spline spline;
			FrameTable table;
			// With an fk chain: each fk control's roll away from its rest about the curve (fkRollDeltas), leaving its knot and arriving at it.
			// They are one value except at a corner.
			double fkRollOut[MaxControls]{};
			double fkRollIn[MaxControls]{};
		};

		// A control's X axis as a direction down the chain.
		Vec3 forwardAxis(const Mat4& world, const Setup& setup, const Vec3& fallback)
		{
			return normalized(scale(row(world, 0), setup.chainSign), fallback);
		}

		// A two-point spline from the start to the end, with the end handles the aim blends and the roundness set. Also the ends of an
		// fk chain's base curve.
		void makeEnds(const Setup& setup, const Params& params, const Mat4& startWorld, const Mat4& endWorld, Spline& spline)
		{
			const Vec3 p0 = origin(startWorld);
			Vec3 p1 = origin(endWorld);
			Vec3 chord = sub(p1, p0);
			double chordLength = length(chord);
			Vec3 dir0;
			Vec3 dir1;
			if (chordLength < kMinChord)
			{
				// The ends sit on each other: the rest frame stands in, so the node never builds a singular matrix.
				chordLength = setup.restLength;
				p1 = add(p0, scale(setup.restTangent, chordLength));
				dir0 = setup.restTangent;
				dir1 = setup.restTangent;
			}
			else
			{
				const Vec3 aim = scale(chord, 1.0 / chordLength);
				dir0 = normalized(lerp(forwardAxis(startWorld, setup, aim), aim, clamp01(params.startAimBlend)), aim);
				dir1 = normalized(lerp(forwardAxis(endWorld, setup, aim), aim, clamp01(params.endAimBlend)), aim);
			}

			const double handle = chordLength * std::max(0.0, params.bendRoundness);
			spline.count = 2;
			spline.u[0] = 0.0;
			spline.u[1] = 1.0;
			spline.p[0] = p0;
			spline.p[1] = p1;
			spline.m[0] = scale(dir0, handle);
			spline.m[1] = scale(dir1, handle);
		}

		// The frame table of a base curve, carrying the rest up vector from the start.
		void finishBase(const Setup& setup, Base& base)
		{
			Vec3 pos;
			Vec3 d;
			evalSpline(base.spline, 0.0, pos, d);
			const Vec3 up0 = rotateByArc(setup.restUp, setup.restTangent, normalized(d, setup.restTangent));
			buildFrameTable(base.spline, up0, base.table);
		}

		void makeBase(const Setup& setup, const Params& params, const Mat4& startWorld, const Mat4& endWorld, Base& base)
		{
			makeEnds(setup, params, startWorld, endWorld, base.spline);
			finishBase(setup, base);
		}

		// Makes knots corners (an anchored Ribbon's elbow): each side of a corner leaves it along its own chord, so a segment between two
		// corners is a straight line and the curve through them is the polyline. `softness` blends back to the smooth tangents the knots
		// already hold: 0 is the corner, 1 leaves them as they are. isCorner marks the interior knots that are corners (null: all of
		// them), and the two ends take the chord of their one segment too when `ends` is set.
		void softenCorners(Spline& spline, double softness, const bool* isCorner, bool ends)
		{
			const double s = clamp01(softness);
			spline.split = true;
			for (int k = 0; k < spline.count; ++k)
			{
				spline.mIn[k] = spline.m[k];
			}
			for (int k = 0; k < spline.count; ++k)
			{
				const bool isEnd = k == 0 || k == spline.count - 1;
				if (isEnd ? !ends : (isCorner != nullptr && !isCorner[k]))
				{
					continue;
				}
				if (k + 1 < spline.count)
				{
					const Vec3 chordOut = scale(sub(spline.p[k + 1], spline.p[k]), 1.0 / (spline.u[k + 1] - spline.u[k]));
					spline.m[k] = lerp(chordOut, spline.m[k], s);
				}
				if (k > 0)
				{
					const Vec3 chordIn = scale(sub(spline.p[k], spline.p[k - 1]), 1.0 / (spline.u[k] - spline.u[k - 1]));
					spline.mIn[k] = lerp(chordIn, spline.mIn[k], s);
				}
			}
		}

		// The base curve of an fk chain: through the fk controls' positions, with the ends' handles from makeEnds and each
		// interior tangent blended from its neighbours and its own X axis, as the detail curve's are. Two fk controls are makeBase.
		void makeFkBase(const Setup& setup, const Params& params, const Mat4* fkWorld, Base& base)
		{
			const int last = setup.fkCount - 1;
			Spline ends;
			makeEnds(setup, params, fkWorld[0], fkWorld[last], ends);
			Spline& spline = base.spline;
			spline.count = setup.fkCount;
			for (int k = 0; k <= last; ++k)
			{
				spline.u[k] = setup.fkKnotU[k];
				spline.p[k] = origin(fkWorld[k]);
			}
			spline.p[last] = ends.p[1];
			spline.m[0] = ends.m[0];
			spline.m[last] = ends.m[1];
			for (int k = 1; k < last; ++k)
			{
				const Vec3 difference = scale(sub(spline.p[k + 1], spline.p[k - 1]), 1.0 / (spline.u[k + 1] - spline.u[k - 1]));
				const Vec3 differenceDirection = normalized(difference, { 1.0, 0.0, 0.0 });
				const Vec3 direction = normalized(lerp(differenceDirection, forwardAxis(fkWorld[k], setup, differenceDirection), kControlTangentBlend), differenceDirection);
				spline.m[k] = scale(direction, length(difference));
			}
			if (setup.fkAnchors)
			{
				softenCorners(spline, params.cornerSoftness, nullptr, true);
			}
			finishBase(setup, base);
		}

		// How far a Y axis is turned about a tangent from the carried normal, in (-pi, pi].
		double rollFrom(const Vec3& tangent, const Vec3& normal, const Vec3& y)
		{
			const Vec3 flat = sub(y, scale(tangent, dot(y, tangent)));
			return std::atan2(dot(flat, cross(tangent, normal)), dot(flat, normal));
		}

		// How far a control's Y axis is turned about the curve's tangent from the carried normal at u. The curve only carries a
		// direction, so this is how an fk control's roll reaches the ik controls.
		double rollAbout(const Base& base, double u, const Mat4& world)
		{
			Vec3 tangent;
			Vec3 normal;
			frameAt(base.spline, base.table, u, tangent, normal);
			return rollFrom(tangent, normal, row(world, 1));
		}

		// The roll at fk knot k, on the side the curve leaves it (leaving) or arrives at it. Only a corner has two sides. A joint at a corner
		// has its axes on the bone the curve leaves along, so for the side that arrives its Y axis is first turned back through the corner,
		// the shortest rotation that takes the leaving tangent to the arriving one: a joint that is only bent there has no roll on either
		// side, and one that is twisted has the twist it was given.
		double rollAtKnot(const Base& base, int k, bool leaving, const Mat4& world)
		{
			if (!base.spline.split)
			{
				return rollAbout(base, base.spline.u[k], world);
			}
			Vec3 tangent;
			Vec3 normal;
			splitFrameAt(base.spline, base.table, leaving ? k : k - 1, leaving ? 0.0 : 1.0, tangent, normal);
			Vec3 y = row(world, 1);
			if (!leaving && k + 1 < base.spline.count)
			{
				Vec3 leavingTangent;
				Vec3 leavingNormal;
				splitFrameAt(base.spline, base.table, k, 0.0, leavingTangent, leavingNormal);
				y = rotateByArc(y, leavingTangent, tangent);
			}
			return rollFrom(tangent, normal, y);
		}

		// Each fk control's roll away from its rest roll, unwrapped along the chain so a turn past pi doesn't flip the ik controls.
		void fkRollDeltas(const Setup& setup, const Base& base, const Mat4* fkWorld, double* outLeaving, double* outArriving)
		{
			const int last = setup.fkCount - 1;
			for (int k = 0; k <= last; ++k)
			{
				if (k == 0)
				{
					outLeaving[0] = wrapAngle(rollAtKnot(base, 0, true, fkWorld[0]) - setup.fkRollRest[0]);
					outArriving[0] = outLeaving[0];
					continue;
				}
				const double arriving = rollAtKnot(base, k, false, fkWorld[k]) - setup.fkRollRestIn[k];
				outArriving[k] = outLeaving[k - 1] + wrapAngle(arriving - outLeaving[k - 1]);
				if (k == last)
				{
					outLeaving[k] = outArriving[k];
					continue;
				}
				const double leaving = rollAtKnot(base, k, true, fkWorld[k]) - setup.fkRollRest[k];
				outLeaving[k] = outArriving[k] + wrapAngle(leaving - outArriving[k]);
			}
		}

		// The fk rolls interpolated linearly at u: from the roll leaving a knot to the one arriving at the next. At a knot itself the
		// side is asked for.
		double fkRollAt(const Setup& setup, const double* leaving, const double* arriving, double u, bool leavingSide)
		{
			int k = 0;
			if (leavingSide)
			{
				while (k < setup.fkCount - 2 && u >= setup.fkKnotU[k + 1] - kKnotTolerance)
				{
					++k;
				}
			}
			else
			{
				while (k < setup.fkCount - 2 && u > setup.fkKnotU[k + 1] + kKnotTolerance)
				{
					++k;
				}
			}
			const double span = setup.fkKnotU[k + 1] - setup.fkKnotU[k];
			const double s = clamp01((u - setup.fkKnotU[k]) / span);
			return leaving[k] + (arriving[k + 1] - leaving[k]) * s;
		}

		// Step one of the controls: start and end as given, and the base curve through them. With an fk chain, the chain is composed
		// first, the base curve goes through it, and the end ik controls float on that curve. An end's frame carries no twist ramp, so
		// it does not depend on the end twists: they can be computed from it afterwards (the end follow reads the end's world).
		void evaluateEndControls(const Setup& setup, const Params& params, const Input& input, Output& output, Base& base)
		{
			const int last = setup.controlCount - 1;
			if (setup.fkCount > 0)
			{
				// Each fk control rides its parent by the rest offset between them, so a rest chain gives the rest worlds.
				for (int k = 0; k < setup.fkCount; ++k)
				{
					if (setup.fkAnchors)
					{
						output.fkOPM[k] = input.fkWorld[k];
						output.fkWorld[k] = input.fkWorld[k];
						continue;
					}
					output.fkOPM[k] = k == 0 ? setup.fkRest[0] : multiply(multiply(setup.fkRest[k], inverseRigid(setup.fkRest[k - 1])), output.fkWorld[k - 1]);
					if (k > 0 && input.pFkHook != nullptr)
					{
						output.fkOPM[k] = input.pFkHook->fkOPM(k, setup.fkRest[k], output.fkOPM[k]);
					}
					output.fkWorld[k] = multiply(input.fkLocal[k], output.fkOPM[k]);
					if (input.pFkHook != nullptr)
					{
						input.pFkHook->solved(k, setup.fkRest[k], output.fkWorld[k]);
					}
				}
				makeFkBase(setup, params, output.fkWorld, base);
				fkRollDeltas(setup, base, output.fkWorld, base.fkRollOut, base.fkRollIn);
				for (const int j : { 0, last })
				{
					// The ends' own twist is in their local matrix, so their frame carries none. Every ik control also turns with the fk
					// chain's roll at its parameter, by its share of it (twistRamp, 1 is 1:1).
					const double angle = setup.fkRollShare[j] * fkRollAt(setup, base.fkRollOut, base.fkRollIn, setup.knotU[j], false);
					output.controlOPM[j] = multiply(setup.ikOffset[j], frameMatrix(base.spline, base.table, setup.knotU[j], angle));
					if (j == 0 && input.hasIkStart)
					{
						output.controlOPM[j] = multiply(output.controlOPM[j], input.ikStartMotion);
					}
					output.controlWorld[j] = multiply(input.local[j], output.controlOPM[j]);
				}
				return;
			}
			output.controlOPM[0] = input.startOPM;
			output.controlOPM[last] = input.endOPM;
			output.controlWorld[0] = multiply(input.local[0], input.startOPM);
			output.controlWorld[last] = multiply(input.local[last], input.endOPM);
			makeBase(setup, params, output.controlWorld[0], output.controlWorld[last], base);
		}

		// An interior control's frame on the base curve, turned about its tangent by `angle`. A control at a corner takes the bisector of the
		// tangents arriving at it and leaving it, so it turns half the bend (the shortest rotation between the two, which stays defined past
		// a quarter turn); every other control, and a corner at full softness where the two tangents are one, takes the curve's own frame.
		Mat4 controlFrame(const Setup& setup, const Base& base, int j, double angle)
		{
			const double u = setup.knotU[j];
			if (setup.fkAnchors && base.spline.split)
			{
				for (int k = 1; k + 1 < setup.fkCount; ++k)
				{
					if (std::fabs(setup.fkKnotU[k] - u) >= kKnotTolerance)
					{
						continue;
					}
					Vec3 arriving;
					Vec3 normal;
					Vec3 leaving;
					Vec3 leavingNormal;
					splitFrameAt(base.spline, base.table, k - 1, 1.0, arriving, normal);
					splitFrameAt(base.spline, base.table, k, 0.0, leaving, leavingNormal);
					const Vec3 tangent = normalized(add(arriving, leaving), arriving);
					const Vec3 carried = rotateByArc(normal, arriving, tangent);
					normal = normalized(sub(carried, scale(tangent, dot(carried, tangent))), anyPerpendicular(tangent));
					const Vec3 binormal = cross(tangent, normal);
					const double c = std::cos(angle);
					const double s = std::sin(angle);
					Vec3 position;
					Vec3 slope;
					evalSpline(base.spline, u, position, slope);
					return makeFrame(tangent, add(scale(normal, c), scale(binormal, s)), sub(scale(binormal, c), scale(normal, s)), position);
				}
			}
			return frameMatrix(base.spline, base.table, u, angle);
		}

		// Step two: the interior controls on the base curve at their parameters, turned by the end twists' ramp.
		void evaluateInteriorControls(const Setup& setup, const Input& input, const EndTwists& twists, Output& output, const Base& base)
		{
			const int last = setup.controlCount - 1;
			for (int j = 1; j < last; ++j)
			{
				double angle = setup.chainSign * twists.at(setup.knotU[j]);
				if (setup.fkCount > 0)
				{
					angle += setup.fkRollShare[j] * fkRollAt(setup, base.fkRollOut, base.fkRollIn, setup.knotU[j], false);
				}
				output.controlOPM[j] = multiply(setup.ikOffset[j], controlFrame(setup, base, j, angle));
				output.controlWorld[j] = multiply(input.local[j], output.controlOPM[j]);
			}
		}

		// ---- the detail curve and its layers ----

		struct Detail
		{
			const Setup* pSetup{ nullptr };
			const Params* pParams{ nullptr };
			Spline spline;
			FrameTable table;
			// each control's total twist: the ends' ramp at its parameter plus its own, leaving it and arriving at it (one value except at a
			// corner, where the anchor's roll is measured on each side)
			double twistOut[MaxControls]{};
			double twistIn[MaxControls]{};
			Vec3 axisScale[MaxControls];
			double lengthRatio{ 1.0 };

			// The index of the control segment u falls in, and where in it (0 to 1).
			void segmentOf(double u, int& outK, double& outS) const
			{
				const double* knots = pSetup->knotU;
				int k = 0;
				while (k < pSetup->controlCount - 2 && u > knots[k + 1])
				{
					++k;
				}
				outK = k;
				outS = clamp01((u - knots[k]) / (knots[k + 1] - knots[k]));
			}

			double twistAt(double u) const
			{
				int k;
				double s;
				segmentOf(u, k, s);
				return twistOut[k] + (twistIn[k + 1] - twistOut[k]) * s;
			}

			Vec3 scaleAt(double u) const
			{
				int k;
				double s;
				segmentOf(u, k, s);
				return lerp(axisScale[k], axisScale[k + 1], smoothstep(s));
			}

			// The curve's tangent, the carried normal turned by the twist, and the third axis.
			void twistedFrame(double u, Vec3& outTangent, Vec3& outY, Vec3& outZ) const
			{
				Vec3 normal;
				frameAt(spline, table, u, outTangent, normal);
				const Vec3 binormal = cross(outTangent, normal);
				const double angle = twistAt(u);
				const double c = std::cos(angle);
				const double s = std::sin(angle);
				outY = add(scale(normal, c), scale(binormal, s));
				outZ = sub(scale(binormal, c), scale(normal, s));
			}

			// A sine's envelope: fades in over `falloff` of the ribbon from an end. A falloff of 0 is no fade.
			static double fade(double distanceFromEnd, double falloff)
			{
				return falloff <= 0.0 ? 1.0 : smoothstep(distanceFromEnd / falloff);
			}

			// The curve with the sine laid on, after the twist (Q-d).
			Vec3 displaced(double u) const
			{
				Vec3 pos;
				Vec3 d;
				evalSpline(spline, u, pos, d);
				Vec3 tangent;
				Vec3 y;
				Vec3 z;
				twistedFrame(u, tangent, y, z);
				const double restLength = pSetup->restLength;
				const double envelope = fade(u, pParams->sineStartFalloff) * fade(1.0 - u, pParams->sineEndFalloff);
				const double wave = pParams->sineAmplitude * restLength * envelope * std::sin(2.0 * kPi * (pParams->sineFrequency * u + pParams->sinePhase));
				const Vec3 direction = add(scale(y, std::cos(pParams->sineOrient)), scale(z, std::sin(pParams->sineOrient)));
				return add(pos, scale(direction, wave));
			}

			// The cross-section scale from the volume profile: a quadratic through the three weights.
			double crossScaleAt(double u) const
			{
				const double w = pParams->scaleStart * 2.0 * (u - 0.5) * (u - 1.0)
					+ pParams->scaleMid * -4.0 * u * (u - 1.0)
					+ pParams->scaleEnd * 2.0 * u * (u - 0.5);
				return std::pow(lengthRatio, -0.5 * clamp01(pParams->volumePreserve) * w);
			}
		};

		void makeDetail(const Setup& setup, const Params& params, const Input& input, const EndTwists& twists, const Output& output, const Base& base, Detail& detail)
		{
			const int count = setup.controlCount;
			detail.pSetup = &setup;
			detail.pParams = &params;
			Spline& spline = detail.spline;
			spline.count = count;
			for (int j = 0; j < count; ++j)
			{
				spline.u[j] = setup.knotU[j];
				spline.p[j] = origin(output.controlWorld[j]);
			}
			// The ends take the base curve's handles (aim blend and roundness). A two-control ribbon is the base curve.
			spline.m[0] = base.spline.m[0];
			const int baseLast = base.spline.count - 1;
			spline.m[count - 1] = base.spline.split ? base.spline.mIn[baseLast] : base.spline.m[baseLast];
			for (int j = 1; j < count - 1; ++j)
			{
				const Vec3 difference = scale(sub(spline.p[j + 1], spline.p[j - 1]), 1.0 / (spline.u[j + 1] - spline.u[j - 1]));
				const Vec3 differenceDirection = normalized(difference, { 1.0, 0.0, 0.0 });
				const Vec3 direction = normalized(lerp(differenceDirection, forwardAxis(output.controlWorld[j], setup, differenceDirection), kControlTangentBlend), differenceDirection);
				spline.m[j] = scale(direction, length(difference));
			}
			if (setup.fkAnchors)
			{
				// The controls at the anchors' corners are corners of this curve too, at the same softness, so the curve through the bind
				// joints rounds nothing the base curve does not. The ends already took the base's.
				softenCorners(spline, params.cornerSoftness, setup.corner, false);
			}

			Vec3 pos;
			Vec3 d;
			evalSpline(spline, spline.u[0], pos, d);
			buildFrameTable(spline, rotateByArc(setup.restUp, setup.restTangent, normalized(d, setup.restTangent)), detail.table);

			double liveLength = 0.0;
			for (int j = 0; j < count; ++j)
			{
				const Mat4& local = input.local[j];
				detail.axisScale[j] = { length(row(local, 0)), length(row(local, 1)), length(row(local, 2)) };
				// Twists are angles about a control's own X. The frame turns about the forward tangent, which is -X when the chain runs back.
				detail.twistOut[j] = setup.chainSign * (twists.at(setup.knotU[j]) + extractTwist(local));
				detail.twistIn[j] = detail.twistOut[j];
				if (j + 1 < count)
				{
					liveLength += length(sub(spline.p[j + 1], spline.p[j]));
				}
			}
			detail.twistOut[0] = setup.chainSign * twists.start;
			detail.twistIn[0] = detail.twistOut[0];
			detail.twistOut[count - 1] = setup.chainSign * twists.end;
			detail.twistIn[count - 1] = detail.twistOut[count - 1];
			if (setup.fkCount > 0)
			{
				// The fk chain's roll about the curve is twist the skin must follow, an anchored Ribbon's anchors and a fkStyle ribbon's fk controls
				// alike: it eases between them like the ends' ramp. The ik controls' own frames already carry it (evaluateInteriorControls),
				// but the detail curve starts from the rest up, so without this the bind joints stay untwisted while the ik controls turn.
				// fkRoll is already about the forward tangent, so chainSign is not applied again. The share is the ik control's, so the
				// bind joints turn with the control however much of the roll the template lets through.
				for (int j = 0; j < count; ++j)
				{
					detail.twistOut[j] += setup.fkRollShare[j] * fkRollAt(setup, base.fkRollOut, base.fkRollIn, setup.knotU[j], true);
					detail.twistIn[j] += setup.fkRollShare[j] * fkRollAt(setup, base.fkRollOut, base.fkRollIn, setup.knotU[j], false);
				}
			}
			detail.lengthRatio = std::min(kMaxLengthRatio, std::max(kMinLengthRatio, liveLength / setup.restLength));
		}

		// The bind joint's frame at u. `extra` moves it on along the tangent there: a stretch below 1 keeps joints the curve is too short
		// to hold running on past its end, as an ik spline does, and the cubic would curve away if it were asked for a parameter beyond 1.
		//
		// `side` is for the two bind joints standing at a corner (an anchored Ribbon's elbow): -1 for the one on the bone the curve arrives
		// along, +1 for the one on the bone it leaves along, `cornerU` the corner's parameter. Each takes its own side's tangent and twist,
		// so with the corner sharp they keep their two bones' orientations, and with it smooth both read the one tangent. A stretch below 1
		// moves them along the curve, and each then stays on its own side of the corner. 0 is every other joint.
		Mat4 bindFrame(const Detail& detail, double u, double extra = 0.0, int side = 0, double cornerU = 0.0)
		{
			const double uA = u - kTangentStep;
			const double uB = u + kTangentStep;
			const Vec3 p = detail.displaced(u);

			const Setup& setup = *detail.pSetup;
			int corner = 0;
			for (int k = 1; side != 0 && k < setup.controlCount; ++k)
			{
				corner = std::fabs(setup.knotU[k] - cornerU) < std::fabs(setup.knotU[corner] - cornerU) ? k : corner;
			}
			// A pair at an end has no curve on one side, so it reads the curve like any joint.
			const int segment = side < 0 ? corner - 1 : corner;
			const bool atCorner = side != 0 && segment >= 0 && segment + 1 < setup.controlCount && corner > 0 && corner + 1 < setup.controlCount;

			Vec3 curveTangent;
			Vec3 normal;
			Vec3 tangent;
			double angle;
			if (atCorner)
			{
				const double lo = setup.knotU[segment];
				const double hi = setup.knotU[segment + 1];
				const double uSide = side < 0 ? std::min(u, setup.knotU[corner]) : std::max(u, setup.knotU[corner]);
				splitFrameAt(detail.spline, detail.table, segment, clamp01((uSide - lo) / (hi - lo)), curveTangent, normal);
				// The sine's slope along the curve still turns the joint, as it turns a joint that is not at a corner.
				Vec3 posA;
				Vec3 posB;
				Vec3 dA;
				Vec3 dB;
				evalSpline(detail.spline, uA, posA, dA);
				evalSpline(detail.spline, uB, posB, dB);
				const Vec3 sineSlope = sub(sub(detail.displaced(uB), detail.displaced(uA)), sub(posB, posA));
				tangent = normalized(add(scale(curveTangent, length(sub(posB, posA))), sineSlope), curveTangent);
				angle = side > 0 && u <= setup.knotU[corner] ? detail.twistOut[corner] : detail.twistAt(uSide);
			}
			else
			{
				frameAt(detail.spline, detail.table, u, curveTangent, normal);
				tangent = normalized(sub(detail.displaced(uB), detail.displaced(uA)), curveTangent);
				angle = detail.twistAt(u);
			}
			normal = normalized(sub(normal, scale(tangent, dot(normal, tangent))), anyPerpendicular(tangent));
			const Vec3 binormal = cross(tangent, normal);
			const double c = std::cos(angle);
			const double s = std::sin(angle);
			const Vec3 y = add(scale(normal, c), scale(binormal, s));
			const Vec3 z = sub(scale(binormal, c), scale(normal, s));

			const Vec3 axes = detail.scaleAt(u);
			const double crossScale = detail.crossScaleAt(u);
			return makeFrame(scale(tangent, axes.x), scale(y, axes.y * crossScale), scale(z, axes.z * crossScale), extra > 0.0 ? add(p, scale(tangent, extra)) : p);
		}

		// Which side of a corner bind joint i is on: -1 or +1 for the two joints of a pair, 0 for any other. The build gives a pair one
		// shared parameter (nothing else does, since two joints never sit on one place without being a pair), so the node stores nothing for it.
		int bindSide(const Setup& setup, int i)
		{
			if (!setup.fkAnchors)
			{
				return 0;
			}
			if (i + 1 < setup.bindCount && setup.bindU[i + 1] == setup.bindU[i])
			{
				return -1;
			}
			return i > 0 && setup.bindU[i - 1] == setup.bindU[i] ? 1 : 0;
		}

		// Everything but the bind joints: the end and interior controls and the detail curve. Setup uses it to read the rest curve.
		void evaluateCore(const Setup& setup, const Params& params, const Input& input, Output& output, Detail& detail)
		{
			Base base;
			evaluateEndControls(setup, params, input, output, base);
			const int last = setup.controlCount - 1;
			const double startMotionTwist = ikStartTwist(input, output.controlWorld[0]);
			const double endFollowTwist = followTwist(input, output.controlWorld[last], input.endOPM);
			const EndTwists twists = endTwists(params, input, setup.controlCount, startMotionTwist, endFollowTwist);
			evaluateInteriorControls(setup, input, twists, output, base);
			makeDetail(setup, params, input, twists, output, base, detail);
		}

		// The stretch to evaluate with. A ribbon built before bindRestArc existed has none stored (every arc 0), which would pin every joint to the
		// start, so it stays at a stretch of 1 until it is rebuilt. A ribbon with fewer than two joints has no spacing to keep.
		double effectiveStretch(const Setup& setup, const Params& params)
		{
			const bool hasRestArc = setup.bindCount > 1 && setup.bindRestArc[setup.bindCount - 1] > kMinChord;
			return hasRestArc ? clamp01(params.stretch) : 1.0;
		}

		// Where bind joint i sits on the live curve for a stretch below 1: its parameter, and how far it runs on past the curve's end.
		void stretchedPlacement(const ArcTable& arc, const Setup& setup, double stretch, int i, double& outU, double& outExtra)
		{
			outU = setup.bindU[i];
			outExtra = 0.0;
			const double total = arc.s[arc.count - 1];
			if (total < kMinChord)
			{
				return;
			}
			double excess;
			const double uFixed = uAtArc(arc, setup.bindRestArc[i], excess);
			outU = uFixed + stretch * (setup.bindU[i] - uFixed);
			outExtra = excess <= kArcTolerance * total ? 0.0 : (1.0 - stretch) * excess;
		}

		// The first and last bind joint's displacement from where a stretch of 1 puts them, which the end sockets follow.
		void jointShifts(const Detail& detail, const ArcTable& arc, const Setup& setup, double stretch, Output& output)
		{
			const int joints[2]{ 0, setup.bindCount - 1 };
			Vec3* const shifts[2]{ &output.startJointShift, &output.endJointShift };
			for (int k = 0; k < 2; ++k)
			{
				double u;
				double extra;
				stretchedPlacement(arc, setup, stretch, joints[k], u, extra);
				*shifts[k] = sub(origin(bindFrame(detail, u, extra)), origin(bindFrame(detail, setup.bindU[joints[k]])));
			}
		}
	}

	Mat4 inverseRigid(const Mat4& a)
	{
		Mat4 result;
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				result.m[r][c] = a.m[c][r];
			}
		}
		const Vec3 o = origin(a);
		for (int c = 0; c < 3; ++c)
		{
			result.m[3][c] = -(o.x * result.m[0][c] + o.y * result.m[1][c] + o.z * result.m[2][c]);
		}
		return result;
	}

	double wrapAngle(double angle)
	{
		return angle - 2.0 * kPi * std::floor((angle + kPi) / (2.0 * kPi));
	}

	double extractTwist(const Mat4& local)
	{
		const double rows[3][3]{ { local.m[0][0], local.m[0][1], local.m[0][2] }, { local.m[1][0], local.m[1][1], local.m[1][2] }, { local.m[2][0], local.m[2][1], local.m[2][2] } };
		return SwingTwist::twistAboutX(rows);
	}

	void markAnchorCorners(Setup& setup)
	{
		for (int j = 0; j < setup.controlCount; ++j)
		{
			setup.corner[j] = false;
			for (int k = 1; k + 1 < setup.fkCount; ++k)
			{
				setup.corner[j] = setup.corner[j] || std::fabs(setup.knotU[j] - setup.fkKnotU[k]) < kKnotTolerance;
			}
		}
	}

	bool fkKnots(const Mat4* fkRest, int fkCount, double* outU)
	{
		double chords[MaxControls]{};
		double total = 0.0;
		for (int k = 0; k + 1 < fkCount; ++k)
		{
			chords[k] = length(sub(origin(fkRest[k + 1]), origin(fkRest[k])));
			if (chords[k] < kMinChord)
			{
				return false;
			}
			total += chords[k];
		}
		double running = 0.0;
		for (int k = 0; k < fkCount; ++k)
		{
			outU[k] = k == fkCount - 1 ? 1.0 : running / total;
			running += chords[k];
		}
		return true;
	}

	void fkRollRests(Setup& setup)
	{
		Base base;
		makeFkBase(setup, Params{}, setup.fkRest, base);
		const int last = setup.fkCount - 1;
		for (int k = 0; k <= last; ++k)
		{
			setup.fkRollRest[k] = rollAtKnot(base, k, k < last, setup.fkRest[k]);
			setup.fkRollRestIn[k] = k > 0 ? rollAtKnot(base, k, false, setup.fkRest[k]) : setup.fkRollRest[0];
		}
	}

	bool validateTwistRamp(const TwistRamp& ramp, std::string& outReason)
	{
		if (ramp.empty())
		{
			outReason = "needs at least one [position, share] pair";
			return false;
		}
		for (std::size_t i = 0; i < ramp.size(); ++i)
		{
			const double position = ramp[i][0];
			const double share = ramp[i][1];
			if (!(position >= 0.0 && position <= 1.0))
			{
				outReason = "pair " + std::to_string(i) + " has position " + std::to_string(position) + ", which is outside 0 to 1";
				return false;
			}
			if (i > 0 && !(position > ramp[i - 1][0]))
			{
				outReason = "pair " + std::to_string(i) + " has position " + std::to_string(position) + ", which does not come after the one before it";
				return false;
			}
			if (!(share >= 0.0 && share <= 1.0))
			{
				outReason = "pair " + std::to_string(i) + " has share " + std::to_string(share) + ", which is outside 0 to 1";
				return false;
			}
		}
		return true;
	}

	void applyTwistRamp(Setup& setup, const TwistRamp& ramp)
	{
		if (ramp.empty())
		{
			return;
		}
		for (int j = 0; j < setup.controlCount; ++j)
		{
			const double u = setup.knotU[j];
			if (u <= ramp.front()[0])
			{
				setup.fkRollShare[j] = ramp.front()[1];
				continue;
			}
			setup.fkRollShare[j] = ramp.back()[1];
			for (std::size_t i = 1; i < ramp.size(); ++i)
			{
				if (u <= ramp[i][0])
				{
					const double s = (u - ramp[i - 1][0]) / (ramp[i][0] - ramp[i - 1][0]);
					setup.fkRollShare[j] = ramp[i - 1][1] + (ramp[i][1] - ramp[i - 1][1]) * s;
					break;
				}
			}
		}
	}

	namespace
	{
		// Which way the controls' X axes run against the chain: each one dotted with the chord that leaves it (the last with the one
		// that arrives). +1 when they run down it, -1 when they point back up it.
		double chainSignOf(const Mat4* rest, int count)
		{
			double alignment = 0.0;
			for (int j = 0; j < count; ++j)
			{
				const int chord = std::min(j, count - 2);
				alignment += dot(row(rest[j], 0), sub(origin(rest[chord + 1]), origin(rest[chord])));
			}
			return alignment < 0.0 ? -1.0 : 1.0;
		}

		// The one setup builder. forcedKnotU is null when the knots are the controls' chord shares, and fkAnchors says the fk chain is
		// given as world frames (Setup::fkAnchors).
		bool buildSetupImpl(const Mat4* controlRest, int controlCount, const Mat4* bindRest, int bindCount, const Mat4* fkRest, int fkCount, const double* forcedKnotU, bool fkAnchors, Setup& outSetup, const char*& outReason)
		{
			if (controlCount < 2 || controlCount > MaxControls)
			{
				outReason = "the ribbon needs between 2 and 8 control joints";
				return false;
			}
			if (bindCount < 2 || bindCount > MaxBindJoints)
			{
				outReason = "the ribbon needs between 2 and 64 bind joints";
				return false;
			}

			if (fkCount != 0 && (fkCount < 2 || fkCount > MaxControls))
			{
				outReason = "the fk chain needs between 2 and 8 controls";
				return false;
			}

			Setup setup;
			setup.controlCount = controlCount;
			setup.bindCount = bindCount;
			setup.fkCount = fkCount;
			setup.fkAnchors = fkAnchors;
			for (int k = 0; k < fkCount; ++k)
			{
				setup.fkRest[k] = fkRest[k];
			}
			if (fkCount > 0 && !fkKnots(fkRest, fkCount, setup.fkKnotU))
			{
				outReason = "two neighbouring fk controls sit on each other, so the fk chain has no length between them";
				return false;
			}

			double chords[MaxControls]{};
			double total = 0.0;
			for (int j = 0; j + 1 < controlCount; ++j)
			{
				chords[j] = length(sub(origin(controlRest[j + 1]), origin(controlRest[j])));
				if (chords[j] < kMinChord)
				{
					outReason = "two neighbouring control joints sit on each other, so the ribbon has no length between them";
					return false;
				}
				total += chords[j];
			}
			setup.restLength = total;
			double running = 0.0;
			for (int j = 0; j < controlCount; ++j)
			{
				setup.knotU[j] = forcedKnotU ? forcedKnotU[j] : (j == controlCount - 1 ? 1.0 : running / total);
				running += chords[j];
			}

			if (fkAnchors)
			{
				markAnchorCorners(setup);
			}

			// A bind joint's parameter: the closest point of the control polyline, by its share of the chord's u span.
			for (int i = 0; i < bindCount; ++i)
			{
				const Vec3 p = origin(bindRest[i]);
				double bestDistance = -1.0;
				for (int j = 0; j + 1 < controlCount; ++j)
				{
					const Vec3 a = origin(controlRest[j]);
					const Vec3 ab = sub(origin(controlRest[j + 1]), a);
					const double t = clamp01(dot(sub(p, a), ab) / dot(ab, ab));
					const double distance = length(sub(p, add(a, scale(ab, t))));
					if (bestDistance < 0.0 || distance < bestDistance)
					{
						bestDistance = distance;
						setup.bindU[i] = setup.knotU[j] + t * (setup.knotU[j + 1] - setup.knotU[j]);
					}
				}
			}

			// Two bind joints standing in one place at a corner are a pair (an anchored Ribbon with a hard elbow and a joint for each bone).
			// They get one parameter, the corner's exactly, which is how bindSide finds them again.
			if (fkAnchors)
			{
				const double pairTolerance = ControlPlacement::BindTolerance * total;
				for (int i = 1; i + 2 < bindCount; ++i)
				{
					if (length(sub(origin(bindRest[i + 1]), origin(bindRest[i]))) >= pairTolerance)
					{
						continue;
					}
					int corner = -1;
					for (int j = 1; j + 1 < controlCount; ++j)
					{
						if (setup.corner[j] && (corner < 0 || std::fabs(setup.knotU[j] - setup.bindU[i]) < std::fabs(setup.knotU[corner] - setup.bindU[i])))
						{
							corner = j;
						}
					}
					setup.bindU[i] = corner < 0 ? setup.bindU[i] : setup.knotU[corner];
					setup.bindU[i + 1] = setup.bindU[i];
					++i;
				}
			}

			setup.chainSign = chainSignOf(controlRest, controlCount);

			setup.restTangent = forwardAxis(controlRest[0], setup, { 1.0, 0.0, 0.0 });
			const Vec3 y = row(controlRest[0], 1);
			setup.restUp = normalized(sub(y, scale(setup.restTangent, dot(y, setup.restTangent))), anyPerpendicular(setup.restTangent));

			// The interior controls' offsets from the base curve at rest, then the bind joints' from the detail curve with the
			// interior controls where they were built.
			const Params defaults{};
			Input input;
			input.startOPM = controlRest[0];
			input.endOPM = controlRest[controlCount - 1];
			if (fkAnchors)
			{
				for (int k = 0; k < fkCount; ++k)
				{
					input.fkWorld[k] = fkRest[k];
				}
			}
			Base base;
			if (fkCount > 0)
			{
				makeFkBase(setup, defaults, setup.fkRest, base);
				fkRollRests(setup);
			}
			else
			{
				makeBase(setup, defaults, controlRest[0], controlRest[controlCount - 1], base);
			}
			for (int j = fkCount > 0 ? 0 : 1; j < (fkCount > 0 ? controlCount : controlCount - 1); ++j)
			{
				setup.ikOffset[j] = multiply(controlRest[j], inverseRigid(j > 0 && j + 1 < controlCount ? controlFrame(setup, base, j, 0.0) : frameMatrix(base.spline, base.table, setup.knotU[j], 0.0)));
			}

			Output output;
			Detail detail;
			evaluateCore(setup, defaults, input, output, detail);
			ArcTable arc;
			buildArcTable(detail.spline, arc);
			for (int i = 0; i < bindCount; ++i)
			{
				setup.bindOffset[i] = multiply(bindRest[i], inverseRigid(bindFrame(detail, setup.bindU[i], 0.0, bindSide(setup, i), setup.bindU[i])));
				setup.bindRestArc[i] = arcAt(arc, setup.bindU[i]);
			}

			outSetup = setup;
			outReason = "";
			return true;
		}
	}

	bool buildSetup(const Mat4* controlRest, int controlCount, const Mat4* bindRest, int bindCount, const Mat4* fkRest, int fkCount, Setup& outSetup, const char*& outReason)
	{
		return buildSetupImpl(controlRest, controlCount, bindRest, bindCount, fkRest, fkCount, nullptr, false, outSetup, outReason);
	}

	bool buildAnchoredSetup(const Mat4* anchorRest, int anchorCount, const double* controlU, int controlCount, const Mat4* bindRest, int bindCount, Setup& outSetup, Mat4* outControlRest, const char*& outReason)
	{
		if (anchorCount < 2 || anchorCount > MaxControls || controlCount < 2 || controlCount > MaxControls)
		{
			outReason = "the ribbon needs between 2 and 8 anchors and between 2 and 8 control joints";
			return false;
		}
		if (std::fabs(controlU[0]) > kKnotTolerance || std::fabs(controlU[controlCount - 1] - 1.0) > kKnotTolerance)
		{
			outReason = "the first and last control must sit at the start and end of the curve";
			return false;
		}
		for (int j = 0; j + 1 < controlCount; ++j)
		{
			if (controlU[j + 1] - controlU[j] < kKnotTolerance)
			{
				outReason = "two neighbouring controls sit at the same place on the curve";
				return false;
			}
		}

		// The anchors' curve at rest. Its frame carries the first anchor's orientation, so the controls on it do too: the half-turn a
		// mirrored chain keeps (X running back) is the first anchor's own difference from the curve's frame, and every control takes it.
		Setup curveSetup;
		curveSetup.fkCount = anchorCount;
		curveSetup.fkAnchors = true;   // the curve at rest has the corners the live one has by default
		for (int k = 0; k < anchorCount; ++k)
		{
			curveSetup.fkRest[k] = anchorRest[k];
		}
		if (!fkKnots(anchorRest, anchorCount, curveSetup.fkKnotU))
		{
			outReason = "two neighbouring anchors sit on each other, so the curve has no length between them";
			return false;
		}
		curveSetup.chainSign = chainSignOf(anchorRest, anchorCount);
		curveSetup.restTangent = forwardAxis(anchorRest[0], curveSetup, { 1.0, 0.0, 0.0 });
		const Vec3 anchorY = row(anchorRest[0], 1);
		curveSetup.restUp = normalized(sub(anchorY, scale(curveSetup.restTangent, dot(anchorY, curveSetup.restTangent))), anyPerpendicular(curveSetup.restTangent));
		Base base;
		makeFkBase(curveSetup, Params{}, anchorRest, base);
		Mat4 startFrame = frameMatrix(base.spline, base.table, 0.0, 0.0);
		Mat4 anchorRotation = anchorRest[0];
		for (int c = 0; c < 3; ++c)
		{
			startFrame.m[3][c] = 0.0;
			anchorRotation.m[3][c] = 0.0;
		}
		const Mat4 turn = multiply(anchorRotation, inverseRigid(startFrame));
		for (int j = 0; j < controlCount; ++j)
		{
			Mat4 frame = frameMatrix(base.spline, base.table, controlU[j], 0.0);
			const Vec3 position = origin(frame);
			for (int c = 0; c < 3; ++c)
			{
				frame.m[3][c] = 0.0;
			}
			outControlRest[j] = multiply(turn, frame);
			outControlRest[j].m[3][0] = position.x;
			outControlRest[j].m[3][1] = position.y;
			outControlRest[j].m[3][2] = position.z;
		}

		return buildSetupImpl(outControlRest, controlCount, bindRest, bindCount, anchorRest, anchorCount, controlU, true, outSetup, outReason);
	}

	void evaluateEnds(const Setup& setup, const Params& params, const Input& input, Output& output)
	{
		Base base;
		evaluateEndControls(setup, params, input, output, base);

		// Below a stretch of 1 the end joints leave the end controls, so the sockets need the curve. It is built here without the end
		// follow (the input is the caller's, and the blind array passes none), which only the twist of the interior controls would notice.
		const double stretch = effectiveStretch(setup, params);
		if (stretch < 1.0)
		{
			Output full;
			Detail detail;
			evaluateCore(setup, params, input, full, detail);
			ArcTable arc;
			buildArcTable(detail.spline, arc);
			jointShifts(detail, arc, setup, stretch, output);
		}
	}

	void evaluate(const Setup& setup, const Params& params, const Input& input, Output& output)
	{
		Detail detail;
		evaluateCore(setup, params, input, output, detail);

		const double stretch = effectiveStretch(setup, params);
		if (stretch >= 1.0)
		{
			for (int i = 0; i < setup.bindCount; ++i)
			{
				output.bindOPM[i] = multiply(setup.bindOffset[i], bindFrame(detail, setup.bindU[i], 0.0, bindSide(setup, i), setup.bindU[i]));
			}
			return;
		}

		// Each joint moves from where the control polyline's share puts it toward its rest arc length along this curve. The blend is in
		// the parameter so the joints keep their order, and the volume follows the same blend so a ribbon that keeps its length does not squash.
		ArcTable arc;
		buildArcTable(detail.spline, arc);
		detail.lengthRatio = 1.0 + stretch * (detail.lengthRatio - 1.0);
		for (int i = 0; i < setup.bindCount; ++i)
		{
			double u;
			double extra;
			stretchedPlacement(arc, setup, stretch, i, u, extra);
			output.bindOPM[i] = multiply(setup.bindOffset[i], bindFrame(detail, u, extra, bindSide(setup, i), setup.bindU[i]));
		}
		if (setup.bindCount > 0)
		{
			jointShifts(detail, arc, setup, stretch, output);
		}
	}
}
