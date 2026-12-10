#pragma once

#include <vector>

#include <maya/MColor.h>
#include <maya/MColorArray.h>
#include <maya/MFrameContext.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>
#include <maya/MPxDrawOverride.h>
#include <maya/MPxLocatorNode.h>
#include <maya/MString.h>
#include <maya/MTypeId.h>
#include <maya/MUIDrawManager.h>
#include <maya/MUserData.h>

// A locator that draws what its plugs hold, in world space, and nothing else: it knows nothing of guides. A guide's solver
// feeds it (design/skeleton-guides.md section 8), and a rig can feed it for debug drawing.
//
// Frames: frameMatrix (world matrices) with frameParent and frameAxesOnly (int arrays, one per frame) draw each frame's axes
// and, unless it is axes only, a sphere and a bone from its parent frame (-1 for none). A frameAxesOnly of 2 draws a bar instead
// of axes. frameWeight (one double per frame, connectable) dims a frame towards 0, and frameLabel (strings) names it.
// The other lists are typed arrays:
// lineEnds in pairs with lineColors, planePoints split into polygons by planeSizes, and ringPoints with ringColors. A colour is
// a vector of r, g, b.
// The node's own transform does not move the drawing: the plugs are world space, so it can sit anywhere in the DAG. It is not
// bounded, so it never takes part in framing or culling, and it cannot be selected.
class RigDrawNode : public MPxLocatorNode
{
public:
	static void* creator();
	static MStatus initialize();

	bool isBounded() const override;

	static MTypeId id;
	static MString drawDbClassification;
	static MString drawRegistrantId;

	// Inputs
	static MObject aFrameMatrix;   // matrix array
	static MObject aFrameWeight;   // double array: a frame's brightness, 0 to 1 (a frame with none is full)
	static MObject aFrameLabel;    // string array: a frame's label ("" for none)
	static MObject aFrameParent;
	static MObject aFrameAxesOnly;
	static MObject aLineEnds;
	static MObject aLineColors;
	static MObject aPlanePoints;
	static MObject aPlaneSizes;
	static MObject aRingPoints;
	static MObject aRingColors;

	// Display
	static MObject aShowAxes;
	static MObject aShowFills;
	static MObject aOpacity;
	static MObject aSize;
};

// What the draw thread draws: the plugs read into points in the node's object space.
class RigDrawData : public MUserData
{
public:
	RigDrawData()
		: MUserData()
	{
	}
	~RigDrawData() override = default;

	// Empties every list, for data a draw reuses.
	void clear()
	{
		axisPoints.clear();
		axisColors.clear();
		spheres.clear();
		boneFills.clear();
		boneEdges.clear();
		planeFills.clear();
		planeEdges.clear();
		linePoints.clear();
		lineColors.clear();
		barPoints.clear();
		barColors.clear();
		labelPoints.clear();
		labelTexts.clear();
		labelAlphas.clear();
		rings.clear();
		ringColors.clear();
	}

	MPointArray axisPoints;      // Pairs, one colour per point
	MColorArray axisColors;
	std::vector<MPoint> spheres;
	double sphereRadius{ 0.0 };
	MPointArray boneFills;       // Triangles
	MPointArray boneEdges;       // Pairs
	MPointArray planeFills;      // Triangles
	MPointArray planeEdges;      // Pairs
	MPointArray linePoints;      // Pairs, one colour per point
	MColorArray lineColors;
	MPointArray barPoints;       // Pairs, one colour per point
	MColorArray barColors;
	std::vector<MPoint> labelPoints;
	std::vector<MString> labelTexts;
	std::vector<float> labelAlphas;
	std::vector<MPoint> rings;
	MColorArray ringColors;      // One per ring
	double ringRadius{ 0.0 };
	MColor jointColor;           // Spheres, bones and planes, with their alpha set per use at draw time
	float opacity{ 1.0f };
};

class RigDrawOverride : public MHWRender::MPxDrawOverride
{
public:
	static MHWRender::MPxDrawOverride* Creator(const MObject& obj);

	RigDrawOverride(const MObject& obj);
	~RigDrawOverride() override = default;

	MHWRender::DrawAPI supportedDrawAPIs() const override
	{
		return (MHWRender::kOpenGL | MHWRender::kDirectX11 | MHWRender::kOpenGLCoreProfile);
	}

	bool isBounded(const MDagPath& objPath, const MDagPath& cameraPath) const override
	{
		return false;
	}

	bool isTransparent() const override
	{
		return true;
	}

	bool hasUIDrawables() const override
	{
		return true;
	}

	MUserData* prepareForDraw(
		const MDagPath& objPath,
		const MDagPath& cameraPath,
		const MHWRender::MFrameContext& frameContext,
		MUserData* oldData
	) override;

	void addUIDrawables(
		const MDagPath& objPath,
		MHWRender::MUIDrawManager& drawManager,
		const MHWRender::MFrameContext& frameContext,
		const MUserData* data
	) override;
};
