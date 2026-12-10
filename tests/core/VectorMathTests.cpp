// core/VectorMath: the rotation helpers (Euler XYZ, axis-angle vector) and the scale-rotate-translate matrix.
//
// Worked by hand with row vectors: a turn of 90 degrees about Z sends the X axis (row 0) to (0, 1, 0) and the Y axis (row 1) to
// (-1, 0, 0). Its rotation vector is the axis times the angle, (0, 0, pi / 2). A scale of (2, 3, 4) multiplies row 0 by 2, row 1
// by 3 and row 2 by 4, and the translation sits in row 3.

#include "CoreTests.h"

#include "core/VectorMath.h"

namespace
{
	using VectorMath::Mat4;
	using VectorMath::Vec3;

	constexpr double kTolerance{ 1.0e-9 };

	void checkMatrixClose(const Mat4& actual, const Mat4& expected, double tolerance = kTolerance)
	{
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				CHECK_CLOSE(actual.m[r][c], expected.m[r][c], tolerance);
			}
		}
	}
}

CORE_TEST(vectorMathEulerTurnAboutZSendsXToY)
{
	const Mat4 m = VectorMath::fromEulerXyzDegrees({ 0.0, 0.0, 90.0 });
	CHECK_CLOSE(m.m[0][0], 0.0, kTolerance);
	CHECK_CLOSE(m.m[0][1], 1.0, kTolerance);
	CHECK_CLOSE(m.m[1][0], -1.0, kTolerance);
	CHECK_CLOSE(m.m[1][1], 0.0, kTolerance);
	CHECK_CLOSE(m.m[2][2], 1.0, kTolerance);
}

CORE_TEST(vectorMathEulerRoundTripsThroughEulerXyzDegrees)
{
	const Vec3 back = VectorMath::eulerXyzDegrees(VectorMath::fromEulerXyzDegrees({ 10.0, 20.0, 30.0 }));
	CHECK_CLOSE(back.x, 10.0, 1.0e-7);
	CHECK_CLOSE(back.y, 20.0, 1.0e-7);
	CHECK_CLOSE(back.z, 30.0, 1.0e-7);
}

CORE_TEST(vectorMathRotationVectorIsTheAxisTimesTheAngle)
{
	const Vec3 about = VectorMath::rotationVector(VectorMath::fromEulerXyzDegrees({ 0.0, 0.0, 90.0 }));
	CHECK_CLOSE(about.x, 0.0, kTolerance);
	CHECK_CLOSE(about.y, 0.0, kTolerance);
	CHECK_CLOSE(about.z, VectorMath::kPi * 0.5, kTolerance);
}

CORE_TEST(vectorMathRotationVectorSurvivesAHalfTurnAboutAnyAxis)
{
	const double inverseRoot2 = 1.0 / std::sqrt(2.0);
	for (const Vec3& axis : { Vec3{ 1.0, 0.0, 0.0 }, Vec3{ 0.0, 1.0, 0.0 }, Vec3{ 0.0, 0.0, 1.0 }, Vec3{ inverseRoot2, inverseRoot2, 0.0 },
		Vec3{ 0.0, inverseRoot2, -inverseRoot2 } })
	{
		const Mat4 half = VectorMath::rotationAboutAxis(axis, VectorMath::kPi);
		const Vec3 vector = VectorMath::rotationVector(half);
		CHECK_CLOSE(VectorMath::length(vector), VectorMath::kPi, 1.0e-7);
		// At a half turn the axis is read from the diagonal through a square root, so the components that should be 0 carry the square
		// root of the rounding error (about 1e-8), which is why this tolerance is looser than the others.
		checkMatrixClose(VectorMath::fromRotationVector(vector), half, 1.0e-6);
	}
}

CORE_TEST(vectorMathRotationVectorRoundTripsLargeAndSmallTurns)
{
	for (const double degrees : { 0.001, 45.0, 120.0, 179.0, -150.0 })
	{
		const Mat4 rotation = VectorMath::fromEulerXyzDegrees({ degrees, 0.3 * degrees, -0.2 * degrees });
		checkMatrixClose(VectorMath::fromRotationVector(VectorMath::rotationVector(rotation)), rotation);
	}
}

CORE_TEST(vectorMathZeroRotationVectorIsTheIdentity)
{
	CHECK(VectorMath::isIdentity(VectorMath::fromRotationVector({ 0.0, 0.0, 0.0 })));
}

CORE_TEST(vectorMathComposeScalesRowsThenPutsTheTranslationInTheLastRow)
{
	const Mat4 m = VectorMath::composeScaleRotateTranslate(VectorMath::fromEulerXyzDegrees({ 0.0, 0.0, 90.0 }), { 2.0, 3.0, 4.0 }, { 1.0, 2.0, 3.0 });
	CHECK_CLOSE(m.m[0][0], 0.0, kTolerance);
	CHECK_CLOSE(m.m[0][1], 2.0, kTolerance);    // row 0 is (0, 1, 0) times 2
	CHECK_CLOSE(m.m[1][0], -3.0, kTolerance);   // row 1 is (-1, 0, 0) times 3
	CHECK_CLOSE(m.m[2][2], 4.0, kTolerance);
	CHECK_CLOSE(m.m[3][0], 1.0, kTolerance);
	CHECK_CLOSE(m.m[3][1], 2.0, kTolerance);
	CHECK_CLOSE(m.m[3][2], 3.0, kTolerance);
}

CORE_TEST(vectorMathIsIdentityHasATolerance)
{
	Mat4 m;
	CHECK(VectorMath::isIdentity(m));
	m.m[3][1] = 1.0e-12;
	CHECK(VectorMath::isIdentity(m));
	m.m[3][1] = 1.0e-3;
	CHECK(!VectorMath::isIdentity(m));
}

CORE_TEST(vectorMathRoundedForTemplateKeepsSixDigits)
{
	CHECK_CLOSE(VectorMath::roundedForTemplate(0.30000001192), 0.3, 1.0e-12);
	CHECK_CLOSE(VectorMath::roundedForTemplate(1.23456749), 1.234567, 1.0e-12);
	CHECK_CLOSE(VectorMath::roundedForTemplate(-2.0000004), -2.0, 1.0e-12);
}
