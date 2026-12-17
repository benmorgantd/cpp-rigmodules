#pragma once

#include "core/ControlChannels.h"
#include "maya/nodes/Constraints.h"

#include <cstddef>
#include <vector>

#include <maya/MDagModifier.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MStatus.h>

// Drivers on a control that has no child plug of its own: a mid-chain FkChain control, or any FkHierarchy control but the root. The
// drivers live on the control's module (SlotOverrideSolve), and the control keeps the same weight channels as a constraint on a child
// plug. Every function here mirrors the one on RigConstraintNode that does the same for a child plug, and keeps the same rules: a
// control keeps its world matrix when its weights change, drivers are added at the end and removed from the end, and a single driver's
// weight sits on the module while two or more drivers have keyable channels on the control. Scene access only: nothing here is
// called in compute.

struct SlotOverrideBuildArgs
{
	MObject oControl;
	int type = 0;                    // index into ConstraintTypes::All
	std::vector<ConstraintDriverInfo> drivers;
};

namespace SlotOverrideScene
{
	// A control whose module takes slot drivers and that has no child plug: the control, its module and its slot. False for every other
	// control, which is then the child-plug path's.
	bool findSlotTarget(const MObject& oControl, MObject& oOutModule, unsigned int& outSlot);

	// Whether such a control has at least one driver.
	bool hasOverride(const MObject& oControl);

	// What lies downstream of the module's outputs. A driver in it would make a dependency cycle, whatever its weight.
	DownstreamPlugs downstreamOfModule(const MObject& oModule);

	// Runs dagMod.doIt() more than once, so it must run after the controls exist in the scene.
	MStatus create(const SlotOverrideBuildArgs& args, MDagModifier& dagMod);

	MStatus addDriver(const MObject& oControl, const ConstraintDriverInfo& driver, MDagModifier& dagMod);
	MStatus removeLastDriver(const MObject& oControl, MDagModifier& dagMod);

	// One weight per driver, in order. The control keeps its world matrix. Sets no keys.
	MStatus matchToWeights(const MObject& oControl, const std::vector<double>& weights, MDagModifier& dagMod);

	// The labels and weights, for a control with `minDrivers` or more drivers (two: one driver is the rig-builder's weight, not a switch;
	// one for a control that also has a module-owned space, whose user layer has no other way to be seen). constraint holds the control's
	// name: a slot driver has no node.
	bool getControlSpace(const MObject& oControl, ControlSpace& outSpace, std::size_t minDrivers = 2);

	// A control's drivers, for getRigConstraints. constraint and control both hold the control's name.
	bool getReport(const MObject& oControl, ConstraintReport& outReport);
	void getRigReports(const MObject& oRigRoot, std::vector<ConstraintReport>& outReports);

	// Removes the empty element an undone driver add leaves behind (an undo does not remove an array element made by plug access).
	void removeEmptyElement(const MObject& oModule, unsigned int logicalIndex);

	// The logical index the next driver of the module takes, so a command can find the element it made.
	unsigned int nextElementIndex(const MObject& oModule);
}
