#include "World/MwShoreFoam.h"

#include "Data/MwCoords.h"
#include "Data/MwEsmParse.h"
#include "Data/MwGlb.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MwLog.h"

/* The marching squares of runtime step 37 W4. Everything here works in the grid of the LAND record: the vertex
   (X, Y) of the grid has the height Heights[Y * GridSize + X], and the square (X, Y) - (X+1, Y+1) is one cell of
   that grid. The crossing points come out in grid units and are turned into the cm of the cell's local frame at the
   end, with the same flip of y as Data/MwTerrain.cpp does. */

namespace
{
	struct FFoamPoint
	{
		double X = 0.0;
		double Y = 0.0;
	};

	// Where the level cuts the edge from the height A to the height B, as a fraction of that edge (0..1).
	double FoamEdgeT(double A, double B, double Level)
	{
		const double Delta = B - A;
		if (FMath::Abs(Delta) < 1e-9)
		{
			return 0.5;
		}
		return FMath::Clamp((Level - A) / Delta, 0.0, 1.0);
	}

	/* W4b: the pieces of one cell are joined into chains before the strip is built, so that the vertices of the
	   band at a joint are shared by the two pieces and the offsets go along the bisector of the two normals. A
	   piece of the chain, oriented along the walk: A -> B, with the water side (NX, NY). */
	struct FChainSegment
	{
		double AX = 0.0;
		double AY = 0.0;
		double BX = 0.0;
		double BY = 0.0;
		double NX = 0.0;
		double NY = 0.0;
	};

	// The key of an end point, rounded to 1 cm: two ends with the same key are the same point of the coast.
	int64 FoamPointKey(double X, double Y)
	{
		return (int64(llround(X)) << 32) ^ (int64(llround(Y)) & 0xffffffffLL);
	}

	/* Group the pieces of a cell into chains that share their end points. A piece already in a chain is never taken
	   twice, so a junction where three pieces meet becomes one chain that goes through two of them and a separate
   strip for the third; at this grid size a piece of the iso-line never branches more than that. */
	TArray<TArray<FChainSegment>> MwFoamChains(const TArray<FMwFoamSegment>& Segments)
	{
		TArray<TArray<FChainSegment>> Chains;
		const int32 Count = Segments.Num();
		if (Count <= 0)
		{
			return Chains;
		}

		TMap<int64, TArray<int32>> Ends;
		for (int32 I = 0; I < Count; ++I)
		{
			Ends.FindOrAdd(FoamPointKey(Segments[I].X0, Segments[I].Y0)).Add(I);
			Ends.FindOrAdd(FoamPointKey(Segments[I].X1, Segments[I].Y1)).Add(I);
		}
		TArray<char> Used;
		Used.SetNum(Count);

		auto TakeAt = [&](int64 Key) -> int32
		{
			const TArray<int32>* List = Ends.Find(Key);
			if (!List)
			{
				return -1;
			}
			for (int32 Index : *List)
			{
				if (!Used[Index])
				{
					Used[Index] = 1;
					return Index;
				}
			}
			return -1;
		};
		auto Orient = [&](int32 I, bool bForward) -> FChainSegment
		{
			FChainSegment Chain;
			if (bForward)
			{
				Chain.AX = Segments[I].X0;
				Chain.AY = Segments[I].Y0;
				Chain.BX = Segments[I].X1;
				Chain.BY = Segments[I].Y1;
			}
			else
			{
				Chain.AX = Segments[I].X1;
				Chain.AY = Segments[I].Y1;
				Chain.BX = Segments[I].X0;
				Chain.BY = Segments[I].Y0;
			}
			Chain.NX = Segments[I].WaterX;
			Chain.NY = Segments[I].WaterY;
			return Chain;
		};

		for (int32 I = 0; I < Count; ++I)
		{
			if (Used[I])
			{
				continue;
			}
			Used[I] = 1;
			TArray<FChainSegment> Chain;
			Chain.Add(Orient(I, true));

			// Grow the chain forward from its last end, then backward from its first end (the pieces found going
			// backward are collected in reverse and put in front of the chain at the end).
			while (Chain.Num() > 0)
			{
				const FChainSegment& Last = Chain[Chain.Num() - 1];
				const int64 Key = FoamPointKey(Last.BX, Last.BY);
				const int32 J = TakeAt(Key);
				if (J < 0)
				{
					break;
				}
				Chain.Add(Orient(J, FoamPointKey(Segments[J].X0, Segments[J].Y0) == Key));
			}
			TArray<FChainSegment> Back;
			while (Chain.Num() > 0)
			{
				const FChainSegment& First = Chain[0];
				const int64 Key = FoamPointKey(First.AX, First.AY);
				const int32 J = TakeAt(Key);
				if (J < 0)
				{
					break;
				}
				Back.Add(Orient(J, FoamPointKey(Segments[J].X1, Segments[J].Y1) == Key));
			}
			TArray<FChainSegment> Full;
			for (int32 K = Back.Num() - 1; K >= 0; --K)
			{
				Full.Add(Back[K]);
			}
			for (const FChainSegment& Piece : Chain)
			{
				Full.Add(Piece);
			}
			Chains.Add(MoveTemp(Full));
		}
		return Chains;
	}

	/* The foam material instances of the cells built so far, and the last value of each cvar that was really
	   written on them. Names are prefixed: this file sits in the unity chunk of Private/World.
	   Weak pointers, because a cell unloads during a flight and its material instance goes with it: the walk in
	   MwApplyShoreFoamParams drops the dead ones, so the list does not grow with every cell the streamer touched. */
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> FoamMids;
	float FoamLastOpacity = -1.f;
	float FoamLastBreakup = -1.f;
	float FoamLastSharp = -1.f;
	// The FoamOpacity the material asset carries; the cvar multiplies it (W4b: the asset default is 0.6).
	const float FoamBaseOpacity = 0.6f;
}

TArray<double> MwLandHeightsCm(const FMwEsmLand& Land)
{
	TArray<double> Out;
	Out.SetNum(Land.Heights.Num());
	for (int32 I = 0; I < Land.Heights.Num(); ++I)
	{
		Out[I] = double(Land.Heights[I]) * MwCoords::UnitsToCm;
	}
	return Out;
}

TArray<FMwFoamSegment> MwShoreIsoLines(const TArray<double>& Heights, double StepCm, double WaterZCm)
{
	TArray<FMwFoamSegment> Out;
	const int32 GridSize = int32(FMath::Sqrt(double(Heights.Num())));
	if (GridSize < 2 || Heights.Num() != GridSize * GridSize || StepCm <= 0.0)
	{
		return Out;
	}
	auto Height = [&](int32 X, int32 Y) { return Heights[Y * GridSize + X]; };

	for (int32 Y = 0; Y + 1 < GridSize; ++Y)
	{
		for (int32 X = 0; X + 1 < GridSize; ++X)
		{
			// Corner 0 = (X, Y), 1 = (X+1, Y), 2 = (X+1, Y+1), 3 = (X, Y+1); "in" means above the water level.
			const double C0 = Height(X, Y);
			const double C1 = Height(X + 1, Y);
			const double C2 = Height(X + 1, Y + 1);
			const double C3 = Height(X, Y + 1);
			int32 Mask = 0;
			const bool b0 = C0 > WaterZCm;
			const bool b1 = C1 > WaterZCm;
			const bool b2 = C2 > WaterZCm;
			const bool b3 = C3 > WaterZCm;
			if (b0) Mask |= 1;
			if (b1) Mask |= 2;
			if (b2) Mask |= 4;
			if (b3) Mask |= 8;
			if (Mask == 0 || Mask == 15)
			{
				continue; // the whole cell is dry or the whole cell is under
			}

			// The four edges of the cell, in the order 0 = bottom, 1 = right, 2 = top, 3 = left.
			FFoamPoint Edge[4];
			bool bEdge[4] = {false, false, false, false};
			if (b0 != b1)
			{
				const double T = FoamEdgeT(C0, C1, WaterZCm);
				Edge[0] = {X + T, double(Y)};
				bEdge[0] = true;
			}
			if (b1 != b2)
			{
				const double T = FoamEdgeT(C1, C2, WaterZCm);
				Edge[1] = {X + 1.0, Y + T};
				bEdge[1] = true;
			}
			if (b2 != b3)
			{
				const double T = FoamEdgeT(C2, C3, WaterZCm);
				Edge[2] = {X + 1.0 - T, Y + 1.0};
				bEdge[2] = true;
			}
			if (b3 != b0)
			{
				const double T = FoamEdgeT(C3, C0, WaterZCm);
				Edge[3] = {double(X), Y + 1.0 - T};
				bEdge[3] = true;
			}

			FFoamPoint Pairs[2][2];
			int32 Pieces = 0;
			if (Mask == 5 || Mask == 10)
			{
				// The ambiguous case: two opposite corners in. The average of the four corners decides which of the
				// two ways the line goes through the cell: land at the centre cuts off the two water corners, water
				// at the centre cuts off the two land corners.
				const bool bCentreLand = (C0 + C1 + C2 + C3) / 4.0 > WaterZCm;
				if (bCentreLand)
				{
					Pairs[0][0] = Edge[0]; Pairs[0][1] = Edge[1];
					Pairs[1][0] = Edge[2]; Pairs[1][1] = Edge[3];
				}
				else
				{
					Pairs[0][0] = Edge[0]; Pairs[0][1] = Edge[3];
					Pairs[1][0] = Edge[1]; Pairs[1][1] = Edge[2];
				}
				Pieces = 2;
			}
			else
			{
				FFoamPoint Found[2];
				int32 FoundCount = 0;
				for (int32 E = 0; E < 4; ++E)
				{
					if (bEdge[E])
					{
						Found[FoundCount++] = Edge[E];
					}
				}
				if (FoundCount != 2)
				{
					continue; // a corner exactly at the level: the cell only touches the water at one point
				}
				Pairs[0][0] = Found[0];
				Pairs[0][1] = Found[1];
				Pieces = 1;
			}

			// The gradient of the height over the cell: the water lies where the land is lower.
			const double GradX = ((C1 + C2) - (C0 + C3)) / 2.0;
			const double GradY = ((C3 + C2) - (C0 + C1)) / 2.0;
			const double Length = FMath::Sqrt(GradX * GradX + GradY * GradY);
			if (Length < 1e-6)
			{
				continue; // a flat sheet at the level: no side of the line is the water side
			}
			const double WaterX = -GradX / Length;
			const double WaterY = -GradY / Length;

			for (int32 P = 0; P < Pieces; ++P)
			{
				const FFoamPoint& A = Pairs[P][0];
				const FFoamPoint& B = Pairs[P][1];
				if (FMath::Abs(A.X - B.X) < 1e-9 && FMath::Abs(A.Y - B.Y) < 1e-9)
				{
					continue;
				}
				FMwFoamSegment Segment;
				// The local frame of the terrain mesh: x east, y = -grid y (Data/MwTerrain.cpp LandPointToUe).
				Segment.X0 = A.X * StepCm;
				Segment.Y0 = -A.Y * StepCm;
				Segment.X1 = B.X * StepCm;
				Segment.Y1 = -B.Y * StepCm;
				Segment.WaterX = WaterX;
				Segment.WaterY = -WaterY;
				Out.Add(Segment);
			}
		}
	}
	return Out;
}

int32 MwBuildShoreFoamMesh(const TArray<FMwFoamSegment>& Segments, double WaterZCm, double OriginX, double OriginY,
    FMwGlbMesh& Out)
{
	FMwGlbSection Section;
	Section.Slot = FName(TEXT("shore_foam"));
	const double Z = WaterZCm + MwFoamLiftCm;

	auto AddVertex = [&](double X, double Y, double Band) -> uint32
	{
		const uint32 Index = uint32(Section.Positions.Num());
		Section.Positions.Add(FVector3f(float(X), float(Y), float(Z)));
		Section.Normals.Add(FVector3f(0.f, 0.f, 1.f));
		// UV0.x is the world position of the vertex along the coast in metres; UV0.y is the profile value of the
		// row of the band, which is the number the colour carries too.
		const double WorldX = OriginX + X;
		const double WorldY = OriginY + Y;
		Section.UVs.Add(FVector2f(float((WorldX + WorldY) / MwFoamUvCm), float(Band)));
		Section.Colors.Add(FVector4f(float(Band), 0.f, 0.f, 1.f));
		return Index;
	};

	/* A flat quad, wound the way the terrain of the cell is wound: Data/MwTerrain.cpp makes the triangles (A, B, C)
	   and (A, C, D) of a grid square, whose cross product points down in UE axes for a face that looks up. So an
	   upward face has (P1 - P0) x (P2 - P0) with a negative Z; a ring that comes out the other way is reversed. */
	auto AddQuad = [&](uint32 A, uint32 B, uint32 C, uint32 D)
	{
		const FVector3f& P0 = Section.Positions[A];
		const FVector3f& P1 = Section.Positions[B];
		const FVector3f& P2 = Section.Positions[C];
		const double CrossZ = double(P1.X - P0.X) * double(P2.Y - P0.Y) - double(P1.Y - P0.Y) * double(P2.X - P0.X);
		if (CrossZ > 0.0)
		{
			Section.Indices.Append({A, D, C, A, C, B});
		}
		else
		{
			Section.Indices.Append({A, B, C, A, C, D});
		}
	};

	/* The four rows of the band at one point of the coast, measured along (DX, DY), which is the water-side
	   direction of that point already multiplied by the mitre length. Row 0 is the water edge, row 1 the peak of
	   the foam MwFoamPeakCm into the water, row 2 the iso-line, row 3 the land edge. */
	const double RowOffset[MwFoamBandRows + 1] = {MwFoamWaterWidthCm, MwFoamPeakCm, 0.0, -MwFoamLandWidthCm};
	const double RowBand[MwFoamBandRows + 1] = {0.0, 1.0, MwFoamLineBand, 0.0};

	for (const TArray<FChainSegment>& Chain : MwFoamChains(Segments))
	{
		const int32 Pieces = Chain.Num();
		if (Pieces == 1)
		{
			// The old per-segment path, for a piece that touches no other piece: its own eight vertices, no joint.
			const FChainSegment& S = Chain[0];
			uint32 End[2][MwFoamBandRows + 1];
			for (int32 E = 0; E < 2; ++E)
			{
				const double PX = E == 0 ? S.AX : S.BX;
				const double PY = E == 0 ? S.AY : S.BY;
				for (int32 R = 0; R <= MwFoamBandRows; ++R)
				{
					End[E][R] = AddVertex(PX + S.NX * RowOffset[R], PY + S.NY * RowOffset[R], RowBand[R]);
				}
			}
			for (int32 R = 0; R < MwFoamBandRows; ++R)
			{
				AddQuad(End[0][R], End[1][R], End[1][R + 1], End[0][R + 1]);
			}
			continue;
		}

		/* A chain: the vertices of the band are shared by the pieces that meet at a point. The offset direction of
		   a joint is the normalised average of the water-side normals of the two pieces (the bisector), and the
		   distance along it is the width times the mitre length 2 / |N0 + N1|, clamped to MwFoamMitreMax so a
		   hairpin joint does not shoot the strip off the coast. */
		const int32 Points = Pieces + 1;
		TArray<uint32> Verts;
		Verts.SetNum(Points * (MwFoamBandRows + 1));
		for (int32 P = 0; P < Points; ++P)
		{
			double PX = 0.0;
			double PY = 0.0;
			double NX = 0.0;
			double NY = 0.0;
			double Factor = 1.0;
			if (P == 0)
			{
				PX = Chain[0].AX;
				PY = Chain[0].AY;
				NX = Chain[0].NX;
				NY = Chain[0].NY;
			}
			else
			{
				// A joint of the chain: the offset direction is the bisector of the two pieces that meet here. The
				// last point of the chain has only one piece on its side, so it keeps that piece's own normal.
				PX = Chain[P - 1].BX;
				PY = Chain[P - 1].BY;
				NX = Chain[P - 1].NX;
				NY = Chain[P - 1].NY;
				if (P < Pieces)
				{
					NX += Chain[P].NX;
					NY += Chain[P].NY;
					// Two normals of unit length: the bisector is at distance width * 2 / |N0 + N1| from the line.
					const double JointLength = FMath::Sqrt(NX * NX + NY * NY);
					Factor = (JointLength < 1e-6) ? MwFoamMitreMax : FMath::Min(MwFoamMitreMax, 2.0 / JointLength);
				}
			}
			const double Length = FMath::Sqrt(NX * NX + NY * NY);
			if (Length < 1e-6)
			{
				// The two pieces run in opposite directions: no bisector, use the normal of the first one.
				NX = Chain[P - 1].NX;
				NY = Chain[P - 1].NY;
			}
			else
			{
				NX /= Length;
				NY /= Length;
			}
			for (int32 R = 0; R <= MwFoamBandRows; ++R)
			{
				Verts[P * (MwFoamBandRows + 1) + R] =
					AddVertex(PX + NX * RowOffset[R] * Factor, PY + NY * RowOffset[R] * Factor, RowBand[R]);
			}
		}
		for (int32 P = 0; P + 1 < Points; ++P)
		{
			for (int32 R = 0; R < MwFoamBandRows; ++R)
			{
				const uint32 A = Verts[P * (MwFoamBandRows + 1) + R];
				const uint32 B = Verts[(P + 1) * (MwFoamBandRows + 1) + R];
				const uint32 C = Verts[(P + 1) * (MwFoamBandRows + 1) + R + 1];
				const uint32 D = Verts[P * (MwFoamBandRows + 1) + R + 1];
				AddQuad(A, B, C, D);
			}
		}
	}

	Out.Sections.Add(MoveTemp(Section));
	return Out.Sections[0].Indices.Num() / 6; // two triangles per quad
}

static TAutoConsoleVariable<float> GMwShoreFoamOpacity(TEXT("mw.water.shore_foam"), 1.f,
    TEXT("The opacity of the shore foam of runtime step 37 W4: 1 is the foam the material makes, 0 hides every "
        "strip. Only a cell whose land crosses the water level gets a strip at all."));

static TAutoConsoleVariable<float> GMwFoamBreakup(TEXT("mw.water.foam_breakup"), -1.f,
    TEXT("Runtime step 37 W4b: the threshold of the foam pattern of M_MW_ShoreFoam. Below it the pattern gives no "
        "foam at all, so the sea shows through the band. -1 leaves the default of the material (0.55)."));

static TAutoConsoleVariable<float> GMwFoamSharp(TEXT("mw.water.foam_sharp"), -1.f,
    TEXT("Runtime step 37 W4b: BandSharp of M_MW_ShoreFoam, how sharply the foam falls off from the iso-line. "
        "-1 leaves the default of the material (1.5)."));

// The FoamOpacity a strip gets when it is built: the baked value of the material times mw.water.shore_foam.
float MwShoreFoamOpacityOfCvar()
{
	return FoamBaseOpacity * FMath::Max(0.f, GMwShoreFoamOpacity.GetValueOnGameThread());
}

void MwRegisterShoreFoamMaterial(UMaterialInstanceDynamic* Material)
{
	if (Material)
	{
		// A cell built after the first tick of the weather effects would otherwise keep the numbers baked in the
		// material: the tick only writes when a number moves, so a new instance is given the cvars the moment it
		// appears. A cvar of -1 means "leave what the material asset carries".
		Material->SetScalarParameterValue(TEXT("FoamOpacity"), MwShoreFoamOpacityOfCvar());
		const float Breakup = GMwFoamBreakup.GetValueOnGameThread();
		if (Breakup >= 0.f)
		{
			Material->SetScalarParameterValue(TEXT("FoamBreakup"), Breakup);
		}
		const float Sharp = GMwFoamSharp.GetValueOnGameThread();
		if (Sharp >= 0.f)
		{
			Material->SetScalarParameterValue(TEXT("BandSharp"), Sharp);
		}
		FoamMids.Add(Material);
	}
}

void MwApplyShoreFoamParams()
{
	const float Opacity = GMwShoreFoamOpacity.GetValueOnGameThread();
	const float Breakup = GMwFoamBreakup.GetValueOnGameThread();
	const float Sharp = GMwFoamSharp.GetValueOnGameThread();
	if (Opacity == FoamLastOpacity && Breakup == FoamLastBreakup && Sharp == FoamLastSharp)
	{
		return; // nothing moved: no material instance is dirtied
	}
	FoamLastOpacity = Opacity;
	FoamLastBreakup = Breakup;
	FoamLastSharp = Sharp;

	// Cells unload during a flight and their material instances die with them: drop the dead weak pointers here,
	// so the list of foam materials is only the foam of the cells that are still loaded.
	FoamMids.RemoveAll([](const TWeakObjectPtr<UMaterialInstanceDynamic>& Mid) { return !Mid.IsValid(); });

	const float WrittenOpacity = FoamBaseOpacity * FMath::Max(0.f, Opacity);
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Mid : FoamMids)
	{
		Mid->SetScalarParameterValue(TEXT("FoamOpacity"), WrittenOpacity);
		if (Breakup >= 0.f)
		{
			Mid->SetScalarParameterValue(TEXT("FoamBreakup"), Breakup);
		}
		if (Sharp >= 0.f)
		{
			Mid->SetScalarParameterValue(TEXT("BandSharp"), Sharp);
		}
	}
	UE_LOG(LogMw, Display, TEXT("shore foam: opacity %.2f breakup %.2f sharp %.2f on %d cell materials"),
		WrittenOpacity, Breakup, Sharp, FoamMids.Num());
}
