#include "Game/MwActivate.h"
#include "MwLog.h"
#include "Components/PrimitiveComponent.h"
#include "Data/MwContent.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Data/MwTooltip.h"
#include "Game/MwGameInstance.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwDoorComponent.h"
#include "World/MwWorldState.h"
#include "UI/MwUiSubsystem.h"
#include "Data/MwDialogue.h"
#include "Data/MwPlayer.h"
#include "Data/MwStats.h"
#include "World/MwDialogueSession.h"
#include "World/MwWorldSubsystem.h"

namespace
{
	// The name of the record behind a reference: the FNAM or the id, the way the class of OpenMW names it.
	FString NameOfRecord(const FMwContent& Content, const FString& BaseId)
	{
		MwTooltip::FRecord Record;
		if (MwTooltip::RecordFor(BaseId, Content, Record))
		{
			return MwTooltip::NameOf(Record);
		}
		return BaseId;
	}

	/* The line OpenMW shows when an item goes to the player: the GMST sNotifyMessage60 "%s has been added to your
	   inventory." and sNotifyMessage61 "%d %s has been added to your inventory." for a stack (the two strings of
	   Morrowind.esm; WorldController::moveItem of OpenMW reports the name of the thing and its count the same way). */
	FString AddedMessage(const FMwContent& Content, const FString& Name, int32 Count)
	{
		// The string of the record is a template with %d and %s in it, so the two are filled in by hand: UE's Printf
		// wants a literal format, and a GMST string is not one.
		const FString Template = Count > 1
			? Content.GmstText(TEXT("sNotifyMessage61"), TEXT("%d %s has been added to your inventory."))
			: Content.GmstText(TEXT("sNotifyMessage60"), TEXT("%s has been added to your inventory."));
		FString Message = Template;
		if (Count > 1)
		{
			Message = Message.Replace(TEXT("%d"), *FString::FromInt(Count));
		}
		return Message.Replace(TEXT("%s"), *Name);
	}
}

bool MwActivate(UWorld* World, const FMwLookTarget& Target, FString& OutMessage, EMwActivateSource Source)
{
	OutMessage.Reset();
	if (!World || Target.IsEmpty())
	{
		return false;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
	const FMwContent* Content = Instance ? Instance->Content.Get() : nullptr;
	UMwWorldState* State = UMwWorldState::Get(World);

	/* -MWCombatPilot (opt-in): a reference already dead does not talk; its loot opens instead. The check runs
	   before the script press and before the dispatch, so a defeated reference neither buffers OnActivate nor
	   opens a conversation. The corpse opens through UMwWorldState::OpenActorCorpse, which keeps the contents
	   under the Containers map key like a container; the window then rolls through the same cached contents.
	   Without the flag nothing changes, and a living actor never opens static dead loot. */
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (bCombatPilot && Source == EMwActivateSource::Player && State != nullptr && Content != nullptr)
	{
		if (const UMwActorColliderComponent* Actor = Target.Actor.Get())
		{
			FMwActorStats Stats;
			if (State->ActorCombatStats(*Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, Stats)
				&& Stats.Health.Current <= 0.f)
			{
				const FString Name = NameOfRecord(*Content, Actor->BaseId);
				if (State->OpenActorCorpse(Actor->CellKey, Actor->RefNum, Actor->BaseId, *Content))
				{
					if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
					{
						Ui->OpenContainer(Actor->CellKey, Actor->RefNum, Actor->BaseId);
					}
					UE_LOG(LogMw, Display, TEXT("activate: %s: dead, corpse opened"), *Actor->BaseId.ToLower());
					return true;
				}
				// The dead-actor no-conversation fallback stays: a corpse that does not open only says it is dead.
				OutMessage = FString::Printf(TEXT("%s is dead."), *Name);
				UE_LOG(LogMw, Display, TEXT("activate: %s: dead, no conversation"), *Actor->BaseId.ToLower());
				return false;
			}
		}
	}

	/* Runtime step 25 portion 3, decision 3: the key of the player goes through RefData::activate first
	   (mwworld_refdata.cpp:266-277). A reference whose script has read OnActivate once has Flag_SuppressActivate,
	   so activate() sets Flag_OnActivate and Flag_ActivationBuffered and answers false, and World::activate
	   (mwworld_worldimp.cpp:3831-3841) does not run the action of the class: the door stays shut, the item stays
	   where it is, and the script runs the action itself when it says `Activate`. A reference with no script, or
	   with a script that never reads OnActivate, answers true and keeps today's behaviour. */
	if (Source == EMwActivateSource::Player && State != nullptr)
	{
		if (FMwScriptWorld* FrameWorld = State->GetScriptFrameWorld())
		{
			FString BaseId;
			if (const UMwDoorComponent* Door = Target.Door.Get())
			{
				BaseId = Door->BaseId;
			}
			else if (const UMwActorColliderComponent* Actor = Target.Actor.Get())
			{
				BaseId = Actor->BaseId;
			}
			else if (const UMwActivatableComponent* Item = Target.Activatable.Get())
			{
				BaseId = Item->BaseId;
			}
			if (!BaseId.IsEmpty() && !FrameWorld->PressActivate(BaseId))
			{
				UE_LOG(LogMw, Display, TEXT("activate: %s: OnActivate in its script, the script runs the action"),
					*BaseId.ToLower());
				return true;
			}
		}
	}

	if (UMwDoorComponent* Door = Target.Door.Get())
	{
		// A door: as today, with the authored-key gate's sLockLevel line for the HUD when the key is missing.
		return MwUseDoor(World, Door, &OutMessage);
	}

	if (const UMwActorColliderComponent* Actor = Target.Actor.Get())
	{
		const FString Name = Content ? NameOfRecord(*Content, Actor->BaseId) : Actor->BaseId;
		UE_LOG(LogMw, Display, TEXT("activate: %s"), *Actor->Describe());
		// Runtime step 28 portion 10: a person talks, and so does a creature. OpenMW gives ActionTalk to a living
		// creature that is neither in combat nor knocked down (Creature::activate, mwclass_creature.cpp:459-462);
		// this run has no combat, so every creature it places can be talked to.
		const FMwEsmRecord* NpcRecord = Content ? Content->NpcRecords.Find(Actor->BaseId.ToLower()) : nullptr;
		const FMwEsmCreature* CreatureRecord = Content ? Content->Creatures.Find(Actor->BaseId.ToLower()) : nullptr;
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		if ((NpcRecord == nullptr && CreatureRecord == nullptr) || State == nullptr || Ui == nullptr)
		{
			UE_LOG(LogMw, Display, TEXT("activate: %s: no conversation (no record of the actor, or no world state)"), *Name);
			return false;
		}
		FString StoreError;
		const MwDialogue::FStore* Store = State->DialogueStore(*Content, StoreError);
		if (Store == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("activate: %s: no dialogue store: %s"), *Name, *StoreError);
			return false;
		}
		const MwDialogue::FNpcBrief Npc = NpcRecord != nullptr ? MwDialogue::ParseNpcBrief(*NpcRecord) : MwDialogue::FNpcBrief();
		FMwDialogueSession::FContext Context;
		Context.Store = Store;
		Context.Character = State->Player();
		// The filter's view of the player (race, class, sex, level, factions); the journal is stage 6, so empty.
		// The cell is the key of the cell for now: the exterior name of a cell (ANAM) is not looked up yet.
		Context.Player.Race = Context.Character.Race;
		Context.Player.Class = Context.Character.Class;
		Context.Player.bFemale = Context.Character.bFemale;
		Context.Player.Level = Context.Character.Level;
		// Runtime step 41: the filter reads the real skills and attributes of the player.
		MwStats::FillDialoguePlayer(State->PlayerStats(Content), Context.Player);
		/* Runtime step 28 portion 8: the cell the filter compares is the NAME of the cell (World::getCellName), not
		   the key of the actor. Outside the key is "x,y" and CellNameOf finds the name of the record or of the
		   region; inside, the key of an actor is the FILE of its cell, which the table of the world subsystem turns
		   into the name of the interior. */
		const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		const FString CellName = Loader != nullptr ? Loader->DialogueCellName(Actor->CellKey) : Actor->CellKey;
		Context.Player.Cell = CellName;
		if (Loader)
		{
			Context.PlayerCellOverride = Loader->OneWorldDialoguePlayerCell();
		}
		/* The factions of the player (Function_FactionRank, Function_SameFaction of filter.cpp). The character of
		   config/player.json is the **start** value: it seeds the state once, and after a result script of
		   roadmap stage 5 has joined or raised a faction the state is the truth the filter reads (step 24
		   portion 4). The reputation is read the same way (Function_Reputation). */
		State->SeedPlayerFactions(Context.Character);
		for (const TPair<FString, int32>& Pair : State->PlayerFactionRanks())
		{
			Context.Player.FactionRanks.Add(Pair.Key, Pair.Value);
		}
		Context.Player.Reputation = State->Reputation(TEXT("player"));
		for (const UMwWorldState::FSlot& Slot : State->Slots())
		{
			Context.Player.Items.Add(Slot.Id.ToLower(), Slot.Count);
		}
		Context.Cell = CellName;
		Context.KnownTopics = &State->MutableKnownTopics();
		/* The script conditions of the filter (runtime step 23 portion 3): the globals of the load order, with the
		   roll of random100 the last frame made, and the script locals of this actor's reference, which a result
		   script of roadmap stage 5 will write and the next conversation will read back. */
		Context.Globals = &State->GlobalValues();
		/* The locals of this actor's reference. The world state owns one map per reference, under the id its
		   scripts name it by - the id of its record, not the reference number of the cell (step 25 portion 4d):
		   the frame world commits under `Slot.Ref->BaseId`, a result script commits under the id the dialogue
		   names the actor by, and the filter has to read the map both of those wrote. A conversation that runs
		   against the world takes the map from the script world anyway; this is the same map, asked the same way. */
		Context.ActorLocals = State->MutableScriptLocals(Actor->BaseId);
		/* Runtime step 24 portion 3: the world the result scripts run against. The journal and the pack the filter
		   asks the player about come from the same state, and the session reads them again after every reply. */
		Context.World = State;
		Context.Content = Content;
		const TSharedRef<FMwDialogueSession> Session = MakeShared<FMwDialogueSession>();
		// The id the filter names the actor by: Filter::testActor compares an ONAM of an INFO to
		// mActor.getCellRef().getRefId(), which for a placed person is the id of its NPC_ record (the refnum of
		// the reference is not what the dialogue of Morrowind is written against).
		// The id the filter names the actor by: Filter::testActor compares an ONAM of an INFO to
		// mActor.getCellRef().getRefId(), which for a placed person or creature is the id of its record (the refnum
		// of the reference is not what the dialogue of Morrowind is written against).
		const bool bOpened = NpcRecord != nullptr
										? Session->Start(Actor->BaseId, Npc, Context)
										: Session->Start(Actor->BaseId, *CreatureRecord, Context);
		if (!bOpened)
		{
			UE_LOG(LogMw, Display, TEXT("activate: %s: no greeting passes the filter"), *Name);
			return false;
		}
		Ui->OpenDialogue(Session);
		UE_LOG(LogMw, Display, TEXT("activate: %s: conversation open, %d topics"), *Name, Session->View().Topics.Num());
		return true;
	}

	UMwActivatableComponent* Item = Target.Activatable.Get();
	if (Item == nullptr)
	{
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("activate: %s"), *Item->Describe());
	if (Content == nullptr || State == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("activate: no content or no world state"));
		return false;
	}
	const FString Name = NameOfRecord(*Content, Item->BaseId);
	const FMwEsmRef* Ref = MwContentRefOf(*Content, Item->CellKey, Item->RefNum);

	switch (Item->Kind)
	{
	case EMwActivatable::Item:
	{
		// The count of a placed stack is not in what the loader keeps of a reference, so one reference is one item
		// (spec 2: the choice out of a stack is not in this step).
		const int32 Count = 1;
		// Runtime step 42: a book of the world opens to be read (mwclass_book activate: ActionRead); its Take
		// button picks it up the way activating any item does.
		const FMwEsmItem* BookRecord = Content->Items.Find(Item->BaseId.ToLower());
		if (BookRecord != nullptr && BookRecord->Record == TEXT("BOOK") && !State->IsTaken(Item->CellKey, Item->RefNum))
		{
			if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
			{
				const TWeakObjectPtr<UMwActivatableComponent> WeakItem(Item);
				const TWeakObjectPtr<UMwWorldState> WeakState(State);
				const FMwContent* BookContent = Content;
				const FString BookName = Name;
				const TWeakObjectPtr<UMwUiSubsystem> WeakUi(Ui);
				const bool bOpen = Ui->OpenBookWindow(Item->BaseId, [WeakItem, WeakState, BookContent, BookName, WeakUi]()
				{
					UMwActivatableComponent* Taken = WeakItem.Get();
					UMwWorldState* TakeState = WeakState.Get();
					if (Taken == nullptr || TakeState == nullptr
						|| !TakeState->Take(Taken->CellKey, Taken->RefNum, Taken->BaseId, 1))
					{
						return;
					}
					Taken->Retire();
					if (UMwUiSubsystem* TakeUi = WeakUi.Get())
					{
						TakeUi->ShowMessage(AddedMessage(*BookContent, BookName, 1));
					}
				});
				if (bOpen)
				{
					return true;
				}
			}
		}
		if (!State->Take(Item->CellKey, Item->RefNum, Item->BaseId, Count))
		{
			UE_LOG(LogMw, Warning, TEXT("activate: %s of %s ref %u is already taken"), *Item->BaseId, *Item->CellKey, Item->RefNum);
			return false;
		}
		// The reference is gone from the world, and its component with it; it is not built again when the cell loads.
		Item->Retire();
		OutMessage = AddedMessage(*Content, Name, Count);
		return true;
	}
	case EMwActivatable::Container:
	{
		const int32 LockLevel = Ref ? Ref->LockLevel : 0;
		if (LockLevel > 0)
		{
			// A locked container does not open (spec 3). Morrowind.esm has no "it is locked" message of its own -
			// OpenMW plays the LockedChest sound and says nothing (container.cpp) - so the line the tooltip shows
			// for the lock is the line the HUD gets: the GMST sLockLevel and the level of the reference.
			OutMessage = FString::Printf(TEXT("%s: %d"), *Content->GmstText(TEXT("sLockLevel"), TEXT("Lock Level")), LockLevel);
			UE_LOG(LogMw, Display, TEXT("activate: %s (%s) is locked (%d)"), *Name, *Item->BaseId, LockLevel);
			return false;
		}
		const MwItems::FContents* Contents = State->OpenContainer(Item->CellKey, Item->RefNum, Item->BaseId, *Content);
		if (Contents == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("activate: %s: no CONT record for %s"), *Name, *Item->BaseId);
			return false;
		}
		// The window of the container, beside the inventory (portion 3); the contents also go to the journal.
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
		{
			Ui->OpenContainer(Item->CellKey, Item->RefNum, Item->BaseId);
		}
		UE_LOG(LogMw, Display, TEXT("activate: %s (%s) of %s ref %u holds %d stacks, seed %llu"), *Name,
			*Item->BaseId, *Item->CellKey, Item->RefNum, Contents->Items.Num(), Contents->Seed);
		for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
		{
			UE_LOG(LogMw, Display, TEXT("activate:   %s x%d"), *Entry.Id, Entry.Count);
		}
		return true;
	}
	case EMwActivatable::Activator:
		/* The activator of a script (decision 3): the flag was set above when its script reads OnActivate, and the
		   action comes when the script runs `Activate`. Without such a script there is still nothing to do - the
		   classes of OpenMW (apps/openmw/mwworld/activator.cpp) do nothing on activate either, they only play the
		   animation the script starts. */
		UE_LOG(LogMw, Display, TEXT("activate: %s: an activator has no action in this build"), *Name);
		return true;
	default:
		return false;
	}
}
