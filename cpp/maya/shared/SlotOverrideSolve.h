#pragma once

#include <vector>

#include <maya/MDataBlock.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MStatus.h>

// A control that follows drivers of its own, without a child plug in front of it (a slot override). The module reads these in
// compute, and puts what they make of the control's motion where the control's natural parent motion was. One array holds every
// driver of every control of the module: each element names its control by slot, and the drivers of one slot are the ones with
// that slot, in element order. The attributes are added by the modules that support it (FkChain, FkHierarchy).
struct SlotOverrideAttrs
{
	MObject drivers;   // compound array
	MObject slot;
	MObject type;
	MObject matrix;
	MObject rest;
	MObject label;
	MObject weight;
};

// One driver as compute reads it. A driver with no weight is not read: its motion is the identity.
struct SlotDriverInput
{
	unsigned int slot = 0;
	int type = 0;
	double weight = 0.0;
	MMatrix mMotion;   // the driver's motion since rest
};

namespace SlotOverrideSolve
{
	// Creates the attributes (not added to a node: the module adds attrs.drivers).
	MStatus createAttributes(SlotOverrideAttrs& attrs);

	// The drivers of the module this evaluation, empty when there are none. Weights are read first and a driver's matrices only when its
	// weight is above 0, so a driver at 0 is never evaluated.
	MStatus read(MDataBlock& data, const SlotOverrideAttrs& attrs, std::vector<SlotDriverInput>& outDrivers);

	// The parent motion control `slot` follows: the blend of its drivers (ConstraintBlend: the natural parent keeps what the weights
	// leave under 1), or mParentDelta when the slot has no driver or none has weight.
	MMatrix apply(const std::vector<SlotDriverInput>& drivers, unsigned int slot, const MMatrix& mRestWorld, const MMatrix& mParentDelta);
}
