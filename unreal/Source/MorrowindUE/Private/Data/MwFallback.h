#pragma once

#include "CoreMinimal.h"

// Morrowind default settings (tools/tes3tool/fallback.py): lower-cased key -> value text.
using FMwFallback = TMap<FString, FString>;

namespace MwFallback
{
	// The "fallback=key,value" lines of config/fallback.cfg.
	FMwFallback ParseCfg(const FString& Text);
	// Morrowind.ini: "<section>_<key>" with spaces as underscores.
	FMwFallback ParseIni(const FString& Text);
	// Base, then Override on top.
	FMwFallback Merged(const FMwFallback& Base, const FMwFallback& Override);
	double GetFloat(const FMwFallback& Settings, const FString& Key, double Default = 0.0);
	// "r,g,b" in decimal.
	FIntVector GetColor(const FMwFallback& Settings, const FString& Key, const FIntVector& Default = FIntVector::ZeroValue);
	// CfgPath, then IniPath on top when it is not empty and the file exists. False when CfgPath cannot be read.
	bool Load(const FString& CfgPath, const FString& IniPath, FMwFallback& Out);
}
