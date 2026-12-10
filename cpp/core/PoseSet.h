#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// The poses of one pose solver and their file, `*.rigposes.json`, format version 1. Poses refer to drivers and targets by id
// ("module.name"), never by index, so reordering a template cannot shift data.
// {
//     "version": 1,
//     "idHash": "0123456789abcdef", "targetHash": "0123456789abcdef", "driverHash": "0123456789abcdef",
//     "poses": [
//         { "name": "raise90",
//           "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 0, 90] }, "ctrl.channel": 0.5 },
//           "controlPose": { "armFk_00_L_CTRL": { "rotateZ": 90 } },
//           "fixups": { "deltoidHelper_00_L_MOD.start": { "translate": [0, 0.4, 0], "rotate": [0, 10, 0], "scale": [1, 1, 1] } } },
//         { "name": "forward90", "drivers": { "armFk_00_L_MOD.start": { "rotate": [0, 90, 0] } } },
//         { "name": "raiseForward", "combo": ["raise90", "forward90"], "fixups": { ... } },
//         { "name": "sketch" } ] }
// A base pose has `drivers`: a matrix driver's motion since rest as translate, rotate (degrees) and scale, any of them left
// out, or a plain number for a float driver. A driver left out is at rest. A combo names 2 to 4 base poses in `combo` and has no
// location. A pose with neither is undefined: weight 0 and no fixups, a name the rig can build on before anyone authors it.
// `controlPose` is a snapshot for tooling and is never read by the solver. `idHash`, `targetHash` and `driverHash` are optional.
// `drivers` is the location data of the RBF reader. A reader with no per-pose location (a remap that maps one channel to one
// pose) uses a base pose with an empty `drivers` object and reads only the pose names and fixups.

#include "FixupBlend.h"

#include <nlohmann/json.hpp>

#include <functional>
#include <map>
#include <string>
#include <vector>

enum class PoseKind
{
	Base,
	Combo,
	Undefined
};

// A driver's value in a pose: a number, or a transform for a matrix driver.
struct DriverValue
{
	bool isFloat{ false };
	double number{ 0.0 };
	FixupBlend::Trs motion;
};

struct Pose
{
	std::string name;
	PoseKind kind{ PoseKind::Undefined };
	std::map<std::string, DriverValue> drivers;       // Base only
	std::vector<std::string> parents;                 // Combo only: base pose names
	std::map<std::string, FixupBlend::Trs> fixups;    // by target id; a target left out is the identity
	nlohmann::json controlPose;                       // null or an object

	// The fixup for a target, the identity when the pose has none.
	FixupBlend::Trs fixupFor(const std::string& targetId) const;
};

class PoseSet
{
public:
	std::vector<Pose> poses;
	// What the file was stamped with, each empty when the file carries none. A reader with no drivers has nothing to compare
	// driverHash with, so it checks targetHash alone. idHash covers both lists, and is what a file written before the two
	// separate ones has.
	std::string idHash;
	std::string targetHash;
	std::string driverHash;

	// Stamps the set with the lists a reader uses: all three hashes. An empty driver list leaves driverHash empty.
	void stampIds(const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds);

	// Every problem the file format rules out, as the first error found with the pose's name in it: an empty or repeated pose
	// name, a bad id, a value that is not finite, a fixup scale at or below 0, a combo with fewer than 2 or more than 4 or
	// repeated parents, a combo that names a missing or non-base pose, two combos with the same parents, fixups or a control
	// pose on an undefined pose. What depends on the reader is checked by the reader: RbfSolve::Solver::configure rejects float
	// and matrix drivers that do not match its mode, and poses that coincide in its metric.
	bool validate(std::string& outError) const;

	// Reads a file's text. False with outError set on bad JSON, a duplicate key (nlohmann keeps the last one silently, so the
	// reader checks), an unknown key, a version other than 1, or anything validate rejects. outSet is left empty on failure.
	static bool fromJsonText(const std::string& text, PoseSet& outSet, std::string& outError);

	// Reads the text of one `fixups` object (target id to translate, rotate and scale) with the file's checks, for a command that is
	// given fixups outside a file. outFixups is empty on failure.
	static bool fixupsFromJsonText(const std::string& text, std::map<std::string, FixupBlend::Trs>& outFixups, std::string& outError);

	// Pretty-printed text that fromJsonText reads back to the same set.
	std::string toJsonText() const;

	// The set for the other side, reflected across X: a translation's X, and the Y and Z of a rotation, change sign. A float
	// driver changes sign when negatesFloat says so for its id (the channel is mirrorNegate), and `mapId` gives every driver
	// and target its other-side id. The control pose is dropped: it names controls this set cannot map.
	PoseSet mirrored(const std::function<std::string(const std::string&)>& mapId, const std::function<bool(const std::string&)>& negatesFloat) const;

	// The index of the pose with the name, or -1.
	int indexOf(const std::string& name) const;

	// A hash of the driver and target id lists a solver uses, which the file stores so a rig whose lists changed can tell. The
	// order of the ids does not matter.
	static std::string idListHash(const std::vector<std::string>& driverIds, const std::vector<std::string>& targetIds);

	// The same for one list of ids, the order of which does not matter (targetHash and driverHash).
	static std::string singleListHash(const std::vector<std::string>& ids);
};
