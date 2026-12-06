#include "Data/MwTangents.h"
#include "Tests/MwTestUtil.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"

// The tangent basis builder of the remaster (runtime step 33, M0): meshes built at runtime carry no tangents, so the
// sum of the per triangle tangents, projected into the plane of the vertex normal, gives the direction of increasing U,
// and the sign of its dot with the summed binormal gives the binormal sign Unreal stores.

namespace
{
	// The unit square in the XY plane as the two triangles 0,1,2 and 0,2,3, every corner with its normal along +Z.
	// The caller supplies the UVs of the four corners.
	void Square(TArray<FVector3f>& Positions, TArray<FVector3f>& Normals, TArray<uint32>& Indices)
	{
		Positions.Add(FVector3f(0.0f, 0.0f, 0.0f));
		Positions.Add(FVector3f(1.0f, 0.0f, 0.0f));
		Positions.Add(FVector3f(1.0f, 1.0f, 0.0f));
		Positions.Add(FVector3f(0.0f, 1.0f, 0.0f));
		for (int32 I = 0; I < 4; ++I)
		{
			Normals.Add(FVector3f(0.0f, 0.0f, 1.0f));
		}
		Indices.Add(0);
		Indices.Add(1);
		Indices.Add(2);
		Indices.Add(0);
		Indices.Add(2);
		Indices.Add(3);
	}

	// The three components of Actual against the wanted ones, each within Tol.
	void CheckVec(FAutomationTestBase& T, const FString& What, const FVector3f& Actual, const FVector3f& Want, double Tol)
	{
		T.TestEqual(What + TEXT(" x"), static_cast<double>(Actual.X), static_cast<double>(Want.X), Tol);
		T.TestEqual(What + TEXT(" y"), static_cast<double>(Actual.Y), static_cast<double>(Want.Y), Tol);
		T.TestEqual(What + TEXT(" z"), static_cast<double>(Actual.Z), static_cast<double>(Want.Z), Tol);
	}

	// A unit vector: its length within Tol of 1.
	void CheckUnit(FAutomationTestBase& T, const FString& What, const FVector3f& Actual, double Tol)
	{
		T.TestEqual(What + TEXT(" length"), static_cast<double>(Actual.Size()), 1.0, Tol);
	}

	// At right angles to the normal: their dot product within Tol of 0.
	void CheckOrthogonal(FAutomationTestBase& T, const FString& What, const FVector3f& Actual, const FVector3f& Normal,
		double Tol)
	{
		T.TestEqual(What + TEXT(" dot normal"), static_cast<double>(FMath::Abs(Actual.Dot(Normal))), 0.0, Tol);
	}

	// The whole basis of every vertex: each tangent within Tol of WantT, and each Cross(N, T) * sign within Tol of WantB.
	void CheckBasis(FAutomationTestBase& T, const FString& What, TConstArrayView<FVector3f> Tangents,
		TConstArrayView<float> Signs, TConstArrayView<FVector3f> Normals, const FVector3f& WantT, const FVector3f& WantB,
		double Tol)
	{
		for (int32 I = 0; I < Tangents.Num(); ++I)
		{
			const FString At = FString::Printf(TEXT("%s vertex %d"), *What, I);
			CheckVec(T, At + TEXT(" tangent"), Tangents[I], WantT, Tol);
			FVector3f Binormal = Normals[I].Cross(Tangents[I]);
			Binormal *= Signs[I];
			CheckVec(T, At + TEXT(" binormal"), Binormal, WantB, Tol);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsQuadTest, "MorrowindUE.Data.Tangents.Quad", MW_TEST_FLAGS)

bool FMwTangentsQuadTest::RunTest(const FString&)
{
	// U runs along +X and V along -Y (a picture has its V growing downward), so the tangent of every corner is +X and
	// the binormal, Cross(+Z, +X) turned by the sign, is -Y.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Square(Positions, Normals, Indices);
	const TArray<FVector2f> UVs = {FVector2f(0.0f, 1.0f), FVector2f(1.0f, 1.0f), FVector2f(1.0f, 0.0f), FVector2f(0.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 4);
	TestEqual(TEXT("one sign per vertex"), Signs.Num(), 4);
	CheckBasis(*this, TEXT("the quad"), Tangents, Signs, Normals, FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, -1.0f, 0.0f),
		1e-4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsMirroredTest, "MorrowindUE.Data.Tangents.Mirrored", MW_TEST_FLAGS)

bool FMwTangentsMirroredTest::RunTest(const FString&)
{
	// The same square with U mirrored: the texture runs the other way across it, so the tangent flips to -X while the
	// binormal stays -Y, which the sign takes care of.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Square(Positions, Normals, Indices);
	const TArray<FVector2f> UVs = {FVector2f(1.0f, 1.0f), FVector2f(0.0f, 1.0f), FVector2f(0.0f, 0.0f), FVector2f(1.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 4);
	CheckBasis(*this, TEXT("the mirrored quad"), Tangents, Signs, Normals, FVector3f(-1.0f, 0.0f, 0.0f),
		FVector3f(0.0f, -1.0f, 0.0f), 1e-4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsOrthogonalTest, "MorrowindUE.Data.Tangents.Orthogonal", MW_TEST_FLAGS)

bool FMwTangentsOrthogonalTest::RunTest(const FString&)
{
	// The first triangle of the square with every normal tilted toward +Y and +Z: the tangent is the part of the
	// triangle's own that lies in the plane of the normal, so it stays unit and at right angles to it.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Positions.Add(FVector3f(0.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 1.0f, 0.0f));
	const FVector3f Tilt(0.0f, 0.6f, 0.8f);
	for (int32 I = 0; I < 3; ++I)
	{
		Normals.Add(Tilt);
	}
	Indices.Add(0);
	Indices.Add(1);
	Indices.Add(2);
	const TArray<FVector2f> UVs = {FVector2f(0.0f, 1.0f), FVector2f(1.0f, 1.0f), FVector2f(1.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 3);
	for (int32 I = 0; I < Tangents.Num(); ++I)
	{
		const FString At = FString::Printf(TEXT("the tilted triangle vertex %d"), I);
		CheckUnit(*this, At + TEXT(" tangent"), Tangents[I], 1e-4);
		CheckOrthogonal(*this, At + TEXT(" tangent"), Tangents[I], Normals[I], 1e-4);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsDegenerateTest, "MorrowindUE.Data.Tangents.Degenerate", MW_TEST_FLAGS)

bool FMwTangentsDegenerateTest::RunTest(const FString&)
{
	// Three equal UVs give the triangle no UV area at all, so it says nothing about the way U runs across it: every
	// vertex falls back to a unit tangent at right angles to its normal with sign +1.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Positions.Add(FVector3f(0.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 1.0f, 0.0f));
	for (int32 I = 0; I < 3; ++I)
	{
		Normals.Add(FVector3f(0.0f, 0.0f, 1.0f));
		Indices.Add(static_cast<uint32>(I));
	}
	const TArray<FVector2f> UVs = {FVector2f(0.5f, 0.5f), FVector2f(0.5f, 0.5f), FVector2f(0.5f, 0.5f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 3);
	TestEqual(TEXT("one sign per vertex"), Signs.Num(), 3);
	for (int32 I = 0; I < Tangents.Num(); ++I)
	{
		const FString At = FString::Printf(TEXT("the flat UV triangle vertex %d"), I);
		CheckUnit(*this, At + TEXT(" tangent"), Tangents[I], 1e-4);
		CheckOrthogonal(*this, At + TEXT(" tangent"), Tangents[I], Normals[I], 1e-4);
		TestEqual(At + TEXT(" sign"), static_cast<double>(Signs[I]), 1.0, 1e-6);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsUnusedTest, "MorrowindUE.Data.Tangents.Unused", MW_TEST_FLAGS)

bool FMwTangentsUnusedTest::RunTest(const FString&)
{
	// The square with only its first triangle: the three corners it touches get the real tangent, the fourth, which no
	// usable triangle touches, gets any unit tangent at right angles to its normal and sign +1.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Square(Positions, Normals, Indices);
	Indices.SetNum(3);
	const TArray<FVector2f> UVs = {FVector2f(0.0f, 1.0f), FVector2f(1.0f, 1.0f), FVector2f(1.0f, 0.0f), FVector2f(0.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 4);
	TestEqual(TEXT("one sign per vertex"), Signs.Num(), 4);
	CheckVec(*this, TEXT("the touched corner tangent"), Tangents[0], FVector3f(1.0f, 0.0f, 0.0f), 1e-4);

	const FString Last = TEXT("the untouched corner");
	CheckUnit(*this, Last + TEXT(" tangent"), Tangents[3], 1e-4);
	CheckOrthogonal(*this, Last + TEXT(" tangent"), Tangents[3], Normals[3], 1e-4);
	TestEqual(Last + TEXT(" sign"), static_cast<double>(Signs[3]), 1.0, 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsBadIndexTest, "MorrowindUE.Data.Tangents.BadIndex", MW_TEST_FLAGS)

bool FMwTangentsBadIndexTest::RunTest(const FString&)
{
	// A triangle naming a vertex the section has no position for is skipped whole: the mesh is left with nothing to
	// learn from, so every vertex still gets a unit tangent and the output keeps one entry per position.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Positions.Add(FVector3f(0.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 0.0f, 0.0f));
	Positions.Add(FVector3f(1.0f, 1.0f, 0.0f));
	for (int32 I = 0; I < 3; ++I)
	{
		Normals.Add(FVector3f(0.0f, 0.0f, 1.0f));
	}
	Indices.Add(0);
	Indices.Add(1);
	Indices.Add(7);
	const TArray<FVector2f> UVs = {FVector2f(0.0f, 1.0f), FVector2f(1.0f, 1.0f), FVector2f(1.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per position"), Tangents.Num(), 3);
	TestEqual(TEXT("one sign per position"), Signs.Num(), 3);
	for (int32 I = 0; I < Tangents.Num(); ++I)
	{
		const FString At = FString::Printf(TEXT("the out of range triangle vertex %d"), I);
		CheckUnit(*this, At + TEXT(" tangent"), Tangents[I], 1e-4);
		CheckOrthogonal(*this, At + TEXT(" tangent"), Tangents[I], Normals[I], 1e-4);
		TestEqual(At + TEXT(" sign"), static_cast<double>(Signs[I]), 1.0, 1e-6);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTangentsMissingNormalsTest, "MorrowindUE.Data.Tangents.MissingNormals", MW_TEST_FLAGS)

bool FMwTangentsMissingNormalsTest::RunTest(const FString&)
{
	// A mesh built without normals at all: there is no plane to project the tangent into, so the summed tangent of the
	// triangle is used as it is, still +X across the square, with sign +1.
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<uint32> Indices;
	Square(Positions, Normals, Indices);
	Normals.Reset();
	const TArray<FVector2f> UVs = {FVector2f(0.0f, 1.0f), FVector2f(1.0f, 1.0f), FVector2f(1.0f, 0.0f), FVector2f(0.0f, 0.0f)};

	TArray<FVector3f> Tangents;
	TArray<float> Signs;
	MwComputeTangents(Positions, Normals, UVs, Indices, Tangents, Signs);

	TestEqual(TEXT("one tangent per vertex"), Tangents.Num(), 4);
	TestEqual(TEXT("one sign per vertex"), Signs.Num(), 4);
	for (int32 I = 0; I < Tangents.Num(); ++I)
	{
		const FString At = FString::Printf(TEXT("the normalless quad vertex %d"), I);
		CheckVec(*this, At + TEXT(" tangent"), Tangents[I], FVector3f(1.0f, 0.0f, 0.0f), 1e-4);
		TestEqual(At + TEXT(" sign"), static_cast<double>(Signs[I]), 1.0, 1e-6);
	}
	return true;
}
