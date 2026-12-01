#include "DeltaMushBake.h"
#include "MeshSmoothing.h"
#include "ParallelFor.h"
#include "SkinWeightRestMatch.h"
#include "VectorMath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace
{
	using VectorMath::Mat4;
	using VectorMath::packAffine12;
	using VectorMath::pointAt;
	using VectorMath::transformPoint12;

	constexpr double kChangedEpsilon = 1e-9;
	constexpr double kMinimumSum = 1e-12;
	constexpr double kMinimumSpread = 1e-24;
	constexpr double kPoseMoveThresholdSq = 1e-18;
	constexpr double kRegularization = 1e-3;
	constexpr unsigned int kSolveIterations = 200;
	// How far from a vertex to look for influences it could take on; smoothing reaches farther but weights that far matter little.
	constexpr unsigned int kMaxCandidateRings = 6;
	constexpr std::size_t kPoseMatrixSize = 12;
	constexpr std::size_t kVertexChunkSize = 64;

	// Propagates posedLocal across the skeleton and appends skinning matrices if any mapped influence moved.
	void appendSyntheticPose(
		const Skeleton& skeleton,
		const std::vector<std::size_t>& order,
		const std::vector<int>& parentIndex,
		const std::vector<Mat4>& restWorld,
		const std::vector<Mat4>& restWorldInv,
		const std::vector<int>& influenceJointIndices,
		const std::vector<Mat4>& posedLocal,
		std::vector<Mat4>& posedWorld,
		std::vector<std::vector<double>>& poseMatrices
	)
	{
		const std::size_t jointCount = skeleton.joints.size();
		const std::size_t influenceCount = influenceJointIndices.size();
		for (const std::size_t j : order)
		{
			const int p = parentIndex[j];
			posedWorld[j] = p >= 0 ? VectorMath::multiply(posedLocal[j], posedWorld[static_cast<std::size_t>(p)]) : posedLocal[j];
		}

		std::vector<double> matrices(influenceCount * kPoseMatrixSize, 0.0);
		bool anyMoved = false;
		for (std::size_t i = 0; i < influenceCount; ++i)
		{
			const int j = influenceJointIndices[i];
			if (j >= 0 && static_cast<std::size_t>(j) < jointCount)
			{
				const std::size_t jointIdx = static_cast<std::size_t>(j);
				const Mat4 skinMat = VectorMath::multiply(restWorldInv[jointIdx], posedWorld[jointIdx]);
				packAffine12(skinMat, matrices.data() + i * kPoseMatrixSize);
				const Mat4& restMat = restWorld[jointIdx];
				const Mat4& curMat = posedWorld[jointIdx];
				for (int e = 0; e < 16 && !anyMoved; ++e)
				{
					anyMoved = std::abs(curMat.m[e / 4][e % 4] - restMat.m[e / 4][e % 4]) > kChangedEpsilon;
				}
			}
			else
			{
				packAffine12(Mat4(), matrices.data() + i * kPoseMatrixSize);
			}
		}
		if (anyMoved)
		{
			poseMatrices.push_back(std::move(matrices));
		}
	}

	struct PoseEvalScratch
	{
		std::vector<double> lbsPositions;
		std::vector<double> smoothedPosed;
		std::vector<double> smoothNext;
	};

	struct VertexSolveScratch
	{
		std::vector<std::size_t> localCols;
		std::vector<std::size_t> relevantPoses;
		std::vector<VectorMath::Vec3> centeredCandidates;
		std::vector<VectorMath::Vec3> wantedPerPose;
		std::vector<double> localStart;
		std::vector<double> localSolved;
		std::vector<double> grad;
		std::vector<double> gram;
		std::vector<double> rhs;
		std::vector<double> projectionScratch;
		// Neighborhood walk: a vertex or influence is visited when its stamp equals the current generation.
		std::vector<unsigned int> stamp;
		std::vector<unsigned int> influenceMark;
		std::vector<unsigned int> frontier;
		std::vector<unsigned int> nextFrontier;
		std::vector<unsigned int> marked;
		unsigned int generation{ 0 };
	};

	struct DeltaSmoothScratch
	{
		std::vector<double> blended;
		std::vector<double> projectionScratch;
		std::vector<std::size_t> keepScratch;
	};
}

SmoothedWeights bakeDeltaMushWeights(
	std::size_t vertexCount,
	std::size_t influenceCount,
	const DeltaMushBakeSettings& settings,
	const DeltaMushBakeSkin& skin,
	const WeightFetch& fetch
)
{
	SmoothedWeights result;
	if (vertexCount == 0 || influenceCount == 0 || settings.smoothingIterations < 1
		|| !(settings.smoothingStep > 0.0 && settings.smoothingStep <= 1.0)
		|| !(settings.envelope > 0.0 && settings.envelope <= 1.0)
		|| !(settings.weightSmoothness >= 0.0 && settings.weightSmoothness <= 1.0)
		|| !(settings.poseAngleDegrees > 0.0 && settings.poseAngleDegrees < 180.0))
	{
		return result;
	}
	if (!skin.restPositions || !skin.adjacency || !skin.skeleton || !skin.influenceJointIndices
		|| skin.restPositions->size() < 3 * vertexCount || skin.adjacency->vertexCount() != vertexCount
		|| skin.influenceJointIndices->size() != influenceCount || skin.skeleton->joints.empty())
	{
		return result;
	}

	const Skeleton& skeleton = *skin.skeleton;
	const std::size_t jointCount = skeleton.joints.size();
	const std::vector<std::size_t> order = skeletonParentsFirst(skeleton);
	if (order.size() != jointCount)
	{
		return result;
	}

	// Read the full starting weight table.
	std::vector<unsigned int> allVertices(vertexCount);
	std::iota(allVertices.begin(), allVertices.end(), 0u);
	std::vector<double> table;
	fetch(allVertices, table);
	if (table.size() != vertexCount * influenceCount)
	{
		return result;
	}

	const auto isLocked = [&settings](std::size_t influence)
	{
		return influence < settings.locked.size() && settings.locked[influence];
	};

	// Influences that carry weight anywhere on the mesh, and the unlocked subset solved by the optimizer.
	std::vector<bool> hasWeight(influenceCount, false);
	for (std::size_t v = 0; v < vertexCount; ++v)
	{
		const double* row = table.data() + v * influenceCount;
		for (std::size_t i = 0; i < influenceCount; ++i)
		{
			if (row[i] != 0.0)
			{
				hasWeight[i] = true;
			}
		}
	}
	std::vector<unsigned int> active;
	for (std::size_t i = 0; i < influenceCount; ++i)
	{
		if (hasWeight[i] && !isLocked(i))
		{
			active.push_back(static_cast<unsigned int>(i));
		}
	}
	const std::size_t width = active.size();
	if (width == 0)
	{
		return result;
	}

	// Rest detail vectors: delta = rest - smooth^S(rest).
	const std::vector<double>& restPositions = *skin.restPositions;
	const MeshAdjacency& adjacency = *skin.adjacency;
	std::vector<double> smoothedRest;
	{
		std::vector<double> smoothNext;
		MeshSmoothing::smoothPositions(
			restPositions, adjacency, settings.smoothingIterations, settings.smoothingStep, smoothedRest, smoothNext
		);
	}
	std::vector<VectorMath::Vec3> restDeltas(vertexCount);
	for (std::size_t v = 0; v < vertexCount; ++v)
	{
		restDeltas[v] = VectorMath::sub(pointAt(restPositions.data(), v), pointAt(smoothedRest.data(), v));
	}

	// Build skeleton parent lookup and rest world transforms.
	std::vector<int> parentIndex(jointCount, -1);
	for (std::size_t j = 0; j < jointCount; ++j)
	{
		if (skeleton.joints[j].hasParent)
		{
			parentIndex[j] = findSkeletonJoint(skeleton, skeleton.joints[j].parent);
		}
	}
	std::vector<Mat4> restLocal(jointCount);
	for (std::size_t j = 0; j < jointCount; ++j)
	{
		restLocal[j] = VectorMath::fromRowMajor(skeleton.joints[j].restLocal.data());
	}
	std::vector<Mat4> restWorld(jointCount);
	std::vector<Mat4> restWorldInv(jointCount);
	for (const std::size_t j : order)
	{
		const int p = parentIndex[j];
		restWorld[j] = p >= 0 ? VectorMath::multiply(restLocal[j], restWorld[static_cast<std::size_t>(p)]) : restLocal[j];
		restWorldInv[j] = VectorMath::inverseAffine(restWorld[j]);
	}

	// Restrict pose generation to joints at or above weighted influences, so shared skeletons skip unused branches.
	std::vector<bool> affectsSkin(jointCount, false);
	for (std::size_t i = 0; i < influenceCount; ++i)
	{
		if (!hasWeight[i])
		{
			continue;
		}
		int j = (*skin.influenceJointIndices)[i];
		while (j >= 0 && static_cast<std::size_t>(j) < jointCount)
		{
			affectsSkin[static_cast<std::size_t>(j)] = true;
			j = parentIndex[static_cast<std::size_t>(j)];
		}
	}

	// Generate synthetic poses: +/- poseAngle around local X, Y, Z for every joint affecting the skin, plus
	// simultaneous parent+child bends on non-root chains to capture multi-joint curvature.
	const double angleRad = VectorMath::toRadians(settings.poseAngleDegrees);
	const std::array<VectorMath::Vec3, 3> axes{ { { 1.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 }, { 0.0, 0.0, 1.0 } } };
	const std::array<double, 2> signs{ { 1.0, -1.0 } };

	std::vector<Mat4> posedLocal = restLocal;

	// Each pose stores kPoseMatrixSize doubles per influence: M_i = restWorldInv[j(i)] * posedWorld[j(i)].
	std::vector<std::vector<double>> poseMatrices;
	std::vector<Mat4> posedWorld(jointCount);
	for (std::size_t pivotJoint = 0; pivotJoint < jointCount; ++pivotJoint)
	{
		if (!affectsSkin[pivotJoint])
		{
			continue;
		}
		const int parent = parentIndex[pivotJoint];
		const bool addCompoundParent = parent >= 0 && parentIndex[static_cast<std::size_t>(parent)] >= 0
			&& affectsSkin[static_cast<std::size_t>(parent)];
		for (const VectorMath::Vec3& axis : axes)
		{
			for (const double sign : signs)
			{
				const Mat4 rot = VectorMath::rotationAboutLine({}, axis, sign * angleRad);
				posedLocal[pivotJoint] = VectorMath::multiply(rot, restLocal[pivotJoint]);
				appendSyntheticPose(
					skeleton, order, parentIndex, restWorld, restWorldInv, *skin.influenceJointIndices, posedLocal,
					posedWorld, poseMatrices
				);

				if (addCompoundParent)
				{
					const std::size_t parentIdx = static_cast<std::size_t>(parent);
					posedLocal[parentIdx] = VectorMath::multiply(rot, restLocal[parentIdx]);
					appendSyntheticPose(
						skeleton, order, parentIndex, restWorld, restWorldInv, *skin.influenceJointIndices, posedLocal,
						posedWorld, poseMatrices
					);
					posedLocal[parentIdx] = restLocal[parentIdx];
				}
				posedLocal[pivotJoint] = restLocal[pivotJoint];
			}
		}
	}

	const std::size_t poseCount = poseMatrices.size();
	if (poseCount == 0)
	{
		return result;
	}

	// Stage 1: Evaluate Delta Mush target positions for every vertex in every synthetic pose.
	std::vector<std::vector<VectorMath::Vec3>> poseTargets(poseCount, std::vector<VectorMath::Vec3>(vertexCount));
	ParallelFor::run(
		poseCount, 1,
		[vertexCount]()
		{
			PoseEvalScratch scratch;
			scratch.lbsPositions.resize(3 * vertexCount);
			return scratch;
		},
		[&](std::size_t p, PoseEvalScratch& scratch)
		{
			const double* matrices = poseMatrices[p].data();
			for (std::size_t v = 0; v < vertexCount; ++v)
			{
				const VectorMath::Vec3 rest = pointAt(restPositions.data(), v);
				const double* weights = table.data() + v * influenceCount;
				VectorMath::Vec3 posed{};
				for (std::size_t i = 0; i < influenceCount; ++i)
				{
					if (weights[i] == 0.0)
					{
						continue;
					}
					const VectorMath::Vec3 moved = transformPoint12(matrices + i * kPoseMatrixSize, rest);
					posed.x += weights[i] * moved.x;
					posed.y += weights[i] * moved.y;
					posed.z += weights[i] * moved.z;
				}
				scratch.lbsPositions[3 * v] = posed.x;
				scratch.lbsPositions[3 * v + 1] = posed.y;
				scratch.lbsPositions[3 * v + 2] = posed.z;
			}

			MeshSmoothing::smoothPositions(
				scratch.lbsPositions, adjacency, settings.smoothingIterations, settings.smoothingStep, scratch.smoothedPosed,
				scratch.smoothNext
			);

			for (std::size_t v = 0; v < vertexCount; ++v)
			{
				const double* weights = table.data() + v * influenceCount;
				double blend[9] = {};
				for (std::size_t i = 0; i < influenceCount; ++i)
				{
					if (weights[i] != 0.0)
					{
						const double* m = matrices + i * kPoseMatrixSize;
						for (int e = 0; e < 9; ++e)
						{
							blend[e] += weights[i] * m[e];
						}
					}
				}
				double q[9];
				nearestRotation(blend, q);
				const VectorMath::Vec3 base = pointAt(scratch.smoothedPosed.data(), v);
				const VectorMath::Vec3& d = restDeltas[v];
				poseTargets[p][v] = { base.x + d.x * q[0] + d.y * q[3] + d.z * q[6], base.y + d.x * q[1] + d.y * q[4] + d.z * q[7], base.z + d.x * q[2] + d.y * q[5] + d.z * q[8] };
			}
		}
	);

	std::vector<std::size_t> lockedColumns;
	for (std::size_t i = 0; i < influenceCount; ++i)
	{
		if (isLocked(i))
		{
			lockedColumns.push_back(i);
		}
	}

	// Map global influence index -> active column index (-1 if locked or unused globally).
	std::vector<int> activeColumnOf(influenceCount, -1);
	for (std::size_t k = 0; k < width; ++k)
	{
		activeColumnOf[active[k]] = static_cast<int>(k);
	}

	// Influences whose joints are parent and child: a vertex weighted to one may need the other.
	std::vector<std::vector<unsigned int>> skeletonLinks(influenceCount);
	for (std::size_t a = 0; a < influenceCount; ++a)
	{
		const int ja = (*skin.influenceJointIndices)[a];
		for (std::size_t b = 0; b < influenceCount; ++b)
		{
			const int jb = (*skin.influenceJointIndices)[b];
			if (a != b && ja >= 0 && jb >= 0 && static_cast<std::size_t>(ja) < jointCount
				&& static_cast<std::size_t>(jb) < jointCount
				&& (parentIndex[static_cast<std::size_t>(ja)] == jb || parentIndex[static_cast<std::size_t>(jb)] == ja))
			{
				skeletonLinks[a].push_back(static_cast<unsigned int>(b));
			}
		}
	}
	const unsigned int candidateRings = std::min<unsigned int>(static_cast<unsigned int>(settings.smoothingIterations), kMaxCandidateRings);

	std::vector<double> before(vertexCount * width, 0.0);
	std::vector<double> after(vertexCount * width, 0.0);
	std::vector<double> delta(vertexCount * width, 0.0);
	// Byte array rather than std::vector<bool> because Stage 2 writes entries concurrently across threads.
	std::vector<unsigned char> isSolved(vertexCount, 0);

	// Stage 2: Per-vertex simplex-constrained multi-pose least squares.
	ParallelFor::run(
		vertexCount, kVertexChunkSize,
		[vertexCount, influenceCount]()
		{
			VertexSolveScratch scratch;
			scratch.stamp.assign(vertexCount, 0);
			scratch.influenceMark.assign(influenceCount, 0);
			return scratch;
		},
		[&](std::size_t v, VertexSolveScratch& scratch)
		{
			const double* weights = table.data() + v * influenceCount;
			double* start = before.data() + v * width;
			double* out = after.data() + v * width;
			double total = 0.0;
			for (std::size_t k = 0; k < width; ++k)
			{
				start[k] = weights[active[k]];
				total += start[k];
			}
			std::copy(start, start + width, out);

			const unsigned int nbStart = adjacency.offsets[v];
			const unsigned int nbEnd = adjacency.offsets[v + 1];
			if (total <= kMinimumSum || nbStart == nbEnd)
			{
				return;
			}

			// Candidates are the unlocked influences weighted anywhere in the vertex's neighborhood (the rings the
			// smoothing reaches, capped) plus the skeleton neighbors of those influences. A rough skin that lacks the
			// right joint on a vertex can then gain it, which a 1-ring of the vertex's own weights could not do.
			scratch.generation += 1;
			scratch.marked.clear();
			scratch.frontier.assign(1, static_cast<unsigned int>(v));
			scratch.stamp[v] = scratch.generation;
			for (unsigned int ring = 0; ring <= candidateRings && !scratch.frontier.empty(); ++ring)
			{
				scratch.nextFrontier.clear();
				for (const unsigned int u : scratch.frontier)
				{
					const double* rowU = table.data() + static_cast<std::size_t>(u) * influenceCount;
					for (std::size_t i = 0; i < influenceCount; ++i)
					{
						if (rowU[i] != 0.0 && scratch.influenceMark[i] != scratch.generation)
						{
							scratch.influenceMark[i] = scratch.generation;
							scratch.marked.push_back(static_cast<unsigned int>(i));
						}
					}
					if (ring == candidateRings)
					{
						continue;
					}
					for (unsigned int n = adjacency.offsets[u]; n < adjacency.offsets[u + 1]; ++n)
					{
						const unsigned int w = adjacency.neighbors[n];
						if (scratch.stamp[w] != scratch.generation)
						{
							scratch.stamp[w] = scratch.generation;
							scratch.nextFrontier.push_back(w);
						}
					}
				}
				scratch.frontier.swap(scratch.nextFrontier);
			}
			const std::size_t directMarks = scratch.marked.size();
			for (std::size_t m = 0; m < directMarks; ++m)
			{
				for (const unsigned int linked : skeletonLinks[scratch.marked[m]])
				{
					if (scratch.influenceMark[linked] != scratch.generation)
					{
						scratch.influenceMark[linked] = scratch.generation;
						scratch.marked.push_back(linked);
					}
				}
			}
			scratch.localCols.clear();
			for (const unsigned int i : scratch.marked)
			{
				if (activeColumnOf[i] >= 0)
				{
					scratch.localCols.push_back(static_cast<std::size_t>(activeColumnOf[i]));
				}
			}
			std::sort(scratch.localCols.begin(), scratch.localCols.end());
			const std::size_t localWidth = scratch.localCols.size();
			if (localWidth < 2)
			{
				return;
			}

			const VectorMath::Vec3 restHere = pointAt(restPositions.data(), v);

			// Keep only poses where at least one local candidate influence moves the vertex.
			scratch.relevantPoses.clear();
			for (std::size_t p = 0; p < poseCount; ++p)
			{
				const double* matrices = poseMatrices[p].data();
				bool moves = false;
				for (std::size_t lk = 0; lk < localWidth && !moves; ++lk)
				{
					const std::size_t inf = active[scratch.localCols[lk]];
					const VectorMath::Vec3 cand = transformPoint12(matrices + inf * kPoseMatrixSize, restHere);
					const VectorMath::Vec3 diff = VectorMath::sub(cand, restHere);
					moves = VectorMath::dot(diff, diff) > kPoseMoveThresholdSq;
				}
				if (moves)
				{
					scratch.relevantPoses.push_back(p);
				}
			}
			const std::size_t activePoseCount = scratch.relevantPoses.size();
			if (activePoseCount == 0)
			{
				return;
			}

			scratch.centeredCandidates.resize(activePoseCount * localWidth);
			scratch.wantedPerPose.resize(activePoseCount);
			double totalSpread = 0.0;
			const double invLocalWidth = 1.0 / static_cast<double>(localWidth);

			for (std::size_t ap = 0; ap < activePoseCount; ++ap)
			{
				const std::size_t p = scratch.relevantPoses[ap];
				const double* matrices = poseMatrices[p].data();

				VectorMath::Vec3 fixedPart{};
				for (const std::size_t inf : lockedColumns)
				{
					if (weights[inf] != 0.0)
					{
						const VectorMath::Vec3 moved = transformPoint12(matrices + inf * kPoseMatrixSize, restHere);
						fixedPart = VectorMath::add(fixedPart, VectorMath::scale(moved, weights[inf]));
					}
				}

				VectorMath::Vec3 center{};
				for (std::size_t lk = 0; lk < localWidth; ++lk)
				{
					const std::size_t inf = active[scratch.localCols[lk]];
					const VectorMath::Vec3 cand = transformPoint12(matrices + inf * kPoseMatrixSize, restHere);
					scratch.centeredCandidates[ap * localWidth + lk] = cand;
					center = VectorMath::add(center, cand);
				}
				center = VectorMath::scale(center, invLocalWidth);

				for (std::size_t lk = 0; lk < localWidth; ++lk)
				{
					VectorMath::Vec3& c = scratch.centeredCandidates[ap * localWidth + lk];
					c = VectorMath::sub(c, center);
					totalSpread += VectorMath::dot(c, c);
				}

				const VectorMath::Vec3& target = poseTargets[p][v];
				scratch.wantedPerPose[ap]
					= VectorMath::sub(VectorMath::sub(target, fixedPart), VectorMath::scale(center, total));
			}

			if (totalSpread < kMinimumSpread)
			{
				return;
			}

			scratch.localStart.resize(localWidth);
			for (std::size_t lk = 0; lk < localWidth; ++lk)
			{
				scratch.localStart[lk] = start[scratch.localCols[lk]];
			}
			scratch.localSolved = scratch.localStart;

			// The objective sum over poses of |sum_k w_k C_k - wanted|^2 is a quadratic in w, so fold the poses into a
			// Gram matrix and right-hand side once. Each iteration then costs L^2 whatever the pose count.
			scratch.gram.assign(localWidth * localWidth, 0.0);
			scratch.rhs.assign(localWidth, 0.0);
			for (std::size_t ap = 0; ap < activePoseCount; ++ap)
			{
				const VectorMath::Vec3* cands = scratch.centeredCandidates.data() + ap * localWidth;
				for (std::size_t a = 0; a < localWidth; ++a)
				{
					scratch.rhs[a] += VectorMath::dot(cands[a], scratch.wantedPerPose[ap]);
					for (std::size_t b = a; b < localWidth; ++b)
					{
						scratch.gram[a * localWidth + b] += VectorMath::dot(cands[a], cands[b]);
					}
				}
			}
			for (std::size_t a = 0; a < localWidth; ++a)
			{
				for (std::size_t b = 0; b < a; ++b)
				{
					scratch.gram[a * localWidth + b] = scratch.gram[b * localWidth + a];
				}
			}

			const double pull = kRegularization * totalSpread * invLocalWidth;
			const double step = 1.0 / (2.0 * (totalSpread + pull));
			scratch.grad.resize(localWidth);

			for (unsigned int pass = 0; pass < kSolveIterations; ++pass)
			{
				for (std::size_t a = 0; a < localWidth; ++a)
				{
					double g = -scratch.rhs[a];
					const double* gramRow = scratch.gram.data() + a * localWidth;
					for (std::size_t b = 0; b < localWidth; ++b)
					{
						g += gramRow[b] * scratch.localSolved[b];
					}
					scratch.grad[a] = g + pull * (scratch.localSolved[a] - scratch.localStart[a]);
				}
				for (std::size_t a = 0; a < localWidth; ++a)
				{
					scratch.localSolved[a] -= step * 2.0 * scratch.grad[a];
				}
				projectToSimplex(scratch.localSolved.data(), localWidth, total, scratch.projectionScratch);
			}

			double* change = delta.data() + v * width;
			for (std::size_t lk = 0; lk < localWidth; ++lk)
			{
				change[scratch.localCols[lk]] = scratch.localSolved[lk] - scratch.localStart[lk];
			}
			isSolved[v] = 1;
		}
	);

	// Stage 3: Smooth solved weight deltas across neighbors, blend with envelope, and enforce maxInfluences.
	ParallelFor::run(
		vertexCount, kVertexChunkSize,
		[width]()
		{
			DeltaSmoothScratch scratch;
			scratch.blended.resize(width);
			return scratch;
		},
		[&](std::size_t v, DeltaSmoothScratch& scratch)
		{
			if (!isSolved[v])
			{
				return;
			}
			const double* start = before.data() + v * width;
			const double* change = delta.data() + v * width;
			double* out = after.data() + v * width;
			const double* weights = table.data() + v * influenceCount;

			double total = 0.0;
			for (std::size_t k = 0; k < width; ++k)
			{
				total += start[k];
				scratch.blended[k] = start[k] + change[k];
			}
			if (settings.weightSmoothness > 0.0)
			{
				const unsigned int nbStart = adjacency.offsets[v];
				const unsigned int nbEnd = adjacency.offsets[v + 1];
				const double invCount = 1.0 / static_cast<double>(nbEnd - nbStart);
				for (std::size_t k = 0; k < width; ++k)
				{
					double neighborChange = 0.0;
					for (unsigned int n = nbStart; n < nbEnd; ++n)
					{
						neighborChange += delta[static_cast<std::size_t>(adjacency.neighbors[n]) * width + k];
					}
					scratch.blended[k] = start[k] + (1.0 - settings.weightSmoothness) * change[k]
									   + settings.weightSmoothness * neighborChange * invCount;
				}
				projectToSimplex(scratch.blended.data(), width, total, scratch.projectionScratch);
			}

			for (std::size_t k = 0; k < width; ++k)
			{
				out[k] = start[k] + settings.envelope * (scratch.blended[k] - start[k]);
			}
			if (settings.maxInfluences > 0)
			{
				std::size_t lockedNonZero = 0;
				for (const std::size_t i : lockedColumns)
				{
					lockedNonZero += weights[i] != 0.0 ? 1 : 0;
				}
				const std::size_t limit
					= settings.maxInfluences > lockedNonZero ? settings.maxInfluences - lockedNonZero : 1;
				keepLargestWeights(out, width, limit, total, scratch.keepScratch);
			}
		}
	);

	result.influences = active;
	for (std::size_t v = 0; v < vertexCount; ++v)
	{
		const double* row = after.data() + v * width;
		const double* old = before.data() + v * width;
		bool changed = false;
		for (std::size_t k = 0; k < width && !changed; ++k)
		{
			changed = std::abs(row[k] - old[k]) > kChangedEpsilon;
		}
		if (changed)
		{
			result.vertices.push_back(static_cast<unsigned int>(v));
			result.oldRows.insert(result.oldRows.end(), old, old + width);
			result.newRows.insert(result.newRows.end(), row, row + width);
		}
	}
	return result;
}

bool bakeDeltaMushSkinWeights(
	const SkinWeights& start,
	const Skeleton& skeleton,
	const std::vector<double>& restPositions,
	const MeshAdjacency& adjacency,
	const DeltaMushBakeSettings& settings,
	SkinWeights& baked
)
{
	const std::size_t vertexCount = start.weights.size();
	const std::size_t influenceCount = start.influences.size();
	if (vertexCount == 0 || influenceCount == 0 || start.vertexCount != vertexCount
		|| adjacency.vertexCount() != vertexCount || restPositions.size() < 3 * vertexCount)
	{
		return false;
	}
	std::vector<int> influenceJoints(influenceCount);
	for (std::size_t i = 0; i < influenceCount; ++i)
	{
		influenceJoints[i] = findSkeletonJoint(skeleton, start.influences[i]);
		if (influenceJoints[i] < 0)
		{
			return false;
		}
	}

	const WeightFetch fetch = [&start, influenceCount](const std::vector<unsigned int>& vertices, std::vector<double>& out)
	{
		out.assign(vertices.size() * influenceCount, 0.0);
		for (std::size_t k = 0; k < vertices.size(); ++k)
		{
			for (const auto& entry : start.weights[vertices[k]])
			{
				out[k * influenceCount + entry.first] = entry.second;
			}
		}
	};
	const DeltaMushBakeSkin skin{ &restPositions, &adjacency, &skeleton, &influenceJoints };
	const SmoothedWeights solved = bakeDeltaMushWeights(vertexCount, influenceCount, settings, skin, fetch);

	baked = start;
	const std::size_t width = solved.influences.size();
	std::vector<bool> solvedInfluence(influenceCount, false);
	for (const unsigned int i : solved.influences)
	{
		solvedInfluence[i] = true;
	}
	for (std::size_t r = 0; r < solved.vertices.size(); ++r)
	{
		auto& entries = baked.weights[solved.vertices[r]];
		const auto isSolved = [&solvedInfluence](const std::pair<unsigned int, double>& entry)
		{
			return solvedInfluence[entry.first];
		};
		entries.erase(std::remove_if(entries.begin(), entries.end(), isSolved), entries.end());
		for (std::size_t k = 0; k < width; ++k)
		{
			if (solved.newRows[r * width + k] > 0.0)
			{
				entries.emplace_back(solved.influences[k], solved.newRows[r * width + k]);
			}
		}
		std::sort(entries.begin(), entries.end());
	}
	return true;
}
