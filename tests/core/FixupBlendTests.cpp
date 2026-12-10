// core/FixupBlend: a fixup as a blendable 9-vector and back to a matrix (design/rbf-and-remap.md).
//
// Worked by hand: a turn of 30 degrees and one of 40 degrees about the same axis add to 70 degrees, scales multiply (their
// logs add), and a weight of 0 on every pose is exactly the identity.

#include "CoreTests.h"

#include "core/FixupBlend.h"

#include <vector>

namespace
{
	using FixupBlend::Trs;
	using FixupBlend::Vector9;
	using VectorMath::Mat4;

	constexpr double kTolerance{ 1.0e-9 };

	void checkMatrixClose(const Mat4& actual, const Mat4& expected)
	{
		for (int r = 0; r < 4; ++r)
		{
			for (int c = 0; c < 4; ++c)
			{
				CHECK_CLOSE(actual.m[r][c], expected.m[r][c], kTolerance);
			}
		}
	}

	Trs sample()
	{
		Trs trs;
		trs.translate = { 0.5, -1.25, 2.0 };
		trs.rotateDegrees = { 10.0, 20.0, 30.0 };
		trs.scale = { 1.5, 0.75, 1.25 };
		return trs;
	}
}

CORE_TEST(fixupBlendWeightZeroIsExactlyTheIdentity)
{
	const Vector9 vector = FixupBlend::toVector(sample());
	const double weight{ 0.0 };
	const Mat4 result = FixupBlend::toMatrix(FixupBlend::blend(&weight, &vector, 1));
	const Mat4 identity;
	for (int r = 0; r < 4; ++r)
	{
		for (int c = 0; c < 4; ++c)
		{
			CHECK(result.m[r][c] == identity.m[r][c]);
		}
	}
}

CORE_TEST(fixupBlendWeightOneIsTheAuthoredValue)
{
	const Trs trs = sample();
	const Vector9 vector = FixupBlend::toVector(trs);
	const double weight{ 1.0 };
	checkMatrixClose(FixupBlend::toMatrix(FixupBlend::blend(&weight, &vector, 1)), FixupBlend::toMatrix(trs));
}

CORE_TEST(fixupBlendRoundTripsLargeAndGeneralRotations)
{
	for (const double degrees : { 0.001, 45.0, 120.0, 179.0, 180.0, -150.0 })
	{
		Trs trs;
		trs.rotateDegrees = { degrees, 0.3 * degrees, -0.2 * degrees };
		const Vector9 vector = FixupBlend::toVector(trs);
		checkMatrixClose(FixupBlend::toMatrix(vector), FixupBlend::toMatrix(trs));
	}
}

CORE_TEST(fixupBlendTwoPosesAdd)
{
	Trs a;
	a.translate = { 1.0, 0.0, 0.0 };
	a.rotateDegrees = { 30.0, 0.0, 0.0 };
	a.scale = { 2.0, 1.0, 1.0 };
	Trs b;
	b.translate = { 0.0, 2.0, 0.0 };
	b.rotateDegrees = { 40.0, 0.0, 0.0 };
	b.scale = { 3.0, 1.0, 1.0 };
	const std::vector<Vector9> vectors{ FixupBlend::toVector(a), FixupBlend::toVector(b) };
	const double weights[2]{ 1.0, 1.0 };

	Trs expected;
	expected.translate = { 1.0, 2.0, 0.0 };
	expected.rotateDegrees = { 70.0, 0.0, 0.0 };
	expected.scale = { 6.0, 1.0, 1.0 };
	checkMatrixClose(FixupBlend::toMatrix(FixupBlend::blend(weights, vectors.data(), 2)), FixupBlend::toMatrix(expected));
}

CORE_TEST(fixupBlendHalfWeightIsHalfTheTurn)
{
	Trs trs;
	trs.rotateDegrees = { 0.0, 0.0, 80.0 };
	const Vector9 vector = FixupBlend::toVector(trs);
	const double weight{ 0.5 };
	Trs half;
	half.rotateDegrees = { 0.0, 0.0, 40.0 };
	checkMatrixClose(FixupBlend::toMatrix(FixupBlend::blend(&weight, &vector, 1)), FixupBlend::toMatrix(half));
}

CORE_TEST(fixupFromMatrixRecoversTheTrsItWasBuiltFrom)
{
	const Trs trs = sample();
	const Trs back = FixupBlend::fromMatrix(FixupBlend::toMatrix(trs));
	checkMatrixClose(FixupBlend::toMatrix(back), FixupBlend::toMatrix(trs));
	CHECK_CLOSE(back.translate.x, trs.translate.x, kTolerance);
	CHECK_CLOSE(back.translate.y, trs.translate.y, kTolerance);
	CHECK_CLOSE(back.translate.z, trs.translate.z, kTolerance);
	CHECK_CLOSE(back.scale.x, trs.scale.x, kTolerance);
	CHECK_CLOSE(back.scale.y, trs.scale.y, kTolerance);
	CHECK_CLOSE(back.scale.z, trs.scale.z, kTolerance);
}

CORE_TEST(fixupToTrsOfAVectorMatchesItsMatrix)
{
	const Vector9 vector = FixupBlend::toVector(sample());
	checkMatrixClose(FixupBlend::toMatrix(FixupBlend::toTrs(vector)), FixupBlend::toMatrix(vector));
}

CORE_TEST(fixupMatrixPutsTheTranslationInTheLastRow)
{
	Trs trs;
	trs.translate = { 1.0, 2.0, 3.0 };
	trs.scale = { 2.0, 2.0, 2.0 };
	const Mat4 m = FixupBlend::toMatrix(trs);
	CHECK_CLOSE(m.m[3][0], 1.0, kTolerance);
	CHECK_CLOSE(m.m[3][1], 2.0, kTolerance);
	CHECK_CLOSE(m.m[3][2], 3.0, kTolerance);
	CHECK_CLOSE(m.m[0][0], 2.0, kTolerance);
}
