#pragma once

#include "CoreMinimal.h"

class FMwBsa
{
public:
	bool Open(const FString& Path, FString& Error);
	TArray<FString> Names() const;
	bool Contains(const FString& Name) const;
	bool Read(const FString& Name, TArray<uint8>& Out) const;

private:
	FString Path_;
	TMap<FString, TPair<int64, int32>> Entries_;
};

FString MwBsaNormalize(const FString& Name);
