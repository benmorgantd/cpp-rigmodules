#include "RigJsonStructs.h"
#include "FormatUpdate.h"
#include "RigTemplateValidation.h"
#include "StringUtils.h"

#include <fstream>
#include <sstream>

// -----------------------------------------------------------------------------
// Custom Deserializer for RigModuleData
// -----------------------------------------------------------------------------
void from_json(const nlohmann::json& jsonData, RigModuleData& module)
{
    // 1. Parse required common metadata
    jsonData.at(TemplateKey::ModuleType).get_to(module.moduleType);
    jsonData.at(TemplateKey::Name).get_to(module.name);

    // 2. Parse optional common metadata with safe defaults
    module.shapeType = jsonData.value(TemplateKey::ShapeType, "Box");
    module.side = jsonData.value(TemplateKey::Side, SideNames::Center);
    module.moduleVersion = jsonData.value(TemplateKey::ModuleVersion, 1);
    module.parentStructure = jsonData.value(TemplateKey::ParentStructure, std::unordered_map<std::string, std::string>());
    module.matrixParentStructure = jsonData.value(TemplateKey::MatrixParentStructure, std::unordered_map<std::string, std::string>());
    module.moduleArgs = jsonData.value(TemplateKey::ModuleArgs, nlohmann::json::object());
    module.mirror = jsonData.value(TemplateKey::Mirror, false);
}

const UpdateTable& templateUpdateTable()
{
    // Add a step here, and nowhere else, when a template key changes shape or meaning.
    static const UpdateTable table;
    return table;
}

// -----------------------------------------------------------------------------
// High-Level File Loading Function
// -----------------------------------------------------------------------------
bool loadRigTemplate(const std::string& filePath, RigRootData& rigData, ValidationReport& report)
{
    std::ifstream file(filePath);
    if (!file.is_open())
    {
        report.addError(filePath, "failed to open rig template");
        return false;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    return parseRigTemplate(buffer.str(), filePath, rigData, report);
}

bool parseRigTemplate(const std::string& text, const std::string& filePath, RigRootData& rigData, ValidationReport& report)
{
    nlohmann::json jsonData;
    try
    {
        jsonData = nlohmann::json::parse(text);
    }
    catch (const std::exception& e)
    {
        report.addError(filePath, std::string("invalid JSON: ") + e.what());
        return false;
    }

    // Bring an older template forward first, so everything below reads only the current shape.
    // A template without the key is version 1.
    int formatVersion = 1;
    if (jsonData.is_object() && jsonData.contains(TemplateKey::FormatVersion))
    {
        const nlohmann::json& versionValue = jsonData.at(TemplateKey::FormatVersion);
        if (!versionValue.is_number_integer())
        {
            report.addError(TemplateKey::FormatVersion, "must be an integer");
            return false;
        }
        formatVersion = versionValue.get<int>();
    }
    if (!FormatUpdate::runUpdates(templateUpdateTable(), formatVersion, jsonData, TemplateKey::FormatVersion, report))
    {
        return false;
    }

    // Key checks next: they name the module or constraint, where nlohmann's own errors do not.
    RigTemplateValidation::checkTemplateKeys(jsonData, report);
    if (report.hasErrors())
    {
        return false;
    }

    try
    {
        rigData = jsonData.get<RigRootData>();
        // The rig name is a folder name, so the default turns the free-form template name into one.
        rigData.rigName = jsonData.value(TemplateKey::RigName, StringUtils::toSnakeCase(rigData.rigTemplateName));

        if (jsonData.contains(TemplateKey::Constraints))
        {
            rigData.rigConstraints = jsonData.at(TemplateKey::Constraints).get<std::vector<RigConstraintData>>();
        }
        if (jsonData.contains(TemplateKey::Collisions))
        {
            rigData.rigCollisions = jsonData.at(TemplateKey::Collisions).get<std::vector<RigCollisionData>>();
        }
        if (jsonData.contains(TemplateKey::PoseSolvers))
        {
            rigData.rigPoseSolvers = jsonData.at(TemplateKey::PoseSolvers).get<std::vector<RigPoseSolverData>>();
        }
        if (jsonData.contains(TemplateKey::Remaps))
        {
            rigData.rigRemaps = jsonData.at(TemplateKey::Remaps).get<std::vector<RigRemapData>>();
        }
    }
    catch (const std::exception& e)
    {
        // Keys are present by now, so this is a wrong value type.
        report.addError(filePath, std::string("JSON value has the wrong type: ") + e.what());
        return false;
    }

    return true;
}
