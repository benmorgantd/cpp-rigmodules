#pragma once

// Maya-free core: no Maya headers here.
// A control's animation interface: its keyable, writable channels. Each channel's rest is its attribute
// default, its range is the attribute's min and max, and its mirror mode says how a value goes to the other side.
//
// getRigControlChannels returns, per control name:
//   [ { "name": "translateX", "type": "doubleLinear", "rest": 0.0, "min": null, "max": null, "mirror": "copy" }, ... ]
// in channel box order. Values are in the scene's UI units, like cmds.getAttr and cmds.setAttr.

#include <string>
#include <utility>
#include <vector>

struct ControlChannel
{
	std::string name;        // the attribute's long name. Hard API.
	std::string type;        // Maya's attribute type name: "double", "doubleAngle", "enum", "bool", ...
	double rest = 0.0;
	bool hasMin = false;
	double min = 0.0;
	bool hasMax = false;
	double max = 0.0;
	bool negate = false;     // mirror mode: false copies the value, true negates it
};

// Control name -> its channels, in the order the caller asked for the controls.
using ControlChannelList = std::vector<std::pair<std::string, std::vector<ControlChannel>>>;

// One JSON object keyed by control name. Keys in ControlChannelKey, mirror names in ChannelMirror.
std::string serializeControlChannels(const ControlChannelList& controls);

// One layer of a control's space: a module-owned `space` enum (labels and `current`) or the user's drivers (labels and `weights`).
struct ControlSpaceLayer
{
	std::string kind;   // ControlSpaceLayerKind
	std::vector<std::string> labels;
	std::vector<double> weights;   // drivers layer only
	int current = -1;              // owned layer only
};

// A control's space switch: the rigConstraint node that holds its drivers (a constraint space) or the
// module that reads the enum itself (a module-owned space, design/two-bone-ik.md section 4.4), one of the two and the other empty; the
// labels in order. A constraint's drivers each have a weight (`weights`, one per label, `current` -1); a module-owned space has the
// value its `space` enum is on now (`current`) and no weights.
struct ControlSpace
{
	std::string constraint;
	std::string module;
	std::vector<std::string> labels;
	std::vector<double> weights;
	int current = -1;
	// The same space by layer, owned first. The fields above describe the first layer (for a driven pole, the owned one), so a reader
	// that does not know layers still works.
	std::vector<ControlSpaceLayer> layers;
};

// The channel that holds a driver's weight on the control of a constraint with two or more drivers: "space_" and the driver's label,
// with every character that is not a letter, digit or underscore made an underscore, so a label like "layout_00_M_MOD.end" still
// gives a valid attribute name. The label itself is not changed.
std::string driverWeightChannelName(const std::string& label);

// One JSON object: {"constraint": "hero:arm_00_L_CON", "module": "", "labels": ["World", "Chest"], "weights": [0.0, 1.0], "current": -1}.
// Keys in ControlSpaceKey. Adds "layers": [{"kind": "owned", "labels": [...], "current": 0}, {"kind": "drivers", "labels": [...], "weights": [...]}].
std::string serializeControlSpace(const ControlSpace& space);

// One constraint of a rig as getRigConstraints reports it. A driver's source is its id, "module.name", and its label is the name the
// animator sees. A driver whose source cannot be read (an unconnected one) has an empty source.
struct ConstraintReportDriver
{
	std::string label;
	std::string source;
	double weight = 0.0;
};

struct ConstraintReport
{
	std::string constraint;
	std::string control;
	std::string type;
	std::vector<ConstraintReportDriver> drivers;
};

// One JSON object: {"constraints": [{"constraint": ..., "control": ..., "type": "Orient",
// "drivers": [{"label": ..., "source": "layout_00_M_MOD.end", "weight": 1.0}]}]}. Keys in ConstraintReportKey.
std::string serializeConstraintReports(const std::vector<ConstraintReport>& reports);

// A driver a control may be given: its id is what createRigConstraint takes, "module.name".
struct ConstraintCandidate
{
	std::string id;
};

// One JSON object: {"candidates": [{"id": "layout_00_M_MOD.end"}, {"id": "fkchain_01_M_MOD.a_00_M"}]}.
// Keys in ConstraintReportKey.
std::string serializeConstraintCandidates(const std::vector<ConstraintCandidate>& candidates);

// Flipping a Center control across the world YZ plane. xOfLocalAxes holds the world X component of the
// control's three unit rest axes. When one local axis lies along world X, the flip negates the translate on that
// axis and the rotates on the other two, and this returns its index (0 to 2). Returns -1 when no axis does: the flip
// would then mix channels, so the caller leaves the control alone.
int findMirrorAxis(const double xOfLocalAxes[3]);
