// Copyright (c) Morrowind Contributors. See LICENSE.

/* Runtime step 37 W4 / W4b: the shore foam of the remaster. World/MwShoreFoam.cpp finds the line where the 65x65
   LAND grid of a cell crosses the water level (marching squares) and writes a band of quads along it. The test runs
   the maths on a slope, on a cell with no coast, and on the two ambiguous corners of marching squares, and then
   checks the strip the mesh builder makes out of the line: the pieces of a cell are joined into chains that share
   their vertices (W4b), so the test counts the vertices of a chain with a bend and looks at the mitre of a joint. */

#include "Data/MwCoords.h"
#include "Data/MwGlb.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "World/MwShoreFoam.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwShoreFoamTest, "MorrowindUE.World.ShoreFoam", MW_TEST_FLAGS)

bool FMwShoreFoamTest::RunTest(const FString& Parameters)
{
	const int32 Grid = 65;
	// The step of the LAND grid in UE cm: 8192 / 64 Morrowind units per vertex, MwCoords::UnitsToCm per unit.
	const double Step = 128.0 * MwCoords::UnitsToCm;
	const double Level = 0.0;

	// A slope from -500 cm at grid x 0 to +500 cm at grid x 64, flat along y: one straight iso-line at x = 32.
	auto SlopeHeight = [&](int32 X, int32 Y) { return -500.0 + 1000.0 * X / double(Grid - 1); };
	TArray<double> Heights;
	Heights.SetNum(Grid * Grid);
	for (int32 Y = 0; Y < Grid; ++Y)
	{
		for (int32 X = 0; X < Grid; ++X)
		{
			Heights[Y * Grid + X] = SlopeHeight(X, Y);
		}
	}

	const TArray<FMwFoamSegment> Line = MwShoreIsoLines(Heights, Step, Level);
	// One piece per cell of the grid along y: 64 cells, one crossing each.
	TestEqual(TEXT("the slope gives one piece per cell of the line"), Line.Num(), 64);
	if (Line.Num() != 64)
	{
		return false;
	}

	const double LineX = 32.0 * Step;
	int32 bStraightCount = 0;
	int32 bOnLevelCount = 0;
	int32 bWaterSideCount = 0;
	for (const FMwFoamSegment& Segment : Line)
	{
		// Both ends of every piece sit on the iso-line: the height interpolated at that x is the water level.
		const double Height0 = -500.0 + 1000.0 * (Segment.X0 / Step) / double(Grid - 1);
		const double Height1 = -500.0 + 1000.0 * (Segment.X1 / Step) / double(Grid - 1);
		if (FMath::Abs(Height0 - Level) < 1e-6 && FMath::Abs(Height1 - Level) < 1e-6)
		{
			++bOnLevelCount;
		}
		if (FMath::Abs(Segment.X0 - LineX) < 1e-6 && FMath::Abs(Segment.X1 - LineX) < 1e-6)
		{
			++bStraightCount;
		}
		// The land rises towards +x, so the water is on the -x side of the line.
		if (Segment.WaterX < -0.999 && FMath::Abs(Segment.WaterY) < 1e-6)
		{
			++bWaterSideCount;
		}
	}
	TestEqual(TEXT("every piece lies on the straight line x = 32 steps"), bStraightCount, 64);
	TestEqual(TEXT("every end of every piece is on the water level"), bOnLevelCount, 64);
	TestEqual(TEXT("the water side of every piece is -x"), bWaterSideCount, 64);

	// The pieces cover the line without a gap: the ends along y run from 0 to -64 steps.
	double LowestY = 0.0;
	double HighestY = 0.0;
	for (const FMwFoamSegment& Segment : Line)
	{
		LowestY = FMath::Min(LowestY, FMath::Min(Segment.Y0, Segment.Y1));
		HighestY = FMath::Max(HighestY, FMath::Max(Segment.Y0, Segment.Y1));
	}
	TestTrue(TEXT("the line spans the whole cell in y"), FMath::Abs(LowestY + 64.0 * Step) < 1e-6 && FMath::Abs(HighestY) < 1e-6);

	// A cell with no coast gets nothing: everything above the level, and everything below it.
	TArray<double> Dry = Heights;
	for (double& Value : Dry)
	{
		Value += 1000.0;
	}
	TestEqual(TEXT("a cell that is all land has no shore"), MwShoreIsoLines(Dry, Step, Level).Num(), 0);
	TArray<double> Wet = Heights;
	for (double& Value : Wet)
	{
		Value -= 1000.0;
	}
	TestEqual(TEXT("a cell that is all water has no shore"), MwShoreIsoLines(Wet, Step, Level).Num(), 0);

	// The ambiguous case: two opposite corners above the level. The average of the four corners decides the split.
	// Corners of the cell in the row major order of the grid: (0,0), (1,0), (0,1), (1,1); the step here is 100 cm.
	const auto EdgeOf = [&](const FMwFoamSegment& Segment, int32 End) -> int32
	{
		const double X = End == 0 ? Segment.X0 : Segment.X1;
		const double Y = End == 0 ? Segment.Y0 : Segment.Y1;
		if (FMath::Abs(Y) < 1e-6) return 0;      // the bottom edge of the cell
		if (FMath::Abs(X - 100.0) < 1e-6) return 1; // the right edge
		if (FMath::Abs(Y + 100.0) < 1e-6) return 2; // the top edge
		return 3;                                  // the left edge
	};
	// Land at the centre: (100 - 100 + 100 - 50) / 4 = 12.5 above the level. The line cuts off the two water corners.
	TArray<double> LandCentre = {100.0, -100.0, -50.0, 100.0};
	const TArray<FMwFoamSegment> LandSplit = MwShoreIsoLines(LandCentre, 100.0, 0.0);
	TestEqual(TEXT("the ambiguous corner gives two pieces"), LandSplit.Num(), 2);
	if (LandSplit.Num() == 2)
	{
		const int32 A = FMath::Min(EdgeOf(LandSplit[0], 0), EdgeOf(LandSplit[0], 1));
		const int32 B = FMath::Max(EdgeOf(LandSplit[0], 0), EdgeOf(LandSplit[0], 1));
		const int32 C = FMath::Min(EdgeOf(LandSplit[1], 0), EdgeOf(LandSplit[1], 1));
		const int32 D = FMath::Max(EdgeOf(LandSplit[1], 0), EdgeOf(LandSplit[1], 1));
		TestTrue(TEXT("land at the centre joins the bottom edge with the right one"), (A == 0 && B == 1) || (C == 0 && D == 1));
		TestTrue(TEXT("and the top edge with the left one"), (A == 2 && B == 3) || (C == 2 && D == 3));
	}
	// Water at the centre: (100 - 100 + 100 - 150) / 4 = -12.5 below the level. The line cuts off the two land corners.
	TArray<double> WaterCentre = {100.0, -100.0, -150.0, 100.0};
	const TArray<FMwFoamSegment> WaterSplit = MwShoreIsoLines(WaterCentre, 100.0, 0.0);
	TestEqual(TEXT("the other split also gives two pieces"), WaterSplit.Num(), 2);
	if (WaterSplit.Num() == 2)
	{
		const int32 A = FMath::Min(EdgeOf(WaterSplit[0], 0), EdgeOf(WaterSplit[0], 1));
		const int32 B = FMath::Max(EdgeOf(WaterSplit[0], 0), EdgeOf(WaterSplit[0], 1));
		const int32 C = FMath::Min(EdgeOf(WaterSplit[1], 0), EdgeOf(WaterSplit[1], 1));
		const int32 D = FMath::Max(EdgeOf(WaterSplit[1], 0), EdgeOf(WaterSplit[1], 1));
		TestTrue(TEXT("water at the centre joins the bottom edge with the left one"), (A == 0 && B == 3) || (C == 0 && D == 3));
		TestTrue(TEXT("and the right edge with the top one"), (A == 1 && B == 2) || (C == 1 && D == 2));
	}

	/* The strip of the slope: the 64 pieces of the line touch end to end, so they are one chain of 64 pieces and 65
	   points. The band has MwFoamBandRows + 1 = 4 rows of vertices at every point of the chain, hence
	   vertices = (pieces + 1) * (MwFoamBandRows + 1) and quads = pieces * MwFoamBandRows. */
	FMwGlbMesh Mesh;
	const int32 Quads = MwBuildShoreFoamMesh(Line, Level, 0.0, 0.0, Mesh);
	TestEqual(TEXT("three quads across the band for every piece of the line"), Quads, MwFoamBandRows * Line.Num());
	TestEqual(TEXT("one section of foam"), Mesh.Sections.Num(), 1);
	TestEqual(TEXT("the chain shares its joints: (pieces + 1) points times 4 rows"),
		Mesh.Sections[0].Positions.Num(), (Line.Num() + 1) * (MwFoamBandRows + 1));
	TestEqual(TEXT("two triangles per quad"), Mesh.Sections[0].Indices.Num(), 6 * Quads);

	int32 bUpCount = 0;
	int32 bLiftCount = 0;
	for (int32 V = 0; V < Mesh.Sections[0].Positions.Num(); ++V)
	{
		if (Mesh.Sections[0].Normals[V].Z > 0.9f)
		{
			++bUpCount;
		}
		if (FMath::Abs(double(Mesh.Sections[0].Positions[V].Z) - (Level + MwFoamLiftCm)) < 1e-3)
		{
			++bLiftCount;
		}
	}
	TestEqual(TEXT("every vertex of the strip faces up"), bUpCount, Mesh.Sections[0].Positions.Num());
	TestEqual(TEXT("every vertex stands MwFoamLiftCm over the water"), bLiftCount, Mesh.Sections[0].Positions.Num());

	/* The band profile of the straight chain: every vertex sits on one of the four rows of the band. The water side
	   of the slope is -x, so the rows are at LineX - 220 (colour 0), LineX - 40 (colour 1), LineX (colour
	   MwFoamLineBand) and LineX + 60 (colour 0). */
	int32 bProfileCount = 0;
	for (int32 V = 0; V < Mesh.Sections[0].Positions.Num(); ++V)
	{
		const double OffsetX = double(Mesh.Sections[0].Positions[V].X) - LineX;
		const double Band = double(Mesh.Sections[0].Colors[V].X);
		const bool bWaterEdge = FMath::Abs(OffsetX + MwFoamWaterWidthCm) < 1e-3 && FMath::Abs(Band) < 1e-6;
		const bool bPeak = FMath::Abs(OffsetX + MwFoamPeakCm) < 1e-3 && FMath::Abs(Band - 1.0) < 1e-6;
		const bool bOnLine = FMath::Abs(OffsetX) < 1e-3 && FMath::Abs(Band - MwFoamLineBand) < 1e-6;
		const bool bLandEdge = FMath::Abs(OffsetX - MwFoamLandWidthCm) < 1e-3 && FMath::Abs(Band) < 1e-6;
		if (bWaterEdge || bPeak || bOnLine || bLandEdge)
		{
			++bProfileCount;
		}
	}
	TestEqual(TEXT("every vertex of the band is on one of its four rows with its profile value"),
		bProfileCount, Mesh.Sections[0].Positions.Num());

	/* W4b, the chain with a bend: three pieces joined end to end, one turn. Four points of the chain, four rows each
	   -> 16 vertices instead of the 24 the per-segment path would write, 9 quads, 18 triangles. At the joint the
	   offset direction is the bisector of the two water-side normals, and its length is the mitre 2 / |N0 + N1| =
	   sqrt(2) here, so the water edge of the joint is 220 * sqrt(2) cm from the corner along (-0.7071, -0.7071). */
	TArray<FMwFoamSegment> Bend;
	Bend.Add({0.0, 0.0, 100.0, 0.0, 0.0, -1.0});
	Bend.Add({100.0, 0.0, 100.0, 100.0, -1.0, 0.0});
	Bend.Add({100.0, 100.0, 200.0, 100.0, 0.0, -1.0});
	FMwGlbMesh BendMesh;
	const int32 BendQuads = MwBuildShoreFoamMesh(Bend, 0.0, 0.0, 0.0, BendMesh);
	TestEqual(TEXT("a chain of three pieces gives three quads across the band per piece"), BendQuads, 9);
	TestEqual(TEXT("the joint of the chain is one vertex, not two: 4 points times 4 rows"),
		BendMesh.Sections[0].Positions.Num(), 16);
	TestEqual(TEXT("nine quads of the bent chain: 18 triangles, 54 indices"), BendMesh.Sections[0].Indices.Num(), 54);
	int32 bJointCount = 0;
	const double Mitre = MwFoamWaterWidthCm * 1.4142135623730951;
	for (const FVector3f& Position : BendMesh.Sections[0].Positions)
	{
		if (FMath::Abs(double(Position.X) - (100.0 - Mitre * 0.7071067811865476)) < 1e-3 &&
			FMath::Abs(double(Position.Y) - (0.0 - Mitre * 0.7071067811865476)) < 1e-3)
		{
			++bJointCount;
		}
	}
	TestEqual(TEXT("the joint of the chain has one vertex on the bisector of its two normals"), bJointCount, 1);
	int32 bBendProfileCount = 0;
	for (int32 V = 0; V < BendMesh.Sections[0].Positions.Num(); ++V)
	{
		const double Band = double(BendMesh.Sections[0].Colors[V].X);
		if (FMath::Abs(Band) < 1e-6 || FMath::Abs(Band - 1.0) < 1e-6 || FMath::Abs(Band - MwFoamLineBand) < 1e-6)
		{
			++bBendProfileCount;
		}
	}
	TestEqual(TEXT("every vertex of the bent chain carries one of the four profile values"),
		bBendProfileCount, BendMesh.Sections[0].Positions.Num());

	/* The mitre of a joint is clamped to MwFoamMitreMax: two pieces whose normals are 150 degrees apart would need a
	   factor of 3.86, so the water edge of the joint stands 220 * 2 cm from the corner, not 850 cm. */
	TArray<FMwFoamSegment> Hairpin;
	Hairpin.Add({0.0, 0.0, 0.0, -100.0, 1.0, 0.0});
	Hairpin.Add({0.0, -100.0, 100.0, -100.0, -0.8660254037844386, 0.5});
	FMwGlbMesh HairpinMesh;
	MwBuildShoreFoamMesh(Hairpin, 0.0, 0.0, 0.0, HairpinMesh);
	int32 bClampedCount = 0;
	for (const FVector3f& Position : HairpinMesh.Sections[0].Positions)
	{
		const double DX = double(Position.X) - 0.0;
		const double DY = double(Position.Y) + 100.0;
		if (FMath::Abs(FMath::Sqrt(DX * DX + DY * DY) - MwFoamWaterWidthCm * MwFoamMitreMax) < 1e-3)
		{
			++bClampedCount;
		}
	}
	TestEqual(TEXT("a hairpin joint is clamped to MwFoamMitreMax times the width"), bClampedCount, 1);

	// The triangles of every quad are wound the way the terrain is wound: an upward face has a negative Z cross
	// product, so the strip is seen from above and not culled.
	int32 bWindingCount = 0;
	for (int32 F = 0; F + 2 < Mesh.Sections[0].Indices.Num(); F += 3)
	{
		const FVector3f& P0 = Mesh.Sections[0].Positions[Mesh.Sections[0].Indices[F]];
		const FVector3f& P1 = Mesh.Sections[0].Positions[Mesh.Sections[0].Indices[F + 1]];
		const FVector3f& P2 = Mesh.Sections[0].Positions[Mesh.Sections[0].Indices[F + 2]];
		const double CrossZ = double(P1.X - P0.X) * double(P2.Y - P0.Y) - double(P1.Y - P0.Y) * double(P2.X - P0.X);
		if (CrossZ < 0.0)
		{
			++bWindingCount;
		}
	}
	TestEqual(TEXT("every triangle of the strip faces up"), bWindingCount, Mesh.Sections[0].Indices.Num() / 3);

	return true;
}
