#include "Data/MwOneWorld.h"

#include "Misc/Parse.h"

namespace MwOneWorld
{
	bool SwitchOn(const TCHAR* CommandLine)
	{
		return FParse::Param(CommandLine, TEXT("MWOneWorld"));
	}

	FVector InteriorOffset(int32 Slot)
	{
		return FVector(double(Slot) * 1000000.0, 0.0, -1000000.0);
	}

	FString TimingLine(const FMwDoorTiming& T)
	{
		return FString::Printf(
			TEXT("door timing from=%s to=%s one_world=%d cached=%d open_level=%.1f build=%.1f wait=%.1f hold=%.1f total=%.1f"),
			*T.From, *T.To, T.bOneWorld ? 1 : 0, T.bCached ? 1 : 0,
			T.OpenLevelMs, T.BuildMs, T.WaitMs, T.HoldMs, T.TotalMs);
	}

	TArray<FString> Summary(const TArray<FMwDoorTiming>& Runs)
	{
		TArray<FString> Lines;
		for (bool bOneWorld : { false, true })
		{
			for (bool bCached : { false, true })
			{
				int32 Runs_ = 0;
				double Sum = 0.0;
				double Max = -1.0;
				for (const FMwDoorTiming& Run : Runs)
				{
					if (Run.bOneWorld == bOneWorld && Run.bCached == bCached)
					{
						Runs_++;
						Sum += Run.TotalMs;
						Max = FMath::Max(Max, Run.TotalMs);
					}
				}
				if (Runs_ == 0)
				{
					continue;
				}
				double Avg = Sum / static_cast<double>(Runs_);
				Lines.Add(FString::Printf(
					TEXT("door timing summary one_world=%d cached=%d runs=%d avg=%.1f max=%.1f"),
					bOneWorld ? 1 : 0, bCached ? 1 : 0, Runs_, Avg, Max));
			}
		}
		return Lines;
	}
}

FString FMwInteriorCache::Touch(const FString& CellKey)
{
	FString Key = CellKey;
	int32 Existing = INDEX_NONE;
	for (int32 I = 0; I < Order.Num(); ++I)
	{
		if (Order[I].Equals(Key, ESearchCase::IgnoreCase))
		{
			Existing = I;
			break;
		}
	}

	FString Evicted;
	if (Existing == INDEX_NONE)
	{
		if (Order.Num() >= MwOneWorld::CacheSize)
		{
			Evicted = Order.Last();
			Order.RemoveAt(Order.Num() - 1);
		}
	}
	else
	{
		Order.RemoveAt(Existing);
	}
	Order.Insert(Key, 0);
	return Evicted;
}

bool FMwInteriorCache::Contains(const FString& CellKey) const
{
	for (const FString& Key : Order)
	{
		if (Key.Equals(CellKey, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

void FMwInteriorCache::Remove(const FString& CellKey)
{
	for (int32 I = 0; I < Order.Num(); ++I)
	{
		if (Order[I].Equals(CellKey, ESearchCase::IgnoreCase))
		{
			Order.RemoveAt(I);
			return;
		}
	}
}
