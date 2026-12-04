#include "maya/commands/GuideCmds.h"
#include "core/Constants.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/NamingConvention.h"
#include "core/RigTemplateValidation.h"
#include "maya/shared/GuideScene.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

#include <maya/MArgDatabase.h>
#include <maya/MCommonSystemUtils.h>
#include <maya/MDagPath.h>
#include <maya/MDagPathArray.h>
#include <maya/MDoubleArray.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MGlobal.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MStringArray.h>

namespace
{
	// Code reads flags by long name only. Short names appear only in newSyntax().
	constexpr const char* kKindFlag{ "-kind" };
	constexpr const char* kNameFlag{ "-name" };
	constexpr const char* kSideFlag{ "-side" };
	constexpr const char* kJointCountFlag{ "-jointCount" };
	constexpr const char* kParentFlag{ "-parent" };
	constexpr const char* kPlanarFlag{ "-planar" };
	constexpr const char* kFootJointsFlag{ "-footJoints" };
	constexpr const char* kEndOrientFlag{ "-endOrient" };
	constexpr const char* kJointNamesFlag{ "-jointNames" };
	constexpr const char* kExportFlag{ "-export" };
	constexpr const char* kSkinFlag{ "-skin" };
	constexpr const char* kMirrorFlag{ "-mirror" };
	constexpr const char* kDisplaySizeFlag{ "-displaySize" };
	constexpr const char* kFileFlag{ "-file" };
	constexpr const char* kGuidesFlag{ "-guides" };

	// The environment variable that names the presets folder, put there by RigModules.mod.
	constexpr const char* kPresetsFolderVariable{ "RIGMODULES_GUIDES" };

	// The step between a chain's default pins, and the length of a default limb, in scene units.
	constexpr double kPinSpacing{ 5.0 };

	std::array<double, 16> frameArray(const VectorMath::Vec3& x, const VectorMath::Vec3& y, const VectorMath::Vec3& z, const VectorMath::Vec3& o)
	{
		return MathUtils::toArray(MathUtils::toMMatrix(VectorMath::makeFrame(x, y, z, o)));
	}

	std::array<double, 16> translationArray(double x, double y, double z)
	{
		return frameArray({ 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 }, { x, y, z });
	}

	// The default first pin's rotation about Z, which points the guide's X where its side needs it: up on a Center guide, so its
	// pins lie on X = 0, and outward on a Right one.
	std::array<double, 16> firstPinArray(const std::string& side)
	{
		const double degrees = side == SideNames::Center ? 90.0 : side == SideNames::Right ? 180.0 : 0.0;
		const double c = std::cos(VectorMath::toRadians(degrees));
		const double s = std::sin(VectorMath::toRadians(degrees));
		return frameArray({ c, s, 0.0 }, { -s, c, 0.0 }, { 0.0, 0.0, 1.0 }, { 0.0, 0.0, 0.0 });
	}

	// The pins a new guide starts with, relative to its first pin (design/skeleton-guides.md section 4): a chain along X with
	// a roll pin that turns nothing, a limb in the XY plane with its pole on the -Y side, one frame for a point or a marker.
	void addDefaultPins(Guide& guide)
	{
		std::vector<std::array<double, 16>> matrices;
		switch (guide.kind)
		{
		case GuideKind::Point:
		case GuideKind::Marker:
			matrices = { translationArray(0.0, 0.0, 0.0) };
			break;
		case GuideKind::Chain:
			for (int i = 0; i < guide.jointCount; ++i)
			{
				matrices.push_back(translationArray(kPinSpacing * i, 0.0, 0.0));
			}
			matrices.push_back(translationArray(0.0, 0.0, 0.0));
			break;
		case GuideKind::Limb:
			matrices = { translationArray(0.0, 0.0, 0.0), translationArray(kPinSpacing, -0.5, 0.0), translationArray(2.0 * kPinSpacing, 0.0, 0.0),
				translationArray(kPinSpacing, -kPinSpacing, 0.0) };
			if (guide.hasFootJoints)
			{
				matrices.push_back(translationArray(2.0 * kPinSpacing + 1.0, -1.5, 0.0));
				matrices.push_back(translationArray(2.0 * kPinSpacing + 2.5, -1.5, 0.0));
			}
			break;
		}

		const std::vector<std::string> names = guidePinNames(guide);
		guide.pins.clear();
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			GuidePin pin;
			pin.name = names[i];
			// The first pin sits at its parent's place and takes only the side's rotation: the layout above is its children's.
			pin.matrix = i == 0 ? firstPinArray(guide.side) : matrices[i];
			guide.pins.push_back(pin);
		}
	}

	bool parseKind(const std::string& text, GuideKind& outKind)
	{
		for (const GuideKind kind : { GuideKind::Point, GuideKind::Chain, GuideKind::Limb, GuideKind::Marker })
		{
			if (text == guideKindName(kind))
			{
				outKind = kind;
				return true;
			}
		}
		return false;
	}

	// The file a loadRigGuides call names: a path as it is, a bare name as a preset of the presets folder.
	MStatus resolveGuideFile(const MString& file, MString& outPath)
	{
		const std::string text = file.asChar();
		if (text.find_first_of("/\\.") != std::string::npos)
		{
			outPath = file;
			return MStatus::kSuccess;
		}
		const MString folder = MCommonSystemUtils::getEnv(kPresetsFolderVariable);
		if (folder.length() == 0)
		{
			MGlobal::displayError(MString("'") + file + "' is a preset name, and " + kPresetsFolderVariable + " names no presets folder. Give a path instead.");
			return MStatus::kFailure;
		}
		outPath = MString(folder) + "/" + file + ".json";
		return MStatus::kSuccess;
	}

	nlohmann::json parentJson(const std::optional<GuideParent>& parent)
	{
		if (!parent)
		{
			return nullptr;
		}
		return nlohmann::json::array({ parent->guide, parent->joint == kEndJoint ? nlohmann::json("end") : nlohmann::json(parent->joint) });
	}
}

// createRigGuide ---------------------------------------------------------------------------------
const char* CreateRigGuideCmd::aCommandString = "createRigGuide";

void* CreateRigGuideCmd::creator()
{
	return new CreateRigGuideCmd();
}

bool CreateRigGuideCmd::isUndoable() const
{
	return true;
}

MSyntax CreateRigGuideCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-k", kKindFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-n", kNameFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-sd", kSideFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-jc", kJointCountFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-p", kParentFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-pl", kPlanarFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-fj", kFootJointsFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-eo", kEndOrientFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-jn", kJointNamesFlag, MSyntax::kString));
	syntax.makeFlagMultiUse(kJointNamesFlag);
	CHECK_MSTATUS(syntax.addFlag("-ex", kExportFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-sk", kSkinFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-mi", kMirrorFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-ds", kDisplaySizeFlag, MSyntax::kDouble));
	return syntax;
}

MStatus CreateRigGuideCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MString kindText;
	MString baseName;
	if (!argData.isFlagSet(kKindFlag) || !argData.isFlagSet(kNameFlag))
	{
		MGlobal::displayError(MString(aCommandString) + " needs -kind and -name.");
		return MStatus::kInvalidParameter;
	}
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kKindFlag, 0, kindText));
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kNameFlag, 0, baseName));

	Guide guide;
	if (!parseKind(kindText.asChar(), guide.kind))
	{
		MGlobal::displayError(MString(aCommandString) + ": -kind '" + kindText + "' is not point, chain, limb or marker.");
		return MStatus::kInvalidParameter;
	}
	MString side = SideNames::Center;
	if (argData.isFlagSet(kSideFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSideFlag, 0, side));
	}
	guide.side = side.asChar();
	if (!NamingConvention::isValidBase(baseName.asChar()) || NamingConvention::sideToken(guide.side).empty())
	{
		MGlobal::displayError(MString(aCommandString) + ": -name must be camelCase with no underscore, and -side one of " + SideNames::Center + ", "
			+ SideNames::Left + " or " + SideNames::Right + ".");
		return MStatus::kInvalidParameter;
	}
	// The GDE token is not one of NamingConvention::Kind yet, so the name is put together here.
	guide.name = std::string(baseName.asChar()) + "_00_" + NamingConvention::sideToken(guide.side) + "_GDE";

	if (guide.kind == GuideKind::Chain)
	{
		int jointCount = 0;
		if (!argData.isFlagSet(kJointCountFlag))
		{
			MGlobal::displayError(MString(aCommandString) + ": a chain needs -jointCount.");
			return MStatus::kInvalidParameter;
		}
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kJointCountFlag, 0, jointCount));
		guide.jointCount = jointCount;
		if (argData.isFlagSet(kPlanarFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kPlanarFlag, 0, guide.isPlanar));
		}
	}
	if (guide.kind == GuideKind::Limb)
	{
		if (argData.isFlagSet(kFootJointsFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kFootJointsFlag, 0, guide.hasFootJoints));
		}
		if (argData.isFlagSet(kEndOrientFlag))
		{
			MString endOrient;
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kEndOrientFlag, 0, endOrient));
			if (endOrient == guideEndOrientName(GuideEndOrient::Pin))
			{
				guide.endOrient = GuideEndOrient::Pin;
			}
			else if (endOrient != guideEndOrientName(GuideEndOrient::Plane))
			{
				MGlobal::displayError(MString(aCommandString) + ": -endOrient '" + endOrient + "' is not plane or pin.");
				return MStatus::kInvalidParameter;
			}
		}
		status = CommandUtils::readStringList(argData, kJointNamesFlag, guide.jointNames);
		CHECK_MSTATUS_AND_RETURN_IT(status);
	}
	guide.isExported = guide.kind != GuideKind::Marker;
	if (argData.isFlagSet(kExportFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kExportFlag, 0, guide.isExported));
	}
	if (argData.isFlagSet(kSkinFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSkinFlag, 0, guide.isSkinned));
	}
	if (argData.isFlagSet(kMirrorFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kMirrorFlag, 0, guide.isMirrored));
	}
	double displaySize = GuideScene::DefaultDisplaySize;
	if (argData.isFlagSet(kDisplaySizeFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kDisplaySizeFlag, 0, displaySize));
		if (!(displaySize > 0.0))
		{
			MGlobal::displayError(MString(aCommandString) + ": displaySize must be more than 0.");
			return MStatus::kInvalidParameter;
		}
	}

	MObject oUnder;
	bool isUnderEnd = false;
	if (argData.isFlagSet(kParentFlag))
	{
		MString parent;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kParentFlag, 0, parent));
		std::string error;
		if (!GuideScene::findAnchorByName(parent.asChar(), oUnder, isUnderEnd, error))
		{
			MGlobal::displayError(MString(aCommandString) + ": -parent: " + error.c_str() + ".");
			return MStatus::kFailure;
		}
	}
	if (guide.kind != GuideKind::Chain)
	{
		guide.jointCount = 0;
	}
	addDefaultPins(guide);

	GuideSet set;
	set.guides.push_back(guide);
	ValidationReport report;
	MObjectArray oFirstPins;
	status = GuideScene::createGuides(set, oUnder, isUnderEnd, displaySize, fDagMod, oFirstPins, report);
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": nothing was created.");
		return MStatus::kFailure;
	}
	setResult(DagUtils::getPartialPathName(oFirstPins[0]));
	return MStatus::kSuccess;
}

MStatus CreateRigGuideCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus CreateRigGuideCmd::undoIt()
{
	return fDagMod.undoIt();
}

// saveRigGuides ----------------------------------------------------------------------------------
const char* SaveRigGuidesCmd::aCommandString = "saveRigGuides";

void* SaveRigGuidesCmd::creator()
{
	return new SaveRigGuidesCmd();
}

bool SaveRigGuidesCmd::isUndoable() const
{
	return false;
}

MSyntax SaveRigGuidesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-f", kFileFlag, MSyntax::kString));
	return syntax;
}

MStatus SaveRigGuidesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	MString path;
	status = CommandUtils::readFilePath(argData, kFileFlag, aCommandString, path);
	if (!status)
	{
		return status;
	}

	GuideSet set;
	ValidationReport report;
	status = GuideScene::readGuides(set, report);
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": nothing was written.");
		return MStatus::kFailure;
	}

	status = CommandUtils::writeTextFile(path, "guides", serializeGuides(set));
	if (!status)
	{
		return status;
	}
	setResult(static_cast<int>(set.guides.size()));
	return MStatus::kSuccess;
}

// loadRigGuides ----------------------------------------------------------------------------------
const char* LoadRigGuidesCmd::aCommandString = "loadRigGuides";

void* LoadRigGuidesCmd::creator()
{
	return new LoadRigGuidesCmd();
}

bool LoadRigGuidesCmd::isUndoable() const
{
	return true;
}

MSyntax LoadRigGuidesCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-f", kFileFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-g", kGuidesFlag, MSyntax::kString));
	syntax.makeFlagMultiUse(kGuidesFlag);
	CHECK_MSTATUS(syntax.addFlag("-p", kParentFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-ds", kDisplaySizeFlag, MSyntax::kDouble));
	return syntax;
}

MStatus LoadRigGuidesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}

	MString file;
	status = CommandUtils::readFilePath(argData, kFileFlag, aCommandString, file);
	if (!status)
	{
		return status;
	}
	MString path;
	status = resolveGuideFile(file, path);
	if (!status)
	{
		return status;
	}
	double displaySize = GuideScene::DefaultDisplaySize;
	if (argData.isFlagSet(kDisplaySizeFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kDisplaySizeFlag, 0, displaySize));
		if (!(displaySize > 0.0))
		{
			MGlobal::displayError(MString(aCommandString) + ": displaySize must be more than 0.");
			return MStatus::kInvalidParameter;
		}
	}

	std::string text;
	status = CommandUtils::readTextFile(path, "guides", text);
	if (!status)
	{
		return status;
	}

	// Validate the whole file, and the picked part of it, before creating anything, so a bad file changes nothing.
	GuideSet fileSet;
	ValidationReport report;
	deserializeGuides(text, fileSet, report);
	std::vector<std::string> names;
	status = CommandUtils::readStringList(argData, kGuidesFlag, names);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	GuideSet set = fileSet;
	if (!report.hasErrors() && !names.empty())
	{
		extractGuides(fileSet, names, set, report);
	}
	if (report.hasErrors())
	{
		ReportUtils::displayReport(report);
		MGlobal::displayError(MString("The guides file failed validation, so nothing was loaded: ") + path);
		return MStatus::kFailure;
	}

	MObject oUnder;
	bool isUnderEnd = false;
	if (argData.isFlagSet(kParentFlag))
	{
		MString parent;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kParentFlag, 0, parent));
		std::string error;
		if (!GuideScene::findAnchorByName(parent.asChar(), oUnder, isUnderEnd, error))
		{
			MGlobal::displayError(MString(aCommandString) + ": -parent: " + error.c_str() + ".");
			return MStatus::kFailure;
		}
	}

	MObjectArray oFirstPins;
	status = GuideScene::createGuides(set, oUnder, isUnderEnd, displaySize, fDagMod, oFirstPins, report);
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString("The guides could not be created, so nothing was loaded: ") + path);
		return MStatus::kFailure;
	}

	MStringArray pinNames;
	for (unsigned int i = 0; i < oFirstPins.length(); ++i)
	{
		pinNames.append(DagUtils::getPartialPathName(oFirstPins[i]));
	}
	setResult(pinNames);
	return MStatus::kSuccess;
}

MStatus LoadRigGuidesCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus LoadRigGuidesCmd::undoIt()
{
	return fDagMod.undoIt();
}

// getRigGuides -----------------------------------------------------------------------------------
const char* GetRigGuidesCmd::aCommandString = "getRigGuides";

void* GetRigGuidesCmd::creator()
{
	return new GetRigGuidesCmd();
}

bool GetRigGuidesCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigGuidesCmd::newSyntax()
{
	return MSyntax();
}

MStatus GetRigGuidesCmd::doIt(const MArgList&)
{
	GuideSet set;
	ValidationReport report;
	const MStatus status = GuideScene::readGuides(set, report);
	// A warning of the scene's shape is shown here. The solve's own warnings are in each guide's "warnings".
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": the guides in the scene cannot be read.");
		return MStatus::kFailure;
	}

	MStringArray result;
	for (const Guide& guide : set.guides)
	{
		nlohmann::json warnings = nlohmann::json::array();
		const MObject oNode = GuideScene::findGuideNode(guide.name);
		std::istringstream lines(MFnDependencyNode(oNode).findPlug(GuideNodeAttr::Warnings, false).asString().asChar());
		for (std::string line; std::getline(lines, line);)
		{
			warnings.push_back(line);
		}
		nlohmann::json entry;
		entry["name"] = guide.name;
		entry["node"] = GuideScene::solverNodeName(guide.name);
		entry["kind"] = guideKindName(guide.kind);
		entry["side"] = guide.side;
		entry["jointCount"] = guideJointCount(guide);
		entry["parent"] = parentJson(guide.parent);
		entry["warnings"] = warnings;
		result.append(entry.dump().c_str());
	}
	setResult(result);
	return MStatus::kSuccess;
}

// getRigJointPlanarity ---------------------------------------------------------------------------
const char* GetRigJointPlanarityCmd::aCommandString = "getRigJointPlanarity";

void* GetRigJointPlanarityCmd::creator()
{
	return new GetRigJointPlanarityCmd();
}

bool GetRigJointPlanarityCmd::isUndoable() const
{
	return false;
}

MSyntax GetRigJointPlanarityCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus GetRigJointPlanarityCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	MDagPathArray joints;
	status = CommandUtils::readJoints(argData, aCommandString, joints);
	if (!status)
	{
		return status;
	}

	MDoubleArray result;
	for (unsigned int i = 0; i < joints.length(); ++i)
	{
		const MPlug pMatrix = MFnDependencyNode(joints[i].node()).findPlug("matrix", false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		using namespace VectorMath;
		const Mat4 local = MathUtils::toMat4(DagUtils::getMatrixFromPlug(pMatrix));
		// Scale is not part of the question: only which way the three axes point.
		const Mat4 rotation = makeFrame(normalized(row(local, 0), { 1.0, 0.0, 0.0 }), normalized(row(local, 1), { 0.0, 1.0, 0.0 }),
			normalized(row(local, 2), { 0.0, 0.0, 1.0 }), { 0.0, 0.0, 0.0 });
		const GuideSolve::Planarity planarity = GuideSolve::planarity(rotation);
		result.append(planarity.xDegrees);
		result.append(planarity.yDegrees);
	}
	setResult(result);
	return MStatus::kSuccess;
}
