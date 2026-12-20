// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptWorld.h"

#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwScript.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "MwLog.h"
#include "World/MwActivatableComponent.h"
#include "World/MwCell.h"
#include "World/MwScriptProfile.h"
#include "World/MwSound.h"
#include "World/MwWorldState.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "World/MwWorldSubsystem.h"

/* The frame world of step 25 portion 3: MwScriptFrame::IFrameWorld over the game. The clock, the menu mode
   and the active cells come from UMwWorldSubsystem, which reads them from the pawn, the ring of cells and the
   stack of the interface; the references come from the components the loader built. The rules themselves are
   the ones of World/MwScriptFrame.cpp and of tools/tes3tool/mwinterp.py, which portion 2 checked against each
   other on a fake world - this file only says where the game keeps each of those numbers. */

// --------------------------------------------------------------------------- the frame

// Portion 4: the ids the frame world keeps are lower-cased already (the loader lower-cases the record id), so
// only a name the script wrote with a capital has to be copied. Lower-casing every lookup made one allocation
// per instruction that names a reference.
namespace
{
	bool IsLowerText(const FString& Text)
	{
		for (int32 i = 0; i < Text.Len(); ++i)
		{
			if (FChar::IsUpper(Text[i]))
			{
				return false;
			}
		}
		return true;
	}

	// The lower-cased form of a name: the text itself when it already is lower-cased, Scratch otherwise.
	const FString& LowerKey(const FString& Text, FString& Scratch)
	{
		if (!IsLowerText(Text))
		{
			Scratch = Text.ToLower();
			return Scratch;
		}
		return Text;
	}
}

void FMwScriptWorld::RebuildRefSlots() const
{
	RefSlots.Reset(FrameRefOrder.Num());
	RefById.Reset();
	for (const uint32 Id : FrameRefOrder)
	{
		if (const TUniquePtr<MwScriptFrame::FFrameRef>* Ref = FrameRefs.Find(Id))
		{
			FRefSlot Slot;
			Slot.Ref = Ref->Get();
			Slot.CellLower = Slot.Ref->Cell.ToLower();
			Slot.bActive = ActiveCells.Contains(Slot.CellLower);
			Slot.StableId = Id;
			if (const FRefExtra* Extra = RefExtra.Find(Id))
			{
				Slot.Owner = Extra->Owner;
				Slot.Comp = Extra->Comp;
				Slot.Group = Extra->Group;
				Slot.InstanceIndex = Extra->InstanceIndex;
			}
			RefSlots.Add(MoveTemp(Slot));
		}
	}
	for (int32 I = 0; I < RefSlots.Num(); ++I)
	{
		const MwScriptFrame::FFrameRef* Ref = RefSlots[I].Ref;
		SlotByRef.Add(Ref, I);
		// World::searchPtr knows a reference by its own name and by its base id; both are lower-cased here, so
		// a lookup is one hash instead of a walk over every reference with its ids lower-cased on the way.
		const FString Base = Ref->BaseId.ToLower();
		RefById.FindOrAdd(Ref->RefId.ToLower()).Add(I);
		if (Base != Ref->RefId.ToLower())
		{
			RefById.FindOrAdd(Base).Add(I);
		}
	}
	bRefSlotsDirty = false;
}

static bool ApplyBuiltScriptRotation(UPrimitiveComponent* Component, UInstancedStaticMeshComponent* Group,
	int32 InstanceIndex, const FVector& Rotation)
{
	const FQuat Turn = MwCoords::ToUeRotation(Rotation);
	if (Component != nullptr)
	{
		Component->SetWorldRotation(Turn);
		/* The collider of a scripted reference (the box of an activatable, AMwCell::AddActivatable) hangs on the
		   cell root and not on the mesh, so the turn above leaves it standing where the cell record placed it:
		   the mesh of a scripted activator (the bar door of the Suran apothecary, ref262987) turned to 105.6
		   degrees and the box that blocks the pawn and answers the look ray stayed at the closed angle, so the
		   player still walked into a door that looked open - and the same happens to the rotation a save
		   restores, because the restore comes through this function too. The box is built Movable for a scripted
		   reference, so its body follows; the offset of the box from the pivot of the mesh is carried from the
		   angle the two currently share (the box mirrors the mesh since the cell built them both) into the new
		   angle, which keeps the box where the pivot-relative geometry says it is under any turn. */
		if (const UMwActivatableComponent* Item = Cast<UMwActivatableComponent>(Component))
		{
			if (UMwActivatableBoxComponent* Box = Item->Box.Get())
			{
				const FVector Pivot = Component->GetComponentLocation();
				const FVector Offset = Box->GetComponentLocation() - Pivot;
				const FVector Turned = Turn.RotateVector(Box->GetComponentQuat().Inverse().RotateVector(Offset));
				Box->SetWorldLocation(Pivot + Turned);
				Box->SetWorldRotation(Turn);
			}
		}
		return true;
	}
	FTransform Place;
	if (Group == nullptr || InstanceIndex < 0 || !Group->GetInstanceTransform(InstanceIndex, Place, false))
	{
		return false;
	}
	Place.SetRotation(Turn);
	return Group->UpdateInstanceTransform(InstanceIndex, Place, false, false, true);
}

void FMwScriptWorld::BeginFrame(const FMwFrameClock& Clock, const TArray<FMwScriptRefDesc>& Refs)
{
	FrameNo = Clock.Frame;
	FrameSecs = Clock.DeltaSeconds;
	bMenuMode = Clock.bMenuMode;
	bCellChanged = Clock.bCellChanged;
	PlayerPosMw = Clock.PlayerPosMw;
	PlayerCell = Clock.PlayerCell;
	PlayerCellName = Clock.PlayerCellName;
	ActiveCells = Clock.ActiveCells;
	// The action log of the frame world is for the frame; the state of the world keeps what matters.
	Log.Reset();

	TSet<uint32> Seen;
	Seen.Reserve(Refs.Num());
	for (const FMwScriptRefDesc& Desc : Refs)
	{
		Seen.Add(Desc.StableId);
		// What of the cell shows this reference (portion 4c: its sound and its angle need it).
		FRefExtra& Extra = RefExtra.FindOrAdd(Desc.StableId);
		const bool bHandleChanged = Extra.Owner != Desc.Owner || Extra.Comp.Get() != Desc.Live.Get()
			|| Extra.Group.Get() != Desc.Group.Get() || Extra.InstanceIndex != Desc.InstanceIndex;
		Extra.Owner = Desc.Owner;
		Extra.Comp = Desc.Live;
		Extra.Group = Desc.Group;
		Extra.InstanceIndex = Desc.InstanceIndex;
		FVector Rotation = Desc.RotMw;
		if (bHandleChanged && !StoredRefRotations.IsEmpty() && Desc.RefNum != 0
			&& !Content.Npcs.Contains(Desc.BaseId) && !Content.Creatures.Contains(Desc.BaseId))
		{
			const AMwCell* Cell = Cast<AMwCell>(Desc.Owner.Get());
			const FString PhysicalCell = Cell != nullptr ? Cell->CellKey() : Desc.CellKey;
			if (const auto* CellRotations = StoredRefRotations.Find(PhysicalCell.ToLower()))
			{
				const MwSave::FScriptRefState* Saved = CellRotations->Find(Desc.RefNum);
				if (Saved != nullptr && Saved->Id.Equals(Desc.BaseId, ESearchCase::IgnoreCase)
					&& ApplyBuiltScriptRotation(Extra.Comp.Get(), Extra.Group.Get(), Extra.InstanceIndex, Saved->Rot))
				{
					Rotation = Saved->Rot;
				}
			}
		}
		/* Step 26 portion 2: the slot keeps a copy of that handle, so a reference whose instance came back (the
		   `Enable` of a record that was hidden when its cell was built) asks for the slots again. Only the frame
		   of a change pays; the handle of a built component does not move while the cell stays loaded. */
		if (bHandleChanged && FrameRefs.Contains(Desc.StableId))
		{
			bRefSlotsDirty = true;
		}
		if (TUniquePtr<MwScriptFrame::FFrameRef>* Known = FrameRefs.Find(Desc.StableId))
		{
			// The cell is still loaded: the instance, the flags and the locals stay where they are. A built
			// actor may have been grounded or turned, so its place comes from the component again.
			MwScriptFrame::FFrameRef* Ref = Known->Get();
			Ref->Pos = Desc.PosMw;
			Ref->Rot = Rotation;
			Ref->bDisabled = State.IsDisabled(Desc.BaseId);
			/* The locals of a reference are also written outside the frame: a result script of a conversation takes
			   the locals of the script of the actor (DialogueManager::compile, mwscript_dialogueextensions.cpp) and
			   writes them to UMwWorldState, which is what the next conversation reads back - `set state to -1` in the
			   answer of Fargoth. The state is the truth, so the instance takes those values again at the start of
			   the frame; after a frame the two are the same, because RunFrame commits them. The read is not worth
			   gating: it costs a hundredth of a millisecond a frame, and a gate that misses one writer lets a script
			   write the old number back over the answer of a conversation. */
			{
				MwScriptProfile::FScope Scope(MwScriptProfile::Slot_SyncLocals);
				SyncLocals(*Ref);
			}
			continue;
		}
		TUniquePtr<MwScriptFrame::FFrameRef> Ref = MakeUnique<MwScriptFrame::FFrameRef>();
		Ref->BaseId = Desc.BaseId;
		// World::searchPtr: a placed reference is named by its base id; an explicit ref id would win.
		Ref->RefId = Desc.BaseId;
		Ref->Cell = Desc.CellKey;
		Ref->Script = Desc.Script;
		Ref->Pos = Desc.PosMw;
		Ref->Rot = Rotation;
		Ref->StartPos = Desc.bHasStart ? Desc.StartPosMw : Desc.PosMw;
		Ref->StartRot = Desc.bHasStart ? Desc.StartRotMw : Desc.RotMw;
		Ref->bDisabled = State.IsDisabled(Desc.BaseId);
		/* The combat death of the reference (runtime combat): UMwWorldState::ConsumeActorCombatDeath keys its
		   pending notification by the cell key, the reference number and the base id. The cell key is the one the
		   colliders and the state use - the interior file inside (AMwCell::CellKey), "x,y" outside - which is not
		   always the interior name the frame index uses, so the owner cell is asked when it is one. */
		Ref->CombatRefNum = Desc.RefNum;
		if (const AMwCell* Cell = Cast<AMwCell>(Desc.Owner.Get()))
		{
			Ref->CombatCellKey = Cell->CellKey();
		}
		else
		{
			Ref->CombatCellKey = Desc.CellKey;
		}
		// RefData::mLocals: the locals the SCPT declares, and the values that reference wrote before
		// (UMwWorldState keeps them per reference id since step 23).
		Ref->Instance = MakeInstance(Desc.BaseId, DeclaredFor(Desc.Script), Desc.Script);
		MwScriptFrame::FFrameRef* Ptr = Ref.Get();
		FrameRefs.Add(Desc.StableId, MoveTemp(Ref));
		FrameRefOrder.Add(Desc.StableId);
		bRefSlotsDirty = true;
		UE_LOG(LogMw, Verbose, TEXT("script: %s of %s runs %s"), *Ptr->BaseId, *Ptr->Cell, *Ptr->Script);
	}

	// A cell the loader dropped: its references stop running, their locals stay in the state of the world.
	for (int32 I = FrameRefOrder.Num() - 1; I >= 0; --I)
	{
		const uint32 Id = FrameRefOrder[I];
		if (Seen.Contains(Id))
		{
			continue;
		}
		if (const TUniquePtr<MwScriptFrame::FFrameRef>* Ref = FrameRefs.Find(Id))
		{
			CommitLocals((*Ref)->BaseId, (*Ref)->Instance, true);
		}
		// A reference whose cell is gone stops the loop its script started (SoundManager::stopSound(cell)).
		StopRefSounds(Id);
		FrameRefs.Remove(Id);
		RefExtra.Remove(Id);
		FrameRefOrder.RemoveAt(I);
		bRefSlotsDirty = true;
	}

	// Which slots stand in an active cell: once per reference per frame, not once per script that asks.
	if (bRefSlotsDirty)
	{
		RebuildRefSlots();
	}
	for (FRefSlot& Slot : RefSlots)
	{
		Slot.bActive = ActiveCells.Contains(Slot.CellLower);
	}
	/* A loop sound plays until `StopSound`, until the reference leaves the active cells or until it is disabled
	   (World::isCellActive keeps the scripts of the active cells only, and World::disable takes the reference out
	   of the scene: what is not there has nothing to sound from). The map is empty in a frame without script
	   sounds, so this costs nothing until a script has started one. */
	if (ScriptSounds.Num() > 0)
	{
		for (const FRefSlot& Slot : RefSlots)
		{
			if (!Slot.bActive || Slot.Ref->bDisabled)
			{
				StopRefSounds(Slot.StableId);
			}
		}
	}
}

MwScriptFrame::FFrameReport FMwScriptWorld::RunFrame(int32 MaxSteps)
{
	const MwScriptFrame::FFrameReport Report = MwScriptFrame::RunFrame(*this, MaxSteps);
	/* The locals go back to the state of the world after every frame: a conversation reads them through
	   UMwWorldState (Context.ActorLocals), and so would a save. The instance keeps them too, with their types. */
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_CommitLocals);
		for (const FRefSlot& Slot : RefSlots)
		{
			CommitLocals(Slot.Ref->BaseId, Slot.Ref->Instance, true);
		}
	}
	return Report;
}

void FMwScriptWorld::RunPlayerEquipmentScripts(MwScriptFrame::FFrameReport& Report)
{
	/* The equipment scripts of the gear the player owns (runtime step 45, -MWCombatPilot). OpenMW runs the
	   `onpcequip` of an item script when the item enters or leaves the inventory; the equip and unequip itself
	   sets the script local (UMwWorldState::SetOnPcEquip), and this runs the script body over the player so the
	   gear's own effects happen. The ids are not hardcoded: the snapshot is the player's store, the script is
	   the SCPT the load order maps the item id to (FMwContent::Scripts), and the slice is limited to the scripts
	   that declare `onpcequip`.

	   The snapshot matters: a script of one item may take or drop another (RemoveItem, AddItem), and the run of
	   a script must not walk a store it is writing. An id a previous script of this loop removed is skipped. */
	TArray<FString> Possessed;
	for (const UMwWorldState::FSlot& Slot : State.Slots())
	{
		if (Slot.Count > 0)
		{
			Possessed.Add(Slot.Id);
		}
	}
	for (const FString& Id : Possessed)
	{
		// Still possessed: a script earlier in this loop may have taken the last stack.
		if (State.Count(Id) <= 0)
		{
			continue;
		}
		const FString* ScriptName = Content.Scripts.Find(Id.ToLower());
		if (ScriptName == nullptr)
		{
			continue;
		}
		const TMap<FString, TCHAR>* Declared = DeclaredFor(*ScriptName);
		if (Declared == nullptr || !Declared->Contains(TEXT("onpcequip")))
		{
			// Not a gear script: this slice runs the equipment scripts only.
			continue;
		}
		/* The instance keeps the locals the state already holds for that id - the `onpcequip` value the equip
		   wrote, and anything the script left before - exactly as MakeInstance does for a reference. The run is
		   on this live frame world, so MenuMode and the player attributes answer as they do in a frame. */
		MwScriptRunner::FScriptInstance Instance = MakeInstance(Id, Declared, *ScriptName);
		const MwScriptFrame::FScriptRun Run = MwScriptFrame::RunScript(*this, *ScriptName, Instance, Id);
		CommitLocals(Id, Instance, true);
		// The run joins the report of the frame the way the frame loop merges its own runs.
		Report.Local.Add(Run);
		Report.Steps += Run.Steps;
		for (const TPair<FString, int32>& Pair : Run.Unsupported)
		{
			Report.Unsupported.FindOrAdd(Pair.Key) += Pair.Value;
		}
		for (const FString& Cause : Run.Errors)
		{
			Report.Errors.Add(Cause);
		}
	}
}

void FMwScriptWorld::AddStartup()
{
	/* GlobalScripts::addStartup (mwscript_globalscripts.cpp:200-215): `main` always, then every SSCR record of
	   the load order. Morrowind.esm has no SSCR record; Tribunal.esm starts TribunalMain, MarkTRStartScript and
	   TribFabAttackCheck, Bloodmoon.esm BMStartUpScript (runtime step 29). */
	StartScript(TEXT("Main"), FString(TEXT("player")));
	for (const TPair<FString, FString>& Script : Content.StartScripts)
	{
		UE_LOG(LogMw, Display, TEXT("start: start script %s (%s)"), *Script.Key, *Script.Value);
		StartScript(Script.Key, FString(TEXT("player")));
	}
	UE_LOG(LogMw, Display, TEXT("scripts: %d global scripts running at the start"), RunningGlobalScripts());
}

void FMwScriptWorld::ResetGlobalScripts()
{
	StoredRefRotations.Reset();
	/* GlobalScripts::mScripts of a new game. A script that a conversation, a quest or a frame started after the
	   save is not part of it: its description, the target StartScript named and the values its locals hold have to
	   go with it. StartScript makes the instance of a script it has never seen from the declarations of its SCPT
	   record, so AddStartup after this gives every startup script the locals a new game has (spec 6.2 point 3).
	   The parsed trees (Trees) and the declared locals (DeclaredLocals) stay: they are content, not state. The
	   sounds and the say of a frame reference belong to the cells the load builds again, not to the scripts. */
	const int32 Descriptions = GlobalDescs.Num();
	GlobalDescs.Reset();
	PendingActivate.Reset();
	UE_LOG(LogMw, Display, TEXT("scripts: %d global script descriptions cleared, the world is back to a new game"),
		Descriptions);
}

int32 FMwScriptWorld::RunningGlobalScripts() const
{
	int32 Running = 0;
	for (const TPair<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>>& Pair : GlobalDescs)
	{
		if (Pair.Value->bRunning)
		{
			++Running;
		}
	}
	return Running;
}

// --------------------------------------------------------------------------- the activation flags

bool FMwScriptWorld::PressActivate(const FString& RefName)
{
	// World::activate (mwworld_worldimp.cpp:3831-3841): the default action runs when RefData::activate says so.
	MwScriptFrame::FFrameRef* Ref = FindRef(RefName);
	return Ref == nullptr ? true : Ref->Activate();
}

bool FMwScriptWorld::ActivateByScript(const FString& RefName)
{
	// OpActivate (mwscript_miscextensions.cpp:276-288) gates the action it runs on activateByScript.
	MwScriptFrame::FFrameRef* Ref = FindRef(RefName);
	return Ref == nullptr ? false : Ref->ActivateByScript();
}

bool FMwScriptWorld::ConsumeActorDeath(const MwScriptFrame::FFrameRef& Ref)
{
	// OpOnDeath (mwscript_statsextensions.cpp): the pending combat death of the reference, read and cleared -
	// true exactly once per killing hit, false afterwards. The state holds the notification per cell key, the
	// reference number and the base id.
	return State.ConsumeActorCombatDeath(Ref.CombatCellKey, Ref.CombatRefNum, Ref.BaseId);
}

bool FMwScriptWorld::ConsumeActorHit(const MwScriptFrame::FFrameRef& Ref, const FString& WeaponId)
{
	// OpHitOnMe (mwscript_statsextensions.cpp): the last-hit item of the reference, read and cleared - true
	// exactly once per hit of the weapon, false afterwards. The state holds the item per cell key, the
	// reference number and the base id.
	return State.ConsumeActorCombatHit(Ref.CombatCellKey, Ref.CombatRefNum, Ref.BaseId, WeaponId);
}

bool FMwScriptWorld::PlacedActorStat(const MwScriptFrame::FFrameRef& Ref, const FString& Stat, EMwStatOp Op,
									 float Input, float& Out)
{
	// Runtime combat: the stat of one placed reference, over the stats UMwWorldState::ScriptPlacedActorStat
	// keeps per cell key, reference number and base id - the very numbers the combat hit wrote, so a local
	// script of a hit actor (health, protection) observes the real hit.
	return State.ScriptPlacedActorStat(Content, Ref.CombatCellKey, Ref.CombatRefNum, Ref.BaseId, Stat, Op,
										Input, Out);
}

bool FMwScriptWorld::PlayActorGroup(const FString& Ref, const FString& Group)
{
	static const bool bPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	UGameInstance* Instance = State.GetGameInstance();
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	return bPilot && Loader && Loader->PlayScriptActorGroup(Ref, Group);
}

void FMwScriptWorld::ActivateRequested(const FString& Ref)
{
	/* The `Activate` of a script (OpActivate, mwscript_miscextensions.cpp:276-288). OpenMW runs the action of
	   `getClass().activate(ptr, player)` there in the interpreter (interpretercontext.cpp:419-429); the game runs
	   it after the frame, because the action of Game/MwActivate.cpp destroys components and opens windows, which
	   must not happen while the interpreter walks the body. */
	PendingActivate.Add(Ref.ToLower());
}

void FMwScriptWorld::ForceGreetingRequested(const FString& Ref)
{
	/* `ForceGreeting` (OpForceGreeting, mwscript_aiextensions.cpp): OpenMW's greeting runs inside the
	   interpreter; the game opens it after the frame, through the same dialogue the player's activation opens,
	   because a conversation window must not open while the interpreter walks the body. */
	const FString Key = Ref.ToLower();
	if (!Key.IsEmpty())
	{
		PendingForceGreetings.AddUnique(Key);
	}
}

TArray<FString> FMwScriptWorld::TakePendingForceGreetings()
{
	TArray<FString> Out = MoveTemp(PendingForceGreetings);
	PendingForceGreetings.Reset();
	return Out;
}

void FMwScriptWorld::RequeueForceGreetings(const TArray<FString>& Refs)
{
	for (const FString& Ref : Refs)
	{
		const FString Key = Ref.ToLower();
		if (!Key.IsEmpty())
		{
			PendingForceGreetings.AddUnique(Key);
		}
	}
}

TArray<FString> FMwScriptWorld::TakePendingActivations()
{
	TArray<FString> Out = MoveTemp(PendingActivate);
	PendingActivate.Reset();
	return Out;
}

// --------------------------------------------------------------------------- the references

void FMwScriptWorld::ActiveRefs(TArray<MwScriptFrame::FFrameRef*>& OutRefs)
{
	/* The references of the active cells, in the order they were first seen. A disabled reference keeps its
	   script: World::disable (mwworld_worldimp.cpp:872-899) only takes it out of the scene. */
	for (const FRefSlot& Slot : RefSlots)
	{
		if (Slot.bActive)
		{
			OutRefs.Add(Slot.Ref);
		}
	}
}

MwScriptFrame::FFrameRef* FMwScriptWorld::FindRef(const FString& Name)
{
	MwScriptProfile::FScope Scope(MwScriptProfile::Slot_FindRef);
	int32 Slot = INDEX_NONE;
	if (!SlotOf(Name, Slot))
	{
		return nullptr;
	}
	return RefSlots[Slot].Ref;
}

bool FMwScriptWorld::SlotOf(const FString& Name, int32& OutSlot) const
{
	/* World::searchPtr (mwworld_worldimp.cpp:699-724): the reference's own name, else its base id, and only in
	   the active cells unless the caller asks for more. "player" is not a reference. Portion 4: the slots of that
	   id are looked up in one hash instead of walking every reference and lower-casing its two ids on the way;
	   the slots keep the order of the references, so the first active one and then the first inactive one is
	   still the reference the walk answered with. */
	FString Scratch;
	const FString& Key = LowerKey(Name, Scratch);
	if (Key.IsEmpty() || Key == TEXT("player"))
	{
		return false;
	}
	if (bRefSlotsDirty)
	{
		RebuildRefSlots();
	}
	const TArray<int32>* Slots = RefById.Find(Key);
	if (Slots == nullptr)
	{
		return false;
	}
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (const int32 Index : *Slots)
		{
			if (RefSlots[Index].bActive == (Pass == 0))
			{
				OutSlot = Index;
				return true;
			}
		}
	}
	return false;
}

bool FMwScriptWorld::DistanceFrom(const FString& Ref, const FString& Other, double& OutDistance, const MwScriptFrame::FFrameRef* PlacedRef) const
{
	/* OpGetDistance: OpenMW subtracts the half extents of the two collision boxes; the model has none, so this
	   is the plain distance of the two positions, in Morrowind units ("player" is the player). */
	FVector Here = PlacedRef ? PlacedRef->Pos : FVector::ZeroVector;
	if (PlacedRef && PlacedRef->CombatRefNum != 0)
	{
		/* PlacedRef->Pos is the spawn position from the cell record; a follower that moved has walked away from
		   it. When the frame reference matches a following actor record - same RefNum, base id and cell, all
		   compared case-insensitively - the live position from the record replaces the spawn position; every
		   other reference keeps the position it was placed with. */
		for (const FMwActorFollow& Follow : State.ActorFollowRecords())
		{
			if (Follow.bFollowing && Follow.RefNum == PlacedRef->CombatRefNum
				&& Follow.BaseId.Equals(PlacedRef->BaseId, ESearchCase::IgnoreCase)
				&& Follow.CurrentCell.Equals(PlacedRef->CombatCellKey, ESearchCase::IgnoreCase))
			{
				Here = Follow.CurrentPosMw;
				break;
			}
		}
	}
	FVector There;
	if ((!PlacedRef && !PositionOf(Ref, Here)) || !PositionOf(Other, There))
	{
		return false;
	}
	OutDistance = FVector::Dist(Here, There);
	return true;
}

bool FMwScriptWorld::PositionOf(const FString& Name, FVector& OutPos) const
{
	MwScriptProfile::FScope Scope(MwScriptProfile::Slot_FindRef);
	FString Scratch;
	const FString& Key = LowerKey(Name, Scratch);
	if (Key.IsEmpty() || Key == TEXT("player"))
	{
		OutPos = PlayerPosMw;
		return true;
	}
	if (bRefSlotsDirty)
	{
		RebuildRefSlots();
	}
	if (const TArray<int32>* Slots = RefById.Find(Key))
	{
		// The first reference of that id, active or not - the order of the walk, not a choice of the model.
		for (const int32 Index : *Slots)
		{
			OutPos = RefSlots[Index].Ref->Pos;
			return true;
		}
	}
	return false;
}

// --------------------------------------------------------------------------- the sounds

/* The sound system of step 12 (World/MwSound.h): the sounds of the region, the doors and the footsteps already
   play through it, and decision 4 of the design puts the sounds of a script through it the same way. It is asked
   for every time and not kept: it is a game instance subsystem, and a frame world does not outlive one. */
UMwSoundSubsystem* FMwScriptWorld::Sounds() const
{
	UWorld* World = State.GetWorld();
	UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UMwSoundSubsystem>() : nullptr;
}

void FMwScriptWorld::StopRefSounds(uint32 StableId)
{
	if (UMwSoundSubsystem* System = Sounds())
	{
		if (TMap<FString, FScriptSound>* Started = ScriptSounds.Find(StableId))
		{
			TArray<int32> Handles;
			for (const TPair<FString, FScriptSound>& Pair : *Started)
			{
				Handles.Add(Pair.Value.Handle);
			}
			for (const int32 Handle : Handles)
			{
				System->Stop(Handle);
			}
		}
	}
	ScriptSounds.Remove(StableId);
}

bool FMwScriptWorld::SoundPlaying(const FString& Ref, const FString& Sound) const
{
	/* SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715): the sound buffer of that reference among the
	   sounds that really play - here the handle the script started, asked of the sound system. */
	int32 Slot = INDEX_NONE;
	if (!SlotOf(Ref, Slot))
	{
		return false;
	}
	const TMap<FString, FScriptSound>* Started = ScriptSounds.Find(RefSlots[Slot].StableId);
	const FScriptSound* Playing = Started != nullptr ? Started->Find(Sound.ToLower()) : nullptr;
	const UMwSoundSubsystem* System = Sounds();
	return Playing != nullptr && System != nullptr && System->IsPlaying(Playing->Handle);
}

void FMwScriptWorld::PlaySound(const FString& Ref, const FString& Sound, bool bLoop, double Volume,
							   double Pitch)
{
	/* Decision 4 of the design: the sound goes through the sound system of step 12, which reads the SOUN record of
	   that id - its file, its volume and its ranges (UMwSoundSubsystem::Load) - and multiplies the volume of the
	   record by the argument of the script, as OpenMW's playSound3D does with `volume * sfx->getVolume()` and
	   `params.mPitch = pitch` (soundmanagerimp.cpp:522-578). The 3D form plays at the reference; the loop plays
	   until StopSound, until the reference leaves the active cells or until it is disabled (BeginFrame), and the
	   sound system ends it with its owner - the cell that built the reference - when that cell unloads
	   (SoundManager::stopSound(cell), soundmanagerimp.cpp:664-686). */
	const FString Key = Ref.ToLower();
	if (WantsNotes())
	{
		Note(TEXT("sound_play"), { MwScriptRunner::Field(TEXT("ref"), Key),
			MwScriptRunner::Field(TEXT("sound"), Sound.ToLower()),
			MwScriptRunner::Field(TEXT("loop"), static_cast<int64>(bLoop ? 1 : 0)),
			MwScriptRunner::Field(TEXT("volume"), MwScriptRunner::FValue(Volume)),
			MwScriptRunner::Field(TEXT("pitch"), MwScriptRunner::FValue(Pitch)) });
	}
	int32 Slot = INDEX_NONE;
	UMwSoundSubsystem* System = Sounds();
	if (System == nullptr || Sound.IsEmpty() || !SlotOf(Key, Slot))
	{
		return;
	}
	const FRefSlot& Place = RefSlots[Slot];
	/* "Only one copy of given sound can be played at time on ptr, so stop previous copy"
	   (soundmanagerimp.cpp:539). */
	if (TMap<FString, FScriptSound>* Started = ScriptSounds.Find(Place.StableId))
	{
		if (const FScriptSound* Again = Started->Find(Sound.ToLower()))
		{
			System->Stop(Again->Handle);
		}
	}
	const int32 Handle = System->PlayAt(Place.Owner.Get(), MwCoords::ToUePosition(Place.Ref->Pos),
		Sound, Volume, bLoop, 0.0, Pitch);
	if (Handle != 0)
	{
		FScriptSound Started;
		Started.Handle = Handle;
		Started.bLoop = bLoop;
		ScriptSounds.FindOrAdd(Place.StableId).Add(Sound.ToLower(), Started);
	}
}

void FMwScriptWorld::StopSound(const FString& Ref, const FString& Sound)
{
	const FString Key = Ref.ToLower();
	if (WantsNotes())
	{
		Note(TEXT("sound_stop"), { MwScriptRunner::Field(TEXT("ref"), Key),
			MwScriptRunner::Field(TEXT("sound"), Sound.ToLower()) });
	}
	int32 Slot = INDEX_NONE;
	UMwSoundSubsystem* System = Sounds();
	if (System == nullptr || !SlotOf(Key, Slot))
	{
		return;
	}
	TMap<FString, FScriptSound>* Started = ScriptSounds.Find(RefSlots[Slot].StableId);
	if (Started == nullptr)
	{
		return;
	}
	// `StopSound` without a sound id stops every sound of the reference (SoundManager::stopSound3D(ptr), :648).
	TArray<FString> Keys;
	if (Sound.IsEmpty())
	{
		Started->GetKeys(Keys);
	}
	else
	{
		Keys.Add(Sound.ToLower());
	}
	for (const FString& SoundKey : Keys)
	{
		if (const FScriptSound* Playing = Started->Find(SoundKey))
		{
			System->Stop(Playing->Handle);
			Started->Remove(SoundKey);
		}
	}
}

void FMwScriptWorld::SayAt(const FString& Ref, const FString& File, const FString& Text)
{
	/* SoundManager::say (soundmanagerimp.cpp:359-377): the voice file under Sound/ is streamed at the actor, the
	   copy that was saying to that actor is stopped first, and the text is what the dialogue window shows. There
	   is no subtitle window yet, so the text goes to the log. */
	int32 Slot = INDEX_NONE;
	UMwSoundSubsystem* System = Sounds();
	if (System == nullptr || File.IsEmpty() || !SlotOf(Ref, Slot))
	{
		return;
	}
	const FRefSlot& Place = RefSlots[Slot];
	if (const int32* Previous = SaySounds.Find(Place.StableId))
	{
		System->Stop(*Previous);
	}
	const int32 Handle = System->PlayVoice(Place.Owner.Get(), MwCoords::ToUePosition(Place.Ref->Pos), File);
	if (Handle != 0)
	{
		SaySounds.Add(Place.StableId, Handle);
	}
	if (!Text.IsEmpty())
	{
		UE_LOG(LogMw, Display, TEXT("script say %s: %s"), *Ref, *Text);
	}
}

bool FMwScriptWorld::WantsSayDone(const FString& Ref) const
{
	int32 Slot = INDEX_NONE;
	return SlotOf(Ref, Slot) && SaySounds.Contains(RefSlots[Slot].StableId) && Sounds() != nullptr;
}

int32 FMwScriptWorld::SayDone(const FString& Ref) const
{
	// SoundManager::sayDone (:406-416): true when nothing is saying at that reference any more.
	int32 Slot = INDEX_NONE;
	const UMwSoundSubsystem* System = Sounds();
	if (System == nullptr || !SlotOf(Ref, Slot))
	{
		return 1;
	}
	const int32* Handle = SaySounds.Find(RefSlots[Slot].StableId);
	return Handle != nullptr && System->IsPlaying(*Handle) ? 0 : 1;
}

// --------------------------------------------------------------------------- the angle of a reference

void FMwScriptWorld::ApplyRotate(MwScriptFrame::FFrameRef& Ref, int32 Axis, double Angle)
{
	/* OpenMW's OpRotate turns the reference by `value * duration` - the argument of Rotate is degrees a second,
	   which is what the swing of SignRotate (2, then -2, then 2) measures out over the seconds of its timer. The
	   implementation itself is not in the vendored copy (transformationextensions.cpp is a 404); the script and
	   the width of the swing say what it does, and the frame time is GetSecondsPassed (getFrameDuration). */
	ApplySetAngle(Ref, Axis, Ref.Rot[Axis] + Angle * FrameSecs);
}

void FMwScriptWorld::ApplySetAngle(MwScriptFrame::FFrameRef& Ref, int32 Axis, double Angle)
{
	/* The three degrees are the rot of ESM::Position of the reference; the built thing that shows the reference
	   turns with them (MwCoords::ToUeRotation, the same helper the loader placed it with). A reference of shared
	   geometry - a sign, a plank: one instance of a mesh group, no component of its own - has its instance
	   transform written again. */
	Ref.Rot[Axis] = Angle;
	const int32* SlotIndex = SlotByRef.Find(&Ref);
	if (SlotIndex == nullptr)
	{
		return;
	}
	const FRefSlot& Slot = RefSlots[*SlotIndex];
	if (!ApplyBuiltScriptRotation(Slot.Comp.Get(), Slot.Group.Get(), Slot.InstanceIndex, Ref.Rot)
		|| Ref.CombatRefNum == 0 || Ref.CombatCellKey.IsEmpty() || Ref.BaseId.IsEmpty()
		|| Ref.Rot.ContainsNaN() || Content.Npcs.Contains(Ref.BaseId) || Content.Creatures.Contains(Ref.BaseId))
	{
		return;
	}
	const FString CellKey = Ref.CombatCellKey.ToLower();
	if (MwCoords::ToUeRotation(Ref.Rot).Equals(MwCoords::ToUeRotation(Ref.StartRot), 1.e-5))
	{
		if (auto* CellRotations = StoredRefRotations.Find(CellKey))
		{
			CellRotations->Remove(Ref.CombatRefNum);
			if (CellRotations->IsEmpty())
			{
				StoredRefRotations.Remove(CellKey);
			}
		}
		return;
	}
	MwSave::FScriptRefState& Saved = StoredRefRotations.FindOrAdd(CellKey).FindOrAdd(Ref.CombatRefNum);
	Saved.Cell = CellKey;
	Saved.RefNum = Ref.CombatRefNum;
	Saved.Id = Ref.BaseId;
	Saved.Pos = Ref.Pos;
	Saved.Rot = Ref.Rot;
}

// --------------------------------------------------------------------------- the global scripts

bool FMwScriptWorld::HasScriptRecord(const FString& Name) const
{
	return Content.ScriptSources.Contains(Name.ToLower());
}

void FMwScriptWorld::StartScript(const FString& Name, const FString& Target)
{
	// GlobalScripts::addScript (mwscript_globalscripts.cpp:138-165).
	const FString Key = Name.ToLower();
	const bool bKnown = HasScriptRecord(Key);
	Note(TEXT("start_script"), { MwScriptRunner::Field(TEXT("name"), Key),
		MwScriptRunner::Field(TEXT("target"), (Target.IsEmpty() ? FString(TEXT("player")) : Target).ToLower()),
		MwScriptRunner::Field(TEXT("known"), static_cast<int64>(bKnown ? 1 : 0)) });
	if (!bKnown)
	{
		// "Failed to add global script ...: script record not found" (the same function, :155).
		return;
	}
	if (const TUniquePtr<MwScriptFrame::FGlobalScriptDesc>* Found = GlobalDescs.Find(Key))
	{
		MwScriptFrame::FGlobalScriptDesc* Desc = Found->Get();
		if (!Desc->bRunning)
		{
			Desc->bRunning = true;
			Desc->Target = Target.ToLower();
		}
		return;
	}
	TUniquePtr<MwScriptFrame::FGlobalScriptDesc> Desc = MakeUnique<MwScriptFrame::FGlobalScriptDesc>();
	Desc->Name = Key;
	Desc->Target = Target.ToLower();
	/* GlobalScriptDesc::mLocals.configure(*script) of mwscript_globalscripts.cpp:160: the locals of the record
	   exist from the moment the script is added, not from the moment it first runs. Without it a save made before
	   the first frame of a script writes no locals and a load writes the declared ones, and the two texts of the
	   same world differ. */
	Desc->Instance = NewInstance(Key);
	GlobalDescs.Add(Key, MoveTemp(Desc));
}

void FMwScriptWorld::StopScript(const FString& Name)
{
	// GlobalScripts::removeScript (167-173): the description and its locals stay.
	const FString Key = Name.ToLower();
	MwScriptFrame::FGlobalScriptDesc* Desc = GlobalDescs.Contains(Key) ? GlobalDescs[Key].Get() : nullptr;
	Note(TEXT("stop_script"), { MwScriptRunner::Field(TEXT("name"), Key),
		MwScriptRunner::Field(TEXT("found"), static_cast<int64>(Desc != nullptr ? 1 : 0)) });
	if (Desc != nullptr)
	{
		Desc->bRunning = false;
	}
}

bool FMwScriptWorld::ScriptRunning(const FString& Name) const
{
	// GlobalScripts::isRunning (175-183).
	const TUniquePtr<MwScriptFrame::FGlobalScriptDesc>* Found = GlobalDescs.Find(Name.ToLower());
	return Found != nullptr && (*Found)->bRunning;
}

bool FMwScriptWorld::IsGlobalScriptRunning(const FString& Name) const
{
	return ScriptRunning(Name);
}

void FMwScriptWorld::CaptureRefRotations(TArray<MwSave::FScriptRefState>& Out) const
{
	Out.Reset();
	for (const auto& Cell : StoredRefRotations)
	{
		for (const auto& Reference : Cell.Value)
		{
			Out.Add(Reference.Value);
		}
	}
	Out.Sort([](const MwSave::FScriptRefState& A, const MwSave::FScriptRefState& B)
	{
		return A.Cell == B.Cell ? A.RefNum < B.RefNum : A.Cell < B.Cell;
	});
}

void FMwScriptWorld::RestoreRefRotations(const TArray<MwSave::FScriptRefState>& In)
{
	StoredRefRotations.Reset();
	for (const MwSave::FScriptRefState& Ref : In)
	{
		if (Ref.RefNum != 0 && !Ref.Cell.IsEmpty() && !Ref.Id.IsEmpty() && !Ref.Rot.ContainsNaN())
		{
			StoredRefRotations.FindOrAdd(Ref.Cell.ToLower()).Add(Ref.RefNum, Ref);
		}
	}
}

void FMwScriptWorld::RunningGlobalScriptsSnapshot(TArray<FMwGlobalScriptSave>& Out) const
{
	Out.Reset();
	/* The same order as GlobalScriptList: the byte order of the lower-cased name, which is the order of
	   GlobalScripts::run and the order two captures of one state must agree on. */
	TArray<FString> Keys;
	for (const TPair<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>>& Pair : GlobalDescs)
	{
		if (Pair.Value.IsValid() && Pair.Value->bRunning)
		{
			Keys.Add(Pair.Key);
		}
	}
	Keys.Sort();
	for (const FString& Key : Keys)
	{
		const MwScriptFrame::FGlobalScriptDesc& Desc = *GlobalDescs[Key];
		FMwGlobalScriptSave Save;
		Save.Name = Desc.Name;
		Save.Target = Desc.Target;
		TArray<FString> Names;
		for (const TPair<FString, MwScriptRunner::FValue>& Local : Desc.Instance.GetValues())
		{
			Names.Add(Local.Key);
		}
		Names.Sort();
		for (const FString& Name : Names)
		{
			const MwScriptRunner::FValue& Value = Desc.Instance.GetValues()[Name];
			// An integer local keeps its integer; a float local keeps its double. Both are written as one number.
			Save.Locals.Add(TPair<FString, double>(Name, Value.bIntValue ? static_cast<double>(Value.Int) : Value.Float));
		}
		Out.Add(MoveTemp(Save));
	}
}

bool FMwScriptWorld::HasGlobalScript(const FString& Name) const
{
	return HasScriptRecord(Name.ToLower());
}

bool FMwScriptWorld::RestoreGlobalScript(const FString& Name, const FString& Target,
												const TArray<TPair<FString, double>>& Locals, FString& Error)
{
	const FString Key = Name.ToLower();
	if (Key.IsEmpty())
	{
		Error = TEXT("scripts: a global script needs a name");
		return false;
	}
	if (!HasScriptRecord(Key))
	{
		Error = FString::Printf(TEXT("scripts: the load order has no script record \"%s\": the script cannot run"), *Key);
		return false;
	}
	if (TUniquePtr<MwScriptFrame::FGlobalScriptDesc>* Found = GlobalDescs.Find(Key))
	{
		// AddStartup started it already: the same description is used, no second one is made.
		MwScriptFrame::FGlobalScriptDesc& Desc = *Found->Get();
		if (!Desc.bRunning)
		{
			Desc.bRunning = true;
			Desc.Target = Target.IsEmpty() ? FString(TEXT("player")) : Target.ToLower();
		}
		if (Desc.Instance.GetName().IsEmpty())
		{
			// RunScript makes the instance of a script that has not run yet; making it here keeps the locals of the
			// file from being replaced by the empty instance of the record.
			Desc.Instance = NewInstance(Key);
		}
		for (const TPair<FString, double>& Local : Locals)
		{
			Desc.Instance.Set(Local.Key, MwScriptRunner::FValue(Local.Value));
		}
		return true;
	}
	StartScript(Key, Target);
	if (!ScriptRunning(Key))
	{
		Error = FString::Printf(TEXT("scripts: %s did not start"), *Key);
		return false;
	}
	MwScriptFrame::FGlobalScriptDesc& Desc = *GlobalDescs[Key];
	Desc.Instance = NewInstance(Key);
	for (const TPair<FString, double>& Local : Locals)
	{
		Desc.Instance.Set(Local.Key, MwScriptRunner::FValue(Local.Value));
	}
	return true;
}

void FMwScriptWorld::GlobalScriptList(TArray<MwScriptFrame::FGlobalScriptDesc*>& OutDescs)
{
	/* GlobalScripts::run walks mScripts, a std::map keyed by the lower-cased name
	   (mwscript_globalscripts.hpp:53): the byte order of the name, not the order they started in. A UE TMap
	   walks its keys in hash order, so the keys are collected and sorted. */
	TArray<FString> Keys;
	for (const TPair<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>>& Pair : GlobalDescs)
	{
		Keys.Add(Pair.Key);
	}
	Keys.Sort();
	for (const FString& Key : Keys)
	{
		OutDescs.Add(GlobalDescs[Key].Get());
	}
}

// --------------------------------------------------------------------------- the SCPT records

void FMwScriptWorld::SyncLocals(MwScriptFrame::FFrameRef& Ref) const
{
	/* The same values MakeInstance reads, into an instance that already runs: the state of the world holds what a
	   reference wrote, and a conversation writes it between the frames (the locals of the actor of an INFO are the
	   locals of its reference, mwscript_dialogueextensions.cpp:DialogueManager::compile). Only the names the script
	   declares come over: a name the state holds for another script of that id stays out of this instance. */
	if (const TMap<FString, double>* Written = State.ScriptLocals(Ref.BaseId))
	{
		for (const TPair<FString, double>& Pair : *Written)
		{
			if (Ref.Instance.Has(Pair.Key))
			{
				Ref.Instance.Set(Pair.Key, MwScriptRunner::FValue(Pair.Value));
			}
		}
	}
}

const TMap<FString, TCHAR>* FMwScriptWorld::DeclaredFor(const FString& ScriptId) const
{
	const FString Key = ScriptId.ToLower();
	if (Key.IsEmpty())
	{
		return nullptr;
	}
	if (!DeclaredLocals.Contains(Key))
	{
		const FString* Source = Content.ScriptSources.Find(Key);
		if (Source == nullptr)
		{
			return nullptr;
		}
		DeclaredLocals.Add(Key, MwDialogue::ParseScriptLocals(*Source));
	}
	return DeclaredLocals.Find(Key);
}

bool FMwScriptWorld::ScriptTree(const FString& Name, TArray<TSharedPtr<MwScript::FNode>>& OutBody,
								FString& OutParseError)
{
	// ScriptManager::compile: the tree is parsed once and kept.
	const FString Key = Name.ToLower();
	const FString* Source = Content.ScriptSources.Find(Key);
	if (Source == nullptr)
	{
		OutParseError = TEXT("no_script_record");
		return false;
	}
	if (!Trees.Contains(Key))
	{
		FTree Tree;
		const MwScript::FParseResult Parsed = MwScript::Parse(*Source, Key, MwScript::FContext(), false,
			DeclaredFor(Key));
		if (!Parsed.Ok())
		{
			Tree.Error = Parsed.Errors.Num() > 0 ? Parsed.Errors[0].Cause : FString(TEXT("parse_error"));
		}
		else
		{
			Tree.Body = Parsed.Body;
		}
		Trees.Add(Key, MoveTemp(Tree));
	}
	const FTree& Tree = Trees[Key];
	OutBody = Tree.Body;
	OutParseError = Tree.Error;
	return Tree.Error.IsEmpty();
}

MwScriptRunner::FScriptInstance FMwScriptWorld::NewInstance(const FString& Name)
{
	// GlobalScriptDesc::mLocals.configure(*script): the locals of the record, once.
	MwScriptRunner::FScriptInstance Instance(Name.ToLower());
	if (const TMap<FString, TCHAR>* Declared = DeclaredFor(Name))
	{
		Instance.AddDeclared(*Declared);
	}
	return Instance;
}

// --------------------------------------------------------------------------- the roll and the "once" rule

int64 FMwScriptWorld::Roll(int64 Limit)
{
	// OpRandom (mwscript_miscextensions.cpp:103-119) over the deterministic roll of the reference.
	return MwScriptFrame::RollNext(RngState, Limit);
}

bool FMwScriptWorld::NoteUnsupportedOnce(const FString& Name)
{
	// Decision 4 of the design: the name is written once per world, and counted every time.
	if (OnceLogged.Contains(Name))
	{
		return false;
	}
	OnceLogged.Add(Name);
	return true;
}
