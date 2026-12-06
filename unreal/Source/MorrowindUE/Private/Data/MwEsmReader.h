#pragma once

#include "CoreMinimal.h"
#include "Misc/FileHelper.h"

struct FMwEsmRecord
{
	FString Type;
	uint32 Flags = 0;
	TArray<uint8> Data;
	int64 Offset = 0;
};

struct FMwEsmSub
{
	FString Type;
	int32 Offset = 0;
	int32 Size = 0;
};

bool MwForEachEsmRecord(const FString& Path, TFunctionRef<bool(const FMwEsmRecord&)> Visit, FString& Error);

TArray<FMwEsmSub> MwEsmSubrecords(const TArray<uint8>& Data);

FString MwEsmString(const TArray<uint8>& Data, const FMwEsmSub& Sub);
