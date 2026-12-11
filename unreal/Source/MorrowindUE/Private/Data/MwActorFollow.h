#pragma once

#include "CoreMinimal.h"

/* The in-memory follow record of one actor (runtime step 45, part 1): what the world knows about an actor that
   follows the player across cells, kept by UMwWorldState so the movement owner on the game thread can move it
   from one cell to the next.

   The identity of the record is the pair (OriginCell, RefNum) and never the current cell: an actor keeps its
   record when it travels, and CurrentCell only says where it stands now. OriginCell is the key of the cell the
   actor was first seen in - a physical file key inside, an exterior grid key ("x,y") outside - and
   DestinationCell is the cell name the script of the actor asked for, which is not necessarily a physical key.

   Positions are in Morrowind units, the yaw in Morrowind degrees, and RefScale the scale of the reference. */
struct FMwActorFollow
{
	// The cell the actor was first seen in: a physical file key inside, an exterior grid key outside.
	FString OriginCell;
	// The base id of the actor, stored lower-cased.
	FString BaseId;
	// The physical key of the cell the actor stands in now.
	FString CurrentCell;
	// The cell name the script of the actor asked for (the destination of the travel).
	FString DestinationCell;
	// The FRMR number of the reference in its origin cell; part of the identity, never zero.
	uint32 RefNum = 0;
	// Where the actor stands now and where it is going, in Morrowind units.
	FVector CurrentPosMw = FVector::ZeroVector;
	FVector DestinationPosMw = FVector::ZeroVector;
	// The scale of the reference.
	float RefScale = 1.f;
	// The facing of the actor, in Morrowind degrees.
	double CurrentYawMw = 0.;
	// Whether the actor is following the player at all (false once it has arrived or the travel stopped).
	bool bFollowing = true;
};