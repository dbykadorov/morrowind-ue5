#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwCellDoc.h"

bool MwCellDocFromContent(const FMwContent& Content, FIntPoint Grid, FMwCellDoc& Out);
bool MwCellDocFromContent(const FMwContent& Content, const FString& InteriorName, FMwCellDoc& Out);

TArray<FString> MwCellDocDiff(const FMwCellDoc& A, const FMwCellDoc& B);
