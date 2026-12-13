#pragma once

#include "core/RigTemplateValidation.h"

#include <string>

// The read-phase checks that need no scene, run on a template given as text. validateRigTemplate returns what it finds.
namespace TemplateCheck
{
	// Parses the text and checks, with a path for each problem: the format and every section's keys, the header, module names and fields,
	// every module's moduleArgs against its ModuleArgSchema (after the older moduleVersion's update steps), and every parentStructure and
	// matrixParentStructure entry against the child plugs and sockets the schema declares for the module's args.
	// It does not claim joints, so a joint selector that names no marked joint, and the checks that read the skeleton or a markers file, wait
	// for the build. Constraints, collisions, pose solvers and remaps are checked for their keys and value types only. The build runs every
	// check, so a template this passes can still fail createRigFromTemplate.
	void validateText(const std::string& text, ValidationReport& report);
}
