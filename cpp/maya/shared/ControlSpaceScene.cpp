#include "maya/shared/ControlSpaceScene.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/SlotOverrideScene.h"

#include <string>
#include <vector>

#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>

bool ControlSpaceScene::getControlSpace(const MObject& oControl, ControlSpace& outSpace)
{
	return RigConstraintNode::getControlSpace(oControl, outSpace) || SlotOverrideScene::getControlSpace(oControl, outSpace);
}

MStatus ControlSpaceScene::setControlSpace(const MObject& oControl, unsigned int newSpace, MDagModifier& dagMod)
{
	const MString controlName = MFnDependencyNode(oControl).name();

	ControlSpace space;
	MObject oConstraint;
	const bool onChildPlug = RigConstraintNode::getControlSpace(oControl, space, &oConstraint);
	if (!onChildPlug && !SlotOverrideScene::getControlSpace(oControl, space))
	{
		MGlobal::displayError(controlName + " has no space switch.");
		return MStatus::kFailure;
	}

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
