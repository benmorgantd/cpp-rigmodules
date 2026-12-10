#include "maya/nodes/RigDrawNode.h"
#include "core/Constants.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cstddef>

#include <maya/MDagPath.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnMatrixData.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnStringArrayData.h>
#include <maya/MFnTypedAttribute.h>
#include <maya/MIntArray.h>
#include <maya/MMatrix.h>
#include <maya/MPlug.h>
#include <maya/MStringArray.h>
#include <maya/MVector.h>
#include <maya/MVectorArray.h>

MTypeId RigDrawNode::id(0x002199);
MString RigDrawNode::drawDbClassification("drawdb/geometry/rigDraw");
MString RigDrawNode::drawRegistrantId("RigDrawNodePlugin");

MObject RigDrawNode::aFrameMatrix;
MObject RigDrawNode::aFrameWeight;
MObject RigDrawNode::aFrameLabel;
MObject RigDrawNode::aFrameParent;
MObject RigDrawNode::aFrameAxesOnly;
MObject RigDrawNode::aLineEnds;
MObject RigDrawNode::aLineColors;
MObject RigDrawNode::aPlanePoints;
MObject RigDrawNode::aPlaneSizes;
MObject RigDrawNode::aRingPoints;
MObject RigDrawNode::aRingColors;
MObject RigDrawNode::aShowAxes;
MObject RigDrawNode::aShowFills;
MObject RigDrawNode::aOpacity;
MObject RigDrawNode::aSize;

namespace
{
	// The sizes below are fractions of the node's size, which is an axis's length.
	constexpr double kSphereFraction{ 0.25 };
	constexpr double kBoneFraction{ 0.2 };
	constexpr double kRingFraction{ 0.6 };

	// A frame whose weight is 0 is drawn at this fraction of full, so a pose out of reach is still there to read.
	constexpr double kDimmestLevel{ 0.2 };

	// The pixel size of a frame's label. The smallest built-in font was hard to read beside a rig's controls.
	constexpr int kLabelFontSize{ 16 };

	const MColor kAxisColors[3]{ MColor(1.0f, 0.35f, 0.31f), MColor(0.34f, 0.84f, 0.42f), MColor(0.36f, 0.55f, 1.0f) };

	MColor withAlpha(MColor color, float alpha)
	{
		color.a = alpha;
		return color;
	}

	// A weighted frame's colour at its level: the colour darkens as well as fading, because a faded line over the viewport's grey
	// background reads as nearly the same colour at half and full weight.
	MColor atLevel(const MColor& color, float level)
	{
		return MColor(color.r * level, color.g * level, color.b * level, level);
	}

	// The plugs hold world space and the node sits anywhere, so every point goes through the inverse of the node's world
	// matrix. A length is a distance in the world, so it is divided by the scale that matrix carries.
	struct ToLocal
	{
		MMatrix inverse;
		double worldScale{ 1.0 };

		MPoint operator()(const MPoint& world) const
		{
			return world * inverse;
		}
	};
}

void* RigDrawNode::creator()
{
	return new RigDrawNode();
}

bool RigDrawNode::isBounded() const
{
	return false;
}

MStatus RigDrawNode::initialize()
{
	MStatus status;
	MFnMatrixAttribute mAttr;
	MFnNumericAttribute nAttr;
	MFnTypedAttribute tAttr;

	aFrameMatrix = mAttr.create(DrawNodeAttr::FrameMatrix, DrawNodeAttr::FrameMatrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setArray(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aFrameMatrix));

	const auto addTyped = [&](MObject& oAttr, const char* name, MFnData::Type type)
	{
		oAttr = tAttr.create(name, name, type, MObject::kNullObj, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		// What a guide's solver or a rig's debug code feeds in is rebuilt each time, so it is not saved with the scene.
		tAttr.setStorable(false);
		return addAttribute(oAttr);
	};
	aFrameWeight = nAttr.create(DrawNodeAttr::FrameWeight, DrawNodeAttr::FrameWeight, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setArray(true);
	nAttr.setStorable(false);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aFrameWeight));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aFrameLabel, DrawNodeAttr::FrameLabel, MFnData::kStringArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aFrameParent, GuideNodeAttr::FrameParent, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aFrameAxesOnly, GuideNodeAttr::FrameAxesOnly, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aLineEnds, GuideNodeAttr::LineEnds, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aLineColors, GuideNodeAttr::LineColors, MFnData::kVectorArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aPlanePoints, GuideNodeAttr::PlanePoints, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aPlaneSizes, GuideNodeAttr::PlaneSizes, MFnData::kIntArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aRingPoints, GuideNodeAttr::RingPoints, MFnData::kPointArray));
	CHECK_MSTATUS_AND_RETURN_IT(addTyped(aRingColors, GuideNodeAttr::RingColors, MFnData::kVectorArray));

	const auto addFlag = [&](MObject& oAttr, const char* name, bool defaultValue)
	{
		oAttr = nAttr.create(name, name, MFnNumericData::kBoolean, defaultValue, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		nAttr.setKeyable(false);
		nAttr.setChannelBox(true);
		return addAttribute(oAttr);
	};
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aShowAxes, DrawNodeAttr::ShowAxes, true));
	CHECK_MSTATUS_AND_RETURN_IT(addFlag(aShowFills, DrawNodeAttr::ShowFills, true));

	aOpacity = nAttr.create(DrawNodeAttr::Opacity, DrawNodeAttr::Opacity, MFnNumericData::kDouble, 0.6, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(0.0);
	nAttr.setMax(1.0);
	nAttr.setKeyable(false);
	nAttr.setChannelBox(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aOpacity));

	aSize = nAttr.create(DrawNodeAttr::Size, DrawNodeAttr::Size, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(0.0);
	nAttr.setKeyable(false);
	nAttr.setChannelBox(true);
	CHECK_MSTATUS_AND_RETURN_IT(addAttribute(aSize));

	// No attributeAffects: the node computes nothing, and the draw override reads the plugs each time it draws.
	return MStatus::kSuccess;
}

MHWRender::MPxDrawOverride* RigDrawOverride::Creator(const MObject& obj)
{
	return new RigDrawOverride(obj);
}

// Always dirty: the plugs are driven by a solver or by rig code, and a driven plug does not tell the override it changed. The
// cost is a read of a few small arrays per redraw, which for authoring and debug drawing is not worth a dirty callback.
RigDrawOverride::RigDrawOverride(const MObject& obj)
	: MHWRender::MPxDrawOverride(obj, nullptr, true)
{
}

MUserData* RigDrawOverride::prepareForDraw(
	const MDagPath& objPath,
	const MDagPath& cameraPath,
	const MHWRender::MFrameContext& frameContext,
	MUserData* oldData)
{
	RigDrawData* data = dynamic_cast<RigDrawData*>(oldData);
	if (data == nullptr)
	{
		data = new RigDrawData();
	}
	data->clear();

	const MObject oNode = objPath.node();
	const bool showAxes = MPlug(oNode, RigDrawNode::aShowAxes).asBool();
	const bool showFills = MPlug(oNode, RigDrawNode::aShowFills).asBool();
	data->opacity = static_cast<float>(MPlug(oNode, RigDrawNode::aOpacity).asDouble());
	const double size = MPlug(oNode, RigDrawNode::aSize).asDouble();

	ToLocal toLocal;
	const MMatrix mWorld = objPath.inclusiveMatrix();
	toLocal.inverse = mWorld.inverse();
	toLocal.worldScale = MVector(mWorld[0][0], mWorld[0][1], mWorld[0][2]).length();
	if (toLocal.worldScale < 1.0e-9)
	{
		toLocal.worldScale = 1.0;
	}
	data->sphereRadius = size * kSphereFraction / toLocal.worldScale;
	data->ringRadius = size * kRingFraction / toLocal.worldScale;
	data->jointColor = MColor(0.54f, 0.71f, 1.0f, 1.0f);

	// Frames: the world matrices through the plugs. A frame with no value stays the identity.
	const MPlug pFrames(oNode, RigDrawNode::aFrameMatrix);
	const MIntArray parents = ArrayDataUtils::getInts(MPlug(oNode, RigDrawNode::aFrameParent));
	const MIntArray axesOnly = ArrayDataUtils::getInts(MPlug(oNode, RigDrawNode::aFrameAxesOnly));
	std::vector<MMatrix> frames;
	for (unsigned int i = 0; i < pFrames.numElements(); ++i)
	{
		MStatus status;
		const MObject oMatrix = pFrames.elementByPhysicalIndex(i).asMObject();
		MFnMatrixData fnMatrix(oMatrix, &status);
		frames.push_back(status ? fnMatrix.matrix() : MMatrix());
	}
	const auto position = [](const MMatrix& mFrame)
	{
		return MPoint(mFrame[3][0], mFrame[3][1], mFrame[3][2]);
	};
	const auto axis = [](const MMatrix& mFrame, int row)
	{
		return MVector(mFrame[row][0], mFrame[row][1], mFrame[row][2]).normal();
	};

	// A frame's brightness (a frame with no weight is full) and label. A weight's logical index is the frame it belongs to.
	std::vector<float> levels(frames.size(), 1.0f);
	const MPlug pWeights(oNode, RigDrawNode::aFrameWeight);
	for (unsigned int w = 0; w < pWeights.numElements(); ++w)
	{
		const MPlug pWeight = pWeights.elementByPhysicalIndex(w);
		if (pWeight.logicalIndex() < levels.size())
		{
			const double weight = std::min(1.0, std::max(0.0, pWeight.asDouble()));
			levels[pWeight.logicalIndex()] = static_cast<float>(kDimmestLevel + (1.0 - kDimmestLevel) * weight);
		}
	}
	MStringArray labels;
	const MObject oLabels = MPlug(oNode, RigDrawNode::aFrameLabel).asMObject();
	if (oLabels.apiType() == MFn::kStringArrayData)
	{
		labels = MFnStringArrayData(oLabels).array();
	}

	for (unsigned int i = 0; i < frames.size(); ++i)
	{
		const MPoint origin = position(frames[i]);
		const int style = i < axesOnly.length() ? axesOnly[i] : DrawNodeAttr::FrameStyleJoint;
		if (i < labels.length() && labels[i].length() > 0)
		{
			data->labelPoints.push_back(toLocal(origin));
			data->labelTexts.push_back(labels[i]);
			data->labelAlphas.push_back(levels[i]);
		}
		if (style == DrawNodeAttr::FrameStyleBar)
		{
			// One line along the frame's Y: a value on a bar's track. Brighter and thicker than an axis so it reads at a distance.
			const MColor barColor = atLevel(MColor(1.0f, 0.85f, 0.3f), levels[i]);
			data->barPoints.append(toLocal(origin));
			data->barPoints.append(toLocal(origin + axis(frames[i], 1) * size));
			data->barColors.append(barColor);
			data->barColors.append(barColor);
			continue;
		}
		for (int a = 0; a < 3; ++a)
		{
			data->axisPoints.append(toLocal(origin));
			data->axisPoints.append(toLocal(origin + axis(frames[i], a) * size));
			// Opaque whatever the opacity: the solved joints' axes are what the guide is for, and opacity fades what surrounds them.
			// A frame with a weight is the exception: its brightness is the weight.
			data->axisColors.append(atLevel(kAxisColors[a], levels[i]));
			data->axisColors.append(atLevel(kAxisColors[a], levels[i]));
		}
		if (style != DrawNodeAttr::FrameStyleJoint)
		{
			continue;
		}
		data->spheres.push_back(toLocal(origin));

		// The bone is two flat triangles from the parent's position to this one, wide in the parent's Y and in its Z, so it
		// reads from any side.
		const int parent = i < parents.length() ? parents[i] : -1;
		if (parent < 0 || static_cast<std::size_t>(parent) >= frames.size())
		{
			continue;
		}
		const MPoint from = position(frames[static_cast<std::size_t>(parent)]);
		for (const int row : { 1, 2 })
		{
			const MVector wide = axis(frames[static_cast<std::size_t>(parent)], row) * (size * kBoneFraction);
			const MPoint left = toLocal(from + wide);
			const MPoint right = toLocal(from - wide);
			const MPoint tip = toLocal(origin);
			for (const MPoint& corner : { left, right, tip })
			{
				data->boneFills.append(corner);
			}
			for (const MPoint& end : { left, tip, right, tip, left, right })
			{
				data->boneEdges.append(end);
			}
		}
	}

	// Planes: each polygon as a fan from its first point, and its outline.
	if (showFills)
	{
		const MPointArray planePoints = ArrayDataUtils::getPoints(MPlug(oNode, RigDrawNode::aPlanePoints));
		const MIntArray planeSizes = ArrayDataUtils::getInts(MPlug(oNode, RigDrawNode::aPlaneSizes));
		unsigned int first = 0;
		for (unsigned int p = 0; p < planeSizes.length(); ++p)
		{
			const unsigned int count = static_cast<unsigned int>(planeSizes[p] < 0 ? 0 : planeSizes[p]);
			if (first + count > planePoints.length())
			{
				break;
			}
			for (unsigned int k = 1; k + 1 < count; ++k)
			{
				data->planeFills.append(toLocal(planePoints[first]));
				data->planeFills.append(toLocal(planePoints[first + k]));
				data->planeFills.append(toLocal(planePoints[first + k + 1]));
			}
			for (unsigned int k = 0; count > 1 && k < count; ++k)
			{
				data->planeEdges.append(toLocal(planePoints[first + k]));
				data->planeEdges.append(toLocal(planePoints[first + (k + 1) % count]));
			}
			first += count;
		}
	}

	// Lines and rings: a colour per segment and per ring. One short of colours takes the last one, none takes white.
	const MPointArray lineEnds = ArrayDataUtils::getPoints(MPlug(oNode, RigDrawNode::aLineEnds));
	const MVectorArray lineColors = ArrayDataUtils::getVectors(MPlug(oNode, RigDrawNode::aLineColors));
	for (unsigned int i = 0; i + 1 < lineEnds.length(); i += 2)
	{
		const unsigned int c = i / 2;
		const MVector rgb = c < lineColors.length() ? lineColors[c] : MVector(1.0, 1.0, 1.0);
		data->linePoints.append(toLocal(lineEnds[i]));
		data->linePoints.append(toLocal(lineEnds[i + 1]));
		data->lineColors.append(MColor(static_cast<float>(rgb.x), static_cast<float>(rgb.y), static_cast<float>(rgb.z), data->opacity));
		data->lineColors.append(MColor(static_cast<float>(rgb.x), static_cast<float>(rgb.y), static_cast<float>(rgb.z), data->opacity));
	}
	const MPointArray ringPoints = ArrayDataUtils::getPoints(MPlug(oNode, RigDrawNode::aRingPoints));
	const MVectorArray ringColors = ArrayDataUtils::getVectors(MPlug(oNode, RigDrawNode::aRingColors));
	for (unsigned int i = 0; i < ringPoints.length(); ++i)
	{
		const MVector rgb = i < ringColors.length() ? ringColors[i] : MVector(1.0, 1.0, 1.0);
		data->rings.push_back(toLocal(ringPoints[i]));
		data->ringColors.append(MColor(static_cast<float>(rgb.x), static_cast<float>(rgb.y), static_cast<float>(rgb.z), 1.0f));
	}

	if (!showAxes)
	{
		data->axisPoints.clear();
		data->axisColors.clear();
	}
	return data;
}

// Draws in the node's object space, which prepareForDraw put every point in. In front of meshes, so a skeleton inside a model
// shows, and never selectable.
void RigDrawOverride::addUIDrawables(
	const MDagPath& objPath,
	MHWRender::MUIDrawManager& drawManager,
	const MHWRender::MFrameContext& frameContext,
	const MUserData* data)
{
	const RigDrawData* pData = dynamic_cast<const RigDrawData*>(data);
	if (pData == nullptr)
	{
		return;
	}

	drawManager.beginDrawable(MHWRender::MUIDrawManager::kNonSelectable);
	drawManager.beginDrawInXray();
	drawManager.setDepthPriority(90);

	if (pData->planeFills.length() > 0)
	{
		// Light, so it does not hide the bones and frames behind it: the edge lines say which way the limb bends.
		drawManager.setColor(withAlpha(pData->jointColor, 0.12f * pData->opacity));
		drawManager.mesh(MHWRender::MUIDrawManager::kTriangles, pData->planeFills);
		drawManager.setColor(withAlpha(pData->jointColor, 1.0f * pData->opacity));
		drawManager.mesh(MHWRender::MUIDrawManager::kLines, pData->planeEdges);
	}
	if (pData->boneFills.length() > 0)
	{
		drawManager.setColor(withAlpha(pData->jointColor, 0.28f * pData->opacity));
		drawManager.mesh(MHWRender::MUIDrawManager::kTriangles, pData->boneFills);
		drawManager.setColor(withAlpha(pData->jointColor, 0.8f * pData->opacity));
		drawManager.mesh(MHWRender::MUIDrawManager::kLines, pData->boneEdges);
	}
	drawManager.setColor(withAlpha(pData->jointColor, 0.4f * pData->opacity));
	for (const MPoint& center : pData->spheres)
	{
		drawManager.sphere(center, pData->sphereRadius, true);
	}
	if (pData->axisPoints.length() > 0)
	{
		drawManager.setLineWidth(3.5f);
		drawManager.mesh(MHWRender::MUIDrawManager::kLines, pData->axisPoints, nullptr, &pData->axisColors);
	}
	if (pData->linePoints.length() > 0)
	{
		drawManager.setLineWidth(1.5f);
		drawManager.mesh(MHWRender::MUIDrawManager::kLines, pData->linePoints, nullptr, &pData->lineColors);
	}

	if (pData->barPoints.length() > 0)
	{
		drawManager.setLineWidth(5.0f);
		drawManager.mesh(MHWRender::MUIDrawManager::kLines, pData->barPoints, nullptr, &pData->barColors);
	}
	if (!pData->labelTexts.empty())
	{
		drawManager.setFontSize(kLabelFontSize);
		for (std::size_t i = 0; i < pData->labelTexts.size(); ++i)
		{
			drawManager.setColor(atLevel(MColor(1.0f, 1.0f, 1.0f), pData->labelAlphas[i]));
			drawManager.text(pData->labelPoints[i], pData->labelTexts[i], MHWRender::MUIDrawManager::kLeft);
		}
	}

	// A ring is a warning: full alpha whatever the opacity, so fading the guides never hides one.
	drawManager.setLineWidth(2.5f);
	for (std::size_t i = 0; i < pData->rings.size(); ++i)
	{
		drawManager.setColor(pData->ringColors[static_cast<unsigned int>(i)]);
		drawManager.sphere(pData->rings[i], pData->ringRadius, false);
	}

	drawManager.endDrawInXray();
	drawManager.endDrawable();
}
