#include "ModuleArgSchema.h"

#include "Constants.h"
#include "FootSolve.h"
#include "RibbonMath.h"

#include <algorithm>
#include <cmath>

namespace ModuleArgSchema
{
	namespace
	{
		ArgDef makeArg(const char* key, ArgKind kind, const char* tip)
		{
			ArgDef def;
			def.key = key;
			def.kind = kind;
			def.tip = tip;
			return def;
		}

		ArgDef required(ArgDef def)
		{
			def.required = true;
			return def;
		}

		ArgDef withDefault(ArgDef def, const nlohmann::json& value)
		{
			def.defaultValue = value;
			return def;
		}

		ArgDef withRange(ArgDef def, double minimum, double maximum)
		{
			def.minimum = minimum;
			def.maximum = maximum;
			return def;
		}

		ArgDef withRangeWhen(ArgDef def, const char* whenPresent, double minimum, double maximum)
		{
			def.rangesWhenPresent.push_back(ArgRange{ whenPresent, minimum, maximum });
			return def;
		}

		ArgDef withChoices(ArgDef def, std::vector<std::string> choices)
		{
			def.choices = std::move(choices);
			return def;
		}

		ArgDef withNeeds(ArgDef def, std::vector<std::string> needsAny)
		{
			def.needsAny = std::move(needsAny);
			return def;
		}

		ArgDef withForbidden(ArgDef def, std::vector<std::string> forbiddenWith)
		{
			def.forbiddenWith = std::move(forbiddenWith);
			return def;
		}

		ArgDef withValidator(ArgDef def, std::string (*validate)(const nlohmann::json&))
		{
			def.validate = validate;
			return def;
		}

		std::string validateTwistRamp(const nlohmann::json& value)
		{
			RibbonMath::TwistRamp ramp;
			try
			{
				ramp = value.get<RibbonMath::TwistRamp>();
			}
			catch (const nlohmann::json::exception& error)
			{
				return error.what();
			}
			std::string reason;
			return ramp.empty() || RibbonMath::validateTwistRamp(ramp, reason) ? std::string() : reason;
		}

		ArgDef anchorRotation(const char* key, const char* other, const char* tip)
		{
			return withNeeds(withChoices(withDefault(makeArg(key, ArgKind::Choice, tip), RibbonArg::Full), { RibbonArg::Full, other }), { RibbonArg::AnchorJoints });
		}

		using Keys = std::vector<std::string>;

		PortDef plug(const char* name, const char* role, const char* tag, bool matrixOnly = false, Keys needs = {}, Keys without = {})
		{
			return PortDef{ name, PortSide::Plug, role, tag, matrixOnly, std::move(needs), std::move(without) };
		}

		PortDef socket(const std::string& name, const char* role, const char* tag, bool matrixOnly = false)
		{
			return PortDef{ name, PortSide::Socket, role, tag, matrixOnly, {}, {} };
		}

		PortFamily family(const char* prefix, const char* role, const char* tag, const char* countKey, int countOffset = 0, int countDefault = 0,
			Keys needs = {}, Keys without = {}, const char* countFallbackKey = "")
		{
			return PortFamily{ prefix, PortSide::Socket, role, tag, countKey, countFallbackKey, countOffset, countDefault, std::move(needs), std::move(without) };
		}

		// The child plugs and sockets of each module type, which the plan step's interface must name the same (the read phase checks it,
		// ModuleArgSchema::checkInterface). A name is public API.
		void declarePorts(std::vector<ModuleSchema>& table)
		{
			namespace Names = PlugAndSocketNames;
			const auto schemaOf = [&table](const char* moduleType) -> ModuleSchema&
			{
				return *std::find_if(table.begin(), table.end(), [moduleType](const ModuleSchema& schema)
				{
					return schema.moduleType == moduleType;
				});
			};

			// FkChain and SingleJoint: index_<n> per control, with start on the first and end on the last.
			for (const char* type : { "FkChain", "SingleJoint" })
			{
				ModuleSchema& schema = schemaOf(type);
				schema.ports = { plug(Names::Start, "chain", "parent"), socket(Names::Start, "chain", "first"), socket(Names::End, "chain", "last") };
			}
			schemaOf("FkChain").families = { family(Names::Index, "control", "control", "joints") };
			// A SingleJoint's controls are its lead controls, then the joint's own.
			schemaOf("SingleJoint").families = { family(Names::Index, "control", "control", "leadControls", 1) };

			ModuleSchema& hierarchy = schemaOf("FkHierarchy");
			hierarchy.ports = { plug(Names::Start, "chain", "parent"), socket(Names::Start, "chain", "first") };
			hierarchy.portsComplete = false;

			schemaOf("Aim").ports =
			{
				plug("aim", "aim", "aim parent"), plug("target", "aim", "target parent"), plug("up", "aim", "up parent"),
				socket("aim", "aim", "aim"), socket("target", "aim", "target control"), socket("up", "aim", "up control"),
			};

			ModuleSchema& ik = schemaOf("TwoBoneIk");
			ik.ports =
			{
				plug(Names::Start, "chain", "parent"), plug(Names::Ik, "ik", "ik parent"), plug(Names::Pole, "ik", "pole parent"),
				plug(Names::Settings, "ik", "settings parent"), plug(Names::IkStart, "ik", "ik start parent"), plug(Names::IkTarget, "matrix", "ik goal", true),
				socket(Names::Start, "chain", "first"), socket(Names::End, "chain", "last"), socket(Names::Ik, "ik", "ik control"),
				socket(Names::Pole, "ik", "pole control"), socket(Names::Settings, "ik", "settings control"), socket(Names::IkStart, "ik", "ik start control"),
			};
			ik.families = { family(Names::Index, "control", "control", "", 0, 3) };
			for (PortDef& port : ik.ports)
			{
				if (port.side == PortSide::Plug && port.name == Names::Pole)
				{
					port.owned = OwnedReason::TwoBoneIkPole;
				}
				else if (port.side == PortSide::Plug && port.name == Names::Settings)
				{
					port.owned = OwnedReason::TwoBoneIkSettings;
				}
			}

			// A Ribbon's form changes its ports: the free form has start and end, the fk form adds the optional endFollow and ikStart in place
			// of the end plug, and the anchored form has the four plugs that take a TwoBoneIk's sockets.
			ModuleSchema& ribbon = schemaOf("Ribbon");
			ribbon.ports =
			{
				plug(Names::Start, "chain", "parent", false, {}, { RibbonArg::AnchorJoints }),
				plug(Names::End, "chain", "end parent", false, {}, { RibbonArg::AnchorJoints, RibbonArg::FkStyle }),
				plug(Names::EndFollow, "matrix", "end follow", true, { RibbonArg::FkStyle }, { RibbonArg::AnchorJoints }),
				plug(Names::IkStart, "matrix", "ik start parent", true, { RibbonArg::FkStyle }, { RibbonArg::AnchorJoints }),
				plug(Names::Start, "chain", "start anchor", true, { RibbonArg::AnchorJoints }),
				plug(Names::Mid, "chain", "mid anchor", true, { RibbonArg::AnchorJoints }),
				plug(Names::End, "chain", "end anchor", true, { RibbonArg::AnchorJoints }),
				plug(Names::Settings, "ik", "settings parent", true, { RibbonArg::AnchorJoints }),
				PortDef{ Names::Start, PortSide::Socket, "chain", "first", false, {}, { RibbonArg::AnchorJoints } },
				PortDef{ Names::End, PortSide::Socket, "chain", "last", false, {}, { RibbonArg::AnchorJoints } },
			};
			ribbon.families =
			{
				family(Names::Index, "control", "control", RibbonArg::ControlCount, 0, 3),
				family(Names::Bind, "bind", "bind joint", "joints"),
				family(Names::Fk, "control", "fk control", RibbonArg::FkControlCount, 0, 3, { RibbonArg::FkStyle }, {}, RibbonArg::ControlCount),
			};

			ModuleSchema& foot = schemaOf("ReverseFoot");
			foot.ports = { plug(Names::Ik, "ik", "ik parent", true), plug(Names::Ankle, "chain", "ankle"), socket(Names::Ankle, "matrix", "ankle", true),
				socket(Names::Toe, "matrix", "toe", true), socket(Names::ToeTip, "matrix", "toe tip", true) };
			for (const FootSolve::Role role : FootSolve::chainOrder())
			{
				foot.ports.push_back(socket(FootSolve::pivotSocketName(role), "matrix", "pivot", true));
			}
			foot.ports.push_back(socket(Names::ToeFk, "control", "toe fk control"));
		}

		std::vector<ModuleSchema> buildTable()
		{
			std::vector<ModuleSchema> table;
			table.push_back({ "FkChain",
			{
				withRange(required(makeArg("joints", ArgKind::Joints, "Joint selectors in chain order, root first.")), 1, 1000000),
			} });
			table.push_back({ "FkHierarchy",
			{
				required(makeArg("root", ArgKind::Joint, "The top joint. Its control is the module's one child plug.")),
				makeArg("terminators", ArgKind::Joints, "Joints that end a branch. With none, the walk goes to every leaf."),
			} });
			table.push_back({ "SingleJoint",
			{
				required(makeArg("joint", ArgKind::Joint, "The joint the last control drives.")),
				makeArg("leadControls", ArgKind::Names, "Names of the controls above the joint's own, top first, each in camelCase."),
			} });
			table.push_back({ "Aim",
			{
				required(makeArg("aim", ArgKind::Joint, "The joint that aims.")),
				required(makeArg("target", ArgKind::Joint, "Where the target control is placed.")),
				required(makeArg("up", ArgKind::Joint, "Where the up control is placed.")),
			} });
			table.push_back({ "TwoBoneIk",
			{
				withRange(required(makeArg("joints", ArgKind::Joints, "Root, mid and end.")), 3, 3),
				makeArg("controlName", ArgKind::Name, "The base of the IK, pole, settings and IK start control names. An arm wants arm."),
				makeArg("poleOffset", ArgKind::Vector3, "World-space offset of the pole control from the mid joint."),
				makeArg("settingsOffset", ArgKind::Vector3, "World-space offset of the settings control from the end joint."),
				withRange(withDefault(makeArg(RigAttr::IkFkBlend, ArgKind::Float, "0 is FK, 1 is IK. An arm usually wants 0."), 1.0), 0.0, 1.0),
				withDefault(makeArg("ikOrientToWorld", ArgKind::Bool, "Puts the IK handle on world axes."), false),
				withNeeds(withDefault(makeArg("ikAlignToPole", ArgKind::Bool, "For feet."), false), { "ikOrientToWorld" }),
				withChoices(withDefault(makeArg("poleParentDefault", ArgKind::Choice, "A leg usually wants ik."), PoleParentDefault::Parent), { PoleParentDefault::Parent, PoleParentDefault::Ik }),
			} });
			table.push_back({ "Ribbon",
			{
				withRangeWhen(withRange(required(makeArg("joints", ArgKind::Joints, "The bind joints, root to tip.")), 2, RibbonMath::MaxBindJoints),
					RibbonArg::AnchorJoints, 5, RibbonMath::MaxBindJoints),
				withRangeWhen(withRange(withDefault(makeArg(RibbonArg::ControlCount, ArgKind::Int, "How many ik controls, the start and end included (1 to 6 interior controls when anchored)."), 3),
					2, RibbonMath::MaxControls), RibbonArg::AnchorJoints, 1, 6),
				makeArg("controlName", ArgKind::Name, "The base of the control names, camelCase. Defaults to the first joint's usage."),
				withForbidden(withRange(withDefault(makeArg(RigAttr::StartAimBlend, ArgKind::Float, "1 aims the start down the ribbon on every build."), 0.0), 0.0, 1.0), { RibbonArg::AnchorJoints }),
				withForbidden(withRange(withDefault(makeArg(RigAttr::EndAimBlend, ArgKind::Float, "1 aims the end up the ribbon on every build."), 0.0), 0.0, 1.0), { RibbonArg::AnchorJoints }),
				withForbidden(withDefault(makeArg(RibbonArg::FkStyle, ArgKind::Bool, "Adds an fk chain under the ik controls."), false), { RibbonArg::AnchorJoints }),
				withForbidden(withNeeds(withRange(makeArg(RibbonArg::FkControlCount, ArgKind::Int, "Defaults to controlCount."), 2, RibbonMath::MaxControls), { RibbonArg::FkStyle }), { RibbonArg::AnchorJoints }),
				withValidator(withNeeds(makeArg("twistRamp", ArgKind::Json, "[position, share] pairs: how much of the fk chain's roll each ik control takes."), { RibbonArg::FkStyle, RibbonArg::AnchorJoints }), validateTwistRamp),
				withRange(makeArg(RibbonArg::AnchorJoints, ArgKind::Joints, "The anchored form: the start, mid and end frames another module's sockets carry."), 3, 3),
				anchorRotation(RigAttr::StartAnchorRotation, RibbonArg::Swing, "What the curve takes from the start anchor."),
				anchorRotation(RigAttr::EndAnchorRotation, RibbonArg::Twist, "What the curve takes from the end anchor."),
				withNeeds(withRange(withDefault(makeArg(RigAttr::BendSoftness, ArgKind::Float, "0 is a sharp corner, 1 the smooth curve."), 1.0), 0.0, 1.0), { RibbonArg::AnchorJoints }),
			} });
			table.push_back({ "ReverseFoot",
			{
				withRange(required(makeArg("joints", ArgKind::Joints, "The ankle, the toe (the ball joint) and the toe tip.")), 3, 3),
				required(makeArg(RigAttr::IkFkDriver, ArgKind::Name, "The module whose ikFkBlend the foot follows, by module name alone.")),
			} });
			declarePorts(table);
			return table;
		}

		bool isPresent(const nlohmann::json& args, const std::string& key)
		{
			const auto found = args.find(key);
			return found != args.end() && !(found->is_boolean() && !found->get<bool>());
		}

		std::string describeNumber(double value)
		{
			return value == std::floor(value) ? std::to_string(static_cast<long long>(value)) : std::to_string(value);
		}

		// The bound that applies to `def` given the other keys of `args`.
		ArgRange rangeFor(const ArgDef& def, const nlohmann::json& args)
		{
			for (const ArgRange& range : def.rangesWhenPresent)
			{
				if (args.contains(range.whenPresent))
				{
					return range;
				}
			}
			return ArgRange{ "", def.minimum, def.maximum };
		}

		void checkRange(const ArgDef& def, double value, bool isCount, const nlohmann::json& args, const std::string& at, ValidationReport& report)
		{
			const ArgRange range = rangeFor(def, args);
			if ((range.minimum && value < *range.minimum) || (range.maximum && value > *range.maximum))
			{
				const std::string low = range.minimum ? describeNumber(*range.minimum) : "any";
				const std::string high = range.maximum ? describeNumber(*range.maximum) : "any";
				if (isCount && range.minimum && range.maximum && *range.minimum == *range.maximum)
				{
					report.addError(at, "takes exactly " + low + " entries, got " + describeNumber(value));
					return;
				}
				report.addError(at, std::string(isCount ? "takes between " : "must be between ") + low + " and " + high
					+ (isCount ? " entries, got " : ", got ") + describeNumber(value));
			}
		}

		bool isWholeNumber(const nlohmann::json& value)
		{
			return value.is_number_integer() || (value.is_number_float() && value.get<double>() == std::floor(value.get<double>()));
		}

		void checkValue(const ArgDef& def, const nlohmann::json& value, const nlohmann::json& args, const std::string& at, ValidationReport& report)
		{
			switch (def.kind)
			{
			case ArgKind::Joint:
			{
				JointSelector selector;
				RigTemplateValidation::parseSelector(value, at, selector, report);
				break;
			}
			case ArgKind::Joints:
			{
				if (!value.is_array())
				{
					report.addError(at, "must be a list of [side, usage] selectors");
					break;
				}
				for (std::size_t i = 0; i < value.size(); ++i)
				{
					JointSelector selector;
					RigTemplateValidation::parseSelector(value[i], at + "[" + std::to_string(i) + "]", selector, report);
				}
				checkRange(def, static_cast<double>(value.size()), true, args, at, report);
				break;
			}
			case ArgKind::Bool:
				if (!value.is_boolean())
				{
					report.addError(at, "must be true or false");
				}
				break;
			case ArgKind::Int:
				if (!value.is_number() || !isWholeNumber(value))
				{
					report.addError(at, "must be a whole number");
					break;
				}
				checkRange(def, value.get<double>(), false, args, at, report);
				break;
			case ArgKind::Float:
				if (!value.is_number())
				{
					report.addError(at, "must be a number");
					break;
				}
				checkRange(def, value.get<double>(), false, args, at, report);
				break;
			case ArgKind::Choice:
			{
				const bool known = value.is_string() && std::find(def.choices.begin(), def.choices.end(), value.get<std::string>()) != def.choices.end();
				if (!known)
				{
					std::string list;
					for (std::size_t i = 0; i < def.choices.size(); ++i)
					{
						list += (i == 0 ? "\"" : (i + 1 == def.choices.size() ? " or \"" : ", \"")) + def.choices[i] + "\"";
					}
					report.addError(at, "must be " + std::string(def.choices.size() > 2 ? "one of " : "") + list);
				}
				break;
			}
			case ArgKind::Vector3:
			{
				const bool numbers = value.is_array() && std::all_of(value.begin(), value.end(), [](const nlohmann::json& entry)
				{
					return entry.is_number();
				});
				if (!numbers || (!value.empty() && value.size() != 3))
				{
					report.addError(at, "must be [x, y, z], or empty for the default");
				}
				break;
			}
			case ArgKind::Name:
				if (!value.is_string())
				{
					report.addError(at, "must be a string");
				}
				break;
			case ArgKind::Names:
				if (!value.is_array() || !std::all_of(value.begin(), value.end(), [](const nlohmann::json& entry)
					{
						return entry.is_string();
					}))
				{
					report.addError(at, "must be a list of strings");
				}
				break;
			case ArgKind::Json:
				break;
			}
		}

		const char* kindName(ArgKind kind)
		{
			switch (kind)
			{
			case ArgKind::Joint: return "joint";
			case ArgKind::Joints: return "joints";
			case ArgKind::Bool: return "bool";
			case ArgKind::Int: return "int";
			case ArgKind::Float: return "float";
			case ArgKind::Choice: return "choice";
			case ArgKind::Vector3: return "vector3";
			case ArgKind::Name: return "name";
			case ArgKind::Names: return "names";
			case ArgKind::Json: return "json";
			}
			return "json";
		}

		nlohmann::json rangeToJson(const std::optional<double>& minimum, const std::optional<double>& maximum)
		{
			nlohmann::json range = nlohmann::json::object();
			if (minimum)
			{
				range["minimum"] = *minimum;
			}
			if (maximum)
			{
				range["maximum"] = *maximum;
			}
			return range;
		}
	}

	const ArgDef* ModuleSchema::find(const std::string& key) const
	{
		const auto found = std::find_if(args.begin(), args.end(), [&key](const ArgDef& def)
		{
			return def.key == key;
		});
		return found == args.end() ? nullptr : &*found;
	}

	std::vector<const char*> ModuleSchema::requiredKeys() const
	{
		std::vector<const char*> keys;
		for (const ArgDef& def : args)
		{
			if (def.required)
			{
				keys.push_back(def.key.c_str());
			}
		}
		return keys;
	}

	std::vector<const char*> ModuleSchema::optionalKeys() const
	{
		std::vector<const char*> keys;
		for (const ArgDef& def : args)
		{
			if (!def.required)
			{
				keys.push_back(def.key.c_str());
			}
		}
		return keys;
	}

	const std::vector<ModuleSchema>& all()
	{
		static const std::vector<ModuleSchema> table = buildTable();
		return table;
	}

	const ModuleSchema* find(const std::string& moduleType)
	{
		const auto& table = all();
		const auto found = std::find_if(table.begin(), table.end(), [&moduleType](const ModuleSchema& schema)
		{
			return schema.moduleType == moduleType;
		});
		return found == table.end() ? nullptr : &*found;
	}

	bool check(const nlohmann::json& args, const ModuleSchema& schema, const std::string& where, ValidationReport& report)
	{
		const std::size_t errorCount = report.errors.size();
		RigTemplateValidation::checkKeyLists(args, schema.requiredKeys(), schema.optionalKeys(), where, report);
		if (report.errors.size() != errorCount)
		{
			return false;
		}

		for (const ArgDef& def : schema.args)
		{
			if (!args.contains(def.key))
			{
				continue;
			}
			const std::string at = where + "." + def.key;
			const std::size_t valueErrors = report.errors.size();
			checkValue(def, args[def.key], args, at, report);
			if (def.validate != nullptr && report.errors.size() == valueErrors)
			{
				const std::string reason = def.validate(args[def.key]);
				if (!reason.empty())
				{
					report.addError(at, reason);
				}
			}
			for (const std::string& other : def.forbiddenWith)
			{
				if (args.contains(other))
				{
					report.addError(at, "is not used together with " + other + ", which gives the module its form");
				}
			}
			if (!def.needsAny.empty() && isPresent(args, def.key) && !std::any_of(def.needsAny.begin(), def.needsAny.end(),
				[&args](const std::string& other)
					{
						return isPresent(args, other);
					}))
			{
				std::string list;
				for (const std::string& other : def.needsAny)
				{
					list += (list.empty() ? "" : " or ") + other;
				}
				report.addError(at, "means nothing on its own, so it needs " + list + " as well");
			}
		}
		return report.errors.size() == errorCount;
	}

	namespace
	{
		bool allPresent(const nlohmann::json& args, const std::vector<std::string>& keys)
		{
			return std::all_of(keys.begin(), keys.end(), [&args](const std::string& key)
			{
				return isPresent(args, key);
			});
		}

		bool nonePresent(const nlohmann::json& args, const std::vector<std::string>& keys)
		{
			return std::none_of(keys.begin(), keys.end(), [&args](const std::string& key)
			{
				return isPresent(args, key);
			});
		}

		// The number of ports a family has: the length of a list arg or the value of an integer one, plus the offset, else the default.
		int familyCount(const PortFamily& family, const nlohmann::json& args)
		{
			for (const std::string& key : { family.countKey, family.countFallbackKey })
			{
				const auto found = key.empty() ? args.end() : args.find(key);
				if (found == args.end())
				{
					continue;
				}
				if (found->is_array())
				{
					return static_cast<int>(found->size()) + family.countOffset;
				}
				if (found->is_number_integer())
				{
					return found->get<int>() + family.countOffset;
				}
			}
			return family.countDefault + family.countOffset;
		}
	}

	std::vector<Port> portsFor(const std::string& moduleType, const nlohmann::json& args)
	{
		std::vector<Port> ports;
		const ModuleSchema* pSchema = find(moduleType);
		if (pSchema == nullptr)
		{
			return ports;
		}
		const nlohmann::json& given = args.is_object() ? args : nlohmann::json::object();
		for (const PortDef& def : pSchema->ports)
		{
			if (allPresent(given, def.needs) && nonePresent(given, def.without))
			{
				ports.push_back(Port{ def.name, def.side, def.role, def.tag, def.matrixOnly, def.owned });
			}
		}
		for (const PortFamily& group : pSchema->families)
		{
			if (!allPresent(given, group.needs) || !nonePresent(given, group.without))
			{
				continue;
			}
			for (int n = 0; n < familyCount(group, given); ++n)
			{
				ports.push_back(Port{ group.prefix + std::to_string(n), group.side, group.role, group.tag + " " + std::to_string(n), false });
			}
		}
		std::stable_sort(ports.begin(), ports.end(), [](const Port& a, const Port& b)
		{
			return a.side < b.side;
		});
		return ports;
	}

	bool checkInterface(const std::string& moduleType, const nlohmann::json& args, const std::vector<std::string>& plugNames,
		const std::vector<std::string>& socketNames, const std::string& where, ValidationReport& report)
	{
		const ModuleSchema* pSchema = find(moduleType);
		if (pSchema == nullptr)
		{
			return true;
		}
		const std::vector<Port> declared = portsFor(moduleType, args);
		bool matches = true;
		const auto compare = [&](PortSide side, const std::vector<std::string>& built, const char* label)
		{
			std::vector<std::string> expected;
			for (const Port& port : declared)
			{
				if (port.side == side)
				{
					expected.push_back(port.name);
				}
			}
			const auto missing = [](const std::vector<std::string>& from, const std::vector<std::string>& other)
			{
				std::string names;
				for (const std::string& name : from)
				{
					if (std::find(other.begin(), other.end(), name) == other.end())
					{
						names += (names.empty() ? "" : ", ") + name;
					}
				}
				return names;
			};
			const std::string notBuilt = missing(expected, built);
			// A module whose sockets depend on the skeleton lists only the ones always there, so the built list may hold more.
			const std::string notDeclared = pSchema->portsComplete || side == PortSide::Plug ? missing(built, expected) : std::string();
			if (!notBuilt.empty() || !notDeclared.empty())
			{
				matches = false;
				report.addError(where, std::string("internal error: the ") + moduleType + " schema's " + label + " differ from the module's"
					+ (notBuilt.empty() ? "" : " (declared but not built: " + notBuilt + ")") + (notDeclared.empty() ? "" : " (built but not declared: " + notDeclared + ")"));
			}
		};
		compare(PortSide::Plug, plugNames, "child plugs");
		compare(PortSide::Socket, socketNames, "sockets");
		return matches;
	}

	nlohmann::json portsToJson(const std::string& moduleType, const nlohmann::json& args)
	{
		nlohmann::json list = nlohmann::json::array();
		for (const Port& port : portsFor(moduleType, args))
		{
			nlohmann::json entry = { { "name", port.name }, { "side", port.side == PortSide::Plug ? "plug" : "socket" }, { "role", port.role },
				{ "tag", port.tag }, { "matrixOnly", port.matrixOnly } };
			if (!port.owned.empty())
			{
				entry["owned"] = port.owned;
			}
			list.push_back(entry);
		}
		return list;
	}

	nlohmann::json toJson()
	{
		nlohmann::json result = nlohmann::json::object();
		for (const ModuleSchema& schema : all())
		{
			nlohmann::json argList = nlohmann::json::array();
			for (const ArgDef& def : schema.args)
			{
				nlohmann::json entry = nlohmann::json::object();
				entry["key"] = def.key;
				entry["kind"] = kindName(def.kind);
				entry["required"] = def.required;
				if (!def.defaultValue.is_null())
				{
					entry["default"] = def.defaultValue;
				}
				if (def.minimum)
				{
					entry["minimum"] = *def.minimum;
				}
				if (def.maximum)
				{
					entry["maximum"] = *def.maximum;
				}
				if (!def.rangesWhenPresent.empty())
				{
					nlohmann::json ranges = nlohmann::json::array();
					for (const ArgRange& range : def.rangesWhenPresent)
					{
						nlohmann::json when = rangeToJson(range.minimum, range.maximum);
						when["whenPresent"] = range.whenPresent;
						ranges.push_back(when);
					}
					entry["rangesWhenPresent"] = ranges;
				}
				if (!def.choices.empty())
				{
					entry["choices"] = def.choices;
				}
				if (!def.needsAny.empty())
				{
					entry["needsAny"] = def.needsAny;
				}
				if (!def.forbiddenWith.empty())
				{
					entry["forbiddenWith"] = def.forbiddenWith;
				}
				if (!def.tip.empty())
				{
					entry["tip"] = def.tip;
				}
				argList.push_back(entry);
			}
			result[schema.moduleType] = { { "args", argList }, { "portsComplete", schema.portsComplete } };
		}
		return result;
	}
}
