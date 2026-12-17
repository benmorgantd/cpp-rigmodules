#pragma once

#include "core/ControlChannels.h"
#include "core/PoseBlend.h"
#include "core/PoseFile.h"
#include "maya/shared/RigTraversal.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDGModifier.h>
#include <maya/MEulerRotation.h>
#include <maya/MFnAttribute.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MStatus.h>
#include <maya/MStringArray.h>

// Scene side of the animation interface: a control's channels, and the pose tools that iterate them.
// A channel is a keyable attribute a tool may write (DagUtils::isChannelWritable). Its rest is the attribute's
// default. Every function displays its own errors. The pose functions queue their writes: the caller runs the modifier.
class RigPoseScene
{
public:
	// How a channel's value is read and written.
	enum class ValueKind
	{
		kDouble,
		kFloat,
		kInt,
		kShort,
		kBool,
		kEnum,
		kAngle,
		kDistance
	};

	struct Channel
	{
		MPlug plug;
		ControlChannel info;        // rest, min and max in UI units
		ValueKind kind = ValueKind::kDouble;
		double rest = 0.0;          // in internal units (radians, centimeters)
		int transformIndex = -1;    // index into kDefaultTransformValues (translate, rotate, scale), or -1
	};

	// Declares how a custom channel mirrors, as an attribute category (ChannelMirror). Every keyable attribute a
	// module or constraint adds to a control must call this before the attribute is added: getControlChannels fails
	// on one that didn't. Built-in channels (transforms, visibility) need nothing and copy.
	static MStatus setMirrorMode(MFnAttribute& fnAttr, bool negate);

	// Queues a keyable, storable enum channel on a control, with its mirror mode declared (setMirrorMode), through the
	// caller's modifier so undo and redo replay it. The control must exist in the scene: the caller runs doIt before
	// wiring the attribute. labels[i] is the label of value i, and defaultIndex is the rest.
	static MStatus addEnumChannel(
		const MObject& oControl,
		const char* name,
		const std::vector<std::string>& labels,
		short defaultIndex,
		bool negate,
		MDagModifier& dagMod);

	// The same for a double clamped to [min, max] (a blend, a stretch). defaultValue is the rest.
	static MStatus addDoubleChannel(
		const MObject& oControl,
		const char* name,
		double defaultValue,
		double min,
		double max,
		bool negate,
		MDagModifier& dagMod);

	// The same for an unbounded angle (a roll) with a rest of restDegrees, 0 unless given (a foot's breakAngle rests at 30). Shown in
	// degrees, stored in radians like any angle.
	static MStatus addAngleChannel(
		const MObject& oControl,
		const char* name,
		bool negate,
		MDagModifier& dagMod,
		double restDegrees = 0.0);

	// A channel's value between internal units (radians, centimeters) and the UI units a pose file holds.
	static double toUiUnits(const Channel& channel, double internal);
	static double fromUiUnits(const Channel& channel, double ui);

	// The channel's current value in internal units.
	static double getChannelValue(const Channel& channel);

	// The control's channels in channel box order.
	static MStatus getControlChannels(const MObject& oControl, std::vector<Channel>& outChannels);

	// A control's current rotation in its own rotate order (the order carries to fitLocalToChannels).
	static MEulerRotation getControlRotation(const MObject& oControl);

	// What fitLocalToChannels did.
	struct LocalFit
	{
		std::vector<std::size_t> written;   // indices into the channels it gave a value
		bool hasShear = false;              // the matrix has shear, which the channels can't hold
		bool leavesChannels = false;        // a transform channel is locked or driven and its kept value differs from the matrix
	};

	// The control's transform channel values that reproduce a local matrix, written into values (internal units, by
	// channel index). The rotation is the euler nearest inOutRotation in its rotate order, and becomes the new
	// inOutRotation, so a run of frames doesn't flip. A transform channel the control lacks (locked or driven) keeps its
	// current value on oControl, and counts as left out only when that value isn't the matrix's. Shared by the restore
	// (RigInverse) and the matched IK/FK switch.
	static LocalFit fitLocalToChannels(
		const MObject& oControl,
		const std::vector<Channel>& channels,
		const MMatrix& mLocal,
		MEulerRotation& inOutRotation,
		std::vector<double>& values);

	// Keeps a control's world matrix through a change to what drives its space. The control hangs from its module's output
	// (offsetParentMatrix, inheritsTransform off). This reads that output, runs `change`, reads it again (the module has
	// re-evaluated), then queues the control's translate, rotate and scale as L' = L * OPM_old * OPM_new^-1 and runs the
	// modifier. `change` queues what switches the space (a weight, an enum, a new driver) and must run dagMod.doIt() itself,
	// since the new output can only be read once it has. No module or constraint has to rebuild the blend by hand. A locked or
	// driven channel keeps its value and warns. The one home of the formula, shared by the constraint and slot driver
	// switches and by module-owned spaces (setRigControlSpace).
	static MStatus matchControlAround(const MObject& oControl, MDagModifier& dagMod, const std::function<MStatus()>& change);

	// Every channel of every control in the scope goes to its rest. outChangedNames lists the controls that moved.
	static MStatus zeroRigControls(const RigControlScope& scope, MDGModifier& dgMod, MStringArray& outChangedNames);

	// Every sourceSide control in the scope has its values go onto its mirror control: copied, or negated for a channel
	// that says so. Center controls and the source side keep their values. An empty sourceSide means: the whole rig
	// mirrors from Left, and a set of controls mirrors from their side when they all share one, and from Left otherwise.
	// outChangedNames lists the mirrors that changed.
	static MStatus mirrorRigPose(const RigControlScope& scope, const std::string& sourceSide, MDGModifier& dgMod, MStringArray& outChangedNames);

	// Each Left or Right control in the scope swaps values with its mirror (a pair named from both ends swaps once),
	// and each Center control is reflected across the world YZ plane through its channels (findMirrorAxis).
	// outChangedNames lists the controls that changed.
	static MStatus flipRigPose(const RigControlScope& scope, MDGModifier& dgMod, MStringArray& outChangedNames);

	// A Center control's flip axis: the index (0 to 2) of the local rest axis along world X (findMirrorAxis), or -1 when
	// none is, which leaves the control's channels unable to hold a flipped pose.
	static MStatus getFlipAxis(const MObject& oControl, int& outAxis);

	// Whether a flip (or a mirror of a Center control's keys) negates the channel: a transform channel by its place
	// against the flip axis, any other by its mirror mode.
	static bool isNegatedByFlip(const Channel& channel, int flipAxis);

	// The channel values of every control in the scope, keyed by markup (PoseFile.h). outControlNames lists the controls
	// read, in scope order. pOutChannels, when given, receives each control's channel info (rest, range, type) keyed the
	// same way, for PoseBlend.
	static MStatus getRigPose(
		const RigControlScope& scope,
		PoseMap& outPose,
		MStringArray& outControlNames,
		PoseChannelInfo* pOutChannels = nullptr);

	// Writes a pose onto the controls in the scope, matched by markup. A control the pose lacks keeps its values, and
	// so does a channel it lacks. A control or channel the pose has and the rig lacks is skipped with a warning (a
	// control outside a selection scope is not one). outChangedNames lists the controls that changed.
	static MStatus setRigPose(const RigControlScope& scope, const PoseMap& pose, MDGModifier& dgMod, MStringArray& outChangedNames);

	// The pose as it goes onto the other side, as data, with no scene write: each entry moves to its mirror
	// control, and a channel the mirror negates (a Center control's by its flip axis, any other by its mirror mode) has its
	// value negated. It is a flip: both sides' entries move, so a pose of one side only lands on the other. An entry
	// whose control has no mirror, or that the rig lacks, is skipped with a warning. The same rules as flipRigPose and
	// RigKeyScene::mirrorRigKeys, so the three agree. The mapping uses the whole rig, and setRigPose then writes to the scope.
	static MStatus mirrorPoseData(const RigControlScope& scope, const PoseMap& pose, PoseMap& outMirrored);
};
