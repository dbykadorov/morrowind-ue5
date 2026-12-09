#pragma once

#include "CoreMinimal.h"

// One transition through a door, by phase (ms). Phases a path does not have stay 0.
struct FMwDoorTiming
{
	FString From;
	FString To;
	bool bOneWorld = false; // the transition did not change the map
	bool bCached = false;   // the interior was already built
	double OpenLevelMs = 0.0;
	double BuildMs = 0.0;
	double WaitMs = 0.0;
	double HoldMs = 0.0;
	double TotalMs = 0.0;
};

namespace MwOneWorld
{
	constexpr int32 CacheSize = 3;
	// True when the command line has the switch -MWOneWorld (FParse::Param(CommandLine, TEXT("MWOneWorld"))).
	bool SwitchOn(const TCHAR* CommandLine);
	// Where an interior is placed in the one world: far below the island, UE centimetres.
	FVector InteriorOffset(int32 Slot = 0);
	// One log line of a transition (format below).
	FString TimingLine(const FMwDoorTiming& T);
	// One line per group of runs with the same (bOneWorld, bCached), groups ordered by bOneWorld then bCached
	// (false first): "door timing summary one_world=<0|1> cached=<0|1> runs=<n> avg=<x> max=<y>", avg and max of
	// TotalMs with one digit after the point. Empty input - empty array.
	TArray<FString> Summary(const TArray<FMwDoorTiming>& Runs);
}

// The interiors kept built, most recently used first.
class FMwInteriorCache
{
public:
	// Moves the key to the front (adds it if new) and answers the key that falls out when more than
	// MwOneWorld::CacheSize are kept, or an empty string. Keys compare case-insensitively.
	FString Touch(const FString& CellKey);
	bool Contains(const FString& CellKey) const;
	void Remove(const FString& CellKey);
	const TArray<FString>& Keys() const { return Order; }

private:
	TArray<FString> Order;
};
