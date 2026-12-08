#include "maya/shared/SlotOverrideScene.h"
#include "core/Constants.h"
#include "maya/nodes/RigControlNode.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <string>

#include <maya/MDGModifier.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MPxTransform.h>

namespace
{
	// The module's slotDrivers array and the children of its elements. Looked up by name: the attributes belong to the module's class.
	struct SlotAttrs
	{
		MObject drivers;
		MObject slot;
		MObject type;
		MObject matrix;
		MObject rest;
		MObject label;
		MObject weight;
		MObject internal;
	};

	bool lookupAttrs(const MObject& oModule, SlotAttrs& outAttrs)
	{
		MFnDependencyNode fnModule(oModule);
		outAttrs.drivers = fnModule.attribute(RigAttr::SlotDrivers);
		if (outAttrs.drivers.isNull())
		{
			return false;
		}
		outAttrs.slot = fnModule.attribute(SlotDriverAttr::Slot);
		outAttrs.type = fnModule.attribute(SlotDriverAttr::Type);
		outAttrs.matrix = fnModule.attribute(SlotDriverAttr::Matrix);
		outAttrs.rest = fnModule.attribute(SlotDriverAttr::Rest);
		outAttrs.label = fnModule.attribute(SlotDriverAttr::Label);
		outAttrs.weight = fnModule.attribute(SlotDriverAttr::Weight);
		outAttrs.internal = fnModule.attribute(SlotDriverAttr::Internal);
		return true;
	}

	// The plug of a driver that is an entry of the control's own module: the module's catalog arrays, read the way compute reads them.
	MPlug internalCatalogPlug(const MObject& oModule, const char* arrayName, int index)
	{
		MObject oArray = MFnDependencyNode(oModule).attribute(arrayName);
		return MPlug(oModule, oArray).elementByLogicalIndex(static_cast<unsigned int>(index));
	}

	// An element's driver motion since rest: from its connected matrices, or for an internal driver from the module's own catalog entry.
	MMatrix driverMotion(const MObject& oModule, MPlug& pElement, SlotAttrs& attrs)
	{
		const int internal = pElement.child(attrs.internal).asInt();
		if (internal < 0)
		{
			return MathUtils::computeDeltaFromRest(DagUtils::getMatrixFromPlug(pElement.child(attrs.rest)), DagUtils::getMatrixFromPlug(pElement.child(attrs.matrix)));
		}
		return MathUtils::computeDeltaFromRest(
			DagUtils::getMatrixFromPlug(internalCatalogPlug(oModule, RigAttr::DriverRest, internal)),
			DagUtils::getMatrixFromPlug(internalCatalogPlug(oModule, RigAttr::DriverWorld, internal)));
	}

	// The first slot of a module whose controls can follow each other, and the first that can take a slot override after it. 0 for a module
	// whose every control with no child plug can. A Ribbon's ik controls and tweakers follow its curve, which its fk chain makes, so only its
	// fk controls chain: the first of them rides the module's start plug, and with no fk chain nothing does (the count is past every slot).
	unsigned int slotChainFirst(const MObject& oModule)
	{
		MStatus status;
		const MFnDependencyNode fnModule(oModule);
		const MPlug pFkCount = fnModule.findPlug(RigAttr::FkControlCount, false, &status);
		if (!status)
		{
			return 0;
		}
		const unsigned int slotCount = fnModule.findPlug(RigAttr::ControlInputData, false).numElements();
		const unsigned int fkCount = static_cast<unsigned int>(std::max(pFkCount.asInt(), 0));
		return fkCount > 0 && fkCount <= slotCount ? slotCount - fkCount : slotCount;
	}

	// A driver on the control's own module has to be a control before it, on the module's chain: compute reads it from the worlds it has
	// solved, so nothing is connected, and a control that comes later (a child of this one, in a chain) is not solved yet.
	bool refusesOwnModuleDriver(const ConstraintDriverInfo& driver, const MObject& oModule, unsigned int slot)
	{
		if (driver.oModule != oModule)
		{
			return false;
		}
		if (driver.fromCatalog && driver.socketIndex < slot && driver.socketIndex >= slotChainFirst(oModule))
		{
			return false;
		}
		MGlobal::displayError(MString("A control can follow only a control before it on its own module, not ") + driver.label.c_str() + ".");
		return true;
	}

	// Queues what makes an element follow the driver: the live and rest matrices of another module's driver, or for an entry of the control's
	// own module only the entry's index, since the module reads that from its own solve.
	MStatus connectDriver(const MObject& oModule, const ConstraintDriverInfo& driver, MPlug& pElement, SlotAttrs& attrs, MDagModifier& dagMod)
	{
		if (driver.oModule == oModule)
		{
			return dagMod.newPlugValueInt(pElement.child(attrs.internal), static_cast<int>(driver.socketIndex));
		}
		MPlug pMatrix = pElement.child(attrs.matrix);
		MPlug pRest = pElement.child(attrs.rest);
		MStatus status = dagMod.connect(RigConstraintNode::getDriverMatrixPlug(driver), pMatrix);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return DagUtils::setMatrixPlug(pRest, driver.mRestWorld, dagMod);
	}

	// The elements that hold one control's drivers, in driver order. Walks the elements that exist, since a logical lookup would create one.
	std::vector<MPlug> slotElements(const MObject& oModule, SlotAttrs& attrs, unsigned int slot)
	{
		std::vector<MPlug> elements;
		const MPlug pDrivers(oModule, attrs.drivers);
		for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
		{
			MPlug pElement = pDrivers.elementByPhysicalIndex(e);
			if (pElement.child(attrs.slot).asInt() == static_cast<int>(slot))
			{
				elements.push_back(pElement);
			}
		}
		return elements;
	}

	// The slot of a control's parent on its module, -1 for the root. A hierarchy names it, and a chain's is the control before.
	int parentSlot(const MObject& oModule, unsigned int slot)
	{
		MStatus status;
		const MPlug pParentIndex = MFnDependencyNode(oModule).findPlug(RigAttr::ControlParentIndex, false, &status);
		if (!status)
		{
			return static_cast<int>(slot) - 1;
		}
		for (unsigned int e = 0; e < pParentIndex.numElements(); ++e)
		{
			const MPlug pElement = pParentIndex.elementByPhysicalIndex(e);
			if (pElement.logicalIndex() == slot)
			{
				return pElement.asInt();
			}
		}
		return -1;
	}

	// The motion the module hands control `slot` before any driver: its parent control's motion since rest, or its child plug's parent's for
	// the root. Read from the plugs, so it is what compute reads. It does not depend on this control's own drivers.
	MStatus naturalDelta(const MObject& oModule, unsigned int slot, MMatrix& outDelta)
	{
		outDelta = MMatrix::identity;
		const int parent = parentSlot(oModule, slot);
		if (parent < 0)
		{
			MPlug pParentMatrix;
			MPlug pParentRest;
			if (RigModuleNodeBase::getChildPlugMatrixPlugs(oModule, 0, pParentMatrix, pParentRest))
			{
				outDelta = MathUtils::computeDeltaFromRest(DagUtils::getMatrixFromPlug(pParentRest), DagUtils::getMatrixFromPlug(pParentMatrix));
			}
			return MStatus::kSuccess;
		}

		MObjectArray oControls;
		if (!RigTraversal::getModuleControls(oModule, oControls) || static_cast<unsigned int>(parent) >= oControls.length())
		{
			MGlobal::displayError(MString("The control before slot ") + slot + " of " + MFnDependencyNode(oModule).name() + " was not found.");
			return MStatus::kFailure;
		}
		MMatrix mRest;
		MStatus status = RigTraversal::getControlRestWorld(oControls[static_cast<unsigned int>(parent)], mRest);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		const MPlug pWorld = MPlug(oControls[static_cast<unsigned int>(parent)], MPxTransform::worldMatrix).elementByLogicalIndex(0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		outDelta = MathUtils::computeDeltaFromRest(mRest, DagUtils::getMatrixFromPlug(pWorld));
		return MStatus::kSuccess;
	}

	// The delta the module makes of control `slot` for the given weights (one per element), built the way compute builds it.
	MMatrix blendSlot(const MObject& oModule, std::vector<MPlug>& elements, SlotAttrs& attrs, const MMatrix& mRestWorld, const MMatrix& mNatural, const std::vector<double>& weights)
	{
		double weightSum = 0.0;
		for (const double weight : weights)
		{
			weightSum += weight;
		}
		ConstraintBlend blend(elements.front().child(attrs.type).asShort(), mRestWorld, mNatural, weightSum);
		for (std::size_t e = 0; e < elements.size(); ++e)
		{
			if (weights[e] > 0.0)
			{
				blend.add(driverMotion(oModule, elements[e], attrs), weights[e]);
			}
		}
		return blend.result();
	}

	std::vector<double> currentWeights(std::vector<MPlug>& elements, SlotAttrs& attrs)
	{
		std::vector<double> weights;
		for (MPlug& pElement : elements)
		{
			weights.push_back(pElement.child(attrs.weight).asDouble());
		}
		return weights;
	}

	// Queues the control's own values so it keeps its world matrix when its drivers change from what they make now to the blend of these
	// weights. With no driver yet (elements empty) the old delta is the natural one. Writes no weight.
	MStatus holdControl(const MObject& oControl, const MObject& oModule, unsigned int slot, SlotAttrs& attrs, std::vector<MPlug>& elements,
		const std::vector<double>& oldWeights, const std::vector<double>& newWeights, MDagModifier& dagMod)
	{
		MMatrix mNatural;
		MStatus status = naturalDelta(oModule, slot, mNatural);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		MMatrix mRest;
		status = RigTraversal::getControlRestWorld(oControl, mRest);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		const MMatrix mOld = oldWeights.empty() ? mNatural : blendSlot(oModule, elements, attrs, mRest, mNatural, oldWeights);
		const MMatrix mNew = blendSlot(oModule, elements, attrs, mRest, mNatural, newWeights);
		return RigPoseScene::matchControlToNewDelta(oControl, mOld, mNew, dagMod);
	}

	unsigned int nextLogicalIndex(const MObject& oModule, const SlotAttrs& attrs)
	{
		const MPlug pDrivers(oModule, attrs.drivers);
		unsigned int next = 0;
		for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
		{
			next = std::max(next, pDrivers.elementByPhysicalIndex(e).logicalIndex() + 1);
		}
		return next;
	}
}

bool SlotOverrideScene::findSlotTarget(const MObject& oControl, MObject& oOutModule, unsigned int& outSlot)
{
	if (oControl.isNull() || MFnDependencyNode(oControl).typeId() != RigControlNode::id)
	{
		return false;
	}
	const MPlug pModuleSource = MPlug(oControl, RigControlNode::aRigModule).source();
	if (pModuleSource.isNull() || !pModuleSource.isElement())
	{
		return false;
	}
	SlotAttrs attrs;
	if (!lookupAttrs(pModuleSource.node(), attrs) || RigModuleNodeBase::hasChildPlug(pModuleSource.node(), pModuleSource.logicalIndex()))
	{
		return false;
	}
	// The first control of a Ribbon's fk chain rides its start plug, and its other controls follow its curve: neither is a target.
	if (pModuleSource.logicalIndex() <= slotChainFirst(pModuleSource.node()))
	{
		return false;
	}
	oOutModule = pModuleSource.node();
	outSlot = pModuleSource.logicalIndex();
	return true;
}

bool SlotOverrideScene::hasOverride(const MObject& oControl)
{
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	return findSlotTarget(oControl, oModule, slot) && lookupAttrs(oModule, attrs) && !slotElements(oModule, attrs, slot).empty();
}

DownstreamPlugs SlotOverrideScene::downstreamOfModule(const MObject& oModule)
{
	DownstreamPlugs downstream;
	const MFnDependencyNode fnModule(oModule);
	for (const char* name : { RigAttr::OutputSocketMatrix, RigAttr::ControlOPM, RigAttr::JointOPM })
	{
		MStatus status;
		const MPlug pArray = fnModule.findPlug(name, false, &status);
		if (!status)
		{
			continue;
		}
		for (unsigned int e = 0; e < pArray.numElements(); ++e)
		{
			downstream.add(pArray.elementByPhysicalIndex(e));
		}
	}
	return downstream;
}

unsigned int SlotOverrideScene::nextElementIndex(const MObject& oModule)
{
	SlotAttrs attrs;
	return lookupAttrs(oModule, attrs) ? nextLogicalIndex(oModule, attrs) : 0;
}

void SlotOverrideScene::removeEmptyElement(const MObject& oModule, unsigned int logicalIndex)
{
	SlotAttrs attrs;
	if (!lookupAttrs(oModule, attrs))
	{
		return;
	}
	MStatus status;
	MPlug pElement = MPlug(oModule, attrs.drivers).elementByLogicalIndex(logicalIndex, &status);
	if (status)
	{
		MDGModifier cleanup;
		cleanup.removeMultiInstance(pElement, true);
		cleanup.doIt();
	}
}

// ------------------------------------------------------------------
// Creation
// ------------------------------------------------------------------
MStatus SlotOverrideScene::create(const SlotOverrideBuildArgs& args, MDagModifier& dagMod)
{
	MStatus status;
	MObject oModule;
	unsigned int slot = 0;
	if (args.drivers.empty() || !findSlotTarget(args.oControl, oModule, slot))
	{
		MGlobal::displayError("A driver on a control with no child plug needs a control of an FkChain, FkHierarchy or TwoBoneIk and at least one driver.");
		return MStatus::kFailure;
	}
	SlotAttrs attrs;
	lookupAttrs(oModule, attrs);
	MFnDependencyNode fnControl(args.oControl);
	if (!slotElements(oModule, attrs, slot).empty() || fnControl.hasAttribute(RigAttr::ControlSpace))
	{
		MGlobal::displayError(MString("Control already has drivers or a space attribute: ") + fnControl.name());
		return MStatus::kFailure;
	}
	if (args.type < 0 || args.type >= static_cast<int>(ConstraintTypes::All.size()))
	{
		MGlobal::displayError("Unknown constraint type index.");
		return MStatus::kFailure;
	}

	const DownstreamPlugs downstream = downstreamOfModule(oModule);
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		if (refusesOwnModuleDriver(driver, oModule, slot))
		{
			return MStatus::kFailure;
		}
		if (!(driver.weight >= 0.0 && driver.weight <= 1.0))
		{
			MGlobal::displayError(MString("The weight of driver ") + driver.label.c_str() + " must be between 0 and 1.");
			return MStatus::kFailure;
		}
		if (driver.oModule != oModule && downstream.contains(RigConstraintNode::getDriverMatrixPlug(driver)))
		{
			MGlobal::displayError(MString("Constraint on ") + fnControl.name() + ": driver " + driver.label.c_str()
				+ " already depends on this control's module, so driving it would make a dependency cycle.");
			return MStatus::kFailure;
		}
	}

	// Two or more drivers is a space the animator blends: each weight is a keyable channel on the control, named by its driver.
	std::vector<std::string> channelNames;
	if (args.drivers.size() > 1)
	{
		for (const ConstraintDriverInfo& driver : args.drivers)
		{
			const std::string channelName = driverWeightChannelName(driver.label);
			if (std::find(channelNames.begin(), channelNames.end(), channelName) != channelNames.end() || fnControl.hasAttribute(channelName.c_str()))
			{
				MGlobal::displayError(MString("The weight channel ") + channelName.c_str() + " (from the driver label '" + driver.label.c_str()
					+ "') is already on " + fnControl.name() + " or on another driver. Give each driver a label of its own.");
				return MStatus::kFailure;
			}
			channelNames.push_back(channelName);
		}
	}

	MMatrix mNatural;
	status = naturalDelta(oModule, slot, mNatural);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MMatrix mRest;
	status = RigTraversal::getControlRestWorld(args.oControl, mRest);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// What the control receives once the drivers are in, built the way compute builds it.
	double weightSum = 0.0;
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		weightSum += driver.weight;
	}
	ConstraintBlend initialBlend(args.type, mRest, mNatural, weightSum);
	for (const ConstraintDriverInfo& driver : args.drivers)
	{
		if (driver.weight > 0.0)
		{
			// An own-module driver's rest comes from the module's catalog, as compute reads it.
			const MMatrix mDriverRest = driver.oModule == oModule
				? DagUtils::getMatrixFromPlug(internalCatalogPlug(oModule, RigAttr::DriverRest, static_cast<int>(driver.socketIndex))) : driver.mRestWorld;
			initialBlend.add(MathUtils::computeDeltaFromRest(mDriverRest, DagUtils::getMatrixFromPlug(RigConstraintNode::getDriverMatrixPlug(driver))), driver.weight);
		}
	}

	// STAGE 1: the control's weight channels. A channel must exist in the scene before it can be wired.
	for (std::size_t i = 0; i < channelNames.size(); ++i)
	{
		status = RigPoseScene::addDoubleChannel(args.oControl, channelNames[i].c_str(), args.drivers[i].weight, 0.0, 1.0, false, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// STAGE 2: the elements, wired and valued.
	MPlug pDrivers(oModule, attrs.drivers);
	unsigned int next = nextLogicalIndex(oModule, attrs);
	for (std::size_t i = 0; i < args.drivers.size(); ++i)
	{
		const ConstraintDriverInfo& driver = args.drivers[i];
		MPlug pElement = pDrivers.elementByLogicalIndex(next++, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		MPlug pSlot = pElement.child(attrs.slot);
		MPlug pType = pElement.child(attrs.type);
		MPlug pLabel = pElement.child(attrs.label);
		MPlug pWeight = pElement.child(attrs.weight);

		dagMod.newPlugValueInt(pSlot, static_cast<int>(slot));
		dagMod.newPlugValueShort(pType, static_cast<short>(args.type));
		status = connectDriver(oModule, driver, pElement, attrs, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		dagMod.newPlugValueString(pLabel, MString(driver.label.c_str()));

		if (!channelNames.empty())
		{
			MPlug pChannel = fnControl.findPlug(channelNames[i].c_str(), false, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			dagMod.newPlugValueDouble(pChannel, driver.weight);
			status = dagMod.connect(pChannel, pWeight);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
		else
		{
			dagMod.newPlugValueDouble(pWeight, driver.weight);
		}
	}

	// On a posed rig the control would move to its new parent motion. Keep it in place through its own values.
	status = RigPoseScene::matchControlToNewDelta(args.oControl, mNatural, initialBlend.result(), dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return dagMod.doIt();
}

// ------------------------------------------------------------------
// Weights
// ------------------------------------------------------------------
MStatus SlotOverrideScene::matchToWeights(const MObject& oControl, const std::vector<double>& weights, MDagModifier& dagMod)
{
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	if (!findSlotTarget(oControl, oModule, slot) || !lookupAttrs(oModule, attrs))
	{
		MGlobal::displayError(MString(MFnDependencyNode(oControl).name()) + " takes no drivers of its own.");
		return MStatus::kFailure;
	}
	std::vector<MPlug> elements = slotElements(oModule, attrs, slot);
	if (elements.empty() || weights.size() != elements.size())
	{
		MGlobal::displayError(MString(MFnDependencyNode(oControl).name()) + " has " + static_cast<unsigned int>(elements.size())
			+ " drivers, so it takes that many weights, not " + static_cast<unsigned int>(weights.size()) + ".");
		return MStatus::kFailure;
	}
	for (const double weight : weights)
	{
		if (!(weight >= 0.0 && weight <= 1.0))
		{
			MGlobal::displayError("A driver weight must be between 0 and 1.");
			return MStatus::kFailure;
		}
	}

	MStatus status = holdControl(oControl, oModule, slot, attrs, elements, currentWeights(elements, attrs), weights, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// A weight driven by a control's channel is written on the channel, and a plain one on the module.
	for (std::size_t e = 0; e < elements.size(); ++e)
	{
		MPlug pWeight = elements[e].child(attrs.weight);
		const MPlug pSource = pWeight.source();
		status = dagMod.newPlugValueDouble(pSource.isNull() ? pWeight : pSource, weights[e]);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return dagMod.doIt();
}

// ------------------------------------------------------------------
// Extending after the build
// ------------------------------------------------------------------
MStatus SlotOverrideScene::addDriver(const MObject& oControl, const ConstraintDriverInfo& driver, MDagModifier& dagMod)
{
	MStatus status;
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	if (!findSlotTarget(oControl, oModule, slot) || !lookupAttrs(oModule, attrs))
	{
		MGlobal::displayError(MString(MFnDependencyNode(oControl).name()) + " takes no drivers of its own.");
		return MStatus::kFailure;
	}
	MFnDependencyNode fnControl(oControl);
	std::vector<MPlug> elements = slotElements(oModule, attrs, slot);
	if (elements.empty())
	{
		MGlobal::displayError(fnControl.name() + " has no drivers. Make them with createRigConstraint.");
		return MStatus::kFailure;
	}
	if (refusesOwnModuleDriver(driver, oModule, slot))
	{
		return MStatus::kFailure;
	}
	if (!(driver.weight >= 0.0 && driver.weight <= 1.0))
	{
		MGlobal::displayError(MString("The weight of driver ") + driver.label.c_str() + " must be between 0 and 1.");
		return MStatus::kFailure;
	}
	if (driver.oModule != oModule && downstreamOfModule(oModule).contains(RigConstraintNode::getDriverMatrixPlug(driver)))
	{
		MGlobal::displayError(MString("Drivers of ") + fnControl.name() + ": driver " + driver.label.c_str()
			+ " already depends on this control's module, so driving it would make a dependency cycle.");
		return MStatus::kFailure;
	}

	const unsigned int count = static_cast<unsigned int>(elements.size());
	std::vector<double> weights = currentWeights(elements, attrs);
	std::vector<std::string> labels;
	for (MPlug& pElement : elements)
	{
		labels.push_back(pElement.child(attrs.label).asString().asChar());
	}

	// A single driver has no channel yet, so the first driver gets one when the second arrives. A channel rests at the weight the driver
	// has when it joins, as at creation.
	std::vector<std::string> channelNames;
	std::vector<double> channelRests;
	if (count == 1)
	{
		channelNames.push_back(driverWeightChannelName(labels[0]));
		channelRests.push_back(weights[0]);
	}
	channelNames.push_back(driverWeightChannelName(driver.label));
	channelRests.push_back(driver.weight);
	for (std::size_t i = 0; i < channelNames.size(); ++i)
	{
		if (fnControl.hasAttribute(channelNames[i].c_str()) || std::find(channelNames.begin(), channelNames.begin() + i, channelNames[i]) != channelNames.begin() + i)
		{
			MGlobal::displayError(MString("The weight channel ") + channelNames[i].c_str() + " (from the driver label '" + driver.label.c_str()
				+ "') is already on " + fnControl.name() + ". Give the driver a label of its own.");
			return MStatus::kFailure;
		}
	}

	// STAGE 1: the channels must exist in the scene before they can be wired.
	for (std::size_t i = 0; i < channelNames.size(); ++i)
	{
		status = RigPoseScene::addDoubleChannel(oControl, channelNames[i].c_str(), channelRests[i], 0.0, 1.0, false, dagMod);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// STAGE 2: the new driver joins at weight 0, so the control's parent delta does not change yet.
	const short type = elements.front().child(attrs.type).asShort();
	MPlug pNew = MPlug(oModule, attrs.drivers).elementByLogicalIndex(nextLogicalIndex(oModule, attrs), &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	MPlug pNewSlot = pNew.child(attrs.slot);
	MPlug pNewType = pNew.child(attrs.type);
	MPlug pNewLabel = pNew.child(attrs.label);
	MPlug pNewWeight = pNew.child(attrs.weight);
	dagMod.newPlugValueInt(pNewSlot, static_cast<int>(slot));
	dagMod.newPlugValueShort(pNewType, type);
	status = connectDriver(oModule, driver, pNew, attrs, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	dagMod.newPlugValueString(pNewLabel, MString(driver.label.c_str()));

	const MPlug pNewChannel = fnControl.findPlug(channelNames.back().c_str(), false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	dagMod.newPlugValueDouble(pNewChannel, 0.0);
	status = dagMod.connect(pNewChannel, pNewWeight);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (count == 1)
	{
		const MPlug pFirstChannel = fnControl.findPlug(channelNames.front().c_str(), false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		dagMod.newPlugValueDouble(pFirstChannel, weights[0]);
		status = dagMod.connect(pFirstChannel, elements.front().child(attrs.weight));
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	status = dagMod.doIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// Now the weight it joins with, held by the control's own values.
	weights.push_back(driver.weight);
	return matchToWeights(oControl, weights, dagMod);
}

MStatus SlotOverrideScene::removeLastDriver(const MObject& oControl, MDagModifier& dagMod)
{
	MStatus status;
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	if (!findSlotTarget(oControl, oModule, slot) || !lookupAttrs(oModule, attrs))
	{
		MGlobal::displayError(MString(MFnDependencyNode(oControl).name()) + " takes no drivers of its own.");
		return MStatus::kFailure;
	}
	std::vector<MPlug> elements = slotElements(oModule, attrs, slot);
	const unsigned int count = static_cast<unsigned int>(elements.size());
	if (count < 2)
	{
		MGlobal::displayError(MString(MFnDependencyNode(oControl).name()) + (count == 0 ? " has no drivers." : " has one driver, and a control keeps at least one."));
		return MStatus::kFailure;
	}

	// The control keeps its world matrix through the blend without the last driver, which is the blend with its weight at 0. That weight
	// is not written: it goes with the driver, and an undo brings back the channel with the value it had.
	const std::vector<double> oldWeights = currentWeights(elements, attrs);
	std::vector<double> weights = oldWeights;
	const double keptWeight = weights.front();
	weights.back() = 0.0;
	status = holdControl(oControl, oModule, slot, attrs, elements, oldWeights, weights, dagMod);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	// The channels to delete: the last driver's, and the first's too when one driver is left, since a single driver's weight is not keyable.
	std::vector<MPlug> channels;
	MPlug pLast = elements.back();
	const MPlug pLastChannel = pLast.child(attrs.weight).source();
	if (!pLastChannel.isNull())
	{
		channels.push_back(pLastChannel);
	}
	if (count == 2)
	{
		MPlug pKeptWeight = elements.front().child(attrs.weight);
		const MPlug pKeptChannel = pKeptWeight.source();
		if (!pKeptChannel.isNull())
		{
			status = dagMod.disconnect(pKeptChannel, pKeptWeight);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			dagMod.newPlugValueDouble(pKeptWeight, keptWeight);
			channels.push_back(pKeptChannel);
		}
	}

	// The element goes with its connections. Its channel's keys are disconnected first so the attribute can be removed.
	for (const MPlug& pChannel : channels)
	{
		const MPlug pKeys = pChannel.source();
		if (!pKeys.isNull())
		{
			status = dagMod.disconnect(pKeys, pChannel);
			CHECK_MSTATUS_AND_RETURN_IT(status);
		}
	}
	status = dagMod.removeMultiInstance(pLast, true);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (const MPlug& pChannel : channels)
	{
		MObject oChannel = pChannel.attribute();
		status = dagMod.removeAttribute(oControl, oChannel);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	return dagMod.doIt();
}

// ------------------------------------------------------------------
// Reading
// ------------------------------------------------------------------
bool SlotOverrideScene::getControlSpace(const MObject& oControl, ControlSpace& outSpace)
{
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	if (!findSlotTarget(oControl, oModule, slot) || !lookupAttrs(oModule, attrs))
	{
		return false;
	}
	std::vector<MPlug> elements = slotElements(oModule, attrs, slot);
	if (elements.size() < 2)
	{
		return false;   // one driver is the rig-builder's weight, not a switch
	}

	outSpace.constraint = MFnDependencyNode(oControl).name().asChar();
	outSpace.module.clear();
	outSpace.labels.clear();
	outSpace.weights.clear();
	outSpace.current = -1;
	for (MPlug& pElement : elements)
	{
		outSpace.labels.push_back(pElement.child(attrs.label).asString().asChar());
		outSpace.weights.push_back(pElement.child(attrs.weight).asDouble());
	}
	return true;
}

bool SlotOverrideScene::getReport(const MObject& oControl, ConstraintReport& outReport)
{
	MObject oModule;
	unsigned int slot = 0;
	SlotAttrs attrs;
	if (!findSlotTarget(oControl, oModule, slot) || !lookupAttrs(oModule, attrs))
	{
		return false;
	}
	std::vector<MPlug> elements = slotElements(oModule, attrs, slot);
	if (elements.empty())
	{
		return false;
	}

	outReport = ConstraintReport();
	outReport.constraint = MFnDependencyNode(oControl).name().asChar();
	outReport.control = outReport.constraint;
	const short type = elements.front().child(attrs.type).asShort();
	if (type >= 0 && type < static_cast<short>(ConstraintTypes::All.size()))
	{
		outReport.type = ConstraintTypes::All[type];
	}
	for (MPlug& pElement : elements)
	{
		ConstraintReportDriver driver;
		driver.label = pElement.child(attrs.label).asString().asChar();
		driver.weight = pElement.child(attrs.weight).asDouble();
		const int internal = pElement.child(attrs.internal).asInt();
		const MPlug pSource = internal >= 0 ? internalCatalogPlug(oModule, RigAttr::DriverWorld, internal) : pElement.child(attrs.matrix).source();
		if (!pSource.isNull())
		{
			driver.source = RigModuleNodeBase::describeDriverSource(pSource);
		}
		outReport.drivers.push_back(driver);
	}
	return true;
}

void SlotOverrideScene::getRigReports(const MObject& oRigRoot, std::vector<ConstraintReport>& outReports)
{
	MObjectArray oModules;
	if (!RigTraversal::getRigModules(oRigRoot, oModules))
	{
		return;
	}
	for (unsigned int m = 0; m < oModules.length(); ++m)
	{
		MObjectArray oControls;
		SlotAttrs attrs;
		if (!lookupAttrs(oModules[m], attrs) || !RigTraversal::getModuleControls(oModules[m], oControls))
		{
			continue;
		}
		for (unsigned int c = 0; c < oControls.length(); ++c)
		{
			ConstraintReport report;
			if (getReport(oControls[c], report))
			{
				outReports.push_back(report);
			}
		}
	}
}
