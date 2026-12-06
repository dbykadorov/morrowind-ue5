#pragma once

#include "CoreMinimal.h"

// Arguments of the console commands mw.sound and mw.volume.
namespace MwSoundArgs
{
	// The console splits a command line at spaces and keeps quotes, but sound ids have spaces ("Door Latched One
	// Open"): the id is all the arguments joined with one space, without double quotes, trimmed. The last argument
	// is taken as the volume when it reads "volume=<number in 0..1>" (case-insensitive); OutVolume is 1.0 without it.
	// False when no id is left or the volume is bad.
	bool Sound(const TArray<FString>& Args, FString& OutId, double& OutVolume);
	// A share of the full volume: a number in 0..1 ("0", "0.5", "1"); False for anything else.
	bool Volume(const FString& Arg, double& OutVolume);
}
