#include "PoseSet.h"
#include "Hash64.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <set>

namespace
{
	using FixupBlend::Trs;
	using nlohmann::json;
	using VectorMath::Vec3;

	constexpr int kFormatVersion{ 1 };
	constexpr std::size_t kMinParents{ 2 };
	constexpr std::size_t kMaxParents{ 4 };

	namespace Key
	{
		constexpr const char* Version{ "version" };
		constexpr const char* IdHash{ "idHash" };
		constexpr const char* TargetHash{ "targetHash" };
		constexpr const char* DriverHash{ "driverHash" };
		constexpr const char* Poses{ "poses" };
		constexpr const char* Name{ "name" };
		constexpr const char* Drivers{ "drivers" };
		constexpr const char* Combo{ "combo" };
		constexpr const char* ControlPose{ "controlPose" };
		constexpr const char* Fixups{ "fixups" };
		constexpr const char* Translate{ "translate" };
		constexpr const char* Rotate{ "rotate" };
		constexpr const char* Scale{ "scale" };
	}

	bool fail(std::string& outError, const std::string& message)
	{
		outError = message;
		return false;
	}

	// Reads an optional hash key into outHash: 16 lowercase hex digits, or an error that names the key.
	bool readHashKey(const json& root, const char* key, std::string& outHash, std::string& outError)
	{
		if (!root.contains(key))
		{
			return true;
		}
		std::uint64_t parsed{ 0 };
		if (!root.at(key).is_string() || !Hash64::parse(root.at(key).get<std::string>(), parsed))
		{
			return fail(outError, std::string("'") + key + "' must be 16 lowercase hex digits");
		}
		outHash = root.at(key).get<std::string>();
		return true;
	}

	bool isFinite(const Vec3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	bool isIdChar(char c)
	{
		return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
	}

	// "module.name": two non-empty names of letters, digits and underscores around one dot.
	bool isValidId(const std::string& id)
	{
		const std::size_t dot = id.find('.');
		if (dot == std::string::npos || dot == 0 || dot + 1 == id.size() || id.find('.', dot + 1) != std::string::npos)
		{
			return false;
		}
		for (const char c : id)
		{
			if (c != '.' && !isIdChar(c))
			{
				return false;
			}
		}
		return true;
	}

	std::string poseLabel(const Pose& pose)
	{
		return "pose '" + pose.name + "'";
	}

	// Parses with a callback that records the first repeated key, because nlohmann keeps the last value of a repeated key and
	// says nothing.
	bool parseText(const std::string& text, json& outRoot, std::string& outError)
	{
		std::vector<std::set<std::string>> keysByObject;
		std::string duplicate;
		const json::parser_callback_t callback = [&](int, json::parse_event_t event, json& parsed)
		{
			if (event == json::parse_event_t::object_start)
			{
				keysByObject.emplace_back();
			}
			else if (event == json::parse_event_t::object_end)
			{
				keysByObject.pop_back();
			}
			else if (event == json::parse_event_t::key && !keysByObject.back().insert(parsed.get<std::string>()).second && duplicate.empty())
			{
				duplicate = parsed.get<std::string>();
			}
			return true;
		};
		try
		{
			outRoot = json::parse(text, callback);
		}
		catch (const json::exception& e)
		{
			return fail(outError, std::string("not valid JSON: ") + e.what());
		}
		if (!duplicate.empty())
		{
			return fail(outError, "the key '" + duplicate + "' appears twice in one object");
		}
		return true;
	}

	bool checkKeys(const json& object, std::initializer_list<const char*> allowed, const std::string& where, std::string& outError)
	{
		for (const auto& item : object.items())
		{
			bool known{ false };
			for (const char* name : allowed)
			{
				known = known || item.key() == name;
			}
			if (!known)
			{
				return fail(outError, where + " has the unknown key '" + item.key() + "'");
			}
		}
		return true;
	}

	// True when every element of the array passes the type check, such as &json::is_number.
	bool allOf(const json& array, bool (json::*check)() const noexcept)
	{
		for (const json& element : array)
		{
			if (!(element.*check)())
			{
				return false;
			}
		}
		return true;
	}

	bool readVec3(const json& value, Vec3& outVec, const std::string& where, std::string& outError)
	{
		if (!value.is_array() || value.size() != 3 || !allOf(value, &json::is_number))
		{
			return fail(outError, where + " must be three numbers");
		}
		outVec = { value[0].get<double>(), value[1].get<double>(), value[2].get<double>() };
		return true;
	}

	bool readTrs(const json& value, Trs& outTrs, const std::string& where, std::string& outError)
	{
		if (!value.is_object())
		{
			return fail(outError, where + " must be an object with translate, rotate and scale");
		}
		if (!checkKeys(value, { Key::Translate, Key::Rotate, Key::Scale }, where, outError))
		{
			return false;
		}
		outTrs = Trs();
		return (!value.contains(Key::Translate) || readVec3(value.at(Key::Translate), outTrs.translate, where + " translate", outError))
			&& (!value.contains(Key::Rotate) || readVec3(value.at(Key::Rotate), outTrs.rotateDegrees, where + " rotate", outError))
			&& (!value.contains(Key::Scale) || readVec3(value.at(Key::Scale), outTrs.scale, where + " scale", outError));
	}

	json vec3ToJson(const Vec3& v)
	{
		return json::array({ v.x, v.y, v.z });
	}

	// Only the parts that differ from the identity, so a file stays short to read.
	json trsToJson(const Trs& trs)
	{
		json result = json::object();
		if (trs.translate.x != 0.0 || trs.translate.y != 0.0 || trs.translate.z != 0.0)
		{
			result[Key::Translate] = vec3ToJson(trs.translate);
		}
		if (trs.rotateDegrees.x != 0.0 || trs.rotateDegrees.y != 0.0 || trs.rotateDegrees.z != 0.0)
		{
			result[Key::Rotate] = vec3ToJson(trs.rotateDegrees);
		}
		if (trs.scale.x != 1.0 || trs.scale.y != 1.0 || trs.scale.z != 1.0)
		{
			result[Key::Scale] = vec3ToJson(trs.scale);
		}
		return result;
	}

	bool readPose(const json& value, std::size_t index, Pose& outPose, std::string& outError)
	{
		const std::string position = "poses[" + std::to_string(index) + "]";
		if (!value.is_object())
		{
			return fail(outError, position + " must be an object");
		}
		if (!value.contains(Key::Name) || !value.at(Key::Name).is_string())
		{
			return fail(outError, position + " needs a text 'name'");
		}
		outPose.name = value.at(Key::Name).get<std::string>();
		const std::string where = poseLabel(outPose);
		if (!checkKeys(value, { Key::Name, Key::Drivers, Key::Combo, Key::ControlPose, Key::Fixups }, where, outError))
		{
			return false;
		}
		if (value.contains(Key::Drivers) && value.contains(Key::Combo))
		{
			return fail(outError, where + " has both 'drivers' and 'combo'");
		}
		outPose.kind = value.contains(Key::Drivers) ? PoseKind::Base : (value.contains(Key::Combo) ? PoseKind::Combo : PoseKind::Undefined);

		if (outPose.kind == PoseKind::Base)
		{
			const json& drivers = value.at(Key::Drivers);
			if (!drivers.is_object())
			{
				return fail(outError, where + " 'drivers' must be an object");
			}
			for (const auto& item : drivers.items())
			{
				DriverValue driver;
				if (item.value().is_number())
				{
					driver.isFloat = true;
					driver.number = item.value().get<double>();
				}
				else if (!readTrs(item.value(), driver.motion, where + " driver '" + item.key() + "'", outError))
				{
					return false;
				}
				outPose.drivers[item.key()] = driver;
			}
		}
		if (outPose.kind == PoseKind::Combo)
		{
			const json& combo = value.at(Key::Combo);
			if (!combo.is_array() || !allOf(combo, &json::is_string))
			{
				return fail(outError, where + " 'combo' must be a list of pose names");
			}
			outPose.parents = combo.get<std::vector<std::string>>();
		}
		if (value.contains(Key::Fixups))
		{
			const json& fixups = value.at(Key::Fixups);
			if (!fixups.is_object())
			{
				return fail(outError, where + " 'fixups' must be an object");
			}
			for (const auto& item : fixups.items())
			{
				if (!readTrs(item.value(), outPose.fixups[item.key()], where + " fixup '" + item.key() + "'", outError))
				{
					return false;
				}
			}
		}
		if (value.contains(Key::ControlPose))
		{
			outPose.controlPose = value.at(Key::ControlPose);
			if (!outPose.controlPose.is_object())
			{
				return fail(outError, where + " 'controlPose' must be an object");
			}
		}
		return true;
	}

	Trs reflected(const Trs& trs)
	{
		Trs result = trs;
		result.translate.x = -trs.translate.x;
		// A reflection across X keeps a turn about X and reverses a turn about Y or Z, which for Rx * Ry * Rz is the same sign
		// change on the Euler angles.
		result.rotateDegrees.y = -trs.rotateDegrees.y;
		result.rotateDegrees.z = -trs.rotateDegrees.z;
		return result;
	}
}

FixupBlend::Trs Pose::fixupFor(const std::string& targetId) const
{
	const auto found = fixups.find(targetId);
	return found == fixups.end() ? Trs() : found->second;
}

int PoseSet::indexOf(const std::string& name) const
{
	for (std::size_t i = 0; i < poses.size(); ++i)
	{
		if (poses[i].name == name)
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

bool PoseSet::validate(std::string& outError) const
{
	std::set<std::string> names;
	std::set<std::set<std::string>> parentSets;
	for (const Pose& pose : poses)
	{
		const std::string where = poseLabel(pose);
		if (pose.name.empty())
		{
			return fail(outError, "a pose has no name");
		}
		if (!names.insert(pose.name).second)
		{
			return fail(outError, "the pose name '" + pose.name + "' is used twice");
		}
		for (const auto& [id, driver] : pose.drivers)
		{
			if (!isValidId(id))
			{
				return fail(outError, where + " has the bad driver id '" + id + "'");
			}
			if (!(driver.isFloat ? std::isfinite(driver.number) : isFinite(driver.motion.translate) && isFinite(driver.motion.rotateDegrees) && isFinite(driver.motion.scale)))
			{
				return fail(outError, where + " driver '" + id + "' is not a finite value");
			}
		}
		for (const auto& [id, fixup] : pose.fixups)
		{
			if (!isValidId(id))
			{
				return fail(outError, where + " has the bad target id '" + id + "'");
			}
			if (!isFinite(fixup.translate) || !isFinite(fixup.rotateDegrees) || !isFinite(fixup.scale))
			{
				return fail(outError, where + " fixup '" + id + "' is not a finite value");
			}
			if (!(fixup.scale.x > 0.0 && fixup.scale.y > 0.0 && fixup.scale.z > 0.0))
			{
				return fail(outError, where + " fixup '" + id + "' needs a scale above 0 on every axis");
			}
		}
		if (pose.kind == PoseKind::Undefined && (!pose.fixups.empty() || !pose.controlPose.is_null()))
		{
			return fail(outError, where + " is undefined (no drivers and no combo), so it takes no fixups and no controlPose");
		}
	}
	for (const Pose& pose : poses)
	{
		if (pose.kind != PoseKind::Combo)
		{
			continue;
		}
		const std::string where = poseLabel(pose);
		const std::set<std::string> parents(pose.parents.begin(), pose.parents.end());
		if (pose.parents.size() < kMinParents || pose.parents.size() > kMaxParents)
		{
			return fail(outError, where + " is a combo of " + std::to_string(pose.parents.size()) + " poses, and a combo takes 2 to 4");
		}
		if (parents.size() != pose.parents.size())
		{
			return fail(outError, where + " names the same parent twice");
		}
		for (const std::string& parent : pose.parents)
		{
			const int index = indexOf(parent);
			if (index < 0)
			{
				return fail(outError, where + " names the pose '" + parent + "', which does not exist");
			}
			if (poses[static_cast<std::size_t>(index)].kind != PoseKind::Base)
			{
				return fail(outError, where + " names the pose '" + parent + "', which is not a base pose");
			}
		}
		if (!parentSets.insert(parents).second)
		{
			return fail(outError, where + " has the same parents as another combo");
		}
	}
	return true;
}

bool PoseSet::fromJsonText(const std::string& text, PoseSet& outSet, std::string& outError)
{
	outSet = PoseSet();
	json root;
	if (!parseText(text, root, outError))
	{
		return false;
	}
	if (!root.is_object())
	{
		return fail(outError, "a pose file is a JSON object");
	}
	if (!root.contains(Key::Version) || !root.at(Key::Version).is_number_integer())
	{
		return fail(outError, "a pose file needs an integer 'version'");
	}
	if (root.at(Key::Version).get<int>() != kFormatVersion)
	{
		return fail(outError, "the pose file version " + root.at(Key::Version).dump() + " is not supported, this reader takes " + std::to_string(kFormatVersion));
	}
	if (!checkKeys(root, { Key::Version, Key::IdHash, Key::TargetHash, Key::DriverHash, Key::Poses }, "the pose file", outError))
	{
		return false;
	}
	if (!root.contains(Key::Poses) || !root.at(Key::Poses).is_array())
	{
		return fail(outError, "a pose file needs a 'poses' list");
	}
	PoseSet result;
	if (!readHashKey(root, Key::IdHash, result.idHash, outError) || !readHashKey(root, Key::TargetHash, result.targetHash, outError)
		|| !readHashKey(root, Key::DriverHash, result.driverHash, outError))
	{
		return false;
	}
	for (std::size_t i = 0; i < root.at(Key::Poses).size(); ++i)
	{
		Pose pose;
		if (!readPose(root.at(Key::Poses)[i], i, pose, outError))
		{
			return false;
		}
		result.poses.push_back(std::move(pose));
	}
	if (!result.validate(outError))
	{
		return false;
	}
	outSet = std::move(result);
	return true;
}

bool PoseSet::fixupsFromJsonText(const std::string& text, std::map<std::string, FixupBlend::Trs>& outFixups, std::string& outError)
{
	outFixups.clear();
	json root;
	if (!parseText(text, root, outError))
	{
		return false;
	}
	if (!root.is_object())
	{
		return fail(outError, "the fixups must be an object keyed by target id");
	}
	for (const auto& item : root.items())
	{
		if (!isValidId(item.key()))
		{
			outFixups.clear();
			return fail(outError, "the fixup id '" + item.key() + "' is not 'module.name'");
		}
		if (!readTrs(item.value(), outFixups[item.key()], "fixup '" + item.key() + "'", outError))
		{
			outFixups.clear();
			return false;
		}
	}
	return true;
}

std::string PoseSet::toJsonText() const
{
	json root = json::object();
	root[Key::Version] = kFormatVersion;
	const auto writeHash = [&root](const char* key, const std::string& hash)
	{
		if (!hash.empty())
		{
			root[key] = hash;
		}
	};
	writeHash(Key::IdHash, idHash);
	writeHash(Key::TargetHash, targetHash);
	writeHash(Key::DriverHash, driverHash);
	root[Key::Poses] = json::array();
	for (const Pose& pose : poses)
	{
		json entry = json::object();
		entry[Key::Name] = pose.name;
		if (pose.kind == PoseKind::Base)
		{
			json drivers = json::object();
			for (const auto& [id, driver] : pose.drivers)
			{
				drivers[id] = driver.isFloat ? json(driver.number) : trsToJson(driver.motion);
			}
			entry[Key::Drivers] = drivers;
		}
		if (pose.kind == PoseKind::Combo)
		{
			entry[Key::Combo] = pose.parents;
		}
		if (!pose.fixups.empty())
		{
			json fixups = json::object();
			for (const auto& [id, fixup] : pose.fixups)
			{
				fixups[id] = trsToJson(fixup);
			}
			entry[Key::Fixups] = fixups;
		}
		if (!pose.controlPose.is_null())
		{
			entry[Key::ControlPose] = pose.controlPose;
		}
		root[Key::Poses].push_back(entry);
	}
	return root.dump(2);
}

PoseSet PoseSet::mirrored(const std::function<std::string(const std::string&)>& mapId, const std::function<bool(const std::string&)>& negatesFloat) const
{
	PoseSet result;
	result.idHash = idHash;
	result.targetHash = targetHash;
	result.driverHash = driverHash;
	for (const Pose& pose : poses)
	{
		Pose copy;
		copy.name = pose.name;
		copy.kind = pose.kind;
		copy.parents = pose.parents;
		for (const auto& [id, driver] : pose.drivers)
		{
			DriverValue value = driver;
			if (driver.isFloat)
			{
				value.number = negatesFloat(id) ? -driver.number : driver.number;
			}
			else
			{
				value.motion = reflected(driver.motion);
			}
			copy.drivers[mapId(id)] = value;
		}
		for (const auto& [id, fixup] : pose.fixups)
		{
			copy.fixups[mapId(id)] = reflected(fixup);
		}
		result.poses.push_back(std::move(copy));
	}
	return result;
}

void PoseSet::stampIds(const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds)
{
	idHash = idListHash(driverIds, targetIds);
	targetHash = singleListHash(targetIds);
	driverHash = driverIds.empty() ? std::string() : singleListHash(driverIds);
}

std::string PoseSet::singleListHash(const std::vector<std::string>& ids)
{
	std::vector<std::string> sorted(ids);
	std::sort(sorted.begin(), sorted.end());
	Fnv1a64 hash;
	hash.addUInt32(static_cast<std::uint32_t>(sorted.size()));
	for (const std::string& id : sorted)
	{
		hash.addString(id);
	}
	return Hash64::format(hash.value());
}

std::string PoseSet::idListHash(const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds)
{
	Fnv1a64 hash;
	for (const std::vector<std::string>* list : { &driverIds, &targetIds })
	{
		std::vector<std::string> sorted(*list);
		std::sort(sorted.begin(), sorted.end());
		hash.addUInt32(static_cast<std::uint32_t>(sorted.size()));
		for (const std::string& id : sorted)
		{
			hash.addString(id);
		}
	}
	return Hash64::format(hash.value());
}
