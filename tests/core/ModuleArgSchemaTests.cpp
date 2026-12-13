// core/ModuleArgSchema: the ports a module has follow its arguments (design D100), and the schema is served as JSON.

#include "CoreTests.h"

#include "core/ModuleArgSchema.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace
{
	std::vector<std::string> namesOf(const std::vector<ModuleArgSchema::Port>& ports, ModuleArgSchema::PortSide side)
	{
		std::vector<std::string> names;
		for (const ModuleArgSchema::Port& port : ports)
		{
			if (port.side == side)
			{
				names.push_back(port.name);
			}
		}
		return names;
	}

	bool has(const std::vector<std::string>& names, const std::string& name)
	{
		return std::find(names.begin(), names.end(), name) != names.end();
	}

	nlohmann::json joints(int count)
	{
		nlohmann::json list = nlohmann::json::array();
		for (int n = 0; n < count; ++n)
		{
			list.push_back(nlohmann::json::array({ "Left", "joint" + std::to_string(n) }));   // a braced pair would read as an object
		}
		return list;
	}
}

CORE_TEST(anFkChainHasOneIndexSocketPerJoint)
{
	const auto ports = ModuleArgSchema::portsFor("FkChain", { { "joints", joints(4) } });
	const std::vector<std::string> sockets = namesOf(ports, ModuleArgSchema::PortSide::Socket);
	CHECK(has(sockets, "start"));
	CHECK(has(sockets, "end"));
	for (int n = 0; n < 4; ++n)
	{
		CHECK(has(sockets, "index_" + std::to_string(n)));
	}
	CHECK(!has(sockets, "index_4"));
	CHECK(namesOf(ports, ModuleArgSchema::PortSide::Plug) == std::vector<std::string>{ "start" });
}

CORE_TEST(aSingleJointHasAControlPerLeadPlusItsOwn)
{
	const auto ports = ModuleArgSchema::portsFor("SingleJoint", { { "joint", nlohmann::json::array({ "Left", "hand" }) }, { "leadControls", nlohmann::json::array({ "a", "b" }) } });
	const std::vector<std::string> sockets = namesOf(ports, ModuleArgSchema::PortSide::Socket);
	CHECK(has(sockets, "index_2"));
	CHECK(!has(sockets, "index_3"));
}

CORE_TEST(aRibbonsPlugsFollowItsForm)
{
	const nlohmann::json bind = joints(4);
	const auto plain = namesOf(ModuleArgSchema::portsFor("Ribbon", { { "joints", bind } }), ModuleArgSchema::PortSide::Plug);
	CHECK(plain == (std::vector<std::string>{ "start", "end" }));

	const auto fk = namesOf(ModuleArgSchema::portsFor("Ribbon", { { "joints", bind }, { "fkStyle", true } }), ModuleArgSchema::PortSide::Plug);
	CHECK(has(fk, "start"));
	CHECK(has(fk, "endFollow"));
	CHECK(!has(fk, "end"));

	const auto anchored = namesOf(ModuleArgSchema::portsFor("Ribbon", { { "joints", joints(6) }, { "anchorJoints", joints(3) } }), ModuleArgSchema::PortSide::Plug);
	CHECK(anchored == (std::vector<std::string>{ "start", "mid", "end", "settings" }));
}

CORE_TEST(aRibbonsNumberedSocketsFollowItsJointsAndControlCount)
{
	const auto ports = ModuleArgSchema::portsFor("Ribbon", { { "joints", joints(5) }, { "controlCount", 4 } });
	const std::vector<std::string> sockets = namesOf(ports, ModuleArgSchema::PortSide::Socket);
	CHECK(has(sockets, "bind_4"));
	CHECK(!has(sockets, "bind_5"));
	CHECK(has(sockets, "index_3"));
	CHECK(!has(sockets, "index_4"));
}

CORE_TEST(aPlugWithNoControlIsMatrixOnly)
{
	for (const ModuleArgSchema::Port& port : ModuleArgSchema::portsFor("TwoBoneIk", nlohmann::json::object()))
	{
		CHECK((port.name == "ikTarget") == (port.matrixOnly && port.side == ModuleArgSchema::PortSide::Plug));
	}
}

CORE_TEST(anUnknownModuleHasNoPorts)
{
	CHECK(ModuleArgSchema::portsFor("Nope", nlohmann::json::object()).empty());
	CHECK(ModuleArgSchema::find("Nope") == nullptr);
}

CORE_TEST(thePortsJsonCarriesNameSideRoleAndTag)
{
	const nlohmann::json list = ModuleArgSchema::portsToJson("Aim", nlohmann::json::object());
	CHECK(list.is_array() && !list.empty());
	for (const nlohmann::json& port : list)
	{
		CHECK(port.contains("name") && port.contains("side") && port.contains("role") && port.contains("tag") && port.contains("matrixOnly"));
		CHECK(port["side"] == "plug" || port["side"] == "socket");
	}
}

CORE_TEST(theSchemaJsonListsEveryModuleWithItsArgs)
{
	const nlohmann::json schema = ModuleArgSchema::toJson();
	for (const char* type : { "FkChain", "FkHierarchy", "SingleJoint", "Aim", "TwoBoneIk", "Ribbon", "ReverseFoot" })
	{
		CHECK(schema.contains(type));
		CHECK(schema[type]["args"].is_array() && !schema[type]["args"].empty());
		CHECK(schema[type].contains("portsComplete"));
	}
}
