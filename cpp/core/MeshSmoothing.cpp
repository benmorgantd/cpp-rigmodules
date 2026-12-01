#include "MeshSmoothing.h"
#include "VectorMath.h"

namespace MeshSmoothing
{
	void smoothPositions(
		const std::vector<double>& source,
		const MeshAdjacency& adjacency,
		unsigned int iterations,
		double step,
		std::vector<double>& outSmoothed,
		std::vector<double>& scratchNext
	)
	{
		const std::size_t vertexCount = adjacency.vertexCount();
		outSmoothed = source;
		scratchNext.resize(source.size());
		for (unsigned int pass = 0; pass < iterations; ++pass)
		{
			for (std::size_t v = 0; v < vertexCount; ++v)
			{
				const unsigned int start = adjacency.offsets[v];
				const unsigned int end = adjacency.offsets[v + 1];
				const VectorMath::Vec3 self = VectorMath::pointAt(outSmoothed.data(), v);
				VectorMath::Vec3 moved = self;
				if (end > start)
				{
					VectorMath::Vec3 average{};
					for (unsigned int n = start; n < end; ++n)
					{
						average = VectorMath::add(average, VectorMath::pointAt(outSmoothed.data(), adjacency.neighbors[n]));
					}
					average = VectorMath::scale(average, 1.0 / static_cast<double>(end - start));
					moved = VectorMath::lerp(self, average, step);
				}
				scratchNext[3 * v] = moved.x;
				scratchNext[3 * v + 1] = moved.y;
				scratchNext[3 * v + 2] = moved.z;
			}
			outSmoothed.swap(scratchNext);
		}
	}
}
