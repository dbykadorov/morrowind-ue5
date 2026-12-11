#include "Game/MwActorFollowTravel.h"

#include "Components/SkeletalMeshComponent.h"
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

void MwMoveActorFollowsThroughDoor(UWorld* World, const FMwTravelTarget& Target)
{
	// The same opt-in flag as the follow movement and the combat pursuit gates this slice.
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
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
			continue;
		}
		// Near the player: the gates above, measured on the poses in world units.
		const USkeletalMeshComponent* Visual = Actor->Visual.Get();
		const FVector ActorPos = Visual ? Visual->GetComponentLocation() : Actor->GetComponentLocation();
		if (FVector::Dist2D(ActorPos, PawnPos) > FollowDoorMaxXYCm || FMath::Abs(ActorPos.Z - PawnPos.Z) > FollowDoorMaxZCm)
		{
			continue;
		}
		/* Alive: the per-ref stats under the stable origin identity of the record (the origin cell and the
		   reference number), the way the combat and follow slices read them. */
		FMwActorStats Stats;
		if (!State->ActorCombatStats(*Content, Follow.OriginCell, Follow.RefNum, Follow.BaseId, Stats)
			|| Stats.Health.Current <= 0.f)
		{
			continue;
		}
		// A follower already in the destination cell stays where it stands: nothing to commit.
		if (Follow.CurrentCell.Equals(TargetKey, ESearchCase::IgnoreCase))
		{
			continue;
		}
		/* Commit the travel: the record keeps its origin identity (OriginCell, BaseId, RefNum) and its
		   logical bFollowing flag; only where it stands now changes - the physical key of the destination
		   and the spawn behind the player's facing there. */
		Follow.CurrentCell = TargetKey;
		Follow.CurrentPosMw = SpawnMw;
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