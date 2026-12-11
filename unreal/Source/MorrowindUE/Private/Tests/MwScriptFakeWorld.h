// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MwScriptFrame.h"
#include "World/MwScriptRunner.h"

/* The fake world of the UE tests of the script runner: mwinterp.World of the reference
   (tools/tes3tool/mwinterp.py), field by field, recording the same action log. Tests/MwScriptRunnerTest.cpp
   runs the result scripts of step 24 over it, and Tests/MwScriptFrameTest.cpp the object and global scripts
   of step 25 - there it is the fake frame world of World/MwScriptFrame.h, with bFrameModel on. The real world
   wraps UMwWorldState (World/MwScriptWorld.cpp); nothing here touches it. */

namespace MwScriptFake
{
	using namespace MwScript;
	using namespace MwScriptRunner;

/* The fake world of the tests: mwinterp.World of the reference, field by field, recording the same action
   log. The real world wraps UMwWorldState and comes in portion 3; nothing here touches it. */
class FFakeWorld : public MwScriptFrame::IFrameWorld
{
public:
	// globals: the lower-cased GLOB id -> the record.
	TMap<FString, FGlobal> Globals;
	// journal: the lower-cased topic id -> the index (0 for a quest never heard of).
	TMap<FString, int32> Journal;
	// journal_data: the lower-cased topic id -> the indexes its INFOs hold. Empty means the journal knows
	// nothing, which is the `catch` of OpJournal: Journal then only moves the index up.
	TMap<FString, TSet<int32>> JournalData;
	// inventories: the lower-cased actor or container id -> {the item id as the script wrote it -> the
	// count}. The stacks are an array and not a TMap: UE compares FString keys without regard to case, and
	// ContainerStore - like the plain dict of the reference - does care. `AddItem
	// "Bonemold_TShield_HRLB" 1` and `RemoveItem "bonemold_tshield_hrlb" 4` are two different items, which
	// is what the Lloros Sarano reply of the Andasreth banner depends on.
	TMap<FString, TArray<TPair<FString, int64>>> Inventories;
	// dispositions: the lower-cased actor id -> the base disposition (NpcStats::mDisposition).
	TMap<FString, int32> Dispositions;
	// npc_ids: bNpcIdsKnown false means "assume the reference is an NPC".
	bool bNpcIdsKnown = false;
	TSet<FString> NpcIds;
	int32 DefaultDisposition = 0;
	TSet<FString> Topics;
	TArray<TPair<FString, int64>> Choices;
	TArray<TPair<FString, TArray<FString>>> Boxes;
	bool bGoodbye = false;
	// The action log: one canonical line per entry, the text mwinterp.action_text writes.
	TArray<FString> Log;

	void Note(const TCHAR* Kind, const TArray<FString>& Fields) override
	{
		// World.note of mwinterp.py: a frame world writes the frame number after the kind.
		TArray<FString> All;
		if (bFrameModel)
		{
			All.Add(FString::Printf(TEXT("frame=%d"), FrameNo));
		}
		All.Append(Fields);
		Log.Add(EntryText(Kind, All));
	}

	bool HasGlobal(const FString& Name) const override { return Globals.Contains(Name.ToLower()); }

	bool GetGlobal(const FString& Name, FGlobal& OutGlobal) const override
	{
		const FGlobal* Found = Globals.Find(Name.ToLower());
		if (Found == nullptr)
		{
			return false;
		}
		OutGlobal = *Found;
		return true;
	}

	bool SetGlobal(const FString& Name, const FValue& Value) override
	{
		FGlobal* Glob = Globals.Find(Name.ToLower());
		if (Glob == nullptr)
		{
			return false;
		}
		FValue Stored;
		if (Glob->Type == TEXT('f'))
		{
			Glob->Value = Value.AsFloat();
			Stored = FValue(Glob->Value);
		}
		else
		{
			Glob->Value = static_cast<double>(Value.AsInt());
			Stored = FValue(Value.AsInt());
		}
		Note(TEXT("set_global"), { Field(TEXT("name"), Name), Field(TEXT("type"), FString::Chr(Glob->Type)),
			Field(TEXT("value"), Stored) });
		return true;
	}

	// World.container: the store of a reference is made when it is first touched, even to read it.
	TArray<TPair<FString, int64>>& Container(const FString& Ref)
	{
		return Inventories.FindOrAdd(Ref.ToLower());
	}

	// The stack of one item id, compared as the file wrote it.
	static int64* FindItem(TArray<TPair<FString, int64>>& Store, const FString& Item)
	{
		for (TPair<FString, int64>& Pair : Store)
		{
			if (Pair.Key.Equals(Item, ESearchCase::CaseSensitive))
			{
				return &Pair.Value;
			}
		}
		return nullptr;
	}

	static const int64* FindItem(const TArray<TPair<FString, int64>>& Store, const FString& Item)
	{
		for (const TPair<FString, int64>& Pair : Store)
		{
			if (Pair.Key.Equals(Item, ESearchCase::CaseSensitive))
			{
				return &Pair.Value;
			}
		}
		return nullptr;
	}

	void AddItem(const FString& Ref, const FString& Item, int64 Count) override
	{
		const FString Name = GoldId(Item);
		TArray<TPair<FString, int64>>& Store = Container(Ref);
		if (int64* Have = FindItem(Store, Name))
		{
			*Have += Count;
		}
		else
		{
			Store.Add(TPair<FString, int64>(Name, Count));
		}
		Note(TEXT("additem"), { Field(TEXT("ref"), Ref.ToLower()), Field(TEXT("item"), Name),
			Field(TEXT("count"), Count) });
	}

	void RemoveItem(const FString& Ref, const FString& Item, int64 Count) override
	{
		const FString Name = GoldId(Item);
		TArray<TPair<FString, int64>>& Store = Container(Ref);
		const int64 Have = FindItem(Store, Name) != nullptr ? *FindItem(Store, Name) : 0;
		// What is there is removed, the rest is silently lost.
		const int64 Removed = FMath::Min(Have, Count);
		if (Have - Removed <= 0)
		{
			Store.RemoveAll([&Name](const TPair<FString, int64>& Pair)
				{ return Pair.Key.Equals(Name, ESearchCase::CaseSensitive); });
		}
		else
		{
			*FindItem(Store, Name) = Have - Removed;
		}
		Note(TEXT("removeitem"), { Field(TEXT("ref"), Ref.ToLower()), Field(TEXT("item"), Name),
			Field(TEXT("count"), Count), Field(TEXT("removed"), Removed) });
	}

	int64 CountItem(const FString& Ref, const FString& Item) const override
	{
		const TArray<TPair<FString, int64>>* Store = Inventories.Find(Ref.ToLower());
		if (Store == nullptr)
		{
			return 0;
		}
		const int64* Have = FindItem(*Store, GoldId(Item));
		return Have != nullptr ? *Have : 0;
	}

	bool IsNpc(const FString& Ref) const { return !bNpcIdsKnown || NpcIds.Contains(Ref.ToLower()); }

	int32 GetDisposition(const FString& Ref) const override
	{
		if (!IsNpc(Ref))
		{
			// GetDisposition pushes 0 for a creature (mwscript_statsextensions.cpp).
			return 0;
		}
		const int32* Found = Dispositions.Find(Ref.ToLower());
		return Found != nullptr ? *Found : DefaultDisposition;
	}

	void ModDisposition(const FString& Ref, int64 Value) override
	{
		if (!IsNpc(Ref))
		{
			Note(TEXT("moddisposition_not_npc"), { Field(TEXT("ref"), Ref.ToLower()),
				Field(TEXT("value"), Value) });
			return;
		}
		// NpcStats::setBaseDisposition does not clamp in 0.48.
		const int32 New = GetDisposition(Ref) + static_cast<int32>(Value);
		Dispositions.Add(Ref.ToLower(), New);
		Note(TEXT("moddisposition"), { Field(TEXT("ref"), Ref.ToLower()), Field(TEXT("value"), Value),
			Field(TEXT("disposition"), static_cast<int64>(New)) });
	}

	void SetDisposition(const FString& Ref, int64 Value) override
	{
		if (!IsNpc(Ref))
		{
			Note(TEXT("setdisposition_not_npc"), { Field(TEXT("ref"), Ref.ToLower()),
				Field(TEXT("value"), Value) });
			return;
		}
		Dispositions.Add(Ref.ToLower(), static_cast<int32>(Value));
		Note(TEXT("setdisposition"), { Field(TEXT("ref"), Ref.ToLower()),
			Field(TEXT("disposition"), Value) });
	}

	// -- the reputation (NpcStats::mReputation) and the factions of the player (mFactionRank,
	// mFactionReputation). npc_factions: the faction of an actor, which the forms without an argument use.
	TMap<FString, int32> Reputations;
	TMap<FString, int32> FactionRanks;
	TMap<FString, int32> FactionReputations;
	TMap<FString, FString> NpcFactions;
	// disabled: the lower-cased reference id a script turned off.
	TSet<FString> Disabled;
	int32 DefaultReputation = 0;

	int32 GetReputation(const FString& Ref) const override
	{
		const int32* Found = Reputations.Find(Ref.ToLower());
		return Found != nullptr ? *Found : DefaultReputation;
	}

	void ModReputation(const FString& Ref, int64 Value) override
	{
		if (!IsNpc(Ref))
		{
			Note(TEXT("modreputation_not_npc"), { Field(TEXT("ref"), Ref.ToLower()),
				Field(TEXT("value"), Value) });
			return;
		}
		const int32 New = GetReputation(Ref) + static_cast<int32>(Value);
		Reputations.Add(Ref.ToLower(), New);
		Note(TEXT("modreputation"), { Field(TEXT("ref"), Ref.ToLower()), Field(TEXT("value"), Value),
			Field(TEXT("reputation"), static_cast<int64>(New)) });
	}

	bool ActorFaction(const FString& Ref, FString& OutFaction) const override
	{
		const FString* Found = NpcFactions.Find(Ref.ToLower());
		if (Found == nullptr || Found->IsEmpty())
		{
			return false;
		}
		OutFaction = *Found;
		return true;
	}

	void PcJoinFaction(const FString& Ref, const FString& Faction) override
	{
		if (Faction.IsEmpty())
		{
			Note(TEXT("pcjoinfaction_no_faction"), { Field(TEXT("ref"), Ref.ToLower()) });
			return;
		}
		if (!FactionRanks.Contains(Faction))
		{
			FactionRanks.Add(Faction, 0);
		}
		Note(TEXT("pcjoinfaction"), { Field(TEXT("faction"), Faction),
			Field(TEXT("rank"), static_cast<int64>(FactionRanks[Faction])) });
	}

	void PcRaiseRank(const FString& Ref, const FString& Faction) override
	{
		if (Faction.IsEmpty())
		{
			Note(TEXT("pcraiserank_no_faction"), { Field(TEXT("ref"), Ref.ToLower()) });
			return;
		}
		if (const int32* Rank = FactionRanks.Find(Faction))
		{
			// NpcStats::raiseRank: one rank up, and no past the last one the record names (rank 9).
			const int32 New = *Rank + 1 < 10 ? *Rank + 1 : *Rank;
			FactionRanks.Add(Faction, New);
			Note(TEXT("pcraiserank"), { Field(TEXT("faction"), Faction),
				Field(TEXT("rank"), static_cast<int64>(New)), Field(TEXT("joined"), static_cast<int64>(0)) });
			return;
		}
		FactionRanks.Add(Faction, 0);
		Note(TEXT("pcraiserank"), { Field(TEXT("faction"), Faction), Field(TEXT("rank"), static_cast<int64>(0)),
			Field(TEXT("joined"), static_cast<int64>(1)) });
	}

	void ModPcFactionRep(const FString& Ref, const FString& Faction, int64 Value) override
	{
		if (Faction.IsEmpty())
		{
			Note(TEXT("modpcfacrep_no_faction"), { Field(TEXT("ref"), Ref.ToLower()) });
			return;
		}
		const int32 New = FactionReputations.FindRef(Faction) + static_cast<int32>(Value);
		FactionReputations.Add(Faction, New);
		Note(TEXT("modpcfacrep"), { Field(TEXT("faction"), Faction), Field(TEXT("value"), Value),
			Field(TEXT("reputation"), static_cast<int64>(New)) });
	}

	bool IsDisabled(const FString& Ref) const override { return Disabled.Contains(Ref.ToLower()); }

	void SetDisabled(const FString& Ref, bool bDisabled) override
	{
		const FString Key = Ref.ToLower();
		if (Disabled.Contains(Key) == bDisabled)
		{
			// World::enable and World::disable return early when the reference already stands as told.
			Note(bDisabled ? TEXT("disable_noop") : TEXT("enable_noop"), { Field(TEXT("ref"), Key) });
			return;
		}
		if (bDisabled) { Disabled.Add(Key); } else { Disabled.Remove(Key); }
		// World::set_disabled moves the flag of the reference too, which is what GetDisabled reads.
		if (TUniquePtr<MwScriptFrame::FFrameRef>* Found = Refs.Find(Key))
		{
			Found->Get()->bDisabled = bDisabled;
		}
		Note(bDisabled ? TEXT("disable") : TEXT("enable"), { Field(TEXT("ref"), Key) });
	}

	int32 JournalIndex(const FString& Topic) const override { return Journal.FindRef(Topic.ToLower()); }

	bool AddJournalEntry(const FString& Topic, int32 Index, const FString& Actor) override
	{
		const FString Key = Topic.ToLower();
		const TSet<int32>* Known = JournalData.Find(Key);
		if (Known != nullptr && Known->Contains(Index))
		{
			Journal.Add(Key, FMath::Max(JournalIndex(Topic), Index));
			Note(TEXT("journal_entry"), { Field(TEXT("topic"), Topic),
				Field(TEXT("index"), static_cast<int64>(Index)), Field(TEXT("actor"), Actor.ToLower()) });
			return true;
		}
		if (JournalIndex(Topic) < Index)
		{
			Journal.Add(Key, Index);
			Note(TEXT("journal_index"), { Field(TEXT("topic"), Topic),
				Field(TEXT("index"), static_cast<int64>(Index)) });
		}
		return false;
	}

	void AddTopic(const FString& Topic) override
	{
		Topics.Add(Topic.ToLower());
		Note(TEXT("addtopic"), { Field(TEXT("topic"), Topic) });
	}

	void AddChoice(const FString& Text, int64 Choice) override
	{
		Choices.Add(TPair<FString, int64>(Text, Choice));
		Note(TEXT("choice"), { Field(TEXT("text"), Text), Field(TEXT("choice"), Choice) });
	}

	void Goodbye(const FString& Ref) override
	{
		bGoodbye = true;
		Note(TEXT("goodbye"), { Field(TEXT("ref"), Ref) });
	}

	void ShowMessageBox(const FString& Message, const TArray<FString>& Buttons) override
	{
		Boxes.Add(TPair<FString, TArray<FString>>(Message, Buttons));
		Note(TEXT("messagebox"), { Field(TEXT("message"), Message), Field(TEXT("buttons"), Buttons) });
	}

	void NoteUnknownName(const FString& Name) override { ++UnknownNames.FindOrAdd(Name); }

	// What one item a reference holds, -1 when the reference has no store at all.
	int64 ItemCount(const FString& Ref, const FString& Item) const
	{
		const TArray<TPair<FString, int64>>* Store = Inventories.Find(Ref.ToLower());
		if (Store == nullptr)
		{
			return -1;
		}
		const int64* Have = FindItem(*Store, Item);
		return Have != nullptr ? *Have : 0;
	}

	// The action log as the canonical text, and its sha1 - what the report of the reference keeps.
	FString ActionText() const { return FString::Join(Log, TEXT("\n")); }

	FString ActionHash() const
	{
		const FString Text = ActionText();
		FTCHARToUTF8 Utf8(*Text);
		FSHA1 Hasher;
		Hasher.Update(reinterpret_cast<const uint8*>(Utf8.Get()), static_cast<uint64>(Utf8.Length()));
		return Hasher.Finalize().ToString().ToLower();
	}

	TMap<FString, int32> UnknownNames;

	// --------------------------------------------------------------------------- the frame model (step 25)

	/* The frame world of World/MwScriptFrame.h: the clock, the references with their script instances, the
	   sounds, the global scripts, the SCPT records and the roll. `bFrameModel` is the flag of the same name in
	   mwinterp.World: with it off the world is exactly the one of step 24 and the log carries no frame number,
	   which is what keeps the result-script comparison frozen. */
	bool bFrameModel = false;
	// The frame being run; -1 before the first one.
	int32 FrameNo = -1;
	// GetSecondsPassed: the duration of the frame in seconds.
	double FrameSecs = 0.0;
	bool bMenuMode = false;
	bool bCellChanged = false;
	// refs: the lower-cased reference id -> the reference, plus the order they were added in.
	TMap<FString, TUniquePtr<MwScriptFrame::FFrameRef>> Refs;
	TArray<FString> RefOrder;
	// active_cells: the cells whose references run their scripts; empty is "every cell of this world".
	TSet<FString> ActiveCells;
	FVector PlayerPos = FVector::ZeroVector;
	FString PlayerCell;
	TOptional<FString> PlayerCellName;
	// sounds: the lower-cased reference id -> the ids of the loop sounds playing on it.
	TMap<FString, TSet<FString>> Sounds;
	// The SCPT records: the source, the locals, and the tree parsed once (ScriptManager::compile).
	TMap<FString, FString> ScriptSources;
	TMap<FString, TMap<FString, TCHAR>> ScriptLocals;
	struct FTree
	{
		TArray<TSharedPtr<MwScript::FNode>> Body;
		FString Error;
	};
	TMap<FString, FTree> ScriptTrees;
	// global_scripts: the lower-cased name -> the description.
	TMap<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>> GlobalScriptDescs;
	// The state of the deterministic roll of `Random` (World.rng_state).
	uint64 RngState = MwScriptFrame::RollSeed();
	// The names the "once" rule of decision 4 has already written.
	TSet<FString> OnceLogged;

	// World.add_script: one SCPT of the world, its source and the locals of its record.
	void AddScript(const FString& Name, const FString& Source, const TMap<FString, TCHAR>& Locals)
	{
		const FString Key = Name.ToLower();
		ScriptSources.Add(Key, Source);
		ScriptLocals.Add(Key, Locals);
		ScriptTrees.Remove(Key);
	}

	// World.add_ref: a reference of the world, in insertion order.
	MwScriptFrame::FFrameRef* AddRef(const FString& BaseId, const FString& Script = FString(),
		const FString& Cell = FString(), const FVector& Pos = FVector::ZeroVector,
		const FVector& Rot = FVector::ZeroVector, const FString& RefId = FString())
	{
		TUniquePtr<MwScriptFrame::FFrameRef> Ref = MakeUnique<MwScriptFrame::FFrameRef>();
		Ref->BaseId = BaseId;
		Ref->RefId = RefId.IsEmpty() ? BaseId : RefId;
		Ref->Cell = Cell;
		Ref->Script = Script;
		Ref->Pos = Pos;
		Ref->Rot = Rot;
		Ref->StartPos = Pos;
		Ref->StartRot = Rot;
		MwScriptFrame::FFrameRef* Ptr = Ref.Get();
		const FString Key = Ref->RefId.ToLower();
		Refs.Add(Key, MoveTemp(Ref));
		RefOrder.Add(Key);
		return Ptr;
	}

	/* World.frame: the clock moves, the scripts of the frame run, and the flag of the frame is cleared again.
	   The result is what the frame ran, as the report of run_frame in the reference. */
	MwScriptFrame::FFrameReport FrameRun(double dt, bool bMenu = false, bool bChanged = false,
		int32 MaxSteps = MwScriptRunner::DefaultMaxSteps)
	{
		++FrameNo;
		FrameSecs = dt;
		bMenuMode = bMenu;
		bCellChanged = bChanged;
		MwScriptFrame::FFrameReport Report = MwScriptFrame::RunFrame(*this, MaxSteps);
		bCellChanged = false;
		return Report;
	}

	/* World.press_activate: the player's activation key. World::activate (mwworld_worldimp.cpp:3831-3841) does
	   the default action only when RefData::activate leaves the flag alone. */
	bool PressActivate(MwScriptFrame::FFrameRef* Ref)
	{
		if (Ref->Activate())
		{
			Note(TEXT("activate_default"), { Field(TEXT("ref"), Ref->RefId) });
			return true;
		}
		Note(TEXT("activate_deferred"), { Field(TEXT("ref"), Ref->RefId) });
		return false;
	}

	// GlobalScripts::addStartup (203-227): "main" first, then the SSCR records; the ESMs of Morrowind have none.
	void AddStartup(const TArray<FString>& Names = { TEXT("Main") })
	{
		for (const FString& Name : Names)
		{
			StartScript(Name, FString(TEXT("player")));
		}
	}

	int32 FrameNumber() const override { return FrameNo; }
	double FrameDuration() const override { return FrameSecs; }
	bool MenuMode() const override { return bMenuMode; }
	bool CellChanged() const override { return bCellChanged; }
	const TOptional<FString>& GetPCCellName() const override { return PlayerCellName; }

	void ActiveRefs(TArray<MwScriptFrame::FFrameRef*>& OutRefs) override
	{
		/* The references of the active cells, in the order they were added. A disabled reference keeps its
		   script: World::disable (mwworld_worldimp.cpp:872-899) only takes it out of the scene. */
		for (const FString& Key : RefOrder)
		{
			MwScriptFrame::FFrameRef* Ref = Refs.FindChecked(Key).Get();
			if (ActiveCells.Num() == 0 || ActiveCells.Contains(Ref->Cell.ToLower()))
			{
				OutRefs.Add(Ref);
			}
		}
	}

	MwScriptFrame::FFrameRef* FindRef(const FString& Name) override
	{
		// World::searchPtr: the reference's own name, else its base id; "player" is not a reference.
		const FString Key = Name.ToLower();
		if (Key.IsEmpty() || Key == TEXT("player"))
		{
			return nullptr;
		}
		if (TUniquePtr<MwScriptFrame::FFrameRef>* Found = Refs.Find(Key))
		{
			return Found->Get();
		}
		for (const FString& Order : RefOrder)
		{
			MwScriptFrame::FFrameRef* Ref = Refs.FindChecked(Order).Get();
			if (Ref->BaseId.ToLower() == Key)
			{
				return Ref;
			}
		}
		return nullptr;
	}

	bool DistanceFrom(const FString& Ref, const FString& Other, double& OutDistance, const MwScriptFrame::FFrameRef* PlacedRef) const override
	{
		/* OpGetDistance: OpenMW subtracts the half extents of the two collision boxes; the model has none, so
		   this is the plain three-dimensional distance of the two positions ("player" is the player). */
		FVector Here = PlacedRef ? PlacedRef->Pos : FVector::ZeroVector;
		FVector There;
		if ((!PlacedRef && !PositionOf(Ref, Here)) || !PositionOf(Other, There))
		{
			return false;
		}
		OutDistance = static_cast<double>(FVector::Dist(Here, There));
		return true;
	}

	bool PositionOf(const FString& Name, FVector& OutPos) const
	{
		const FString Key = Name.ToLower();
		if (Key.IsEmpty() || Key == TEXT("player"))
		{
			OutPos = PlayerPos;
			return true;
		}
		if (const TUniquePtr<MwScriptFrame::FFrameRef>* Found = Refs.Find(Key))
		{
			OutPos = Found->Get()->Pos;
			return true;
		}
		return false;
	}

	bool SoundPlaying(const FString& Ref, const FString& Sound) const override
	{
		// SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715).
		const TSet<FString>* Playing = Sounds.Find(Ref.ToLower());
		return Playing != nullptr && Playing->Contains(Sound.ToLower());
	}

	void PlaySound(const FString& Ref, const FString& Sound, bool bLoop, double Volume, double Pitch) override
	{
		const FString Key = Ref.ToLower();
		Note(TEXT("sound_play"), { Field(TEXT("ref"), Key), Field(TEXT("sound"), Sound.ToLower()),
			Field(TEXT("loop"), static_cast<int64>(bLoop ? 1 : 0)), Field(TEXT("volume"), FValue(Volume)),
			Field(TEXT("pitch"), FValue(Pitch)) });
		if (bLoop)
		{
			Sounds.FindOrAdd(Key).Add(Sound.ToLower());
		}
	}

	void StopSound(const FString& Ref, const FString& Sound) override
	{
		const FString Key = Ref.ToLower();
		if (TSet<FString>* Playing = Sounds.Find(Key))
		{
			Playing->Remove(Sound.ToLower());
		}
		Note(TEXT("sound_stop"), { Field(TEXT("ref"), Key), Field(TEXT("sound"), Sound.ToLower()) });
	}

	bool HasScriptRecord(const FString& Name) const override { return ScriptSources.Contains(Name.ToLower()); }

	void StartScript(const FString& Name, const FString& Target) override
	{
		/* GlobalScripts::addScript (138-165): a new script runs with fresh locals, a stopped one starts again
		   with the locals it has, and a name with no SCPT record is only a log line. */
		const FString Key = Name.ToLower();
		const bool bKnown = HasScriptRecord(Key);
		Note(TEXT("start_script"), { Field(TEXT("name"), Key),
			Field(TEXT("target"), (Target.IsEmpty() ? FString(TEXT("player")) : Target).ToLower()),
			Field(TEXT("known"), static_cast<int64>(bKnown ? 1 : 0)) });
		if (!bKnown)
		{
			return;
		}
		if (TUniquePtr<MwScriptFrame::FGlobalScriptDesc>* Found = GlobalScriptDescs.Find(Key))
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
		GlobalScriptDescs.Add(Key, MoveTemp(Desc));
	}

	void StopScript(const FString& Name) override
	{
		// GlobalScripts::removeScript (167-173): the description and its locals stay.
		const FString Key = Name.ToLower();
		MwScriptFrame::FGlobalScriptDesc* Desc = GlobalScriptDescs.Contains(Key)
			? GlobalScriptDescs[Key].Get() : nullptr;
		Note(TEXT("stop_script"), { Field(TEXT("name"), Key),
			Field(TEXT("found"), static_cast<int64>(Desc != nullptr ? 1 : 0)) });
		if (Desc != nullptr)
		{
			Desc->bRunning = false;
		}
	}

	bool ScriptRunning(const FString& Name) const override
	{
		// GlobalScripts::isRunning (175-183).
		const TUniquePtr<MwScriptFrame::FGlobalScriptDesc>* Found = GlobalScriptDescs.Find(Name.ToLower());
		return Found != nullptr && (*Found)->bRunning;
	}

	void GlobalScriptList(TArray<MwScriptFrame::FGlobalScriptDesc*>& OutDescs) override
	{
		/* GlobalScripts::run walks mScripts, a std::map keyed by the lower-cased name
		   (mwscript_globalscripts.hpp:53): the order is the byte order of the name. A UE TMap walks its keys in
		   hash order, so the keys are collected and sorted. */
		TArray<FString> Keys;
		for (const TPair<FString, TUniquePtr<MwScriptFrame::FGlobalScriptDesc>>& Pair : GlobalScriptDescs)
		{
			Keys.Add(Pair.Key);
		}
		Keys.Sort();
		for (const FString& Key : Keys)
		{
			OutDescs.Add(GlobalScriptDescs[Key].Get());
		}
	}

	bool ScriptTree(const FString& Name, TArray<TSharedPtr<MwScript::FNode>>& OutBody,
		FString& OutParseError) override
	{
		// The tree of a script is parsed once and kept, as ScriptManager::compile caches the byte code.
		const FString Key = Name.ToLower();
		if (!ScriptSources.Contains(Key))
		{
			OutParseError = TEXT("no_script_record");
			return false;
		}
		if (!ScriptTrees.Contains(Key))
		{
			FTree Tree;
			const TMap<FString, TCHAR>* Locals = ScriptLocals.Find(Key);
			const MwScript::FParseResult Parsed = MwScript::Parse(ScriptSources[Key], Key,
				MwScript::FContext(), false, Locals);
			if (!Parsed.Ok())
			{
				Tree.Error = Parsed.Errors.Num() > 0 ? Parsed.Errors[0].Cause : FString(TEXT("parse_error"));
			}
			else
			{
				Tree.Body = Parsed.Body;
			}
			ScriptTrees.Add(Key, MoveTemp(Tree));
		}
		const FTree& Tree = ScriptTrees[Key];
		OutBody = Tree.Body;
		OutParseError = Tree.Error;
		return Tree.Error.IsEmpty();
	}

	MwScriptRunner::FScriptInstance NewInstance(const FString& Name) override
	{
		// GlobalScriptDesc::mLocals.configure(*script) / RefData::mLocals: the locals of the record, once.
		MwScriptRunner::FScriptInstance Instance(Name.ToLower());
		if (const TMap<FString, TCHAR>* Locals = ScriptLocals.Find(Name.ToLower()))
		{
			Instance.AddDeclared(*Locals);
		}
		return Instance;
	}

	int64 Roll(int64 Limit) override { return MwScriptFrame::RollNext(RngState, Limit); }

	bool NoteUnsupportedOnce(const FString& Name) override
	{
		if (OnceLogged.Contains(Name))
		{
			return false;
		}
		OnceLogged.Add(Name);
		return true;
	}

	};

// Run one script the way mwinterp.run_source does: no "End" at the end, the actor of the dialogue as the
// implicit reference, and the locals of the script of that actor.
static FReport Run(FFakeWorld& World, const FString& Source, const FString& Name = FString(),
	const TMap<FString, TCHAR>* Locals = nullptr, const FString& SelfRef = FString(TEXT("player")),
	int32 MaxSteps = 200000, FScriptInstance* OutInstance = nullptr)
{
	return RunSource(World, Source, Name, Locals, SelfRef, MaxSteps, nullptr, OutInstance);
}

// The value of one expression, read back from a float local the script sets: value() of the Python test.
static FValue ValueOf(FFakeWorld& World, const FString& Source)
{
	const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('f') } };
	FScriptInstance Instance;
	Run(World, TEXT("set probe to ") + Source + TEXT("\n"), FString(), &Locals, FString(TEXT("player")),
		200000, &Instance);
	return Instance.Get(TEXT("probe"));
}

static FString Log(const FFakeWorld& World) { return FString::Join(World.Log, TEXT("\n")); }

// The unsupported names of a report as one text, sorted by name: "a:1, b:2".
static FString UnsupportedText(const FReport& Report)
{
	TArray<FString> Names;
	for (const TPair<FString, int32>& Pair : Report.Unsupported)
	{
		Names.Add(FString::Printf(TEXT("%s:%d"), *Pair.Key, Pair.Value));
	}
	Names.Sort();
	return FString::Join(Names, TEXT(", "));
}

static FString ErrorsText(const FReport& Report) { return FString::Join(Report.Errors, TEXT(",")); }

// Where the ESM of the whole-file check is: <repo>/runtime/mw, and the Data Files folder of
// config/paths.json for a worktree that has no runtime folder of its own.
static FString MorrowindEsmPath()
{
	const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
	const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
	if (FPaths::FileExists(Direct))
	{
		return Direct;
	}
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
	{
		const FString DataDir = Json->GetStringField(TEXT("morrowind_data_path"));
		const FString Other = FPaths::Combine(DataDir, TEXT("Morrowind.esm"));
		if (FPaths::FileExists(Other))
		{
			return Other;
		}
	}
	return FString();
}
}
