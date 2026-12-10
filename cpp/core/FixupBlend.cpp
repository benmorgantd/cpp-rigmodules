#include "FixupBlend.h"

#include <cmath>

namespace FixupBlend
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	Mat4 toMatrix(const Trs& trs)
	{
		return VectorMath::composeScaleRotateTranslate(VectorMath::fromEulerXyzDegrees(trs.rotateDegrees), trs.scale, trs.translate);
	}

	Vector9 toVector(const Trs& trs)
	{
		const Vec3 rotation = VectorMath::rotationVector(VectorMath::fromEulerXyzDegrees(trs.rotateDegrees));
		return { trs.translate.x, trs.translate.y, trs.translate.z, rotation.x, rotation.y, rotation.z, std::log(trs.scale.x),
			std::log(trs.scale.y), std::log(trs.scale.z) };
	}

	Mat4 toMatrix(const Vector9& vector)
	{
		const Vec3 scale{ std::exp(vector[6]), std::exp(vector[7]), std::exp(vector[8]) };
		return VectorMath::composeScaleRotateTranslate(VectorMath::fromRotationVector({ vector[3], vector[4], vector[5] }), scale,
			{ vector[0], vector[1], vector[2] });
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
