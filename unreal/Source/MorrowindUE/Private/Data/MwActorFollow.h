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
	/* Transient local-escort obstacle bypass state, never part of the manual save format: the committed world
	   XY heading of a successful wide bypass step, the distance left of it in centimetres, the side of the
	   bypass (-1 or +1, the sign of the yaw offset from the player direction; an exact reverse commits -1),
	   and the number of consecutive ticks whose every step attempt failed. Zero remaining means no committed
	   bypass. */
	FVector AvoidanceDirection = FVector::ZeroVector;
	float AvoidanceRemainingCm = 0.f;
	int8 AvoidanceSide = 0;
	int32 AvoidanceFailedTicks = 0;
	// Whether the side has already been flipped once during this episode (transient, never saved).
	bool bAvoidanceSideFlipped = false;
	/* Transient destination-side placement state for a follower a door travel actually carried, never part of
	   the manual save format: the pending flag says the body at the destination still has to be validated (or
	   moved) once the destination collision is usable, and the anchor is the player's landing pose at the
	   destination in Morrowind units - the centre the lateral and forward candidates are tried around. Both
	   are set by MwMoveActorFollowsThroughDoor for the records it carries; the behind point of the commit
	   (CurrentPosMw) stays the preferred candidate. The destination-side placement of
	   UMwWorldSubsystem::TickActorFollows clears the flag only once an accepted pose is applied. */
	bool bPendingTravelPlacement = false;
	FVector TravelAnchorMw = FVector::ZeroVector;
	/* Transient bounded player-trail fallback state for a blocked exterior escort, never part of the manual
	   save format: the seconds the net-closing window has run, the XY distance the window started at in
	   centimetres (< 0 means no window is running), whether the fallback is armed for this follower, and the
	   monotonic consumption cursor into the subsystem's player-trail ring (an absolute write index; it never
	   decreases, so the body walks the trail forward and never shortcuts back over ground it has passed). */
	float TrailWatchSeconds = 0.f;
	float TrailWatchStartDistCm = -1.f;
	bool bTrailFallback = false;
	uint32 TrailCursor = 0;
	/* Whether the actor follows the player indefinitely, without a destination cell: the record has no travel
	   target, so an active record may carry an empty DestinationCell and a zero DestinationPosMw. Saved as
	   "indefinite" in the manual save; an older save without the key reads as false. */
	bool bIndefinite = false;
};