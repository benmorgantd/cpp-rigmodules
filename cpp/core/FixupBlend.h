#pragma once

// Maya-free core: no Maya headers in this file or its .cpp.
// How a pose solver's fixups blend. A fixup is a translate, a rotate (XYZ degrees) and a scale. To blend them it becomes a
// 9-vector: the translation, the rotation as an axis-angle vector (the axis times the angle in radians) and the log of the
// scale. A weighted sum of those vectors turns back into a matrix, so a weight of 0 is exactly the identity, a weight of 1 is
// exactly the authored fixup, and several poses add smoothly instead of multiplying in an order.

#include "VectorMath.h"

#include <array>
#include <cstddef>

namespace FixupBlend
{
	inline constexpr std::size_t kVectorSize{ 9 };

	// translation (0 to 2), rotation vector (3 to 5), log scale (6 to 8). All zero is the identity.
	using Vector9 = std::array<double, kVectorSize>;

	// A fixup, or a driver's motion, as a file stores it: the rotation is XYZ Euler degrees, the order of a default Maya rotate.
	struct Trs
	{
		VectorMath::Vec3 translate;
		VectorMath::Vec3 rotateDegrees;
		VectorMath::Vec3 scale{ 1.0, 1.0, 1.0 };
	};

	// The matrix of the transform: scale, then rotate, then translate, as a row-vector (Maya) matrix.
	VectorMath::Mat4 toMatrix(const Trs& trs);

	// The blendable form of a transform. The scale must be above 0 on every axis (its log is taken).
	Vector9 toVector(const Trs& trs);

	// The matrix of a blendable vector: the inverse of toVector for a transform with no shear.
	VectorMath::Mat4 toMatrix(const Vector9& vector);

	// The translate, rotate and scale of a matrix made of scale, then rotate, then translate (what toMatrix makes): the scale is the
	// length of each axis row, and a shear is not read. A zero-length axis row gets the world axis.
	Trs fromMatrix(const VectorMath::Mat4& matrix);

	// The fixup a blendable vector stands for: the inverse of toVector, for the file to store a captured vector.
	Trs toTrs(const Vector9& vector);

	// The sum of weights[i] * vectors[i] over `count` poses.
	Vector9 blend(const double* weights, const Vector9* vectors, std::size_t count);
}
