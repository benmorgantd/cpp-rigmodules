#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// Bakes the nonlinear volume-preserving behavior of Delta Mush into linear blend skinning weights by generating
// synthetic joint-rotation poses from a Skeleton, evaluating Delta Mush target positions on each pose, and solving a
// multi-pose simplex-constrained least-squares problem per vertex.

#include "SkeletonFile.h"
#include "SkinWeightSmooth.h"

#include <cstddef>
#include <vector>

struct DeltaMushBakeSettings
{
	unsigned int smoothingIterations = 10; // at least 1
	double smoothingStep = 0.5;            // above 0, at most 1: per-iteration Laplacian blend factor
	double envelope = 1.0;                 // above 0, at most 1: overall blend from starting weights to solved weights
	double weightSmoothness = 0.25;        // 0 to 1: neighbor blending of solved weight deltas
	double poseAngleDegrees = 30.0;        // above 0, below 180: synthetic joint rotation angle around each axis
	std::size_t maxInfluences = 0;         // above 0: keeps at most this many non-zero weights, locked included
	std::vector<bool> locked;              // per influence, empty for none
};

struct DeltaMushBakeSkin
{
	const std::vector<double>* restPositions = nullptr; // x y z per vertex in world space
	const MeshAdjacency* adjacency = nullptr;
	const Skeleton* skeleton = nullptr;
	// Per skinCluster influence: index into skeleton.joints, or -1 for an influence outside the skeleton.
	const std::vector<int>* influenceJointIndices = nullptr;
};

// Solves new skin weights across synthetic skeleton poses and returns the rows that changed, in vertex order.
SmoothedWeights bakeDeltaMushWeights(
	std::size_t vertexCount,
	std::size_t influenceCount,
	const DeltaMushBakeSettings& settings,
	const DeltaMushBakeSkin& skin,
	const WeightFetch& fetch
);
