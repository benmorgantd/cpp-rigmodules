#include "PoseSolverConfig.h"
#include "Constants.h"
#include "NamingConvention.h"
#include "StringUtils.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

namespace PoseSolverConfig
{
	RbfSolve::Settings makeSettings(int mode, int kernel, int metric, double radius, double translationScale)
	{
		RbfSolve::Settings settings;
		settings.mode = static_cast<RbfSolve::DriverMode>(mode);
		settings.kernel = static_cast<RbfSolve::Kernel>(kernel);
		settings.metric = static_cast<RbfSolve::Metric>(metric);
		settings.radius = radius;
		settings.translationScale = translationScale;
		return settings;
	}

	bool fixupName(const std::string& targetId, std::string& outName)
	{
		std::string moduleName;
		std::string plugName;
		NamingConvention::Name parsed;
		if (!StringUtils::splitIdentifier(targetId, moduleName, plugName) || !NamingConvention::parse(moduleName, parsed))
		{
			return false;
		}

		std::string joined = parsed.base;
		bool upperNext = true;
		for (const char c : plugName)
		{
			if (c == '_')
			{
				upperNext = true;
				continue;
			}
			joined += upperNext ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
			upperNext = false;
		}
		parsed.base = joined + "Fixup";
		parsed.kind = NamingConvention::Kind::Constraint;
		if (!NamingConvention::isValidBase(parsed.base))
		{
			return false;
		}
		outName = NamingConvention::format(parsed);
		return true;
	}

	bool reconcileIds(PoseSet& poses, const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds,
		std::vector<std::string>& outWarnings)
	{
		const auto has = [](const std::vector<std::string>& ids, const std::string& id)
		{
			return std::find(ids.begin(), ids.end(), id) != ids.end();
		};

		for (Pose& pose : poses.poses)
		{
			for (auto it = pose.drivers.begin(); it != pose.drivers.end();)
			{
				if (has(driverIds, it->first))
				{
					++it;
					continue;
				}
				outWarnings.push_back("pose '" + pose.name + "': driver '" + it->first + "' is not on this solver, so it was dropped");
				it = pose.drivers.erase(it);
			}
			for (auto it = pose.fixups.begin(); it != pose.fixups.end();)
			{
				if (has(targetIds, it->first))
				{
					++it;
					continue;
				}
				outWarnings.push_back("pose '" + pose.name + "': target '" + it->first + "' is not on this solver, so its fixup was dropped");
				it = pose.fixups.erase(it);
			}
		}

		// A file with the two separate hashes is compared by them, and a reader with no drivers by the target hash alone. A file
		// from before they existed has only the combined one, which is only comparable when the reader has drivers.
		bool mismatch{ false };
		if (!poses.targetHash.empty() || !poses.driverHash.empty())
		{
			mismatch = (!poses.targetHash.empty() && poses.targetHash != PoseSet::singleListHash(targetIds))
				|| (!driverIds.empty() && !poses.driverHash.empty() && poses.driverHash != PoseSet::singleListHash(driverIds));
		}
		else
		{
			mismatch = !driverIds.empty() && !poses.idHash.empty() && poses.idHash != PoseSet::idListHash(driverIds, targetIds);
		}
		poses.stampIds(driverIds, targetIds);
		return mismatch;
	}

	std::vector<std::string> driverIds(const RigPoseSolverData& solver)
	{
		std::vector<std::string> ids;
		for (const RigPoseSolverDriverData& driver : solver.drivers)
		{
			ids.push_back(driver.source);
		}
		return ids;
	}

	bool poseSetFor(const RigPoseSolverData& solver, const RigPoseSolverData* pSource, const std::string& templatePath,
		const std::function<bool(const std::string&)>& negatesFloat, PoseSet& outPoses, std::vector<std::string>& outWarnings,
		std::string& outError)
	{
		const std::vector<std::string> drivers = driverIds(solver);
		outPoses = PoseSet();
		if (solver.poseFile.empty())
		{
			outPoses.stampIds(drivers, solver.targets);
			return true;
		}

		const std::string path = resolvePoseFile(templatePath, solver.poseFile);
		std::ifstream file(path, std::ios::binary);
		if (!file)
		{
			outError = "pose file not found: " + path;
			return false;
		}
		const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

		PoseSet loaded;
		if (!PoseSet::fromJsonText(text, loaded, outError))
		{
			outError = path + ": " + outError;
			return false;
		}

		if (pSource != nullptr)
		{
			// The mirror's lists are the source's, side swapped, entry for entry, so a source id maps to the mirror's by position.
			loaded = loaded.mirrored(pairedIdMapper(driverIds(*pSource), drivers, pSource->targets, solver.targets), negatesFloat);
		}

		reconcileIds(loaded, drivers, solver.targets, outWarnings);

		RbfSolve::Solver trial;
		const std::vector<double> weights = [&solver]()
		{
			std::vector<double> values;
			for (const RigPoseSolverDriverData& driver : solver.drivers)
			{
				values.push_back(driver.weight);
			}
			return values;
		}();
		const RbfSolve::Settings settings = makeSettings(enumIndexOf(PoseSolverModes::All, solver.mode), enumIndexOf(PoseSolverKernels::All, solver.kernel),
			enumIndexOf(PoseSolverMetrics::All, solver.metric), solver.radius, solver.translationScale);
		if (!trial.configure(loaded, drivers, weights, settings, outError))
		{
			outError = path + ": " + outError;
			return false;
		}
		outPoses = std::move(loaded);
		return true;
	}

	std::function<std::string(const std::string&)> pairedIdMapper(const std::vector<std::string>& sourceDriverIds,
		const std::vector<std::string>& driverIds, const std::vector<std::string>& sourceTargetIds, const std::vector<std::string>& targetIds)
	{
		std::map<std::string, std::string> idMap;
		for (std::size_t i = 0; i < sourceDriverIds.size() && i < driverIds.size(); ++i)
		{
			idMap[sourceDriverIds[i]] = driverIds[i];
		}
		for (std::size_t i = 0; i < sourceTargetIds.size() && i < targetIds.size(); ++i)
		{
			idMap[sourceTargetIds[i]] = targetIds[i];
		}
		return [idMap = std::move(idMap)](const std::string& id)
		{
			const auto found = idMap.find(id);
			return found == idMap.end() ? id : found->second;
		};
	}

	std::string resolvePoseFile(const std::string& templatePath, const std::string& poseFile)
	{
		const std::filesystem::path pose(poseFile);
		if (pose.is_absolute())
		{
			return pose.lexically_normal().generic_string();
		}

		const std::filesystem::path templateFolder = std::filesystem::path(templatePath).parent_path();
		std::filesystem::path assetFolder = templateFolder;
		for (std::filesystem::path folder = templateFolder; folder.has_parent_path() && folder != folder.parent_path(); folder = folder.parent_path())
		{
			if (folder.filename() == "rigs")
			{
				assetFolder = folder.parent_path();
				break;
			}
		}
		return (assetFolder / pose).lexically_normal().generic_string();
	}
}
