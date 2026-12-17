#include "maya/commands/TemplateSchemaCmds.h"
#include "core/JsonUtils.h"
#include "core/ModuleArgSchema.h"
#include "core/TemplateSchema.h"
#include "maya/ModuleRegistry.h"
#include "maya/shared/TemplateCheck.h"
#include "maya/shared/Utilities.h"

#include <nlohmann/json.hpp>

#include <maya/MArgDatabase.h>
#include <maya/MGlobal.h>

namespace
{
	constexpr const char* kModuleTypeFlag{ "-moduleType" };
	constexpr const char* kModuleArgsFlag{ "-moduleArgs" };
	constexpr const char* kTemplateFlag{ "-template" };
}

const char* GetRigTemplateSchemaCmd::aCommandString = "getRigTemplateSchema";

void* GetRigTemplateSchemaCmd::creator()
{
	return new GetRigTemplateSchemaCmd();
}

bool GetRigTemplateSchemaCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigTemplateSchemaCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-mt", kModuleTypeFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-ma", kModuleArgsFlag, MSyntax::kString));
	return syntax;
}

MStatus GetRigTemplateSchemaCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	if (!argData.isFlagSet(kModuleTypeFlag))
	{
		if (argData.isFlagSet(kModuleArgsFlag))
		{
			MGlobal::displayError(MString(aCommandString) + ": " + kModuleArgsFlag + " needs " + kModuleTypeFlag + ".");
			return MStatus::kFailure;
		}
		nlohmann::json schema = TemplateSchema::build();
		// The registry knows each module's current version, which core does not: a template older than it is brought forward on read.
		for (auto& [moduleType, entry] : schema["modules"].items())
		{
			const ModuleDescriptor* pDescriptor = ModuleRegistry::find(moduleType);
			entry["moduleVersion"] = pDescriptor != nullptr ? pDescriptor->argUpdates.currentVersion() : 1;
		}
		setResult(MString(JsonUtils::writeJsonString(schema).c_str()));
		return MStatus::kSuccess;
	}

	std::string moduleType;
	status = CommandUtils::readStringFlag(argData, kModuleTypeFlag, aCommandString, moduleType);
	if (!status)
	{
		return status;
	}
	if (ModuleArgSchema::find(moduleType) == nullptr)
	{
		MGlobal::displayError(MString(aCommandString) + ": '" + moduleType.c_str() + "' is not a module type templates can build (has: "
			+ ModuleRegistry::buildableTypes().c_str() + ").");
		return MStatus::kFailure;
	}

	nlohmann::json moduleArgs = nlohmann::json::object();
	if (argData.isFlagSet(kModuleArgsFlag))
	{
		std::string argsText;
		status = CommandUtils::readStringFlag(argData, kModuleArgsFlag, aCommandString, argsText);
		if (!status)
		{
			return status;
		}
		moduleArgs = nlohmann::json::parse(argsText, nullptr, false);
		if (!moduleArgs.is_object())
		{
			MGlobal::displayError(MString(aCommandString) + ": " + kModuleArgsFlag + " must be the text of a JSON object.");
			return MStatus::kFailure;
		}
	}

	nlohmann::json result = ModuleArgSchema::controlsToJson(moduleType, moduleArgs);
	result["ports"] = ModuleArgSchema::portsToJson(moduleType, moduleArgs);
	setResult(MString(JsonUtils::writeJsonString(result).c_str()));
	return MStatus::kSuccess;
}

const char* ValidateRigTemplateCmd::aCommandString = "validateRigTemplate";

void* ValidateRigTemplateCmd::creator()
{
	return new ValidateRigTemplateCmd();
}

bool ValidateRigTemplateCmd::isUndoable() const
{
	return false;
}

MSyntax ValidateRigTemplateCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-tp", kTemplateFlag, MSyntax::kString));
	return syntax;
}

MStatus ValidateRigTemplateCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	std::string templateText;
	status = CommandUtils::readStringFlag(argData, kTemplateFlag, aCommandString, templateText);
	if (!status)
	{
		return status;
	}

	// A template that does not parse is an answer (one error), so an editor can show it as it shows any other.
	ValidationReport report;
	TemplateCheck::validateText(templateText, report);
	setResult(MString(JsonUtils::writeJsonString(TemplateSchema::reportToJson(report)).c_str()));
	return MStatus::kSuccess;
}
