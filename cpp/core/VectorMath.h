#pragma once

#include <cmath>
#include <cstddef>

// Small vector and matrix math with no Maya types, shared by the code in core/ that works on rest matrices
// (RibbonMath, ControlPlacement). Matrices are row-major with row vectors (Maya's convention): rows 0 to 2 are the X, Y and Z
// axes, row 3 the origin. Header-only and inline, so each user keeps the math it needs and nothing else.

namespace VectorMath
{
	// Below this a vector has no direction and the caller's fallback stands in for it.
	inline constexpr double kTiny{ 1.0e-12 };

	struct Vec3
	{
		double x{ 0.0 };
		double y{ 0.0 };
		double z{ 0.0 };
	};

	struct Mat4
	{
		double m[4][4]{ { 1.0, 0.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0, 0.0 }, { 0.0, 0.0, 1.0, 0.0 }, { 0.0, 0.0, 0.0, 1.0 } };
	};

	inline Vec3 add(const Vec3& a, const Vec3& b)
	{
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	inline Vec3 sub(const Vec3& a, const Vec3& b)
	{
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	inline Vec3 scale(const Vec3& a, double s)
	{
		return { a.x * s, a.y * s, a.z * s };
	}

	inline double dot(const Vec3& a, const Vec3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	inline Vec3 cross(const Vec3& a, const Vec3& b)
	{
		return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
	}

	inline double length(const Vec3& a)
	{
		return std::sqrt(dot(a, a));
	}

	inline Vec3 normalized(const Vec3& a, const Vec3& fallback)
	{
		const double len = length(a);
		return len > kTiny ? scale(a, 1.0 / len) : fallback;
	}

	inline Vec3 lerp(const Vec3& a, const Vec3& b, double t)
	{
		return add(scale(a, 1.0 - t), scale(b, t));
	}

	inline Vec3 row(const Mat4& a, int r)
	{
		return { a.m[r][0], a.m[r][1], a.m[r][2] };
	}

	inline Vec3 origin(const Mat4& a)
	{
		return row(a, 3);
	}

	inline Mat4 makeFrame(const Vec3& x, const Vec3& y, const Vec3& z, const Vec3& o)
	{
		Mat4 result;
		const Vec3* axes[4]{ &x, &y, &z, &o };
		for (int r = 0; r < 4; ++r)
		{
			result.m[r][0] = axes[r]->x;
			result.m[r][1] = axes[r]->y;
			result.m[r][2] = axes[r]->z;
		}
		return result;
	}

	// A vector perpendicular to v, for the cases with no better choice.
	inline Vec3 anyPerpendicular(const Vec3& v)
	{
		const Vec3 axis = std::fabs(v.x) < 0.9 ? Vec3{ 1.0, 0.0, 0.0 } : Vec3{ 0.0, 1.0, 0.0 };
		return normalized(cross(v, axis), { 0.0, 1.0, 0.0 });
	}

	inline constexpr double kPi{ 3.14159265358979323846 };

	inline double toRadians(double degrees)
	{
		return degrees * kPi / 180.0;
	}

	inline double toDegrees(double radians)
	{
		return radians * 180.0 / kPi;
	}

	// Six digits are below any rig's tolerance and keep float noise (0.3 stored as 0.30000001) out of a template's text.
	inline double roundedForTemplate(double value)
	{
		return std::round(value * 1.0e6) / 1.0e6;
	}

	// v turned by `angle` radians about the unit vector `axis`, right-handed (Rodrigues).
	inline Vec3 rotateAboutAxis(const Vec3& v, const Vec3& axis, double angle)
	{
		const double c = std::cos(angle);
		const double s = std::sin(angle);
		return add(add(scale(v, c), scale(cross(axis, v), s)), scale(axis, dot(axis, v) * (1.0 - c)));
	}

	// v turned by the shortest arc that takes unit vector `from` to unit vector `to` (Rodrigues). Antiparallel is
	// a half turn about v's own perpendicular, so v is kept as it is.
	inline Vec3 rotateByArc(const Vec3& v, const Vec3& from, const Vec3& to)
	{
		const Vec3 axis = cross(from, to);
		const double sine = length(axis);
		const double cosine = dot(from, to);
		if (sine < 1.0e-9)
		{
			return v;
		}
		const Vec3 k = scale(axis, 1.0 / sine);
		return add(add(scale(v, cosine), scale(cross(k, v), sine)), scale(k, dot(k, v) * (1.0 - cosine)));
	}

	// A matrix from 16 numbers row by row, as the skeleton and weight files store one (Maya's MMatrix order).
	inline Mat4 fromRowMajor(const double* sixteen)
	{
		Mat4 result;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				result.m[r][c] = sixteen[4 * r + c];
			}
		}
		return result;
	}

	// a then b with row vectors (Maya's order): p * multiply(a, b) is (p * a) * b.
	inline Mat4 multiply(const Mat4& a, const Mat4& b)
	{
		Mat4 result;
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				result.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
			}
		}
		return result;
	}

	// The point after the matrix, as a row vector times the matrix. Rows 0 to 2 are the axes and row 3 the translation.
	inline Vec3 transformPoint(const Mat4& a, const Vec3& p)
	{
		Vec3 result;
		result.x = p.x * a.m[0][0] + p.y * a.m[1][0] + p.z * a.m[2][0] + a.m[3][0];
		result.y = p.x * a.m[0][1] + p.y * a.m[1][1] + p.z * a.m[2][1] + a.m[3][1];
		result.z = p.x * a.m[0][2] + p.y * a.m[1][2] + p.z * a.m[2][2] + a.m[3][2];
		return result;
	}

	// True when every entry is within tolerance of the identity's.
	inline bool isIdentity(const Mat4& a, double tolerance = 1.0e-9)
	{
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				if (std::fabs(a.m[r][c] - (r == c ? 1.0 : 0.0)) > tolerance)
				{
					return false;
				}
			}
		}
		return true;
	}

	// The inverse of an affine matrix (any 3 x 3 part that has an inverse, so scale and shear are fine). The identity
	// when the 3 x 3 part has none. RibbonMath::inverseRigid is the cheaper form for orthonormal axes.
	inline Mat4 inverseAffine(const Mat4& a)
	{
		const double(&m)[4][4] = a.m;
		const double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
		const double c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
		const double c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
		const double det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
		if (std::fabs(det) < kTiny)
		{
			return Mat4();
		}
		const double inv = 1.0 / det;
		Mat4 result;
		result.m[0][0] = c00 * inv;
		result.m[1][0] = c01 * inv;
		result.m[2][0] = c02 * inv;
		result.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv;
		result.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv;
		result.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv;
		result.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv;
		result.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * inv;
		result.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv;
		const Vec3 t = row(a, 3);
		result.m[3][0] = -(t.x * result.m[0][0] + t.y * result.m[1][0] + t.z * result.m[2][0]);
		result.m[3][1] = -(t.x * result.m[0][1] + t.y * result.m[1][1] + t.z * result.m[2][1]);
		result.m[3][2] = -(t.x * result.m[0][2] + t.y * result.m[1][2] + t.z * result.m[2][2]);
		return result;
	}

	// The turn by `radians` about the line through `point` along the unit vector `axis`, right-handed: a point on the line
	// stays where it is.
	inline Mat4 rotationAboutLine(const Vec3& point, const Vec3& axis, double radians)
	{
		const Vec3 x = rotateAboutAxis({ 1.0, 0.0, 0.0 }, axis, radians);
		const Vec3 y = rotateAboutAxis({ 0.0, 1.0, 0.0 }, axis, radians);
		const Vec3 z = rotateAboutAxis({ 0.0, 0.0, 1.0 }, axis, radians);
		// p' = point + R(p - point), so the translation row is point - R(point).
		return makeFrame(x, y, z, sub(point, rotateAboutAxis(point, axis, radians)));
	}

	// The X, Y and Z angles in degrees of an orthonormal rotation matrix read as Rx * Ry * Rz with row vectors: the order of
	// a joint's jointOrient. At gimbal lock (Y near plus or minus 90) Z is set to zero and X takes the whole turn.
	inline Vec3 eulerXyzDegrees(const Mat4& a)
	{
		const double sinY = -a.m[0][2];
		if (std::fabs(sinY) > 1.0 - 1.0e-12)
		{
			const double y = sinY > 0.0 ? 90.0 : -90.0;
			return { toDegrees(std::atan2(-a.m[2][1], a.m[1][1])), y, 0.0 };
		}
		return { toDegrees(std::atan2(a.m[1][2], a.m[2][2])), toDegrees(std::asin(sinY)), toDegrees(std::atan2(a.m[0][1], a.m[0][0])) };
	}

	// The turn by `radians` about the unit vector `axis` through the origin, right-handed.
	inline Mat4 rotationAboutAxis(const Vec3& axis, double radians)
	{
		return rotationAboutLine({}, axis, radians);
	}

	// The rotation matrix of X, Y and Z angles in degrees as Rx * Ry * Rz with row vectors: the inverse of eulerXyzDegrees.
	inline Mat4 fromEulerXyzDegrees(const Vec3& degrees)
	{
		const Mat4 rx = rotationAboutAxis({ 1.0, 0.0, 0.0 }, toRadians(degrees.x));
		const Mat4 ry = rotationAboutAxis({ 0.0, 1.0, 0.0 }, toRadians(degrees.y));
		const Mat4 rz = rotationAboutAxis({ 0.0, 0.0, 1.0 }, toRadians(degrees.z));
		return multiply(multiply(rx, ry), rz);
	}

	// The axis times the angle (radians) of a rotation matrix with row vectors: the rotation as one vector, which adds and scales
	// where matrices do not. Near a half turn the antisymmetric part vanishes, so the axis is read from the diagonal instead.
	inline Vec3 rotationVector(const Mat4& r)
	{
		const auto& m = r.m;
		const Vec3 sineAxis{ (m[1][2] - m[2][1]) * 0.5, (m[2][0] - m[0][2]) * 0.5, (m[0][1] - m[1][0]) * 0.5 };
		const double cosine = (m[0][0] + m[1][1] + m[2][2] - 1.0) * 0.5;
		const double sine = length(sineAxis);
		if (sine > 1.0e-6)
		{
			return scale(sineAxis, std::atan2(sine, cosine) / sine);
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
		return scale(normalized(axis, { 1.0, 0.0, 0.0 }), std::atan2(sine, cosine));
	}

	// The rotation matrix of an axis-angle vector (the axis times the angle in radians): the inverse of rotationVector. A zero vector
	// is the identity.
	inline Mat4 fromRotationVector(const Vec3& vector)
	{
		const double angle = length(vector);
		return angle > kTiny ? rotationAboutAxis(scale(vector, 1.0 / angle), angle) : Mat4();
	}

	// The matrix of a rotation, a scale along each of its axes and a translation: scale first, then rotate, then translate, with row
	// vectors (each row of the rotation is scaled by that axis' factor).
	inline Mat4 composeScaleRotateTranslate(const Mat4& rotation, const Vec3& scaleFactors, const Vec3& translate)
	{
		Mat4 result = rotation;
		const double factors[3]{ scaleFactors.x, scaleFactors.y, scaleFactors.z };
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

	// Vertex `vertex` of a buffer of x y z triples.
	inline Vec3 pointAt(const double* positions, std::size_t vertex)
	{
		return { positions[3 * vertex], positions[3 * vertex + 1], positions[3 * vertex + 2] };
	}

	// A matrix as 12 numbers, the three axis rows then the translation row: the form skinning keeps one per influence.
	inline void packAffine12(const Mat4& a, double* out12)
	{
		for (int r = 0; r < 4; ++r)
		{
			out12[3 * r] = a.m[r][0];
			out12[3 * r + 1] = a.m[r][1];
			out12[3 * r + 2] = a.m[r][2];
		}
	}

	// transformPoint for the 12 number form of packAffine12.
	inline Vec3 transformPoint12(const double* m, const Vec3& p)
	{
		Vec3 result;
		result.x = p.x * m[0] + p.y * m[3] + p.z * m[6] + m[9];
		result.y = p.x * m[1] + p.y * m[4] + p.z * m[7] + m[10];
		result.z = p.x * m[2] + p.y * m[5] + p.z * m[8] + m[11];
		return result;
	}
}
