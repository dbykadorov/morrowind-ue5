#pragma once

#include "Components/BoxComponent.h"
#include "MwActorColliderComponent.generated.h"

/* The box a person or a creature of a cell stands in (runtime step 15: AMwCell::AddActorCollider). It blocks the
   sweeps of the pawn, and since runtime step 22 it answers a look ray too, so that the HUD can say who the player
   is looking at: the fields below say which reference the actor is (Data/MwTooltip.h builds its label the same way
   it builds the label of an item). */
UCLASS()
class UMwActorColliderComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
	// The reference of the actor: the key of its cell ("x,y" outside, its name inside) and its number.
	FString CellKey;
	FString Id;
	uint32 RefNum = 0;
	// The NPC_ or CREA record it points to (lower-cased), and the list a leveled reference named.
	FString BaseId;
	FString ListId;
	bool bCreature = false;
	// The skinned component the box stands for (AMwCell::AddActorCollider passes it once): the low-level step of
	// movement moves the box and this component by the same FVector, so that the mesh walks with the box.
	TWeakObjectPtr<USkeletalMeshComponent> Visual;

	// "npc 128968 of -2,-9 (buck)": what mw.look logs.
	FString Describe() const;

	/* The low-level step of movement (no AI tick yet): move the box and its Visual by HorizontalDelta on the ground.
	   A wall sweep with ECC_Visibility (the box shrunk by 4 cm on every axis, ignoring this component) rejects the
	   step when the corridor is blocked; the step is then retried raised, so that a low kerb is stepped on rather
	   than refused, and the full delta is used only when the swept corridor and the final pose are clear. A ground
	   line trace at the destination (bottom of the box +30 cm to -45 cm, ignoring this component) must find a
	   walkable surface (normal Z >= 0.65) within 25 cm of the box bottom. On success the box and Visual are
	   translated by the same FVector (no rotation); on any rejection nothing moves and false is returned.
	   Single-floor only: no multi-floor support and no path grid. The optional WaterSurfaceZ is used only to allow a
   swim exit: when the bottom of the box is below the water surface minus 20 cm and the walkable ground at the
   destination is at or above the water surface minus 10 cm, an ascent of up to 120 cm is allowed instead of the
   25 cm limit (the direct shape sweep must still be clear); otherwise the 25 cm limit applies unchanged. */
	bool TryStepOnGround(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ = {},
		bool bAllowDryFollowerDrop = false);

	/* The step of an escort follower (caller wiring is separate): first TryStepOnGround with the optional
   WaterSurfaceZ; if that fails and water exists, the actor must be a real movable, query-answering body with a
   Visual, the horizontal movement must be finite and nonzero, and the bottom of the box must be between the water
   surface minus 155 cm and plus 45 cm. Then a surface motion is tried: the box keeps its unchanged extent and is
   swept (ECC_Visibility, ignoring only this component — walls and ground block, the owning cell is not ignored)
   from the current pose to the same horizontal destination with the feet at the water surface minus 65 cm, and the
   step is taken only when the vertical part is at most 16 cm and the sweep is clear; on success the box and Visual
   are translated by the identical FVector. Flying (non-movable) bodies never move.
   The optional bPreferDryRoute is the dry-route preference: while it is set and the bottom of the box is still
   at or above the water surface, a step whose destination ground lies beneath the water surface is rejected
   before any movement, and the surface motion below is never taken, so a dry follower does not shortcut
   through nearby water while the player walks dry ground. A body already in the water (bottom below the
   surface) is unaffected, so the recovery of existing swimmers and ordinary swimming stay unchanged.
   The optional SwimTargetBottomZ is the depth target of the surface motion: it is used only when the
   body is already submerged (bottom at or below the surface minus 65 cm) and the target is finite,
   and the aimed feet depth is clamped explicitly to 65..320 cm below the surface; when it is absent
   the ordinary 65 cm depth applies, so a body within the deeper band still recovers upward. When both
   the combined XY+Z step and the horizontal fallback are blocked, a pure downward displacement of at
   most one 16 cm step is taken only when a depth target exists, the body is at least 65 cm below the
   surface, the vertical part is negative, and the vertical sweep itself is clear. */
	bool TryStepForFollower(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ,
		bool bPreferDryRoute = false, TOptional<double> SwimTargetBottomZ = {});
};
