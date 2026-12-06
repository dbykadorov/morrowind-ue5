#pragma once

#include "CoreMinimal.h"

struct FMwContent;

/* The shared part of mw.container (UI/MwUiWindowCommands.cpp) and of mw.ui_shot window=container
   (World/MwDevCommands.cpp): the "ref=<cellkey>:<refnum>" of the command line, and the base id of that
   reference when the command does not name one. The cell key is the one of MwLeveled::CellKey - "x,y" outside,
   the name inside - and the number the FRMR number of the reference, which is also the id a reference carries
   in a cell document (Data/MwCellDoc.h). */
bool MwUiParseContainerRef(const FString& Ref, FString& OutCellKey, uint32& OutRefNum);
bool MwUiContainerBaseId(const FMwContent& Content, const FString& CellKey, uint32 RefNum, FString& OutBaseId);
