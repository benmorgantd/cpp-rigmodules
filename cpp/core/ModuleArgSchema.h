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

	enum class PortSide
	{
		Plug,     // a child plug: takes a parent
		Socket,   // a socket: gives a joint or control to parent to
	};

	// One child plug or socket a module has, with when it has it. A name is public API (templates, saved poses and animation use it).
	struct PortDef
	{
		std::string name;
		PortSide side = PortSide::Plug;
		std::string role;                  // chain, control, bind, ik, aim or matrix: what the editor colours it by
		std::string tag;                   // a word or two for what it is: "ik control", "parent"
		bool matrixOnly = false;           // a plug with no control, or a socket with no control transform: it only carries a matrix
		std::vector<std::string> needs;    // the port exists only when all of these args are present (and not false)
		std::vector<std::string> without;  // ... and none of these is
		// True for a plug whose control takes slot drivers and refuses a plug constraint (the pole and settings of a TwoBoneIk): the
		// control is reached with a constraint's targetControl, never as a target plug.
		bool slotOnly = false;
	};

	// Why a TwoBoneIk control may follow only some controls of its own module, once: the module's interface (ModuleInterface::ownDriverLimits)
	// says it in the template error.
	namespace OwnDriverReason
	{
		inline constexpr const char* TwoBoneIkPole = "the pole may follow the IK handle only: the limb's joints are solved from the pole";
		inline constexpr const char* TwoBoneIkSettings = "the settings control follows nothing in its limb module: follow a control of another module";
	}

	// A run of numbered ports, prefix_0 to prefix_(n-1): index_<n> for a module's controls, bind_<n> for its bind joints.
	struct PortFamily
	{
		std::string prefix;
		PortSide side = PortSide::Socket;
		std::string role;
		std::string tag;                   // the number is added: "control" gives "control 0"
		std::string countKey;              // the arg whose list length (or integer value) gives the count; empty for countDefault alone
		std::string countFallbackKey;      // used when countKey is absent: fkControlCount falls back to controlCount
		int countOffset = 0;               // added to the count: a SingleJoint has its lead controls and one more
		int countDefault = 0;              // the count when no arg gives it
		std::vector<std::string> needs;
		std::vector<std::string> without;
	};

	// A port with its family number worked out, for one module's args.
	struct Port
	{
		std::string name;
		PortSide side = PortSide::Plug;
		std::string role;
		std::string tag;
		bool matrixOnly = false;
		bool slotOnly = false;
	};

	struct ModuleSchema
	{
		std::string moduleType;
		std::vector<ArgDef> args;
		std::vector<PortDef> ports;
		std::vector<PortFamily> families;
		// False when the module's sockets depend on the skeleton, which a template alone cannot say (an FkHierarchy has one per joint under
		// its root): the ports listed are the ones always there.
		bool portsComplete = true;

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

	// The child plugs and sockets a module of this type has when built with `args`, in a stable order (plugs, then sockets). Empty for a
	// type with no schema.
	std::vector<Port> portsFor(const std::string& moduleType, const nlohmann::json& args);

	// Reports an internal error when the child plug and socket names a module's plan step built are not the ones the schema declares for
	// the same args, so the schema cannot drift from the module. Every module that has a schema is held to it each time a template is planned.
	bool checkInterface(const std::string& moduleType, const nlohmann::json& args, const std::vector<std::string>& plugNames,
		const std::vector<std::string>& socketNames, const std::string& where, ValidationReport& report);

	// How a control can be reached by a template's constraint.
	enum class ControlKind
	{
		Plug,      // on a child plug of its own: a constraint's target is that plug
		Slot,      // takes drivers on the module itself: a constraint's targetControl. It may sit on a child plug of its own that refuses a constraint (a TwoBoneIk's pole and settings)
		Derived,   // a driver only: a constraint can follow it, not move it
	};

	// One control a module has when built with some args. side and usage are its markup (ModuleInterface::controls). driver is its name in the
	// module's driver catalog ("armIK_00_L"), built from the usage: exact when driverFromJoint is false. A control that drives a joint is named
	// from that joint's name in the skeleton, which a template alone cannot say, so its driver is the name the joint's usage gives when the
	// skeleton follows the naming convention.
	struct Control
	{
		std::string side;
		std::string usage;
		ControlKind kind = ControlKind::Derived;
		std::string plug;                  // the child plug of a Plug control, or of a Slot control that has one
		std::string driver;
		bool driverFromJoint = false;
	};

	// The controls a module of this type has when built with `args`, in the order of ModuleInterface::controls, or empty for a type with no
	// schema or args that don't name them yet. An FkHierarchy has one per joint under its root, so only its root is listed (portsComplete).
	std::vector<Control> controlsFor(const std::string& moduleType, const nlohmann::json& args);

	// Reports an internal error when the controls a module's plan step built are not the ones controlsFor gives for the same args (side and
	// usage, and which sit on a plug and take slot drivers), so the editor's list cannot drift from the module.
	bool checkControls(const std::string& moduleType, const nlohmann::json& args, const ModuleInterface& moduleInterface, const std::string& where,
		ValidationReport& report);

	// The driver names a constraint of this module may follow: every control's `driver`, then every socket. A control's name is a guess when
	// its driverFromJoint is set.
	std::vector<std::string> driversFor(const std::string& moduleType, const nlohmann::json& args);

	// The whole table as JSON, for getRigTemplateSchema: {"FkChain": {"args": [...], "portsComplete": true}, ...}. The ports depend on the
	// args, so they are served per module by portsToJson.
	nlohmann::json toJson();
	nlohmann::json portsToJson(const std::string& moduleType, const nlohmann::json& args);
	// {"controls": [{side, usage, kind, plug?, driver, driverFromJoint}], "controlsComplete": bool, "drivers": [name]} for getRigTemplateSchema.
	nlohmann::json controlsToJson(const std::string& moduleType, const nlohmann::json& args);
}
