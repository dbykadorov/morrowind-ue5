/* MwDds.h */
#pragma once

#include "CoreMinimal.h"

enum class EMwDdsFormat : uint8
{
	BC1,
	BC2,
	BC3,
	BGRA8,
	RGBA8,
	BGR8,
	Unsupported
};

struct FMwDdsMip
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Data;
};

struct FMwDds
{
	EMwDdsFormat Format = EMwDdsFormat::Unsupported;
	TArray<FMwDdsMip> Mips;
};

bool MwParseDds(TConstArrayView<uint8> Bytes, FMwDds& Out, FString& Error);
bool MwDecodeDdsMip(const FMwDds& Dds, int32 Mip, TArray<uint8>& OutBgra, FString& Error);
