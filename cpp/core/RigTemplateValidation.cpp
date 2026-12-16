#include "RigTemplateValidation.h"
#include "AssetId.h"
#include "Constants.h"
#include "ControlChannels.h"
#include "CurveEval.h"
#include "JointMarkup.h"
#include "NamingConvention.h"
#include "PoseSolverConfig.h"
#include "PushOutSolve.h"
#include "StringUtils.h"
#include "TemplateMirror.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <utility>

// ValidationReport ----------------------------------------------------------
void ValidationReport::addError(const std::string& where, const std::string& message)
{
	errors.push_back(where + ": " + message);
}

void ValidationReport::addWarning(const std::string& where, const std::string& message)
{
	warnings.push_back(where + ": " + message);
}

bool ValidationReport::hasErrors() const
{
	return !errors.empty();
}

// ModuleInterface -------------------------------------------------------------
const ModulePlugInfo* ModuleInterface::findChildPlug(const std::string& name) const
{
	for (const ModulePlugInfo& plug : childPlugs)
	{
		if (plug.name == name)
		{
			return &plug;
		}
	}
	return nullptr;
}

bool ModuleInterface::hasSocket(const std::string& name) const
{
	return std::find(sockets.begin(), sockets.end(), name) != sockets.end();
}

bool ModuleInterface::hasDriver(const std::string& name) const
{
	return std::find(drivers.begin(), drivers.end(), name) != drivers.end() || hasSocket(name);
}

int ModuleInterface::driverIndex(const std::string& name) const
{
	const auto it = std::find(drivers.begin(), drivers.end(), name);
	return it == drivers.end() ? -1 : static_cast<int>(it - drivers.begin());
}

bool ModuleInterface::isMatrixOnly(const std::string& socketName) const
{
	return std::find(matrixOnlySockets.begin(), matrixOnlySockets.end(), socketName) != matrixOnlySockets.end();
}

namespace
{
	// Directed edges parent module -> child module, in the order they were found. An edge remembers the socket it leaves the parent by and
	// the child plug it enters the child through, because a plug can declare sockets it does not reach (ModulePlugInfo::blindSockets).
	struct ModuleEdge
	{
		std::string child;
		std::string socket;
		std::string plug;
	};
	using ModuleGraph = std::map<std::string, std::vector<ModuleEdge>>;

	// For a "(has: ...)" list in a message, where an empty list still needs a word.
	template <typename TNames>
	std::string namesOrNone(const TNames& names)
	{
		const std::string text = StringUtils::joinNames(names);
		return text.empty() ? "none" : text;
	}

	template <typename TNames>
	bool isOneOf(const std::string& value, const TNames& names)
	{
		for (const auto& name : names)
		{
			if (value == name)
			{
				return true;
			}
		}
		return false;
	}

	std::string childPlugNames(const ModuleInterface& moduleInterface)
	{
		std::vector<std::string> names;
		for (const ModulePlugInfo& plug : moduleInterface.childPlugs)
		{
			names.push_back(plug.name);
		}
		return namesOrNone(names);
	}

	// A name in the naming convention of the given kind. This also keeps '.' out of "module.socket" identifiers.
	bool isConventionName(const std::string& name, NamingConvention::Kind kind)
	{
		NamingConvention::Name parsed;
		return NamingConvention::parse(name, parsed) && parsed.kind == kind;
	}

	// Splits a "module.name" identifier and finds the module's planned interface.
	// Failed has been reported here. SkipFailedModule means the module failed its own plan step, which reported it.
	enum class LookupResult
	{
		Found,
		Failed,
		SkipFailedModule
	};

	LookupResult lookupModule(
		const std::string& identifier,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		const std::string& expectedForm,
		const std::string& where,
		ValidationReport& report,
		std::string& outModule,
		std::string& outName,
		const ModuleInterface*& pOutInterface)
	{
		if (!StringUtils::splitIdentifier(identifier, outModule, outName))
		{
			report.addError(where, "'" + identifier + "' must be '" + expectedForm + "'");
			return LookupResult::Failed;
		}

		auto it = interfaces.find(outModule);
		if (it != interfaces.end())
		{
			pOutInterface = &it->second;
			return LookupResult::Found;
		}

		if (declaredModules.count(outModule) > 0)
		{
			return LookupResult::SkipFailedModule;
		}

		report.addError(where, "no module named '" + outModule + "'");
		return LookupResult::Failed;
	}

	void checkParentSocketForm(const std::string& identifier, const std::string& where, ValidationReport& report)
	{
		std::string moduleName;
		std::string socketName;
		if (!StringUtils::splitIdentifier(RigTemplateValidation::stripParentPrefix(identifier), moduleName, socketName))
		{
			report.addError(where, "'" + identifier + "' must be '" + ParentRigId::Prefix + "module.socket'");
		}
	}

	// What a socket in a parent entry resolved to. Cross is another rig's socket, which only its own scene can check. Invalid was reported.
	enum class ParentSocketResult
	{
		Local,
		Cross,
		Invalid
	};

	// Checks one parentStructure or matrixParentStructure value: its form, that the module exists and has the socket, and that it is not
	// the module's own. A local socket comes back as parentModule, socketName and its interface.
	ParentSocketResult resolveParentSocket(
		const RigModuleData& module,
		const std::string& socketIdentifier,
		const std::string& entryPath,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ValidationReport& report,
		std::string& parentModule,
		std::string& socketName,
		const ModuleInterface*& pParentInterface)
	{
		// A parent rig's socket can only be checked against that rig's scene, which the attach step does.
		if (RigTemplateValidation::isParentSocketId(socketIdentifier))
		{
			checkParentSocketForm(socketIdentifier, entryPath, report);
			return ParentSocketResult::Cross;
		}

		const std::string expectedForm = std::string("module.socket', or '") + RigNaming::LayoutModule + "." + PlugAndSocketNames::End;
		if (lookupModule(socketIdentifier, declaredModules, interfaces, expectedForm, entryPath, report, parentModule, socketName, pParentInterface)
			!= LookupResult::Found)
		{
			return ParentSocketResult::Invalid;
		}

		if (parentModule == module.name)
		{
			// Every module input affects every output, so any child plug on the module's own socket is a DG cycle.
			report.addError(entryPath, "a module cannot parent to its own socket ('" + socketIdentifier + "'), it makes a DG cycle");
			return ParentSocketResult::Invalid;
		}

		if (!pParentInterface->hasSocket(socketName))
		{
			report.addError(entryPath, "no socket '" + socketName + "' on '" + parentModule + "' (has: " + namesOrNone(pParentInterface->sockets) + ")");
			return ParentSocketResult::Invalid;
		}
		return ParentSocketResult::Local;
	}

	class CycleFinder
	{
	public:
		CycleFinder(const ModuleGraph& graph, const ModuleInterfaceMap& interfaces, ValidationReport& report, const char* edgeKind)
			: fGraph(graph)
			, fInterfaces(interfaces)
			, fReport(report)
			, fEdgeKind(edgeKind)
		{
		}

		void run()
		{
			for (const auto& [moduleName, edges] : fGraph)
			{
				if (fState[{ moduleName, std::string() }] == State::Unvisited)
				{
					visit(moduleName, std::string());
				}
			}
		}

	private:
		enum class State
		{
			Unvisited,
			OnStack,
			Done
		};

		// A visit is a module and the child plug it was entered through (empty where a search starts): a module entered through a plug that
		// is blind to a socket does not depend on that plug for the socket, so a path may not leave by it.
		using Visit = std::pair<std::string, std::string>;

		bool isBlind(const Visit& visit, const std::string& socket) const
		{
			const auto itInterface = fInterfaces.find(visit.first);
			const ModulePlugInfo* pPlug = !visit.second.empty() && itInterface != fInterfaces.end() ? itInterface->second.findChildPlug(visit.second) : nullptr;
			return pPlug != nullptr && isOneOf(socket, pPlug->blindSockets);
		}

		void visit(const std::string& moduleName, const std::string& enteredBy)
		{
			const Visit here{ moduleName, enteredBy };
			fState[here] = State::OnStack;
			fStack.push_back(here);

			auto it = fGraph.find(moduleName);
			if (it != fGraph.end())
			{
				for (const ModuleEdge& edge : it->second)
				{
					if (isBlind(here, edge.socket))
					{
						continue;
					}
					const Visit next{ edge.child, edge.plug };
					if (fState[next] == State::OnStack)
					{
						reportCycle(next);
					}
					else if (fState[next] == State::Unvisited)
					{
						visit(edge.child, edge.plug);
					}
				}
			}

			fStack.pop_back();
			fState[here] = State::Done;
		}

		void reportCycle(const Visit& cycleStart)
		{
			auto it = std::find(fStack.begin(), fStack.end(), cycleStart);
			std::string path;
			for (; it != fStack.end(); ++it)
			{
				path += it->first + " -> ";
			}
			path += cycleStart.first;
			fReport.addError("module graph", std::string("cycle through ") + fEdgeKind + ": " + path);
		}

		const ModuleGraph& fGraph;
		const ModuleInterfaceMap& fInterfaces;
		ValidationReport& fReport;
		const char* fEdgeKind;   // "parentStructure and constraint drivers" or "DAG parents", for the message
		std::map<Visit, State> fState;
		std::vector<Visit> fStack;
	};

	void validateParentStructure(
		const RigModuleData& module,
		const std::string& where,
		const ModuleInterface& moduleInterface,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ModuleGraph& graph,
		ModuleGraph& dagGraph,
		ValidationReport& report)
	{
		// Sorted, so messages come out in a stable order.
		const std::map<std::string, std::string> parentStructure(module.parentStructure.begin(), module.parentStructure.end());

		for (const ModulePlugInfo& plug : moduleInterface.childPlugs)
		{
			if (plug.required && module.parentStructure.count(plug.name) == 0 && module.matrixParentStructure.count(plug.name) == 0)
			{
				report.addError(where + "." + TemplateKey::ParentStructure, "child plug '" + plug.name + "' has no default parent, so it needs an entry");
			}
		}

		for (const auto& [plugName, socketIdentifier] : parentStructure)
		{
			const std::string entryPath = where + "." + TemplateKey::ParentStructure + "." + plugName;

			const ModulePlugInfo* pPlugInfo = moduleInterface.findChildPlug(plugName);
			if (pPlugInfo == nullptr)
			{
				report.addError(entryPath, "no child plug '" + plugName + "' on this module (has: " + childPlugNames(moduleInterface) + ")");
			}
			else if (!pPlugInfo->followsPlug.empty())
			{
				report.addError(entryPath, "child plug '" + plugName + "' is internal: it follows the parent of '" + pPlugInfo->followsPlug
					+ "', so it takes no parentStructure entry");
				continue;
			}

			std::string parentModule;
			std::string socketName;
			const ModuleInterface* pParentInterface = nullptr;
			if (resolveParentSocket(module, socketIdentifier, entryPath, declaredModules, interfaces, report, parentModule, socketName, pParentInterface)
				!= ParentSocketResult::Local)
			{
				continue;
			}

			// The entry is the DAG parent when the plug has a control to parent. A socket with no control transform cannot be one, and
			// a plug with no control (an aim plug, a limb's ikTarget) has nothing to parent, so its entry is only a matrix parent.
			const bool hasControl = pPlugInfo == nullptr || pPlugInfo->hasControl;
			if (hasControl && pParentInterface->isMatrixOnly(socketName))
			{
				std::vector<std::string> withControl;
				for (const std::string& name : pParentInterface->sockets)
				{
					if (!pParentInterface->isMatrixOnly(name))
					{
						withControl.push_back(name);
					}
				}
				report.addError(entryPath, "'" + socketIdentifier + "' is a matrix-only socket and has no control to be a DAG parent. A valid dagParent must be given here: "
					"a socket with a control (on '" + parentModule + "': " + namesOrNone(withControl) + "). To keep following its matrix, name '"
					+ socketIdentifier + "' in matrixParentStructure for '" + plugName + "'");
				continue;
			}
			if (pPlugInfo != nullptr && pPlugInfo->hostsChannels && pParentInterface->isMatrixOnly(socketName))
			{
				report.addError(entryPath, "'" + socketIdentifier + "' is a matrix-only socket, and '" + plugName + "' needs a socket with a control "
					"to hold this module's channels");
				continue;
			}

			if (hasControl)
			{
				dagGraph[parentModule].push_back({ module.name, socketName, plugName });
			}
			// A plug with a matrixParentStructure entry takes its matrix from that, and validateMatrixParentStructure adds the edge.
			if (module.matrixParentStructure.count(plugName) == 0)
			{
				graph[parentModule].push_back({ module.name, socketName, plugName });
			}
		}
	}

	// The matrix parents named apart from the DAG parent: any socket, with or without a control.
	void validateMatrixParentStructure(
		const RigModuleData& module,
		const std::string& where,
		const ModuleInterface& moduleInterface,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ModuleGraph& graph,
		ValidationReport& report)
	{
		const std::map<std::string, std::string> matrixParentStructure(module.matrixParentStructure.begin(), module.matrixParentStructure.end());

		for (const auto& [plugName, socketIdentifier] : matrixParentStructure)
		{
			const std::string entryPath = where + "." + TemplateKey::MatrixParentStructure + "." + plugName;

			const ModulePlugInfo* pPlugInfo = moduleInterface.findChildPlug(plugName);
			if (pPlugInfo == nullptr)
			{
				report.addError(entryPath, "no child plug '" + plugName + "' on this module (has: " + childPlugNames(moduleInterface) + ")");
				continue;
			}
			if (!pPlugInfo->followsPlug.empty())
			{
				report.addError(entryPath, "child plug '" + plugName + "' is internal: it follows the parent of '" + pPlugInfo->followsPlug
					+ "', so it takes no matrixParentStructure entry");
				continue;
			}

			std::string parentModule;
			std::string socketName;
			const ModuleInterface* pParentInterface = nullptr;
			if (resolveParentSocket(module, socketIdentifier, entryPath, declaredModules, interfaces, report, parentModule, socketName, pParentInterface)
				== ParentSocketResult::Local)
			{
				graph[parentModule].push_back({ module.name, socketName, plugName });
			}
		}
	}

	// The module that makes the control marked [side, usage], when a slot override can take it: its module has to take slot drivers, and
	// the first control is on the module's start child plug, so that one is a plug target.
	bool resolveSlotControl(
		const std::array<std::string, 2>& selector,
		const std::string& path,
		const ModuleInterfaceMap& interfaces,
		ValidationReport& report,
		std::string& outModule,
		std::size_t& outSlot,
		const ModuleInterface*& outInterface)
	{
		for (const auto& [moduleName, moduleInterface] : interfaces)
		{
			for (std::size_t i = 0; i < moduleInterface.controls.size(); ++i)
			{
				const ControlMarkup& markup = moduleInterface.controls[i];
				if (markup.side != selector[0] || markup.usage != selector[1])
				{
					continue;
				}
				if (!moduleInterface.takesSlotDrivers)
				{
					report.addError(path, "the control is on '" + moduleName + "', which does not take drivers on a control (FkChain, FkHierarchy, TwoBoneIk and a Ribbon with an fk chain do)");
					return false;
				}
				if (i < moduleInterface.slotChainFirst)
				{
					report.addError(path, "the control is on '" + moduleName + "' but is not one that takes drivers there: a Ribbon takes them on its fk controls after the first, and an ik control or a tweaker follows the ribbon's own curve");
					return false;
				}
				if (i == moduleInterface.slotChainFirst)
				{
					report.addError(path, "the control is on '" + moduleName + ".start': use target '" + moduleName + ".start'");
					return false;
				}
				if (std::find(moduleInterface.plugControls.begin(), moduleInterface.plugControls.end(), i) != moduleInterface.plugControls.end())
				{
					report.addError(path, "the control is on a child plug of '" + moduleName + "': use target '" + moduleName + ".<childPlug>'");
					return false;
				}
				outModule = moduleName;
				outSlot = i;
				outInterface = &moduleInterface;
				return true;
			}
		}
		report.addError(path, "no module makes a control with side '" + selector[0] + "' and usage '" + selector[1] + "'");
		return false;
	}

	void validateConstraints(
		const std::vector<RigConstraintData>& constraints,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ModuleGraph& graph,
		ValidationReport& report)
	{
		std::map<std::string, std::size_t> constraintNames;   // name -> first index
		std::map<std::string, std::string> constrainedPlugs;   // "module.childPlug" -> constraint name

		for (std::size_t c = 0; c < constraints.size(); ++c)
		{
			const RigConstraintData& constraint = constraints[c];
			const std::string where = RigTemplateValidation::constraintPath(c, constraint);

			if (!isConventionName(constraint.name, NamingConvention::Kind::Constraint))
			{
				report.addError(where, "name must be " + std::string(NamingConvention::Form) + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Constraint));
			}
			else if (!constraintNames.emplace(constraint.name, c).second)
			{
				report.addError(where, "name is already used by " + RigTemplateValidation::constraintPath(constraintNames[constraint.name], constraints[constraintNames[constraint.name]]));
			}

			if (ConstraintTypes::indexOf(constraint.type) < 0)
			{
				report.addError(where + "." + TemplateKey::ConstraintType, "unknown constraint type '" + constraint.type + "' (has: " + namesOrNone(ConstraintTypes::All) + ")");
			}

			// Target child plug, or a control with no child plug
			std::string targetModule;
			std::string targetPlug;
			std::size_t targetSlot = 0;
			const ModuleInterface* pTargetInterface = nullptr;
			const bool isSlot = constraint.isSlotOverride();
			const std::string targetPath = where + "." + (isSlot ? TemplateKey::ConstraintTargetControl : TemplateKey::ConstraintTarget);
			LookupResult targetResult = LookupResult::Failed;
			if (isSlot)
			{
				if (resolveSlotControl(constraint.targetControl, targetPath, interfaces, report, targetModule, targetSlot, pTargetInterface))
				{
					targetResult = LookupResult::Found;
					const std::string control = constraint.targetControl[0] + "/" + constraint.targetControl[1];
					if (!constrainedPlugs.emplace(control, constraint.name).second)
					{
						report.addError(targetPath, "control '" + control + "' is already the target of constraint '" + constrainedPlugs[control] + "'");
						targetResult = LookupResult::Failed;
					}
				}
			}
			else
			{
				targetResult = lookupModule(constraint.target, declaredModules, interfaces, "module.childPlug",
					targetPath, report, targetModule, targetPlug, pTargetInterface);
			}

			if (targetResult == LookupResult::Found && !isSlot)
			{
				const ModulePlugInfo* pPlugInfo = pTargetInterface->findChildPlug(targetPlug);
				if (pPlugInfo == nullptr)
				{
					report.addError(targetPath, "no child plug '" + targetPlug + "' on '" + targetModule + "' (has: " + childPlugNames(*pTargetInterface) + ")");
					targetResult = LookupResult::Failed;
				}
				else if (!pPlugInfo->hasControl)
				{
					report.addError(targetPath, "child plug '" + constraint.target + "' has no control to hold the space attribute");
				}
				else if (!pPlugInfo->allowsConstraint)
				{
					report.addError(targetPath, "child plug '" + constraint.target + "' does not take a constraint: its module owns its space");
				}
				else if (!constrainedPlugs.emplace(constraint.target, constraint.name).second)
				{
					// The control can only hold one space attribute, and the child plug one parent matrix.
					report.addError(targetPath, "child plug '" + constraint.target + "' is already the target of constraint '" + constrainedPlugs[constraint.target] + "'");
				}
			}

			// Drivers
			if (constraint.drivers.empty())
			{
				report.addError(where + "." + TemplateKey::ConstraintDrivers, "needs at least one driver");
				continue;
			}

			std::set<std::string> labels;

			for (std::size_t d = 0; d < constraint.drivers.size(); ++d)
			{
				const RigConstraintDriverData& driver = constraint.drivers[d];
				const std::string driverPath = where + "." + TemplateKey::ConstraintDrivers + "[" + std::to_string(d) + "]";

				if (driver.label.empty())
				{
					report.addError(driverPath + "." + TemplateKey::DriverLabel, "label is empty");
				}
				else if (!labels.insert(driverWeightChannelName(driver.label)).second)
				{
					// A label names the driver's weight channel, so two labels that make the same channel name are indistinguishable
					// to the animator.
					report.addError(driverPath + "." + TemplateKey::DriverLabel, "label '" + driver.label + "' makes the same weight channel name as another driver of this constraint");
				}

				// A label that is the socket's own name (the default) carries the side, so the two sides' weight channels would have
				// different names and a pose could not copy across.
				if (constraint.mirror && constraint.drivers.size() > 1 && driver.label == driver.driver)
				{
					report.addError(driverPath + "." + TemplateKey::DriverLabel, "a mirrored constraint with several drivers needs an explicit label, so both sides' weight channels have the same name");
				}

				// Unset (NaN) is allowed: the build makes the first driver 1 and the rest 0. Any weight 0 to 1 is valid, and the
				// weights need not add up to 1: the control's own parent takes what is left.
				if (driver.weight < 0.0 || driver.weight > 1.0)
				{
					report.addError(driverPath + "." + TemplateKey::DriverWeight, "weight must be between 0 and 1");
				}

				const std::string socketPath = driverPath + "." + TemplateKey::Driver;
				if (RigTemplateValidation::isParentSocketId(driver.driver))
				{
					checkParentSocketForm(driver.driver, socketPath, report);
					continue;
				}

				std::string driverModule;
				std::string socketName;
				const ModuleInterface* pDriverInterface = nullptr;
				if (lookupModule(driver.driver, declaredModules, interfaces, "module.name",
					socketPath, report, driverModule, socketName, pDriverInterface) != LookupResult::Found)
				{
					continue;
				}

				if (!pDriverInterface->hasDriver(socketName))
				{
					report.addError(socketPath, "no driver '" + socketName + "' on '" + driverModule + "' (has: " + namesOrNone(pDriverInterface->drivers)
						+ ", and the sockets " + namesOrNone(pDriverInterface->sockets) + ")");
					continue;
				}

				if (targetResult == LookupResult::Found)
				{
					if (driverModule == targetModule)
					{
						// A control with no child plug may follow a control of its own module that the module solves before it. Compute reads
						// that control from the worlds it has solved, so nothing is connected and the rig's graph gets no edge. A control that
						// comes later is a child of this one or has not been solved yet, and a socket is a connection back into the module.
						const int driverSlot = pDriverInterface->driverIndex(socketName);
						if (!isSlot)
						{
							report.addError(socketPath, "a module cannot drive its own child plug, it makes a DG cycle");
						}
						else if (driverSlot < 0)
						{
							report.addError(socketPath, "a control can follow a control of its own module, not its socket '" + socketName + "'");
						}
						else if (static_cast<std::size_t>(driverSlot) < pTargetInterface->slotChainFirst)
							{
								report.addError(socketPath, "'" + socketName + "' is not on the chain of controls that follow each other (a Ribbon's fk controls): an ik control or a tweaker is solved from the ribbon's curve, which the fk chain makes");
							}
							else if (static_cast<std::size_t>(driverSlot) >= targetSlot)
						{
							report.addError(socketPath, "'" + socketName + "' comes at or after the control it would drive, so '" + driverModule
								+ "' has not solved it yet (a control can follow only a control before it)");
						}
						continue;
					}
					graph[driverModule].push_back({ targetModule, socketName, targetPlug });
				}
			}

		}
	}

	// Everything about a collision that needs no scene: its name, type, numbers, follow selector and target plug. Whether the
	// followed joint exists, and which module drives it, are checked by the build, which has the joints.
	void validateCollisions(
		const std::vector<RigCollisionData>& collisions,
		const std::vector<RigConstraintData>& constraints,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ValidationReport& report)
	{
		std::map<std::string, std::size_t> names;
		std::map<std::string, std::string> collidedPlugs;   // "module.childPlug" -> collision name

		for (std::size_t c = 0; c < collisions.size(); ++c)
		{
			const RigCollisionData& collision = collisions[c];
			const std::string where = RigTemplateValidation::collisionPath(c, collision);

			// A collision node is named like a constraint (_CON), and both live in one namespace.
			if (!isConventionName(collision.name, NamingConvention::Kind::Constraint))
			{
				report.addError(where, "name must be " + std::string(NamingConvention::Form) + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Constraint));
			}
			else if (!names.emplace(collision.name, c).second)
			{
				report.addError(where, "name is already used by collision " + RigTemplateValidation::collisionPath(names[collision.name], collisions[names[collision.name]]));
			}
			else if (std::any_of(constraints.begin(), constraints.end(), [&collision](const RigConstraintData& constraint)
				{
					return constraint.name == collision.name;
				}))
			{
				report.addError(where, "name is already used by a constraint");
			}

			if (collision.type != CollisionTypes::PushOut)
			{
				report.addError(where + "." + TemplateKey::ConstraintType, "'" + collision.type + "' is not a collision type (the only one is " + CollisionTypes::PushOut + ")");
			}

			std::string numberError;
			const PushOutSolve::Capsule capsule{ collision.radius, collision.halfLength };
			const PushOutSolve::Settings settings{ collision.margin, collision.maxPush, collision.weight };
			if (!PushOutSolve::validate(capsule, settings, numberError))
			{
				// The message starts with the key it is about, which is in the capsule object or the entry.
				const bool isInCapsule = numberError.rfind("radius", 0) == 0 || numberError.rfind("halfLength", 0) == 0;
				const char* key = numberError.rfind("radius", 0) == 0 ? TemplateKey::CapsuleRadius
					: numberError.rfind("halfLength", 0) == 0 ? TemplateKey::CapsuleHalfLength
					: numberError.rfind("margin", 0) == 0 ? TemplateKey::CollisionMargin
					: numberError.rfind("maxPush", 0) == 0 ? TemplateKey::CollisionMaxPush
					: TemplateKey::ConstraintWeight;
				report.addError(where + (isInCapsule ? std::string(".") + TemplateKey::CollisionCapsule : std::string()) + "." + key, numberError);
			}

			const std::string followPath = where + "." + TemplateKey::CollisionCapsule + "." + TemplateKey::CapsuleFollow;
			if (!isValidSideName(collision.follow[0]))
			{
				report.addError(followPath, "'" + collision.follow[0] + "' is not one of " + SideNames::Center + ", " + SideNames::Left + ", " + SideNames::Right);
			}
			if (collision.follow[1].empty())
			{
				report.addError(followPath, "usage is empty");
			}
			const auto isFinite = [](const std::array<double, 3>& values)
			{
				return std::all_of(values.begin(), values.end(), [](double value)
				{
					return std::isfinite(value);
				});
			};
			if (!isFinite(collision.translate))
			{
				report.addError(where + "." + TemplateKey::CollisionCapsule + "." + TemplateKey::CapsuleOffset + "." + TemplateKey::OffsetTranslate, "must be three finite numbers");
			}
			if (!isFinite(collision.rotate))
			{
				report.addError(where + "." + TemplateKey::CollisionCapsule + "." + TemplateKey::CapsuleOffset + "." + TemplateKey::OffsetRotate, "must be three finite numbers");
			}

			std::string targetModule;
			std::string targetPlug;
			const ModuleInterface* pTargetInterface = nullptr;
			const std::string targetPath = where + "." + TemplateKey::ConstraintTarget;
			if (lookupModule(collision.target, declaredModules, interfaces, "module.childPlug",
				targetPath, report, targetModule, targetPlug, pTargetInterface) != LookupResult::Found)
			{
				continue;
			}
			const ModulePlugInfo* pPlugInfo = pTargetInterface->findChildPlug(targetPlug);
			if (pPlugInfo == nullptr)
			{
				report.addError(targetPath, "no child plug '" + targetPlug + "' on '" + targetModule + "' (has: " + childPlugNames(*pTargetInterface) + ")");
			}
			else if (!pPlugInfo->hasControl)
			{
				report.addError(targetPath, "child plug '" + collision.target + "' has no control to push out");
			}
			else if (!pPlugInfo->allowsConstraint)
			{
				// The same rule as a constraint: a plug whose input the module owns cannot take the feed over.
				report.addError(targetPath, "child plug '" + collision.target + "' does not take a collision: its module owns its space");
			}
			else if (!collidedPlugs.emplace(collision.target, collision.name).second)
			{
				report.addError(targetPath, "child plug '" + collision.target + "' is already the target of collision '" + collidedPlugs[collision.target] + "'");
			}
		}
	}

	// Everything about a pose solver the template can say without a scene: its name, settings, drivers and targets, and the module
	// graph's edges from each driver's module to each target's. A driver that is a control channel is found, and its loop checked,
	// by the build. The pose file is read by the build too.
	void validatePoseSolvers(
		const RigRootData& rigData,
		const std::set<std::string>& declaredModules,
		const ModuleInterfaceMap& interfaces,
		ModuleGraph& graph,
		ValidationReport& report)
	{
		std::map<std::string, std::size_t> solverNames;        // name -> first index
		std::map<std::string, std::string> fixedUpPlugs;       // "module.childPlug" -> solver name

		for (std::size_t s = 0; s < rigData.rigPoseSolvers.size(); ++s)
		{
			const RigPoseSolverData& solver = rigData.rigPoseSolvers[s];
			const std::string where = RigTemplateValidation::poseSolverPath(s, solver);

			// A solver node is named like a constraint (_CON), and constraints, collisions and solvers live in one namespace.
			if (!isConventionName(solver.name, NamingConvention::Kind::Constraint))
			{
				report.addError(where, "name must be " + std::string(NamingConvention::Form) + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Constraint));
			}
			else if (!solverNames.emplace(solver.name, s).second)
			{
				report.addError(where, "name is already used by pose solver " + RigTemplateValidation::poseSolverPath(solverNames[solver.name], rigData.rigPoseSolvers[solverNames[solver.name]]));
			}
			else if (std::any_of(rigData.rigConstraints.begin(), rigData.rigConstraints.end(), [&solver](const RigConstraintData& constraint)
				{
					return constraint.name == solver.name;
				})
				|| std::any_of(rigData.rigCollisions.begin(), rigData.rigCollisions.end(), [&solver](const RigCollisionData& collision)
				{
					return collision.name == solver.name;
				}))
			{
				report.addError(where, "name is already used by a constraint or a collision");
			}

			const int mode = enumIndexOf(PoseSolverModes::All, solver.mode);
			if (mode < 0)
			{
				report.addError(where + "." + TemplateKey::SolverMode, "'" + solver.mode + "' is not a drivers mode (has: " + namesOrNone(PoseSolverModes::All) + ")");
			}
			if (enumIndexOf(PoseSolverKernels::All, solver.kernel) < 0)
			{
				report.addError(where + "." + TemplateKey::SolverKernel, "'" + solver.kernel + "' is not a kernel (has: " + namesOrNone(PoseSolverKernels::All) + ")");
			}
			if (enumIndexOf(PoseSolverMetrics::All, solver.metric) < 0)
			{
				report.addError(where + "." + TemplateKey::SolverMetric, "'" + solver.metric + "' is not a metric (has: " + namesOrNone(PoseSolverMetrics::All) + ")");
			}
			if (!std::isfinite(solver.translationScale) || !(solver.translationScale > 0.0))
			{
				report.addError(where + "." + TemplateKey::SolverTranslationScale, "must be above 0");
			}

			// Targets
			std::vector<std::pair<std::string, std::string>> targets;   // module, plug of each target that is valid
			if (solver.targets.empty())
			{
				report.addError(where + "." + TemplateKey::SolverTargets, "needs at least one target");
			}
			for (std::size_t t = 0; t < solver.targets.size(); ++t)
			{
				const std::string& target = solver.targets[t];
				const std::string targetPath = where + "." + TemplateKey::SolverTargets + "[" + std::to_string(t) + "]";
				std::string targetModule;
				std::string targetPlug;
				const ModuleInterface* pTargetInterface = nullptr;
				if (lookupModule(target, declaredModules, interfaces, "module.childPlug", targetPath, report, targetModule, targetPlug, pTargetInterface) != LookupResult::Found)
				{
					continue;
				}
				const ModulePlugInfo* pPlugInfo = pTargetInterface->findChildPlug(targetPlug);
				if (pPlugInfo == nullptr)
				{
					report.addError(targetPath, "no child plug '" + targetPlug + "' on '" + targetModule + "' (has: " + childPlugNames(*pTargetInterface) + ")");
				}
				else if (!pPlugInfo->hasControl)
				{
					report.addError(targetPath, "child plug '" + target + "' has no control to correct");
				}
				else if (!pPlugInfo->allowsConstraint)
				{
					// The same rule as a constraint: a plug whose input the module owns cannot take the feed over.
					report.addError(targetPath, "child plug '" + target + "' does not take a fixup: its module owns its space");
				}
				else if (!fixedUpPlugs.emplace(target, solver.name).second)
				{
					report.addError(targetPath, "child plug '" + target + "' is already the target of pose solver '" + fixedUpPlugs[target] + "'");
				}
				else
				{
					std::string fixupName;
					if (!PoseSolverConfig::fixupName(target, fixupName))
					{
						report.addError(targetPath, "no fixup name can be made from '" + target + "'");
					}
					targets.emplace_back(targetModule, targetPlug);
				}
			}

			// Drivers
			if (solver.drivers.empty())
			{
				report.addError(where + "." + TemplateKey::ConstraintDrivers, "needs at least one driver");
				continue;
			}
			std::set<std::string> driverIds;
			for (std::size_t d = 0; d < solver.drivers.size(); ++d)
			{
				const RigPoseSolverDriverData& driver = solver.drivers[d];
				const std::string driverPath = where + "." + TemplateKey::ConstraintDrivers + "[" + std::to_string(d) + "]";
				if (!driverIds.insert(driver.source).second)
				{
					report.addError(driverPath + "." + TemplateKey::SolverDriverSource, "'" + driver.source + "' is already a driver of this solver");
				}
				if (!std::isfinite(driver.weight) || !(driver.weight > 0.0))
				{
					report.addError(driverPath + "." + TemplateKey::DriverWeight, "must be above 0");
				}

				if (mode == PoseSolverModes::FloatIndex)   // float: "control.channel"
				{
					std::string controlName;
					std::string channelName;
					if (!StringUtils::splitIdentifier(driver.source, controlName, channelName) || !isConventionName(controlName, NamingConvention::Kind::Control))
					{
						report.addError(driverPath + "." + TemplateKey::SolverDriverSource, "'" + driver.source + "' must be 'control.channel' with a control name in the naming convention");
					}
					if (!driver.space.empty())
					{
						report.addError(driverPath + "." + TemplateKey::SolverDriverSpace, "a float driver has no space");
					}
					continue;
				}

				// Matrix: the source and the space are drivers of a module, and the module is upstream of every target's module.
				for (const std::string* pId : { &driver.source, &driver.space })
				{
					if (pId->empty())
					{
						continue;
					}
					const std::string idPath = driverPath + "." + (pId == &driver.source ? TemplateKey::SolverDriverSource : TemplateKey::SolverDriverSpace);
					if (RigTemplateValidation::isParentSocketId(*pId))
					{
						// A pose file names its drivers by id, and an id with a rig's namespace in it is not a name that can be reused.
						report.addError(idPath, "a pose solver reads drivers of its own rig, not '" + *pId + "' of a parent rig");
						continue;
					}
					std::string driverModule;
					std::string socketName;
					const ModuleInterface* pDriverInterface = nullptr;
					if (lookupModule(*pId, declaredModules, interfaces, "module.name", idPath, report, driverModule, socketName, pDriverInterface) != LookupResult::Found)
					{
						continue;
					}
					if (!pDriverInterface->hasDriver(socketName))
					{
						report.addError(idPath, "no driver '" + socketName + "' on '" + driverModule + "' (has: " + namesOrNone(pDriverInterface->drivers)
							+ ", and the sockets " + namesOrNone(pDriverInterface->sockets) + ")");
						continue;
					}
					for (const auto& [targetModule, targetPlug] : targets)
					{
						if (driverModule == targetModule)
						{
							report.addError(idPath, "a module cannot drive its own child plug, it makes a DG cycle");
							break;
						}
						graph[driverModule].push_back({ targetModule, socketName, targetPlug });
					}
				}
			}
		}
	}
}

namespace
{
	bool isChannelName(const std::string& name)
	{
		return !name.empty() && std::isalpha(static_cast<unsigned char>(name[0])) && std::all_of(name.begin(), name.end(), [](char c)
			{
				return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
			});
	}

	// The scene is not there yet, so a path can only be checked for its form: "node.attribute", with a control's name from the
	// naming convention for a source (a control is the only thing a channel reads) and, for a target that names a module, a
	// module that the template declares. Whether the attribute exists is the build's to find.
	void validateRemapPath(const std::string& path, bool isSource, const std::string& where, const std::set<std::string>& declaredModules, ValidationReport& report)
	{
		std::string node;
		std::string attribute;
		if (!StringUtils::splitIdentifier(path, node, attribute))
		{
			report.addError(where, "'" + path + "' must be \"node.attribute\"");
			return;
		}
		if (isSource)
		{
			if (!isConventionName(node, NamingConvention::Kind::Control))
			{
				report.addError(where, "'" + node + "' is not a control name from the naming convention (" + NamingConvention::Form + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Control) + ")");
			}
		}
		else if (isConventionName(node, NamingConvention::Kind::Module) && declaredModules.find(node) == declaredModules.end())
		{
			report.addError(where, "no module '" + node + "' in the template");
		}
	}

	// A remap node is named like a constraint (_CON) and shares their namespace. Everything about its channels that needs no scene.
	void validateRemaps(
		const std::vector<RigRemapData>& remaps,
		const std::vector<RigConstraintData>& constraints,
		const std::vector<RigCollisionData>& collisions,
		const std::set<std::string>& declaredModules,
		ValidationReport& report)
	{
		std::map<std::string, std::size_t> names;
		for (std::size_t r = 0; r < remaps.size(); ++r)
		{
			const RigRemapData& remap = remaps[r];
			const std::string where = RigTemplateValidation::remapPath(r, remap.name);

			if (!isConventionName(remap.name, NamingConvention::Kind::Constraint))
			{
				report.addError(where, "name must be " + std::string(NamingConvention::Form) + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Constraint));
			}
			else if (!names.emplace(remap.name, r).second)
			{
				report.addError(where, "name is already used by remap " + RigTemplateValidation::remapPath(names[remap.name], remap.name));
			}
			else if (std::any_of(constraints.begin(), constraints.end(), [&remap](const RigConstraintData& constraint)
				{
					return constraint.name == remap.name;
				})
				|| std::any_of(collisions.begin(), collisions.end(), [&remap](const RigCollisionData& collision)
				{
					return collision.name == remap.name;
				}))
			{
				report.addError(where, "name is already used by a constraint or a collision");
			}

			if (remap.channels.empty())
			{
				report.addError(where + "." + TemplateKey::RemapChannels, "needs at least one channel");
			}

			std::set<std::string> channelNames;
			for (std::size_t c = 0; c < remap.channels.size(); ++c)
			{
				const RigRemapChannelData& channel = remap.channels[c];
				const std::string channelWhere = where + "." + TemplateKey::RemapChannels + "[" + std::to_string(c) + "] '" + channel.name + "'";

				if (!isChannelName(channel.name))
				{
					report.addError(channelWhere, "name must be letters, digits and '_', starting with a letter");
				}
				else if (!channelNames.insert(channel.name).second)
				{
					report.addError(channelWhere, "name is already used by another channel of this remap");
				}

				const auto isFinite = [](double value)
				{
					return std::isfinite(value);
				};
				if (!isFinite(channel.inMin) || !isFinite(channel.inMax) || !isFinite(channel.outMin) || !isFinite(channel.outMax))
				{
					report.addError(channelWhere, "inMin, inMax, outMin and outMax must be finite numbers");
				}
				else if (channel.inMin == channel.inMax)
				{
					report.addError(channelWhere + "." + TemplateKey::RemapInMax, "must differ from inMin, or the input range is empty");
				}

				CurveEval::Interp interp;
				if (!CurveEval::parseInterp(channel.interp, interp))
				{
					report.addError(channelWhere + "." + TemplateKey::RemapInterp, "'" + channel.interp + "' is not one of " + CurveEval::interpNames());
				}
				std::string curveError;
				if (!CurveEval::validate(channel.curve, curveError))
				{
					report.addError(channelWhere + "." + TemplateKey::RemapCurve, curveError);
				}
				if (!channel.source.empty())
				{
					validateRemapPath(channel.source, true, channelWhere + "." + TemplateKey::RemapSource, declaredModules, report);
				}
				if (!channel.connectTo.empty())
				{
					validateRemapPath(channel.connectTo, false, channelWhere + "." + TemplateKey::RemapConnectTo, declaredModules, report);
				}
			}
		}
	}
}

namespace RigTemplateValidation
{
	std::string remapPath(std::size_t index, const std::string& name)
	{
		return std::string(TemplateKey::Remaps) + "[" + std::to_string(index) + "] '" + name + "'";
	}

	std::string modulePath(std::size_t index, const std::string& name)
	{
		return std::string(TemplateKey::RigModules) + "[" + std::to_string(index) + "] '" + name + "'";
	}

	std::string modulePath(std::size_t index, const RigModuleData& module)
	{
		if (!module.isMirror())
		{
			return modulePath(index, module.name);
		}
		return modulePath(static_cast<std::size_t>(module.mirrorOf), NamingConvention::swapSide(module.name))
			+ " (mirror '" + module.name + "')";
	}

	std::string removedModuleTypeHint(const std::string& moduleType)
	{
		if (moduleType == "Limb")
		{
			return "the Limb module was removed (D80): write a TwoBoneIk with the Limb's name and an anchored Ribbon after it, "
				"as docs/modules.md describes under \"Moving a Limb to a TwoBoneIk and a Ribbon\"";
		}
		return {};
	}

	std::string unknownModuleTypeMessage(const std::string& moduleType, const std::string& buildableTypes)
	{
		const std::string hint = removedModuleTypeHint(moduleType);
		return !hint.empty() ? hint : "'" + moduleType + "' is not a module type templates can build (has: " + buildableTypes + ")";
	}

	std::string constraintPath(std::size_t index, const std::string& name)
	{
		return std::string(TemplateKey::Constraints) + "[" + std::to_string(index) + "] '" + name + "'";
	}

	std::string constraintPath(std::size_t index, const RigConstraintData& constraint)
	{
		if (!constraint.isMirror())
		{
			return constraintPath(index, constraint.name);
		}
		return constraintPath(static_cast<std::size_t>(constraint.mirrorOf), NamingConvention::swapSide(constraint.name))
			+ " (mirror '" + constraint.name + "')";
	}

	std::string collisionPath(std::size_t index, const std::string& name)
	{
		return std::string(TemplateKey::Collisions) + "[" + std::to_string(index) + "] '" + name + "'";
	}

	std::string collisionPath(std::size_t index, const RigCollisionData& collision)
	{
		if (!collision.isMirror())
		{
			return collisionPath(index, collision.name);
		}
		return collisionPath(static_cast<std::size_t>(collision.mirrorOf), NamingConvention::swapSide(collision.name))
			+ " (mirror '" + collision.name + "')";
	}

	std::string poseSolverPath(std::size_t index, const std::string& name)
	{
		return std::string(TemplateKey::PoseSolvers) + "[" + std::to_string(index) + "] '" + name + "'";
	}

	std::string poseSolverPath(std::size_t index, const RigPoseSolverData& solver)
	{
		if (!solver.isMirror())
		{
			return poseSolverPath(index, solver.name);
		}
		return poseSolverPath(static_cast<std::size_t>(solver.mirrorOf), NamingConvention::swapSide(solver.name))
			+ " (mirror '" + solver.name + "')";
	}

	void checkKeys(
		const nlohmann::json& jsonObject,
		std::initializer_list<const char*> requiredKeys,
		std::initializer_list<const char*> optionalKeys,
		const std::string& where,
		ValidationReport& report)
	{
		checkKeyLists(jsonObject, std::vector<const char*>(requiredKeys), std::vector<const char*>(optionalKeys), where, report);
	}

	void checkKeyLists(
		const nlohmann::json& jsonObject,
		const std::vector<const char*>& requiredKeys,
		const std::vector<const char*>& optionalKeys,
		const std::string& where,
		ValidationReport& report)
	{
		if (!jsonObject.is_object())
		{
			report.addError(where, "must be a JSON object, got " + std::string(jsonObject.type_name()));
			return;
		}

		for (const char* key : requiredKeys)
		{
			if (!jsonObject.contains(key))
			{
				report.addError(where, std::string("missing required key '") + key + "'");
			}
		}

		for (const auto& [key, value] : jsonObject.items())
		{
			if (!isOneOf(key, requiredKeys) && !isOneOf(key, optionalKeys))
			{
				std::vector<const char*> known(requiredKeys);
				known.insert(known.end(), optionalKeys.begin(), optionalKeys.end());
				report.addError(where, "unknown key '" + key + "' (known: " + namesOrNone(known) + ")");
			}
		}
	}

	std::string remapChannelNamePattern()
	{
		return "^[A-Za-z][A-Za-z0-9_]*$";
	}

	const std::vector<KeySet>& keySets()
	{
		using namespace TemplateKey;
		static const std::vector<KeySet> sets =
		{
			{ KeySection::Template, { RigVersion, RigTemplateName, RigAuthor, RigModules }, { FormatVersion, RigName, Constraints, Collisions, PoseSolvers, Remaps } },
			{ KeySection::Module, { ModuleType, Name }, { ShapeType, Side, ModuleVersion, ParentStructure, MatrixParentStructure, ModuleArgs, Mirror } },
			{ KeySection::Constraint, { Name, ConstraintDrivers }, { ConstraintTarget, ConstraintTargetControl, ConstraintType, Mirror } },
			{ KeySection::ConstraintDriver, { Driver }, { DriverLabel, DriverWeight } },
			{ KeySection::Collision, { Name, ConstraintType, ConstraintTarget, CollisionCapsule }, { CollisionMargin, CollisionMaxPush, ConstraintWeight, Mirror } },
			{ KeySection::Capsule, { CapsuleFollow, CapsuleRadius }, { CapsuleHalfLength, CapsuleOffset } },
			{ KeySection::CapsuleOffset, {}, { OffsetTranslate, OffsetRotate } },
			{ KeySection::PoseSolver, { Name, ConstraintDrivers, SolverTargets },
				{ SolverMode, SolverKernel, SolverRadius, SolverMetric, SolverTranslationScale, SolverPoseFile, Mirror } },
			{ KeySection::PoseSolverDriver, { SolverDriverSource }, { DriverWeight, SolverDriverSpace } },
			{ KeySection::Remap, { Name, RemapChannels }, {} },
			{ KeySection::RemapChannel, { Name }, { RemapSource, RemapConnectTo, RemapInMin, RemapInMax, RemapOutMin, RemapOutMax, RemapClamp, RemapInterp, RemapCurve } },
		};
		return sets;
	}

	void checkKeySet(const nlohmann::json& jsonObject, const char* section, const std::string& where, ValidationReport& report)
	{
		for (const KeySet& set : keySets())
		{
			if (set.section == section)
			{
				checkKeyLists(jsonObject, set.required, set.optional, where, report);
				return;
			}
		}
		report.addError(where, std::string("internal error: no key set named '") + section + "'");
	}

	bool parseSelector(const nlohmann::json& entry, const std::string& where, JointSelector& outSelector, ValidationReport& report)
	{
		if (!entry.is_array() || entry.size() != 2 || !entry[0].is_string() || !entry[1].is_string())
		{
			report.addError(where, "must be [side, usage], got " + entry.dump());
			return false;
		}
		outSelector = JointSelector{ entry[0].get<std::string>(), entry[1].get<std::string>() };
		if (!isValidSideName(outSelector.side))
		{
			report.addError(where, "'" + outSelector.side + "' is not one of " + SideNames::Center + ", " + SideNames::Left + ", " + SideNames::Right);
			return false;
		}
		if (outSelector.usage.empty())
		{
			report.addError(where, "usage is empty");
			return false;
		}
		return true;
	}

	// The collisions list's keys, the same shape as the constraints' check in checkTemplateKeys, with the capsule object and
	// its offset one level down. A number list that is not three numbers is reported here, with its path.
	void checkCollisionKeys(const nlohmann::json& templateJson, ValidationReport& report)
	{
		using namespace TemplateKey;
		if (!templateJson.is_object() || !templateJson.contains(Collisions))
		{
			return;
		}
		const nlohmann::json& collisions = templateJson.at(Collisions);
		if (!collisions.is_array())
		{
			report.addError(Collisions, "must be a JSON array");
			return;
		}

		const auto checkVector = [&report](const nlohmann::json& parent, const char* key, const std::string& where)
		{
			if (!parent.contains(key))
			{
				return;
			}
			const nlohmann::json& values = parent.at(key);
			if (!values.is_array() || values.size() != 3 || !std::all_of(values.begin(), values.end(), [](const nlohmann::json& value)
				{
					return value.is_number();
				}))
			{
				report.addError(where + "." + key, "must be three numbers, got " + values.dump());
			}
		};

		for (std::size_t c = 0; c < collisions.size(); ++c)
		{
			const nlohmann::json& collision = collisions[c];
			const std::string name = collision.is_object() ? collision.value(Name, std::string()) : std::string();
			const std::string where = collisionPath(c, name);
			checkKeySet(collision, KeySection::Collision, where, report);
			if (!collision.is_object() || !collision.contains(CollisionCapsule))
			{
				continue;
			}

			const nlohmann::json& capsule = collision.at(CollisionCapsule);
			const std::string capsulePath = where + "." + CollisionCapsule;
			checkKeySet(capsule, KeySection::Capsule, capsulePath, report);
			if (!capsule.is_object())
			{
				continue;
			}
			if (capsule.contains(CapsuleFollow))
			{
				JointSelector follow;
				parseSelector(capsule.at(CapsuleFollow), capsulePath + "." + CapsuleFollow, follow, report);
			}
			if (capsule.contains(CapsuleOffset))
			{
				const nlohmann::json& offset = capsule.at(CapsuleOffset);
				const std::string offsetPath = capsulePath + "." + CapsuleOffset;
				checkKeySet(offset, KeySection::CapsuleOffset, offsetPath, report);
				if (offset.is_object())
				{
					checkVector(offset, OffsetTranslate, offsetPath);
					checkVector(offset, OffsetRotate, offsetPath);
				}
			}
			for (const char* key : { CapsuleRadius, CapsuleHalfLength })
			{
				if (capsule.contains(key) && !capsule.at(key).is_number())
				{
					report.addError(capsulePath + "." + key, "must be a number, got " + capsule.at(key).dump());
				}
			}
		}
	}

	// The poseSolvers list's keys and the type of every value, so a wrong one is named here with its path and not by nlohmann.
	void checkPoseSolverList(const nlohmann::json& solvers, ValidationReport& report)
	{
		using namespace TemplateKey;
		if (!solvers.is_array())
		{
			report.addError(PoseSolvers, "must be a JSON array");
			return;
		}

		for (std::size_t s = 0; s < solvers.size(); ++s)
		{
			const nlohmann::json& solver = solvers[s];
			const std::string name = solver.is_object() ? solver.value(Name, std::string()) : std::string();
			const std::string where = poseSolverPath(s, name);
			checkKeySet(solver, KeySection::PoseSolver, where, report);
			if (!solver.is_object())
			{
				continue;
			}

			for (const char* key : { Name, SolverMode, SolverKernel, SolverMetric, SolverPoseFile })
			{
				if (solver.contains(key) && !solver.at(key).is_string())
				{
					report.addError(where + "." + key, "must be a string, got " + solver.at(key).dump());
				}
			}
			if (solver.contains(SolverTranslationScale) && !solver.at(SolverTranslationScale).is_number())
			{
				report.addError(where + "." + SolverTranslationScale, "must be a number, got " + solver.at(SolverTranslationScale).dump());
			}
			if (solver.contains(Mirror) && !solver.at(Mirror).is_boolean())
			{
				report.addError(where + "." + Mirror, "must be true or false, got " + solver.at(Mirror).dump());
			}
			if (solver.contains(SolverRadius))
			{
				const nlohmann::json& radius = solver.at(SolverRadius);
				const bool isAuto = radius.is_string() && radius.get<std::string>() == SolverRadiusAuto;
				if (!isAuto && !(radius.is_number() && radius.get<double>() > 0.0))
				{
					report.addError(where + "." + SolverRadius, std::string("must be a number above 0 or \"") + SolverRadiusAuto + "\", got " + radius.dump());
				}
			}
			if (solver.contains(SolverTargets))
			{
				const nlohmann::json& targets = solver.at(SolverTargets);
				if (!targets.is_array() || !std::all_of(targets.begin(), targets.end(), [](const nlohmann::json& target)
					{
						return target.is_string();
					}))
				{
					report.addError(where + "." + SolverTargets, "must be a list of 'module.childPlug' strings, got " + targets.dump());
				}
			}
			if (solver.contains(ConstraintDrivers))
			{
				const nlohmann::json& drivers = solver.at(ConstraintDrivers);
				if (!drivers.is_array())
				{
					report.addError(where + "." + ConstraintDrivers, "must be a JSON array");
					continue;
				}
				for (std::size_t d = 0; d < drivers.size(); ++d)
				{
					const nlohmann::json& driver = drivers[d];
					const std::string driverPath = where + "." + ConstraintDrivers + "[" + std::to_string(d) + "]";
					checkKeySet(driver, KeySection::PoseSolverDriver, driverPath, report);
					if (!driver.is_object())
					{
						continue;
					}
					for (const char* key : { SolverDriverSource, SolverDriverSpace })
					{
						if (driver.contains(key) && !driver.at(key).is_string())
						{
							report.addError(driverPath + "." + key, "must be a string, got " + driver.at(key).dump());
						}
					}
					if (driver.contains(DriverWeight) && !driver.at(DriverWeight).is_number())
					{
						report.addError(driverPath + "." + DriverWeight, "must be a number, got " + driver.at(DriverWeight).dump());
					}
				}
			}
		}
	}

	// The remaps list's keys, entry and channel. Numbers, booleans and the curve's shape are checked here with their path, so
	// the struct conversion that follows cannot throw on them.
	void checkRemapKeys(const nlohmann::json& templateJson, ValidationReport& report)
	{
		using namespace TemplateKey;
		if (!templateJson.is_object() || !templateJson.contains(Remaps))
		{
			return;
		}
		const nlohmann::json& remaps = templateJson.at(Remaps);
		if (!remaps.is_array())
		{
			report.addError(Remaps, "must be a JSON array");
			return;
		}

		for (std::size_t r = 0; r < remaps.size(); ++r)
		{
			const nlohmann::json& remap = remaps[r];
			const std::string name = remap.is_object() && remap.contains(Name) && remap.at(Name).is_string() ? remap.at(Name).get<std::string>() : std::string();
			const std::string where = remapPath(r, name);
			checkKeySet(remap, KeySection::Remap, where, report);
			if (!remap.is_object() || !remap.contains(RemapChannels))
			{
				continue;
			}
			const nlohmann::json& channels = remap.at(RemapChannels);
			if (!channels.is_array())
			{
				report.addError(where + "." + RemapChannels, "must be a JSON array");
				continue;
			}

			for (std::size_t c = 0; c < channels.size(); ++c)
			{
				const nlohmann::json& channel = channels[c];
				const std::string channelName = channel.is_object() && channel.contains(Name) && channel.at(Name).is_string() ? channel.at(Name).get<std::string>() : std::string();
				const std::string channelWhere = where + "." + RemapChannels + "[" + std::to_string(c) + "] '" + channelName + "'";
				checkKeySet(channel, KeySection::RemapChannel, channelWhere, report);
				if (!channel.is_object())
				{
					continue;
				}
				for (const char* key : { RemapInMin, RemapInMax, RemapOutMin, RemapOutMax })
				{
					if (channel.contains(key) && !channel.at(key).is_number())
					{
						report.addError(channelWhere + "." + key, "must be a number, got " + channel.at(key).dump());
					}
				}
				for (const char* key : { Name, RemapSource, RemapConnectTo, RemapInterp })
				{
					if (channel.contains(key) && !channel.at(key).is_string())
					{
						report.addError(channelWhere + "." + key, "must be a string, got " + channel.at(key).dump());
					}
				}
				if (channel.contains(RemapClamp) && !channel.at(RemapClamp).is_boolean())
				{
					report.addError(channelWhere + "." + RemapClamp, "must be true or false, got " + channel.at(RemapClamp).dump());
				}
				if (channel.contains(RemapCurve))
				{
					const nlohmann::json& curve = channel.at(RemapCurve);
					const bool isShapeOk = curve.is_array() && std::all_of(curve.begin(), curve.end(), [](const nlohmann::json& point)
						{
							return point.is_array() && point.size() == 2 && point[0].is_number() && point[1].is_number();
						});
					if (!isShapeOk)
					{
						report.addError(channelWhere + "." + RemapCurve, "must be a list of [position, value] pairs, got " + curve.dump());
					}
				}
			}
		}
	}

	void checkTemplateKeys(const nlohmann::json& templateJson, ValidationReport& report)
	{
		using namespace TemplateKey;

		checkKeySet(templateJson, KeySection::Template, "template", report);
		if (!templateJson.is_object())
		{
			return;
		}

		checkCollisionKeys(templateJson, report);
		if (templateJson.contains(PoseSolvers))
		{
			checkPoseSolverList(templateJson.at(PoseSolvers), report);
		}
		checkRemapKeys(templateJson, report);

		if (templateJson.contains(RigModules))
		{
			const nlohmann::json& modules = templateJson.at(RigModules);
			if (!modules.is_array())
			{
				report.addError(RigModules, "must be a JSON array");
			}
			else
			{
				for (std::size_t i = 0; i < modules.size(); ++i)
				{
					const nlohmann::json& module = modules[i];
					const std::string name = module.is_object() ? module.value(Name, std::string()) : std::string();
					checkKeySet(module, KeySection::Module, modulePath(i, name), report);
				}
			}
		}

		if (templateJson.contains(Constraints))
		{
			const nlohmann::json& constraints = templateJson.at(Constraints);
			if (!constraints.is_array())
			{
				report.addError(Constraints, "must be a JSON array");
				return;
			}

			for (std::size_t c = 0; c < constraints.size(); ++c)
			{
				const nlohmann::json& constraint = constraints[c];
				const std::string name = constraint.is_object() ? constraint.value(Name, std::string()) : std::string();
				const std::string where = constraintPath(c, name);
				checkKeySet(constraint, KeySection::Constraint, where, report);
				if (constraint.is_object() && constraint.contains(ConstraintTarget) == constraint.contains(ConstraintTargetControl))
				{
					report.addError(where, std::string("needs one of '") + ConstraintTarget + "' (a child plug) or '" + ConstraintTargetControl
						+ "' (a control with no child plug, as [side, usage])");
				}

				if (!constraint.is_object() || !constraint.contains(ConstraintDrivers))
				{
					continue;
				}

				const nlohmann::json& drivers = constraint.at(ConstraintDrivers);
				if (!drivers.is_array())
				{
					report.addError(where + "." + ConstraintDrivers, "must be a JSON array");
					continue;
				}

				for (std::size_t d = 0; d < drivers.size(); ++d)
				{
					checkKeySet(drivers[d], KeySection::ConstraintDriver, where + "." + ConstraintDrivers + "[" + std::to_string(d) + "]", report);
				}
			}
		}
	}

	void validateHeader(const RigRootData& rigData, ValidationReport& report)
	{
		if (rigData.rigTemplateName.empty())
		{
			report.addError(TemplateKey::RigTemplateName, "is empty");
		}
		if (!AssetId::isValidName(rigData.rigName))
		{
			// The rig name becomes a folder in the asset. A default from rigTemplateName is already snake_case.
			report.addError(TemplateKey::RigName, "'" + rigData.rigName + "' must be lowercase letters, digits and '_'");
		}

		if (rigData.rigVersion < 1)
		{
			report.addError(TemplateKey::RigVersion, "must be 1 or more, got " + std::to_string(rigData.rigVersion));
		}
	}

	void validateModuleNames(const std::vector<RigModuleData>& modules, ValidationReport& report)
	{
		std::map<std::string, std::size_t> firstIndex;

		for (std::size_t i = 0; i < modules.size(); ++i)
		{
			const std::string& name = modules[i].name;
			const std::string where = modulePath(i, modules[i]);

			if (!isConventionName(name, NamingConvention::Kind::Module))
			{
				report.addError(where, "name must be " + std::string(NamingConvention::Form) + " ending in " + NamingConvention::kindToken(NamingConvention::Kind::Module));
				continue;
			}

			// The side letter and the side field say the same thing: the mirror swaps both, and the controls take the side.
			NamingConvention::Name parsedName;
			NamingConvention::parse(name, parsedName);
			if (parsedName.side != modules[i].side)
			{
				report.addError(where, "name has side " + NamingConvention::sideToken(parsedName.side) + ", but the module's side is '" + modules[i].side + "'");
				continue;
			}

			if (name == RigNaming::LayoutModule)
			{
				report.addError(where, std::string("'") + RigNaming::LayoutModule + "' is reserved for the implicit layout module");
				continue;
			}

			auto [it, inserted] = firstIndex.emplace(name, i);
			if (!inserted)
			{
				report.addError(where, "name is already used by " + modulePath(it->second, modules[it->second]));
			}
		}
	}

	void validateModuleFields(const RigModuleData& module, const std::string& where, ValidationReport& report)
	{
		// Strict on purpose: getSideFromString and getShapeTypeFromString fall back silently, which hides typos.
		if (!isValidSideName(module.side))
		{
			report.addError(where + "." + TemplateKey::Side, "'" + module.side + "' is not one of "
				+ SideNames::Center + ", " + SideNames::Left + ", " + SideNames::Right);
		}

		if (!isOneOf(module.shapeType, RigControlNodeAttr::ShapeTypes::All))
		{
			report.addError(where + "." + TemplateKey::ShapeType, "'" + module.shapeType + "' is not one of " + namesOrNone(RigControlNodeAttr::ShapeTypes::All));
		}
	}

	void validateConnections(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report,
		const std::vector<CollisionDependency>& collisionDependencies)
	{
		std::set<std::string> declaredModules;
		for (const RigModuleData& module : rigData.rigModules)
		{
			declaredModules.insert(module.name);
		}

		ModuleGraph graph;      // matrix edges: what a module's evaluation depends on
		ModuleGraph dagGraph;   // DAG parent edges: Maya refuses a DAG loop at the reparent, so the template says so first

		for (std::size_t i = 0; i < rigData.rigModules.size(); ++i)
		{
			const RigModuleData& module = rigData.rigModules[i];
			auto it = interfaces.find(module.name);
			if (it == interfaces.end())
			{
				continue;   // failed planning, already reported
			}
			validateParentStructure(module, modulePath(i, module), it->second, declaredModules, interfaces, graph, dagGraph, report);
			validateMatrixParentStructure(module, modulePath(i, module), it->second, declaredModules, interfaces, graph, report);
		}

		validateConstraints(rigData.rigConstraints, declaredModules, interfaces, graph, report);
		validateCollisions(rigData.rigCollisions, rigData.rigConstraints, declaredModules, interfaces, report);
		validatePoseSolvers(rigData, declaredModules, interfaces, graph, report);
		validateRemaps(rigData.rigRemaps, rigData.rigConstraints, rigData.rigCollisions, declaredModules, report);

		// The module that drives the capsule's joint is upstream of the collided module. The edge leaves by no socket
		// in particular, so no plug is blind to it.
		for (const CollisionDependency& dependency : collisionDependencies)
		{
			std::string targetModule;
			std::string targetPlug;
			if (!StringUtils::splitIdentifier(dependency.target, targetModule, targetPlug) || interfaces.find(targetModule) == interfaces.end())
			{
				continue;   // reported by validateCollisions
			}
			graph[dependency.driverModule].push_back({ targetModule, std::string(), targetPlug });
		}

		CycleFinder(graph, interfaces, report, "parentStructure, matrixParentStructure and constraint drivers").run();
		CycleFinder(dagGraph, interfaces, report, "DAG parents (parentStructure)").run();
	}

	bool isParentSocketId(const std::string& identifier)
	{
		return StringUtils::startsWith(identifier, ParentRigId::Prefix);
	}

	std::string stripParentPrefix(const std::string& identifier)
	{
		return isParentSocketId(identifier) ? identifier.substr(std::string(ParentRigId::Prefix).size()) : identifier;
	}

	bool isDrivenByParent(const RigConstraintData& constraint)
	{
		return !constraint.drivers.empty() && std::all_of(constraint.drivers.begin(), constraint.drivers.end(),
			[](const RigConstraintDriverData& driver)
			{
				return isParentSocketId(driver.driver);
			});
	}

	std::vector<std::string> parentSocketIds(const RigRootData& rigData)
	{
		std::set<std::string> ids;
		for (const RigModuleData& module : rigData.rigModules)
		{
			for (const auto* pStructure : { &module.parentStructure, &module.matrixParentStructure })
			{
				for (const auto& [plugName, socketIdentifier] : *pStructure)
				{
					if (isParentSocketId(socketIdentifier))
					{
						ids.insert(stripParentPrefix(socketIdentifier));
					}
				}
			}
		}
		for (const RigConstraintData& constraint : rigData.rigConstraints)
		{
			for (const RigConstraintDriverData& driver : constraint.drivers)
			{
				if (isParentSocketId(driver.driver))
				{
					ids.insert(stripParentPrefix(driver.driver));
				}
			}
		}
		return std::vector<std::string>(ids.begin(), ids.end());
	}

	void validateBlendDrivers(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report)
	{
		for (std::size_t i = 0; i < rigData.rigModules.size(); ++i)
		{
			const RigModuleData& module = rigData.rigModules[i];
			const auto follower = interfaces.find(module.name);
			if (follower == interfaces.end() || follower->second.blendDriver.empty())
			{
				continue;
			}
			const std::string& driverName = follower->second.blendDriver;
			const std::string where = modulePath(i, module) + "." + TemplateKey::ModuleArgs + "." + RigAttr::IkFkDriver;

			const bool isInTemplate = std::any_of(rigData.rigModules.begin(), rigData.rigModules.end(), [&driverName](const RigModuleData& other)
			{
				return other.name == driverName;
			});
			if (!isInTemplate)
			{
				report.addError(where, "'" + driverName + "' is not a module in the template");
				continue;
			}
			const auto driver = interfaces.find(driverName);
			if (driver == interfaces.end())
			{
				continue;   // failed planning, already reported
			}
			if (driver->second.blendSource.empty())
			{
				report.addError(where, "'" + driverName + "' has no ik/fk blend to follow: it must be a TwoBoneIk");
				continue;
			}

			// The follower stands on the driver: each of its child plugs must hang from one of the driver's sockets (a plug with no
			// parentStructure entry takes layout_00_M_MOD.end, which is not).
			for (const ModulePlugInfo& plug : follower->second.childPlugs)
			{
				const std::string* pEntry = module.matrixParentOf(plug.name);
				const std::string parentId = pEntry != nullptr ? *pEntry : std::string(RigNaming::LayoutModule) + ".end";
				const std::string parentModule = isParentSocketId(parentId) ? parentId : parentId.substr(0, parentId.find('.'));
				if (parentModule != driverName)
				{
					report.addError(where, "the child plug '" + plug.name + "' hangs from '" + parentId + "', and the foot follows the blend of the module it hangs from, "
						+ "so it must hang from a socket of '" + driverName + "'");
				}
			}

			// The driver must read the follower's output, or nothing the animator does on the follower reaches the joints.
			const std::string& driverPlug = follower->second.driverPlug;
			if (driverPlug.empty())
			{
				continue;
			}
			const std::string expectedParent = module.name + "." + follower->second.driverPlugSocket;
			if (driver->second.findChildPlug(driverPlug) == nullptr)
			{
				report.addError(where, "'" + driverName + "' has no child plug '" + driverPlug + "' to take '" + expectedParent
					+ "', so the foot could not move its ankle: it must be a TwoBoneIk");
				continue;
			}
			const auto driverModule = std::find_if(rigData.rigModules.begin(), rigData.rigModules.end(), [&driverName](const RigModuleData& other)
			{
				return other.name == driverName;
			});
			const std::string* pEntry = driverModule->matrixParentOf(driverPlug);
			if (pEntry == nullptr || *pEntry != expectedParent)
			{
				const std::string has = pEntry == nullptr ? "has no '" + driverPlug + "' entry" : "takes '" + *pEntry + "'";
				report.addError(where, "'" + driverName + "' " + has + " in its parentStructure, so the foot's channels would not move the ankle. Add \""
					+ driverPlug + "\": \"" + expectedParent + "\" to the parentStructure of '" + driverName + "'");
			}
		}
	}

	void validateControlMarkup(const RigRootData& rigData, const ModuleInterfaceMap& interfaces, ValidationReport& report)
	{
		// (side, usage) -> where the first control with it came from. The layout goes first, as it is built first.
		std::map<std::pair<std::string, std::string>, std::string> owners;
		auto checkModule = [&](const std::string& moduleName, const std::string& where)
		{
			auto it = interfaces.find(moduleName);
			if (it == interfaces.end())
			{
				return;   // failed planning, already reported
			}
			for (const ControlMarkup& markup : it->second.controls)
			{
				auto [owner, isNew] = owners.emplace(std::make_pair(markup.side, markup.usage), where);
				if (!isNew)
				{
					report.addError(where, "a control with side " + markup.side + ", usage " + markup.usage
						+ " already exists in " + owner->second + ". Control (side, usage) pairs must be unique in a rig");
				}
			}
		};

		checkModule(RigNaming::LayoutModule, RigNaming::LayoutModule);
		for (std::size_t i = 0; i < rigData.rigModules.size(); ++i)
		{
			const RigModuleData& module = rigData.rigModules[i];
			checkModule(module.name, modulePath(i, module));
		}
	}
}
