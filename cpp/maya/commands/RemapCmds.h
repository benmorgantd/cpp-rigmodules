#pragma once

#include <maya/MArgList.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MSyntax.h>

// The commands of rigRemap nodes. The logic is in maya/nodes/Remap; these parse flags and delegate.

// cmds.getRigRemap(node)
//   -> JSON text, the template's `channels` list for that rigRemap node: [{"name": "blinkL", "source": "lidL_00_L_CTRL.translateY",
//   "inMin": 0.0, "inMax": -1.0, "outMin": 0.0, "outMax": 1.0, "clamp": true, "interp": "smooth", "curve": [[0.0, 0.0], [1.0, 1.0]]}].
//   The curve and interp are read from the live ramps, so a sculpt in the Attribute Editor can be pasted back into the template: a
//   rebuild from the template drops a sculpt that was not. An interp of "mixed" means the widget gave the points different
//   interpolations, which the template does not take. Not undoable: it changes nothing.
class GetRigRemapCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};
