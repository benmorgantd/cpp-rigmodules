#pragma once

#include "maya/shared/SkinWeightScene.h"

#include <vector>

#include <maya/MArgList.h>
#include <maya/MDGModifier.h>
#include <maya/MPxCommand.h>
#include <maya/MStatus.h>
#include <maya/MSyntax.h>

// Skin weight files. Influences are keyed by joint markup, and a file loads only onto the mesh it was saved
// from: the same meshId and the same topology.

// cmds.setRigMeshId("hero:body_geo") -> ["5f0c..."]
//   Gives each mesh a GUID meshId, unless it already has one or newId=True. With no meshes named, acts on every
//   selected mesh: the one command that reads the selection (author, 2026-11-09). Returns the ids in mesh order. Undoable.
class SetRigMeshIdCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	MDGModifier fDGMod;
};

// cmds.saveRigSkinWeights("hero:body_geo", file="C:/assets/hero/weights/body_geo.json") -> number of influences
class SaveRigSkinWeightsCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;
};

// cmds.loadRigSkinWeights("hero:body_geo", file="C:/assets/hero/weights/body_geo.json") -> the skinCluster's name
//   Undoable. A file that fails validation or doesn't match the mesh (its topology, or an influence no joint has) changes
//   nothing. A file whose skeletonHash is not the rig's loads with a warning: the hash is a status. This command
//   is exact: it never folds an influence or transfers weights, which setRigLook does.
class LoadRigSkinWeightsCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	SkinWeightLoad fLoad;
};

// cmds.pruneToMaxInfluences("hero:body_geo", maxInfluences=4) -> number of vertices changed
//   On every vertex with more than maxInfluences non-zero weights, keeps the largest and normalizes them. Other
//   vertices are not written. With no meshes named, acts on every selected mesh. Undoable.
class PruneToMaxInfluencesCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	std::vector<SkinWeightPrune> fPrunes;   // one per mesh
};

// cmds.smoothSkinWeights("hero:body_geo.vtx[10:40]", iterations=3, strength=1.0) -> number of vertices changed
//   Each named vertex becomes the average of itself and its neighbors, iterations times, every vertex from the last
//   pass. Objects are meshes (every vertex) or vertex, edge or face components (the vertices they touch). With
//   none named, acts on the selection. A locked influence keeps its weight, and the cluster's maintainMaxInfluences is
//   kept. Vertices that don't change aren't written. Undoable, and undo restores the starting weights exactly.
class SmoothSkinWeightsCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	std::vector<SkinWeightSmooth> fSmooths;   // one per mesh
};


// cmds.bakeDeltaMushToSkinCluster("hero:body_geo", rigRoot="hero:rigRoot_M", smoothingIterations=10, smoothingStep=0.5,
// envelope=1.0, weightSmoothness=0.25, poseAngle=30.0) -> number of vertices changed
//   Evaluates synthetic poses from the rig's skeleton, computes Delta Mush target positions from the mesh's rest
//   shape, and solves simplex-constrained linear skinCluster weights in a single setWeights call per mesh. With no
//   meshes named, acts on every selected mesh; if -rigRoot is omitted, infers it from the meshes' influences. Undoable.
class BakeDeltaMushToSkinClusterCmd : public MPxCommand
{
public:
	MStatus doIt(const MArgList& args) override;
	MStatus redoIt() override;
	MStatus undoIt() override;
	bool isUndoable() const override;

	static void* creator();
	static MSyntax newSyntax();
	static const char* aCommandString;

private:
	std::vector<SkinWeightDeltaMushBake> fBakes; // one per mesh
};