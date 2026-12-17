#include "ControlChannels.h"
#include "Constants.h"

#include <cmath>

#include <nlohmann/json.hpp>

namespace
{
	// How far a rest axis may lean off world X and still count as lying along it. Rest matrices come from joints
	// placed by hand, so this is looser than float noise.
	constexpr double kAxisTolerance{ 1e-4 };
}

std::string serializeControlChannels(const ControlChannelList& controls)
{
	nlohmann::json result = nlohmann::json::object();
	for (const auto& [controlName, channels] : controls)
	{
		nlohmann::json list = nlohmann::json::array();
		for (const ControlChannel& channel : channels)
		{
			nlohmann::json entry;
			entry[ControlChannelKey::Name] = channel.name;
			entry[ControlChannelKey::Type] = channel.type;
			entry[ControlChannelKey::Rest] = channel.rest;
			entry[ControlChannelKey::Min] = channel.hasMin ? nlohmann::json(channel.min) : nlohmann::json(nullptr);
			entry[ControlChannelKey::Max] = channel.hasMax ? nlohmann::json(channel.max) : nlohmann::json(nullptr);
			entry[ControlChannelKey::Mirror] = channel.negate ? ChannelMirror::Negate : ChannelMirror::Copy;
			list.push_back(entry);
		}
		result[controlName] = list;
	}
	return result.dump();
}

std::string serializeControlSpace(const ControlSpace& space)
{
	nlohmann::json result;
	result[ControlSpaceKey::Constraint] = space.constraint;
	result[ControlSpaceKey::Module] = space.module;
	result[ControlSpaceKey::Labels] = space.labels;
	result[ControlSpaceKey::Weights] = space.weights;
	result[ControlSpaceKey::Current] = space.current;

	nlohmann::json layers = nlohmann::json::array();
	for (const ControlSpaceLayer& layer : space.layers)
	{
		nlohmann::json entry;
		entry[ControlSpaceKey::Kind] = layer.kind;
		entry[ControlSpaceKey::Labels] = layer.labels;
		if (layer.kind == ControlSpaceLayerKind::Owned)
		{
			entry[ControlSpaceKey::Current] = layer.current;
		}
		else
		{
			entry[ControlSpaceKey::Weights] = layer.weights;
		}
		layers.push_back(entry);
	}
	result[ControlSpaceKey::Layers] = layers;
	return result.dump();
}

std::string serializeConstraintReports(const std::vector<ConstraintReport>& reports)
{
	nlohmann::json list = nlohmann::json::array();
	for (const ConstraintReport& report : reports)
	{
		nlohmann::json drivers = nlohmann::json::array();
		for (const ConstraintReportDriver& driver : report.drivers)
		{
			nlohmann::json entry;
			entry[ConstraintReportKey::Label] = driver.label;
			entry[ConstraintReportKey::Source] = driver.source;
			entry[ConstraintReportKey::Weight] = driver.weight;
			drivers.push_back(entry);
		}
		nlohmann::json item;
		item[ConstraintReportKey::Constraint] = report.constraint;
		item[ConstraintReportKey::Control] = report.control;
		item[ConstraintReportKey::Type] = report.type;
		item[ConstraintReportKey::Drivers] = drivers;
		list.push_back(item);
	}
	nlohmann::json result;
	result[ConstraintReportKey::Constraints] = list;
	return result.dump();
}

std::string serializeConstraintCandidates(const std::vector<ConstraintCandidate>& candidates)
{
	nlohmann::json list = nlohmann::json::array();
	for (const ConstraintCandidate& candidate : candidates)
	{
		nlohmann::json entry;
		entry[ConstraintReportKey::Id] = candidate.id;
		list.push_back(entry);
	}
	nlohmann::json result;
	result[ConstraintReportKey::Candidates] = list;
	return result.dump();
}

std::string driverWeightChannelName(const std::string& label)
{
	std::string name = "space_";
	for (const char character : label)
	{
		const bool valid = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || character == '_';
		name += valid ? character : '_';
	}
	return name;
}

int findMirrorAxis(const double xOfLocalAxes[3])
{
	for (int axis = 0; axis < 3; ++axis)
	{
		if (std::abs(std::abs(xOfLocalAxes[axis]) - 1.0) < kAxisTolerance)
		{
			return axis;
		}
	}
	return -1;
}
