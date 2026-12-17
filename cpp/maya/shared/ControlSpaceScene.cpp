#include "maya/shared/ControlSpaceScene.h"
#include "core/Constants.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/SlotOverrideScene.h"

#include <cstddef>
#include <string>
#include <vector>

#include <maya/MFnDependencyNode.h>
#include <maya/MFnEnumAttribute.h>
#include <maya/MGlobal.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>

namespace
{
	// A module-owned space is a `space` enum wired into a rig module that reads it. A constraint has no `space` enum (its
	// drivers have weights), so the two never overlap. Gives the module.
	bool findModuleOwnedSpace(const MObject& oControl, MObject& outModule)
	{
		MStatus status;
		MPlug pSpace = MFnDependencyNode(oControl).findPlug(RigAttr::ControlSpace, false, &status);
		if (!status)
		{
			return false;
		}

		MPlugArray pDestinations;
		pSpace.destinations(pDestinations, &status);
		for (unsigned int i = 0; i < pDestinations.length(); ++i)
		{
			const MObject oNode = pDestinations[i].node();
			if (RigModuleNodeBase::isRigModule(oNode))
			{
				outModule = oNode;
				return true;
			}
		}
		return false;
	}

	// The enum's labels in value order. A module fixes them when it builds the control (static, append-only, so a saved index keeps its meaning).
	std::vector<std::string> readEnumLabels(const MPlug& pSpace)
	{
		std::vector<std::string> labels;
		MFnEnumAttribute fnEnum(pSpace.attribute());
		short min = 0;
		short max = -1;
		fnEnum.getMin(min);
		fnEnum.getMax(max);
		for (short i = min; i <= max; ++i)
		{
			labels.push_back(fnEnum.fieldName(i).asChar());
		}
		return labels;
	}
}

bool ControlSpaceScene::getControlSpace(const MObject& oControl, ControlSpace& outSpace)
{
	MObject oModule;
	outSpace.layers.clear();
	if (!findModuleOwnedSpace(oControl, oModule))
	{
		if (!RigConstraintNode::getControlSpace(oControl, outSpace) && !SlotOverrideScene::getControlSpace(oControl, outSpace))
		{
			return false;
		}
		ControlSpaceLayer drivers;
		drivers.kind = ControlSpaceLayerKind::Drivers;
		drivers.labels = outSpace.labels;
		drivers.weights = outSpace.weights;
		outSpace.layers.push_back(drivers);
		return true;
	}

	const MPlug pSpace = MFnDependencyNode(oControl).findPlug(RigAttr::ControlSpace, false);
	outSpace.constraint.clear();
	outSpace.module = MFnDependencyNode(oModule).name().asChar();
	outSpace.labels = readEnumLabels(pSpace);
	outSpace.weights.clear();
	outSpace.current = pSpace.asShort();

	ControlSpaceLayer owned;
	owned.kind = ControlSpaceLayerKind::Owned;
	owned.labels = outSpace.labels;
	owned.current = outSpace.current;
	outSpace.layers.push_back(owned);

	// The user's drivers on top of the owned space: one driver is a layer here, since the control has the owned space to switch anyway.
	ControlSpace userSpace;
	if (SlotOverrideScene::getControlSpace(oControl, userSpace, 1))
	{
		ControlSpaceLayer drivers;
		drivers.kind = ControlSpaceLayerKind::Drivers;
		drivers.labels = userSpace.labels;
		drivers.weights = userSpace.weights;
		outSpace.layers.push_back(drivers);
	}
	return true;
}

MStatus ControlSpaceScene::setControlSpace(const MObject& oControl, unsigned int newSpace, MDagModifier& dagMod)
{
	const MString controlName = MFnDependencyNode(oControl).name();

	// A module-owned space wins: a control that has one and also takes the user's drivers (the pole) switches its own space here, and its
	// drivers' weights are set with setRigConstraintWeights.
	MObject oModule;
	const bool hasOwnedSpace = findModuleOwnedSpace(oControl, oModule);

	ControlSpace space;
	MObject oConstraint;
	const bool onChildPlug = !hasOwnedSpace && RigConstraintNode::getControlSpace(oControl, space, &oConstraint);
	if (onChildPlug || (!hasOwnedSpace && SlotOverrideScene::getControlSpace(oControl, space)))
	{
		// Switching to one space is that driver at 1 and the others at 0.
		if (newSpace >= space.labels.size())
		{
			MGlobal::displayError(controlName + " has " + static_cast<unsigned int>(space.labels.size()) + " spaces, so there is no space " + newSpace + ".");
			return MStatus::kInvalidParameter;
		}
		std::vector<double> weights(space.labels.size(), 0.0);
		weights[newSpace] = 1.0;
		return onChildPlug ? RigConstraintNode::matchToWeights(oConstraint, weights, dagMod) : SlotOverrideScene::matchToWeights(oControl, weights, dagMod);
	}

	if (!hasOwnedSpace)
	{
		MGlobal::displayError(controlName + " has no space switch.");
		return MStatus::kFailure;
	}

	MPlug pSpace = MFnDependencyNode(oControl).findPlug(RigAttr::ControlSpace, false);
	const std::size_t labelCount = readEnumLabels(pSpace).size();
	if (newSpace >= labelCount)
	{
		MGlobal::displayError(controlName + " has " + static_cast<unsigned int>(labelCount) + " spaces, so there is no space " + newSpace + ".");
		return MStatus::kInvalidParameter;
	}

	// The old space is whatever the module outputs now, so a space set by hand or keyed switches from where it is.
	return RigPoseScene::matchControlAround(oControl, dagMod, [&pSpace, newSpace, &dagMod]()
	{
		const MStatus status = dagMod.newPlugValueShort(pSpace, static_cast<short>(newSpace));
		CHECK_MSTATUS_AND_RETURN_IT(status);
		return dagMod.doIt();
	});
}
