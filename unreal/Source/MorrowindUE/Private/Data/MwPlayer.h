#pragma once

#include "CoreMinimal.h"

// The character of the player (runtime step 23, spec 3 row 2): a fixed character that config/player.json
// describes until character creation arrives with roadmap stage 7. tools/tes3tool/dialogue.py
// first_scene_player is the same character - a male Dark Elf of level 1 with no faction and no
// journal - and tests/runtime_fixtures.py writes the fixture rows of that character, which
// Tests/MwDialogueSessionTest.cpp compares with the C++ session. Runtime step 41: the default character is
// now a Battlemage with the Fay birthsign.
//
// The names of the fields follow what the filter of OpenMW 0.48 asks about (Data/MwDialogue.h): the race and the
// class are the ids of the race and class records, the sex is the FLAG bit of an NPC_ record, and a faction is an
// id with the rank of the player in it (ESM::Faction, loadfac.cpp).

// One faction of the player and the rank in it (NPC::getFactionRank: no faction, no rank).
struct FMwPlayerFaction
{
	FString Id;
	int32 Rank = 0;
};

struct FMwPlayer
{
	FString Name;
	// The id of the race record, "Dark Elf" for the first scene.
	FString Race;
	bool bFemale = false;
	// The id of the class record; empty for a character that has none.
	FString Class;
	// The id of the birthsign record (Data/MwStats.h, runtime step 41); empty for a character that has none.
	FString Birthsign;
	int32 Level = 1;
	TArray<FMwPlayerFaction> Factions;

	// The fixed character of the first scene, and the character the game uses when config/player.json is
	// missing: the male Dark Elf of dialogue.first_scene_player, a Battlemage with the Fay birthsign (step 41).
	static FMwPlayer Default();

	// The rank of the player in that faction, -1 when it is in none.
	int32 RankIn(const FString& FactionId) const;
	// The id of the first faction, empty when the player belongs to none (%Faction of fixDefines).
	FString FirstFaction() const;
};

namespace MwPlayer
{
	// <repo>/config/player.json, the way the other settings files of the repository are found (the game passes
	// it to LoadConfig; a missing file is not an error).
	FString DefaultConfigPath();

	/* Read the character of one file. A missing file is not an error: `Out` becomes FMwPlayer::Default() and
	   `OutUsedDefault` - when given - is set to true. A file that does not parse or does not hold the expected
	   fields answers false and names what was wrong in `Error`; the fields it does hold are still taken, so a
	   half-written file changes what it can.

	   The shape of the file (config/player.example.json):

	     { "name": "Terun Marbrus", "race": "Dark Elf", "sex": "male", "class": "Battlemage",
	       "birthsign": "Fay", "level": 1, "factions": [] }

	   "factions" is a list of ids or of {"id": ..., "rank": ...} objects; "sex" is "male" or "female", and a
	   missing field keeps the default of that field. */
	bool LoadConfig(const FString& Path, FMwPlayer& Out, FString& Error, bool* OutUsedDefault = nullptr);

	// The character of the default file, or the default character when it is not there. Logs one line.
	FMwPlayer LoadFromRepository(FString& Error);
}
