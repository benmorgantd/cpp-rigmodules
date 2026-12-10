#include "RbfSolve.h"

#include <algorithm>
#include <cmath>

namespace RbfSolve
{
	using VectorMath::Mat4;

	namespace
	{
		constexpr double kAutoRadiusFactor{ 1.5 };
		constexpr double kSingularPivot{ 1.0e-12 };
		constexpr std::size_t kMatrixNumbers{ 16 };

		// The inverse of a square matrix by an LU factorisation with partial pivoting. False when a pivot is too small.
		bool invert(const std::vector<double>& matrix, std::size_t n, std::vector<double>& outInverse)
		{
			std::vector<double> lu(matrix);
			std::vector<std::size_t> rowOf(n);
			for (std::size_t i = 0; i < n; ++i)
			{
				rowOf[i] = i;
			}
			for (std::size_t k = 0; k < n; ++k)
			{
				std::size_t pivot = k;
				for (std::size_t i = k + 1; i < n; ++i)
				{
					if (std::fabs(lu[i * n + k]) > std::fabs(lu[pivot * n + k]))
					{
						pivot = i;
					}
				}
				if (std::fabs(lu[pivot * n + k]) < kSingularPivot)
				{
					return false;
				}
				if (pivot != k)
				{
					for (std::size_t j = 0; j < n; ++j)
					{
						std::swap(lu[k * n + j], lu[pivot * n + j]);
					}
					std::swap(rowOf[k], rowOf[pivot]);
				}
				for (std::size_t i = k + 1; i < n; ++i)
				{
					lu[i * n + k] /= lu[k * n + k];
					for (std::size_t j = k + 1; j < n; ++j)
					{
						lu[i * n + j] -= lu[i * n + k] * lu[k * n + j];
					}
				}
			}
			outInverse.assign(n * n, 0.0);
			std::vector<double> column(n);
			for (std::size_t c = 0; c < n; ++c)
			{
				for (std::size_t i = 0; i < n; ++i)
				{
					column[i] = rowOf[i] == c ? 1.0 : 0.0;
					for (std::size_t j = 0; j < i; ++j)
					{
						column[i] -= lu[i * n + j] * column[j];
					}
				}
				for (std::size_t i = n; i-- > 0;)
				{
					for (std::size_t j = i + 1; j < n; ++j)
					{
						column[i] -= lu[i * n + j] * column[j];
					}
					column[i] /= lu[i * n + i];
					outInverse[i * n + c] = column[i];
				}
			}
			return true;
		}
	}

	double rotationAngle(const Mat4& a, const Mat4& b)
	{
		// The turn that takes a to b is a^T * b for orthonormal axes, so the rows are normalised first to ignore scale.
		double ra[3][3];
		double rb[3][3];
		for (int r = 0; r < 3; ++r)
		{
			const VectorMath::Vec3 identityAxis{ r == 0 ? 1.0 : 0.0, r == 1 ? 1.0 : 0.0, r == 2 ? 1.0 : 0.0 };
			const VectorMath::Vec3 axisA = VectorMath::normalized(VectorMath::row(a, r), identityAxis);
			const VectorMath::Vec3 axisB = VectorMath::normalized(VectorMath::row(b, r), identityAxis);
			ra[r][0] = axisA.x;
			ra[r][1] = axisA.y;
			ra[r][2] = axisA.z;
			rb[r][0] = axisB.x;
			rb[r][1] = axisB.y;
			rb[r][2] = axisB.z;
		}
		double d[3][3];
		for (int i = 0; i < 3; ++i)
		{
			for (int j = 0; j < 3; ++j)
			{
				d[i][j] = ra[0][i] * rb[0][j] + ra[1][i] * rb[1][j] + ra[2][i] * rb[2][j];
			}
		}
		const double sineAxis[3]{ (d[1][2] - d[2][1]) * 0.5, (d[2][0] - d[0][2]) * 0.5, (d[0][1] - d[1][0]) * 0.5 };
		const double sine = std::sqrt(sineAxis[0] * sineAxis[0] + sineAxis[1] * sineAxis[1] + sineAxis[2] * sineAxis[2]);
		const double cosine = (d[0][0] + d[1][1] + d[2][2] - 1.0) * 0.5;
		return std::atan2(sine, cosine);
	}

	double matrixDistance(const Mat4& a, const Mat4& b, Metric metric, double translationScale)
	{
		const double move = VectorMath::length(VectorMath::sub(VectorMath::origin(a), VectorMath::origin(b)));
		switch (metric)
		{
		case Metric::Translation:
			return move;
		case Metric::Full:
		{
			const double angle = rotationAngle(a, b);
			const double scaled = move * translationScale;
			return std::sqrt(angle * angle + scaled * scaled);
		}
		case Metric::Rotation:
			break;
		}
		return rotationAngle(a, b);
	}

	double kernelValue(Kernel kernel, double distance, double radius)
	{
		switch (kernel)
		{
		case Kernel::Gaussian:
		{
			const double scaled = distance / radius;
			return std::exp(-scaled * scaled);
		}
		case Kernel::InverseQuadratic:
		{
			const double scaled = distance / radius;
			return 1.0 / (1.0 + scaled * scaled);
		}
		case Kernel::Linear:
			break;
		}
		return distance;
	}

	double Solver::distance(const double* a, const double* b) const
	{
		double sum{ 0.0 };
		for (std::size_t d = 0; d < fDriverCount; ++d)
		{
			double share;
			if (fSettings.mode == DriverMode::Float)
			{
				share = std::fabs(a[d] - b[d]);
			}
			else
			{
				share = matrixDistance(VectorMath::fromRowMajor(a + d * kMatrixNumbers), VectorMath::fromRowMajor(b + d * kMatrixNumbers),
					fSettings.metric, fSettings.translationScale);
			}
			share *= fDriverWeights[d];
			sum += share * share;
		}
		return std::sqrt(sum);
	}

	std::size_t Solver::poseCount() const
	{
		return fPoseCount;
	}

	std::size_t Solver::inputCount() const
	{
		return fDriverCount * (fSettings.mode == DriverMode::Matrix ? kMatrixNumbers : 1);
	}

	double Solver::radius() const
	{
		return fRadius;
	}

	bool Solver::configure(const PoseSet& poses, const std::vector<std::string>& driverIds, const std::vector<double>& driverWeights,
		const Settings& settings, std::string& outError)
	{
		if (driverIds.empty())
		{
			outError = "a pose solver needs at least one driver";
			return false;
		}
		if (!driverWeights.empty() && driverWeights.size() != driverIds.size())
		{
			outError = "there must be one driver weight for each driver, or none";
			return false;
		}
		for (const double weight : driverWeights)
		{
			if (!std::isfinite(weight) || !(weight > 0.0))
			{
				outError = "a driver weight must be above 0";
				return false;
			}
		}
		if (!std::isfinite(settings.radius) || settings.radius < 0.0)
		{
			outError = "the radius must be 0 (automatic) or more";
			return false;
		}
		if (!std::isfinite(settings.translationScale) || !(settings.translationScale > 0.0))
		{
			outError = "translationScale must be above 0";
			return false;
		}

		fSettings = settings;
		fDriverCount = driverIds.size();
		fPoseCount = poses.poses.size();
		fDriverWeights = driverWeights.empty() ? std::vector<double>(fDriverCount, 1.0) : driverWeights;
		fBasePoses.clear();
		fComboParents.clear();
		fLocations.clear();
		const std::size_t width = inputCount();

		std::vector<double> rest(width, 0.0);
		if (settings.mode == DriverMode::Matrix)
		{
			for (std::size_t d = 0; d < fDriverCount; ++d)
			{
				const Mat4 identity;
				for (std::size_t r = 0; r < 4; ++r)
				{
					for (std::size_t c = 0; c < 4; ++c)
					{
						rest[d * kMatrixNumbers + r * 4 + c] = identity.m[r][c];
					}
				}
			}
		}

		for (std::size_t p = 0; p < poses.poses.size(); ++p)
		{
			const Pose& pose = poses.poses[p];
			if (pose.kind == PoseKind::Combo)
			{
				std::vector<std::size_t> entry{ p };
				for (const std::string& parent : pose.parents)
				{
					const int index = poses.indexOf(parent);
					if (index < 0 || poses.poses[static_cast<std::size_t>(index)].kind != PoseKind::Base)
					{
						outError = "pose '" + pose.name + "' names '" + parent + "', which is not a base pose";
						return false;
					}
					entry.push_back(static_cast<std::size_t>(index));
				}
				fComboParents.push_back(std::move(entry));
			}
			if (pose.kind != PoseKind::Base)
			{
				continue;
			}
			std::vector<double> location(rest);
			for (std::size_t d = 0; d < fDriverCount; ++d)
			{
				const auto found = pose.drivers.find(driverIds[d]);
				if (found == pose.drivers.end())
				{
					continue;
				}
				if (found->second.isFloat != (settings.mode == DriverMode::Float))
				{
					outError = "pose '" + pose.name + "' driver '" + driverIds[d] + "' is "
						+ (found->second.isFloat ? "a number but the solver takes matrices" : "a transform but the solver takes numbers");
					return false;
				}
				if (settings.mode == DriverMode::Float)
				{
					location[d] = found->second.number;
				}
				else
				{
					const Mat4 matrix = FixupBlend::toMatrix(found->second.motion);
					for (std::size_t r = 0; r < 4; ++r)
					{
						for (std::size_t c = 0; c < 4; ++c)
						{
							location[d * kMatrixNumbers + r * 4 + c] = matrix.m[r][c];
						}
					}
				}
			}
			fBasePoses.push_back(p);
			fLocations.insert(fLocations.end(), location.begin(), location.end());
		}
		fLocations.insert(fLocations.end(), rest.begin(), rest.end());

		const std::size_t n = fBasePoses.size() + 1;
		std::vector<double> distances(n * n, 0.0);
		for (std::size_t i = 0; i < n; ++i)
		{
			for (std::size_t j = i + 1; j < n; ++j)
			{
				const double d = distance(&fLocations[i * width], &fLocations[j * width]);
				distances[i * n + j] = d;
				distances[j * n + i] = d;
				if (d < kCoincidentDistance)
				{
					const std::string first = "'" + poses.poses[fBasePoses[i]].name + "'";
					outError = j == n - 1 ? "pose " + first + " is at rest, so it would change nothing and the solve has no answer"
										  : "poses " + first + " and '" + poses.poses[fBasePoses[j]].name + "' are in the same place, so the solve has no answer";
					return false;
				}
			}
		}

		fRadius = settings.radius;
		if (!(fRadius > 0.0))
		{
			double sum{ 0.0 };
			for (std::size_t i = 0; i < n; ++i)
			{
				double nearest{ 0.0 };
				bool first{ true };
				for (std::size_t j = 0; j < n; ++j)
				{
					if (j != i && (first || distances[i * n + j] < nearest))
					{
						nearest = distances[i * n + j];
						first = false;
					}
				}
				sum += nearest;
			}
			fRadius = n > 1 ? kAutoRadiusFactor * sum / static_cast<double>(n) : 1.0;
		}

		std::vector<double> kernel(n * n);
		for (std::size_t i = 0; i < n; ++i)
		{
			for (std::size_t j = 0; j < n; ++j)
			{
				kernel[i * n + j] = kernelValue(settings.kernel, distances[i * n + j], fRadius) + (i == j ? kRidge : 0.0);
			}
		}
		if (!invert(kernel, n, fInverse))
		{
			outError = "the pose locations give a kernel matrix with no inverse: try another kernel or radius";
			return false;
		}
		fPhi.assign(n, 0.0);
		return true;
	}

	void Solver::evaluate(const double* driverValues, double* outWeights)
	{
		std::fill(outWeights, outWeights + fPoseCount, 0.0);
		const std::size_t width = inputCount();
		const std::size_t n = fBasePoses.size() + 1;
		for (std::size_t i = 0; i < n; ++i)
		{
			fPhi[i] = kernelValue(fSettings.kernel, distance(driverValues, &fLocations[i * width]), fRadius);
		}
		// weights = (K^-1)^T * phi, and the rest pose's own weight is dropped.
		for (std::size_t p = 0; p < fBasePoses.size(); ++p)
		{
			double weight{ 0.0 };
			for (std::size_t i = 0; i < n; ++i)
			{
				weight += fInverse[i * n + p] * fPhi[i];
			}
			outWeights[fBasePoses[p]] = std::clamp(weight, 0.0, 1.0);
		}
		for (const std::vector<std::size_t>& combo : fComboParents)
		{
			double product{ 1.0 };
			for (std::size_t k = 1; k < combo.size(); ++k)
			{
				product *= outWeights[combo[k]];
			}
			outWeights[combo[0]] = product;
		}
	}

	bool captureResidual(const FixupBlend::Vector9& posed, const double* weights, const std::vector<FixupBlend::Vector9>& fixups,
		std::size_t poseIndex, FixupBlend::Vector9& outResidual)
	{
		if (!(weights[poseIndex] >= kMinCaptureWeight))
		{
			return false;
		}
		for (std::size_t k = 0; k < FixupBlend::kVectorSize; ++k)
		{
			double others{ 0.0 };
			for (std::size_t j = 0; j < fixups.size(); ++j)
			{
				if (j != poseIndex)
				{
					others += weights[j] * fixups[j][k];
				}
			}
			outResidual[k] = (posed[k] - others) / weights[poseIndex];
		}
		return true;
	}
}
