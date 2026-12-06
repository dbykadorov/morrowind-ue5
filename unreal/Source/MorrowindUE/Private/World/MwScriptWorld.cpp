// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwScriptWorld.h"

#include "MwLog.h"
#include "Data/MwContent.h"
#include "Data/MwTooltip.h"
#include "World/MwCell.h"
#include "World/MwScriptProfile.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"
#include "UI/MwUiSubsystem.h"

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
