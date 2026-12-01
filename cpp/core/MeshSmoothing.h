#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// Smoothing a mesh's vertex positions over its edges.

#include "SkinWeightSmooth.h"

#include <cstddef>
#include <vector>

namespace MeshSmoothing
{
	// Laplacian smoothing of x y z triples, one per vertex: each pass moves every vertex `step` of the way (0 to 1) to the
	// average of its neighbors, all vertices from the previous pass's positions (Jacobi), so the result does not depend on
	// vertex order. A vertex with no neighbor stays where it is. outSmoothed gets the result; scratchNext is working memory
	// that is resized as needed, passed in so a caller smoothing many buffers allocates it once.
	void smoothPositions(
		const std::vector<double>& source,
		const MeshAdjacency& adjacency,
		unsigned int iterations,
		double step,
		std::vector<double>& outSmoothed,
		std::vector<double>& scratchNext
	);
}
