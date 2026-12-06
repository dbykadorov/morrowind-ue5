#include "Data/MwMeshCompare.h"
#include "Data/MwGlb.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwMeshCompareTest, "MorrowindUE.Data.MeshCompare", MW_TEST_FLAGS)

bool FMwMeshCompareTest::RunTest(const FString&)
{
	FMwMeshCompareTolerance Tol;
	Tol.PositionCm = 0.01;
	Tol.Normal = 0.01;
	Tol.Uv = 1e-4;
	Tol.Color = 1.0 / 255.0;

	auto MakeSection = [&](FName Slot, const TArray<FVector3f>& Pos, const TArray<FVector3f>& Norm, const TArray<FVector2f>& UV, const TArray<FVector4f>& Col, const TArray<uint32>& Idx) -> FMwGlbSection {
		FMwGlbSection S;
		S.Slot = Slot;
		S.Positions = Pos;
		S.Normals = Norm;
		S.UVs = UV;
		S.Colors = Col;
		S.Indices = Idx;
		return S;
	};

	auto MakeMesh = [&](const TArray<FMwGlbSection>& Secs) -> FMwGlbMesh {
		FMwGlbMesh M;
		M.Sections = Secs;
		return M;
	};

	auto MakeSlotDesc = [&](const FString& Alpha, const FString& Tex, bool Vc) -> FMwSlotDesc {
		FMwSlotDesc D;
		D.Alpha = Alpha;
		D.Texture = Tex;
		D.bVertexColors = Vc;
		return D;
	};

	// base mesh
	TArray<FVector3f> Pos;
	Pos.Add(FVector3f(0,0,0));
	Pos.Add(FVector3f(1,0,0));
	Pos.Add(FVector3f(0,1,0));
	TArray<FVector3f> Norm;
	Norm.Add(FVector3f(0,1,0));
	Norm.Add(FVector3f(0,1,0));
	Norm.Add(FVector3f(0,1,0));
	TArray<FVector2f> UV;
	UV.Add(FVector2f(0,0));
	UV.Add(FVector2f(1,0));
	UV.Add(FVector2f(0,1));
	TArray<FVector4f> Col;
	Col.Add(FVector4f(1,0,0,1));
	Col.Add(FVector4f(0,1,0,1));
	Col.Add(FVector4f(0,0,1,1));
	TArray<uint32> Idx;
	Idx.Add(0);
	Idx.Add(1);
	Idx.Add(2);

	FName Slot = FName(TEXT("mw_slot"));
	FMwGlbSection Sec = MakeSection(Slot, Pos, Norm, UV, Col, Idx);
	FMwGlbMesh MeshA = MakeMesh({Sec});
	FMwGlbMesh MeshB = MakeMesh({Sec});
	TMap<FName, FMwSlotDesc> SlotsA;
	SlotsA.Add(Slot, MakeSlotDesc(TEXT("opaque"), TEXT("tx"), false));
	TMap<FName, FMwSlotDesc> SlotsB;
	SlotsB.Add(Slot, MakeSlotDesc(TEXT("opaque"), TEXT("tx"), false));

	// identical
	{
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshB, SlotsB, Tol);
		TestTrue(TEXT("identical equal"), Res.bEqual);
		TestTrue(TEXT("identical no differences"), Res.Differences.Num() == 0);
	}

	// same triangles different order / reindexed / rotated
	{
		// The same triangle starting at its second corner: (1, 2, 0).
		TArray<uint32> Idx2;
		Idx2.Add(1);
		Idx2.Add(2);
		Idx2.Add(0);
		FMwGlbSection Sec2 = MakeSection(Slot, Pos, Norm, UV, Col, Idx2);
		FMwGlbMesh MeshC = MakeMesh({Sec2});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshC, SlotsB, Tol);
		TestTrue(TEXT("rotated equal"), Res.bEqual);
	}

	// Two triangles; the other mesh lists them in reverse order, with every corner its own vertex.
	{
		TArray<FVector3f> P = Pos;
		P.Add(FVector3f(1, 1, 0));
		TArray<FVector3f> N = Norm;
		N.Add(FVector3f(0, 1, 0));
		TArray<FVector2f> U = UV;
		U.Add(FVector2f(1, 1));
		TArray<FVector4f> C = Col;
		C.Add(FVector4f(1, 1, 1, 1));
		const TArray<uint32> Shared = {0, 1, 2, 1, 3, 2};
		TArray<FVector3f> P2; TArray<FVector3f> N2; TArray<FVector2f> U2; TArray<FVector4f> C2; TArray<uint32> I2;
		for (int32 T = 1; T >= 0; --T)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				const uint32 V = Shared[T * 3 + K];
				I2.Add(P2.Num());
				P2.Add(P[V]); N2.Add(N[V]); U2.Add(U[V]); C2.Add(C[V]);
			}
		}
		const FMwGlbMesh Two = MakeMesh({MakeSection(Slot, P, N, U, C, Shared)});
		const FMwGlbMesh TwoSplit = MakeMesh({MakeSection(Slot, P2, N2, U2, C2, I2)});
		auto Res = MwCompareMeshes(Two, SlotsA, TwoSplit, SlotsB, Tol);
		TestTrue(TEXT("reordered and split equal"), Res.bEqual);
		TestEqual(TEXT("reordered and split no differences"), Res.Differences.Num(), 0);
	}

	// reversed winding
	{
		TArray<uint32> IdxRev;
		IdxRev.Add(0);
		IdxRev.Add(2);
		IdxRev.Add(1);
		// Actually reversed winding means opposite orientation: (0,2,1) is rotation? Let's use (0,1,2) vs (0,2,1) which is not rotation.
		FMwGlbSection SecRev = MakeSection(Slot, Pos, Norm, UV, Col, IdxRev);
		FMwGlbMesh MeshRev = MakeMesh({SecRev});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshRev, SlotsB, Tol);
		TestTrue(TEXT("reversed winding not equal"), !Res.bEqual);
	}

	// position moved 0.02
	{
		TArray<FVector3f> PosM;
		PosM.Add(FVector3f(0,0,0));
		PosM.Add(FVector3f(1.02f,0,0));
		PosM.Add(FVector3f(0,1,0));
		FMwGlbSection SecM = MakeSection(Slot, PosM, Norm, UV, Col, Idx);
		FMwGlbMesh MeshM = MakeMesh({SecM});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshM, SlotsB, Tol);
		TestTrue(TEXT("pos 0.02 not equal"), !Res.bEqual);
	}

	// position moved 0.005
	{
		TArray<FVector3f> PosM;
		PosM.Add(FVector3f(0,0,0));
		PosM.Add(FVector3f(1.005f,0,0));
		PosM.Add(FVector3f(0,1,0));
		FMwGlbSection SecM = MakeSection(Slot, PosM, Norm, UV, Col, Idx);
		FMwGlbMesh MeshM = MakeMesh({SecM});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshM, SlotsB, Tol);
		TestTrue(TEXT("pos 0.005 equal"), Res.bEqual);
	}

	// uv off 1e-3
	{
		TArray<FVector2f> UVM;
		UVM.Add(FVector2f(0,0));
		UVM.Add(FVector2f(1.001f,0));
		UVM.Add(FVector2f(0,1));
		FMwGlbSection SecU = MakeSection(Slot, Pos, Norm, UVM, Col, Idx);
		FMwGlbMesh MeshU = MakeMesh({SecU});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshU, SlotsB, Tol);
		TestTrue(TEXT("uv off not equal"), !Res.bEqual);
	}

	// extra slot
	{
		FName Slot2 = FName(TEXT("mw_slot2"));
		FMwGlbSection Sec2 = MakeSection(Slot2, Pos, Norm, UV, Col, Idx);
		FMwGlbMesh MeshExtra = MakeMesh({Sec, Sec2});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshExtra, SlotsB, Tol);
		TestTrue(TEXT("extra slot not equal"), !Res.bEqual);
	}

	// different texture
	{
		TMap<FName, FMwSlotDesc> SlotsDiff;
		SlotsDiff.Add(Slot, MakeSlotDesc(TEXT("opaque"), TEXT("tx2"), false));
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshB, SlotsDiff, Tol);
		TestTrue(TEXT("different texture not equal"), !Res.bEqual);
	}

	// triangle count differs
	{
		TArray<uint32> Idx2;
		Idx2.Add(0);
		Idx2.Add(1);
		Idx2.Add(2);
		Idx2.Add(0);
		Idx2.Add(1);
		Idx2.Add(2);
		FMwGlbSection SecMore = MakeSection(Slot, Pos, Norm, UV, Col, Idx2);
		FMwGlbMesh MeshMore = MakeMesh({SecMore});
		auto Res = MwCompareMeshes(MeshA, SlotsA, MeshMore, SlotsB, Tol);
		TestTrue(TEXT("triangle count differs not equal"), !Res.bEqual);
	}

	return true;
}
