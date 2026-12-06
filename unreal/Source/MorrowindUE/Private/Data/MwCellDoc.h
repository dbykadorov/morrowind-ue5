#pragma once

#include "CoreMinimal.h"

// LIGH record data of a reference; Flags are the MwLight bits.
struct FMwLightDesc
{
	double Radius = 0.0; // Morrowind units
	FLinearColor Color = FLinearColor::White;
	uint32 Flags = 0;
};

// Where a door leads: position and rotation (degrees) in the target cell; Cell empty = the exterior.
struct FMwDoorDesc
{
	FVector Pos = FVector::ZeroVector;
	FVector RotDeg = FVector::ZeroVector;
	FString Cell;
};

// A reference to a NPC_ record: one of the people who stand in the cell (runtime step 14). Unlike a placed
// reference it carries no model: an NPC is built from the body parts of its race and sex (Data/MwBodies.h).
struct FMwNpcRef
{
	FString Id;
	// The id of the NPC_ record the reference points to.
	FString BaseId;
	FVector Pos = FVector::ZeroVector;
	FVector RotDeg = FVector::ZeroVector;
	double Scale = 1.0;
};

// A reference to a CREA or a LEVC record: one of the creatures of the cell (runtime step 15). Like a person it
// is an actor and not geometry, so it stands in a list of its own. A reference of a LEVC list names the list,
// not a creature: Data/MwLeveled.h turns it into one, and the creature brings its own model.
struct FMwCreatureRef
{
	FString Id;
	FString BaseId;
	FVector Pos = FVector::ZeroVector;
	FVector RotDeg = FVector::ZeroVector;
	double Scale = 1.0;
};

struct FMwInteriorEnv
{
	FString Name;
	FLinearColor Ambient = FLinearColor::Black;
	FLinearColor Sunlight = FLinearColor::Black;
	FLinearColor FogColor = FLinearColor::Black;
	double FogDensity = 0.0;
	TOptional<double> WaterHeight; // Morrowind units
};

// Cell cache v3 (docs/formats/cell-cache-v3.md); positions in Morrowind units, rotations in degrees.
struct FMwRef
{
	FString Id;
	FString BaseId;
	FString RecordType;
	FString ModelPath;
	FVector Pos = FVector::ZeroVector;
	FVector RotDeg = FVector::ZeroVector;
	double Scale = 1.0;
	TOptional<FMwLightDesc> Light;
	TOptional<FMwDoorDesc> Door;
};

struct FMwCellDoc
{
	TOptional<FIntPoint> Grid; // unset in an interior
	TOptional<FMwInteriorEnv> Interior;
	FString Name;
	TArray<FMwRef> Refs;
	// The people of the cell, next to the references: the NPC_ references, in the order of the references.
	TArray<FMwNpcRef> Npcs;
	// False when the cache document has no "npcs" array at all: a cache built before runtime step 14, whose people
	// are lost. A document built from the ESM always has them.
	bool bHasNpcsField = true;
	// The creatures of the cell: the CREA and LEVC references, in the order of the references (runtime step 15).
	TArray<FMwCreatureRef> Creatures;
	// The same for the "creatures" array: a cache built before runtime step 15 has none.
	bool bHasCreaturesField = true;
	// The land itself is the terrain GLB of the cache: only its presence matters here.
	bool bHasLand = false;
};

bool MwParseCellDoc(const FString& Json, FMwCellDoc& Out, FString& Error);
