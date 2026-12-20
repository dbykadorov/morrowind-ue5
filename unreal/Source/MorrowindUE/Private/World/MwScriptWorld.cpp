// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptWorld.h"

#include "Containers/Ticker.h"
#include "Game/MwGameMode.h"
#include "MwLog.h"
#include "Data/MwContent.h"
#include "Data/MwLeveled.h"
#include "Data/MwTooltip.h"
#include "World/MwCell.h"
#include "World/MwScriptProfile.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"
#include "UI/MwUiSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/MwCoords.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Game/MwDoorLook.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "World/MwActorColliderComponent.h"

/* The instructions of OpenMW over the state of the game: mwscript_containerextensions.cpp,
   mwscript_dialogueextensions.cpp and mwscript_statsextensions.cpp, each named where its rule is used. The
   text of the action log is the text of the reference interpreter (tools/tes3tool/mwinterp.py), so a run
   here and a run there can be compared line by line. */

FMwScriptWorld::FMwScriptWorld(UMwWorldState& InState, const FMwContent& InContent,
							   const MwDialogue::FStore* InStore)
	: State(InState), Content(InContent), Store(InStore)
{
}

// ------------------------------------------------------------------ the log

void FMwScriptWorld::Note(const TCHAR* Kind, const TArray<FString>& Fields)
{
	NoteTo(Kind, Fields);
}

void FMwScriptWorld::NoteTo(const TCHAR* Kind, const TArray<FString>& Fields) const
{
	MwScriptProfile::FScope Scope(MwScriptProfile::Slot_Note);
	/* World.note of mwinterp.py: a frame world writes the frame number after the kind. A result-script world has
	   never been given a frame (BeginFrame is the loader's call), so its lines stay exactly the ones step 24
	   compared. */
	TArray<FString> All;
	if (FrameNo >= 0)
	{
		All.Add(FString::Printf(TEXT("frame=%d"), FrameNo));
	}
	All.Append(Fields);
	const FString Text = MwScriptRunner::EntryText(Kind, All);
	Log.Add(Text);
	UE_LOG(LogMw, Verbose, TEXT("script: %s"), *Text);
}

void FMwScriptWorld::NoteUnknownName(const FString& Name)
{
	++UnknownNames_.FindOrAdd(Name.ToLower());
}

// ------------------------------------------------------------------ the globals

bool FMwScriptWorld::HasGlobal(const FString& Name) const
{
	return Content.Globals.Contains(Name.ToLower());
}

bool FMwScriptWorld::GetGlobal(const FString& Name, MwScriptRunner::FGlobal& OutGlobal) const
{
	const FMwEsmGlobal* Record = Content.Globals.Find(Name.ToLower());
	if (Record == nullptr)
	{
		return false;
	}
	OutGlobal.Type = Record->Type;
	// The value is the one the world holds: the record's float turned into an integer at the load for a
	// short or long GLOB, and whatever a script wrote since.
	OutGlobal.Value = State.Global(Name.ToLower(), Record->Value);
	return true;
}

bool FMwScriptWorld::SetGlobal(const FString& Name, const MwScriptRunner::FValue& Value)
{
	MwScriptRunner::FGlobal Glob;
	if (!GetGlobal(Name, Glob))
	{
		return false;
	}
	MwScriptRunner::FValue Stored;
	if (Glob.Type == TEXT('f'))
	{
		Glob.Value = Value.AsFloat();
		Stored = MwScriptRunner::FValue(Glob.Value);
	}
	else
	{
		Glob.Value = static_cast<double>(Value.AsInt());
		Stored = MwScriptRunner::FValue(Value.AsInt());
	}
	State.SetGlobal(Name.ToLower(), Glob.Value);
	Note(TEXT("set_global"), { MwScriptRunner::Field(TEXT("name"), Name),
		MwScriptRunner::Field(TEXT("type"), FString::Chr(Glob.Type)), MwScriptRunner::Field(TEXT("value"), Stored) });
	return true;
}

// ------------------------------------------------------------------ the stores

bool FMwScriptWorld::IsPlayer(const FString& Ref)
{
	return Ref.Equals(TEXT("player"), ESearchCase::IgnoreCase);
}

bool FMwScriptWorld::IsKnown(const FString& Ref) const
{
	return IsPlayer(Ref) || Content.Npcs.Contains(Ref.ToLower());
}

void FMwScriptWorld::EnsureNpcStore(const FString& Ref) const
{
	if (IsPlayer(Ref) || SeededNpcs.Contains(Ref.ToLower()))
	{
		return;
	}
	SeededNpcs.Add(Ref.ToLower());
	TArray<FString> Leveled;
	if (!const_cast<UMwWorldState&>(State).SeedNpcInventory(Ref, Content, Leveled))
	{
		return;
	}
	for (const FString& Id : Leveled)
	{
		// The line of an NPC_ inventory that names a LEVI record: the list is not rolled for a person yet.
		UE_LOG(LogMw, Display, TEXT("script: %s wears a leveled list (%s): not rolled yet"), *Ref, *Id);
	}
}

int64 FMwScriptWorld::ItemCount(const FString& Ref, const FString& Item) const
{
	const FString Name = MwScriptRunner::GoldId(Item);
	if (IsPlayer(Ref))
	{
		return State.Count(Name);
	}
	EnsureNpcStore(Ref);
	return State.NpcCount(Ref, Name);
}

int64 FMwScriptWorld::CountItem(const FString& Ref, const FString& Item) const
{
	if (!IsKnown(Ref))
	{
		++UnknownRefs_.FindOrAdd(Ref.ToLower());
		NoteTo(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("ref"), Ref),
			MwScriptRunner::Field(TEXT("instruction"), FString(TEXT("getitemcount"))) });
		return 0;
	}
	return ItemCount(Ref, Item);
}

FString FMwScriptWorld::ItemName(const FString& Item) const
{
	MwTooltip::FRecord Record;
	if (MwTooltip::RecordFor(Item, Content, Record))
	{
		return MwTooltip::NameOf(Record);
	}
	return Item;
}

void FMwScriptWorld::AddItem(const FString& Ref, const FString& Item, int64 Count)
{
	const FString Name = MwScriptRunner::GoldId(Item);
	if (!IsKnown(Ref))
	{
		++UnknownRefs_.FindOrAdd(Ref.ToLower());
		Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("ref"), Ref),
			MwScriptRunner::Field(TEXT("instruction"), FString(TEXT("additem"))) });
		return;
	}
	if (IsPlayer(Ref))
	{
		State.Give(Name, static_cast<int32>(Count));
		// OpAddItem of mwscript_containerextensions.cpp:158-174: only an item that reaches the player is
		// announced, with sNotifyMessage60 for one and sNotifyMessage61 for a stack. Game/MwActivate.cpp
		// writes the same two lines for the take of runtime step 22.
		const FString Template = Count > 1
			? Content.GmstText(TEXT("sNotifyMessage61"), TEXT("%d %s has been added to your inventory."))
			: Content.GmstText(TEXT("sNotifyMessage60"), TEXT("%s has been added to your inventory."));
		FString Message = Template;
		if (Count > 1)
		{
			Message = Message.Replace(TEXT("%d"), *FString::FromInt(static_cast<int32>(Count)));
		}
		Messages_.Add(Message.Replace(TEXT("%s"), *ItemName(Name)));
	}
	else
	{
		EnsureNpcStore(Ref);
		State.NpcGive(Ref, Name, static_cast<int32>(Count));
	}
	Note(TEXT("additem"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
		MwScriptRunner::Field(TEXT("item"), Name), MwScriptRunner::Field(TEXT("count"), Count) });
}

void FMwScriptWorld::RemoveItem(const FString& Ref, const FString& Item, int64 Count)
{
	const FString Name = MwScriptRunner::GoldId(Item);
	if (!IsKnown(Ref))
	{
		++UnknownRefs_.FindOrAdd(Ref.ToLower());
		Note(TEXT("unknown_reference"), { MwScriptRunner::Field(TEXT("ref"), Ref),
			MwScriptRunner::Field(TEXT("instruction"), FString(TEXT("removeitem"))) });
		return;
	}
	// ContainerStore::remove takes what is there and loses the rest (mwscript_containerextensions.cpp:269).
	const int64 Have = ItemCount(Ref, Name);
	const int64 Removed = FMath::Min(Have, Count);
	if (Removed > 0)
	{
		if (IsPlayer(Ref))
		{
			State.Remove(Name, static_cast<int32>(Removed));
			// The same pair of GMSTs for the way back: sNotifyMessage62 and 63
			// (mwscript_containerextensions.cpp:271-289).
			const FString Template = Removed > 1
				? Content.GmstText(TEXT("sNotifyMessage63"), TEXT("%d %s has been removed from your inventory."))
				: Content.GmstText(TEXT("sNotifyMessage62"), TEXT("%s has been removed from your inventory."));
			FString Message = Template;
			if (Removed > 1)
			{
				Message = Message.Replace(TEXT("%d"), *FString::FromInt(static_cast<int32>(Removed)));
			}
			Messages_.Add(Message.Replace(TEXT("%s"), *ItemName(Name)));
		}
		else
		{
			EnsureNpcStore(Ref);
			State.NpcRemove(Ref, Name, static_cast<int32>(Removed));
		}
	}
	Note(TEXT("removeitem"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
		MwScriptRunner::Field(TEXT("item"), Name), MwScriptRunner::Field(TEXT("count"), Count),
		MwScriptRunner::Field(TEXT("removed"), Removed) });
}

// ------------------------------------------------------------------ the disposition

MwDialogue::FNpcBrief FMwScriptWorld::BriefOf(const FString& NpcId) const
{
	const FString Key = NpcId.ToLower();
	if (const MwDialogue::FNpcBrief* Known = Briefs.Find(Key))
	{
		return *Known;
	}
	MwDialogue::FNpcBrief Brief;
	if (const FMwEsmRecord* Record = Content.NpcRecords.Find(Key))
	{
		Brief = MwDialogue::ParseNpcBrief(*Record);
	}
	Briefs.Add(Key, Brief);
	return Brief;
}

// ------------------------------------------------------------------ the stats (runtime step 41)

bool FMwScriptWorld::GetActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float& Out)
{
	if (IsPlayer(Ref))
	{
		return MwStats::ScriptStat(Content, State.MutablePlayerStats(&Content), Stat, Op, 0.f, Out);
	}
	FMwActorStats Stats;
	if (!State.ActorStats(Content, Ref, Stats))
	{
		return false;
	}
	return MwStats::ScriptStat(Content, Stats, Stat, Op, 0.f, Out);
}

bool FMwScriptWorld::BeginPlayerFollow(const FString& Ref, const FString& Destination, const FVector& PositionMw)
{
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	UGameInstance* Instance = State.GetGameInstance();
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	FMwLookTarget Look;
	if (!bCombatPilot || !Loader || !Loader->LookTargetOfBase(Ref, Look))
	{
		return false;
	}
	const UMwActorColliderComponent* Actor = Look.Actor.Get();
	const AMwCell* Cell = Actor ? Cast<AMwCell>(Actor->GetOwner()) : nullptr;
	const USkeletalMeshComponent* Visual = Actor ? Actor->Visual.Get() : nullptr;
	if (!Actor || Actor->bCreature || !Cell || !Visual || !Content.Npcs.Contains(Actor->BaseId))
	{
		return false;
	}
	FMwActorFollow Follow;
	Follow.OriginCell = Actor->CellKey;
	Follow.CurrentCell = Actor->CellKey;
	Follow.BaseId = Actor->BaseId;
	Follow.RefNum = Actor->RefNum;
	Follow.CurrentPosMw = MwCoords::ToMwPosition(Visual->GetComponentLocation() - Cell->PlacementOffset);
	Follow.CurrentYawMw = MwCoords::ToMwRotation(Visual->GetComponentQuat()).Z;
	Follow.DestinationCell = Destination;
	Follow.DestinationPosMw = PositionMw;
	// An empty destination is the general, indefinite follow of the player (AiFollow): the record carries no
	// arrival and stays active until it is stopped.
	Follow.bIndefinite = Destination.IsEmpty();
	for (const FMwActorFollow& Existing : State.ActorFollowRecords())
	{
		if (Existing.RefNum == Follow.RefNum && Existing.BaseId == Follow.BaseId
			&& Existing.CurrentCell.Equals(Follow.CurrentCell, ESearchCase::IgnoreCase))
		{
			Follow.OriginCell = Existing.OriginCell;
			Follow.RefScale = Existing.RefScale;
			break;
		}
	}
	return State.SetActorFollow(Follow);
}

FMwActorFollow* FMwScriptWorld::FindFollowPackage(const FString& Ref)
{
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	UGameInstance* Instance = State.GetGameInstance();
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	FMwLookTarget Look;
	if (!bCombatPilot || !Loader || !Loader->LookTargetOfBase(Ref, Look))
	{
		return nullptr;
	}
	const UMwActorColliderComponent* Actor = Look.Actor.Get();
	if (!Actor)
	{
		return nullptr;
	}
	return State.MutableActorFollowRecords().FindByPredicate(
		[&Actor](const FMwActorFollow& Follow)
		{
			/* A record that is not following and never asked for a destination is not a package travel. */
			if (!Follow.bFollowing && Follow.DestinationCell.IsEmpty())
			{
				return false;
			}
			return Follow.BaseId == Actor->BaseId && Follow.RefNum == Actor->RefNum
				&& Follow.CurrentCell.Equals(Actor->CellKey, ESearchCase::IgnoreCase);
		});
}

bool FMwScriptWorld::FollowPackageDone(const FString& Ref, bool& bDone)
{
	FMwActorFollow* Package = FindFollowPackage(Ref);
	if (!Package)
	{
		return false;
	}
	bDone = !Package->bFollowing;
	return true;
}

bool FMwScriptWorld::ClearFollowPackage(const FString& Ref)
{
	FMwActorFollow* Package = FindFollowPackage(Ref);
	if (!Package)
	{
		return false;
	}
	Package->bFollowing = false;
	Package->DestinationCell.Reset();
	return true;
}

bool FMwScriptWorld::PositionReferenceInCell(const FString& Ref, const FString& Cell, const FVector& PositionMw,
											 double YawMw)
{
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (!bCombatPilot)
	{
		return false;
	}
	if (!FMath::IsFinite(PositionMw.X) || !FMath::IsFinite(PositionMw.Y) || !FMath::IsFinite(PositionMw.Z)
		|| !FMath::IsFinite(YawMw))
	{
		return false;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(State.GetGameInstance());
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
	if (!Instance || !World || !Mode || !Mode->HasScene())
	{
		return false;
	}
	if (Cell.IsEmpty())
	{
		return false;
	}
	FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, Cell);
	if (Target.Kind == EMwCellKind::None)
	{
		return false;
	}
	if (IsPlayer(Ref))
	{
		Target.PosMw = PositionMw;
		Target.RotDeg = FVector(0.0, 0.0, YawMw);

		/* Coalesce: a second PositionCell for the same world while one is pending overwrites the target, and
		   the one ticker already scheduled carries the last command. A different world (or one that already
		   fired) gets a travel of its own. */
		if (PendingPositionCell.IsValid() && !PendingPositionCell->bFired
			&& PendingPositionCell->World.Get() == World)
		{
			PendingPositionCell->Target = MoveTemp(Target);
			return true;
		}
		TSharedPtr<FPendingPositionCell> Pending = MakeShared<FPendingPositionCell>();
		Pending->Target = MoveTemp(Target);
		Pending->World = World;
		PendingPositionCell = Pending;
		const TWeakObjectPtr<UMwGameInstance> WeakInstance(Instance);
		const TWeakObjectPtr<UWorld> WeakWorld(World);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[WeakInstance, WeakWorld, Pending](float)
			{
				Pending->bFired = true;
				UMwGameInstance* GameInstance = WeakInstance.Get();
				UWorld* GameWorld = WeakWorld.Get();
				if (!GameInstance || !GameWorld || GameInstance->GetWorld() != GameWorld)
				{
					// The world or the instance is gone or has changed: the travel is skipped, not retried.
					return false;
				}
				// A normal travel, not a door one: no physical door claim, the pawn is placed at the target.
				GameInstance->Travel(GameWorld, Pending->Target, false);
				return false;
			}));
		return true;
	}

	/* The physical key of the target: the interior file inside, the "x,y" grid key of the island cell outside.
	   An empty key (a cell the scene does not know) is refused before anything else. */
	const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	const FString PhysicalKey = Target.Kind == EMwCellKind::Interior
		? Target.File
		: MwLeveled::CellKey(Target.Grid);
	if (PhysicalKey.IsEmpty())
	{
		return false;
	}

	/* The reference resolves to a built collider the same way BeginPlayerFollow and CommandActorCombat walk it
	   (UMwWorldSubsystem::LookTargetOfBase over the loaded cells). An actor that stands in the target cell is
	   the same-cell case below; an actor in another cell, or no actor at all, is the cross-cell case. */
	FMwLookTarget Look;
	UMwActorColliderComponent* Actor = nullptr;
	if (Loader != nullptr && Loader->LookTargetOfBase(Ref, Look))
	{
		Actor = Look.Actor.Get();
	}

	/* An already-loaded actor (person or creature) standing in the target cell, placed in place: the collider
	   must carry its Visual and its owning cell, and the physical key of the target has to equal the CellKey
	   the collider carries, case insensitively. This is the direct existing move. */
	if (Actor != nullptr && PhysicalKey.Equals(Actor->CellKey, ESearchCase::IgnoreCase))
	{
		USkeletalMeshComponent* Visual = Actor->Visual.Get();
		const AMwCell* CellActor = Cast<AMwCell>(Actor->GetOwner());
		if (!Visual || !CellActor)
		{
			return false;
		}

		/* Persist the position before moving: the follow record of the actor, upserted by its origin cell and
		   reference number. The origin cell comes from an existing matching relocation record when there is one,
		   and from the physical cell key otherwise; the destination is the cell the script named and the
		   position it asked for. bFollowing is false - the actor is placed, not sent on a travel. */
		FMwActorFollow Follow;
		Follow.OriginCell = PhysicalKey;
		Follow.CurrentCell = Actor->CellKey;
		Follow.BaseId = Actor->BaseId;
		Follow.RefNum = Actor->RefNum;
		const FVector OldVisualLoc = Visual->GetComponentLocation();
		Follow.CurrentPosMw = PositionMw;
		Follow.CurrentYawMw = YawMw;
		Follow.DestinationCell = Cell;
		Follow.DestinationPosMw = PositionMw;
		Follow.bFollowing = false;
		for (const FMwActorFollow& Existing : State.ActorFollowRecords())
		{
			if (Existing.RefNum == Follow.RefNum && Existing.BaseId == Follow.BaseId
				&& Existing.CurrentCell.Equals(Follow.CurrentCell, ESearchCase::IgnoreCase))
			{
				Follow.OriginCell = Existing.OriginCell;
				Follow.RefScale = Existing.RefScale;
				break;
			}
		}
		if (!State.SetActorFollow(Follow))
		{
			return false;
		}

		/* Move: the Visual to the Morrowind position turned into the cell's space, the collider translated by
		   the same world delta so the box keeps its size and orientation. No sweep - the script sets the exact
		   position - and TeleportPhysics so the movement does not push anything out of the way. */
		const FVector NewVisualLoc = MwCoords::ToUePosition(PositionMw) + CellActor->PlacementOffset;
		Visual->SetWorldLocationAndRotation(NewVisualLoc, MwCoords::ToUeRotation(FVector(0.0, 0.0, YawMw)),
			false, nullptr, ETeleportType::TeleportPhysics);
		Actor->AddWorldOffset(NewVisualLoc - OldVisualLoc, false, nullptr, ETeleportType::TeleportPhysics);

		UE_LOG(LogMw, Display,
			TEXT("script: positioncell placed %s %u of %s at %s (%.0f, %.0f, %.0f) yaw %.1f"),
			Actor->bCreature ? TEXT("creature") : TEXT("npc"), Actor->RefNum, *Actor->BaseId, *Cell,
			PositionMw.X, PositionMw.Y, PositionMw.Z, YawMw);
		return true;
	}

	/* Cross-cell or not loaded yet: only a person the load order knows (Content.Npcs) can be moved this way -
	   a creature or an unknown reference stays where it stands. */
	const FString RefKey = Ref.ToLower();
	if (!Content.Npcs.Contains(RefKey))
	{
		return false;
	}

	/* The stable origin of the follow record, resolved in order:
	   (a) the loaded actor of this reference standing in another cell - its own CellKey/RefNum/BaseId, the
	       origin cell and scale of an existing exact relocation (CurrentCell+RefNum+BaseId) when there is one,
	       and the original scale of the cell document (MwContentRefOf) otherwise;
	   (b) no body, but exactly one follow record already names this base id - that stable identity;
	   (c) no body and no record - the unique non-deleted reference of this base id in the load order, with its
	       physical cell key, FRMR number and scale. An ambiguous or missing original is refused, never the
	       first arbitrary duplicate. */
	FMwActorFollow Follow;
	Follow.BaseId = RefKey;
	if (Actor != nullptr)
	{
		// (a) the loaded actor stands in another cell.
		Follow.OriginCell = Actor->CellKey;
		Follow.RefNum = Actor->RefNum;
		bool bFromRecord = false;
		for (const FMwActorFollow& Existing : State.ActorFollowRecords())
		{
			if (Existing.RefNum == Actor->RefNum && Existing.BaseId.Equals(Actor->BaseId, ESearchCase::IgnoreCase)
				&& Existing.CurrentCell.Equals(Actor->CellKey, ESearchCase::IgnoreCase))
			{
				Follow.OriginCell = Existing.OriginCell;
				Follow.RefScale = Existing.RefScale;
				bFromRecord = true;
				break;
			}
		}
		if (!bFromRecord)
		{
			if (const FMwEsmRef* Original = MwContentRefOf(Content, Actor->CellKey, Actor->RefNum))
			{
				Follow.RefScale = static_cast<float>(Original->Scale);
			}
		}
	}
	else
	{
		// (b) exactly one follow record names this base id.
		const FMwActorFollow* Match = nullptr;
		int32 Matches = 0;
		for (const FMwActorFollow& Existing : State.ActorFollowRecords())
		{
			if (Existing.BaseId.Equals(RefKey, ESearchCase::IgnoreCase))
			{
				++Matches;
				Match = &Existing;
			}
		}
		if (Matches > 1)
		{
			// Ambiguous: more than one record names this base id, none is the stable origin.
			return false;
		}
		if (Matches == 1)
		{
			Follow.OriginCell = Match->OriginCell;
			Follow.RefNum = Match->RefNum;
			Follow.RefScale = Match->RefScale;
		}
		else
		{
			// (c) the unique non-deleted reference of this base id in the load order.
			const FMwContentRef* Found = nullptr;
			FString OriginPhysical;
			int32 ContentMatches = 0;
			for (const TPair<FString, FMwContentCell>& Pair : Content.Interiors)
			{
				for (const FMwContentRef& Entry : Pair.Value.Refs)
				{
					if (!Entry.Ref.bDeleted && Entry.Ref.BaseId.Equals(RefKey, ESearchCase::IgnoreCase))
					{
						++ContentMatches;
						Found = &Entry;
						OriginPhysical = Mode->GetScene().Index.InteriorFiles.FindRef(Pair.Key);
					}
				}
			}
			for (const TPair<FIntPoint, FMwContentCell>& Pair : Content.Exteriors)
			{
				for (const FMwContentRef& Entry : Pair.Value.Refs)
				{
					if (!Entry.Ref.bDeleted && Entry.Ref.BaseId.Equals(RefKey, ESearchCase::IgnoreCase))
					{
						++ContentMatches;
						Found = &Entry;
						OriginPhysical = MwLeveled::CellKey(Pair.Key);
					}
				}
			}
			if (ContentMatches != 1 || Found == nullptr || OriginPhysical.IsEmpty())
			{
				// No original, or the same base id stands in more than one cell: refused.
				return false;
			}
			Follow.OriginCell = OriginPhysical;
			Follow.RefNum = Found->RefNum;
			Follow.RefScale = static_cast<float>(Found->Ref.Scale);
		}
	}

	/* Commit the relocation: the record stands in the target's physical key now, at the position the script
	   asked for, facing the yaw it asked for; the destination is the cell the script named and the same
	   position. bFollowing is false - the actor is placed, not sent on a travel - and the reference scale is
	   the one the origin resolution kept. */
	Follow.CurrentCell = PhysicalKey;
	Follow.CurrentPosMw = PositionMw;
	Follow.CurrentYawMw = YawMw;
	Follow.DestinationCell = Cell;
	Follow.DestinationPosMw = PositionMw;
	Follow.bFollowing = false;
	if (!State.SetActorFollow(Follow))
	{
		return false;
	}

	/* The old paired body goes with the record when this exact source was loaded: the skeletal visual and the
	   collider box of this reference, and nothing else - the same technique the door travel uses, and only
	   after the state upsert. The cell loader suppresses the old source and the destination builds the
	   relocated bFollowing=false NPC. */
	if (Actor != nullptr)
	{
		if (USkeletalMeshComponent* OldVisual = Actor->Visual.Get())
		{
			OldVisual->DestroyComponent();
		}
		Actor->DestroyComponent();
	}

	UE_LOG(LogMw, Display,
		TEXT("script: positioncell moved npc %u of %s from %s to %s (%.0f, %.0f, %.0f) yaw %.1f"),
		Follow.RefNum, *Follow.BaseId, *Follow.OriginCell, *PhysicalKey,
		PositionMw.X, PositionMw.Y, PositionMw.Z, YawMw);
	return true;
}

bool FMwScriptWorld::ShowRestMenu()
{
	UGameInstance* Instance = State.GetGameInstance();
	UMwUiSubsystem* Ui = Instance ? Instance->GetSubsystem<UMwUiSubsystem>() : nullptr;
	if (Ui == nullptr)
	{
		return false;
	}
	Ui->OpenRestWindow(true);
	return true;
}

bool FMwScriptWorld::SetPlayerControlsLocked(bool bLocked)
{
	/* Runtime step 45: DisablePlayerControls / EnablePlayerControls lock the real player input, gated on
	   -MWCombatPilot like the rest of the runtime combat; the game instance carries the lock itself. */
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	UMwGameInstance* Instance = bCombatPilot ? Cast<UMwGameInstance>(State.GetGameInstance()) : nullptr;
	if (Instance == nullptr)
	{
		return false;
	}
	Instance->SetScriptPlayerControlsLocked(bLocked);
	return true;
}

bool FMwScriptWorld::GetPcSleep(bool& bOut) const
{
	UGameInstance* Instance = State.GetGameInstance();
	const UMwUiSubsystem* Ui = Instance ? Instance->GetSubsystem<UMwUiSubsystem>() : nullptr;
	bOut = Ui != nullptr && Ui->IsSleeping();
	return Ui != nullptr;
}

bool FMwScriptWorld::ChangeActorStat(const FString& Ref, const FString& Stat, EMwStatOp Op, float Value)
{
	float Unused = 0.f;
	if (IsPlayer(Ref))
	{
		if (!MwStats::ScriptStat(Content, State.MutablePlayerStats(&Content), Stat, Op, Value, Unused))
		{
			return false;
		}
	}
	else
	{
		FMwActorStats Stats;
		if (!State.ActorStats(Content, Ref, Stats) || !MwStats::ScriptStat(Content, Stats, Stat, Op, Value, Unused))
		{
			return false;
		}
		State.SetActorStats(Ref, Stats);
	}
	Note(TEXT("stat"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()), MwScriptRunner::Field(TEXT("stat"), Stat),
		MwScriptRunner::Field(TEXT("value"), MwScriptRunner::FValue(static_cast<double>(Value))) });
	return true;
}

// ------------------------------------------------------------------ the known spells (runtime step 45)

void FMwScriptWorld::BaseSpells(const FString& Ref, TArray<FString>& Out) const
{
	const FString Key = Ref.ToLower();
	if (IsPlayer(Ref))
	{
		const FMwPlayer& Character = State.Player();
		if (const FMwEsmRace* Race = Content.Races.Find(Character.Race.ToLower()))
		{
			Out.Append(Race->Spells);
		}
		if (const FMwEsmBirthsign* Sign = Content.Birthsigns.Find(Character.Birthsign.ToLower()))
		{
			Out.Append(Sign->Spells);
		}
		return;
	}
	if (const FMwEsmNpc* Npc = Content.Npcs.Find(Key))
	{
		if (const FMwEsmRace* Race = Content.Races.Find(Npc->Race.ToLower()))
		{
			Out.Append(Race->Spells);
		}
		Out.Append(Npc->Spells);
		return;
	}
	if (const FMwEsmCreature* Creature = Content.Creatures.Find(Key))
	{
		Out.Append(Creature->Spells);
	}
}

bool FMwScriptWorld::ChangeKnownSpell(const FString& Ref, const FString& SpellId, bool bAdd)
{
	const FString Key = SpellId.ToLower();
	if (Key.IsEmpty() || !Content.Spells.Contains(Key))
	{
		// The membership rule of OpenMW: only a SPEL record of the load order can be granted or removed.
		return false;
	}
	if (IsPlayer(Ref))
	{
		FMwActorStats& Stats = State.MutablePlayerStats(&Content);
		if (bAdd)
		{
			Stats.RemovedSpells.RemoveSingle(Key);
			Stats.GrantedSpells.AddUnique(Key);
		}
		else
		{
			Stats.GrantedSpells.RemoveSingle(Key);
			Stats.RemovedSpells.AddUnique(Key);
		}
	}
	else
	{
		FMwActorStats Stats;
		if (!State.ActorStats(Content, Ref, Stats))
		{
			return false;
		}
		if (bAdd)
		{
			Stats.RemovedSpells.RemoveSingle(Key);
			Stats.GrantedSpells.AddUnique(Key);
		}
		else
		{
			Stats.GrantedSpells.RemoveSingle(Key);
			Stats.RemovedSpells.AddUnique(Key);
		}
		State.SetActorStats(Ref, Stats);
	}
	return true;
}

bool FMwScriptWorld::CommandActorCombat(const FString& Ref, const FString& Op, int32 Amount)
{
	/* Runtime combat: the script slice of the generic runtime combat, gated on -MWCombatPilot like the
	   follow and travel commands. The reference is resolved to the loaded component the same way
	   BeginPlayerFollow resolves it - UMwWorldSubsystem::LookTargetOfBase over the loaded cells - so an
	   unknown or unloaded reference (or the player, which has no placed component) leaves the name
	   unsupported. SetFight clamps the percentage to 0..100; ModFight adds to the current override, which
	   is the per-ref ScriptFight when a script set one and the AIDT Fight of the NPC_ or CREATURE_ record
	   while it is still -1; StartCombat and StopCombat write the int8 combat override 1 and -1. */
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (!bCombatPilot)
	{
		return false;
	}
	UGameInstance* Instance = State.GetGameInstance();
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	FMwLookTarget Look;
	if (!Loader || !Loader->LookTargetOfBase(Ref, Look))
	{
		return false;
	}
	const UMwActorColliderComponent* Actor = Look.Actor.Get();
	if (!Actor || Actor->RefNum == 0 || Actor->BaseId.IsEmpty())
	{
		return false;
	}
	TOptional<int8> Fight;
	TOptional<int8> Combat;
	if (Op == TEXT("setfight"))
	{
		Fight = static_cast<int8>(FMath::Clamp<int32>(Amount, 0, 100));
	}
	else if (Op == TEXT("modfight"))
	{
		FMwActorStats Stats;
		if (!State.ActorCombatStats(Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, Stats))
		{
			return false;
		}
		int32 Current = Stats.ScriptFight;
		if (Current == -1)
		{
			// No script override yet: the natural fight value of the base record (AIDT mFight).
			const FString Key = Actor->BaseId.ToLower();
			if (const FMwEsmNpc* Npc = Content.Npcs.Find(Key))
			{
				Current = Npc->Fight;
			}
			else if (const FMwEsmCreature* Creature = Content.Creatures.Find(Key))
			{
				Current = Creature->Fight;
			}
			else
			{
				return false;
			}
		}
		Fight = static_cast<int8>(FMath::Clamp<int32>(Current + Amount, 0, 100));
	}
	else if (Op == TEXT("startcombat"))
	{
		Combat = 1;
	}
	else if (Op == TEXT("stopcombat"))
	{
		Combat = -1;
	}
	else
	{
		return false;
	}
	return State.SetPlacedActorCombatAi(Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, Fight, Combat);
}

bool FMwScriptWorld::GetKnownSpell(const FString& Ref, const FString& SpellId, bool& bOut) const
{
	const FString Key = SpellId.ToLower();
	bOut = false;
	if (Key.IsEmpty() || !Content.Spells.Contains(Key))
	{
		// An empty or unknown spell id is known to nobody; the real world answers 0 for it.
		return true;
	}
	/* The runtime lists first: removed wins, then granted. The player reads the cache only when it is built -
	   GetKnownSpell never forces a rebuild of the player stats - and a person or a creature reads the changed
	   stats of the state, which is the only place the two lists live outside the records. */
	const FMwActorStats* Stats = nullptr;
	if (IsPlayer(Ref))
	{
		if (State.HasPlayerStats())
		{
			Stats = &State.CachedStats();
		}
	}
	else if (const FMwActorStats* Changed = State.ChangedActorStats().Find(Ref.ToLower()))
	{
		Stats = Changed;
	}
	if (Stats != nullptr)
	{
		for (const FString& Id : Stats->RemovedSpells)
		{
			if (Id.ToLower() == Key)
			{
				return true;
			}
		}
		for (const FString& Id : Stats->GrantedSpells)
		{
			if (Id.ToLower() == Key)
			{
				bOut = true;
				return true;
			}
		}
	}
	// The base lists of the records: a legacy save without the runtime lists still sees them.
	TArray<FString> Base;
	BaseSpells(Ref, Base);
	for (const FString& Id : Base)
	{
		if (Id.ToLower() == Key)
		{
			bOut = true;
			return true;
		}
	}
	return true;
}

bool FMwScriptWorld::CastSpell(const FString& SpellId, const FString& Target)
{
	// The narrow slice of Cast: only the explicit player target is served (shrine_stopmoon_sp: `Cast shrine_stopmoon_sp Player`).
	if (!Target.Equals(TEXT("player"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	// The canonical key of the content tables is the lower-cased id, the same rule ChangeKnownSpell follows.
	const FString Key = SpellId.ToLower();
	if (Key.IsEmpty())
	{
		return false;
	}
	const FMwEsmSpell* Spell = Content.Spells.Find(Key);
	if (Spell == nullptr)
	{
		return false;
	}
	// The supported cast (the shape of shrine_stopmoon_sp, ENAM effect 10 touch range duration 1440 100..100):
	// exactly one effect, Levitation (effect id 10) at a valid range 0..2 (self, touch or target), with a
	// positive duration and a positive, ordered magnitude range. Anything else is unsupported and changes
	// nothing - no partial effect is applied.
	if (Spell->Effects.Num() != 1)
	{
		return false;
	}
	const FMwEsmEffect& Effect = Spell->Effects[0];
	if (Effect.Effect != 10 || Effect.Range < 0 || Effect.Range > 2 || Effect.Duration <= 0
		|| Effect.MagnitudeMin <= 0 || Effect.MagnitudeMax <= 0 || Effect.MagnitudeMax < Effect.MagnitudeMin)
	{
		return false;
	}
	/* The dose takes hold exactly the way TryDrinkLevitationPotion applies one: the same magnitude rule - the
	   fixed value or a roll inside the range - written to the player stats the levitation ticker reads. No item
	   is consumed, no known spell changes, no position moves; the script has already removed the offering. */
	const float Magnitude = Effect.MagnitudeMin == Effect.MagnitudeMax
		? static_cast<float>(Effect.MagnitudeMin)
		: static_cast<float>(FMath::RandRange(Effect.MagnitudeMin, Effect.MagnitudeMax));
	FMwActorStats& Stats = State.MutablePlayerStats(&Content);
	Stats.LevitationSeconds = static_cast<float>(Effect.Duration);
	Stats.LevitationMagnitude = Magnitude;
	UE_LOG(LogMw, Display, TEXT("cast %s: levitation %gs for %.0fs at magnitude %g"), *Key,
		static_cast<double>(Magnitude), static_cast<double>(Effect.Duration), static_cast<double>(Magnitude));
	return true;
}

void FMwScriptWorld::FillPlayerDiseases(MwDialogue::FPlayer& Out) const
{
	/* The effective known spell list of the player: the base spells of the records (race and birthsign),
	   then the cached GrantedSpells of the runtime lists. RemovedSpells are not walked here - every id goes
	   through GetKnownSpell, which lets a removal win over a grant and a base spell. */
	TArray<FString> Spells;
	BaseSpells(TEXT("player"), Spells);
	if (State.HasPlayerStats())
	{
		for (const FString& Id : State.CachedStats().GrantedSpells)
		{
			Spells.Add(Id);
		}
	}
	bool bCommon = false;
	bool bBlight = false;
	bool bCorprus = false;
	for (const FString& Id : Spells)
	{
		bool bKnown = false;
		GetKnownSpell(TEXT("player"), Id, bKnown);
		if (!bKnown)
		{
			continue;
		}
		// Only a SPEL record of the load order counts; an id no record defines is nobody's disease.
		const FMwEsmSpell* Spell = Content.Spells.Find(Id.ToLower());
		if (Spell == nullptr)
		{
			continue;
		}
		// ESM::Spells::SpellType: 1 ST_Ability, 2 ST_Blight, 3 ST_Disease, 4 ST_Curse.
		if (Spell->Type == 3)
		{
			bCommon = true;
		}
		if (Spell->Type == 2)
		{
			bBlight = true;
		}
		// Corprus (ESM::MagicEffect::Corprus, 132) in a constant spell of one of the four passive types:
		// the disease the Temple quests ask about, no active timed or cast spell mechanics yet.
		if (Spell->Type >= 1 && Spell->Type <= 4)
		{
			for (const FMwEsmEffect& Effect : Spell->Effects)
			{
				if (Effect.Effect == 132)
				{
					bCorprus = true;
					break;
				}
			}
		}
	}
	Out.bCommonDisease = bCommon;
	Out.bBlightDisease = bBlight;
	Out.bCorprus = bCorprus;
}

int32 FMwScriptWorld::GetDisposition(const FString& Ref) const
{
	if (!IsPlayer(Ref) && !Content.Npcs.Contains(Ref.ToLower()))
	{
		// OpGetDisposition of mwscript_statsextensions.cpp pushes 0 for a reference that is not an NPC.
		return 0;
	}
	return State.NpcDisposition(Ref, BriefOf(Ref));
}

void FMwScriptWorld::ModDisposition(const FString& Ref, int64 Value)
{
	if (!Content.Npcs.Contains(Ref.ToLower()))
	{
		// OpModDisposition: "must not throw exception (used by an Almalexia dialogue script)".
		Note(TEXT("moddisposition_not_npc"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
			MwScriptRunner::Field(TEXT("value"), Value) });
		return;
	}
	// NpcStats::setBaseDisposition does not clamp (mwmechanics_npcstats.cpp:31-39).
	const int32 New = GetDisposition(Ref) + static_cast<int32>(Value);
	State.SetNpcDisposition(Ref, New);
	Note(TEXT("moddisposition"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
		MwScriptRunner::Field(TEXT("value"), Value), MwScriptRunner::Field(TEXT("disposition"),
			static_cast<int64>(New)) });
}

int32 FMwScriptWorld::NpcDeadCount(const FString& NpcId) const
{
	return State.NpcDeadCount(NpcId);
}

void FMwScriptWorld::SetDisposition(const FString& Ref, int64 Value)
{
	if (!Content.Npcs.Contains(Ref.ToLower()))
	{
		Note(TEXT("setdisposition_not_npc"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
			MwScriptRunner::Field(TEXT("value"), Value) });
		return;
	}
	State.SetNpcDisposition(Ref, static_cast<int32>(Value));
	Note(TEXT("setdisposition"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
		MwScriptRunner::Field(TEXT("disposition"), Value) });
}

// ------------------------------------------------------------------ the reputation

int32 FMwScriptWorld::GetReputation(const FString& Ref) const
{
	// The reputation of the NPC_ record until a script moves it (NPDT's reputation, ParseNpcBrief).
	if (IsPlayer(Ref))
	{
		return State.Reputation(Ref);
	}
	if (!Content.Npcs.Contains(Ref.ToLower()))
	{
		return 0;
	}
	return State.HasReputation(Ref) ? State.Reputation(Ref) : BriefOf(Ref).Reputation;
}

void FMwScriptWorld::ModReputation(const FString& Ref, int64 Value)
{
	/* OpModReputation calls getNpcStats, which OpenMW only has for an NPC; a reference that is not one is
	   logged and skipped, as ModDisposition does. The player has stats too, so `player->ModReputation` moves
	   the reputation the filter of Function_Reputation asks about. */
	if (!IsPlayer(Ref) && !Content.Npcs.Contains(Ref.ToLower()))
	{
		Note(TEXT("modreputation_not_npc"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
			MwScriptRunner::Field(TEXT("value"), Value) });
		return;
	}
	const int32 New = GetReputation(Ref) + static_cast<int32>(Value);
	State.SetReputation(Ref, New);
	Note(TEXT("modreputation"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()),
		MwScriptRunner::Field(TEXT("value"), Value),
		MwScriptRunner::Field(TEXT("reputation"), static_cast<int64>(New)) });
}

// ------------------------------------------------------------------ the factions of the player

bool FMwScriptWorld::ActorFaction(const FString& Ref, FString& OutFaction) const
{
	// getDialogueActorFaction of mwscript_dialogueextensions.cpp: the faction of the NPC_ record.
	if (IsPlayer(Ref))
	{
		return false;
	}
	const MwDialogue::FNpcBrief Brief = BriefOf(Ref);
	if (Brief.Faction.IsEmpty())
	{
		return false;
	}
	OutFaction = Brief.Faction;
	return true;
}

void FMwScriptWorld::PcJoinFaction(const FString& Ref, const FString& Faction)
{
	if (Faction.IsEmpty())
	{
		Note(TEXT("pcjoinfaction_no_faction"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()) });
		return;
	}
	if (State.PlayerFactionRank(Faction) < 0)
	{
		// NpcStats::joinFaction: rank 0, and nothing at all when the player is already a member.
		State.SetPlayerFactionRank(Faction, 0);
	}
	Note(TEXT("pcjoinfaction"), { MwScriptRunner::Field(TEXT("faction"), Faction.ToLower()),
		MwScriptRunner::Field(TEXT("rank"), static_cast<int64>(State.PlayerFactionRank(Faction))) });
}

void FMwScriptWorld::PcRaiseRank(const FString& Ref, const FString& Faction)
{
	if (Faction.IsEmpty())
	{
		Note(TEXT("pcraiserank_no_faction"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()) });
		return;
	}
	const int32 Rank = State.PlayerFactionRank(Faction);
	if (Rank < 0)
	{
		// OpPCRaiseRank joins the faction when the player holds no rank in it.
		State.SetPlayerFactionRank(Faction, 0);
		Note(TEXT("pcraiserank"), { MwScriptRunner::Field(TEXT("faction"), Faction.ToLower()),
			MwScriptRunner::Field(TEXT("rank"), static_cast<int64>(0)),
			MwScriptRunner::Field(TEXT("joined"), static_cast<int64>(1)) });
		return;
	}
	/* NpcStats::raiseRank (mwmechanics_npcstats.cpp:80-91) steps to the next rank only when the faction
	   record names one: `it->second+1 < 10 && !factionPtr->mRanks[it->second+1].empty()`. The rank names of
	   the FACI record are not read here, so the model stops at 9 - the same rule mwinterp.py writes. */
	const int32 New = Rank + 1 < 10 ? Rank + 1 : Rank;
	State.SetPlayerFactionRank(Faction, New);
	Note(TEXT("pcraiserank"), { MwScriptRunner::Field(TEXT("faction"), Faction.ToLower()),
		MwScriptRunner::Field(TEXT("rank"), static_cast<int64>(New)),
		MwScriptRunner::Field(TEXT("joined"), static_cast<int64>(0)) });
}

void FMwScriptWorld::ModPcFactionRep(const FString& Ref, const FString& Faction, int64 Value)
{
	if (Faction.IsEmpty())
	{
		// OpModPCFacRep throws for an empty faction; the model logs it and the script goes on.
		Note(TEXT("modpcfacrep_no_faction"), { MwScriptRunner::Field(TEXT("ref"), Ref.ToLower()) });
		return;
	}
	const int32 New = State.PlayerFactionRep(Faction) + static_cast<int32>(Value);
	State.SetPlayerFactionRep(Faction, New);
	Note(TEXT("modpcfacrep"), { MwScriptRunner::Field(TEXT("faction"), Faction.ToLower()),
		MwScriptRunner::Field(TEXT("value"), Value),
		MwScriptRunner::Field(TEXT("reputation"), static_cast<int64>(New)) });
}

// ------------------------------------------------------------------ Enable and Disable

bool FMwScriptWorld::IsDisabled(const FString& Ref) const
{
	return State.IsDisabled(Ref);
}

void FMwScriptWorld::SetDisabled(const FString& Ref, bool bDisabled)
{
	const FString Key = Ref.ToLower();
	/* World::enable and World::disable both return early when the reference already stands as the
	   instruction would leave it (mwworld_worldimp.cpp:830-895), so the second call changes nothing. */
	if (State.IsDisabled(Key) == bDisabled)
	{
		Note(bDisabled ? TEXT("disable_noop") : TEXT("enable_noop"),
			{ MwScriptRunner::Field(TEXT("ref"), Key) });
		return;
	}
	State.SetDisabled(Key, bDisabled);
	Note(bDisabled ? TEXT("disable") : TEXT("enable"), { MwScriptRunner::Field(TEXT("ref"), Key) });
	const int32 Touched = ApplyDisabled(Key);
	// The frame references of that record see the flag at once, so GetDisabled in the same frame reads it.
	for (const FRefSlot& Slot : RefSlots)
	{
		if (Slot.Ref->BaseId.ToLower() == Key)
		{
			Slot.Ref->bDisabled = bDisabled;
		}
	}
	(void)Touched;
}

int32 FMwScriptWorld::ApplyDisabled(const FString& Ref)
{
	// The built actors and objects of the loaded cells: hide and un-collide, or show again. The loader says how
	// many components the change touched (UMwWorldSubsystem::ApplyDisabled).
	UGameInstance* Instance = State.GetGameInstance();
	UWorld* World = Instance != nullptr ? Instance->GetWorld() : nullptr;
	if (World == nullptr)
	{
		return 0;
	}
	UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	return Loader != nullptr ? Loader->ApplyDisabled(Ref, State.IsDisabled(Ref)) : 0;
}

// ------------------------------------------------------------------ the journal

const MwDialogue::FDialogue* FMwScriptWorld::JournalTopic(const FString& Topic) const
{
	if (Store == nullptr)
	{
		return nullptr;
	}
	const MwDialogue::FDialogue* Found = Store->Topic(Topic);
	return Found != nullptr && Found->TypeName == TEXT("journal") ? Found : nullptr;
}

bool FMwScriptWorld::HasJournalIndex(const MwDialogue::FDialogue* Topic, int32 Index) const
{
	if (Topic == nullptr)
	{
		return false;
	}
	for (const MwDialogue::FInfo& Info : Topic->Infos)
	{
		if (Info.JournalIndex == Index)
		{
			return true;
		}
	}
	return false;
}

int32 FMwScriptWorld::JournalIndex(const FString& Topic) const
{
	return State.JournalIndex(Topic);
}

bool FMwScriptWorld::AddJournalEntry(const FString& Topic, int32 Index, const FString& Actor)
{
	/* OpJournal of mwscript_dialogueextensions.cpp calls Journal::addEntry, and Journal throws when the
	   topic has no INFO with that index - the `catch` of the opcode then only moves the index up
	   (apps/openmw/mwworld/journalimp.cpp:80-122 for the entry, :117-122 for the index). */
	if (HasJournalIndex(JournalTopic(Topic), Index))
	{
		/* The line OpenMW shows for a new entry: the GMST sJournalEntry. Journal::addEntry shows the box in two
	   places only - for an entry that was already heard but moves the index up (journalimp.cpp:86-90), and for
	   an entry it actually added (journalimp.cpp:105-109); an entry with an empty text says nothing. */
		const MwJournal::FAddResult Added = State.AddJournalEntry(*Store, Topic, Index, Actor);
		if (Added.bMessage)
		{
			Messages_.Add(Content.GmstText(TEXT("sJournalEntry"), TEXT("Journal entry added.")));
		}
		Note(TEXT("journal_entry"), { MwScriptRunner::Field(TEXT("topic"), Topic),
			MwScriptRunner::Field(TEXT("index"), static_cast<int64>(Index)),
			MwScriptRunner::Field(TEXT("actor"), Actor.ToLower()) });
		return true;
	}
	if (State.JournalIndex(Topic) < Index)
	{
		State.SetJournalIndex(Topic, Index);
		Note(TEXT("journal_index"), { MwScriptRunner::Field(TEXT("topic"), Topic),
			MwScriptRunner::Field(TEXT("index"), static_cast<int64>(Index)) });
	}
	return false;
}

// ------------------------------------------------------------------ the dialogue

void FMwScriptWorld::AddTopic(const FString& Topic)
{
	State.LearnTopic(Topic);
	Note(TEXT("addtopic"), { MwScriptRunner::Field(TEXT("topic"), Topic) });
}

void FMwScriptWorld::AddChoice(const FString& Text, int64 Choice)
{
	Choices_.Add(TPair<FString, int32>(Text, static_cast<int32>(Choice)));
	Note(TEXT("choice"), { MwScriptRunner::Field(TEXT("text"), Text),
		MwScriptRunner::Field(TEXT("choice"), Choice) });
}

void FMwScriptWorld::Goodbye(const FString& Ref)
{
	bGoodbye = true;
	Note(TEXT("goodbye"), { MwScriptRunner::Field(TEXT("ref"), Ref) });
}

void FMwScriptWorld::ShowMessageBox(const FString& Message, const TArray<FString>& Buttons)
{
	Boxes_.Add(TPair<FString, TArray<FString>>(Message, Buttons));
	Messages_.Add(Message);
	Note(TEXT("messagebox"), { MwScriptRunner::Field(TEXT("message"), Message),
		MwScriptRunner::Field(TEXT("buttons"), Buttons) });
}

// ------------------------------------------------------------------ the locals

FString FMwScriptWorld::RefKey(const FString& Ref)
{
	// The id of a reference the way the state of the game keeps it: lower-cased, `player` included.
	return Ref.ToLower();
}

MwScriptRunner::FScriptInstance FMwScriptWorld::MakeInstance(const FString& RefId,
															 const TMap<FString, TCHAR>* Declared,
													 const FString& InstanceName) const
{
	// DialogueManager::compile: the locals of the script of the actor, with the values its reference wrote.
	MwScriptRunner::FScriptInstance Instance(InstanceName.IsEmpty() ? RefId : InstanceName);
	if (Declared != nullptr)
	{
		Instance.AddDeclared(*Declared);
	}
	if (const TMap<FString, double>* Written = State.ScriptLocals(RefId))
	{
		for (const TPair<FString, double>& Pair : *Written)
		{
			if (Instance.Has(Pair.Key))
			{
				Instance.Set(Pair.Key, MwScriptRunner::FValue(Pair.Value));
			}
		}
	}
	return Instance;
}

void FMwScriptWorld::CommitLocals(const FString& RefId, const MwScriptRunner::FScriptInstance& Instance,
								  bool bFromFrame)
{
	if (bFromFrame && !Instance.IsDirty())
	{
		// Portion 4: a script that only reads has nothing to give back, and the state already holds those
		// values. Asked before the state is looked for, because a frame asks it for every reference.
		return;
	}
	TSharedPtr<TMap<FString, double>> Written = State.MutableScriptLocals(RefId);
	if (!Written.IsValid())
	{
		return;
	}
	for (const TPair<FString, MwScriptRunner::FValue>& Pair : Instance.GetValues())
	{
		Written->Add(Pair.Key, Pair.Value.bIntValue ? static_cast<double>(Pair.Value.Int)
													: Pair.Value.AsFloat());
	}
	if (bFromFrame)
	{
		Instance.ClearDirty();
	}
}

TSharedPtr<TMap<FString, double>> FMwScriptWorld::MutableLocals(const FString& RefId) const
{
	// The state of the world owns the locals of a reference: the map it hands back is the map CommitLocals
	// writes and ScriptLocals reads, so a reader that holds it sees every write (step 25 portion 4d).
	return State.MutableScriptLocals(RefId);
}

void FMwScriptWorld::ResetDialogue()
{
	Choices_.Reset();
	Boxes_.Reset();
	Messages_.Reset();
	bGoodbye = false;
}
