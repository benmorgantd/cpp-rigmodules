#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// Read-phase checks on a rig template. Nothing here touches the scene, so all of it runs
// before createRig queues its first dagMod operation.

#include "ControlMarkup.h"
#include "JointMarkup.h"
#include "RigJsonStructs.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <vector>

// Collects every problem instead of stopping at the first, so one build attempt reports them all.
struct ValidationReport
{
	std::vector<std::string> errors;
	std::vector<std::string> warnings;

	// where: the JSON location, e.g. modulePath(1, "fkchain_2") + ".parentStructure.start"
	void addError(const std::string& where, const std::string& message);
	void addWarning(const std::string& where, const std::string& message);
	bool hasErrors() const;
};

struct ModulePlugInfo
{
	std::string name;
	bool hasControl = true;   // A constraint needs a control on its target child plug to host the space attribute.
	// False for a plug whose input the module reads itself (the pole's and settings', which take slot drivers; an internal plug): a
	// constraint would take the input over, so a template constraint on it is a read-phase error (design/two-bone-ik.md).
	bool allowsConstraint = true;
	// Not empty for an internal plug: the name of the module's own child plug whose parentStructure parent it takes.
	// The template can't name a parent for it, so a parentStructure entry for it is an error too.
	std::string followsPlug;
	// Not empty for a plug the template may parent but need not: with no parentStructure entry it takes the parent of this
	// plug of the same module, where any other unlisted plug takes layout_00_M_MOD.end (Ribbon's end follows its start).
	std::string defaultsToPlug;
	// True for a plug the template may leave unparented, and then it stays unconnected and the module falls back to its own behaviour
	// (TwoBoneIk's ikTarget: the end joint reaches the IK handle). Every other plug with no entry takes layout_00_M_MOD.end.
	bool optional = false;
	// The module's sockets whose value does not depend on this plug's input (design/archive/limb.md section 8: ikTarget leaves ik, pole and settings alone).
	// The module-cycle check does not follow a path that enters the module through this plug and leaves by one of them, so a foot that
	// hangs from the handle and feeds ikTarget is not a loop. The module's attributeAffects and compute() must really keep to this.
	std::vector<std::string> blindSockets;
	// True for a plug with no default parent (the anchored Ribbon's anchors and settings, D80): with no parentStructure or
	// matrixParentStructure entry it is a read-phase error, where any other plug would take layout_00_M_MOD.end.
	bool required = false;
	// True for a plug that names the control which holds the module's channels (the anchored Ribbon's settings, D80): its socket must
	// carry a control, though the plug has none of its own.
	bool hostsChannels = false;
};

// Which controls of its own module a control with no plug constraint may follow as drivers. `allowedSlots` are indices into the module's
// controls (its driver catalog). `reason` says why the others are refused, in the template error.
struct OwnDriverLimit
{
	std::size_t slot = 0;
	std::vector<std::size_t> allowedSlots;
	std::string reason;

	bool allows(int driverSlot) const;   // false for -1, a socket
};

// The limit on `slot` in `limits`, or null when the control has none.
const OwnDriverLimit* findOwnDriverLimit(const std::vector<OwnDriverLimit>& limits, std::size_t slot);

// The child plug and socket names a module will create, known before anything is built.
struct ModuleInterface
{
	std::vector<ModulePlugInfo> childPlugs;
	std::vector<std::string> sockets;
	// The sockets with no control transform, a blended joint's or a hidden tweaker's world. They are valid constraint drivers and
	// matrix parents, but not DAG parents: a child plug with a control cannot name one in parentStructure. The module's built sockets must match.
	std::vector<std::string> matrixOnlySockets;
	std::vector<ControlMarkup> controls;   // One per control the module creates, in creation order
	// The driver catalog's names (design/driver-catalog.md): one per control, "spine_00_M". A constraint's driver is one of these or a socket.
	std::vector<std::string> drivers;
	// True for a module whose controls with no child plug can take a constraint's drivers on the module itself (a slot override): FkChain,
	// FkHierarchy and TwoBoneIk. A constraint's targetControl must name one of those controls. The first control is on the start child plug.
	bool takesSlotDrivers = false;
	// The first index in `controls` that can take a slot override, and the first a control of this module can follow as its own module's
	// driver: the controls before it cannot. 0 for FkChain, FkHierarchy and TwoBoneIk. A Ribbon with an fk chain sets it to its first fk
	// control, which rides the module's start, so only the fk controls after it take drivers, and an ik control or a tweaker is neither.
	std::size_t slotChainFirst = 0;
	// The indices into `controls` of the controls after the first that are on a child plug of their own (TwoBoneIk's handle, pole and
	// settings). Those take a plug constraint, not a slot override.
	std::vector<std::size_t> plugControls;
	// The indices into `controls` of controls on a child plug that refuse a plug constraint and take a slot override instead (TwoBoneIk's
	// pole and settings): the module reads their parent itself, so a constraint node on the plug would loop through the module. Not in
	// plugControls' error.
	std::vector<std::size_t> slotPlugControls;
	// Controls that may follow only some controls of their own module. A control with no entry follows any control before it.
	std::vector<OwnDriverLimit> ownDriverLimits;
	// The module's attribute that carries its ik/fk blend, which another module can follow (TwoBoneIk: "ikFkBlend"), or empty for a
	// module with none. The default is no blend to follow.
	std::string blendSource;
	// For a module that follows another module's blend (the ReverseFoot): the name of that module, or empty. validateBlendDrivers checks it.
	std::string blendDriver;
	// For a follower whose output the driver must read, or it does nothing (the ReverseFoot's ankle socket feeds the TwoBoneIk's ikTarget):
	// the driver's child plug, and this module's socket that must be its parent. Empty for none. validateBlendDrivers checks it.
	std::string driverPlug;
	std::string driverPlugSocket;

	const ModulePlugInfo* findChildPlug(const std::string& name) const;
	bool hasSocket(const std::string& name) const;
	bool hasDriver(const std::string& name) const;   // a catalog name or a socket
	int driverIndex(const std::string& name) const;   // the catalog entry's index (its control's slot), -1 for a socket or no such name
	bool isMatrixOnly(const std::string& socketName) const;
	const OwnDriverLimit* findOwnDriverLimit(std::size_t slot) const;   // null when the control has none
};

// Module name -> interface. Includes the layout module.
using ModuleInterfaceMap = std::unordered_map<std::string, ModuleInterface>;

namespace RigTemplateValidation
{
	// "rigModules[1] 'fkchain_2'", the prefix for every message about one module.
	std::string modulePath(std::size_t index, const std::string& name);
	// The same for a module in the expanded list. A generated mirror names the template entry it came from,
	// "rigModules[3] 'arm_l' (mirror 'arm_r')", because its own index is not in the file.
	std::string modulePath(std::size_t index, const RigModuleData& module);

	// What to do instead of a module type that was removed ("Limb": a TwoBoneIk and an anchored Ribbon, D80), or empty for any other
	// type. The read phase reports it in place of the unknown type error, so an old template says how to fix it.
	std::string removedModuleTypeHint(const std::string& moduleType);

	// The error for a moduleType templates cannot build: the removed type's hint when it has one, else the list of types that can be built.
	std::string unknownModuleTypeMessage(const std::string& moduleType, const std::string& buildableTypes);

	// "constraints[0] 'armSpace_00_L_CON'", and the mirror form like modulePath.
	std::string constraintPath(std::size_t index, const std::string& name);
	std::string constraintPath(std::size_t index, const RigConstraintData& constraint);

	// "poseSolvers[0] 'shoulderFix_00_L_CON'", and the mirror form like modulePath.
	std::string poseSolverPath(std::size_t index, const std::string& name);
	std::string poseSolverPath(std::size_t index, const RigPoseSolverData& solver);

	// "remaps[0] 'lidRemap_00_M_CON'".
	std::string remapPath(std::size_t index, const std::string& name);

	// Reports a non-object, a missing required key, or any key in neither list.
	// Unknown keys are errors: a typo in an optional key would otherwise fall back to its default silently.
	void checkKeys(
		const nlohmann::json& jsonObject,
		std::initializer_list<const char*> requiredKeys,
		std::initializer_list<const char*> optionalKeys,
		const std::string& where,
		ValidationReport& report);

	// checkKeys for key lists built at run time, such as a module's from its ModuleArgSchema.
	void checkKeyLists(
		const nlohmann::json& jsonObject,
		const std::vector<const char*>& requiredKeys,
		const std::vector<const char*>& optionalKeys,
		const std::string& where,
		ValidationReport& report);

	// The keys one section of a template takes: "template", "module", "constraint", "constraintDriver",
	// "poseSolver", "poseSolverDriver", "remap" and "remapChannel". One table, so the checks below and
	// getRigTemplateSchema name the same keys, and a new key is one row.
	// The section names. getRigTemplateSchema serves them as the keys of `keySets`, so they are public API.
	namespace KeySection
	{
		inline constexpr const char* Template{ "template" };
		inline constexpr const char* Module{ "module" };
		inline constexpr const char* Constraint{ "constraint" };
		inline constexpr const char* ConstraintDriver{ "constraintDriver" };
		inline constexpr const char* PoseSolver{ "poseSolver" };
		inline constexpr const char* PoseSolverDriver{ "poseSolverDriver" };
		inline constexpr const char* Remap{ "remap" };
		inline constexpr const char* RemapChannel{ "remapChannel" };
	}
	struct KeySet
	{
		std::string section;
		std::vector<const char*> required;
		std::vector<const char*> optional;
	};
	const std::vector<KeySet>& keySets();
	// checkKeyLists with the keys of the named section.
	void checkKeySet(const nlohmann::json& jsonObject, const char* section, const std::string& where, ValidationReport& report);
	// A regular expression for a remap channel's name (letters, digits and '_', starting with a letter), for a tool that checks a typed name
	// before it asks the core (getRigTemplateSchema serves it). The check on a remap's channels accepts exactly these names.
	std::string remapChannelNamePattern();

	// A [side, usage] pair with a known side and a usage, as the skeleton and marker files write a joint or marker
	// selector. False, with what is wrong reported at `where`, for anything else.
	bool parseSelector(const nlohmann::json& entry, const std::string& where, JointSelector& outSelector, ValidationReport& report);

	// Keys at the top level and on every module, constraint and driver. Each module's plan step checks its own moduleArgs.
	void checkTemplateKeys(const nlohmann::json& templateJson, ValidationReport& report);

	// The keys and value types of a poseSolvers list, the part of checkTemplateKeys that createRigPoseSolvers also runs on a list
	// it is given outside a template.
	void checkPoseSolverList(const nlohmann::json& solvers, ValidationReport& report);

	// rigTemplateName and rigVersion.
	void validateHeader(const RigRootData& rigData, ValidationReport& report);

	// Unique, not the reserved layout name, and usable both as a Maya node name and inside "module.socket".
	void validateModuleNames(const std::vector<RigModuleData>& modules, ValidationReport& report);

	// side and shapeType. Missing keys already took their defaults, so only present values can fail.
	// moduleVersion is checked by the module's update table (FormatUpdate::runUpdates).
	void validateModuleFields(const RigModuleData& module, const std::string& where, ValidationReport& report);

	// parentStructure, constraints and pose solvers against the planned interfaces, then cycle detection over all of them.
	// A module missing from interfaces failed its own plan step. References to it are skipped, since that error is already reported.
	void validateConnections(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report);

	// True for a "parent:module.socket" id, a socket of the rig this one is attached to.
	bool isParentSocketId(const std::string& identifier);

	// "parent:head.end" -> "head.end". Any other id comes back unchanged.
	std::string stripParentPrefix(const std::string& identifier);

	// True when every driver of the constraint is a parent socket: the body drives the control, so an attached rig
	// hides, locks and zeroes it.
	bool isDrivenByParent(const RigConstraintData& constraint);

	// Every distinct "module.socket" the template takes from its parent rig (parentStructure values and constraint
	// drivers), sorted, without the prefix. Empty for a template that is not an attachment.
	std::vector<std::string> parentSocketIds(const RigRootData& rigData);

	// A module that follows another's blend (ModuleInterface::blendDriver) needs: that module to be in the template, to have a blend to
	// follow (ModuleInterface::blendSource), and to be the module every child plug of the follower hangs from, so the foot follows the limb
	// it stands on. A follower with a driverPlug needs the driver to have that child plug, parented to the follower's driverPlugSocket
	// (the TwoBoneIk's ikTarget on the foot's ankle), or the follower's channels move nothing. A driver that failed its own plan step is
	// skipped, since that error is already reported.
	void validateBlendDrivers(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report);

	// (side, usage) must be unique across every control in the rig, because shape files and pose data key on it.
	// Joint markup is already unique, so this only fails when a joint's usage matches a layout control's (layout_N).
	void validateControlMarkup(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report);
}
