#pragma once

#include "CoreMinimal.h"
#include "Data/MwCoords.h"
#include "Misc/Parse.h"

// The route of mw.fly and what one run of it flies (runtime step 14: legs=<n> and short for a quick check).

// A waypoint of the route: a cell of the island and a height in Morrowind units.
struct FMwFlyWaypoint
{
	const TCHAR* Name;
	FIntPoint Cell;
	double HeightMw;
};

// Cell names from Morrowind.esm: Seyda Neen -2,-9; Vivec 3,-10; Ald-ruhn -2,6. Red Mountain 3,9: the highest land
// (18952) of grid x 1..3, y 6..9 (tied with 3,8, 3,9 has the higher mean). Heights from the land heights of
// runtime/cache/cells/<x>_<y>.cell.json: the pawn flies a straight line between waypoints, and on every leg it stays
// at least 1500 above the highest land point of each cell under it (throwaway script, runtime step 3 final fixes).
inline const FMwFlyWaypoint MwFlyRoute[] = {
	{TEXT("seyda_neen"), FIntPoint(-2, -9), 3800.0},
	{TEXT("vivec"), FIntPoint(3, -10), 3800.0},
	{TEXT("red_mountain"), FIntPoint(3, 9), 21900.0},
	{TEXT("ald_ruhn"), FIntPoint(-2, 6), 20500.0},
	{TEXT("seyda_neen"), FIntPoint(-2, -9), 8600.0},
};

// Legs of the whole route: one less than its waypoints.
inline constexpr int32 FMwFlyFullLegs = UE_ARRAY_COUNT(MwFlyRoute) - 1;

// Seconds of flight of the 'short' leg, at the speed of the run.
inline constexpr double FMwFlyShortSeconds = 60.0;

// Default speed of mw.fly, cm/s.
inline constexpr double FMwFlyDefaultSpeed = 1500.0;

// UE position of a waypoint.
inline FVector MwFlyWaypointUe(const FMwFlyWaypoint& Point)
{
	return MwCoords::ToUePosition(FVector((Point.Cell.X + 0.5) * MwCoords::CellSize, (Point.Cell.Y + 0.5) * MwCoords::CellSize, Point.HeightMw));
}

// What one mw.fly run flies: the first Plan.Legs legs of the route, or one 'short' leg of Plan.ShortCm cm.
struct FMwFlyPlan
{
	// Legs to fly, 1..FMwFlyFullLegs; the whole route by default.
	int32 Legs = FMwFlyFullLegs;
	// >0: one leg of this length (UE cm) from the first waypoint, along the line of the first leg, instead of the route.
	double ShortCm = 0.0;
	// "short" or "full": the mode of the run, for the summary line.
	FString Mode = TEXT("full");
};

// Args of mw.fly -> the plan. 'legs=<n>' flies only the first n legs; no legs=, a legs= that is not a number and a
// value outside 1..FMwFlyFullLegs all keep the whole route. 'short' wins over legs=: one leg of FMwFlyShortSeconds
// seconds at Speed.
inline FMwFlyPlan MwFlyPlanFor(TConstArrayView<FString> Args, double Speed)
{
	FMwFlyPlan Plan;
	int32 Legs = 0;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("legs="), Legs);
	}
	if (Legs >= 1 && Legs <= FMwFlyFullLegs)
	{
		Plan.Legs = Legs;
	}
	if (Args.Contains(TEXT("short")))
	{
		Plan.Mode = TEXT("short");
		Plan.Legs = 1;
		Plan.ShortCm = FMwFlyShortSeconds * FMath::Max(Speed, 1.0);
	}
	return Plan;
}

// The end of the 'short' leg. The first leg of the route (Seyda Neen - Vivec) is only 59681 cm, 40 s at the default
// speed, so the short leg does not stop at Vivec but goes on along the same line to a minute of flight: one straight
// leg from Seyda Neen over nine cells (grid x -2..6, y -9..-11; 4..6 at y -10..-11 is sea), enough to load and unload.
inline FVector MwFlyShortTarget(const FMwFlyPlan& Plan)
{
	const FVector Start = MwFlyWaypointUe(MwFlyRoute[0]);
	return Start + (MwFlyWaypointUe(MwFlyRoute[1]) - Start).GetSafeNormal() * Plan.ShortCm;
}
