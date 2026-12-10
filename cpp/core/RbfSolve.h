#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// The weights of a pose solver: a radial basis function solve over the poses' driver locations. Each base pose gets a weight
// that is exactly 1 at its own location and exactly 0 at every other pose's, so an authored fixup is reproduced as authored.
// One implicit rest pose sits at the all-rest input with every weight 0, so the rig at rest takes no fixup. A combo's weight is
// the product of its parents' weights. Everything that allocates happens in configure; evaluate allocates nothing.

#include "FixupBlend.h"
#include "PoseSet.h"
#include "VectorMath.h"

#include <cstddef>
#include <string>
#include <vector>

namespace RbfSolve
{
	enum class Kernel
	{
		Gaussian,            // exp(-(d / radius)^2)
		InverseQuadratic,    // 1 / (1 + (d / radius)^2)
		Linear               // d, with no radius
	};

	enum class Metric
	{
		Rotation,       // the geodesic angle between the rotations, in radians
		Translation,    // the distance between the origins
		Full            // sqrt(angle^2 + (translationScale * translation distance)^2)
	};

	enum class DriverMode
	{
		Matrix,    // every driver is a transform
		Float      // every driver is a number
	};

	struct Settings
	{
		DriverMode mode{ DriverMode::Matrix };
		Kernel kernel{ Kernel::Gaussian };
		Metric metric{ Metric::Rotation };    // matrix drivers only
		double radius{ 0.0 };                 // 0 is automatic: the mean nearest-neighbour distance times 1.5
		double translationScale{ 1.0 };       // the Full metric only
	};

	// The ridge added to the kernel matrix's diagonal. The geodesic rotation distance is not strictly positive definite for
	// every radius, and a small ridge keeps the inverse finite at the price of weights that are exact to about this much.
	inline constexpr double kRidge{ 1.0e-10 };

	// Poses closer than this are one pose twice, and the kernel matrix would be singular.
	inline constexpr double kCoincidentDistance{ 1.0e-4 };

	// A pose is captured only where its live weight is at least this, because its fixup is divided by that weight.
	inline constexpr double kMinCaptureWeight{ 1.0e-3 };

	// The geodesic angle in radians between the rotation parts of two matrices. Scale and shear are ignored.
	double rotationAngle(const VectorMath::Mat4& a, const VectorMath::Mat4& b);

	double matrixDistance(const VectorMath::Mat4& a, const VectorMath::Mat4& b, Metric metric, double translationScale);

	// The kernel at distance d. `radius` is not read by Linear.
	double kernelValue(Kernel kernel, double distance, double radius);

	class Solver
	{
	public:
		// Builds the solve from the base poses of `poses`: reads every location (a driver a pose leaves out is at rest, and a
		// driver the solver does not have is ignored), sets the radius, inverts the kernel matrix and sizes the scratch.
		// `driverWeights` scales each driver's share of a distance, one per id, or empty for all 1. False with outError set
		// for a driver value of the wrong kind, a setting out of range, two poses (or a pose and the rest) that coincide, with
		// both names in the message, or a kernel matrix that cannot be inverted.
		bool configure(const PoseSet& poses, const std::vector<std::string>& driverIds, const std::vector<double>& driverWeights,
			const Settings& settings, std::string& outError);

		// One weight for each pose, in the set's order. Undefined poses are 0.
		std::size_t poseCount() const;

		// The numbers evaluate reads: 16 per driver for matrices (each the driver's motion since rest, row by row), 1 per driver
		// for floats.
		std::size_t inputCount() const;

		// The kernel width in use, the automatic one when the settings asked for it.
		double radius() const;

		// Fills outWeights (poseCount() numbers) from the drivers. Base weights come from the solve and are clamped to 0..1
		// because it can overshoot between poses, then each combo is the product of its parents' final weights.
		void evaluate(const double* driverValues, double* outWeights);

	private:
		// The distance between two locations of inputCount() numbers, each driver's share scaled by its weight.
		double distance(const double* a, const double* b) const;

		Settings fSettings;
		double fRadius{ 1.0 };
		std::size_t fDriverCount{ 0 };
		std::size_t fPoseCount{ 0 };
		std::vector<double> fDriverWeights;
		std::vector<double> fLocations;                      // base poses in order, then the rest, inputCount() numbers each
		std::vector<double> fInverse;                        // the inverse of the kernel matrix, row by row
		std::vector<std::size_t> fBasePoses;                 // the pose index of each base location
		std::vector<std::vector<std::size_t>> fComboParents; // for each combo: its pose index, then its parents' pose indexes
		std::vector<double> fPhi;                            // scratch: the kernel against every location
	};

	// The fixup a pose has to store so the solver's output with the live drivers lands on `posed`. `weights` are the live pose
	// weights and `fixups` the stored fixup vectors of one target, both in pose order. It is the posed value minus every other
	// pose's term, divided by this pose's own weight, which is how a combo's residual comes out so A, B and A + B land on the
	// posed value rather than on A + B + (A + B). False when the pose's weight is under kMinCaptureWeight and the live drivers
	// are too far from it to say what its fixup should be.
	bool captureResidual(const FixupBlend::Vector9& posed, const double* weights, const std::vector<FixupBlend::Vector9>& fixups,
		std::size_t poseIndex, FixupBlend::Vector9& outResidual);
}
