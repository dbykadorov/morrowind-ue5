#include "Game/MwActorFollowTravel.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Misc/Parse.h"
#include "Data/MwActorFollow.h"
#include "Data/MwCoords.h"
#include "Data/MwLeveled.h"
#include "Data/MwScene.h"
#include "Data/MwStats.h"
#include "Game/MwGameInstance.h"
#include "Game/MwWalkPawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "MwLog.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwCell.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"

namespace
{
	/* The gates of the departure, in centimetres of the world (the same measure as the follow movement of
	   UMwWorldSubsystem::TickActorFollows): the follower must stand within this XY and Z distance of the
	   walking pawn to leave through the door with the player. */
	constexpr float FollowDoorMaxXYCm = 650.0f;
	constexpr float FollowDoorMaxZCm = 155.0f;
	// The spawn stands this far behind the player's facing at the destination, cm (the 180-220 window).
	constexpr float FollowDoorSpawnBehindCm = 200.0f;
}

void MwMoveActorFollowsThroughDoor(UWorld* World, const FMwTravelTarget& Target, bool bPaidTravel)
{
	// The same opt-in flag as the follow movement and the combat pursuit gates this slice.
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	/* Temporary gated diagnostics for the MSI follow investigation: only with -MWFollowTrace, one line per
	   actor per departure (this function runs once per door travel, never per tick). No gameplay effect. */
	static const bool bFollowTrace = FParse::Param(FCommandLine::Get(), TEXT("MWFollowTrace"));
	if (!bCombatPilot || World == nullptr || !Target.PosMw.IsSet())
	{
		return;
	}
	// The physical key of the destination: the interior file inside, the "x,y" grid key outside.
	FString TargetKey;
	if (Target.Kind == EMwCellKind::Interior)
	{
		TargetKey = Target.File;
	}
	else if (Target.Kind == EMwCellKind::Exterior)
	{
		TargetKey = MwLeveled::CellKey(Target.Grid);
	}
	if (TargetKey.IsEmpty())
	{
		return;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
	const FMwContent* Content = Instance ? Instance->Content.Get() : nullptr;
	UMwWorldState* State = UMwWorldState::Get(World);
	UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	const APlayerController* PlayerController = World->GetFirstPlayerController();
	APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	/* The actual walking pawn: the fly camera does not open doors for its followers, and without the content,
	   the world state or the loader there is nothing to read the records, the stats or the cells with. */
	if (Content == nullptr || State == nullptr || Loader == nullptr || !Cast<AMwWalkPawn>(Pawn))
	{
		return;
	}
	const FVector PawnPos = Pawn->GetActorLocation();
	/* The facing the player takes at the destination: the door's rotation through MwCoords::PlayerYaw, the
	   same turn the game mode places the pawn with. The spawn stands behind it, in Morrowind units: the
	   destination position in world units, the offset back along the facing, and the result back to MW. The
	   Z stays where the destination put it - the spawn of the new cell grounds the actor. */
	const double PlayerYawDeg = MwCoords::PlayerYaw(Target.RotDeg.IsSet() ? Target.RotDeg->Z : 0.0);
	const FVector BehindUe = -FRotator(0.0, PlayerYawDeg, 0.0).Vector() * FollowDoorSpawnBehindCm;
	const FVector SpawnMw = MwCoords::ToMwPosition(MwCoords::ToUePosition(Target.PosMw.GetValue()) + BehindUe);

	for (FMwActorFollow& Follow : State->MutableActorFollowRecords())
	{
		if (!Follow.bFollowing)
		{
			continue;
		}
		/* The cell the record stands in by its physical key: an interior by its file first, else an exterior
		   by its "x,y" grid key - the same reading as the follow movement of UMwWorldSubsystem. */
		AMwCell* Cell = Loader->FindInterior(Follow.CurrentCell);
		/* Whether the record stands in the exterior: the interior lookup missed and the "x,y" grid key
		   resolves the cell. Captured before the missing/hidden branch below, so the paid waterline gate
		   only ever relaxes exterior departures. */
		bool bExteriorCell = Cell == nullptr;
		if (Cell == nullptr)
		{
			FString X, Y;
			if (!Follow.CurrentCell.Split(TEXT(","), &X, &Y))
			{
				continue;
			}
			int32 GX = 0, GY = 0;
			if (!LexTryParseString(GX, *X) || !LexTryParseString(GY, *Y))
			{
				continue;
			}
			Cell = Loader->FindCell(FIntPoint(GX, GY));
		}
		if (Cell == nullptr || Cell->IsHidden())
		{
			if (bFollowTrace)
			{
				UE_LOG(LogMw, Display, TEXT("follow travel trace: %s (%s, ref %u) rejected - source cell %s %s"),
					*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum,
					Cell == nullptr ? TEXT("missing") : TEXT("hidden"), *TargetKey);
			}
			continue;
		}
		/* The exact actor of the record: the reference number and the base id together, never the base id
		   alone - a cell holds several references of one record. */
		UMwActorColliderComponent* Actor = nullptr;
		TArray<UMwActorColliderComponent*> Actors;
		Cell->GetComponents<UMwActorColliderComponent>(Actors);
		for (UMwActorColliderComponent* Candidate : Actors)
		{
			if (Candidate != nullptr && Candidate->RefNum == Follow.RefNum
				&& Candidate->BaseId.Equals(Follow.BaseId, ESearchCase::IgnoreCase))
			{
				Actor = Candidate;
				break;
			}
		}
		if (Actor == nullptr)
		{
			if (bFollowTrace)
			{
				UE_LOG(LogMw, Display, TEXT("follow travel trace: %s (%s, ref %u) rejected - exact actor not found in cell"),
					*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum);
			}
			continue;
		}
		// Near the player: the gates above, measured on the poses in world units.
		const USkeletalMeshComponent* Visual = Actor->Visual.Get();
		const FVector ActorPos = Visual ? Visual->GetComponentLocation() : Actor->GetComponentLocation();
		/* The waterline case of a paid exterior departure: the follower stands below sea level (Z 0) while the
		   pawn stands above it - a swimmer at the dock, deep in the water. The raw centre-to-centre Z then
		   overstates the height difference (the collider box sinks under the water), so the gate compares the
		   actual vertical gap between the two collision bodies instead: the actor's collider box against the
		   pawn's capsule (or root primitive) box. Both bounds must be valid; otherwise the raw Z gate stays
		   as the fallback. Every other case - interior, door travel, unpaid travel, dry land - keeps the raw
		   Z gate unchanged. The XY gate stays in all cases. */
		float GapZCm = FMath::Abs(ActorPos.Z - PawnPos.Z);
		bool bBodyGapMeasured = false;
		if (bPaidTravel && bExteriorCell && ActorPos.Z < 0.0 && PawnPos.Z > 0.0)
		{
			const FBox ActorBox = Actor->Bounds.GetBox();
			FBox PawnBox = FBox(ForceInit);
			if (const AMwWalkPawn* WalkPawn = Cast<AMwWalkPawn>(Pawn))
			{
				if (const UCapsuleComponent* Capsule = WalkPawn->GetCapsuleComponent())
				{
					PawnBox = Capsule->Bounds.GetBox();
				}
			}
			if (!PawnBox.IsValid)
			{
				if (const UPrimitiveComponent* Root = Pawn->FindComponentByClass<UPrimitiveComponent>())
				{
					PawnBox = Root->Bounds.GetBox();
				}
			}
			if (ActorBox.IsValid && PawnBox.IsValid)
			{
				// The vertical gap between the two boxes: 0 while they overlap, the air between them otherwise.
				GapZCm = FMath::Max(0.0f, FMath::Max(ActorBox.Min.Z - PawnBox.Max.Z, PawnBox.Min.Z - ActorBox.Max.Z));
				bBodyGapMeasured = true;
			}
		}
		if (FVector::Dist2D(ActorPos, PawnPos) > FollowDoorMaxXYCm || GapZCm > FollowDoorMaxZCm)
		{
			if (bFollowTrace)
			{
				const FVector SavedUe = MwCoords::ToUePosition(Follow.CurrentPosMw);
				UE_LOG(LogMw, Display,
					TEXT("follow travel trace: %s (%s, ref %u) rejected - over the door gates: live %s at %s, pawn at %s, saved pose %s (MW %s), dXY %.1f dZ %.1f%s (gates %.0f/%.0f)"),
					*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum,
					Visual ? TEXT("visual") : TEXT("collider"), *ActorPos.ToCompactString(), *PawnPos.ToCompactString(),
					*SavedUe.ToCompactString(), *Follow.CurrentPosMw.ToCompactString(),
					FVector::Dist2D(ActorPos, PawnPos), GapZCm,
					bBodyGapMeasured ? TEXT(" (body gap)") : TEXT(""),
					FollowDoorMaxXYCm, FollowDoorMaxZCm);
			}
			continue;
		}
		/* Alive: the per-ref stats under the stable origin identity of the record (the origin cell and the
		   reference number), the way the combat and follow slices read them. */
		FMwActorStats Stats;
		if (!State->ActorCombatStats(*Content, Follow.OriginCell, Follow.RefNum, Follow.BaseId, Stats)
			|| Stats.Health.Current <= 0.f)
		{
			if (bFollowTrace)
			{
				UE_LOG(LogMw, Display, TEXT("follow travel trace: %s (%s, ref %u) rejected - stats %s"),
					*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum,
					Stats.Health.Current > 0.f ? TEXT("unavailable") : TEXT("unavailable or dead"));
			}
			continue;
		}
		// A follower already in the destination cell stays where it stands: nothing to commit.
		if (Follow.CurrentCell.Equals(TargetKey, ESearchCase::IgnoreCase))
		{
			if (bFollowTrace)
			{
				UE_LOG(LogMw, Display, TEXT("follow travel trace: %s (%s, ref %u) rejected - already in destination %s"),
					*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum, *TargetKey);
			}
			continue;
		}
		/* Commit the travel: the record keeps its origin identity (OriginCell, BaseId, RefNum) and its
		   logical bFollowing flag; only where it stands now changes - the physical key of the destination
		   and the spawn behind the player's facing there. */
		if (bFollowTrace)
		{
			UE_LOG(LogMw, Display,
				TEXT("follow travel trace: %s (%s, ref %u) leaves - live %s at %s, pawn at %s, dXY %.1f dZ %.1f%s (gates %.0f/%.0f)"),
				*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum,
				Visual ? TEXT("visual") : TEXT("collider"), *ActorPos.ToCompactString(), *PawnPos.ToCompactString(),
				FVector::Dist2D(ActorPos, PawnPos), GapZCm,
				bBodyGapMeasured ? TEXT(" (body gap)") : TEXT(""),
				FollowDoorMaxXYCm, FollowDoorMaxZCm);
		}
		Follow.CurrentCell = TargetKey;
		Follow.CurrentPosMw = SpawnMw;
		/* The transient destination-side placement state: the player's landing pose at the destination as the
		   anchor the lateral and forward candidates are tried around, and the pending flag the destination-side
		   placement of UMwWorldSubsystem::TickActorFollows clears once an accepted pose is applied. The behind
		   point above stays the preferred candidate; regular follow saves and cell reloads never set this. */
		Follow.bPendingTravelPlacement = true;
		Follow.TravelAnchorMw = Target.PosMw.GetValue();
		UE_LOG(LogMw, Display, TEXT("actor follow: %s leaves through the door to %s"), *Actor->Describe(), *TargetKey);
		/* The old paired body goes with the record: the skeletal visual and the collider box of this exact
		   reference, and nothing else - not the cell, not another component. */
		if (USkeletalMeshComponent* OldVisual = Actor->Visual.Get())
		{
			OldVisual->DestroyComponent();
		}
		Actor->DestroyComponent();
	}
}