// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"

/* The state the world has at the end of character creation (runtime step 26 portion 1,
   docs/design/2026-10-24-runtime-step26-start-after-chargen-design.md).

   config/start_after_chargen.json is not written by hand: tools/tes3tool/chargen_end.py walks the CharGen chain of
   Morrowind.esm - the scripts CharGen*, the papers greeting of Sellus Gravius and his answer about "duties", the
   door out of his room - and writes what the chain leaves, with the source of every value (the script and its
   line, or the INFO and the line of its result script). tests/test_chargen_end.py checks the file against the ESM.

   The game seeds this into UMwWorldState at a new game, before the first frame of scripts, and puts the pawn where
   the exit door of the office puts it. */

// One stack of what the player holds when they leave the office.
struct FMwStartItem
{
	FString Id;
	int32 Count = 1;
};

// One quest of the journal the chain wrote, and how far it came.
struct FMwStartJournal
{
	FString Quest;
	int32 Index = 0;
};

// One script local of a reference of the chain, keyed the way UMwWorldState keys them: the id of the base record.
struct FMwStartLocal
{
	FString Ref;
	FString Name;
	double Value = 0.0;
};

struct FMwStartState
{
	// False when the file was not read: the game then starts the way it did before step 26.
	bool bValid = false;

	// Where the exit door of the office puts the player: the cell key ("x,y" outside, the name inside), the
	// Morrowind position and the facing the door sets, in radians.
	FString Cell;
	FVector Pos = FVector::ZeroVector;
	double FacingRad = 0.0;

	TArray<FMwStartItem> Items;
	TArray<FMwStartJournal> Journal;
	// The globals the chain leaves, keyed by the lower-cased id.
	TMap<FString, double> Globals;
	TArray<FMwStartLocal> Locals;
	TArray<FString> Topics;
	// The references the chain leaves disabled, by the lower-cased id of the base record.
	TArray<FString> Disabled;
	/* The value the global script RaceCheck writes for each race (SCPT RaceCheck). The global PCRace is not one
	   number: it stands for the race of the character of config/player.json, so the game picks it from here. */
	TMap<FString, int32> RaceValues;
};

namespace MwStartState
{
	// <repo>/config/start_after_chargen.json, the way config/player.json is found (Data/MwPlayer.cpp).
	FString DefaultConfigPath();

	/* Read one file. A missing file answers false with "not found": the game starts without the state. A file that
	   does not parse answers false and names what is wrong; the fields it read stay in `Out`. */
	bool LoadConfig(const FString& Path, FMwStartState& Out, FString& Error);

	// The state of the default file, or an invalid one when it is not there. Logs one line.
	FMwStartState LoadFromRepository(FString& Error);
}
