#pragma once

#include <maya/MDataBlock.h>
#include <maya/MNodeMessage.h>
#include <maya/MPlug.h>
#include <maya/MPxNode.h>
#include <maya/MTypeId.h>

// One guide's solver (design/skeleton-guides.md section 3). It reads the world matrices of the guide's pins and of what the
// first pin hangs under, runs core/GuideSolve on them and writes every joint's place. It is authoring data: it never exists
// in a built rig, so it has no evaluation cost to keep down.
//
// The pins are rigControlNodes in the scene, their worldMatrix connected to pinMatrix in guidePinNames order. The sockets,
// one transform per joint, take socketMatrix as their offsetParentMatrix and are children of the first pin, so another guide's
// first pin parented under a socket sits where the solved joint is.
class RigGuideNode : public MPxNode
{
public:
	RigGuideNode();
	~RigGuideNode() override;

	static void* creator();
	static MStatus initialize();
	MStatus compute(const MPlug& plug, MDataBlock& data) override;
	void postConstructor() override;
	MStatus computePlaneMatrix(MDataBlock& data);

	static MTypeId id;

private:
	// Turns a hand-typed jointCount into a setRigGuideJointCount on idle.
	static void onAttributeChanged(MNodeMessage::AttributeMessage message, MPlug& plug, MPlug& otherPlug, void* clientData);

public:

	// Settings. Enum values follow GuideKind and GuideEndOrient, and the sides are Center, Left, Right.
	static MObject aGuideName;
	static MObject aKind;
	static MObject aSide;
	static MObject aMirror;
	static MObject aExport;
	static MObject aSkin;
	static MObject aPlacement;
	static MObject aJointCount;
	static MObject aPlanar;
	static MObject aStartIndex;
	static MObject aShapeCount;
	static MObject aStretch;
	static MObject aSpacing;
	static MObject aFit;
	static MObject aSegmentLengths;
	static MObject aEndOrient;
	static MObject aFootJoints;
	static MObject aJointNames;
	static MObject aJointFlags;
	static MObject aParentIsEnd;
	static MObject aParentIsSocket;   // the first pin hangs under another guide's socket: the solve then leaves its pins off the X = 0 plane
	static MObject aJointHasChild;   // bool array: another guide hangs under this joint, so it is not a leaf
	static MObject aShowPlane;

	// Inputs
	static MObject aPinMatrix;       // matrix array
	static MObject aParentMatrix;
	static MObject aPlaneInput;      // matrix array: a limb's start, end and pole worlds. Separate from aPinMatrix on purpose, see aPlaneMatrix
	static MObject aMirrorInput;     // matrix array: the world of each pin of the Left guide this one follows. Connected, it replaces aPinMatrix

	// Outputs
	static MObject aPlaneMatrix;     // a limb's plane frame relative to its first pin. Only aPlaneInput affects it: the pins that hang under it feed aPinMatrix
	static MObject aJointMatrix;     // matrix array
	static MObject aLocalMatrix;     // matrix array
	static MObject aSocketMatrix;    // matrix array
	static MObject aGuideScale;
	static MObject aWarnings;        // string

	// What the guide draws (core/GuideDraw), for a rigDraw node. Typed arrays: points, colours as vectors, counts as ints.
	static MObject aFrameParent;     // int array, one per joint in jointMatrix
	static MObject aFrameAxesOnly;   // int array, nonzero: draw the axes and no sphere or bone
	static MObject aLineEnds;
	static MObject aLineColors;
	static MObject aPlanePoints;
	static MObject aPlaneSizes;
	static MObject aRingPoints;
	static MObject aRingColors;
};
