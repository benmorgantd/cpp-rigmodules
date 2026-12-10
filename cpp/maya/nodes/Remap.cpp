#include "maya/nodes/Remap.h"
#include "core/Constants.h"
#include "core/VectorMath.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include <maya/MArrayDataBuilder.h>
#include <maya/MArrayDataHandle.h>
#include <maya/MFloatArray.h>
#include <maya/MFnCompoundAttribute.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMessageAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MIntArray.h>
#include <maya/MPlugArray.h>
#include <maya/MRampAttribute.h>

MTypeId RigRemapNode::id(0x00219C);

MObject RigRemapNode::aChannels;
MObject RigRemapNode::aChannelName;
MObject RigRemapNode::aInput;
MObject RigRemapNode::aInMin;
MObject RigRemapNode::aInMax;
MObject RigRemapNode::aOutMin;
MObject RigRemapNode::aOutMax;
MObject RigRemapNode::aClamp;
MObject RigRemapNode::aCurve;
MObject RigRemapNode::aRampPosition;
MObject RigRemapNode::aRampValue;
MObject RigRemapNode::aRampInterp;
MObject RigRemapNode::aOutputs;
MObject RigRemapNode::aRigRoot;

namespace
{
	// The ramp's own children, in the order MRampAttribute::createCurveRamp makes them.
	constexpr unsigned int kRampPositionChild = 0;
	constexpr unsigned int kRampValueChild = 1;
	constexpr unsigned int kRampInterpChild = 2;
}

RigRemapNode::RigRemapNode()
{
}
RigRemapNode::~RigRemapNode()
{
}

void* RigRemapNode::creator()
{
	return new RigRemapNode();
}

MStatus RigRemapNode::defineAttributeEditorTemplate()
{
	// Maya looks for AE<nodeType>Template as a global MEL procedure. It is defined here, not shipped as a .mel file, so it exists
	// whenever the plugin does, with or without the module file.
	static const char* const kTemplate = R"MEL(
global proc rigRemapAddRamp(string $plug, int $channel)
{
	string $name = "rigRemapRamp" + $channel;
	string $position = `attrFieldSliderGrp -label "Selected Position" ($name + "Position")`;
	string $value = `attrFieldSliderGrp -label "Selected Value" ($name + "Value")`;
	string $interp = `attrEnumOptionMenuGrp -label "Interpolation" ($name + "Interp")`;
	string $widget = `gradientControl -attribute $plug -width 240 -height 90 $name`;
	gradientControl -edit -scc $value $widget;
	gradientControl -edit -spc $position $widget;
	gradientControl -edit -sic $interp $widget;
}

global proc rigRemapChannelsNew(string $plug)
{
	columnLayout -adjustableColumn true rigRemapChannelsCol;
	setParent ..;
	rigRemapChannelsReplace($plug);
}

global proc rigRemapChannelsReplace(string $plug)
{
	string $node = plugNode($plug);
	string $old[] = `columnLayout -query -childArray rigRemapChannelsCol`;
	for ($child in $old)
	{
		deleteUI $child;
	}
	setParent rigRemapChannelsCol;
	int $indices[] = `getAttr -multiIndices ($node + ".@CHANNELS@")`;
	for ($i in $indices)
	{
		string $channel = $node + ".@CHANNELS@[" + $i + "]";
		frameLayout -label ("Channel " + $i) -collapsable true -collapse false -marginWidth 4;
		columnLayout -adjustableColumn true;
		string $fields[] = { @FIELDS@ };
		for ($field in $fields)
		{
			attrControlGrp -attribute ($channel + "." + $field);
		}
		rigRemapAddRamp(($channel + ".@CURVE@"), $i);
		setParent ..;
		setParent ..;
	}
	setParent ..;
}

global proc AErigRemapTemplate(string $node)
{
	editorTemplate -beginScrollLayout;
	editorTemplate -beginLayout "Channels" -collapse 0;
	editorTemplate -callCustom "rigRemapChannelsNew" "rigRemapChannelsReplace" "@CHANNELS@";
	editorTemplate -endLayout;
	editorTemplate -addExtraControls;
	editorTemplate -endScrollLayout;
}
)MEL";
	// The attribute names come from RemapAttr, so a rename there reaches the template. The procedures stay defined after the plugin
	// unloads (MEL has no way to undefine a global procedure); they are harmless, and the next load redefines them.
	std::string text(kTemplate);
	std::string fields;
	for (const char* field : { RemapAttr::ChannelName, RemapAttr::Input, RemapAttr::InMin, RemapAttr::InMax, RemapAttr::OutMin, RemapAttr::OutMax, RemapAttr::Clamp })
	{
		fields += std::string(fields.empty() ? "\"" : ", \"") + field + "\"";
	}
	const std::pair<const char*, std::string> substitutions[] = { { "@CHANNELS@", RemapAttr::Channels }, { "@CURVE@", RemapAttr::Curve }, { "@FIELDS@", fields } };
	for (const auto& [token, value] : substitutions)
	{
		for (std::size_t at = text.find(token); at != std::string::npos; at = text.find(token, at + value.size()))
		{
			text.replace(at, std::strlen(token), value);
		}
	}
	return MGlobal::executeCommand(MString(text.c_str()));
}

MStatus RigRemapNode::initialize()
{
	MStatus status;
	MFnCompoundAttribute cAttr;
	MFnNumericAttribute nAttr;
	MFnTypedAttribute tAttr;
	MFnMessageAttribute msgAttr;

	// Rig-builder data, not animator channels: not keyable, so none of it goes into poses. The input stays connectable.
	const auto addNumber = [&](MObject& oAttr, const char* name, MFnNumericData::Type type, double defaultValue)
	{
		oAttr = nAttr.create(name, name, type, defaultValue, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nAttr.setStorable(true);
		nAttr.setKeyable(false);
		return MStatus(MStatus::kSuccess);
	};

	aChannels = cAttr.create(RemapAttr::Channels, RemapAttr::Channels, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(cAttr.setArray(true));

	aChannelName = tAttr.create(RemapAttr::ChannelName, RemapAttr::ChannelName, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	tAttr.setStorable(true);
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aInput, RemapAttr::Input, MFnNumericData::kDouble, 0.0));
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aInMin, RemapAttr::InMin, MFnNumericData::kDouble, 0.0));
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aInMax, RemapAttr::InMax, MFnNumericData::kDouble, 1.0));
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aOutMin, RemapAttr::OutMin, MFnNumericData::kDouble, 0.0));
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aOutMax, RemapAttr::OutMax, MFnNumericData::kDouble, 1.0));
	CHECK_MSTATUS_AND_RETURN_IT(addNumber(aClamp, RemapAttr::Clamp, MFnNumericData::kBoolean, 1.0));

	aCurve = MRampAttribute::createCurveRamp(RemapAttr::Curve, RemapAttr::Curve, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	for (MObject* oChild : { &aChannelName, &aInput, &aInMin, &aInMax, &aOutMin, &aOutMax, &aClamp, &aCurve })
	{
		CHECK_MSTATUS_AND_RETURN_IT(cAttr.addChild(*oChild));
	}
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aChannels));

	MFnCompoundAttribute fnRamp(aCurve, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	aRampPosition = fnRamp.child(kRampPositionChild, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	aRampValue = fnRamp.child(kRampValueChild, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	aRampInterp = fnRamp.child(kRampInterpChild, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The builder is for an element the datablock does not hold yet (a scene loaded with an output nothing is connected to). A
	// built node has its elements, and compute() writes them in place.
	aOutputs = nAttr.create(RemapAttr::Outputs, RemapAttr::Outputs, MFnNumericData::kDouble, 0.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setArray(true);
	nAttr.setUsesArrayDataBuilder(true);
	nAttr.setWritable(false);
	nAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aOutputs));

	aRigRoot = msgAttr.create(RemapAttr::RigRoot, RemapAttr::RigRoot, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aRigRoot));

	// AFFECTS RELATIONSHIPS. The ramp's own children are what change when a point is sculpted, so they are listed as well as the ramp.
	const MObject* inputs[]{ &aInput, &aInMin, &aInMax, &aOutMin, &aOutMax, &aClamp, &aCurve, &aRampPosition, &aRampValue, &aRampInterp };
	for (const MObject* oInput : inputs)
	{
		CHECK_MSTATUS_AND_RETURN_IT(attributeAffects(*oInput, aOutputs));
	}

	return MStatus::kSuccess;
}

// Reads channel `index` and writes its output. A fixed array holds the points, so nothing is allocated, and every attribute is a static
// MObject, so nothing is looked up by name.
MStatus RigRemapNode::compute(const MPlug& plug, MDataBlock& data)
{
	if (plug.attribute() != aOutputs)
	{
		return MStatus::kUnknownParameter;
	}

	MArrayDataHandle hChannels = data.inputArrayValue(aChannels);
	MArrayDataHandle hOutputs = data.outputArrayValue(aOutputs);

	const auto computeChannel = [&](unsigned int channelIndex)
	{
		double result = 0.0;
		if (hChannels.jumpToElement(channelIndex))
		{
			MDataHandle hChannel = hChannels.inputValue();

			CurveEval::Range range;
			range.inMin = hChannel.child(aInMin).asDouble();
			range.inMax = hChannel.child(aInMax).asDouble();
			range.outMin = hChannel.child(aOutMin).asDouble();
			range.outMax = hChannel.child(aOutMax).asDouble();
			range.clamp = hChannel.child(aClamp).asBool();

			CurveEval::Point points[CurveEval::MaxPoints];
			std::size_t count = 0;
			MArrayDataHandle hRamp(hChannel.child(aCurve));
			const unsigned int rampCount = std::min(hRamp.elementCount(), static_cast<unsigned int>(CurveEval::MaxPoints));
			for (unsigned int k = 0; k < rampCount; ++k)
			{
				if (!hRamp.jumpToArrayElement(k))
				{
					continue;
				}
				MDataHandle hPoint = hRamp.inputValue();
				points[count].position = hPoint.child(aRampPosition).asFloat();
				points[count].value = hPoint.child(aRampValue).asFloat();
				points[count].interp = static_cast<CurveEval::Interp>(hPoint.child(aRampInterp).asShort());
				++count;
			}
			CurveEval::sortByPosition(points, count);
			result = CurveEval::remap(points, count, range, hChannel.child(aInput).asDouble());
		}

		if (hOutputs.jumpToElement(channelIndex))
		{
			hOutputs.outputValue().set(result);
		}
		else
		{
			MArrayDataBuilder builder = hOutputs.builder();
			builder.addElement(channelIndex).set(result);
			hOutputs.set(builder);
		}
	};

	if (plug.isElement())
	{
		computeChannel(plug.logicalIndex());
	}
	else
	{
		for (unsigned int k = 0, n = hChannels.elementCount(); k < n; ++k)
		{
			hChannels.jumpToArrayElement(k);
			computeChannel(hChannels.elementIndex());
		}
	}
	data.setClean(plug);
	return MStatus::kSuccess;
}

// ------------------------------------------------------------------
// Creation
// ------------------------------------------------------------------
MStatus RigRemapNode::createRemap(const RemapBuildArgs& args, MDagModifier& dagMod, MObject& oOutRemap)
{
	MStatus status;

	if (args.channels.empty())
	{
		MGlobal::displayError(MString("Remap ") + args.name.c_str() + " has no channels.");
		return MStatus::kFailure;
	}

	MObject oRemap = dagMod.MDGModifier::createNode(RigRemapNode::id);
	status = dagMod.renameNode(oRemap, args.name.c_str());
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	MPlug pChannels(oRemap, aChannels);
	MPlug pOutputs(oRemap, aOutputs);
	for (unsigned int i = 0; i < args.channels.size(); ++i)
	{
		const RemapChannelBuildArgs& channel = args.channels[i];
		MPlug pChannel = pChannels.elementByLogicalIndex(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueString(pChannel.child(aChannelName), channel.name.c_str()));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pChannel.child(aInMin), channel.range.inMin));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pChannel.child(aInMax), channel.range.inMax));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pChannel.child(aOutMin), channel.range.outMin));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueDouble(pChannel.child(aOutMax), channel.range.outMax));
		CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueBool(pChannel.child(aClamp), channel.range.clamp));

		// Every point of the curve gets the channel's interpolation. The values go through the modifier so a redo brings them back.
		MPlug pCurve = pChannel.child(aCurve);
		for (unsigned int k = 0; k < channel.curve.size(); ++k)
		{
			MPlug pPoint = pCurve.elementByLogicalIndex(k, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pPoint.child(aRampPosition), static_cast<float>(channel.curve[k][0])));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueFloat(pPoint.child(aRampValue), static_cast<float>(channel.curve[k][1])));
			CHECK_MSTATUS_AND_RETURN_IT(dagMod.newPlugValueShort(pPoint.child(aRampInterp), static_cast<short>(channel.interp)));
		}

		if (!channel.source.empty())
		{
			MPlug pSource;
			if (!DagUtils::getPlugFromName(channel.source.c_str(), pSource))
			{
				MGlobal::displayError(MString("Remap ") + args.name.c_str() + ": channel " + channel.name.c_str() + " reads " + channel.source.c_str() + ", which is not a plug.");
				return MStatus::kFailure;
			}
			status = dagMod.connect(pSource, pChannel.child(aInput));
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}

		// Making the output's plug here is what puts its element in the node, so compute() has it to write.
		MPlug pOutput = pOutputs.elementByLogicalIndex(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (!channel.connectTo.empty())
		{
			MPlug pTarget;
			if (!DagUtils::getPlugFromName(channel.connectTo.c_str(), pTarget))
			{
				MGlobal::displayError(MString("Remap ") + args.name.c_str() + ": channel " + channel.name.c_str() + " feeds " + channel.connectTo.c_str() + ", which is not a plug.");
				return MStatus::kFailure;
			}
			status = dagMod.connect(pOutput, pTarget);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}

	if (!args.oRigRoot.isNull())
	{
		MPlug pRigRootRemaps = MFnDependencyNode(args.oRigRoot).findPlug(RigAttr::Remaps, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		if (!pRigRootRemaps.isNull())
		{
			MPlug pSlot = pRigRootRemaps.elementByLogicalIndex(pRigRootRemaps.evaluateNumElements(), &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			status = dagMod.connect(pSlot, MPlug(oRemap, aRigRoot));
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}

	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	oOutRemap = oRemap;
	return MStatus::kSuccess;
}

MStatus RigRemapNode::readChannelsJson(const MObject& oRemap, std::string& outJson)
{
	MStatus status;
	MPlug pChannels(oRemap, aChannels);
	MPlug pOutputs(oRemap, aOutputs);

	nlohmann::json channels = nlohmann::json::array();
	for (unsigned int physical = 0; physical < pChannels.numElements(); ++physical)
	{
		MPlug pChannel = pChannels.elementByPhysicalIndex(physical, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nlohmann::json channel;
		channel[TemplateKey::Name] = pChannel.child(aChannelName).asString().asChar();

		MPlug pInput = pChannel.child(aInput);
		const MPlug pSource = pInput.source();
		if (!pSource.isNull())
		{
			channel[TemplateKey::RemapSource] = DagUtils::templatePathOf(pSource);
		}
		channel[TemplateKey::RemapInMin] = pChannel.child(aInMin).asDouble();
		channel[TemplateKey::RemapInMax] = pChannel.child(aInMax).asDouble();
		channel[TemplateKey::RemapOutMin] = pChannel.child(aOutMin).asDouble();
		channel[TemplateKey::RemapOutMax] = pChannel.child(aOutMax).asDouble();
		channel[TemplateKey::RemapClamp] = pChannel.child(aClamp).asBool();

		MPlug pCurve = pChannel.child(aCurve);
		// The ramp is read through its element plugs: MRampAttribute does not take a ramp that lives inside a compound array.
		std::vector<CurveEval::Point> points(pCurve.numElements());
		for (unsigned int k = 0; k < points.size(); ++k)
		{
			MPlug pPoint = pCurve.elementByPhysicalIndex(k, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			points[k] = { pPoint.child(aRampPosition).asDouble(), pPoint.child(aRampValue).asDouble(),
				static_cast<CurveEval::Interp>(pPoint.child(aRampInterp).asShort()) };
		}
		CurveEval::sortByPosition(points.data(), points.size());

		nlohmann::json curve = nlohmann::json::array();
		bool isMixed = false;
		for (const CurveEval::Point& point : points)
		{
			curve.push_back({ VectorMath::roundedForTemplate(point.position), VectorMath::roundedForTemplate(point.value) });
			isMixed = isMixed || point.interp != points.front().interp;
		}
		channel[TemplateKey::RemapCurve] = curve;
		channel[TemplateKey::RemapInterp] = isMixed ? "mixed" : CurveEval::interpName(points.empty() ? CurveEval::Interp::Linear : points.front().interp);

		// Only the first destination: a channel feeds at most one plug in the template.
		MPlugArray destinations;
		pOutputs.elementByLogicalIndex(pChannel.logicalIndex()).destinations(destinations);
		if (destinations.length() > 0)
		{
			channel[TemplateKey::RemapConnectTo] = DagUtils::templatePathOf(destinations[0]);
		}
		channels.push_back(channel);
	}

	outJson = channels.dump();
	return MStatus::kSuccess;
}
