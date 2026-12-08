#pragma once

// The Ribbon module's math (design/ribbon.md), with no Maya types so it can be checked against closed-form cases.
//
// A virtual ribbon: a piecewise cubic Hermite spline through the control matrices, a frame at any parameter u by parallel
// transport, twist, a sine layer and a scale profile. Everything is a pure function of its inputs:
// no state survives an evaluation, so scrubbing, baking and parallel evaluation cannot change a result.
//
// Matrices are row-major with row vectors (Maya's convention): rows 0 to 2 are the X, Y and Z axes, row 3 the origin.
// Everything is in one space, the "ribbon space" the caller chooses (the rig's rest world, carried by the parent's motion).

#include "VectorMath.h"

#include <array>
#include <string>
#include <vector>

namespace RibbonMath
{
	// The caps that keep evaluation allocation-free. The plan step rejects a template over them.
	inline constexpr int MaxControls{ 8 };
	inline constexpr int MaxBindJoints{ 64 };
	// Frames are carried along the curve at this many steps, and read back by interpolation.
	inline constexpr int FrameSamples{ 32 };

	using VectorMath::Mat4;
	using VectorMath::Vec3;

	using VectorMath::multiply;
	// The inverse of a rigid matrix (orthonormal axes), which every frame the ribbon builds at rest is.
	Mat4 inverseRigid(const Mat4& a);

	inline std::array<double, MaxControls> unitShares()
	{
		std::array<double, MaxControls> shares;
		shares.fill(1.0);
		return shares;
	}

	// The animator's channels, in internal units (angles in radians). The defaults are the rest: the ribbon at its rest
	// controls and these values reproduces the rest pose.
	struct Params
	{
		double startTwist{ 0.0 };           // additive twist at the start and end: added to the ends' own twist, and the total ramps
		                                    // linearly along the whole ribbon, and every control adds its own on top
		double endTwist{ 0.0 };
		double sineAmplitude{ 0.0 };        // a fraction of the rest length
		double sineFrequency{ 1.0 };        // cycles along the whole ribbon
		double sinePhase{ 0.0 };            // cycles
		double sineOrient{ 0.0 };           // angle around the tangent: 0 is the frame's Y, a quarter turn its Z
		double sineStartFalloff{ 0.2 };     // the fraction of the ribbon over which the sine fades in and out
		double sineEndFalloff{ 0.2 };
		double startAimBlend{ 0.0 };        // 0: the end's own X axis sets its tangent, 1: it aims at the other end
		double endAimBlend{ 0.0 };
		double bendRoundness{ 1.0 };        // Hermite handle scale at the ends: 0 is straight, about 0.65 to 1 is rounded
		// With Setup::fkAnchors: how round the corner at an interior anchor (an anchored Ribbon's elbow) is. 0 is a sharp corner: the curve through
		// the anchors is the polyline, a straight line to each side of it. 1 is the smooth curve, with one tangent through the anchor. The
		// default is the rest, so the bind pose is a polyline.
		double cornerSoftness{ 0.0 };
		double volumePreserve{ 0.0 };       // 0 to 1
		// 0 to 1. 1 spreads the bind joints with the control polyline's length, so the ribbon stretches. 0 keeps each joint at its rest
		// arc length along the live curve, and joints past the curve's end carry on along its end tangent. In between blends the two
		// in the curve's parameter, so the joints keep their order.
		double stretch{ 1.0 };
		double scaleStart{ 1.0 };           // the volume profile: weights at the start, the middle and the end
		double scaleMid{ 1.0 };
		double scaleEnd{ 1.0 };
	};

	// What the rest pose fixes. buildSetup fills it, the module stores it on the node, and every evaluation reads it.
	struct Setup
	{
		int controlCount{ 0 };
		int bindCount{ 0 };
		double knotU[MaxControls]{};        // each control's parameter: its share of the rest chord length
		double bindU[MaxBindJoints]{};      // each bind joint's parameter: its rest position projected on the control polyline
		double bindRestArc[MaxBindJoints]{}; // each bind joint's arc length along the rest detail curve from its start (what stretch 0 keeps)
		double restLength{ 0.0 };           // the sum of the rest chords between neighbouring controls
		Vec3 restUp;                        // the start's rest Y axis, made perpendicular to the rest tangent
		Vec3 restTangent;                   // the start's rest X axis, flipped by chainSign so it runs down the chain
		// +1 when the controls' X axes run down the chain, -1 when they point back up it, as in a mirrored limb whose joints keep
		// the other side's axes. Every use of a control's X axis as a direction goes through it, and a twist about that
		// axis is turned about the chain's forward tangent with its sign flipped.
		double chainSign{ 1.0 };
		Mat4 ikOffset[MaxControls];         // an interior control's rest in the base curve's frame at its parameter (every control's,
		                                    // the ends too, when there is an fk chain)
		// The fk chain, when fkCount is above 0: a real chain of controls the base curve passes through, which every ik control
		// then floats on. With no fk chain the base curve is built from the start and end alone.
		int fkCount{ 0 };
		double fkKnotU[MaxControls]{};      // each fk control's parameter: its share of the fk rest chord length (fkKnots)
		Mat4 fkRest[MaxControls];           // each fk control's rest world matrix
		// The fk chain is an anchored Ribbon's anchors: its start, mid and end joint frames, given to every evaluation as world matrices
		// (Input::fkWorld) and not composed from controls. The curve passes through them, the ik controls float on it as in a TwoBoneIk with a ribbon, and
		// their roll about the curve also twists the bind joints, easing from one anchor's to the next (an fk chain's roll only turns
		// the ik controls).
		bool fkAnchors{ false };
		bool corner[MaxControls]{};         // with fkAnchors: the controls that sit at an interior anchor's parameter, whose corner they share
		double fkRollRest[MaxControls]{};   // each fk control's rest roll about the base curve's tangent (what the ik controls' roll is measured from)
		double fkRollRestIn[MaxControls]{}; // the same measured on the side the curve arrives at it: at a corner (Params::cornerSoftness) the two differ
		// How much of the fk roll each ik control takes (the template's twistRamp, applyTwistRamp): the control's roll about the curve is
		// this share of the fk chain's roll at its parameter, and so is the twist the bind joints ease through at it. 1 is all of it.
		std::array<double, MaxControls> fkRollShare{ unitShares() };
		Mat4 bindOffset[MaxBindJoints];     // a bind joint's rest in the detail curve's frame at its parameter
	};

	// What lets a control of the fk chain follow drivers of its own. The chain is composed one control at a time, each on the one before,
	// so a driver's blend has to be made as the chain is walked: evaluate asks the hook for the offset parent matrix of every fk control
	// after the first, giving the one the chain would use, and tells it each control's world as it is solved (so a later control can
	// follow an earlier one). The hook lives in the Maya layer, which holds the drivers.
	struct FkParentHook
	{
		virtual ~FkParentHook() = default;
		virtual Mat4 fkOPM(int k, const Mat4& rest, const Mat4& natural) = 0;
		virtual void solved(int k, const Mat4& rest, const Mat4& world) = 0;
	};

	// What one evaluation reads: each control's local matrix (its channels), and where the start and end sit with no
	// local on (their rest carried by their parents' motion). The interior controls have no OPM input: they ride the curve.
	struct Input
	{
		Mat4 local[MaxControls];
		Mat4 fkLocal[MaxControls];          // the fk controls' local matrices (the chain is composed here, never read from their worlds)
		// The fk chain given as world matrices when setup.fkAnchors is set, instead of composed from fkLocal.
		Mat4 fkWorld[MaxControls];
		Mat4 startOPM;
		Mat4 endOPM;
		// The end plug's motion relative to the start plug's, as a motion of the end control's own channels: the world motion
		// (endOPM = endRest * motion) conjugated by the end's rest rotation, so X is the end's bone axis. Its twist about X joins
		// the end's total twist, so a parent that twists the end (an elbow, a chest) twists the ribbon
		// (design/ribbon-twist-follow.md). The identity at rest.
		Mat4 endDelta;
		// The end follow (fkStyle only): a world matrix the end's twist follows, normally the head's, in the same space as the controls,
		// and its rest. Its twist about the end control's X, measured against the end's world and against the rest, joins the end's
		// total twist (design/ribbon-end-follow.md). Measuring against the end means the end's own twist is not counted twice when
		// the follow rides it. Off by default: the end twist is then what it was.
		bool hasFollow{ false };
		Mat4 followWorld;
		Mat4 followRestWorld;
		// The first ik control's own parent (fkStyle only, design/ribbon-ik-start.md): the world motion, in the space the start's parent
		// carries the ribbon out of, that replaces the start's motion on that control alone. Multiplied onto its offset parent matrix, so
		// the detail curve bends there and the fk chain and the other ik controls keep following the start. Off by default.
		bool hasIkStart{ false };
		Mat4 ikStartMotion;
		// Drivers on the fk controls (fkStyle only). Null when no fk control has one, which is the chain as composed from fkLocal alone.
		FkParentHook* pFkHook{ nullptr };
	};

	struct Output
	{
		Mat4 controlOPM[MaxControls];   // every control's offset parent matrix (no local): start and end as given, the interior on the base curve
		Mat4 controlWorld[MaxControls]; // local * controlOPM
		Mat4 bindOPM[MaxBindJoints];    // every bind joint's frame (the tweaker's offset parent matrix), scale and offset in
		Mat4 fkOPM[MaxControls];        // every fk control's offset parent matrix (no local): the first at its rest, the others on the one before
		Mat4 fkWorld[MaxControls];      // local * fkOPM
		// How far the first and last bind joint sit from where a stretch of 1 puts them (zero at 1): the end and start sockets add it, so a
		// child hung there follows the joint and not the control. Set by evaluate and evaluateEnds.
		Vec3 startJointShift{};
		Vec3 endJointShift{};
	};

	// Each fk control's parameter, its share of the fk rest chord length, for `fkCount` controls. False when two neighbours sit on each other.
	bool fkKnots(const Mat4* fkRest, int fkCount, double* outU);

	// With setup.fkAnchors: marks setup.corner, the controls whose parameter is an interior anchor's, once knotU and fkKnotU are set.
	void markAnchorCorners(Setup& setup);

	// Fills setup.fkRollRest from the fk rest matrices, once setup.fkKnotU, restTangent, restUp and chainSign are set.
	void fkRollRests(Setup& setup);

	// The template's twistRamp: [position, share] pairs along the ribbon, positions in [0, 1].
	using TwistRamp = std::vector<std::array<double, 2>>;
	// True when the ramp is usable: at least one pair, positions finite, in [0, 1] and strictly increasing, shares finite and in [0, 1].
	// Otherwise false, with the reason in outReason.
	bool validateTwistRamp(const TwistRamp& ramp, std::string& outReason);
	// Sets setup.fkRollShare[j] to the ramp at knotU[j], once setup.knotU and controlCount are set: linear between the pairs, and held at
	// the first and last share outside them. An empty ramp leaves every share at 1, which is the roll 1:1. The ramp must be valid.
	void applyTwistRamp(Setup& setup, const TwistRamp& ramp);

	// Fills the Setup from the controls' and the bind joints' rest world matrices, and the fk controls' when `fkCount` is above 0.
	// False, with a reason, when the rest is unusable: a control, fk control or bind count out of range, controls on top of each
	// other, a degenerate chord.
	bool buildSetup(const Mat4* controlRest, int controlCount, const Mat4* bindRest, int bindCount, const Mat4* fkRest, int fkCount, Setup& outSetup, const char*& outReason);

	// The anchored setup: the fk chain is `anchorCount` anchors (2 to 8) whose rest frames the curve passes through. The ik controls
	// are not given but placed on that curve at `controlU` (their parameters, in the anchors' chord-share space: strictly increasing,
	// the first 0 and the last 1, so a control at an anchor's parameter sits on the anchor exactly). Their rest frames come back in
	// outControlRest (controlCount matrices): the position on the curve, with the first anchor's orientation carried along it, so the
	// offsets from the curve are zero and rolling the anchors swings no control off it. A mirrored chain (X running back) keeps that.
	// False, with a reason, when the rest is unusable.
	bool buildAnchoredSetup(const Mat4* anchorRest, int anchorCount, const double* controlU, int controlCount, const Mat4* bindRest, int bindCount, Setup& outSetup, Mat4* outControlRest, const char*& outReason);

	// Only what the end follow cannot move: the fk chain (output.fkOPM, fkWorld) and the two end ik controls (controlOPM and controlWorld at 0 and
	// controlCount - 1). The same values evaluate() gives for them, without the interior controls, the detail curve or the follow. The
	// blind socket array is written from this.
	void evaluateEnds(const Setup& setup, const Params& params, const Input& input, Output& output);

	// The whole evaluation.
	void evaluate(const Setup& setup, const Params& params, const Input& input, Output& output);

	// The twist of a local matrix about its own X axis (the swing-twist split), in (-pi, pi]. Scale is ignored.
	double extractTwist(const Mat4& local);
	// angle wrapped to [-pi, pi).
	double wrapAngle(double angle);
}
