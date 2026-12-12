#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What each module type's moduleArgs take, declared once. The read phase checks a module's arguments against this table, the plan step
// takes its required and optional keys from it, and getRigTemplateSchema serves it to the template editor, so a new, removed or
// changed argument is one row here and nothing in mayadev.

#include "RigTemplateValidation.h"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace ModuleArgSchema
{
	enum class ArgKind
	{
		Joint,     // a [side, usage] selector
		Joints,    // a list of them
		Bool,
		Int,
		Float,
		Choice,    // one of `choices`
		Vector3,   // [x, y, z], or empty for the default
		Name,      // a string
		Names,     // a list of strings
		Json,      // anything: the module reads it itself (twistRamp)
	};

	// The range an argument takes when another key is present, which replaces its ordinary range: an anchored ribbon's controlCount is 1 to 6
	// where a free one's is 2 to 8, and its bind joints are 5 to 64 where a free ribbon's are 2 to 64.
	struct ArgRange
	{
		std::string whenPresent;
		std::optional<double> minimum;
		std::optional<double> maximum;
	};

	struct ArgDef
	{
		std::string key;
		ArgKind kind = ArgKind::Name;
		bool required = false;
		nlohmann::json defaultValue;               // null when the module computes the default, or has none
		std::optional<double> minimum;             // the bound of an Int or Float, or the fewest entries of a Joints or Names list
		std::optional<double> maximum;
		std::vector<ArgRange> rangesWhenPresent;   // checked before minimum and maximum, the first whose key is present wins
		std::vector<std::string> choices;
		// The argument means nothing unless one of these keys is present (and not false): "fkControlCount" needs "fkStyle". Empty for none.
		std::vector<std::string> needsAny;
		// The argument cannot be given with any of these keys: an anchored ribbon takes none of the free form's fkStyle or aim blends.
		std::vector<std::string> forbiddenWith;
		// A check the table can't express (a twistRamp's pairs), run on a value of the right kind. Returns what is wrong, or empty.
		std::string (*validate)(const nlohmann::json& value) = nullptr;
		std::string tip;
	};

	struct ModuleSchema
	{
		std::string moduleType;
		std::vector<ArgDef> args;

		const ArgDef* find(const std::string& key) const;
		std::vector<const char*> requiredKeys() const;   // for RigTemplateValidation::checkKeys, valid while the schema lives
		std::vector<const char*> optionalKeys() const;
	};

	// Every module type that is built from a template, in the order the editor lists them.
	const std::vector<ModuleSchema>& all();
	// Null for a type with no schema (Layout, which takes no arguments).
	const ModuleSchema* find(const std::string& moduleType);

	// Reports at `where` (the module's path plus ".moduleArgs") every key that is unknown or missing, and every value of the wrong type,
	// outside its range or choices, with the wrong count, or without the key it needs. False when anything was reported.
	bool check(const nlohmann::json& args, const ModuleSchema& schema, const std::string& where, ValidationReport& report);

	// The whole table as JSON, for getRigTemplateSchema: {"FkChain": {"args": [...]}, ...}.
	nlohmann::json toJson();
}
