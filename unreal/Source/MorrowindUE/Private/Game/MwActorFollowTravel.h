#pragma once

#include "CoreMinimal.h"

struct FMwTravelTarget;

/* Runtime step 45, part 2: the generic companion door departure. Called by UMwGameInstance::Travel for a travel
   through a door (bThroughDoor) before the map change, so the followers that stand with the player leave with
   him: every active bFollowing record whose body stands near the walking pawn commits its CurrentCell to the
   destination and its CurrentPosMw to a spawn behind the player's facing there, and its old paired body (the
   skeletal visual and its collider) is destroyed. The stable identity of the record - OriginCell, BaseId,
   RefNum - and the logical bFollowing flag stay unchanged; the destination respawn and the source suppression
   are another task. A paid travel that carries the followers (bCarryFollowers without bThroughDoor) comes
   through here too with bPaidTravel set; save loads never come through here. */
void MwMoveActorFollowsThroughDoor(UWorld* World, const FMwTravelTarget& Target, bool bPaidTravel);