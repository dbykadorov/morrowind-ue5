#include "Data/MwTerrain.h"
#include "Data/MwCoords.h"
#include "Data/MwEsmParse.h"

// A port of tools/tes3tool/terrain.py (build_terrain_primitives, terrain_materials).
namespace
{
	constexpr int32 LandGridSize = 65;
	constexpr int32 LandTextureQuads = 4;
	constexpr int32 LandTextureGrid = 16;
	constexpr double LandCellSize = 8192.0;
	constexpr double LandStep = LandCellSize / (LandGridSize - 1);
	constexpr double LandSkirtWidth = 4096.0;
	constexpr double LandSkirtDepth = 2304.0;
	const TCHAR* DefaultLandTexture = TEXT("_land_default.tga");

	// Morrowind units, local to the cell -> what MwParseGlb gives for mw_to_glb of the point.
	FVector3f LandPointToUe(double X, double Y, double Z)
	{
		const double Scale = 0.01 * MwCoords::GlbToCm;
		return FVector3f(float(X * Scale), float(-Y * Scale), float(Z * Scale));
	}

	struct FMwLandSection
	{
		FMwGlbSection Mesh;
		// Grid vertex (y * 65 + x) -> index in the section.
		TMap<int32, uint32> Seen;
	};
}

TSet<FIntPoint> MwTerrainLandCells(const FMwContent& Content, const TArray<FIntPoint>& Cells)
{
	TSet<FIntPoint> Out;
	for (const FIntPoint& Cell : Cells)
	{
		FMwEsmLand Land;
		const TPair<int32, FMwEsmRecord>* Record = Content.Lands.Find(Cell);
		if (Record && MwEsmLandOf(Record->Value, Land) && Land.Heights.Num() == LandGridSize * LandGridSize)
		{
			Out.Add(Cell);
		}
	}
	return Out;
}

uint8 MwTerrainOpenSides(const TSet<FIntPoint>& LandCells, FIntPoint Grid)
{
	uint8 Sides = 0;
	Sides |= LandCells.Contains(FIntPoint(Grid.X, Grid.Y + 1)) ? 0 : MwSideNorth;
	Sides |= LandCells.Contains(FIntPoint(Grid.X + 1, Grid.Y)) ? 0 : MwSideEast;
	Sides |= LandCells.Contains(FIntPoint(Grid.X, Grid.Y - 1)) ? 0 : MwSideSouth;
	Sides |= LandCells.Contains(FIntPoint(Grid.X - 1, Grid.Y)) ? 0 : MwSideWest;
	return Sides;
}

bool MwBuildTerrain(const FMwContent& Content, FIntPoint Grid, uint8 OpenSides, FMwGlbMesh& Out,
	TMap<FName, FMwSlotDesc>& Slots, FString& Error)
{
	const TPair<int32, FMwEsmRecord>* Record = Content.Lands.Find(Grid);
	FMwEsmLand Land;
	if (!Record || !MwEsmLandOf(Record->Value, Land) || Land.Heights.Num() != LandGridSize * LandGridSize ||
		Land.Normals.Num() != LandGridSize * LandGridSize || Land.Colors.Num() != LandGridSize * LandGridSize || Land.TextureIndices.Num() != LandTextureGrid * LandTextureGrid)
	{
		Error = FString::Printf(TEXT("cell %d,%d has no land data"), Grid.X, Grid.Y);
		return false;
	}

	// The texture of a 4x4 quad block: 0 is the default texture, n is LTEX n - 1 of the file of the LAND record.
	auto TextureOf = [&](int32 CellX, int32 CellY) -> FString
	{
		const int32 Number = Land.TextureIndices[CellY * LandTextureGrid + CellX];
		const FString* Name = Number ? Content.LandTexture(Record->Key, Number - 1) : nullptr;
		return Name ? *Name : FString(DefaultLandTexture);
	};
	TMap<FString, FMwLandSection> Sections;
	auto SectionFor = [&](int32 CellX, int32 CellY) -> FMwLandSection&
	{
		const FString Texture = TextureOf(CellX, CellY);
		const FString SlotName = TEXT("land_") + MwTextureKey(Texture).Replace(TEXT("/"), TEXT("__"));
		FMwLandSection* Section = Sections.Find(SlotName);
		if (!Section)
		{
			Section = &Sections.Add(SlotName);
			Section->Mesh.Slot = FName(*SlotName);
			// terrain._texture_file: the file as the converter names it for models.
			FString File = Texture.Replace(TEXT("\\"), TEXT("/")).TrimStartAndEnd().ToLower();
			if (!File.StartsWith(TEXT("textures/")))
			{
				File = TEXT("textures/") + File;
			}
			Slots.Add(Section->Mesh.Slot, FMwSlotDesc{TEXT("opaque"), File, true});
		}
		return *Section;
	};
	auto ColorOf = [&](int32 X, int32 Y)
	{
		const FVector3f& C = Land.Colors[Y * LandGridSize + X];
		return FVector4f(C.X, C.Y, C.Z, 1.f);
	};
	auto Height = [&](int32 X, int32 Y) { return double(Land.Heights[Y * LandGridSize + X]); };

	for (int32 CellY = 0; CellY < LandTextureGrid; ++CellY)
	{
		for (int32 CellX = 0; CellX < LandTextureGrid; ++CellX)
		{
			FMwLandSection& Section = SectionFor(CellX, CellY);
			for (int32 QuadY = CellY * LandTextureQuads; QuadY < (CellY + 1) * LandTextureQuads; ++QuadY)
			{
				for (int32 QuadX = CellX * LandTextureQuads; QuadX < (CellX + 1) * LandTextureQuads; ++QuadX)
				{
					// quad_triangles: counter-clockwise from above, the diagonal alternates as in OpenMW.
					const FIntPoint A(QuadX, QuadY), B(QuadX + 1, QuadY), C(QuadX + 1, QuadY + 1), D(QuadX, QuadY + 1);
					const bool bOdd = (QuadY + QuadX % 2) % 2 == 1;
					const FIntPoint Corners[6] = {bOdd ? B : A, C, D, A, B, bOdd ? D : C};
					for (const FIntPoint& Corner : Corners)
					{
						const int32 Key = Corner.Y * LandGridSize + Corner.X;
						const uint32* Index = Section.Seen.Find(Key);
						if (!Index)
						{
							Index = &Section.Seen.Add(Key, Section.Mesh.Positions.Num());
							const FIntVector& N = Land.Normals[Key];
							FVector3d Normal(N.X, N.Y, N.Z);
							const double Length = Normal.Size();
							Normal /= Length > 0.0 ? Length : 1.0;
							Section.Mesh.Positions.Add(LandPointToUe(Corner.X * LandStep, Corner.Y * LandStep, Height(Corner.X, Corner.Y)));
							Section.Mesh.Normals.Add(FVector3f(float(Normal.X), float(-Normal.Y), float(Normal.Z)));
							Section.Mesh.UVs.Add(FVector2f(float(Corner.X) / LandTextureQuads, float(Corner.Y) / LandTextureQuads));
							Section.Mesh.Colors.Add(ColorOf(Corner.X, Corner.Y));
						}
						Section.Mesh.Indices.Add(*Index);
					}
				}
			}
		}
	}

	// The skirt along the open sides (_skirt_quads, _add_skirt): the edge continues outwards and down into the sea.
	const int32 Last = LandGridSize - 1;
	struct FCorner { FVector3d Point; FIntPoint Vertex; };
	auto Inner = [&](int32 X, int32 Y) { return FCorner{FVector3d(X * LandStep, Y * LandStep, Height(X, Y)), FIntPoint(X, Y)}; };
	auto Outer = [&](int32 X, int32 Y)
	{
		// A corner vertex moves out along both of its open sides, which closes the corner.
		const double Dx = (X == 0 && (OpenSides & MwSideWest) ? -LandSkirtWidth : 0.0) + (X == Last && (OpenSides & MwSideEast) ? LandSkirtWidth : 0.0);
		const double Dy = (Y == 0 && (OpenSides & MwSideSouth) ? -LandSkirtWidth : 0.0) + (Y == Last && (OpenSides & MwSideNorth) ? LandSkirtWidth : 0.0);
		return FCorner{FVector3d(X * LandStep + Dx, Y * LandStep + Dy, FMath::Min(Height(X, Y), -LandSkirtDepth)), FIntPoint(X, Y)};
	};
	const double LandTextureStep = LandStep * LandTextureQuads;
	auto AddQuad = [&](int32 CellX, int32 CellY, const FCorner Corners[4])
	{
		FMwGlbSection& Mesh = SectionFor(CellX, CellY).Mesh;
		const FVector3d First = (Corners[1].Point - Corners[0].Point) ^ (Corners[2].Point - Corners[0].Point);
		const FVector3d Second = (Corners[2].Point - Corners[0].Point) ^ (Corners[3].Point - Corners[0].Point);
		FVector3d Normal = First + Second;
		const double Length = Normal.Size();
		Normal /= Length > 0.0 ? Length : 1.0;
		const uint32 Base = Mesh.Positions.Num();
		for (int32 K = 0; K < 4; ++K)
		{
			const FCorner& Corner = Corners[K];
			Mesh.Positions.Add(LandPointToUe(Corner.Point.X, Corner.Point.Y, Corner.Point.Z));
			Mesh.Normals.Add(FVector3f(float(Normal.X), float(-Normal.Y), float(Normal.Z)));
			Mesh.UVs.Add(FVector2f(float(Corner.Point.X / LandTextureStep), float(Corner.Point.Y / LandTextureStep)));
			Mesh.Colors.Add(ColorOf(Corner.Vertex.X, Corner.Vertex.Y));
		}
		Mesh.Indices.Append({Base, Base + 1, Base + 2, Base, Base + 2, Base + 3});
	};
	for (int32 I = 0; I < Last; ++I)
	{
		const int32 Cell = FMath::Min(I / LandTextureQuads, LandTextureGrid - 1);
		if (OpenSides & MwSideSouth)
		{
			const FCorner Quad[4] = {Outer(I, 0), Outer(I + 1, 0), Inner(I + 1, 0), Inner(I, 0)};
			AddQuad(Cell, 0, Quad);
		}
		if (OpenSides & MwSideNorth)
		{
			const FCorner Quad[4] = {Inner(I, Last), Inner(I + 1, Last), Outer(I + 1, Last), Outer(I, Last)};
			AddQuad(Cell, LandTextureGrid - 1, Quad);
		}
		if (OpenSides & MwSideWest)
		{
			const FCorner Quad[4] = {Outer(0, I), Inner(0, I), Inner(0, I + 1), Outer(0, I + 1)};
			AddQuad(0, Cell, Quad);
		}
		if (OpenSides & MwSideEast)
		{
			const FCorner Quad[4] = {Inner(Last, I), Outer(Last, I), Outer(Last, I + 1), Inner(Last, I + 1)};
			AddQuad(LandTextureGrid - 1, Cell, Quad);
		}
	}

	// One section per land texture, sorted by slot name.
	TArray<FString> Names;
	Sections.GetKeys(Names);
	Names.Sort();
	for (const FString& Name : Names)
	{
		Out.Sections.Add(MoveTemp(Sections[Name].Mesh));
	}
	return true;
}
