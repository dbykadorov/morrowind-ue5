#include "Data/MwRing.h"
#include "HAL/IConsoleManager.h"
#include "World/MwGfx.h"

TArray<FIntPoint> MwRing::Wanted(FIntPoint Center, int32 Radius, const TSet<FIntPoint>& SceneCells)
{
	TArray<FIntPoint> Out;
	for (int32 Y = Center.Y - Radius; Y <= Center.Y + Radius; ++Y)
	{
		for (int32 X = Center.X - Radius; X <= Center.X + Radius; ++X)
		{
			if (SceneCells.Contains(FIntPoint(X, Y)))
			{
				Out.Add(FIntPoint(X, Y));
			}
		}
	}
	// Nearest first; ties by row, then column, so the order never depends on the set.
	Out.Sort([Center](const FIntPoint& A, const FIntPoint& B)
	{
		const int32 DA = (A - Center).SizeSquared();
		const int32 DB = (B - Center).SizeSquared();
		return DA != DB ? DA < DB : (A.Y != B.Y ? A.Y < B.Y : A.X < B.X);
	});
	return Out;
}

int32 MwRing::Radius()
{
	const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Ring.Radius"));
	const int32 FromCvar = CVar ? CVar->GetInt() : -1;
	return FromCvar >= 0 ? FromCvar : MwGfx::Current().RingRadius;
}

int32 MwRing::KeepRadius()
{
	const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Ring.KeepRadius"));
	const int32 FromCvar = CVar ? CVar->GetInt() : -1;
	return FromCvar >= 0 ? FromCvar : Radius() + 1;
}

TArray<FIntPoint> MwRing::Outside(FIntPoint Center, int32 KeepRadius, const TArray<FIntPoint>& Loaded)
{
	TArray<FIntPoint> Out;
	for (const FIntPoint& Cell : Loaded)
	{
		if (FMath::Abs(Cell.X - Center.X) > KeepRadius || FMath::Abs(Cell.Y - Center.Y) > KeepRadius)
		{
			Out.Add(Cell);
		}
	}
	return Out;
}
