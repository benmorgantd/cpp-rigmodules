#include "TemplateSchema.h"
#include "Constants.h"
#include "CurveEval.h"
#include "ModuleArgSchema.h"
#include "NamingConvention.h"

#include <array>
#include <string>

namespace TemplateSchema
{
	namespace
	{
		template <typename TNames>
		nlohmann::json namesToJson(const TNames& names)
		{
			nlohmann::json list = nlohmann::json::array();
			for (const char* name : names)
			{
				list.push_back(name);
			}
			return list;
		}

		nlohmann::json entriesToJson(const std::vector<std::string>& entries)
		{
			nlohmann::json list = nlohmann::json::array();
			for (const std::string& entry : entries)
			{
				const std::size_t split = entry.find(": ");
				list.push_back({ { "where", split == std::string::npos ? std::string() : entry.substr(0, split) },
					{ "message", split == std::string::npos ? entry : entry.substr(split + 2) } });
			}
			return list;
		}
	}

	nlohmann::json build()
	{
		nlohmann::json schema = nlohmann::json::object();
		schema["schemaVersion"] = Version;
		schema["modules"] = ModuleArgSchema::toJson();

		nlohmann::json keySets = nlohmann::json::object();
		for (const RigTemplateValidation::KeySet& set : RigTemplateValidation::keySets())
		{
			keySets[set.section] = { { "required", namesToJson(set.required) }, { "optional", namesToJson(set.optional) } };
		}
		schema["keySets"] = keySets;

		schema["controlShapes"] = namesToJson(RigControlNodeAttr::ShapeTypes::All);
		schema["constraintTypes"] = namesToJson(ConstraintTypes::All);
		schema["collisionTypes"] = namesToJson(std::array<const char*, 1>{ CollisionTypes::PushOut });
		schema["poseSolver"] = { { "modes", namesToJson(PoseSolverModes::All) }, { "kernels", namesToJson(PoseSolverKernels::All) },
			{ "metrics", namesToJson(PoseSolverMetrics::All) } };

		nlohmann::json interps = nlohmann::json::array();
		for (const CurveEval::Interp interp : { CurveEval::Interp::Linear, CurveEval::Interp::Step, CurveEval::Interp::Smooth, CurveEval::Interp::Spline })
		{
			interps.push_back(CurveEval::interpName(interp));
		}
		schema["remapInterps"] = interps;

		schema["sides"] = namesToJson(SideNames::All);
		schema["naming"] = { { "form", NamingConvention::Form }, { "pattern", NamingConvention::namePattern() },
			{ "remapChannelPattern", RigTemplateValidation::remapChannelNamePattern() } };
		schema["layoutModule"] = RigNaming::LayoutModule;
		schema["parentPrefix"] = ParentRigId::Prefix;
		return schema;
	}

	nlohmann::json reportToJson(const ValidationReport& report)
	{
		return { { "errors", entriesToJson(report.errors) }, { "warnings", entriesToJson(report.warnings) } };
	}
}
