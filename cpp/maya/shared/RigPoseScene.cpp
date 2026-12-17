#include "maya/shared/RigPoseScene.h"
#include "core/Constants.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cmath>
#include <set>

#include <maya/MAngle.h>
#include <maya/MDistance.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnNumericData.h>
#include <maya/MFnUnitAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MMatrix.h>
#include <maya/MObjectArray.h>
#include <maya/MObjectHandle.h>
#include <maya/MPxTransform.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>

namespace
{
	// Two values closer than this are the same pose, so a control that is already there isn't reported as changed.
	constexpr double kValueTolerance{ 1e-9 };

	MString channelName(const MObject& oControl, const MObject& oAttr)
	{
		return DagUtils::getPartialPathName(oControl) + "." + MFnAttribute(oAttr).name();
	}

	// Fills the channel's kind, type name, rest and range from a numeric attribute. False for a type that can't be a
	// channel (a compound of numbers, a char).
	bool readNumericChannel(const MObject& oAttr, RigPoseScene::Channel& channel)
	{
		MFnNumericAttribute fnAttr(oAttr);
		switch (fnAttr.unitType())
		{
		case MFnNumericData::kBoolean:
		{
			bool rest = false;
			fnAttr.getDefault(rest);
			channel.kind = RigPoseScene::ValueKind::kBool;
			channel.info.type = "bool";
			channel.rest = rest ? 1.0 : 0.0;
			return true;   // a bool has no range
		}
		case MFnNumericData::kShort:
		case MFnNumericData::kInt:
		{
			int rest = 0;
			fnAttr.getDefault(rest);
			const bool isShort = fnAttr.unitType() == MFnNumericData::kShort;
			channel.kind = isShort ? RigPoseScene::ValueKind::kShort : RigPoseScene::ValueKind::kInt;
			channel.info.type = isShort ? "short" : "long";
			channel.rest = rest;
			break;
		}
		case MFnNumericData::kFloat:
		{
			float rest = 0.0f;
			fnAttr.getDefault(rest);
			channel.kind = RigPoseScene::ValueKind::kFloat;
			channel.info.type = "float";
			channel.rest = rest;
			break;
		}
		case MFnNumericData::kDouble:
		{
			double rest = 0.0;
			fnAttr.getDefault(rest);
			channel.kind = RigPoseScene::ValueKind::kDouble;
			channel.info.type = "double";
			channel.rest = rest;
			break;
		}
		default:
			return false;
		}

		channel.info.hasMin = fnAttr.hasMin();
		channel.info.hasMax = fnAttr.hasMax();
		if (channel.info.hasMin)
		{
			fnAttr.getMin(channel.info.min);
		}
		if (channel.info.hasMax)
		{
			fnAttr.getMax(channel.info.max);
		}
		return true;
	}

	// The same for an angle or a distance. info holds UI units, channel.rest internal units.
	bool readUnitChannel(const MObject& oAttr, RigPoseScene::Channel& channel)
	{
		MFnUnitAttribute fnAttr(oAttr);
		channel.info.hasMin = fnAttr.hasMin();
		channel.info.hasMax = fnAttr.hasMax();

		if (fnAttr.unitType() == MFnUnitAttribute::kAngle)
		{
			MAngle rest;
			fnAttr.getDefault(rest);
			channel.kind = RigPoseScene::ValueKind::kAngle;
			channel.info.type = "doubleAngle";
			channel.rest = rest.asRadians();
			channel.info.rest = rest.as(MAngle::uiUnit());
			MAngle limit;
			if (channel.info.hasMin)
			{
				fnAttr.getMin(limit);
				channel.info.min = limit.as(MAngle::uiUnit());
			}
			if (channel.info.hasMax)
			{
				fnAttr.getMax(limit);
				channel.info.max = limit.as(MAngle::uiUnit());
			}
			return true;
		}
		if (fnAttr.unitType() == MFnUnitAttribute::kDistance)
		{
			MDistance rest;
			fnAttr.getDefault(rest);
			channel.kind = RigPoseScene::ValueKind::kDistance;
			channel.info.type = "doubleLinear";
			channel.rest = rest.asCentimeters();
			channel.info.rest = rest.as(MDistance::uiUnit());
			MDistance limit;
			if (channel.info.hasMin)
			{
				fnAttr.getMin(limit);
				channel.info.min = limit.as(MDistance::uiUnit());
			}
			if (channel.info.hasMax)
			{
				fnAttr.getMax(limit);
				channel.info.max = limit.as(MDistance::uiUnit());
			}
			return true;
		}
		return false;   // time
	}

	// The channel's value in internal units.
	double getValue(const RigPoseScene::Channel& channel)
	{
		switch (channel.kind)
		{
		case RigPoseScene::ValueKind::kFloat:
			return channel.plug.asFloat();
		case RigPoseScene::ValueKind::kInt:
			return channel.plug.asInt();
		case RigPoseScene::ValueKind::kShort:
		case RigPoseScene::ValueKind::kEnum:
			return channel.plug.asShort();
		case RigPoseScene::ValueKind::kBool:
			return channel.plug.asBool() ? 1.0 : 0.0;
		case RigPoseScene::ValueKind::kAngle:
			return channel.plug.asMAngle().asRadians();
		case RigPoseScene::ValueKind::kDistance:
			return channel.plug.asMDistance().asCentimeters();
		default:
			return channel.plug.asDouble();
		}
	}

	// Queues the write when value differs from the channel's current one. outChanged is set, never cleared.
	MStatus setValue(const RigPoseScene::Channel& channel, double value, MDGModifier& dgMod, bool& outChanged)
	{
		if (std::abs(getValue(channel) - value) < kValueTolerance)
		{
			return MStatus::kSuccess;
		}
		outChanged = true;

		switch (channel.kind)
		{
		case RigPoseScene::ValueKind::kFloat:
			return dgMod.newPlugValueFloat(channel.plug, static_cast<float>(value));
		case RigPoseScene::ValueKind::kInt:
			return dgMod.newPlugValueInt(channel.plug, static_cast<int>(std::lround(value)));
		case RigPoseScene::ValueKind::kShort:
		case RigPoseScene::ValueKind::kEnum:
			return dgMod.newPlugValueShort(channel.plug, static_cast<short>(std::lround(value)));
		case RigPoseScene::ValueKind::kBool:
			return dgMod.newPlugValueBool(channel.plug, value != 0.0);
		case RigPoseScene::ValueKind::kAngle:
			return dgMod.newPlugValueMAngle(channel.plug, MAngle(value, MAngle::kRadians));
		case RigPoseScene::ValueKind::kDistance:
			return dgMod.newPlugValueMDistance(channel.plug, MDistance(value, MDistance::kCentimeters));
		default:
			return dgMod.newPlugValueDouble(channel.plug, value);
		}
	}

	// Queues every source channel's value onto the target channel of the same name, negated where the source says
	// so. Warns about a channel the target doesn't have. Values are read now, so two calls with the controls
	// exchanged queue a swap.
	MStatus copyChannels(const MObject& oSource, const MObject& oTarget, MDGModifier& dgMod, MStringArray& outChangedNames)
	{
		std::vector<RigPoseScene::Channel> sourceChannels;
		std::vector<RigPoseScene::Channel> targetChannels;
		MStatus status = RigPoseScene::getControlChannels(oSource, sourceChannels);
		if (status)
		{
			status = RigPoseScene::getControlChannels(oTarget, targetChannels);
		}
		if (!status)
		{
			return status;
		}

		bool changed = false;
		for (const RigPoseScene::Channel& source : sourceChannels)
		{
			const RigPoseScene::Channel* pTarget = nullptr;
			for (const RigPoseScene::Channel& target : targetChannels)
			{
				if (target.info.name == source.info.name)
				{
					pTarget = &target;
					break;
				}
			}
			if (pTarget == nullptr)
			{
				MGlobal::displayWarning(DagUtils::getPartialPathName(oTarget) + " has no writable channel " + source.info.name.c_str()
					+ ", so it keeps its value.");
				continue;
			}

			const double value = getValue(source);
			status = setValue(*pTarget, source.info.negate ? -value : value, dgMod, changed);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}

		if (changed)
		{
			outChangedNames.append(DagUtils::getPartialPathName(oTarget));
		}
		return MStatus::kSuccess;
	}

	// Queues a Center control's reflection across the world YZ plane (see findMirrorAxis).
	MStatus flipCenterControl(const MObject& oControl, MDGModifier& dgMod, MStringArray& outChangedNames)
	{
		int mirrorAxis = -1;
		MStatus status = RigPoseScene::getFlipAxis(oControl, mirrorAxis);
		if (!status)
		{
			return status;
		}
		if (mirrorAxis < 0)
		{
			MGlobal::displayWarning(DagUtils::getPartialPathName(oControl)
				+ " has no rest axis along world X, so its channels can't hold a flipped pose. It keeps its values.");
			return MStatus::kSuccess;
		}

		std::vector<RigPoseScene::Channel> channels;
		status = RigPoseScene::getControlChannels(oControl, channels);
		if (!status)
		{
			return status;
		}

		bool changed = false;
		for (const RigPoseScene::Channel& channel : channels)
		{
			if (RigPoseScene::isNegatedByFlip(channel, mirrorAxis))
			{
				status = setValue(channel, -getValue(channel), dgMod, changed);
				CHECK_MSTATUS_AND_RETURN_IT(status);
			}
		}

		if (changed)
		{
			outChangedNames.append(DagUtils::getPartialPathName(oControl));
		}
		return MStatus::kSuccess;
	}

	// The side a set of controls mirrors from: their side when every Left or Right control among them has the same
	// one, Left otherwise. Center controls don't vote, because they have no other side.
	MStatus inferSourceSide(const MObjectArray& oControls, std::string& outSide)
	{
		outSide.clear();
		for (unsigned int i = 0; i < oControls.length(); ++i)
		{
			ControlMarkup markup;
			MStatus status = RigTraversal::getControlMarkup(oControls[i], markup);
			if (!status)
			{
				return status;
			}
			if (markup.side == SideNames::Center)
			{
				continue;
			}
			if (outSide.empty())
			{
				outSide = markup.side;
			}
			else if (outSide != markup.side)
			{
				outSide = SideNames::Left;
				return MStatus::kSuccess;
			}
		}
		if (outSide.empty())
		{
			outSide = SideNames::Left;
		}
		return MStatus::kSuccess;
	}

	bool containsControl(const MObjectArray& oControls, const MObject& oControl)
	{
		for (unsigned int i = 0; i < oControls.length(); ++i)
		{
			if (MObjectHandle(oControls[i]) == MObjectHandle(oControl))
			{
				return true;
			}
		}
		return false;
	}

	// The controls a flip touches: Left and Right controls as pairs (index for index), and Center controls.
	// A whole rig flips every control. A set of controls flips each control named and its mirror, once per pair.
	MStatus collectFlipControls(const RigControlScope& scope, MObjectArray& oOutLefts, MObjectArray& oOutRights, MObjectArray& oOutCenters)
	{
		oOutLefts.clear();
		oOutRights.clear();
		oOutCenters.clear();

		if (scope.isWholeRig)
		{
			RigControlFilter centerFilter;
			centerFilter.sides.push_back(SideNames::Center);
			MStatus status = RigTraversal::getMirrorControlPairs(scope.oRigRoot, SideNames::Left, oOutLefts, oOutRights);
			if (status)
			{
				status = RigTraversal::getRigControls(scope.oRigRoot, centerFilter, oOutCenters);
			}
			return status;
		}

		for (const char* side : { SideNames::Left, SideNames::Right })
		{
			MObjectArray oSources;
			MObjectArray oMirrors;
			MStatus status = RigTraversal::getMirrorControlPairs(scope.oRigRoot, side, scope.oControls, oSources, oMirrors);
			if (!status)
			{
				return status;
			}

			const bool sourceIsLeft = std::string(side) == SideNames::Left;
			for (unsigned int i = 0; i < oSources.length(); ++i)
			{
				const MObject& oLeft = sourceIsLeft ? oSources[i] : oMirrors[i];
				const MObject& oRight = sourceIsLeft ? oMirrors[i] : oSources[i];
				if (!containsControl(oOutLefts, oLeft))
				{
					oOutLefts.append(oLeft);
					oOutRights.append(oRight);
				}
			}
		}

		for (unsigned int i = 0; i < scope.oControls.length(); ++i)
		{
			ControlMarkup markup;
			MStatus status = RigTraversal::getControlMarkup(scope.oControls[i], markup);
			if (!status)
			{
				return status;
			}
			if (markup.side == SideNames::Center)
			{
				oOutCenters.append(scope.oControls[i]);
			}
		}
		return MStatus::kSuccess;
	}
}

double RigPoseScene::getChannelValue(const Channel& channel)
{
	return getValue(channel);
}

double RigPoseScene::toUiUnits(const Channel& channel, double internal)
{
	switch (channel.kind)
	{
	case ValueKind::kAngle:
		return MAngle(internal, MAngle::kRadians).as(MAngle::uiUnit());
	case ValueKind::kDistance:
		return MDistance(internal, MDistance::kCentimeters).as(MDistance::uiUnit());
	default:
		return internal;
	}
}

double RigPoseScene::fromUiUnits(const Channel& channel, double ui)
{
	switch (channel.kind)
	{
	case ValueKind::kAngle:
		return MAngle(ui, MAngle::uiUnit()).asRadians();
	case ValueKind::kDistance:
		return MDistance(ui, MDistance::uiUnit()).asCentimeters();
	default:
		return ui;
	}
}

MStatus RigPoseScene::setMirrorMode(MFnAttribute& fnAttr, bool negate)
{
	return fnAttr.addToCategory(negate ? ChannelMirror::NegateCategory : ChannelMirror::CopyCategory);
}

namespace
{
	// What every custom channel kind shares: keyable, storable, a mirror mode, queued on the control.
	MStatus queueChannel(MFnAttribute& fnAttr, const MObject& oControl, bool negate, MDagModifier& dagMod)
	{
		MStatus status = fnAttr.setKeyable(true);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = fnAttr.setStorable(true);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = RigPoseScene::setMirrorMode(fnAttr, negate);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MObject oAttr = fnAttr.object(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return dagMod.addAttribute(oControl, oAttr);
	}
}

MStatus RigPoseScene::addEnumChannel(
	const MObject& oControl,
	const char* name,
	const std::vector<std::string>& labels,
	short defaultIndex,
	bool negate,
	MDagModifier& dagMod)
{
	MStatus status;
	MFnEnumAttribute fnEnum;
	MObject oAttr = fnEnum.create(name, name, defaultIndex, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (size_t i = 0; i < labels.size(); ++i)
	{
		status = fnEnum.addField(labels[i].c_str(), static_cast<short>(i));
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return queueChannel(fnEnum, oControl, negate, dagMod);
}

MStatus RigPoseScene::addDoubleChannel(
	const MObject& oControl,
	const char* name,
	double defaultValue,
	double min,
	double max,
	bool negate,
	MDagModifier& dagMod)
{
	MStatus status;
	MFnNumericAttribute fnNumeric;
	MObject oAttr = fnNumeric.create(name, name, MFnNumericData::kDouble, defaultValue, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = fnNumeric.setMin(min);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	status = fnNumeric.setMax(max);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return queueChannel(fnNumeric, oControl, negate, dagMod);
}

MStatus RigPoseScene::addAngleChannel(
	const MObject& oControl,
	const char* name,
	bool negate,
	MDagModifier& dagMod,
	double restDegrees)
{
	MStatus status;
	MFnUnitAttribute fnUnit;
	MObject oAttr = fnUnit.create(name, name, MFnUnitAttribute::kAngle, MAngle(restDegrees, MAngle::kDegrees).asRadians(), &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return queueChannel(fnUnit, oControl, negate, dagMod);
}

MStatus RigPoseScene::getControlChannels(const MObject& oControl, std::vector<Channel>& outChannels)
{
	outChannels.clear();

	MStatus status;
	MFnDependencyNode fnControl(oControl);
	for (unsigned int i = 0; i < fnControl.attributeCount(); ++i)
	{
		MObject oAttr = fnControl.attribute(i, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		MPlug plug(oControl, oAttr);
		if (plug.isArray() || plug.isCompound() || !plug.isKeyable() || !DagUtils::isChannelWritable(plug))
		{
			continue;
		}

		Channel channel;
		channel.plug = plug;
		channel.info.name = MFnAttribute(oAttr).name().asChar();

		bool isSupported = false;
		if (oAttr.hasFn(MFn::kEnumAttribute))
		{
			short rest = 0;
			MFnEnumAttribute(oAttr).getDefault(rest);
			channel.kind = ValueKind::kEnum;
			channel.info.type = "enum";
			channel.rest = rest;
			isSupported = true;
		}
		else if (oAttr.hasFn(MFn::kUnitAttribute))
		{
			isSupported = readUnitChannel(oAttr, channel);
		}
		else if (oAttr.hasFn(MFn::kNumericAttribute))
		{
			isSupported = readNumericChannel(oAttr, channel);
			channel.info.rest = channel.rest;
		}
		if (!isSupported)
		{
			MGlobal::displayError(channelName(oControl, oAttr) + " is keyable, but its type can't be a control channel.");
			return MStatus::kFailure;
		}
		if (channel.kind == ValueKind::kEnum)
		{
			channel.info.rest = channel.rest;
		}

		for (int t = 0; t < 9; ++t)
		{
			if (kDefaultTransformValues[t].attr == oAttr)
			{
				channel.transformIndex = t;
				break;
			}
		}

		// Built-in channels copy. A custom one must say how it mirrors.
		MFnAttribute fnAttr(oAttr);
		if (fnAttr.isDynamic())
		{
			const bool copies = fnAttr.hasCategory(ChannelMirror::CopyCategory);
			const bool negates = fnAttr.hasCategory(ChannelMirror::NegateCategory);
			if (copies == negates)
			{
				MGlobal::displayError(channelName(oControl, oAttr) + " must declare exactly one mirror mode, "
					+ ChannelMirror::CopyCategory + " or " + ChannelMirror::NegateCategory + ", as an attribute category.");
				return MStatus::kFailure;
			}
			if (negates && (channel.kind == ValueKind::kEnum || channel.kind == ValueKind::kBool))
			{
				MGlobal::displayError(channelName(oControl, oAttr) + " is " + channel.info.type.c_str() + ", which can't be negated in a mirror.");
				return MStatus::kFailure;
			}
			channel.info.negate = negates;
		}

		outChannels.push_back(channel);
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::getFlipAxis(const MObject& oControl, int& outAxis)
{
	MMatrix mRest;
	MStatus status = RigTraversal::getControlRestWorld(oControl, mRest);
	if (!status)
	{
		return status;
	}

	// Row i of the rest matrix is local axis i in world space.
	double xOfLocalAxes[3];
	for (unsigned int axis = 0; axis < 3; ++axis)
	{
		const double length = std::sqrt(mRest[axis][0] * mRest[axis][0] + mRest[axis][1] * mRest[axis][1] + mRest[axis][2] * mRest[axis][2]);
		xOfLocalAxes[axis] = length > 0.0 ? mRest[axis][0] / length : 0.0;
	}
	outAxis = findMirrorAxis(xOfLocalAxes);
	return MStatus::kSuccess;
}

bool RigPoseScene::isNegatedByFlip(const Channel& channel, int flipAxis)
{
	// kDefaultTransformValues order: translate 0-2, rotate 3-5, scale 6-8.
	const int index = channel.transformIndex;
	return index < 0 ? channel.info.negate
		: index < 3 ? index == flipAxis
		: index < 6 ? index - 3 != flipAxis
		: false;
}

MEulerRotation RigPoseScene::getControlRotation(const MObject& oControl)
{
	const auto order = static_cast<MEulerRotation::RotationOrder>(MPlug(oControl, MPxTransform::rotateOrder).asShort());
	return MEulerRotation(
		MPlug(oControl, MPxTransform::rotateX).asMAngle().asRadians(),
		MPlug(oControl, MPxTransform::rotateY).asMAngle().asRadians(),
		MPlug(oControl, MPxTransform::rotateZ).asMAngle().asRadians(),
		order);
}

RigPoseScene::LocalFit RigPoseScene::fitLocalToChannels(
	const MObject& oControl,
	const std::vector<Channel>& channels,
	const MMatrix& mLocal,
	MEulerRotation& inOutRotation,
	std::vector<double>& values)
{
	// Shear the channels can't hold, and the tolerance for a left-out channel to still be the matrix's value.
	constexpr double kShearTolerance{ 1e-6 };
	constexpr double kKeptTolerance{ 1e-5 };

	const MTransformationMatrix matrix(mLocal);
	const MVector translation = matrix.getTranslation(MSpace::kTransform);
	double scale[3];
	double shear[3];
	matrix.getScale(scale, MSpace::kTransform);
	matrix.getShear(shear, MSpace::kTransform);
	MEulerRotation rotation = matrix.eulerRotation();
	rotation.reorderIt(inOutRotation.order);
	rotation.setToClosestSolution(inOutRotation);
	inOutRotation = rotation;

	LocalFit fit;
	fit.hasShear = std::abs(shear[0]) > kShearTolerance || std::abs(shear[1]) > kShearTolerance || std::abs(shear[2]) > kShearTolerance;

	const double derived[9] =
	{
		translation.x, translation.y, translation.z,
		rotation.x, rotation.y, rotation.z,
		scale[0], scale[1], scale[2]
	};
	for (int t = 0; t < 9; ++t)
	{
		const auto it = std::find_if(channels.begin(), channels.end(), [t](const Channel& channel)
		{
			return channel.transformIndex == t;
		});
		if (it == channels.end())
		{
			fit.leavesChannels = fit.leavesChannels
				|| std::abs(MPlug(oControl, kDefaultTransformValues[t].attr).asDouble() - derived[t]) > kKeptTolerance;
			continue;
		}
		const std::size_t i = static_cast<std::size_t>(it - channels.begin());
		values[i] = derived[t];
		fit.written.push_back(i);
	}
	return fit;
}

MStatus RigPoseScene::matchControlAround(const MObject& oControl, MDagModifier& dagMod, const std::function<MStatus()>& change)
{
	const MMatrix mLocal = DagUtils::getMatrixFromPlug(MPlug(oControl, MPxTransform::matrix));
	const MMatrix mOldOPM = DagUtils::getMatrixFromPlug(MPlug(oControl, MPxTransform::offsetParentMatrix));

	MStatus status = change();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	const MMatrix mNewOPM = DagUtils::getMatrixFromPlug(MPlug(oControl, MPxTransform::offsetParentMatrix));
	if (mOldOPM.isEquivalent(mNewOPM))
	{
		return MStatus::kSuccess;
	}
	const MMatrix mNewLocal = mLocal * mOldOPM * mNewOPM.inverse();

	std::vector<Channel> channels;
	status = getControlChannels(oControl, channels);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	std::vector<double> values(channels.size(), 0.0);
	MEulerRotation rotation = getControlRotation(oControl);
	const LocalFit fit = fitLocalToChannels(oControl, channels, mNewLocal, rotation, values);
	for (const std::size_t i : fit.written)
	{
		bool changed = false;
		status = setValue(channels[i], values[i], dagMod, changed);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}

	const MString name = MFnDependencyNode(oControl).name();
	if (fit.leavesChannels)
	{
		MGlobal::displayWarning(name + ": locked or driven channels kept their values, so the control moves.");
	}
	if (fit.hasShear)
	{
		MGlobal::displayWarning(name + ": the new space needs shear, which the control's channels can't hold. Position and rotation match, the shape may not.");
	}
	return dagMod.doIt();
}

MStatus RigPoseScene::zeroRigControls(const RigControlScope& scope, MDGModifier& dgMod, MStringArray& outChangedNames)
{
	MObjectArray oControls;
	MStatus status = RigTraversal::getScopeControls(scope, oControls);
	if (!status)
	{
		return status;
	}

	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		std::vector<Channel> channels;
		status = getControlChannels(oControls[i], channels);
		if (!status)
		{
			return status;
		}

		bool changed = false;
		for (const Channel& channel : channels)
		{
			status = setValue(channel, channel.rest, dgMod, changed);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		if (changed)
		{
			outChangedNames.append(DagUtils::getPartialPathName(oControls[i]));
		}
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::mirrorRigPose(const RigControlScope& scope, const std::string& sourceSide, MDGModifier& dgMod, MStringArray& outChangedNames)
{
	MObjectArray oSources;
	MObjectArray oMirrors;
	MStatus status;
	if (scope.isWholeRig)
	{
		status = RigTraversal::getMirrorControlPairs(scope.oRigRoot, sourceSide.empty() ? SideNames::Left : sourceSide, oSources, oMirrors);
	}
	else
	{
		std::string side = sourceSide;
		if (side.empty())
		{
			status = inferSourceSide(scope.oControls, side);
		}
		if (status)
		{
			status = RigTraversal::getMirrorControlPairs(scope.oRigRoot, side, scope.oControls, oSources, oMirrors);
		}
	}
	if (!status)
	{
		return status;
	}

	for (unsigned int i = 0; i < oSources.length(); ++i)
	{
		status = copyChannels(oSources[i], oMirrors[i], dgMod, outChangedNames);
		if (!status)
		{
			return status;
		}
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::flipRigPose(const RigControlScope& scope, MDGModifier& dgMod, MStringArray& outChangedNames)
{
	MObjectArray oLefts;
	MObjectArray oRights;
	MObjectArray oCenters;
	MStatus status = collectFlipControls(scope, oLefts, oRights, oCenters);
	if (!status)
	{
		return status;
	}

	// Both directions are queued before anything is written, so the two sides exchange values.
	for (unsigned int i = 0; i < oLefts.length(); ++i)
	{
		status = copyChannels(oLefts[i], oRights[i], dgMod, outChangedNames);
		if (status)
		{
			status = copyChannels(oRights[i], oLefts[i], dgMod, outChangedNames);
		}
		if (!status)
		{
			return status;
		}
	}

	for (unsigned int i = 0; i < oCenters.length(); ++i)
	{
		status = flipCenterControl(oCenters[i], dgMod, outChangedNames);
		if (!status)
		{
			return status;
		}
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::getRigPose(
	const RigControlScope& scope,
	PoseMap& outPose,
	MStringArray& outControlNames,
	PoseChannelInfo* pOutChannels)
{
	outPose.clear();
	if (pOutChannels != nullptr)
	{
		pOutChannels->clear();
	}
	MObjectArray oControls;
	MStatus status = RigTraversal::getScopeControls(scope, oControls);
	if (!status)
	{
		return status;
	}

	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		ControlMarkup markup;
		std::vector<Channel> channels;
		status = RigTraversal::getControlMarkup(oControls[i], markup);
		if (status)
		{
			status = getControlChannels(oControls[i], channels);
		}
		if (!status)
		{
			return status;
		}

		PoseChannels values;
		std::vector<ControlChannel> infos;
		for (const Channel& channel : channels)
		{
			values.emplace_back(channel.info.name, toUiUnits(channel, getValue(channel)));
			infos.push_back(channel.info);
		}
		outPose[markup.side][markup.usage] = values;
		if (pOutChannels != nullptr)
		{
			(*pOutChannels)[markup.side][markup.usage] = infos;
		}
		outControlNames.append(DagUtils::getPartialPathName(oControls[i]));
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::setRigPose(const RigControlScope& scope, const PoseMap& pose, MDGModifier& dgMod, MStringArray& outChangedNames)
{
	MObjectArray oControls;
	MStatus status = RigTraversal::getScopeControls(scope, oControls);
	if (!status)
	{
		return status;
	}

	std::set<std::pair<std::string, std::string>> usedEntries;
	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		ControlMarkup markup;
		status = RigTraversal::getControlMarkup(oControls[i], markup);
		if (!status)
		{
			return status;
		}

		const PoseChannels* pValues = nullptr;
		const auto itSide = pose.find(markup.side);
		if (itSide != pose.end())
		{
			const auto itUsage = itSide->second.find(markup.usage);
			if (itUsage != itSide->second.end())
			{
				pValues = &itUsage->second;
			}
		}
		if (pValues == nullptr)
		{
			if (scope.isWholeRig)
			{
				MGlobal::displayWarning(DagUtils::getPartialPathName(oControls[i]) + " (" + markup.side.c_str() + ", " + markup.usage.c_str()
					+ ") is not in the pose file, so it keeps its values.");
			}
			continue;
		}
		usedEntries.emplace(markup.side, markup.usage);

		std::vector<Channel> channels;
		status = getControlChannels(oControls[i], channels);
		if (!status)
		{
			return status;
		}

		bool changed = false;
		for (const auto& [name, value] : *pValues)
		{
			const auto itChannel = std::find_if(channels.begin(), channels.end(), [&name](const Channel& channel)
			{
				return channel.info.name == name;
			});
			if (itChannel == channels.end())
			{
				MGlobal::displayWarning(DagUtils::getPartialPathName(oControls[i]) + " has no writable channel " + name.c_str()
					+ ", so the pose file's value is skipped.");
				continue;
			}
			status = setValue(*itChannel, fromUiUnits(*itChannel, value), dgMod, changed);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		if (changed)
		{
			outChangedNames.append(DagUtils::getPartialPathName(oControls[i]));
		}
	}

	// A selection only covers some controls, so an entry it doesn't reach isn't a mismatch.
	if (scope.isWholeRig)
	{
		for (const auto& [side, usages] : pose)
		{
			for (const auto& entry : usages)
			{
				if (usedEntries.count({ side, entry.first }) == 0)
				{
					MGlobal::displayWarning(MString("The pose file has a control (") + side.c_str() + ", " + entry.first.c_str()
						+ ") that the rig lacks, so it is skipped.");
				}
			}
		}
	}
	return MStatus::kSuccess;
}

MStatus RigPoseScene::mirrorPoseData(const RigControlScope& scope, const PoseMap& pose, PoseMap& outMirrored)
{
	outMirrored.clear();
	MObjectArray oControls;
	MStatus status = RigTraversal::getRigControls(scope.oRigRoot, RigControlFilter(), oControls);
	if (!status)
	{
		return status;
	}

	std::set<std::pair<std::string, std::string>> usedEntries;
	for (unsigned int i = 0; i < oControls.length(); ++i)
	{
		ControlMarkup markup;
		status = RigTraversal::getControlMarkup(oControls[i], markup);
		if (!status)
		{
			return status;
		}
		const auto itSide = pose.find(markup.side);
		if (itSide == pose.end() || itSide->second.find(markup.usage) == itSide->second.end())
		{
			continue;
		}
		usedEntries.emplace(markup.side, markup.usage);

		// A Center control is its own mirror and flips by its axis. The others move to their mirror control.
		ControlMarkup target = markup;
		int flipAxis = -1;
		if (markup.side == SideNames::Center)
		{
			status = getFlipAxis(oControls[i], flipAxis);
			if (!status)
			{
				return status;
			}
			if (flipAxis < 0)
			{
				MGlobal::displayWarning(DagUtils::getPartialPathName(oControls[i])
					+ " has no rest axis along world X, so its values can't be mirrored. They keep their values.");
			}
		}
		else
		{
			MObject oMirror;
			status = RigTraversal::findMirrorControl(oControls[i], oMirror);
			if (!status)
			{
				return status;
			}
			if (oMirror.isNull())
			{
				MGlobal::displayWarning(DagUtils::getPartialPathName(oControls[i]) + " has no mirror control, so its values are skipped.");
				continue;
			}
			status = RigTraversal::getControlMarkup(oMirror, target);
			if (!status)
			{
				return status;
			}
		}

		std::vector<Channel> channels;
		status = getControlChannels(oControls[i], channels);
		if (!status)
		{
			return status;
		}
		PoseChannels mirrored;
		for (const auto& [name, value] : itSide->second.at(markup.usage))
		{
			const auto itChannel = std::find_if(channels.begin(), channels.end(), [&name](const Channel& channel)
			{
				return channel.info.name == name;
			});
			// A channel the control lacks is copied, and the write warns about it.
			const bool isNegated = itChannel != channels.end() && (markup.side == SideNames::Center
				? flipAxis >= 0 && isNegatedByFlip(*itChannel, flipAxis)
				: itChannel->info.negate);
			mirrored.emplace_back(name, isNegated ? -value : value);
		}
		outMirrored[target.side][target.usage] = mirrored;
	}

	if (scope.isWholeRig)
	{
		for (const auto& [side, usages] : pose)
		{
			for (const auto& entry : usages)
			{
				if (usedEntries.count({ side, entry.first }) == 0)
				{
					MGlobal::displayWarning(MString("The pose file has a control (") + side.c_str() + ", " + entry.first.c_str()
						+ ") that the rig lacks, so it is skipped.");
				}
			}
		}
	}
	return MStatus::kSuccess;
}
