#pragma once

#include "core/CurveEval.h"

#include <array>
#include <string>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MDataBlock.h>
#include <maya/MObject.h>
#include <maya/MPlug.h>
#include <maya/MPxNode.h>
#include <maya/MTypeId.h>

// One channel of a remap to build: what the template's channel says, with the curve already checked.
struct RemapChannelBuildArgs
{
	std::string name;
	std::string source;      // "node.attribute", empty for an input left unconnected
	std::string connectTo;   // "node.attribute", empty for an output left unconnected
	CurveEval::Range range;
	CurveEval::Interp interp = CurveEval::Interp::Linear;
	std::vector<std::array<double, 2>> curve;   // [position, value]
};

// Everything needed to build one remap.
struct RemapBuildArgs
{
	std::string name;
	std::vector<RemapChannelBuildArgs> channels;
	MObject oRigRoot;   // may be null
};

// N scalar channels in one node, each a remap of one input through a curve ramp (design/rbf-and-remap.md). A channel
// normalises its input over inMin..inMax, optionally clamps it to 0..1, looks the result up on its curve and scales the curve's value to
// outMin..outMax. The curve is a Maya curve ramp, so a rigger sculpts it in the Attribute Editor, and compute() reads the ramp's points from the
// datablock and evaluates them in core/CurveEval: it never asks the ramp through a plug, which would read the scene during evaluation.
// Not part of the per-plug matrix chain: it has no matrix in or out, and its outputs feed attributes and other nodes.
class RigRemapNode : public MPxNode
{
public:
	RigRemapNode();
	virtual ~RigRemapNode() override;

	MStatus compute(const MPlug& plug, MDataBlock& data) override;

	static void* creator();
	static MStatus initialize();

	// Defines the node's Attribute Editor template. Maya's own ramp control cannot be built for a ramp nested in a compound array (it
	// names its controls after the last part of the plug, so every channel's would collide, and it splits the plug on dots), so the
	// editor would show an empty line where the curve should be. The template builds the channels' controls and a ramp per channel itself.
	// Called once when the plugin loads. A no-op in a batch session, which has no editor.
	static MStatus defineAttributeEditorTemplate();

	// Makes the node, fills its channels and connects each channel's source and output. The node is named args.name. A source or
	// target that does not name a plug fails the call.
	static MStatus createRemap(const RemapBuildArgs& args, MDagModifier& dagMod, MObject& oOutRemap);

	// The channels of a built node as the template writes them, read from the live ramps, so a sculpt can be pasted back into the template.
	// The text is a JSON list of channel objects. The channel's interp is the one its points share, or "mixed" when the widget set
	// them differently (the template rejects "mixed", so the rigger picks one).
	static MStatus readChannelsJson(const MObject& oRemap, std::string& outJson);

public:
	static MTypeId id;

	static MObject aChannels;      // compound array
	static MObject aChannelName;
	static MObject aInput;
	static MObject aInMin;
	static MObject aInMax;
	static MObject aOutMin;
	static MObject aOutMax;
	static MObject aClamp;
	static MObject aCurve;         // curve ramp: an array of position, value and interp
	static MObject aRampPosition;  // the ramp's children, found once at initialize so compute() looks nothing up by name
	static MObject aRampValue;
	static MObject aRampInterp;
	static MObject aOutputs;       // double array, one per channel in channel order
	static MObject aRigRoot;       // message
};
