#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// The guide file (design/skeleton-guides.md section 11): the guides that lay out a skeleton, as pins with matrices.
// {
//     "formatVersion": 1,
//     "skeletonHash": "16 hex digits, or empty before a skeleton was made",
//     "scale": 1,
//     "guides": [
//         {"name": "spine_00_M_GDE", "kind": "chain", "side": "Center", "parent": null, "mirror": false, "export": true, "skin": true,
//          "placement": "pins", "jointCount": 4, "planar": false, "pins": {"pin0": [16 numbers], ..., "roll": [16 numbers],
//          "roll0": [16 numbers], ..., "roll3": [16 numbers]}},
//         (a non-planar chain has a "roll<j>" pin per joint, relative to "roll": its turn about X is that joint's own roll)
//         {"name": "finger_00_L_GDE", "kind": "chain", ..., "placement": "curve", "jointCount": 4, "planar": true, "shapeCount": 3,
//          "stretch": false, "spacing": "even", "segmentLengths": [3, 2, 1.5], "pins": {"pin0": ..., "pin2": ..., "roll": ...}},
//         (shapeCount, stretch, spacing and segmentLengths are written, and required, only with placement "curve")
//         {"name": "leg_00_L_GDE", "kind": "limb", "side": "Left", "parent": ["spine_00_M_GDE", 0], "mirror": true, "export": true,
//          "skin": true, "footJoints": true, "endOrient": "plane", "jointNames": ["thigh", "shin", "foot", "ball", "toeTip"],
//          "pins": {"start": [16], "mid": [16], "end": [16], "pole": [16], "ball": [16], "toeTip": [16]}}
//     ]
// }
// One guide per line, sorted by name. "parent" is null or [guide name, joint index or "end"]. A matrix is 16 numbers row by
// row as Maya's MMatrix, translation in the last row, scale included. A guide's first pin (pin0, or start) is relative to its
// parent joint (the set's scale when there is no parent) and every other pin is relative to the first pin, except a joint's roll
// pin, which is relative to the shared roll pin, and a limb's mid, ball and toeTip, which are relative to the limb's plane frame
// (GuideSolve::limbPlaneFrame) so they roll with the plane when the pole moves.
// Like the marker file, nothing here is a rig input: the skeleton stays the only thing a build reads.

#include "VectorMath.h"

#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct UpdateTable;
struct ValidationReport;

// The guide file's version steps. None yet: the format is version 1.
const UpdateTable& guideUpdateTable();

enum class GuideKind
{
	Point,    // one joint with the full frame of its pin
	Chain,    // jointCount joints, one pin each, and a roll pin
	Limb,     // start, mid, end and pole, and with footJoints a ball and a toe tip
	Aim,      // origin, target and up: the aim joint, and the target and up joints the Aim module selects
	Marker,  // no joint: a frame that follows the joint it is parented under
};

enum class GuideEndOrient
{
	Plane,   // the end joint bends on Z only, in the limb's plane
	Pin,     // the end joint takes the full frame of its pin
};

// How a chain's joints are positioned.
enum class GuidePlacement
{
	Pins,    // a pin per joint
	Curve,   // shapeCount shape pins define a curve and the joints ride it
};

// Where a stretched curve chain puts its joints along the curve.
enum class GuideSpacing
{
	Even,   // equal arc length apart
	Ends,   // closer together at both ends
};

// How a curve chain's curve relates to its shape pins.
enum class GuideFit
{
	Through,   // the curve passes through every pin
	Cv,        // the pins are control vertices of a smooth B-spline that starts and ends on the first and last pin, like a Maya CV curve
};

const char* guideKindName(GuideKind kind);
const char* guideEndOrientName(GuideEndOrient endOrient);
const char* guidePlacementName(GuidePlacement placement);
const char* guideSpacingName(GuideSpacing spacing);
const char* guideFitName(GuideFit fit);

// A curve chain's segment lengths as the JSON array text its node stores them in, and back. Text that is not an array of
// numbers gives an empty list.
std::string guideSegmentLengthsText(const std::vector<double>& lengths);
std::vector<double> guideSegmentLengthsFromText(const std::string& text);

// A pin's name is its key in the file. Chain pins are chainPinName(0) to chainPinName(jointCount - 1), roll and, for a
// non-planar chain, jointRollPinName(0) to jointRollPinName(jointCount - 1). A point and
// a marker have chainPinName(0).
namespace GuidePinName
{
	inline constexpr const char* Start{ "start" };
	inline constexpr const char* Mid{ "mid" };
	inline constexpr const char* End{ "end" };
	inline constexpr const char* Pole{ "pole" };
	inline constexpr const char* Ball{ "ball" };
	inline constexpr const char* ToeTip{ "toeTip" };
	inline constexpr const char* Roll{ "roll" };
	inline constexpr const char* Origin{ "origin" };
	inline constexpr const char* Target{ "target" };
	inline constexpr const char* Up{ "up" };
}

std::string chainPinName(int index);

// A non-planar chain's roll pin for joint `index`: "roll0", "roll1", and so on. It comes after the shared "roll" pin in the
// pin order, one per joint, and its matrix is relative to the shared roll pin: its turn about X is that joint's own roll,
// added to the shared one. A planar chain has none.
std::string jointRollPinName(int index);

struct GuidePin
{
	std::string name;
	std::array<double, 16> matrix{ 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0 };
};

// The joint a guide hangs from: a joint of another guide, by index or the last one.
inline constexpr int kEndJoint{ -1 };

struct GuideParent
{
	std::string guide;
	int joint = 0;   // kEndJoint for "end"
};

// One joint's export and skin where they differ from what its role gives (guideJointIsExported, guideJointIsSkinned). A flag
// that is not set leaves that default alone.
struct GuideJointFlags
{
	int joint = 0;
	std::optional<bool> isExported;   // JSON key "export"
	std::optional<bool> isSkinned;    // JSON key "skin"
};

struct Guide
{
	std::string name;
	GuideKind kind{ GuideKind::Point };
	std::string side{ "Center" };
	std::optional<GuideParent> parent;   // none: under the set's root
	bool isMirrored = false;             // JSON key "mirror"
	bool isExported = true;              // JSON key "export"; a marker's default is false
	bool isSkinned = true;               // JSON key "skin"; not written for a marker
	int jointCount = 0;                  // a chain
	bool isPlanar = false;               // JSON key "planar", a chain
	// JSON key "startIndex", a chain, written only when not 0: the number its first joint's name takes, so a chain that continues
	// another can number on from it. A limb's ribbon hangs three joints from the shoulder (armRibbon_00 to 02) and three from the
	// elbow (armRibbon_03 to 05), as two chains, the second with startIndex 3.
	int startIndex = 0;
	GuidePlacement placement{ GuidePlacement::Pins };   // a chain
	// A curve chain's own fields, written to the file only with placement "curve":
	int shapeCount = 2;                  // shape pins, 2 or more
	bool isStretched = false;            // JSON key "stretch": joints spread over the whole curve, else each keeps its segment length
	GuideSpacing spacing{ GuideSpacing::Even };   // when stretched
	GuideFit fit{ GuideFit::Through };   // JSON key "fit", written only when not Through
	std::vector<double> segmentLengths;   // jointCount - 1 lengths, used when not stretched
	GuideEndOrient endOrient{ GuideEndOrient::Plane };   // a limb
	bool hasFootJoints = false;          // JSON key "footJoints", a limb
	std::vector<std::string> jointNames;   // a limb: three names, five with the foot. An aim: the aim, target and up joints
	std::vector<GuideJointFlags> jointFlags;   // JSON key "jointFlags", written only when not empty
	std::vector<GuidePin> pins;            // in guidePinNames order
};

// Whether the joint is exported and whether it is skinned. A joint's entry in jointFlags wins. Without one, the role decides:
// an aim's target and up joints are neither (they only steer the Aim module), a limb's end joint (the ankle or wrist) and its
// ball are skinned whatever the guide's flag says, and every other joint takes the guide's flag.
bool guideJointIsExported(const Guide& guide, int joint);
bool guideJointIsSkinned(const Guide& guide, int joint);

// jointFlags as the JSON array text the guide node stores, and back. Text that is not a valid list gives an empty one.
std::string guideJointFlagsText(const std::vector<GuideJointFlags>& flags);
std::vector<GuideJointFlags> guideJointFlagsFromText(const std::string& text);

struct GuideSet
{
	double scale = 1.0;
	std::string skeletonHash;
	std::vector<Guide> guides;
};

// How many joints a guide makes: 1 for a point, jointCount for a chain, 3 or 5 for a limb, 3 for an aim, 0 for a marker.
int guideJointCount(const Guide& guide);

// How many pins position a chain's joints (not counting the roll pin): jointCount for pins placement, shapeCount for curve.
// A point and a marker have 1. Other kinds name their pins and return 0.
int guideShapePinCount(const Guide& guide);

// Whether the guide has a roll pin per joint (jointRollPinName): a non-planar chain.
bool guideHasJointRollPins(const Guide& guide);

// Whether the pin's matrix is relative to the limb's plane frame (GuideSolve::limbPlaneFrame) and not to the first pin: a
// limb's mid, ball and toeTip. The frame follows the pole, so these pins roll with the plane when it turns.
bool guidePinIsInPlaneFrame(const Guide& guide, const std::string& pinName);

// The pin names a guide must have, in the order the file writes them.
std::vector<std::string> guidePinNames(const Guide& guide);

// Whether the solve reads the pin's rotation, so its display shows axes. Any other pin only gives a position and is drawn as
// a point, so the joints the guide solves are the more prominent drawing. The guide's pins must be named (guide.pins).
bool guidePinUsesRotation(const Guide& guide, std::size_t pinIndex);

// The pin with this name, or null.
const GuidePin* findPin(const Guide& guide, const std::string& name);

// The index of the guide with this name, or -1.
int findGuide(const GuideSet& set, const std::string& name);

// The name the Right guide of a mirrored Left guide takes: "leg_00_L_GDE" gives "leg_00_R_GDE". Empty when the name is not in
// the form <base>_##_<L|R>_GDE (a Center name has no other side).
std::string guideMirrorName(const std::string& name);

// The index of the mirrored guide in the set whose Right guide is called `followerName`, or -1. A guide on the Right may hang
// from that Right guide although the file does not hold it: the Right guide follows its Left source.
int findMirrorSource(const GuideSet& set, const std::string& followerName);

// The name with the lowest index that is not in `taken`, same base and side: "leg_00_L_GDE" gives "leg_01_L_GDE" when
// leg_00_L_GDE is taken, and "leg_00_L_GDE" itself when it is free. Empty when the name is not in the form <base>_##_<L|R|M>_GDE.
std::string guideFreeName(const std::string& name, const std::set<std::string>& taken);

// Sorts guides by name, the order the file uses.
void sortGuides(GuideSet& set);

// Everything a guide set must satisfy to be solved or saved, every problem at once: unique names, a valid side, each kind's
// own fields and exactly its pins, a parent that exists, is not a marker and has the joint, no cycle, and a marker with a
// parent to follow. Guides stay light: nothing else is checked, so any joint may parent any other (design/skeleton-guides.md).
// hasExternalParent: the caller hangs the guides that have no parent here from a joint outside the set (a partial load or
// createRigGuide under a joint of the scene), so a root marker is not missing its joint.
void validateGuides(const GuideSet& set, ValidationReport& report, bool hasExternalParent = false);

// The file text above, with the guides sorted.
std::string serializeGuides(const GuideSet& set);

// Every problem goes into report: bad JSON, a missing, unknown or mistyped key, an unknown formatVersion, and everything
// validateGuides finds. outSet's guides come back sorted. The caller creates nothing when report has errors.
// The stored skeletonHash is kept as text: guides are one way, so a hash that differs from a skeleton's is a status for the
// caller (a stale hash is reported like a stale markers hash), not an error here.
void deserializeGuides(const std::string& text, GuideSet& outSet, ValidationReport& report);

// A partial load, how a preset is used: the guides of `source` with these names, in file order, with the source's scale and
// hash. Nothing is renamed. A guide whose parent is not among them becomes a root and keeps its offsets, so the caller can
// place it under another joint (a marker left with no parent is invalid until the caller gives it one). An empty `names` takes every guide. A name no guide has is an error.
bool extractGuides(const GuideSet& source, const std::vector<std::string>& names, GuideSet& outSet, ValidationReport& report);
