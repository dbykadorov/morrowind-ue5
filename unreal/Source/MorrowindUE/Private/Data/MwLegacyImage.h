#pragma once

#include "CoreMinimal.h"
#include "Data/MwImage.h"

bool MwDecodeTga(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error);
bool MwDecodeBmp(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error);
