#include "Game/MwGameMode.h"

#include "Data/MwOneWorld.h"
#include "Engine/Engine.h"
#include "MwLog.h"
#include "World/MwCell.h"
#include "World/MwWorldSubsystem.h"

TOptional<FVector> AMwGameMode::FreeOneWorldInteriorOffset() const
{
	UMwWorldSubsystem* Loader = GetWorld() ? GetWorld()->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	TArray<FVector> Used;
	if (Loader)
	{
		for (const FString& File : OneWorldInteriorCache.Keys())
		{
			if (const AMwCell* Interior = Loader->FindInterior(File))
			{
				Used.Add(Interior->PlacementOffset);
			}
		}
	}
	for (int32 Slot = 0; Slot <= MwOneWorld::CacheSize; ++Slot)
	{
		const FVector Offset = MwOneWorld::InteriorOffset(Slot);
		bool bUsed = false;
		for (const FVector& U : Used)
		{
			if (U == Offset)
			{
				bUsed = true;
				break;
			}
		}
		if (!bUsed)
		{
			return Offset;
		}
	}
	return {};
}

void AMwGameMode::RememberOneWorldInterior(const FString& File)
{
	FString Evicted = OneWorldInteriorCache.Touch(File);
	if (!Evicted.IsEmpty())
	{
		if (UMwWorldSubsystem* Loader = GetWorld() ? GetWorld()->GetSubsystem<UMwWorldSubsystem>() : nullptr)
		{
			Loader->DiscardInterior(Evicted);
		}
	}
	UE_LOG(LogMw, Display, TEXT("one world cache: touch file=%s size=%d evicted=%s"),
		*File, OneWorldInteriorCache.Keys().Num(), Evicted.IsEmpty() ? TEXT("none") : *Evicted);
}

void AMwGameMode::TrimOneWorldInteriorCacheForPressure()
{
	UMwWorldSubsystem* Loader = GetWorld() ? GetWorld()->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	if (!Loader)
	{
		return;
	}
	if (OneWorldInteriorCache.Keys().IsEmpty())
	{
		return;
	}
	if (!Loader->IsInteriorCacheNearVramBudget())
	{
		return;
	}
	TArray<FString> Keys = OneWorldInteriorCache.Keys();
	int32 Dropped = 0;
	for (const FString& File : Keys)
	{
		if (bOneWorldInterior && File == Target.File)
		{
			continue;
		}
		Loader->DiscardInterior(File);
		OneWorldInteriorCache.Remove(File);
		++Dropped;
	}
	UE_LOG(LogMw, Display, TEXT("one world cache: pressure trim dropped=%d"), Dropped);
	if (Dropped > 0 && GEngine)
	{
		GEngine->ForceGarbageCollection(true);
	}
}
