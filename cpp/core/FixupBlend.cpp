#include "FixupBlend.h"

#include <cmath>

namespace FixupBlend
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	namespace
	{
		Mat4 rotationAboutAxis(const Vec3& axis, double radians)
		{
			return VectorMath::rotationAboutLine({}, axis, radians);
		}

		// Rx * Ry * Rz with row vectors: the XYZ rotate order, the same one VectorMath::eulerXyzDegrees reads back.
		Mat4 rotationFromEuler(const Vec3& degrees)
		{
			const Mat4 rx = rotationAboutAxis({ 1.0, 0.0, 0.0 }, VectorMath::toRadians(degrees.x));
			const Mat4 ry = rotationAboutAxis({ 0.0, 1.0, 0.0 }, VectorMath::toRadians(degrees.y));
			const Mat4 rz = rotationAboutAxis({ 0.0, 0.0, 1.0 }, VectorMath::toRadians(degrees.z));
			return VectorMath::multiply(VectorMath::multiply(rx, ry), rz);
		}

		// The axis times the angle of a rotation matrix (row vectors). Near a half turn the antisymmetric part vanishes, so the
		// axis is read from the diagonal instead.
		Vec3 rotationVector(const Mat4& r)
		{
			const auto& m = r.m;
			const Vec3 sineAxis{ (m[1][2] - m[2][1]) * 0.5, (m[2][0] - m[0][2]) * 0.5, (m[0][1] - m[1][0]) * 0.5 };
			const double cosine = (m[0][0] + m[1][1] + m[2][2] - 1.0) * 0.5;
			const double sine = VectorMath::length(sineAxis);
			if (sine > 1.0e-6)
			{
				return VectorMath::scale(sineAxis, std::atan2(sine, cosine) / sine);
			}
			if (cosine > 0.0)
			{
				return sineAxis;
			}
			const double denominator = 1.0 - cosine;
			Vec3 axis{ std::sqrt(std::fmax(0.0, (m[0][0] - cosine) / denominator)), std::sqrt(std::fmax(0.0, (m[1][1] - cosine) / denominator)),
				std::sqrt(std::fmax(0.0, (m[2][2] - cosine) / denominator)) };
			// The signs of the other two components come from the symmetric off-diagonal terms against the largest one.
			if (axis.x >= axis.y && axis.x >= axis.z)
			{
				axis.y = std::copysign(axis.y, m[0][1] + m[1][0]);
				axis.z = std::copysign(axis.z, m[0][2] + m[2][0]);
			}
			else if (axis.y >= axis.z)
			{
				axis.x = std::copysign(axis.x, m[0][1] + m[1][0]);
				axis.z = std::copysign(axis.z, m[1][2] + m[2][1]);
			}
			else
			{
				axis.x = std::copysign(axis.x, m[0][2] + m[2][0]);
				axis.y = std::copysign(axis.y, m[1][2] + m[2][1]);
			}
			return VectorMath::scale(VectorMath::normalized(axis, { 1.0, 0.0, 0.0 }), std::atan2(sine, cosine));
		}

		Mat4 composeMatrix(const Mat4& rotation, const Vec3& scale, const Vec3& translate)
		{
			Mat4 result = rotation;
			const double factors[3]{ scale.x, scale.y, scale.z };
			for (int r = 0; r < 3; ++r)
			{
				for (int c = 0; c < 3; ++c)
				{
					result.m[r][c] *= factors[r];
				}
			}
			result.m[3][0] = translate.x;
			result.m[3][1] = translate.y;
			result.m[3][2] = translate.z;
			return result;
		}

		Mat4 rotationFromVector(const Vec3& vector)
		{
			const double angle = VectorMath::length(vector);
			return angle > VectorMath::kTiny ? rotationAboutAxis(VectorMath::scale(vector, 1.0 / angle), angle) : Mat4();
		}
	}

	Mat4 toMatrix(const Trs& trs)
	{
		return composeMatrix(rotationFromEuler(trs.rotateDegrees), trs.scale, trs.translate);
	}

	Vector9 toVector(const Trs& trs)
	{
		const Vec3 rotation = rotationVector(rotationFromEuler(trs.rotateDegrees));
		return { trs.translate.x, trs.translate.y, trs.translate.z, rotation.x, rotation.y, rotation.z, std::log(trs.scale.x),
			std::log(trs.scale.y), std::log(trs.scale.z) };
	}

	Mat4 toMatrix(const Vector9& vector)
	{
		const Vec3 scale{ std::exp(vector[6]), std::exp(vector[7]), std::exp(vector[8]) };
		return composeMatrix(rotationFromVector({ vector[3], vector[4], vector[5] }), scale, { vector[0], vector[1], vector[2] });
	}

	Trs fromMatrix(const Mat4& matrix)
	{
		Trs trs;
		trs.translate = VectorMath::origin(matrix);
		Vec3 axes[3];
		double scales[3];
		for (int r = 0; r < 3; ++r)
		{
			scales[r] = VectorMath::length(VectorMath::row(matrix, r));
			axes[r] = VectorMath::normalized(VectorMath::row(matrix, r), { r == 0 ? 1.0 : 0.0, r == 1 ? 1.0 : 0.0, r == 2 ? 1.0 : 0.0 });
		}
		trs.scale = { scales[0], scales[1], scales[2] };
		trs.rotateDegrees = VectorMath::eulerXyzDegrees(VectorMath::makeFrame(axes[0], axes[1], axes[2], {}));
		return trs;
	}

	Trs toTrs(const Vector9& vector)
	{
		Vector9 rotationOnly{};
		for (std::size_t k = 3; k < 6; ++k)
		{
			rotationOnly[k] = vector[k];
		}
		Trs trs = fromMatrix(toMatrix(rotationOnly));
		trs.translate = { vector[0], vector[1], vector[2] };
		trs.scale = { std::exp(vector[6]), std::exp(vector[7]), std::exp(vector[8]) };
		return trs;
	}

	Vector9 blend(const double* weights, const Vector9* vectors, std::size_t count)
	{
		Vector9 sum{};
		for (std::size_t i = 0; i < count; ++i)
		{
			for (std::size_t k = 0; k < kVectorSize; ++k)
			{
				sum[k] += weights[i] * vectors[i][k];
			}
		}
		return sum;
	}
}
