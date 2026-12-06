// Copyright (c) Morrowind Contributors. See LICENSE.

/* The distant statics of runtime step 35 P3c: Data/MwDistantStatics.cpp collects every instance the exterior cells
   of the content would place, measures a model as half the diagonal of the box of its section positions (cm), and
   keeps only the instances whose model, at its own scale, is big enough to read beyond the ring. */

#include "Data/MwContent.h"
#include "Data/MwDistantStatics.h"
#include "Data/MwGlb.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

// A namespace of its own: Private/Tests is built as a unity chunk, so a plain anonymous namespace would let these
// helpers meet the ones of the other test files (Tests/MwDistantLandTest.cpp has its ESM path helper).
namespace DistantStaticsTest
{
	// The same way Tests/MwDistantLandTest.cpp finds the ESM of the data check.
	FString EsmPath()
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// A mesh of one triangle at the given corners, enough to measure a box.
	FMwGlbMesh TriangleMesh(const FVector3f& A, const FVector3f& B, const FVector3f& C)
	{
		FMwGlbMesh Mesh;
		Mesh.Sections.AddDefaulted();
		FMwGlbSection& Section = Mesh.Sections.Last();
		Section.Positions.Reserve(3);
		Section.Positions.Add(A);
		Section.Positions.Add(B);
		Section.Positions.Add(C);
		Section.Indices.Add(0);
		Section.Indices.Add(1);
		Section.Indices.Add(2);
		return Mesh;
	}

	// A ref of a model: the scale is the only part of the transform that matters for the size.
	// FTransform(const FVector&) takes a translation, so the scale goes in the three argument form.
	FMwDistantStaticRef Ref(const FString& Key, float Scale, FIntPoint Cell)
	{
		FMwDistantStaticRef Out;
		Out.GlbKey = Key;
		Out.Transform = FTransform(FQuat::Identity, FVector::ZeroVector, FVector(Scale, Scale, Scale));
		Out.Cell = Cell;
		return Out;
	}

	// The order of the cells, the same one Data/MwDistantStatics.cpp walks the exterior grids in.
	bool Less(FIntPoint A, FIntPoint B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDistantStaticsTest, "MorrowindUE.Data.DistantStatics", MW_TEST_FLAGS)

bool FMwDistantStaticsTest::RunTest(const FString&)
{
	// The one triangle (0,0,0), (300,0,0), (0,400,0): the box is 300 x 400 x 0, its diagonal 500, half of it 250.
	const FMwGlbMesh Triangle = DistantStaticsTest::TriangleMesh(FVector3f(0.f, 0.f, 0.f), FVector3f(300.f, 0.f, 0.f),
		FVector3f(0.f, 400.f, 0.f));
	TestTrue(TEXT("a 300x400x0 triangle is 250 cm from its centre to its corner"),
			FMath::Abs(MwGlbRadiusCm(Triangle) - 250.0f) < 0.001f);

	// A mesh with no section, and a section with no position, both measure nothing.
	FMwGlbMesh Empty;
	TestEqual(TEXT("an empty mesh has no radius"), MwGlbRadiusCm(Empty), 0.0f);
	FMwGlbMesh NoPositions = DistantStaticsTest::TriangleMesh(FVector3f::ZeroVector, FVector3f::ZeroVector, FVector3f::ZeroVector);
	NoPositions.Sections[0].Positions.Reset();
	TestEqual(TEXT("a section with no position has no radius"), MwGlbRadiusCm(NoPositions), 0.0f);

	/* Four refs, MinRadiusCm 2000:
	     "a" scale 1   -> 1000 * 1   = 1000  under 2000, dropped
	     "a" scale 2.5 -> 1000 * 2.5 = 2500  kept
	     "b" scale 1   -> 3000 * 1   = 3000  kept
	     "c" radius -1 -> the model is unknown, dropped
	   The radius of each distinct key is asked for once, so the lambda runs three times. */
	const TArray<FMwDistantStaticRef> Refs = {
		DistantStaticsTest::Ref(TEXT("a"), 1.0f, FIntPoint(1, 2)),
		DistantStaticsTest::Ref(TEXT("a"), 2.5f, FIntPoint(3, 4)),
		DistantStaticsTest::Ref(TEXT("b"), 1.0f, FIntPoint(5, 6)),
		DistantStaticsTest::Ref(TEXT("c"), 1.0f, FIntPoint(7, 8)),
	};
	int32 Calls = 0;
	TMap<FString, float> Radii;
	Radii.Add(TEXT("a"), 1000.0f);
	Radii.Add(TEXT("b"), 3000.0f);
	Radii.Add(TEXT("c"), -1.0f);
	const TArray<FMwDistantStaticGroup> Groups = MwSelectDistantStatics(Refs,
		[&](const FString& Key) { ++Calls; return Radii.FindRef(Key); }, 2000.0f);

	TestEqual(TEXT("the radius of every distinct key is asked once"), Calls, 3);
	TestEqual(TEXT("two models are big enough"), Groups.Num(), 2);
	if (Groups.Num() == 2)
	{
		TestEqual(TEXT("the groups come out sorted by key"), Groups[0].GlbKey, FString(TEXT("a")));
		TestEqual(TEXT("the second group is b"), Groups[1].GlbKey, FString(TEXT("b")));
		TestEqual(TEXT("the small instance of a is dropped"), Groups[0].Transforms.Num(), 1);
		TestEqual(TEXT("the kept instance of a stands in its cell"), Groups[0].Cells[0], FIntPoint(3, 4));
		TestTrue(TEXT("the kept instance of a is the one at scale 2.5"),
				FMath::Abs(float(Groups[0].Transforms[0].GetScale3D().X) - 2.5f) < 0.001f);
		TestEqual(TEXT("b keeps its one instance"), Groups[1].Transforms.Num(), 1);
		TestEqual(TEXT("b keeps its cell"), Groups[1].Cells[0], FIntPoint(5, 6));
		TestTrue(TEXT("the group carries the radius of its model"), FMath::Abs(Groups[1].ModelRadiusCm - 3000.0f) < 0.001f);
	}

	// The real content: every exterior cell of Morrowind.esm is walked and its instances listed.
	const FString Esm = DistantStaticsTest::EsmPath();
	if (TestTrue(TEXT("Morrowind.esm is there"), !Esm.IsEmpty()))
	{
		FMwContent Content;
		FString Error;
		if (TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{Esm}, Content, Error)))
		{
			const TArray<FMwDistantStaticRef> All = MwDistantStaticRefs(Content);
			TSet<FString> Keys;
			bool bKeyOk = true;
			bool bSorted = true;
			for (int32 I = 0; I < All.Num(); ++I)
			{
				const FMwDistantStaticRef& R = All[I];
				Keys.Add(R.GlbKey);
				if (R.GlbKey.IsEmpty() || !R.GlbKey.EndsWith(TEXT(".glb")))
				{
					bKeyOk = false;
				}
				if (I > 0 && DistantStaticsTest::Less(R.Cell, All[I - 1].Cell))
				{
					bSorted = false;
				}
			}
			AddInfo(FString::Printf(TEXT("DistantStatics: exteriors=%d refs=%d distinct_models=%d first_cell=%d,%d"),
									Content.Exteriors.Num(), All.Num(), Keys.Num(),
									All.Num() ? All[0].Cell.X : 0, All.Num() ? All[0].Cell.Y : 0));
			TestTrue(TEXT("the island outside the ring has statics"), All.Num() > 0);
			TestTrue(TEXT("every ref names a GLB key"), bKeyOk);
			TestTrue(TEXT("the refs come out in cell order, so the list is the same every run"), bSorted);
		}
	}

	return true;
}
