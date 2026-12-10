// core/RbfSolve: the kernels, the distances, the solve and the combo product (design/rbf-and-remap.md).
//
// Hand-worked numbers:
//   Kernel at d = radius: gaussian exp(-1), inverse quadratic 1/2, linear d.
//   Poses at 1 and 3 on one float driver, plus the implicit rest at 0: nearest-neighbour distances 1, 1, 2, so the automatic
//   radius is 1.5 * (1 + 1 + 2) / 3 = 2.
//   A quarter turn about Z is pi / 2 from the identity. A move of (3, 4, 0) is 5.

#include "CoreTests.h"

#include "core/RbfSolve.h"

#include <cmath>
#include <string>
#include <vector>

namespace
{
	using FixupBlend::Trs;
	using FixupBlend::Vector9;
	using RbfSolve::DriverMode;
	using RbfSolve::Kernel;
	using RbfSolve::Metric;
	using RbfSolve::Settings;
	using RbfSolve::Solver;

	constexpr double kTolerance{ 1.0e-6 };

	Pose floatPose(const std::string& name, std::initializer_list<std::pair<std::string, double>> values)
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Base;
		for (const auto& [id, number] : values)
		{
			DriverValue value;
			value.isFloat = true;
			value.number = number;
			pose.drivers[id] = value;
		}
		return pose;
	}

	Pose comboPose(const std::string& name, std::vector<std::string> parents)
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Combo;
		pose.parents = std::move(parents);
		return pose;
	}

	Pose turnPose(const std::string& name, const std::string& id, double x, double y, double z)
	{
		Pose pose;
		pose.name = name;
		pose.kind = PoseKind::Base;
		DriverValue value;
		value.motion.rotateDegrees = { x, y, z };
		pose.drivers[id] = value;
		return pose;
	}

	Settings floatSettings(Kernel kernel)
	{
		Settings settings;
		settings.mode = DriverMode::Float;
		settings.kernel = kernel;
		return settings;
	}

	std::vector<double> evaluateAt(Solver& solver, std::vector<double> input)
	{
		std::vector<double> weights(solver.poseCount());
		solver.evaluate(input.data(), weights.data());
		return weights;
	}
}

CORE_TEST(rbfKernelValues)
{
	CHECK_CLOSE(RbfSolve::kernelValue(Kernel::Gaussian, 2.0, 2.0), std::exp(-1.0), 1.0e-12);
	CHECK_CLOSE(RbfSolve::kernelValue(Kernel::Gaussian, 0.0, 2.0), 1.0, 1.0e-12);
	CHECK_CLOSE(RbfSolve::kernelValue(Kernel::InverseQuadratic, 2.0, 2.0), 0.5, 1.0e-12);
	CHECK_CLOSE(RbfSolve::kernelValue(Kernel::Linear, 2.5, 99.0), 2.5, 1.0e-12);
}

CORE_TEST(rbfMatrixDistances)
{
	const VectorMath::Mat4 identity;
	Trs turn;
	turn.rotateDegrees = { 0.0, 0.0, 90.0 };
	turn.translate = { 3.0, 4.0, 0.0 };
	const VectorMath::Mat4 moved = FixupBlend::toMatrix(turn);
	CHECK_CLOSE(RbfSolve::rotationAngle(identity, moved), VectorMath::kPi / 2.0, 1.0e-9);
	CHECK_CLOSE(RbfSolve::matrixDistance(identity, moved, Metric::Rotation, 1.0), VectorMath::kPi / 2.0, 1.0e-9);
	CHECK_CLOSE(RbfSolve::matrixDistance(identity, moved, Metric::Translation, 1.0), 5.0, 1.0e-9);
	const double pi2 = VectorMath::kPi / 2.0;
	CHECK_CLOSE(RbfSolve::matrixDistance(identity, moved, Metric::Full, 0.5), std::sqrt(pi2 * pi2 + 2.5 * 2.5), 1.0e-9);
	// Scale does not count as a rotation.
	Trs scaled;
	scaled.scale = { 2.0, 3.0, 4.0 };
	CHECK_CLOSE(RbfSolve::rotationAngle(identity, FixupBlend::toMatrix(scaled)), 0.0, 1.0e-9);
}

CORE_TEST(rbfAutomaticRadiusIsTheMeanNearestNeighbourTimesOnePointFive)
{
	PoseSet set;
	set.poses = { floatPose("one", { { "a.x", 1.0 } }), floatPose("three", { { "a.x", 3.0 } }) };
	Solver solver;
	std::string error;
	CHECK(solver.configure(set, { "a.x" }, {}, floatSettings(Kernel::Gaussian), error));
	CHECK_CLOSE(solver.radius(), 2.0, 1.0e-12);

	Settings fixed = floatSettings(Kernel::Gaussian);
	fixed.radius = 0.75;
	CHECK(solver.configure(set, { "a.x" }, {}, fixed, error));
	CHECK_CLOSE(solver.radius(), 0.75, 1.0e-12);
}

CORE_TEST(rbfWeightIsOneAtItsOwnPoseAndZeroAtEveryOther)
{
	PoseSet set;
	set.poses = { floatPose("a", { { "d.x", 1.0 }, { "d.y", 0.0 } }), floatPose("b", { { "d.x", 0.0 }, { "d.y", 2.0 } }),
		floatPose("c", { { "d.x", 1.5 }, { "d.y", 1.5 } }), floatPose("sketch", {}) };
	set.poses[3].kind = PoseKind::Undefined;
	set.poses[3].drivers.clear();
	const std::vector<std::vector<double>> locations{ { 1.0, 0.0 }, { 0.0, 2.0 }, { 1.5, 1.5 } };

	for (const Kernel kernel : { Kernel::Gaussian, Kernel::InverseQuadratic, Kernel::Linear })
	{
		Solver solver;
		std::string error;
		CHECK(solver.configure(set, { "d.x", "d.y" }, {}, floatSettings(kernel), error));
		for (std::size_t pose = 0; pose < locations.size(); ++pose)
		{
			const std::vector<double> weights = evaluateAt(solver, locations[pose]);
			for (std::size_t other = 0; other < locations.size(); ++other)
			{
				CHECK_CLOSE(weights[other], other == pose ? 1.0 : 0.0, kTolerance);
			}
			CHECK(weights[3] == 0.0);
		}
		// The rest is all zero, and so is an undefined pose.
		const std::vector<double> atRest = evaluateAt(solver, { 0.0, 0.0 });
		for (const double weight : atRest)
		{
			CHECK_CLOSE(weight, 0.0, kTolerance);
		}
	}
}

CORE_TEST(rbfWeightsStayInZeroToOne)
{
	PoseSet set;
	set.poses = { floatPose("a", { { "d.x", 1.0 } }), floatPose("b", { { "d.x", 1.4 } }), floatPose("c", { { "d.x", 2.0 } }) };
	Solver solver;
	std::string error;
	CHECK(solver.configure(set, { "d.x" }, {}, floatSettings(Kernel::Gaussian), error));
	for (double x = -1.0; x <= 4.0; x += 0.05)
	{
		for (const double weight : evaluateAt(solver, { x }))
		{
			CHECK(weight >= 0.0 && weight <= 1.0);
		}
	}
}

CORE_TEST(rbfMatrixDriversAreExactAtTheirPoses)
{
	PoseSet set;
	set.poses = { turnPose("raise", "arm.start", 0.0, 0.0, 90.0), turnPose("forward", "arm.start", 0.0, 90.0, 0.0),
		turnPose("twist", "arm.start", 90.0, 0.0, 0.0) };
	Solver solver;
	std::string error;
	CHECK(solver.configure(set, { "arm.start" }, {}, Settings(), error));
	CHECK(solver.inputCount() == 16);
	for (std::size_t pose = 0; pose < 3; ++pose)
	{
		const VectorMath::Mat4 m = FixupBlend::toMatrix(set.poses[pose].drivers.at("arm.start").motion);
		std::vector<double> input;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				input.push_back(m.m[r][c]);
			}
		}
		const std::vector<double> weights = evaluateAt(solver, input);
		for (std::size_t other = 0; other < 3; ++other)
		{
			CHECK_CLOSE(weights[other], other == pose ? 1.0 : 0.0, kTolerance);
		}
	}
	// At rest (the identity) nothing fires.
	const VectorMath::Mat4 identity;
	std::vector<double> input;
	for (int r = 0; r < 4; ++r)
	{
		for (int c = 0; c < 4; ++c)
		{
			input.push_back(identity.m[r][c]);
		}
	}
	for (const double weight : evaluateAt(solver, input))
	{
		CHECK_CLOSE(weight, 0.0, kTolerance);
	}
}

CORE_TEST(rbfCoincidentPosesAreRejectedWithBothNames)
{
	PoseSet set;
	set.poses = { floatPose("first", { { "d.x", 1.0 } }), floatPose("second", { { "d.x", 1.00001 } }) };
	Solver solver;
	std::string error;
	CHECK(!solver.configure(set, { "d.x" }, {}, floatSettings(Kernel::Gaussian), error));
	CHECK(error.find("'first'") != std::string::npos);
	CHECK(error.find("'second'") != std::string::npos);
}

CORE_TEST(rbfAPoseAtRestIsRejected)
{
	PoseSet set;
	set.poses = { floatPose("away", { { "d.x", 1.0 } }), floatPose("nothing", { { "d.x", 0.0 } }) };
	Solver solver;
	std::string error;
	CHECK(!solver.configure(set, { "d.x" }, {}, floatSettings(Kernel::Gaussian), error));
	CHECK(error.find("'nothing'") != std::string::npos);
	CHECK(error.find("rest") != std::string::npos);
}

CORE_TEST(rbfRejectsADriverValueOfTheWrongKind)
{
	PoseSet set;
	set.poses = { turnPose("raise", "arm.start", 0.0, 0.0, 90.0) };
	Solver solver;
	std::string error;
	CHECK(!solver.configure(set, { "arm.start" }, {}, floatSettings(Kernel::Gaussian), error));
	CHECK(error.find("'raise'") != std::string::npos);
}

CORE_TEST(rbfComboWeightIsTheProductOfItsParents)
{
	PoseSet set;
	set.poses = { floatPose("a", { { "d.x", 1.0 }, { "d.y", 0.0 } }), floatPose("b", { { "d.x", 0.0 }, { "d.y", 1.0 } }),
		comboPose("ab", { "a", "b" }) };
	Solver solver;
	std::string error;
	CHECK(solver.configure(set, { "d.x", "d.y" }, {}, floatSettings(Kernel::Gaussian), error));
	for (const std::vector<double>& input : std::vector<std::vector<double>>{ { 0.7, 0.4 }, { 1.0, 1.0 }, { 0.2, 0.9 } })
	{
		const std::vector<double> weights = evaluateAt(solver, input);
		CHECK_CLOSE(weights[2], weights[0] * weights[1], 1.0e-12);
	}
	// Alone, a parent leaves the combo at 0.
	CHECK_CLOSE(evaluateAt(solver, { 1.0, 0.0 })[2], 0.0, kTolerance);
}

CORE_TEST(rbfCapturedResidualLandsOnThePosedValue)
{
	PoseSet set;
	set.poses = { floatPose("a", { { "d.x", 1.0 }, { "d.y", 0.0 } }), floatPose("b", { { "d.x", 0.0 }, { "d.y", 1.0 } }),
		comboPose("ab", { "a", "b" }) };
	Solver solver;
	std::string error;
	CHECK(solver.configure(set, { "d.x", "d.y" }, {}, floatSettings(Kernel::Gaussian), error));

	Trs fixupA;
	fixupA.translate = { 1.0, 0.0, 0.0 };
	Trs fixupB;
	fixupB.rotateDegrees = { 0.0, 30.0, 0.0 };
	Trs posedTrs;
	posedTrs.translate = { 1.5, 0.25, 0.0 };
	posedTrs.rotateDegrees = { 0.0, 50.0, 0.0 };
	const Vector9 posed = FixupBlend::toVector(posedTrs);
	std::vector<Vector9> fixups{ FixupBlend::toVector(fixupA), FixupBlend::toVector(fixupB), Vector9{} };

	// The animator poses both drivers where the combo should land.
	const std::vector<double> weights = evaluateAt(solver, { 0.8, 0.9 });
	CHECK(RbfSolve::captureResidual(posed, weights.data(), fixups, 2, fixups[2]));

	const Vector9 landed = FixupBlend::blend(weights.data(), fixups.data(), fixups.size());
	for (std::size_t k = 0; k < FixupBlend::kVectorSize; ++k)
	{
		CHECK_CLOSE(landed[k], posed[k], 1.0e-9);
	}

	// A and B on their own still land on what was authored for them.
	const std::vector<double> atA = evaluateAt(solver, { 1.0, 0.0 });
	const Vector9 blendedA = FixupBlend::blend(atA.data(), fixups.data(), fixups.size());
	for (std::size_t k = 0; k < FixupBlend::kVectorSize; ++k)
	{
		CHECK_CLOSE(blendedA[k], FixupBlend::toVector(fixupA)[k], 1.0e-6);
	}
}

CORE_TEST(rbfCaptureNeedsTheLiveDriversNearThePose)
{
	const double weights[2]{ 1.0, 0.0 };
	const std::vector<Vector9> fixups(2);
	Vector9 residual{};
	CHECK(!RbfSolve::captureResidual(Vector9{}, weights, fixups, 1, residual));
}
