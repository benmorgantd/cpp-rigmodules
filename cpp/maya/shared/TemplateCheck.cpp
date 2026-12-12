#include "maya/shared/TemplateCheck.h"
#include "core/Constants.h"
#include "core/FormatUpdate.h"
#include "core/ModuleArgSchema.h"
#include "core/RigJsonStructs.h"
#include "core/TemplateMirror.h"
#include "maya/ModuleRegistry.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>

namespace
{
	// What the schema says one module has, for the parentStructure check.
	struct DeclaredPorts
	{
		std::set<std::string> plugs;
		std::set<std::string> sockets;
		bool socketsComplete = true;
	};

	std::string joined(const std::set<std::string>& names)
	{
		std::string text;
		for (const std::string& name : names)
		{
			text += text.empty() ? name : ", " + name;
		}
		return text.empty() ? "none" : text;
	}

	// One parentStructure or matrixParentStructure map. A "parent:" id names a socket of another rig, which only the build can see.
	void checkConnections(
		const std::unordered_map<std::string, std::string>& structure,
		const char* key,
		const std::string& where,
		const DeclaredPorts& ports,
		const std::map<std::string, DeclaredPorts>& declared,
		ValidationReport& report)
	{
		for (const auto& [plug, target] : structure)
		{
			const std::string entryPath = where + "." + key + "." + plug;
			if (ports.plugs.count(plug) == 0)
			{
				report.addError(entryPath, "this module has no child plug '" + plug + "' (has: " + joined(ports.plugs) + ")");
			}
			if (target.rfind(ParentRigId::Prefix, 0) == 0)
			{
				continue;
			}
			const std::size_t dot = target.find('.');
			if (dot == std::string::npos || dot == 0 || dot + 1 == target.size())
			{
				report.addError(entryPath, "'" + target + "' must be 'module.socket'");
				continue;
			}
			const std::string parentModule = target.substr(0, dot);
			const std::string socket = target.substr(dot + 1);
			if (parentModule == RigNaming::LayoutModule)
			{
				continue;
			}
			const auto found = declared.find(parentModule);
			if (found == declared.end())
			{
				report.addError(entryPath, "no module '" + parentModule + "' in this template");
			}
			else if (found->second.socketsComplete && found->second.sockets.count(socket) == 0)
			{
				report.addError(entryPath, "no socket '" + socket + "' on '" + parentModule + "' (has: " + joined(found->second.sockets) + ")");
			}
		}
	}
}

void TemplateCheck::validateText(const std::string& text, ValidationReport& report)
{
	RigRootData rigData;
	if (!parseRigTemplate(text, "template", rigData, report))
	{
		return;
	}

	// Mirrors first, so every check below sees them as ordinary entries.
	TemplateMirror::expandMirrors(rigData, report);
	RigTemplateValidation::validateHeader(rigData, report);
	RigTemplateValidation::validateModuleNames(rigData.rigModules, report);

	// Each module's own fields and arguments. A module that fails them has no declared ports, so references to it are not reported twice.
	std::map<std::string, DeclaredPorts> declared;
	for (std::size_t i = 0; i < rigData.rigModules.size(); ++i)
	{
		const RigModuleData& module = rigData.rigModules[i];
		const std::string where = RigTemplateValidation::modulePath(i, module);

		const ModuleDescriptor* pDescriptor = ModuleRegistry::find(module.moduleType);
		const ModuleArgSchema::ModuleSchema* pSchema = ModuleArgSchema::find(module.moduleType);
		if (pDescriptor == nullptr || !pDescriptor->plan || pSchema == nullptr)
		{
			report.addError(where + "." + TemplateKey::ModuleType, RigTemplateValidation::unknownModuleTypeMessage(module.moduleType, ModuleRegistry::buildableTypes()));
			continue;
		}

		RigTemplateValidation::validateModuleFields(module, where, report);
		nlohmann::json moduleArgs = module.moduleArgs;
		if (!FormatUpdate::runUpdates(pDescriptor->argUpdates, module.moduleVersion, moduleArgs, where + "." + TemplateKey::ModuleVersion, report))
		{
			continue;
		}
		if (!ModuleArgSchema::check(moduleArgs, *pSchema, where + "." + TemplateKey::ModuleArgs, report))
		{
			continue;
		}

		DeclaredPorts& ports = declared[module.name];
		ports.socketsComplete = pSchema->portsComplete;
		for (const ModuleArgSchema::Port& port : ModuleArgSchema::portsFor(module.moduleType, moduleArgs))
		{
			(port.side == ModuleArgSchema::PortSide::Plug ? ports.plugs : ports.sockets).insert(port.name);
		}
	}

	for (std::size_t i = 0; i < rigData.rigModules.size(); ++i)
	{
		const RigModuleData& module = rigData.rigModules[i];
		const auto found = declared.find(module.name);
		if (found == declared.end())
		{
			continue;
		}
		const std::string where = RigTemplateValidation::modulePath(i, module);
		checkConnections(module.parentStructure, TemplateKey::ParentStructure, where, found->second, declared, report);
		checkConnections(module.matrixParentStructure, TemplateKey::MatrixParentStructure, where, found->second, declared, report);
	}
}
