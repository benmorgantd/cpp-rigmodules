#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What a tool that edits rig templates needs to know and should not copy: the module types and their moduleArgs, every list of names a
// template takes (control shapes, constraint types, pose solver modes), the keys of each section and the naming form. getRigTemplateSchema
// returns it, so a change here reaches the template editor with no edit in mayadev.

#include "RigTemplateValidation.h"

#include <nlohmann/json.hpp>

namespace TemplateSchema
{
	// Raised when a key of the served JSON is renamed or changes meaning, so a tool can tell it is reading a shape it does not know.
	// Adding a key, a module type or an argument does not raise it.
	inline constexpr int Version{ 1 };

	// {"schemaVersion", "modules": {type: {"args", "portsComplete"}}, "keySets": {section: {"required", "optional"}}, "controlShapes",
	// "constraintTypes", "collisionTypes", "poseSolver": {"modes", "kernels", "metrics"}, "remapInterps", "sides", "naming", "layoutModule",
	// "parentPrefix"}. The command adds each module's current "moduleVersion", which the registry knows.
	nlohmann::json build();

	// {"errors": [{"where", "message"}], "warnings": [...]}: the report's "where: message" strings split at the first ": ".
	nlohmann::json reportToJson(const ValidationReport& report);
}
