#include "maya/commands/GuideCmds.h"
#include "core/Constants.h"
#include "core/GuideBuild.h"
#include "core/GuideCurve.h"
#include "core/GuideFile.h"
#include "core/GuideSolve.h"
#include "core/NamingConvention.h"
#include "core/RigTemplateValidation.h"
#include "maya/shared/GuideScene.h"
#include "maya/shared/JointMarkupScene.h"
#include "maya/shared/MarkerScene.h"
#include "maya/shared/SkeletonScene.h"

#include <nlohmann/json.hpp>

#include <algorithm>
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
#include <maya/MPxTransform.h>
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
	constexpr const char* kStartIndexFlag{ "-startIndex" };
	constexpr const char* kPlacementFlag{ "-placement" };
	constexpr const char* kShapeCountFlag{ "-shapeCount" };
	constexpr const char* kStretchFlag{ "-stretch" };
	constexpr const char* kSpacingFlag{ "-spacing" };
	constexpr const char* kFitFlag{ "-curveFit" };   // a long name needs four characters, so not -fit
	constexpr const char* kFootJointsFlag{ "-footJoints" };
	constexpr const char* kEndOrientFlag{ "-endOrient" };
	constexpr const char* kJointNamesFlag{ "-jointNames" };
	constexpr const char* kExportFlag{ "-export" };
	constexpr const char* kSkinFlag{ "-skin" };
	constexpr const char* kJointFlag{ "-joint" };
	constexpr const char* kMirrorFlag{ "-mirror" };
	constexpr const char* kDisplaySizeFlag{ "-displaySize" };
	constexpr const char* kFileFlag{ "-file" };
	constexpr const char* kGuidesFlag{ "-guides" };
	constexpr const char* kNamespaceFlag{ "-namespace" };
	constexpr const char* kRemoveUnguidedFlag{ "-removeUnguided" };
	constexpr const char* kQueryFlag{ "-query" };

	// The environment variable that names the presets folder, put there by RigModules.mod.
	constexpr const char* kPresetsFolderVariable{ "RIGMODULES_GUIDES" };

	// The step between a chain's default pins, and the length of a default limb, in scene units.
	constexpr double kPinSpacing{ GuideScene::DefaultPinSpacing };

	// A new curve chain's shape pins: enough for a bend, which two pins cannot make.
	constexpr int kDefaultShapeCount{ 3 };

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
			if (guide.placement == GuidePlacement::Curve)
			{
				// The shape pins span the same length the joints would: kPinSpacing per segment.
				const double span = kPinSpacing * (guide.jointCount - 1) / (guide.shapeCount - 1);
				for (int i = 0; i < guide.shapeCount; ++i)
				{
					matrices.push_back(translationArray(span * i, 0.0, 0.0));
				}
			}
			else
			{
				for (int i = 0; i < guide.jointCount; ++i)
				{
					matrices.push_back(translationArray(kPinSpacing * i, 0.0, 0.0));
				}
			}
			matrices.push_back(translationArray(0.0, 0.0, 0.0));
			// A joint's own roll pin starts at no offset from the shared one.
			for (int i = 0; guideHasJointRollPins(guide) && i < guide.jointCount; ++i)
			{
				matrices.push_back(translationArray(0.0, 0.0, 0.0));
			}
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
		case GuideKind::Aim:
			// The target ahead along X and the up pin above it, as the Aim module rests.
			matrices = { translationArray(0.0, 0.0, 0.0), translationArray(kPinSpacing, 0.0, 0.0), translationArray(0.0, 0.0, kPinSpacing) };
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

		if (guide.kind == GuideKind::Chain && guide.placement == GuidePlacement::Curve)
		{
			// A new curve guide keeps the segment lengths its default curve gives, so turning stretch off changes nothing.
			std::vector<VectorMath::Vec3> shape;
			for (int i = 0; i < guide.shapeCount; ++i)
			{
				const std::array<double, 16>& m = guide.pins[static_cast<std::size_t>(i)].matrix;
			shape.push_back({ m[12], m[13], m[14] });
			}
			guide.segmentLengths = GuideCurve::evenSegmentLengths(shape, guide.fit, guide.jointCount);
		}
	}

	bool parseKind(const std::string& text, GuideKind& outKind)
	{
		for (const GuideKind kind : { GuideKind::Point, GuideKind::Chain, GuideKind::Limb, GuideKind::Aim, GuideKind::Marker })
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
	CHECK_MSTATUS(syntax.addFlag("-si", kStartIndexFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-pm", kPlacementFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-sc", kShapeCountFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-st", kStretchFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-sp", kSpacingFlag, MSyntax::kString));
	CHECK_MSTATUS(syntax.addFlag("-cf", kFitFlag, MSyntax::kString));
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
		MGlobal::displayError(MString(aCommandString) + ": -kind '" + kindText + "' is not point, chain, limb, aim or marker.");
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
		if (argData.isFlagSet(kPlacementFlag))
		{
			MString placement;
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kPlacementFlag, 0, placement));
			if (placement == guidePlacementName(GuidePlacement::Curve))
			{
				guide.placement = GuidePlacement::Curve;
			}
			else if (placement != guidePlacementName(GuidePlacement::Pins))
			{
				MGlobal::displayError(MString(aCommandString) + ": -placement '" + placement + "' is not pins or curve.");
				return MStatus::kInvalidParameter;
			}
		}
		const bool hasCurveFlag = argData.isFlagSet(kShapeCountFlag) || argData.isFlagSet(kStretchFlag) || argData.isFlagSet(kSpacingFlag) || argData.isFlagSet(kFitFlag);
		if (hasCurveFlag && guide.placement != GuidePlacement::Curve)
		{
			MGlobal::displayError(MString(aCommandString) + ": -shapeCount, -stretch, -spacing and -curveFit need -placement curve.");
			return MStatus::kInvalidParameter;
		}
		if (guide.placement == GuidePlacement::Curve)
		{
			guide.shapeCount = kDefaultShapeCount;
			if (argData.isFlagSet(kShapeCountFlag))
			{
				CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kShapeCountFlag, 0, guide.shapeCount));
			}
			if (argData.isFlagSet(kStretchFlag))
			{
				CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kStretchFlag, 0, guide.isStretched));
			}
			if (argData.isFlagSet(kSpacingFlag))
			{
				MString spacing;
				CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSpacingFlag, 0, spacing));
				if (spacing == guideSpacingName(GuideSpacing::Ends))
				{
					guide.spacing = GuideSpacing::Ends;
				}
				else if (spacing != guideSpacingName(GuideSpacing::Even))
				{
					MGlobal::displayError(MString(aCommandString) + ": -spacing '" + spacing + "' is not even or ends.");
					return MStatus::kInvalidParameter;
				}
			}
			if (argData.isFlagSet(kFitFlag))
			{
				MString fit;
				CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kFitFlag, 0, fit));
				if (fit == guideFitName(GuideFit::Cv))
				{
					guide.fit = GuideFit::Cv;
				}
				else if (fit != guideFitName(GuideFit::Through))
				{
					MGlobal::displayError(MString(aCommandString) + ": -curveFit '" + fit + "' is not through or cv.");
					return MStatus::kInvalidParameter;
				}
			}
			if (guide.shapeCount < 2 || guide.jointCount < 2)
			{
				MGlobal::displayError(MString(aCommandString) + ": a curve chain needs -shapeCount and -jointCount of at least 2.");
				return MStatus::kInvalidParameter;
			}
		}
		if (argData.isFlagSet(kPlanarFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kPlanarFlag, 0, guide.isPlanar));
		}
		if (argData.isFlagSet(kStartIndexFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kStartIndexFlag, 0, guide.startIndex));
			if (guide.startIndex < 0)
			{
				MGlobal::displayError(MString(aCommandString) + ": -startIndex must be 0 or more.");
				return MStatus::kInvalidParameter;
			}
			// Two chains of one run of joints (a ribbon's halves) need two guide names, so the guide's own number is its start index.
			std::string number = std::to_string(guide.startIndex);
			if (number.size() < 2)
			{
				number.insert(0, "0");
			}
			guide.name = std::string(baseName.asChar()) + "_" + number + "_" + NamingConvention::sideToken(guide.side) + "_GDE";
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
	}
	if (guide.kind == GuideKind::Limb || guide.kind == GuideKind::Aim)
	{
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
	double displaySize = GuideScene::displaySize();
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
		if (!GuideScene::findSocketByName(parent.asChar(), oUnder, isUnderEnd, error))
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

// fitRigGuideLengths -----------------------------------------------------------------------------
const char* FitRigGuideLengthsCmd::aCommandString = "fitRigGuideLengths";

void* FitRigGuideLengthsCmd::creator()
{
	return new FitRigGuideLengthsCmd();
}

bool FitRigGuideLengthsCmd::isUndoable() const
{
	return true;
}

MSyntax FitRigGuideLengthsCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus FitRigGuideLengthsCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	const int jointCount = MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::JointCount, false).asInt();
	const std::vector<double> lengths = GuideScene::evenSegmentLengths(oGuideNode, jointCount);
	if (lengths.empty())
	{
		MGlobal::displayError(MString(aCommandString) + ": '" + objects[0] + "' is not a curve chain.");
		return MStatus::kInvalidParameter;
	}

	const MPlug pLengths = MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::SegmentLengths, false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(fDgMod.newPlugValueString(pLengths, guideSegmentLengthsText(lengths).c_str()));
	CHECK_MSTATUS_AND_RETURN_IT(fDgMod.doIt());
	setResult(MDoubleArray(lengths.data(), static_cast<unsigned int>(lengths.size())));
	return MStatus::kSuccess;
}

MStatus FitRigGuideLengthsCmd::redoIt()
{
	return fDgMod.doIt();
}

MStatus FitRigGuideLengthsCmd::undoIt()
{
	return fDgMod.undoIt();
}

// setRigGuideJointFlags ---------------------------------------------------------------------------
const char* SetRigGuideJointFlagsCmd::aCommandString = "setRigGuideJointFlags";

void* SetRigGuideJointFlagsCmd::creator()
{
	return new SetRigGuideJointFlagsCmd();
}

bool SetRigGuideJointFlagsCmd::isUndoable() const
{
	return true;
}

MSyntax SetRigGuideJointFlagsCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	CHECK_MSTATUS(syntax.addFlag("-j", kJointFlag, MSyntax::kLong));
	CHECK_MSTATUS(syntax.addFlag("-ex", kExportFlag, MSyntax::kBoolean));
	CHECK_MSTATUS(syntax.addFlag("-sk", kSkinFlag, MSyntax::kBoolean));
	return syntax;
}

MStatus SetRigGuideJointFlagsCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	if (!argData.isFlagSet(kJointFlag))
	{
		MGlobal::displayError(MString(aCommandString) + " needs " + kJointFlag + ".");
		return MStatus::kInvalidParameter;
	}
	int joint = 0;
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kJointFlag, 0, joint));
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	if (GuideScene::isFollower(oGuideNode))
	{
		MGlobal::displayError(MString(aCommandString) + ": '" + objects[0] + "' follows its Left guide. Set the flags on the Left guide.");
		return MStatus::kInvalidParameter;
	}
	GuideSet set;
	ValidationReport report;
	if (GuideScene::readGuides(set, report) != MStatus::kSuccess)
	{
		MGlobal::displayError(MString(aCommandString) + ": the guides in the scene cannot be read.");
		return MStatus::kFailure;
	}
	const int guideIndex = findGuide(set, objects[0].asChar());
	const int jointCount = guideIndex < 0 ? 0 : guideJointCount(set.guides[static_cast<std::size_t>(guideIndex)]);
	if (joint < 0 || joint >= jointCount)
	{
		MGlobal::displayError(MString(aCommandString) + ": '" + objects[0] + "' makes " + std::to_string(jointCount).c_str() + " joints, so joint " + std::to_string(joint).c_str() + " is not one.");
		return MStatus::kInvalidParameter;
	}

	std::vector<GuideJointFlags> flags = set.guides[static_cast<std::size_t>(guideIndex)].jointFlags;
	flags.erase(std::remove_if(flags.begin(), flags.end(), [joint](const GuideJointFlags& entry)
	{
		return entry.joint == joint;
	}), flags.end());
	// With neither flag the joint goes back to what its role gives.
	if (argData.isFlagSet(kExportFlag) || argData.isFlagSet(kSkinFlag))
	{
		GuideJointFlags entry;
		entry.joint = joint;
		bool value = false;
		if (argData.isFlagSet(kExportFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kExportFlag, 0, value));
			entry.isExported = value;
		}
		if (argData.isFlagSet(kSkinFlag))
		{
			CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kSkinFlag, 0, value));
			entry.isSkinned = value;
		}
		flags.push_back(entry);
	}
	std::sort(flags.begin(), flags.end(), [](const GuideJointFlags& a, const GuideJointFlags& b)
	{
		return a.joint < b.joint;
	});

	const MPlug pFlags = MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::JointFlags, false, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const std::string text = guideJointFlagsText(flags);
	CHECK_MSTATUS_AND_RETURN_IT(fDgMod.newPlugValueString(pFlags, text.c_str()));
	CHECK_MSTATUS_AND_RETURN_IT(fDgMod.doIt());
	setResult(MString(text.c_str()));
	return MStatus::kSuccess;
}

MStatus SetRigGuideJointFlagsCmd::redoIt()
{
	return fDgMod.doIt();
}

MStatus SetRigGuideJointFlagsCmd::undoIt()
{
	return fDgMod.undoIt();
}

// setRigGuideDisplaySize --------------------------------------------------------------------------
const char* SetRigGuideDisplaySizeCmd::aCommandString = "setRigGuideDisplaySize";

void* SetRigGuideDisplaySizeCmd::creator()
{
	return new SetRigGuideDisplaySizeCmd();
}

bool SetRigGuideDisplaySizeCmd::isUndoable() const
{
	return fChanged;
}

MSyntax SetRigGuideDisplaySizeCmd::newSyntax()
{
	MSyntax syntax;
	CHECK_MSTATUS(syntax.addFlag("-ds", kDisplaySizeFlag, MSyntax::kDouble));
	return syntax;
}

MStatus SetRigGuideDisplaySizeCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	// With no flag it only reports the size the guides have.
	if (argData.isFlagSet(kDisplaySizeFlag))
	{
		double size = 0.0;
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kDisplaySizeFlag, 0, size));
		std::string error;
		if (!GuideScene::setDisplaySize(size, fDagMod, error))
		{
			MGlobal::displayError(MString(aCommandString) + ": " + error.c_str() + ".");
			return MStatus::kInvalidParameter;
		}
		CHECK_MSTATUS_AND_RETURN_IT(fDagMod.doIt());
		fChanged = true;
	}
	setResult(GuideScene::displaySize());
	return MStatus::kSuccess;
}

MStatus SetRigGuideDisplaySizeCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus SetRigGuideDisplaySizeCmd::undoIt()
{
	return fDagMod.undoIt();
}

// setRigGuideJointCount, insertRigGuidePin and removeRigGuidePin ---------------------------------
namespace
{
	constexpr const char* kIndexFlag{ "-index" };

	MSyntax newResizeSyntax(const char* shortName, const char* longName)
	{
		MSyntax syntax;
		syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
		syntax.useSelectionAsDefault(false);
		CHECK_MSTATUS(syntax.addFlag(shortName, longName, MSyntax::kLong));
		return syntax;
	}
}

bool RigGuideResizeCmd::isUndoable() const
{
	return !fIsNoop;
}

bool RigGuideResizeCmd::isNoop(const MObject&, int) const
{
	return false;
}

MStatus RigGuideResizeCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + commandName() + " arguments.");
		return status;
	}
	if (!argData.isFlagSet(valueFlag()))
	{
		MGlobal::displayError(MString(commandName()) + " needs " + valueFlag() + ".");
		return MStatus::kInvalidParameter;
	}
	int value = 0;
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(valueFlag(), 0, value));
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(commandName()) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}

	if (isNoop(oGuideNode, value))
	{
		fIsNoop = true;
		setResult(MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::JointCount, false).asInt());
		return MStatus::kSuccess;
	}

	std::string error;
	if (!resize(oGuideNode, value, fDagMod, error))
	{
		MGlobal::displayError(MString(commandName()) + ": " + error.c_str() + ".");
		return MStatus::kFailure;
	}
	setResult(MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::JointCount, false).asInt());
	return MStatus::kSuccess;
}

MStatus RigGuideResizeCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus RigGuideResizeCmd::undoIt()
{
	return fDagMod.undoIt();
}

const char* SetRigGuideJointCountCmd::aCommandString = "setRigGuideJointCount";

void* SetRigGuideJointCountCmd::creator()
{
	return new SetRigGuideJointCountCmd();
}

MSyntax SetRigGuideJointCountCmd::newSyntax()
{
	return newResizeSyntax("-jc", kJointCountFlag);
}

const char* SetRigGuideJointCountCmd::commandName() const
{
	return aCommandString;
}

const char* SetRigGuideJointCountCmd::valueFlag() const
{
	return kJointCountFlag;
}

bool SetRigGuideJointCountCmd::isNoop(const MObject& oGuideNode, int value) const
{
	const MFnDependencyNode fnGuide(oGuideNode);
	const int existing = GuideScene::socketCount(oGuideNode);
	return existing == value && fnGuide.findPlug(GuideNodeAttr::JointCount, false).asInt() == value;
}

bool SetRigGuideJointCountCmd::resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const
{
	return GuideScene::setJointCount(oGuideNode, value, dagMod, outError);
}

const char* InsertRigGuidePinCmd::aCommandString = "insertRigGuidePin";

void* InsertRigGuidePinCmd::creator()
{
	return new InsertRigGuidePinCmd();
}

MSyntax InsertRigGuidePinCmd::newSyntax()
{
	return newResizeSyntax("-i", kIndexFlag);
}

const char* InsertRigGuidePinCmd::commandName() const
{
	return aCommandString;
}

const char* InsertRigGuidePinCmd::valueFlag() const
{
	return kIndexFlag;
}

bool InsertRigGuidePinCmd::resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const
{
	return GuideScene::insertPin(oGuideNode, value, dagMod, outError);
}

const char* RemoveRigGuidePinCmd::aCommandString = "removeRigGuidePin";

void* RemoveRigGuidePinCmd::creator()
{
	return new RemoveRigGuidePinCmd();
}

MSyntax RemoveRigGuidePinCmd::newSyntax()
{
	return newResizeSyntax("-i", kIndexFlag);
}

const char* RemoveRigGuidePinCmd::commandName() const
{
	return aCommandString;
}

const char* RemoveRigGuidePinCmd::valueFlag() const
{
	return kIndexFlag;
}

bool RemoveRigGuidePinCmd::resize(const MObject& oGuideNode, int value, MDagModifier& dagMod, std::string& outError) const
{
	return GuideScene::removePin(oGuideNode, value, dagMod, outError);
}

// setRigGuideMirror ------------------------------------------------------------------------------
const char* SetRigGuideMirrorCmd::aCommandString = "setRigGuideMirror";

void* SetRigGuideMirrorCmd::creator()
{
	return new SetRigGuideMirrorCmd();
}

bool SetRigGuideMirrorCmd::isUndoable() const
{
	return true;
}

MSyntax SetRigGuideMirrorCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	CHECK_MSTATUS(syntax.addFlag("-m", kMirrorFlag, MSyntax::kBoolean));
	return syntax;
}

MStatus SetRigGuideMirrorCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	if (!argData.isFlagSet(kMirrorFlag))
	{
		MGlobal::displayError(MString(aCommandString) + " needs " + kMirrorFlag + ".");
		return MStatus::kInvalidParameter;
	}
	bool isMirrored = false;
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kMirrorFlag, 0, isMirrored));
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	std::string error;
	if (!GuideScene::setMirror(oGuideNode, isMirrored, fDagMod, error))
	{
		MGlobal::displayError(MString(aCommandString) + ": " + error.c_str() + ".");
		return MStatus::kFailure;
	}
	const std::string guideName = MFnDependencyNode(oGuideNode).findPlug(GuideNodeAttr::GuideName, false).asString().asChar();
	const std::string otherName = guideMirrorName(guideName);
	setResult(MString((otherName.find("_R_") != std::string::npos ? otherName : guideName).c_str()));
	return MStatus::kSuccess;
}

MStatus SetRigGuideMirrorCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus SetRigGuideMirrorCmd::undoIt()
{
	return fDagMod.undoIt();
}

// duplicateRigGuide ------------------------------------------------------------------------------
const char* DuplicateRigGuideCmd::aCommandString = "duplicateRigGuide";

void* DuplicateRigGuideCmd::creator()
{
	return new DuplicateRigGuideCmd();
}

bool DuplicateRigGuideCmd::isUndoable() const
{
	return true;
}

MSyntax DuplicateRigGuideCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	CHECK_MSTATUS(syntax.addFlag("-n", kNameFlag, MSyntax::kString));
	return syntax;
}

MStatus DuplicateRigGuideCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	MString newName;
	if (argData.isFlagSet(kNameFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kNameFlag, 0, newName));
	}
	std::vector<std::string> names;
	std::string error;
	if (!GuideScene::duplicateGuide(oGuideNode, newName.asChar(), fDagMod, names, error))
	{
		MGlobal::displayError(MString(aCommandString) + ": " + error.c_str() + ".");
		return MStatus::kFailure;
	}
	MStringArray result;
	for (const std::string& name : names)
	{
		result.append(name.c_str());
	}
	setResult(result);
	return MStatus::kSuccess;
}

MStatus DuplicateRigGuideCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus DuplicateRigGuideCmd::undoIt()
{
	return fDagMod.undoIt();
}

// renameRigGuide ---------------------------------------------------------------------------------
const char* RenameRigGuideCmd::aCommandString = "renameRigGuide";

void* RenameRigGuideCmd::creator()
{
	return new RenameRigGuideCmd();
}

bool RenameRigGuideCmd::isUndoable() const
{
	return true;
}

MSyntax RenameRigGuideCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	CHECK_MSTATUS(syntax.addFlag("-n", kNameFlag, MSyntax::kString));
	return syntax;
}

MStatus RenameRigGuideCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	if (!argData.isFlagSet(kNameFlag))
	{
		MGlobal::displayError(MString(aCommandString) + " needs " + kNameFlag + ".");
		return MStatus::kInvalidParameter;
	}
	MString newName;
	CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kNameFlag, 0, newName));
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	std::string error;
	if (!GuideScene::renameGuide(oGuideNode, newName.asChar(), fDagMod, error))
	{
		MGlobal::displayError(MString(aCommandString) + ": " + error.c_str() + ".");
		return MStatus::kFailure;
	}
	setResult(newName);
	return MStatus::kSuccess;
}

MStatus RenameRigGuideCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus RenameRigGuideCmd::undoIt()
{
	return fDagMod.undoIt();
}

// deleteRigGuide ---------------------------------------------------------------------------------
const char* DeleteRigGuideCmd::aCommandString = "deleteRigGuide";

void* DeleteRigGuideCmd::creator()
{
	return new DeleteRigGuideCmd();
}

bool DeleteRigGuideCmd::isUndoable() const
{
	return true;
}

MSyntax DeleteRigGuideCmd::newSyntax()
{
	MSyntax syntax;
	syntax.setObjectType(MSyntax::kStringObjects, 1, 1);
	syntax.useSelectionAsDefault(false);
	return syntax;
}

MStatus DeleteRigGuideCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	MStringArray objects;
	argData.getObjects(objects);
	const MObject oGuideNode = GuideScene::findGuideNode(objects[0].asChar());
	if (oGuideNode.isNull())
	{
		MGlobal::displayError(MString(aCommandString) + ": no guide named '" + objects[0] + "' is in the scene.");
		return MStatus::kInvalidParameter;
	}
	std::vector<std::string> names;
	std::string error;
	if (!GuideScene::deleteGuide(oGuideNode, fDagMod, names, error))
	{
		MGlobal::displayError(MString(aCommandString) + ": " + error.c_str() + ".");
		return MStatus::kFailure;
	}
	MStringArray result;
	for (const std::string& name : names)
	{
		result.append(name.c_str());
	}
	setResult(result);
	return MStatus::kSuccess;
}

MStatus DeleteRigGuideCmd::redoIt()
{
	return fDagMod.doIt();
}

MStatus DeleteRigGuideCmd::undoIt()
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
	CHECK_MSTATUS(syntax.addFlag("-g", kGuidesFlag, MSyntax::kString));
	syntax.makeFlagMultiUse(kGuidesFlag);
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

	// A preset is some of the guides. One whose parent is left out is written as a root, so the preset loads under any socket.
	std::vector<std::string> names;
	status = CommandUtils::readStringList(argData, kGuidesFlag, names);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	if (!names.empty())
	{
		GuideSet picked;
		if (!extractGuides(set, names, picked, report))
		{
			ReportUtils::displayReport(report);
			MGlobal::displayError(MString(aCommandString) + ": nothing was written.");
			return MStatus::kFailure;
		}
		set = std::move(picked);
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
	double displaySize = GuideScene::displaySize();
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
		if (!GuideScene::findSocketByName(parent.asChar(), oUnder, isUnderEnd, error))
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

// createRigSkeletonFromGuides and createRigMarkersFromGuides ---------------------------------------
namespace
{
	MSyntax newFromGuidesSyntax(bool hasDisplaySize)
	{
		MSyntax syntax;
		syntax.setObjectType(MSyntax::kStringObjects, 0, 1);
		CHECK_MSTATUS(syntax.addFlag("-ns", kNamespaceFlag, MSyntax::kString));
		CHECK_MSTATUS(syntax.addFlag("-ru", kRemoveUnguidedFlag, MSyntax::kBoolean));
		CHECK_MSTATUS(syntax.addFlag("-qy", kQueryFlag, MSyntax::kBoolean));
		if (hasDisplaySize)
		{
			CHECK_MSTATUS(syntax.addFlag("-ds", kDisplaySizeFlag, MSyntax::kDouble));
		}
		return syntax;
	}

	struct FromGuidesRequest
	{
		MString namespaceName;
		bool isQuery = false;
		bool removeUnguided = false;
	};

	bool readBoolFlag(const MArgDatabase& argData, const char* flag)
	{
		bool value = false;
		if (argData.isFlagSet(flag))
		{
			argData.getFlagArgument(flag, 0, value);
		}
		return value;
	}

	// The flags both commands share, and the optional object, which must be the set's root: the scene has one set.
	MStatus readFromGuidesRequest(const MArgDatabase& argData, const char* commandName, FromGuidesRequest& outRequest)
	{
		MStringArray objects;
		argData.getObjects(objects);
		if (objects.length() == 1 && objects[0] != GuideScene::SetRootName)
		{
			MGlobal::displayError(MString(commandName) + ": '" + objects[0] + "' is not the guide set's root, " + GuideScene::SetRootName + ".");
			return MStatus::kInvalidParameter;
		}
		CHECK_MSTATUS_AND_RETURN_IT(CommandUtils::readNamespace(argData, kNamespaceFlag, outRequest.namespaceName));
		outRequest.isQuery = readBoolFlag(argData, kQueryFlag);
		outRequest.removeUnguided = readBoolFlag(argData, kRemoveUnguidedFlag);
		return MStatus::kSuccess;
	}

	// Reads the scene's guides and makes what they describe. Every problem is displayed.
	MStatus buildFromScene(const char* commandName, GuideBuild::Built& outBuilt)
	{
		GuideSet set;
		ValidationReport report;
		// A Right guide that follows its Left one is built as the guide it would be on its own.
		const MStatus status = GuideScene::readGuides(set, report, true);
		if (status)
		{
			GuideBuild::build(set, outBuilt, report);
		}
		ReportUtils::displayReport(report);
		if (!status || report.hasErrors())
		{
			MGlobal::displayError(MString(commandName) + ": the guides can't make a skeleton, so nothing was changed.");
			return MStatus::kFailure;
		}
		return MStatus::kSuccess;
	}

	std::string changesJson(const GuideBuild::Changes& changes)
	{
		nlohmann::json report;
		report["created"] = changes.created;
		report["moved"] = changes.moved;
		report["changed"] = changes.changed;
		report["unguided"] = changes.unguided;
		return report.dump();
	}

	// What a create did, and what it left that no guide makes, so a hand edit is never lost without a word.
	void displayOutcome(const char* commandName, const GuideBuild::Changes& changes, bool removeUnguided)
	{
		const std::string summary = std::string(commandName) + ": " + std::to_string(changes.created.size()) + " created, "
			+ std::to_string(changes.moved.size()) + " moved, " + std::to_string(changes.changed.size()) + " changed.";
		MGlobal::displayInfo(summary.c_str());
		if (changes.unguided.empty())
		{
			return;
		}
		std::string names;
		for (const std::string& name : changes.unguided)
		{
			names += (names.empty() ? "" : ", ") + name;
		}
		const std::string warning = std::string(commandName) + ": " + (removeUnguided ? "deleted" : "left") + " the nodes no guide makes: " + names + ".";
		MGlobal::displayWarning(warning.c_str());
	}

	MStringArray partialNames(const MObjectArray& oNodes)
	{
		MStringArray names;
		for (unsigned int i = 0; i < oNodes.length(); ++i)
		{
			names.append(DagUtils::getPartialPathName(oNodes[i]));
		}
		return names;
	}
}

const char* CreateRigSkeletonFromGuidesCmd::aCommandString = "createRigSkeletonFromGuides";

void* CreateRigSkeletonFromGuidesCmd::creator()
{
	return new CreateRigSkeletonFromGuidesCmd();
}

bool CreateRigSkeletonFromGuidesCmd::isUndoable() const
{
	return !fIsQuery;
}

MSyntax CreateRigSkeletonFromGuidesCmd::newSyntax()
{
	return newFromGuidesSyntax(false);
}

MStatus CreateRigSkeletonFromGuidesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	FromGuidesRequest request;
	status = readFromGuidesRequest(argData, aCommandString, request);
	if (!status)
	{
		return status;
	}
	fNamespace = request.namespaceName;
	fIsQuery = request.isQuery;

	GuideBuild::Built built;
	status = buildFromScene(aCommandString, built);
	if (!status)
	{
		return status;
	}

	ValidationReport report;
	GuideBuild::Changes changes;
	if (fIsQuery)
	{
		SkeletonScene::compareToScene(built.skeleton, fNamespace, changes, report);
		ReportUtils::displayReport(report);
		if (report.hasErrors())
		{
			MGlobal::displayError(MString(aCommandString) + ": the guides can't make a skeleton in this namespace.");
			return MStatus::kFailure;
		}
		setResult(changesJson(changes).c_str());
		return MStatus::kSuccess;
	}

	MObjectArray oJoints;
	fCreatedNamespaces.captureBefore();
	{
		ScopedRigNamespace scopedNamespace(fNamespace);
		status = scopedNamespace.status();
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = SkeletonScene::updateSkeleton(built.skeleton, fNamespace, request.removeUnguided, fDagMod, oJoints, changes, report);
	}
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": the skeleton could not be made.");
		return MStatus::kFailure;
	}
	fCreatedNamespaces.recordCreated();
	displayOutcome(aCommandString, changes, request.removeUnguided);
	setResult(partialNames(oJoints));
	return MStatus::kSuccess;
}

MStatus CreateRigSkeletonFromGuidesCmd::redoIt()
{
	// Nodes are created relative to the current namespace, so the redo needs it current again.
	ScopedRigNamespace scopedNamespace(fNamespace);
	MStatus status = scopedNamespace.status();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return fDagMod.doIt();
}

MStatus CreateRigSkeletonFromGuidesCmd::undoIt()
{
	const MStatus status = fDagMod.undoIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	fCreatedNamespaces.removeCreated();
	return status;
}

const char* CreateRigMarkersFromGuidesCmd::aCommandString = "createRigMarkersFromGuides";

void* CreateRigMarkersFromGuidesCmd::creator()
{
	return new CreateRigMarkersFromGuidesCmd();
}

bool CreateRigMarkersFromGuidesCmd::isUndoable() const
{
	return !fIsQuery;
}

MSyntax CreateRigMarkersFromGuidesCmd::newSyntax()
{
	return newFromGuidesSyntax(true);
}

MStatus CreateRigMarkersFromGuidesCmd::doIt(const MArgList& args)
{
	MStatus status;
	MArgDatabase argData(syntax(), args, &status);
	if (!status)
	{
		MGlobal::displayError(MString("Error parsing ") + aCommandString + " arguments.");
		return status;
	}
	FromGuidesRequest request;
	status = readFromGuidesRequest(argData, aCommandString, request);
	if (!status)
	{
		return status;
	}
	fNamespace = request.namespaceName;
	fIsQuery = request.isQuery;
	double displaySize = MarkerScene::DefaultDisplaySize;
	if (argData.isFlagSet(kDisplaySizeFlag))
	{
		CHECK_MSTATUS_AND_RETURN_IT(argData.getFlagArgument(kDisplaySizeFlag, 0, displaySize));
		if (!(displaySize > 0.0))
		{
			MGlobal::displayError(MString(aCommandString) + ": displaySize must be more than 0.");
			return MStatus::kInvalidParameter;
		}
	}

	GuideBuild::Built built;
	status = buildFromScene(aCommandString, built);
	if (!status)
	{
		return status;
	}

	// The markers sit on the joints of the namespace, so those are read first: a joint that is missing fails the create.
	MarkedJointSet joints;
	ValidationReport report;
	JointMarkupScene::collectNamespaceJoints(DagUtils::toAbsoluteNamespace(fNamespace), joints, report);
	GuideBuild::Changes changes;
	if (fIsQuery)
	{
		if (!report.hasErrors())
		{
			MarkerScene::compareToScene(built.markers, joints, fNamespace, changes, report);
		}
		ReportUtils::displayReport(report);
		if (report.hasErrors())
		{
			MGlobal::displayError(MString(aCommandString) + ": the markers can't be made in this namespace.");
			return MStatus::kFailure;
		}
		setResult(changesJson(changes).c_str());
		return MStatus::kSuccess;
	}

	MObjectArray oNodes;
	fCreatedNamespaces.captureBefore();
	if (!report.hasErrors())
	{
		ScopedRigNamespace scopedNamespace(fNamespace);
		status = scopedNamespace.status();
		CHECK_MSTATUS_AND_RETURN_IT(status);
		status = MarkerScene::updateMarkerNodes(built.markers, joints, displaySize, fNamespace, request.removeUnguided, fDagMod, oNodes, changes, report);
	}
	else
	{
		status = MStatus::kFailure;
	}
	ReportUtils::displayReport(report);
	if (!status)
	{
		MGlobal::displayError(MString(aCommandString) + ": the markers could not be made. Make the skeleton first with createRigSkeletonFromGuides.");
		return MStatus::kFailure;
	}
	fCreatedNamespaces.recordCreated();
	displayOutcome(aCommandString, changes, request.removeUnguided);
	setResult(partialNames(oNodes));
	return MStatus::kSuccess;
}

MStatus CreateRigMarkersFromGuidesCmd::redoIt()
{
	ScopedRigNamespace scopedNamespace(fNamespace);
	MStatus status = scopedNamespace.status();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	return fDagMod.doIt();
}

MStatus CreateRigMarkersFromGuidesCmd::undoIt()
{
	const MStatus status = fDagMod.undoIt();
	CHECK_MSTATUS_AND_RETURN_IT(status);
	fCreatedNamespaces.removeCreated();
	return status;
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
		const MPlug pMatrix = MPlug(joints[i].node(), MPxTransform::matrix);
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
