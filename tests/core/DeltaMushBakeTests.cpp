// core/DeltaMushBake: multi-pose simplex solve, zero-weight joint filtering, locks, max influences and validation.

#include "CoreTests.h"

#include "core/DeltaMushBake.h"
#include "core/MeshSmoothing.h"
#include "core/VectorMath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace
{
	constexpr double kTolerance{ 1.0e-9 };

	std::array<double, 16> translationMat4(double x, double y, double z)
	{
		return { 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, x, y, z, 1.0 };
	}

	SkeletonJoint makeJoint(const char* side, const char* usage, const char* name, double y, const char* parentUsage)
	{
		SkeletonJoint joint;
		joint.markup.side = side;
		joint.markup.usage = usage;
		joint.name = name;
		if (parentUsage)
		{
			joint.hasParent = true;
			joint.parent = { side, parentUsage };
		}
		joint.restLocal = translationMat4(0.0, y, 0.0);
		return joint;
	}

	// 8-sided cylinder along +Y from y=0 to y=4 (5 rings of 8 vertices = 40 vertices) with cap-free quad rings.
	struct CylinderFixture
	{
		std::vector<double> restPositions;
		MeshAdjacency adjacency;
		Skeleton skeleton;
		std::vector<int> influenceJoints;
		std::vector<double> weights;
		std::size_t vertexCount = 0;
		std::size_t influenceCount = 0;
	};

	CylinderFixture makeTwoJointCylinder(bool hardSplit)
	{
		CylinderFixture f;
		constexpr std::size_t kRings = 5;
		constexpr std::size_t kSides = 8;
		f.vertexCount = kRings * kSides;
		f.restPositions.resize(3 * f.vertexCount);

		for (std::size_t r = 0; r < kRings; ++r)
		{
			const double y = static_cast<double>(r);
			for (std::size_t s = 0; s < kSides; ++s)
			{
				const double theta = 2.0 * VectorMath::kPi * static_cast<double>(s) / static_cast<double>(kSides);
				const std::size_t v = r * kSides + s;
				f.restPositions[3 * v] = std::cos(theta);
				f.restPositions[3 * v + 1] = y;
				f.restPositions[3 * v + 2] = std::sin(theta);
			}
		}

		std::vector<int> counts;
		std::vector<int> connects;
		for (std::size_t r = 0; r + 1 < kRings; ++r)
		{
			for (std::size_t s = 0; s < kSides; ++s)
			{
				const std::size_t nextS = (s + 1) % kSides;
				counts.push_back(4);
				connects.push_back(static_cast<int>(r * kSides + s));
				connects.push_back(static_cast<int>(r * kSides + nextS));
				connects.push_back(static_cast<int>((r + 1) * kSides + nextS));
				connects.push_back(static_cast<int>((r + 1) * kSides + s));
			}
		}
		f.adjacency = buildMeshAdjacency(counts, connects, f.vertexCount);

		f.skeleton.joints.push_back(makeJoint("Center", "a", "a_00_M_JNT", 0.0, nullptr));
		f.skeleton.joints.push_back(makeJoint("Center", "b", "b_00_M_JNT", 2.0, "a"));
		sortSkeletonJoints(f.skeleton);

		f.influenceCount = 2;
		f.influenceJoints = { findSkeletonJoint(f.skeleton, { "Center", "a" }), findSkeletonJoint(f.skeleton, { "Center", "b" }) };
		f.weights.assign(f.vertexCount * f.influenceCount, 0.0);
		for (std::size_t r = 0; r < kRings; ++r)
		{
			const double wB = hardSplit ? (r >= 2 ? 1.0 : 0.0) : (static_cast<double>(r) / 4.0);
			const double wA = 1.0 - wB;
			for (std::size_t s = 0; s < kSides; ++s)
			{
				const std::size_t v = r * kSides + s;
				f.weights[v * 2] = wA;
				f.weights[v * 2 + 1] = wB;
			}
		}
		return f;
	}

	WeightFetch fetchFromTable(const std::vector<double>& table, std::size_t influenceCount)
	{
		return [&table, influenceCount](const std::vector<unsigned int>& vertices, std::vector<double>& out)
		{
			out.resize(vertices.size() * influenceCount);
			for (std::size_t k = 0; k < vertices.size(); ++k)
			{
				const double* src = table.data() + static_cast<std::size_t>(vertices[k]) * influenceCount;
				std::copy(src, src + influenceCount, out.data() + k * influenceCount);
			}
		};
	}

	std::vector<double> applyResult(const std::vector<double>& initial, std::size_t influenceCount, const SmoothedWeights& solved)
	{
		std::vector<double> updated = initial;
		const std::size_t width = solved.influences.size();
		for (std::size_t r = 0; r < solved.vertices.size(); ++r)
		{
			double* row = updated.data() + static_cast<std::size_t>(solved.vertices[r]) * influenceCount;
			for (std::size_t k = 0; k < width; ++k)
			{
				row[solved.influences[k]] = solved.newRows[r * width + k];
			}
		}
		return updated;
	}

	// Measures max seam edge-length error and mean squared error to Delta Mush targets for a 30-degree Z bend of joint b.
	struct BendMetrics
	{
		double maxSeamEdgeError = 0.0;
		double deltaMushTargetMse = 0.0;
	};

	BendMetrics measureBendMetrics(const CylinderFixture& f, const std::vector<double>& weights)
	{
		const double angle = VectorMath::toRadians(30.0);
		const double c = std::cos(angle);
		const double s = std::sin(angle);
		std::vector<VectorMath::Vec3> posed(f.vertexCount);
		for (std::size_t v = 0; v < f.vertexCount; ++v)
		{
			const VectorMath::Vec3 p{ f.restPositions[3 * v], f.restPositions[3 * v + 1], f.restPositions[3 * v + 2] };
			// Joint a is at identity; joint b rotates around (0, 2, 0) about Z.
			const double dy = p.y - 2.0;
			const VectorMath::Vec3 pB{ p.x * c - dy * s, 2.0 + p.x * s + dy * c, p.z };
			const double wA = weights[v * 2];
			const double wB = weights[v * 2 + 1];
			posed[v] = { wA * p.x + wB * pB.x, wA * p.y + wB * pB.y, wA * p.z + wB * pB.z };
		}

		// The Delta Mush reference with the bake's default smoothing (the same iterations and step the solver targets),
		// on the seam rings 1..2.
		const DeltaMushBakeSettings defaults;
		std::vector<double> posedFlat(3 * f.vertexCount);
		for (std::size_t v = 0; v < f.vertexCount; ++v)
		{
			posedFlat[3 * v] = posed[v].x;
			posedFlat[3 * v + 1] = posed[v].y;
			posedFlat[3 * v + 2] = posed[v].z;
		}
		std::vector<double> smoothedRest;
		std::vector<double> smoothedPosed;
		std::vector<double> scratch;
		MeshSmoothing::smoothPositions(
			f.restPositions, f.adjacency, defaults.smoothingIterations, defaults.smoothingStep, smoothedRest, scratch
		);
		MeshSmoothing::smoothPositions(
			posedFlat, f.adjacency, defaults.smoothingIterations, defaults.smoothingStep, smoothedPosed, scratch
		);

		BendMetrics metrics;
		for (std::size_t v = 8; v < 24; ++v)
		{
			const VectorMath::Vec3 restSelf = VectorMath::pointAt(f.restPositions.data(), v);
			const unsigned int start = f.adjacency.offsets[v];
			const unsigned int end = f.adjacency.offsets[v + 1];
			for (unsigned int n = start; n < end; ++n)
			{
				const unsigned int nb = f.adjacency.neighbors[n];
				const VectorMath::Vec3 restNb = VectorMath::pointAt(f.restPositions.data(), nb);
				const double restLen = VectorMath::length(VectorMath::sub(restSelf, restNb));
				const double posedLen = VectorMath::length(VectorMath::sub(posed[v], posed[nb]));
				metrics.maxSeamEdgeError = std::max(metrics.maxSeamEdgeError, std::abs(posedLen - restLen));
			}
			const VectorMath::Vec3 restDelta = VectorMath::sub(restSelf, VectorMath::pointAt(smoothedRest.data(), v));
			const double localAngle = weights[v * 2 + 1] * angle;
			const VectorMath::Vec3 rotDelta = VectorMath::rotateAboutAxis(restDelta, { 0.0, 0.0, 1.0 }, localAngle);
			const VectorMath::Vec3 target = VectorMath::add(VectorMath::pointAt(smoothedPosed.data(), v), rotDelta);
			const VectorMath::Vec3 diff = VectorMath::sub(posed[v], target);
			metrics.deltaMushTargetMse += VectorMath::dot(diff, diff);
		}
		metrics.deltaMushTargetMse /= 16.0;
		return metrics;
	}
}

CORE_TEST(deltaMushBakeRejectsInvalidSettingsAndInputs)
{
	const CylinderFixture f = makeTwoJointCylinder(true);
	DeltaMushBakeSkin skin{ &f.restPositions, &f.adjacency, &f.skeleton, &f.influenceJoints };
	const WeightFetch fetch = fetchFromTable(f.weights, f.influenceCount);

	DeltaMushBakeSettings bad;
	bad.smoothingIterations = 0;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());

	bad = {};
	bad.smoothingStep = 0.0;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());
	bad.smoothingStep = 1.1;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());

	bad = {};
	bad.envelope = 0.0;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());
	bad.envelope = 1.5;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());

	bad = {};
	bad.weightSmoothness = -0.1;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());
	bad.weightSmoothness = 1.2;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());

	bad = {};
	bad.poseAngleDegrees = 0.0;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());
	bad.poseAngleDegrees = 180.0;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, bad, skin, fetch).vertices.empty());

	DeltaMushBakeSkin nullSkin;
	CHECK(bakeDeltaMushWeights(f.vertexCount, f.influenceCount, {}, nullSkin, fetch).vertices.empty());
}

CORE_TEST(deltaMushBakeSolvesHardSplitAndReducesBendStretchError)
{
	const CylinderFixture f = makeTwoJointCylinder(true);
	DeltaMushBakeSkin skin{ &f.restPositions, &f.adjacency, &f.skeleton, &f.influenceJoints };
	const SmoothedWeights solved = bakeDeltaMushWeights(
		f.vertexCount, f.influenceCount, DeltaMushBakeSettings{}, skin, fetchFromTable(f.weights, f.influenceCount)
	);
	CHECK(!solved.vertices.empty());

	const std::vector<double> baked = applyResult(f.weights, f.influenceCount, solved);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		const double w0 = baked[v * 2];
		const double w1 = baked[v * 2 + 1];
		CHECK(w0 >= -kTolerance && w1 >= -kTolerance);
		CHECK_CLOSE(w0 + w1, 1.0, kTolerance);
	}

	const BendMetrics initial = measureBendMetrics(f, f.weights);
	const BendMetrics bakedMetrics = measureBendMetrics(f, baked);
	CHECK(bakedMetrics.maxSeamEdgeError < initial.maxSeamEdgeError);
	// Only a direction is held here: this fixture is five rings, so ten smoothing passes flatten it and no weights can
	// reach the smoothed target. How close the bake gets on a real mesh is measured against Maya's deltaMush in
	// test_bake_delta_mush.
	CHECK(bakedMetrics.deltaMushTargetMse < initial.deltaMushTargetMse);
	// The first ring of joint b gave up weight to joint a.
	CHECK(baked[16 * 2 + 1] > 0.5 && baked[16 * 2 + 1] < 0.95);
}

CORE_TEST(deltaMushBakeFromWeightsFileMatchesTheTableSolve)
{
	const CylinderFixture f = makeTwoJointCylinder(true);
	SkinWeights start;
	start.vertexCount = static_cast<unsigned int>(f.vertexCount);
	start.influences = { { "Center", "a" }, { "Center", "b" } };
	start.weights.resize(f.vertexCount);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		for (unsigned int i = 0; i < 2; ++i)
		{
			if (f.weights[v * 2 + i] != 0.0)
			{
				start.weights[v].emplace_back(i, f.weights[v * 2 + i]);
			}
		}
	}

	SkinWeights baked;
	CHECK(bakeDeltaMushSkinWeights(start, f.skeleton, f.restPositions, f.adjacency, DeltaMushBakeSettings{}, baked));

	DeltaMushBakeSkin skin{ &f.restPositions, &f.adjacency, &f.skeleton, &f.influenceJoints };
	const SmoothedWeights solved = bakeDeltaMushWeights(
		f.vertexCount, f.influenceCount, DeltaMushBakeSettings{}, skin, fetchFromTable(f.weights, f.influenceCount)
	);
	const std::vector<double> expected = applyResult(f.weights, f.influenceCount, solved);
	CHECK(baked.weights.size() == f.vertexCount);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		double rowSum = 0.0;
		for (const auto& entry : baked.weights[v])
		{
			CHECK(entry.second > 0.0);
			CHECK_CLOSE(entry.second, expected[v * 2 + entry.first], kTolerance);
			rowSum += entry.second;
		}
		CHECK_CLOSE(rowSum, 1.0, kTolerance);
	}

	// An influence that is not a joint of the skeleton, or a table of the wrong size, is refused and leaves `baked` alone.
	SkinWeights unchanged = baked;
	SkinWeights stranger = start;
	stranger.influences[1] = { "Center", "nowhere" };
	CHECK(!bakeDeltaMushSkinWeights(stranger, f.skeleton, f.restPositions, f.adjacency, DeltaMushBakeSettings{}, unchanged));
	CHECK(unchanged.weights == baked.weights);
	SkinWeights shortTable = start;
	shortTable.weights.pop_back();
	CHECK(!bakeDeltaMushSkinWeights(shortTable, f.skeleton, f.restPositions, f.adjacency, DeltaMushBakeSettings{}, unchanged));
}

CORE_TEST(deltaMushBakeRespectsLockedInfluencesAndMaxInfluences)
{
	CylinderFixture f = makeTwoJointCylinder(true);
	f.skeleton.joints.push_back(makeJoint("Center", "c", "c_00_M_JNT", 2.0, "b"));
	sortSkeletonJoints(f.skeleton);
	f.influenceCount = 3;
	f.influenceJoints = {
		findSkeletonJoint(f.skeleton, { "Center", "a" }),
		findSkeletonJoint(f.skeleton, { "Center", "b" }),
		findSkeletonJoint(f.skeleton, { "Center", "c" })
	};
	std::vector<double> threeWeights(f.vertexCount * 3, 0.0);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		// Influence 2 carries a fixed 0.3 locked weight everywhere; 0 and 1 share the remaining 0.7.
		threeWeights[v * 3] = 0.7 * f.weights[v * 2];
		threeWeights[v * 3 + 1] = 0.7 * f.weights[v * 2 + 1];
		threeWeights[v * 3 + 2] = 0.3;
	}
	f.weights = std::move(threeWeights);

	DeltaMushBakeSettings settings;
	settings.locked = { false, false, true };
	settings.maxInfluences = 2; // 1 locked + at most 1 unlocked

	DeltaMushBakeSkin skin{ &f.restPositions, &f.adjacency, &f.skeleton, &f.influenceJoints };
	const SmoothedWeights solved = bakeDeltaMushWeights(
		f.vertexCount, f.influenceCount, settings, skin, fetchFromTable(f.weights, f.influenceCount)
	);
	CHECK(std::find(solved.influences.begin(), solved.influences.end(), 2u) == solved.influences.end());

	const std::vector<double> baked = applyResult(f.weights, f.influenceCount, solved);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		CHECK_CLOSE(baked[v * 3 + 2], 0.3, kTolerance);
		CHECK_CLOSE(baked[v * 3] + baked[v * 3 + 1], 0.7, kTolerance);
		std::size_t nonZero = 0;
		for (std::size_t i = 0; i < 3; ++i)
		{
			if (baked[v * 3 + i] > kTolerance)
			{
				++nonZero;
			}
		}
		CHECK(nonZero <= 2);
	}
}

CORE_TEST(deltaMushBakeEnvelopeHalfAndZeroWeightInfluenceFiltering)
{
	const CylinderFixture base = makeTwoJointCylinder(true);
	DeltaMushBakeSkin baseSkin{ &base.restPositions, &base.adjacency, &base.skeleton, &base.influenceJoints };
	const SmoothedWeights full = bakeDeltaMushWeights(
		base.vertexCount, base.influenceCount, DeltaMushBakeSettings{}, baseSkin,
		fetchFromTable(base.weights, base.influenceCount)
	);

	DeltaMushBakeSettings halfSettings;
	halfSettings.envelope = 0.5;
	const SmoothedWeights half = bakeDeltaMushWeights(
		base.vertexCount, base.influenceCount, halfSettings, baseSkin,
		fetchFromTable(base.weights, base.influenceCount)
	);
	CHECK(full.vertices == half.vertices);
	for (std::size_t k = 0; k < full.newRows.size(); ++k)
	{
		CHECK_CLOSE(half.newRows[k], 0.5 * full.oldRows[k] + 0.5 * full.newRows[k], kTolerance);
	}

	// Add an unused child joint + unused unmapped influence carrying 0 weight everywhere.
	// Zero-weight filtering must skip poses for the unused branch, matching the base solve exactly.
	CylinderFixture extended = base;
	extended.skeleton.joints.push_back(makeJoint("Center", "unused", "unused_00_M_JNT", 5.0, "b"));
	sortSkeletonJoints(extended.skeleton);
	extended.influenceCount = 4;
	extended.influenceJoints = {
		findSkeletonJoint(extended.skeleton, { "Center", "a" }),
		findSkeletonJoint(extended.skeleton, { "Center", "b" }),
		findSkeletonJoint(extended.skeleton, { "Center", "unused" }),
		-1
	};
	extended.weights.assign(extended.vertexCount * 4, 0.0);
	for (std::size_t v = 0; v < extended.vertexCount; ++v)
	{
		extended.weights[v * 4] = base.weights[v * 2];
		extended.weights[v * 4 + 1] = base.weights[v * 2 + 1];
	}

	DeltaMushBakeSkin extSkin{ &extended.restPositions, &extended.adjacency, &extended.skeleton, &extended.influenceJoints };
	const SmoothedWeights extSolved = bakeDeltaMushWeights(
		extended.vertexCount, extended.influenceCount, DeltaMushBakeSettings{}, extSkin,
		fetchFromTable(extended.weights, extended.influenceCount)
	);
	CHECK(extSolved.vertices == full.vertices);
	CHECK(extSolved.influences == full.influences);
	CHECK(extSolved.newRows.size() == full.newRows.size());
	for (std::size_t k = 0; k < full.newRows.size(); ++k)
	{
		CHECK_CLOSE(extSolved.newRows[k], full.newRows[k], 1.0e-12);
	}
}

CORE_TEST(deltaMushBakeMultiJointChainHandlesCompoundPoses)
{
	CylinderFixture f = makeTwoJointCylinder(true);
	f.skeleton.joints.push_back(makeJoint("Center", "c", "c_00_M_JNT", 1.0, "b"));
	sortSkeletonJoints(f.skeleton);
	f.influenceCount = 3;
	f.influenceJoints = {
		findSkeletonJoint(f.skeleton, { "Center", "a" }),
		findSkeletonJoint(f.skeleton, { "Center", "b" }),
		findSkeletonJoint(f.skeleton, { "Center", "c" })
	};
	f.weights.assign(f.vertexCount * 3, 0.0);
	for (std::size_t r = 0; r < 5; ++r)
	{
		const std::size_t owner = r < 2 ? 0 : (r < 3 ? 1 : 2);
		for (std::size_t s = 0; s < 8; ++s)
		{
			f.weights[(r * 8 + s) * 3 + owner] = 1.0;
		}
	}

	DeltaMushBakeSkin skin{ &f.restPositions, &f.adjacency, &f.skeleton, &f.influenceJoints };
	const SmoothedWeights solved = bakeDeltaMushWeights(
		f.vertexCount, f.influenceCount, DeltaMushBakeSettings{}, skin,
		fetchFromTable(f.weights, f.influenceCount)
	);
	CHECK(!solved.vertices.empty());
	const std::vector<double> baked = applyResult(f.weights, f.influenceCount, solved);
	for (std::size_t v = 0; v < f.vertexCount; ++v)
	{
		const double sum = baked[v * 3] + baked[v * 3 + 1] + baked[v * 3 + 2];
		CHECK_CLOSE(sum, 1.0, kTolerance);
	}
}
