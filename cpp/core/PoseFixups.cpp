#include "PoseFixups.h"

namespace PoseFixups
{
	bool comboTable(const PoseSet& poses, ComboTable& outTable, std::string& outError)
	{
		outTable.clear();
		for (std::size_t p = 0; p < poses.poses.size(); ++p)
		{
			const Pose& pose = poses.poses[p];
			if (pose.kind != PoseKind::Combo)
			{
				continue;
			}
			std::vector<std::size_t> entry{ p };
			for (const std::string& parent : pose.parents)
			{
				const int index = poses.indexOf(parent);
				if (index < 0 || poses.poses[static_cast<std::size_t>(index)].kind != PoseKind::Base)
				{
					outTable.clear();
					outError = "pose '" + pose.name + "' names '" + parent + "', which is not a base pose";
					return false;
				}
				entry.push_back(static_cast<std::size_t>(index));
			}
			outTable.push_back(std::move(entry));
		}
		return true;
	}

	void applyCombos(const ComboTable& table, double* weights)
	{
		for (const std::vector<std::size_t>& combo : table)
		{
			double product{ 1.0 };
			for (std::size_t k = 1; k < combo.size(); ++k)
			{
				product *= weights[combo[k]];
			}
			weights[combo[0]] = product;
		}
	}

	std::vector<FixupBlend::Vector9> fixupVectors(const PoseSet& poses, const std::vector<std::string>& targetIds)
	{
		std::vector<FixupBlend::Vector9> vectors;
		vectors.reserve(targetIds.size() * poses.poses.size());
		for (const std::string& targetId : targetIds)
		{
			for (const Pose& pose : poses.poses)
			{
				vectors.push_back(FixupBlend::toVector(pose.fixupFor(targetId)));
			}
		}
		return vectors;
	}
}
