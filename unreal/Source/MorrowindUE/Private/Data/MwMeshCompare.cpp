#include "MwMeshCompare.h"

struct FCorner
{
	FVector3f Pos;
	FVector3f Normal;
	FVector2f UV;
	FVector4f Color;
};

struct FTriangle
{
	FCorner C[3];
	FVector3f Centroid;
};

static FTriangle MakeTriangle(const FMwGlbSection& Sec, int I0, int I1, int I2)
{
	FTriangle T;
	auto Get = [&](int Idx, TArray<FVector3f> const& Arr) -> FVector3f {
		if (Arr.Num() == 0) { return FVector3f::ZeroVector; }
		return Arr[Idx];
	};
	auto Get2 = [&](int Idx, TArray<FVector2f> const& Arr) -> FVector2f {
		if (Arr.Num() == 0) { return FVector2f::ZeroVector; }
		return Arr[Idx];
	};
	auto Get4 = [&](int Idx, TArray<FVector4f> const& Arr) -> FVector4f {
		if (Arr.Num() == 0) { return FVector4f(0.f, 0.f, 0.f, 0.f); }
		return Arr[Idx];
	};
	int Idxs[3] = { I0, I1, I2 };
	for (int i = 0; i < 3; ++i)
	{
		int Idx = Idxs[i];
		T.C[i].Pos = Get(Idx, Sec.Positions);
		T.C[i].Normal = Get(Idx, Sec.Normals);
		T.C[i].UV = Get2(Idx, Sec.UVs);
		T.C[i].Color = Get4(Idx, Sec.Colors);
	}
	T.Centroid = (T.C[0].Pos + T.C[1].Pos + T.C[2].Pos) / 3.0f;
	return T;
}

static bool TrianglesMatch(const FTriangle& A, const FTriangle& B, double PosTol, double NormalTol, double UvTol, double ColorTol, double& OutPosDiff, double& OutNormalDiff, double& OutUvDiff, double& OutColorDiff)
{
	double MaxPos = 0.0;
	double MaxNormal = 0.0;
	double MaxUv = 0.0;
	double MaxColor = 0.0;
	for (int Rot = 0; Rot < 3; ++Rot)
	{
		bool Ok = true;
		MaxPos = 0.0;
		MaxNormal = 0.0;
		MaxUv = 0.0;
		MaxColor = 0.0;
		for (int i = 0; i < 3; ++i)
		{
			int j = (i + Rot) % 3;
			const FCorner& Ca = A.C[i];
			const FCorner& Cb = B.C[j];
			double PosDiff = (Ca.Pos - Cb.Pos).Size();
			if (PosDiff > PosTol) { Ok = false; break; }
			MaxPos = FMath::Max(MaxPos, PosDiff);
			double Ndx = FMath::Abs(Ca.Normal.X - Cb.Normal.X);
			double Ndy = FMath::Abs(Ca.Normal.Y - Cb.Normal.Y);
			double Ndz = FMath::Abs(Ca.Normal.Z - Cb.Normal.Z);
			if (Ndx > NormalTol || Ndy > NormalTol || Ndz > NormalTol) { Ok = false; break; }
			MaxNormal = FMath::Max(MaxNormal, FMath::Max(Ndx, FMath::Max(Ndy, Ndz)));
			double Udx = FMath::Abs(Ca.UV.X - Cb.UV.X);
			double Udy = FMath::Abs(Ca.UV.Y - Cb.UV.Y);
			if (Udx > UvTol || Udy > UvTol) { Ok = false; break; }
			double UvDiff = FMath::Max(Udx, Udy);
			MaxUv = FMath::Max(MaxUv, UvDiff);
			double Cdx = FMath::Abs(Ca.Color.X - Cb.Color.X);
			double Cdy = FMath::Abs(Ca.Color.Y - Cb.Color.Y);
			double Cdz = FMath::Abs(Ca.Color.Z - Cb.Color.Z);
			double Cda = FMath::Abs(Ca.Color.W - Cb.Color.W);
			if (Cdx > ColorTol || Cdy > ColorTol || Cdz > ColorTol || Cda > ColorTol) { Ok = false; break; }
			double ColorDiff = FMath::Max(FMath::Max(Cdx, Cdy), FMath::Max(Cdz, Cda));
			MaxColor = FMath::Max(MaxColor, ColorDiff);
		}
		if (Ok)
		{
			OutPosDiff = MaxPos;
			OutNormalDiff = MaxNormal;
			OutUvDiff = MaxUv;
			OutColorDiff = MaxColor;
			return true;
		}
	}
	return false;
}

FMwMeshCompareResult MwCompareMeshes(const FMwGlbMesh& A, const TMap<FName, FMwSlotDesc>& SlotsA,
	const FMwGlbMesh& B, const TMap<FName, FMwSlotDesc>& SlotsB, const FMwMeshCompareTolerance& Tol)
{
	FMwMeshCompareResult Res;
	// collect slot names
	TSet<FName> NamesA;
	TSet<FName> NamesB;
	for (const FMwGlbSection& Sec : A.Sections)
	{
		NamesA.Add(Sec.Slot);
	}
	for (const FMwGlbSection& Sec : B.Sections)
	{
		NamesB.Add(Sec.Slot);
	}
	bool SetsEqual = NamesA.Num() == NamesB.Num();
	for (FName Name : NamesA)
	{
		if (!NamesB.Contains(Name))
		{
			SetsEqual = false;
			break;
		}
	}
	if (!SetsEqual)
	{
		Res.bEqual = false;
		Res.Differences.Add(TEXT("slot sets differ"));
		return Res;
	}
	// helper to build triangles per slot
	auto BuildTriangles = [&](const FMwGlbMesh& Mesh) -> TMap<FName, TArray<FTriangle>> {
		TMap<FName, TArray<FTriangle>> Out;
		for (const FMwGlbSection& Sec : Mesh.Sections)
		{
			TArray<FTriangle>& Arr = Out.FindOrAdd(Sec.Slot);
			int N = Sec.Indices.Num();
			for (int i = 0; i + 2 < N; i += 3)
			{
				int I0 = Sec.Indices[i];
				int I1 = Sec.Indices[i + 1];
				int I2 = Sec.Indices[i + 2];
				FTriangle T = MakeTriangle(Sec, I0, I1, I2);
				Arr.Add(T);
			}
		}
		return Out;
	};
	TMap<FName, TArray<FTriangle>> TrisA = BuildTriangles(A);
	TMap<FName, TArray<FTriangle>> TrisB = BuildTriangles(B);
	double CellSize = 10.0 * Tol.PositionCm;
	for (FName Slot : NamesA)
	{
		// description check
		bool HasA = SlotsA.Contains(Slot);
		bool HasB = SlotsB.Contains(Slot);
		if (HasA != HasB)
		{
			Res.bEqual = false;
			Res.Differences.Add(FString::Printf(TEXT("slot %s: description missing on one side"), *Slot.ToString()));
			continue;
		}
		if (HasA)
		{
			const FMwSlotDesc& DA = SlotsA[Slot];
			const FMwSlotDesc& DB = SlotsB[Slot];
			if (DA.Alpha != DB.Alpha || DA.Texture != DB.Texture || DA.bVertexColors != DB.bVertexColors)
			{
				Res.bEqual = false;
				Res.Differences.Add(FString::Printf(TEXT("slot %s: description differs"), *Slot.ToString()));
			}
		}
		TArray<FTriangle>* PA = TrisA.Find(Slot);
		TArray<FTriangle>* PB = TrisB.Find(Slot);
		if (!PA || !PB)
		{
			Res.bEqual = false;
			Res.Differences.Add(FString::Printf(TEXT("slot %s: missing triangles"), *Slot.ToString()));
			continue;
		}
		TArray<FTriangle>& TA = *PA;
		TArray<FTriangle>& TB = *PB;
		if (TA.Num() != TB.Num())
		{
			Res.bEqual = false;
			Res.Differences.Add(FString::Printf(TEXT("slot %s: triangles %d vs %d"), *Slot.ToString(), TA.Num(), TB.Num()));
			continue;
		}
		// spatial hash for B
		TMap<FIntVector, TArray<int>> Hash;
		for (int i = 0; i < TB.Num(); ++i)
		{
			const FTriangle& T = TB[i];
			int Cx = FMath::FloorToInt(T.Centroid.X / CellSize);
			int Cy = FMath::FloorToInt(T.Centroid.Y / CellSize);
			int Cz = FMath::FloorToInt(T.Centroid.Z / CellSize);
			FIntVector Key(Cx, Cy, Cz);
			TArray<int>& List = Hash.FindOrAdd(Key);
			List.Add(i);
		}
		TArray<bool> Used;
		Used.Init(false, TB.Num());
		int Unmatched = 0;
		for (int i = 0; i < TA.Num(); ++i)
		{
			const FTriangle& TAi = TA[i];
			int Cx = FMath::FloorToInt(TAi.Centroid.X / CellSize);
			int Cy = FMath::FloorToInt(TAi.Centroid.Y / CellSize);
			int Cz = FMath::FloorToInt(TAi.Centroid.Z / CellSize);
			bool Matched = false;
			for (int dx = -1; dx <= 1 && !Matched; ++dx)
			{
				for (int dy = -1; dy <= 1 && !Matched; ++dy)
				{
					for (int dz = -1; dz <= 1 && !Matched; ++dz)
					{
						FIntVector Key(Cx + dx, Cy + dy, Cz + dz);
						TArray<int>* ListPtr = Hash.Find(Key);
						if (!ListPtr) { continue; }
						for (int Idx : *ListPtr)
						{
							if (Used[Idx]) { continue; }
							double PosDiff = 0.0, NormalDiff = 0.0, UvDiff = 0.0, ColorDiff = 0.0;
							if (TrianglesMatch(TAi, TB[Idx], Tol.PositionCm, Tol.Normal, Tol.Uv, Tol.Color, PosDiff, NormalDiff, UvDiff, ColorDiff))
							{
								Used[Idx] = true;
								Matched = true;
								Res.MaxPositionCm = FMath::Max(Res.MaxPositionCm, PosDiff);
								Res.MaxNormal = FMath::Max(Res.MaxNormal, NormalDiff);
								Res.MaxUv = FMath::Max(Res.MaxUv, UvDiff);
								Res.MaxColor = FMath::Max(Res.MaxColor, ColorDiff);
								break;
							}
						}
					}
				}
			}
			if (!Matched)
			{
				++Unmatched;
			}
		}
		if (Unmatched > 0)
		{
			Res.bEqual = false;
			Res.Differences.Add(FString::Printf(TEXT("slot %s: %d triangles unmatched"), *Slot.ToString(), Unmatched));
		}
	}
	return Res;
}
