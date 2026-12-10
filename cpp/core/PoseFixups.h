#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// What turns a pose set and one weight per base pose into fixups, whatever produced the weights. The pose solver's RBF is one
// reader; a remap channel, a cone or a curve is another. A reader fills the weights of the base poses, in the set's order, and
// everything here is the same for all of them: a combo's weight is the product of its parents', and a target's fixup is the weighted
// sum of the poses' fixups (FixupBlend::blend).

#include "FixupBlend.h"
#include "PoseSet.h"

#include <cstddef>
#include <string>
#include <vector>

namespace PoseFixups
{
	// For each combo in the set: its own pose index, then its parents' pose indexes.
	using ComboTable = std::vector<std::vector<std::size_t>>;

	// Builds the table. False with outError set when a combo names a pose that is not a base pose (the set's validate already
	// refuses that, so this is for a set that was built in code).
	bool comboTable(const PoseSet& poses, ComboTable& outTable, std::string& outError);

	// Sets each combo's weight to the product of its parents' weights. `weights` holds one number per pose; a reader has filled
	// the base poses', and the combos' slots are overwritten.
	void applyCombos(const ComboTable& table, double* weights);

	// Each pose's fixup for each target as a blendable vector, [target * pose count + pose]: the layout FixupBlend::blend reads
	// one target at a time. A target a pose leaves out is the identity.
	std::vector<FixupBlend::Vector9> fixupVectors(const PoseSet& poses, const std::vector<std::string>& targetIds);
}
