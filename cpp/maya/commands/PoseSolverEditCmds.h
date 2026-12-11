#pragma once

#include "maya/commands/PoseSolverCmds.h"

#include <maya/MArgList.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MSyntax.h>

// The commands that take a pose solver apart or change what it is built on. The logic is maya/shared/PoseSolverScene: these parse
// flags and delegate. Both change the scene only. The template's `poseSolvers` entry and every pose file are left as they are, so a
// rebuild from the template makes the solver again as the template says.

// cmds.deleteRigPoseSolver("hero_body:shoulderFix_00_L_CON")
//   -> the names of the nodes it deleted: the solver, each of its fixups, and its ghosts and draw. Every plug the solver corrected is
//   fed as it was before the solver (constraint, then push out). The poses go with the node and come back with undo. Whatever else read
//   the solver's outputs is left unconnected, with a warning. Undoable.
class DeleteRigPoseSolverCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.editRigPoseSolver("hero_body:shoulderFix_00_L_CON", drivers=json.dumps([{"source": "spine_00_M_MOD.end", "space": ""}]),
//     target=["deltoid_00_L_MOD.start", "clavicleStart_00_L_MOD.start"])
//   -> JSON text: {"name", "warnings": [...], "recapture": [pose names], "droppedDrivers": [ids], "droppedTargets": [ids]}.
//   Changes the solver's drivers and targets. `drivers` is the template's driver list (source, and optionally weight and space) as JSON,
//   `target` is a multi-use flag, each is the whole new list, and one left out stays as it is. The mode never changes. The solver is
//   deleted and built again under the same name, in one undo step, with its settings, and its poses fitted to the new lists as loading a
//   pose file fits them: an id the solver lost is dropped from every pose, a new one sits at the identity. `recapture` names the base
//   poses whose location was made with other drivers. Fails, and changes nothing, when a target is another solver's, an id does not
//   resolve, a driver depends on a target's chain (a dependency cycle), or the poses would no longer be solvable. The solver's ghosts and
//   draw are deleted: show them again. Whatever else read the solver's outputs is left unconnected, with a warning. A pose file saved
//   before the edit no longer matches: loading it reports `idMismatch`. Undoable.
class EditRigPoseSolverCmd : public PoseSolverEditCmd
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MString fNamespace;   // the solver's, without colons at its ends: the nodes it makes go in it
};
