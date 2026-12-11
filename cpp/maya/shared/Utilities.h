#pragma once

#include "core/SkinWeightSmooth.h"
#include "core/StringUtils.h"   // Maya-free, so the template validator can share it
#include "core/SwingTwist.h"
#include "core/VectorMath.h"

#include <maya/MArgDatabase.h>
#include <maya/MDagModifier.h>
#include <maya/MDagPath.h>
#include <maya/MDagPathArray.h>
#include <maya/MFn.h>
#include <maya/MIntArray.h>
#include <maya/MMatrix.h>
#include <maya/MObject.h>
#include <maya/MObjectArray.h>
#include <maya/MPoint.h>
#include <maya/MPointArray.h>
#include <maya/MPxTransform.h>
#include <maya/MStatus.h>
#include <maya/MString.h>
#include <maya/MSyntax.h>
#include <maya/MVector.h>
#include <maya/MVectorArray.h>

#include <array>
#include <string>
#include <vector>

class MDataHandle;
class MPlug;
class MSelectionList;
struct RigControlScope;
struct ValidationReport;

struct TransformAttrEntry
{
	const MObject& attr;
	double value;
};

// Static handle lookup without string parsing during execution
static const TransformAttrEntry kDefaultTransformValues[] =
{
	{ MPxTransform::translateX, 0.0 }, { MPxTransform::translateY, 0.0 }, { MPxTransform::translateZ, 0.0 },
	{ MPxTransform::rotateX,    0.0 }, { MPxTransform::rotateY,    0.0 }, { MPxTransform::rotateZ,    0.0 },
	{ MPxTransform::scaleX,     1.0 }, { MPxTransform::scaleY,     1.0 }, { MPxTransform::scaleZ,     1.0 }
};

class MathUtils
{
public:
	// Between Maya's matrix and the Maya-free one the code in core/ works on (VectorMath::Mat4). Both are row-major with row vectors.
	static inline VectorMath::Mat4 toMat4(const MMatrix& mMatrix)
	{
		VectorMath::Mat4 result;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				result.m[r][c] = mMatrix[r][c];
			}
		}
		return result;
	}
	static inline MMatrix toMMatrix(const VectorMath::Mat4& mat)
	{
		return MMatrix(mat.m);
	}
	// Between Maya's matrix and the 16 numbers a file stores, row by row.
	static inline MMatrix toMMatrix(const std::array<double, 16>& values)
	{
		MMatrix result;
		for (unsigned int r = 0; r < 4; ++r)
		{
			for (unsigned int c = 0; c < 4; ++c)
			{
				result(r, c) = values[r * 4 + c];
			}
		}
		return result;
	}
	// A matrix that only turns about X by this angle (radians). Left-multiplied onto a local matrix it turns the control about its own X.
	static inline MMatrix rotationAboutX(double angle)
	{
		double rows[3][3];
		SwingTwist::rotationAboutX(angle, rows);
		MMatrix result;
		for (unsigned int r = 0; r < 3; ++r)
		{
			for (unsigned int c = 0; c < 3; ++c)
			{
				result(r, c) = rows[r][c];
			}
		}
		return result;
	}
	// A matrix that only moves by this position.
	static inline MMatrix translationMatrix(const VectorMath::Vec3& position)
	{
		MMatrix result;
		result(3, 0) = position.x;
		result(3, 1) = position.y;
		result(3, 2) = position.z;
		return result;
	}
	static inline std::array<double, 16> toArray(const MMatrix& mMatrix)
	{
		std::array<double, 16> result{};
		for (unsigned int r = 0; r < 4; ++r)
		{
			for (unsigned int c = 0; c < 4; ++c)
			{
				result[r * 4 + c] = mMatrix(r, c);
			}
		}
		return result;
	}

	// Blends two world matrices: translation and scale lerp, rotation slerps the short way round. t of exactly 0 or 1
	// returns a or b unchanged. Rows are taken as scale times a rotation, so a shear is dropped. Allocation-free.
	static MMatrix blendMatrices(const MMatrix& a, const MMatrix& b, double t);

	static MMatrix computeAimMatrix(
		const MPoint& pAim,
		const MPoint& pTarget,
		const MPoint& pUp,
		const MMatrix& fallbackMatrix,
		const float epsilon=1e-6);

	// Motion of a transform since rest, in the space both matrices share. Row-major: rest^-1 * world.
	// Inline because solveFkChain calls it once per control per compute.
	static inline MMatrix computeDeltaFromRest(const MMatrix& mRest, const MMatrix& mWorld)
	{
		return mRest.inverse() * mWorld;
	}

	// A matrix's translation row.
	static inline MVector translationOf(const MMatrix& mMatrix)
	{
		return MVector(mMatrix[3][0], mMatrix[3][1], mMatrix[3][2]);
	}

	// The uniform scale a space carries: the length of its first axis. A parent's delta from rest is 1 for a space that is not
	// scaled, and a Layout scaled by 2 gives 2. Only a uniform scale is meant to be read this way.
	static inline double uniformScaleOf(const MMatrix& mMatrix)
	{
		return MVector(mMatrix[0][0], mMatrix[0][1], mMatrix[0][2]).length();
	}

	// The matrix with its three axes multiplied by scale and its translation left where it is: a frame at a place, given a size.
	static inline MMatrix scaleAxes(const MMatrix& mMatrix, double scale)
	{
		MMatrix result = mMatrix;
		for (unsigned int r = 0; r < 3; ++r)
		{
			for (unsigned int c = 0; c < 3; ++c)
			{
				result[r][c] *= scale;
			}
		}
		return result;
	}

	// The matrix with its three axes and its translation multiplied by scale (the matrix times a uniform scale about the origin).
	// A rest offset given this, then put in a scaled frame, lands where the scaled rig has it.
	static inline MMatrix scaleRows(const MMatrix& mMatrix, double scale)
	{
		MMatrix result = scaleAxes(mMatrix, scale);
		result[3][0] *= scale;
		result[3][1] *= scale;
		result[3][2] *= scale;
		return result;
	}
};

// Typed array plugs (points, vectors, ints), which carry lists too long for a plug per element. Vec3 is the Maya-free vector of
// core/. Colours travel as vectors (r, g, b).
class ArrayDataUtils
{
public:
	static MStatus setPoints(MDataHandle& hOutput, const std::vector<VectorMath::Vec3>& values);
	static MStatus setVectors(MDataHandle& hOutput, const std::vector<VectorMath::Vec3>& values);
	static MStatus setInts(MDataHandle& hOutput, const std::vector<int>& values);

	// An empty array when the plug holds none.
	static MPointArray getPoints(const MPlug& pArray);
	static MVectorArray getVectors(const MPlug& pArray);
	static MIntArray getInts(const MPlug& pArray);
};

class TimeUtils
{
public:
	// The scene's frames per second, from its UI time unit.
	static double getSceneFrameRate();

	// Two frame rates this close are the same (23.976 and 24 are not).
	static bool isSameFrameRate(double a, double b);
};

class DagUtils
{
public:
	static void lockAndHideTranslate(MObject oControl);
	static void lockAndHideRotate(MObject oControl);
	static void lockAndHideScale(MObject oControl);
	static MStatus bakeJointTransformsToOPM(const MObject& oTransform, const MMatrix& mTransformWorld, MDagModifier& dagMod);
	// Queues jointOrientX, Y and Z to 0 on a joint.
	static MStatus zeroJointOrient(const MObject& oJoint, MDagModifier& dagMod);
	static MStatus zeroLocalTransforms(const MObject& oTransform, MDagModifier& dagMod);
	static MStatus setInheritsTransform(const MObject& transform, bool value, MDagModifier& dagMod);
	static MStatus setSegmentScaleCompensate(MObject& oTransform, bool value, MDagModifier& dagMod);
	// What getDagPathFromName requires of the node it finds.
	enum class NodeKind
	{
		kAnyDagNode,
		kJoint,
		kMesh
	};

	// The two lookups by name (every other one was folded into these).
	// Resolves any DG or DAG node. Reports nothing, the caller decides what a miss means.
	static MStatus getMObjectFromName(const MString& name, MObject& oNode);
	// A plug from "node.attribute", as given, else with the current namespace in front. Reports nothing, like the lookup above.
	static MStatus getPlugFromName(const MString& path, MPlug& pOutPlug);
	// Resolves a DAG node. Reports "No DAG node named <name>" or "<name> is not a joint." / "... mesh.".
	// kMesh takes a mesh shape or a transform with one, and gives the transform. Modules get joints through
	// JointMarkupScene::claimJoint instead.
	static MStatus getDagPathFromName(const MString& name, MDagPath& outPath, NodeKind kind = NodeKind::kAnyDagNode);
	// A channel a tool may write: not locked, and either unconnected or keyed (an anim curve source). Writing a
	// keyed channel behaves like setAttr: the value holds until the animator keys it or the frame changes.
	static bool isChannelWritable(const MPlug& pChannel);
	static MMatrix getMatrixFromPlug(const MPlug& pMatrixPlug);
	// A transform's world matrix plug (element 0), for connecting its world matrix to a node.
	static MPlug worldMatrixPlug(const MObject& oTransform);
	static MStatus setMatrixPlug(MPlug& matrixPlug, MMatrix matrix, MDagModifier& dagMod);

	// True when the node is not null and its node type is typeName ("multMatrix").
	static bool isNodeOfType(const MObject& oNode, const char* typeName);

	// The node on the other end of a plug's connection, or a null object.
	static MObject getSourceNode(const MPlug& pPlug);

	// Loads matrixNodes, which owns multMatrix and composeMatrix. It is loaded by default, and loading is a no-op when it is.
	static void ensureMatrixNodesLoaded();

	// Queues the wiring of a multMatrix that places something: input 0 is the stored matrix, input 1 is fed from pFollow, and the
	// product goes to pDestination. The multMatrix must exist in the scene (after a doIt).
	static MStatus queueOffsetMult(const MObject& oMult, const MMatrix& mStored, const MPlug& pFollow, const MPlug& pDestination, MDagModifier& dagMod);

	// Queues the wiring of a composeMatrix used as a scale: the three scale inputs are fed from pX, pY and pZ, and the matrix goes
	// to pDestination. The composeMatrix must exist in the scene (after a doIt).
	static MStatus queueScaleCompose(const MObject& oCompose, const MPlug& pX, const MPlug& pY, const MPlug& pZ, const MPlug& pDestination, MDagModifier& dagMod);

	// The node's namespace as an absolute path for MNamespace calls: ":rig", or ":" for the root namespace.
	static MString getAbsoluteNamespace(const MObject& oNode);

	// The absolute name of shortName in a namespace given without colons at its ends: ":rig:name", or ":name"
	// when the namespace is "", the root.
	static MString getAbsoluteName(const MString& namespaceName, const MString& shortName);

	// A namespace given without colons at its ends as an absolute path for MNamespace calls: ":rig", or ":" for the root.
	static MString toAbsoluteNamespace(const MString& namespaceName);

	// The node's namespace without colons at its ends: "rig", or "" for the root.
	static MString getTrimmedNamespace(const MObject& oNode);

	// A name in a namespace given without colons at its ends: "rig:name", or the name as it is when it already has a namespace
	// or the namespace is "".
	static MString qualifyName(const MString& namespaceName, const std::string& name);

	// "rig:ctrl.translateY" -> "ctrl.translateY": the plug as a template names it, relative to the rig's namespace.
	static std::string templatePathOf(const MPlug& pPlug);

	// The node's name without its namespace.
	static std::string getShortName(const MObject& oNode);

	// The shortest name that is unique in the scene for a DAG node, which is what commands return and messages show.
	static MString getPartialPathName(const MObject& oDagNode);

	// The nearest node upstream of the node whose type matches filter (MFn::kSkinClusterFilter, say), breadth first,
	// or a null object if there is none.
	static MObject findUpstreamNode(const MObject& oNode, MFn::Type filter);

	// The nodes of oNodes whose DAG parent is not also in oNodes, in order. Read before any reparent is queued.
	static MObjectArray getTopmostNodes(const MObjectArray& oNodes);

	// Queues locking and hiding translate, rotate and scale on a transform that exists (after a doIt), leaving
	// visibility alone. MEL on the modifier, so undo and redo replay it. keepChannels names channels ("rx", "ty")
	// that stay as they are, for a control whose rotate must stay keyable.
	static MStatus queueLockAndHideTransform(const MObject& oTransform, MDagModifier& dagMod, const std::vector<std::string>& keepChannels = {});

	// Queues turning a transform's visibility off, then locking it and taking it out of the channel box. Same rules.
	static MStatus queueHideAndLockVisibility(const MObject& oTransform, MDagModifier& dagMod);

	// Queues locking visibility and taking it out of the channel box, leaving it on. For a control whose display a module drives through
	// `shown`: it had no visibility channel while the module drove visibility, and keeps none.
	static MStatus queueLockAndHideVisibility(const MObject& oTransform, MDagModifier& dagMod);

	// Queues a transform's translate, rotate and scale to the parts of this matrix, which is its matrix relative to its parent
	// (its world when it has none). The rotate order is taken as xyz, which a new transform has. Shear is dropped.
	static MStatus queueSetLocalTransform(const MObject& oTransform, const MMatrix& mLocal, MDagModifier& dagMod);
};

// One mesh and the vertices a selection or a list of names picks on it.
struct MeshVertexTarget
{
	MDagPath mesh;                          // the mesh transform
	bool allVertices = true;                // the mesh itself, or a complete vertex component
	std::vector<unsigned int> vertices;     // sorted, without repeats, when allVertices is false
};

class MFnMesh;

class MeshUtils
{
public:
	// The meshes of a selection list and the vertices picked on each. A mesh picked as an object, or with a complete
	// vertex component, is allVertices. Edge and face components count as the vertices they touch. Several entries for
	// one mesh merge, and anything that isn't a mesh is skipped quietly. In the order the meshes first appear.
	static MStatus getVertexTargets(const MSelectionList& selection, std::vector<MeshVertexTarget>& outTargets);

	// The transform of a mesh, given a transform with a mesh shape or a mesh shape. Reports nothing and returns false
	// for anything else, so a command can filter the selection quietly.
	// By name: DagUtils::getDagPathFromName with NodeKind::kMesh.
	static bool findMeshTransform(const MDagPath& path, MDagPath& outTransform);

	// The mesh transform's visible (non-intermediate) mesh shape. Reports a transform without one.
	static MStatus getMeshShape(const MDagPath& mesh, MDagPath& outShape);

	// One component holding every vertex of a mesh with vertexCount vertices, for whole-table weight calls.
	static MObject createAllVerticesComponent(unsigned int vertexCount);

	// The neighbor map of a mesh's vertices (core buildMeshAdjacency over its polygons), for code that smooths or walks the
	// whole mesh.
	static MStatus getAdjacency(const MFnMesh& fnMesh, MeshAdjacency& outAdjacency);
};

class MelUtils
{
public:
	// text in double quotes, for a name or value spliced into a MEL command. Names never contain quotes.
	static MString quoted(const MString& text);
};

class CommandUtils
{
public:
	// The rig root that is the command's one string object. Reports a parse failure (parseStatus is the
	// MArgDatabase constructor's), a wrong object count, and a node that isn't a rig root.
	static MStatus readRigRoot(const MArgDatabase& argData, MStatus parseStatus, const char* commandName, MObject& oOutRigRoot);

	// The command's objects as a rig control scope (RigTraversal::getControlScope): one rig root, or one or more
	// controls of one rig. Reports a parse failure and anything else.
	static MStatus readControlScope(const MArgDatabase& argData, MStatus parseStatus, const char* commandName, RigControlScope& outScope);

	// The syntax of a command that takes a rig control scope: one or more string objects, never the selection. The
	// command adds its flags.
	static MSyntax controlScopeSyntax();

	// The command's one string object. Reports "<command> takes exactly one <what>." for none or several.
	static MStatus readSingleObject(const MArgDatabase& argData, const char* commandName, const char* what, MString& outName);

	// Appends the string argument of every use of a multi-use flag, in the order given. None when the flag isn't set.
	static MStatus readStringList(const MArgDatabase& argData, const char* flag, std::vector<std::string>& outValues);

	// The string argument of a flag the command requires. An error that names the flag when it is not set.
	static MStatus readStringFlag(const MArgDatabase& argData, const char* flag, const char* commandName, std::string& outValue);

	// The same for a multi-use double flag, such as -weight.
	static MStatus readDoubleList(const MArgDatabase& argData, const char* flag, std::vector<double>& outValues);

	// The string argument of a required file flag. Reports "<command> needs <flag>." when it is missing or empty.
	static MStatus readFilePath(const MArgDatabase& argData, const char* flag, const char* commandName, MString& outPath);

	// The joints the command's string objects name, in order. Reports "<command> needs at least one joint name." for
	// none, and the first name that isn't a joint.
	static MStatus readJoints(const MArgDatabase& argData, const char* commandName, MDagPathArray& outJoints);

	// The transforms the command's string objects name, in order. Reports "<command> needs at least one node name." for
	// none, and the first name that isn't a transform.
	static MStatus readTransforms(const MArgDatabase& argData, const char* commandName, MDagPathArray& outNodes);

	// The mesh transforms of the command's string objects, or with none named, of every selected mesh (only
	// commands that document it read the selection). Selected nodes that aren't meshes are skipped; a named one that
	// isn't a mesh is an error, and so is an empty result.
	static MStatus readMeshesOrSelection(const MArgDatabase& argData, const char* commandName, MDagPathArray& outMeshes);

	// The string argument of a namespace flag, or the current namespace when it isn't set, with the colons at its ends dropped:
	// ":rig", "rig:" and "rig" are one namespace, and "" is the root.
	static MStatus readNamespace(const MArgDatabase& argData, const char* flag, MString& outNamespace);

	// The whole file as text. Reports "Could not read the <kind> file: <path>".
	static MStatus readTextFile(const MString& path, const char* kind, std::string& outText);

	// Replaces the file with text. Reports "Could not write the <kind> file: <path>".
	static MStatus writeTextFile(const MString& path, const char* kind, const std::string& text);
};

class ReportUtils
{
public:
	// Displays every warning, then every error, each as its own Maya message.
	static void displayReport(const ValidationReport& report);
};

// The plugin's category in Maya's Profiler ("RigModules"), so its events can be found and filtered there.
// Scopes cost almost nothing while the profiler isn't recording. initializePlugin adds the category and
// uninitializePlugin removes it.
class ProfilerUtils
{
public:
	static void addCategory();
	static void removeCategory();
	static int category();
};

// The active selection as a set of nodes, kept current by a selection-changed callback, so code that runs once
// per drawn object (a draw override's prepareForDraw) looks a node up in O(1) instead of copying the whole list.
// A DAG item counts as its node, so an instanced node counts as selected through any of its paths.
// initializePlugin starts it and uninitializePlugin stops it. Main thread only, like the callback.
class ActiveSelection
{
public:
	static MStatus start();
	static void stop();
	static bool contains(const MObject& oNode);
	// The length of the active selection list: items, not distinct nodes.
	static unsigned int length();
};

class DagPlugAndSocketUtils
{
public:
	// Stores every name of socket `index` as a JSON string list in socketNames[index], e.g. ["index_0","start"].
	// The catalog name of the control createRigControl makes from `source` (a joint name or a usage) and the module's full side name.
	// Empty when the source is neither.
	static std::string driverNameFor(const MString& source, const std::string& sideName);
	// Names driver catalog entry `index` after driverNameFor. Fails, and says so, when the source is neither. outName is the name given.
	static MStatus setDriverName(const MObject& oModule, unsigned int index, const MString& source, const std::string& sideName, std::string& outName, MDagModifier& dagMod);
	static MStatus setParentSocketNames(const MObject& oModule, const unsigned int index, const std::vector<std::string>& names, MDagModifier& dagMod);
	static MStatus setChildPlugName(const MObject& oModule, const unsigned int index, const char* name, MDagModifier& dagMod);
};

// Nodes are created and renamed relative to the current namespace, so every dagMod.doIt of a rig (the build and
// every redo) must run with the rig namespace current. RAII: the destructor restores the user's namespace on
// every exit path. Absolute paths, so the result does not depend on which namespace the user had current.
// The namespace is not part of the dagMod, so a command's undo removes it with CreatedNamespaces.
// Used by createRig, CreateRigCmd::redoIt and LoadRigSkeletonCmd.
class ScopedRigNamespace
{
public:
	explicit ScopedRigNamespace(const MString& rigNamespace);
	~ScopedRigNamespace();

	ScopedRigNamespace(const ScopedRigNamespace&) = delete;
	ScopedRigNamespace& operator=(const ScopedRigNamespace&) = delete;

	MStatus status() const
	{
		return fStatus;
	}

private:
	MString fOriginalNamespace;
	MStatus fStatus;
};

// The namespaces a command's doIt created, so its undoIt can remove them. MNamespace calls are not undoable, so
// without this an undone build leaves its namespace behind. captureBefore() before anything is created,
// recordCreated() after doIt, removeCreated() after the modifier's undo has emptied them. Redo makes them again
// through ScopedRigNamespace. A namespace that existed before, or that still holds a node, is never removed.
class CreatedNamespaces
{
public:
	void captureBefore();
	void recordCreated();
	void removeCreated() const;

private:
	MStringArray fBefore;
	MStringArray fCreated;   // deepest first
};
