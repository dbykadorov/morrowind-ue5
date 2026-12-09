// Copyright (c) Morrowind UE5 Contributors. See LICENSE.

#include "World/MwQuestRun.h"

#include "Containers/Ticker.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwStats.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/MwActivate.h"
#include "Game/MwDoorLook.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwWalkPawn.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/ObjectKey.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwCell.h"
#include "World/MwDialogueSession.h"
#include "World/MwSaveGame.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"
#include "UI/MwUiSubsystem.h"

namespace
{
	// One step of a route, as tools/tes3tool/quest_routes.py writes it.
	struct FRouteStep
	{
		FString Op;          // goto, talk, ask, choose, activate, seed
		FString Cell;        // the key of the cell: "x,y" outside, the name inside
		FString CellName;
		FString BaseId;      // the reference to stand at, the actor of the dialogue, the object to activate
		FString Ref;         // the base id of the scripted reference of an activate step
		uint32 RefNum = 0;
		FVector PosMw = FVector::ZeroVector;   // the position of the reference, in Morrowind units
		FString Topic;
		FString Info;        // the INAM of the INFO the step is about
		FString Speaker;
		FString What;        // the kind of a seed: item, disposition, journal, ...
		FString Id;
		int32 Number = 0;    // the choice of a choose step
		int32 Count = 0;
		int32 Index = 0;
		double Value = 0.0;
		bool bExpect = false;
		int32 Expect = 0;
		FString Why;
	};

	struct FRoute
	{
		FString Id;
		TArray<FRouteStep> Steps;
		FString Reason;
		FString Simulated;
	};

	/* The whole batch: one game, one quest after the other, the world reset to the state a new game starts in
		before each of them (decision 5 of the step 28 design). */
	// The roll of `random100` every quest of the batch starts with (decision 5).
	constexpr int32 FixedRandom100 = 0;

	/* Roadmap stage 9 portion S4, spec 9 point 4: `mw.quest.savemidway 1` makes every quest of a batch save the
	   slot qmid after step floor(N/2) of its route and load it back in the same process. scripts/game.py
	   quests --save-midway sets it. The slot is the one of the batch, not of a player: each quest overwrites it.
	   The cursor of the route stays in the runner (spec 9 point 4), so the quest goes on with the next step. */
	static TAutoConsoleVariable<int32> GMwQuestSaveMidway(
		TEXT("mw.quest.savemidway"), 0,
		TEXT("mw.quest.savemidway 1: each quest of a batch saves qmid after step floor(N/2) of its route and loads it back"),
		ECVF_Default);
	// The slot the midway save of a quest batch uses.
	const TCHAR* MidwaySlot = TEXT("qmid");
	struct FRunner
	{
		enum class EPhase : uint8
		{
			Reset,      // the world back to the state config/start_after_chargen.json leaves
			Step,       // the steps of the quest
			Travel,     // a goto is loading its cell
			Midway,     // the save and the load in the middle of the route (spec 9 point 4)
			MidwayWait, // the cells of the cell the load travelled to are being built
		};

		TMap<FString, FRoute> Routes;
		TArray<FString> Ids;
		int32 Quest = 0;
		int32 Step = 0;
		int32 Passed = 0;
		bool bQuit = false;
		bool bStarted = false;
		EPhase Phase = EPhase::Reset;
		int32 WaitFrames = 1800;
		// The op of the step that failed, for the line of the quest.
		FString FailOp;
		// The travel of a goto: the map it left and the cell it asked for.
		FObjectKey FromWorld;
		FString TravelCell;
		int32 TravelFrames = 1800;
		// The midway save of this quest: the step it came after and the frames left for the load to settle.
		int32 MidwayStep = 0;
		int32 MidwayFrames = 1800;
		/* The conversation the midway save closed (spec 9 point 4: a dialogue session is not part of the save). The
		   runner opens it again after the load and asks the topic it last answered, so a choose of the same speaker
		   after the midway step still has its buttons. */
		FString MidwayActor;
		FString MidwayTopic;
		// The key of the cell the pawn last stood in, as the built cell answers it.
		FString CellKey;
		// The conversation of the quest, kept across the steps of the same actor.
		TSharedPtr<FMwDialogueSession> Session;
		FString SessionActor;
		FString SessionTopic;
		// What the seeds of this quest handed over, for the final line.
		TArray<FString> SeedLines;
		/* The player the seeds describe: the filter of Data/MwDialogue.h reads these for the level, the race, the
		sex and the cell of the player; the journal, the pack, the factions and the reputation come from the world
		state itself. */
		int32 PlayerLevel = 1;
		FString PlayerRace;
		bool bFemale = false;
		FString PlayerCell;
		int32 CrimeLevel = 0;
		bool bTalkedToPc = false;
	};

	FRunner Runner;

	UWorld* QuestWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	// ------------------------------------------------------------------ the routes of the report

	/* quest_batch with a relative path: it is read from the project root, the folder of config/, the same way the
		other dev commands find their files. An absolute path stands as it is. */
	FString ResolveIdFile(const FString& Path)
	{
		if (!FPaths::IsRelative(Path))
		{
			return FPaths::ConvertRelativePathToFull(Path);
		}
		// The root of the project is the folder of config/ - the same place Data/MwStartState.cpp and
		// Data/MwPlayer.cpp look for their settings files (ProjectDir is unreal/ in the repository and
		// MorrowindUE/ in the staged game).
		FString Root = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		FPaths::NormalizeDirectoryName(Root);
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(Root, Path));
	}

	/* A batch that cannot even start: when the command said `quit`, the game must not sit there until it is
		killed - it leaves at once with a non-zero code. */
	void ExitOnQuit()
	{
		if (Runner.bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
	}

	FString RoutesFile()
	{
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		return FPaths::Combine(Paths.Root, TEXT("reports"), TEXT("quest_routes.json"));
	}

	FVector ReadPos(const TSharedPtr<FJsonObject>& Obj)
	{
		const TSharedPtr<FJsonValue> Value = Obj->TryGetField(TEXT("pos"));
		const TSharedPtr<FJsonObject> Pos = Value.IsValid() && Value->Type == EJson::Object ? Value->AsObject() : nullptr;
		if (!Pos.IsValid())
		{
			return FVector::ZeroVector;
		}
		return FVector(Pos->GetNumberField(TEXT("x")), Pos->GetNumberField(TEXT("y")), Pos->GetNumberField(TEXT("z")));
	}

	int32 ReadInt(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, int32 Default = 0)
	{
		const TSharedPtr<FJsonValue> Value = Obj->TryGetField(Key);
		return Value.IsValid() && Value->Type == EJson::Number ? static_cast<int32>(Value->AsNumber()) : Default;
	}

	FString ReadString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> Value = Obj->TryGetField(Key);
		return Value.IsValid() && Value->Type == EJson::String ? Value->AsString() : FString();
	}

	bool LoadRoutes(const TArray<FString>& Ids, FString& OutError)
	{
		const FString Path = RoutesFile();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("%s is not JSON"), *Path);
			return false;
		}
		const TArray<TSharedPtr<FJsonValue>>* Quests = nullptr;
		if (!Root->TryGetArrayField(TEXT("quests"), Quests) || Quests == nullptr)
		{
			OutError = TEXT("quest_routes.json has no \"quests\" array");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Quests)
		{
			const TSharedPtr<FJsonObject> One = Value->AsObject();
			if (!One.IsValid() || !Ids.Contains(ReadString(One, TEXT("id"))))
			{
				continue;
			}
			FRoute Route;
			Route.Id = ReadString(One, TEXT("id"));
			Route.Reason = ReadString(One, TEXT("reason"));
			Route.Simulated = ReadString(One, TEXT("simulated"));
			const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
			if (One->TryGetArrayField(TEXT("steps"), Steps) && Steps != nullptr)
			{
				for (const TSharedPtr<FJsonValue>& StepValue : *Steps)
				{
					const TSharedPtr<FJsonObject> StepObj = StepValue->AsObject();
					if (!StepObj.IsValid())
					{
						continue;
					}
					FRouteStep Step;
					Step.Op = ReadString(StepObj, TEXT("op"));
					Step.Cell = ReadString(StepObj, TEXT("cell"));
					Step.CellName = ReadString(StepObj, TEXT("cell_name"));
					Step.BaseId = ReadString(StepObj, TEXT("base_id"));
					Step.Ref = ReadString(StepObj, TEXT("ref"));
					Step.RefNum = static_cast<uint32>(ReadInt(StepObj, TEXT("refnum")));
					Step.PosMw = ReadPos(StepObj);
					Step.Topic = ReadString(StepObj, TEXT("topic"));
					Step.Info = ReadString(StepObj, TEXT("info"));
					Step.Speaker = ReadString(StepObj, TEXT("speaker"));
					Step.What = ReadString(StepObj, TEXT("what"));
					Step.Id = ReadString(StepObj, TEXT("id"));
					Step.Number = ReadInt(StepObj, TEXT("n"));
					Step.Count = ReadInt(StepObj, TEXT("count"));
					Step.Index = ReadInt(StepObj, TEXT("index"));
					Step.Value = static_cast<double>(ReadInt(StepObj, TEXT("value")));
					Step.Why = ReadString(StepObj, TEXT("why"));
					const TSharedPtr<FJsonValue> Expect = StepObj->TryGetField(TEXT("expect"));
					if (Expect.IsValid() && Expect->Type == EJson::Number)
					{
						Step.bExpect = true;
						Step.Expect = static_cast<int32>(Expect->AsNumber());
					}
					Route.Steps.Add(Step);
				}
			}
			Runner.Routes.Add(Route.Id.ToLower(), Route);
		}
		return true;
	}

	// The ids of a batch file: config/quest_set_first.json ("quests": [...]) or one id per line.
	bool LoadIdFile(const FString& Path, TArray<FString>& OutIds, FString& OutError)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		if (Path.EndsWith(TEXT(".json")))
		{
			TSharedPtr<FJsonObject> Root;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())
			{
				const TArray<TSharedPtr<FJsonValue>>* Quests = nullptr;
				if (Root->TryGetArrayField(TEXT("quests"), Quests) && Quests != nullptr)
				{
					for (const TSharedPtr<FJsonValue>& Value : *Quests)
					{
						if (Value->Type == EJson::String)
						{
							OutIds.Add(Value->AsString());
						}
					}
					return true;
				}
			}
		}
		TArray<FString> Lines;
		FString Rest = Text;
		while (true)
		{
			FString Before, After;
			if (!Rest.Split(TEXT("\n"), &Before, &After))
			{
				Lines.Add(Rest);
				break;
			}
			Lines.Add(Before);
			Rest = After;
		}
		for (const FString& Line : Lines)
		{
			const FString Trimmed = Line.TrimStartAndEnd();
			if (!Trimmed.IsEmpty() && Trimmed != TEXT("[") && Trimmed != TEXT("]"))
			{
				OutIds.Add(Trimmed);
			}
		}
		return OutIds.Num() > 0;
	}

	// ------------------------------------------------------------------ the world of one quest

	/* A built cell answers by its key: "x,y" for an island cell, the index file of the record for an interior
		(AMwCell::CellKey). The route names an interior by its name, so the goto step first turns that name into the
		index file with the scene index, the same way a travel does. */
	AMwCell* FindCell(UWorld* World, const FString& CellKey)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (!It->IsHidden() && It->CellKey().Equals(CellKey, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}


	// The component of a built reference: by its number, or by its record when the number is not given.
	UMwActivatableComponent* FindActivatable(UWorld* World, const FString& CellKey, uint32 RefNum, const FString& BaseId)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<UMwActivatableComponent*> Components;
			It->GetComponents<UMwActivatableComponent>(Components);
			for (UMwActivatableComponent* Component : Components)
			{
				if (!Component->CellKey.Equals(CellKey, ESearchCase::IgnoreCase))
				{
					continue;
				}
				if (RefNum != 0 ? Component->RefNum == RefNum
					: (!BaseId.IsEmpty() && Component->BaseId.Equals(BaseId, ESearchCase::IgnoreCase)))
				{
					return Component;
				}
			}
		}
		return nullptr;
	}

	UMwActorColliderComponent* FindActor(UWorld* World, const FString& CellKey, const FString& BaseId)
	{
		if (BaseId.IsEmpty())
		{
			return nullptr;
		}
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<UMwActorColliderComponent*> Components;
			It->GetComponents<UMwActorColliderComponent>(Components);
			for (UMwActorColliderComponent* Component : Components)
			{
				if (Component->BaseId.Equals(BaseId, ESearchCase::IgnoreCase)
					&& (CellKey.IsEmpty() || Component->CellKey.Equals(CellKey, ESearchCase::IgnoreCase)))
				{
					return Component;
				}
			}
		}
		return nullptr;
	}

	/* The pawn stands at the position of the reference of the goto: the ground under it, the capsule of the walk
		pawn on that ground. The conversation and the activation do not need the pawn to be close - they are called
		with the reference itself - but the route says the player is there, and the cell the filter asks about is
		the cell the pawn is in. */
	void PlacePawn(UWorld* World, const FVector& MwPos, const FVector& PlacementOffset)
	{
		APlayerController* PC = World->GetFirstPlayerController();
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (Pawn == nullptr || PC == nullptr)
		{
			return;
		}
		const FVector Base = MwCoords::ToUePosition(MwPos) + PlacementOffset;
		FVector Feet = Base;
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MwQuestGoto), false, Pawn);
		if (World->LineTraceSingleByChannel(Ground, Base + FVector(0.0, 0.0, 300.0), Base - FVector(0.0, 0.0, 800.0),
			ECC_Visibility, Params))
		{
			Feet = Ground.Location;
		}
		Pawn->SetActorLocation(Feet + FVector(0.0, 0.0, static_cast<float>(AMwWalkPawn::CapsuleHalfHeightCmDefault())),
			false, nullptr, ETeleportType::TeleportPhysics);
		PC->SetControlRotation(FRotator(0.0, 0.0, 0.0));
	}
	// ------------------------------------------------------------------ the seeds

	const MwDialogue::FNpcBrief* NpcBrief(const FMwContent& Content, const FString& Id)
	{
		static TMap<FString, MwDialogue::FNpcBrief> Cache;
		const FString Key = Id.ToLower();
		if (const MwDialogue::FNpcBrief* Found = Cache.Find(Key))
		{
			return Found;
		}
		const FMwEsmRecord* Record = Content.NpcRecords.Find(Key);
		if (Record == nullptr)
		{
			return nullptr;
		}
		Cache.Add(Key, MwDialogue::ParseNpcBrief(*Record));
		return Cache.Find(Key);
	}

	/* Apply one seed to the world. False means the route asks for something the state of the game has no place
		for: the quest then fails with that reason, as decision 3 of the step 28 design says. */
	bool ApplySeed(UMwWorldState* State, const FMwContent& Content, const FRouteStep& Step, FString& OutReason)
	{
		const FString What = Step.What.ToLower();
		const FString Id = Step.Id.ToLower();
		if (What == TEXT("item"))
		{
			State->Give(Step.Id, FMath::Max(1, Step.Count));
			return true;
		}
		if (What == TEXT("journal"))
		{
			State->SetJournalIndex(Step.Id, Step.Index);
			return true;
		}
		if (What == TEXT("global"))
		{
			State->SetGlobal(Step.Id, Step.Value);
			/* The cvar of FixRandom100 rolls random100 again every frame: a route that seeds it (town_ald_ienas
			   sets 21 so an INFO testing Random100 < 20 does not answer first) fixes the cvar to its value until
			   the next quest fixes it back (runtime step 29). */
			if (Step.Id.Equals(TEXT("random100"), ESearchCase::IgnoreCase))
			{
				if (IConsoleVariable* Cvar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.random100")))
				{
					Cvar->Set(static_cast<int32>(Step.Value));
				}
			}
			return true;
		}
		if (What == TEXT("local"))
		{
			if (Step.Ref.IsEmpty() || Step.Id.IsEmpty())
			{
				OutReason = TEXT("seed local without a reference");
				return false;
			}
			State->MutableScriptLocals(Step.Ref.ToLower())->Add(Step.Id.ToLower(), Step.Value);
			return true;
		}
		if (What == TEXT("disposition"))
		{
			State->SetNpcDisposition(Id, static_cast<int32>(Step.Value));
			return true;
		}
		if (What == TEXT("faction_rank"))
		{
			// The seed names the speaker; Function_RankLow and Filter::testPlayer ask the player for a rank in
			// the faction of that person.
			FString Faction = Id;
			const MwDialogue::FNpcBrief* Brief = NpcBrief(Content, Id);
			if (Brief != nullptr && !Brief->Faction.IsEmpty())
			{
				Faction = Brief->Faction.ToLower();
			}
			State->SetPlayerFactionRank(Faction, FMath::Max(0, static_cast<int32>(Step.Value)));
			return true;
		}
		if (What == TEXT("level"))
		{
			Runner.PlayerLevel = FMath::Max(1, static_cast<int32>(Step.Value));
			return true;
		}
		if (What == TEXT("pc_reputation"))
		{
			State->SetReputation(TEXT("player"), static_cast<int32>(Step.Value));
			return true;
		}
		if (What == TEXT("player_cell"))
		{
			Runner.PlayerCell = Step.Id;
			return true;
		}
		if (What == TEXT("death"))
		{
			/* Function_Dead of filter.cpp:301-303 asks the mechanics manager for the references of that name the
			   world holds as dead. This runtime has no combat, so the only place a death can be written is the
			   world state (UMwWorldState::SetNpcDead). The name must be a record of the load order: a name no
			   NPC_ or CREA record carries has nothing to mark dead, and the quest fails, as decision 3 says. */
			if (Id.IsEmpty())
			{
				OutReason = TEXT("seed death without a name");
				return false;
			}
			if (Content.NpcRecords.Find(Id) == nullptr && Content.Creatures.Find(Id) == nullptr)
			{
				OutReason = TEXT("seed death not supported");
				return false;
			}
			/* The count the seed gives is the count the world holds, 0 included (runtime step 28 portion 6b): a
			   `seed death X count 0` means no reference of that name is dead, and Function_Dead == 0 is what the
			   route of A1_SleeperDreamer02 asks for. Clamping to 1 made the INFO with Function_Dead == 0 answer
			   the INFO with Function_Dead == 1 instead. */
			State->SetNpcDead(Id, Step.Count);
			return true;
		}
		if (What == TEXT("crime_level"))
		{
			Runner.CrimeLevel = static_cast<int32>(Step.Value);
			return true;
		}
		if (What == TEXT("talked_to_pc"))
		{
			Runner.bTalkedToPc = Step.Value != 0.0;
			return true;
		}
		if (What == TEXT("speaker_reputation"))
		{
			State->SetReputation(Id, static_cast<int32>(Step.Value));
			return true;
		}
		if (What == TEXT("same_race") || What == TEXT("same_gender") || What == TEXT("same_faction"))
		{
			const MwDialogue::FNpcBrief* Brief = NpcBrief(Content, Id);
			if (Brief == nullptr)
			{
				OutReason = FString::Printf(TEXT("seed %s names no NPC_ record %s"), *What, *Id);
				return false;
			}
			if (What == TEXT("same_race"))
			{
				Runner.PlayerRace = Brief->Race;
			}
			else if (What == TEXT("same_gender"))
			{
				Runner.bFemale = Brief->bFemale;
			}
			else
			{
				State->SetPlayerFactionRank(Brief->Faction.ToLower(), 0);
			}
			return true;
		}
		if (What == TEXT("notid") || What == TEXT("notfaction") || What == TEXT("notclass")
			|| What == TEXT("notrace") || What == TEXT("notcell"))
		{
			// A "not" condition: the character of config/player.json is none of those. Nothing to hand over.
			return true;
		}
		OutReason = FString::Printf(TEXT("seed %s not supported"), *What);
		return false;
	}

	// ------------------------------------------------------------------ the conversation

	// The last thing the conversation said: the text of the INFO the filter picked.
	FString LastAnswer(const FMwDialogueSession& Session)
	{
		const FMwDialogueView& View = Session.View();
		for (int32 I = View.History.Num() - 1; I >= 0; --I)
		{
			const FMwDialogueEntry::EKind Kind = View.History[I].Kind;
			if (Kind != FMwDialogueEntry::EKind::Greeting && Kind != FMwDialogueEntry::EKind::Answer
				&& Kind != FMwDialogueEntry::EKind::Choice)
			{
				continue;
			}
			FString Text;
			for (const FMwDialogueRun& Run : View.History[I].Runs)
			{
				Text += Run.Text;
			}
			if (Text.Len() > 90)
			{
				Text = Text.Left(90) + TEXT("...");
			}
			return Text;
		}
		return FString();
	}

	/* The conversation of the actor of the step: FMwDialogueSession, the logic of a dialogue without a window
		(decision 4 of the step 28 design). One conversation stays open while the steps name the same actor, as one
		Space key does in the game. */
	bool OpenConversation(UWorld* World, UMwWorldState* State, const FMwContent& Content, const FRouteStep& Step,
		FString& OutReason)
	{
		const FString Actor = (Step.Speaker.IsEmpty() ? Step.BaseId : Step.Speaker).ToLower();
		if (Actor.IsEmpty())
		{
			OutReason = TEXT("the step names no actor");
			return false;
		}
		if (Runner.Session.IsValid() && Runner.SessionActor == Actor)
		{
			return true;
		}
		/* Runtime step 28 portion 10: the actor of a step can be a creature. OpenMW talks to a living creature that
		   is neither in combat nor knocked down (Creature::activate, mwclass_creature.cpp:459-462 gives ActionTalk),
		   and the filter of Data/MwDialogue.h already knows the speaker of a CREA record. This run has no combat, so
		   the two conditions of that ActionTalk are met by every creature it places. */
		const FMwEsmRecord* Record = Content.NpcRecords.Find(Actor);
		const FMwEsmCreature* Creature = Content.Creatures.Find(Actor);
		if (Record == nullptr && Creature == nullptr)
		{
			OutReason = FString::Printf(TEXT("no NPC_ or CREA record for %s"), *Actor);
			return false;
		}
		UMwActorColliderComponent* Collider = FindActor(World, Runner.CellKey.IsEmpty() ? Step.Cell : Runner.CellKey, Actor);
		if (Collider == nullptr)
		{
			OutReason = FString::Printf(TEXT("no actor %s built in %s"), *Actor, *Step.Cell);
			return false;
		}
		FString StoreError;
		const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);
		if (Store == nullptr)
		{
			OutReason = FString::Printf(TEXT("no dialogue store: %s"), *StoreError);
			return false;
		}
		FMwDialogueSession::FContext Context;
		Context.Store = Store;
		Context.Character = State->Player();
		Context.Disposition = Record != nullptr ? State->NpcDisposition(Actor, MwDialogue::ParseNpcBrief(*Record)) : 0;
		Context.Player.Race = Runner.PlayerRace.IsEmpty() ? Context.Character.Race : Runner.PlayerRace;
		Context.Player.Class = Context.Character.Class;
		Context.Player.bFemale = Runner.bFemale;
		Context.Player.Level = Runner.PlayerLevel;
		// Runtime step 41: the filter reads the real skills and attributes of the player.
		MwStats::FillDialoguePlayer(State->PlayerStats(&Content), Context.Player);
		/* Runtime step 28 portion 8: the cell of the context is the NAME of the cell the actor stands in, not its
		   key. Outside the key is "x,y"; inside it is the FILE of the cell (AMwCell::CellKey), and the ANAM cell of an
		   INFO is a name, so the quest runner would never find the INFO of "Ghostgate" in the actor of
		   "interior/ghostgate_tower_of_dusk_eaab2312.cell.json". The route may name the cell of the player itself. */
		const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		const FString CellName = Loader != nullptr ? Loader->DialogueCellName(Collider->CellKey) : Collider->CellKey;
		Context.Player.Cell = Runner.PlayerCell.IsEmpty() ? CellName : Runner.PlayerCell;
		Context.Cell = CellName;
		if (Loader && Runner.PlayerCell.IsEmpty())
		{
			Context.PlayerCellOverride = Loader->OneWorldDialoguePlayerCell();
		}
		Context.bTalkedToPc = Runner.bTalkedToPc;
		State->SeedPlayerFactions(Context.Character);
		for (const TPair<FString, int32>& Pair : State->PlayerFactionRanks())
		{
			Context.Player.FactionRanks.Add(Pair.Key, Pair.Value);
		}
		Context.Player.Reputation = State->Reputation(TEXT("player"));
		Context.Player.CrimeLevel = Runner.CrimeLevel;
		for (const UMwWorldState::FSlot& Slot : State->Slots())
		{
			Context.Player.Items.Add(Slot.Id.ToLower(), Slot.Count);
		}
		Context.KnownTopics = &State->MutableKnownTopics();
		Context.Globals = &State->GlobalValues();
		Context.ActorLocals = State->MutableScriptLocals(Actor);
		Context.World = State;
		Context.Content = &Content;
		const TSharedRef<FMwDialogueSession> Session = MakeShared<FMwDialogueSession>();
		const bool bOpened = Record != nullptr
										? Session->Start(Actor, MwDialogue::ParseNpcBrief(*Record), Context)
										: Session->Start(Actor, *Creature, Context);
		if (!bOpened)
		{
			OutReason = FString::Printf(TEXT("no greeting of %s passes the filter"), *Actor);
			return false;
		}
		Runner.Session = Session;
		Runner.SessionActor = Actor;
		Runner.SessionTopic.Reset();
		return true;
	}

	/* The midway save and load of one quest (spec 9 point 4). The write goes through the same MwSaveGame::WriteSlot
	   that mw.save and F5 use; only the rule of spec 6.3 that a running quest test refuses a save is lifted here,
	   because the test itself is the one asking. The load is MwSaveGame::LoadSlot, the same as mw.load. */
	bool MidwaySaveAndLoad(UWorld* World, FString& Reason)
	{
		FString Message;
		if (!MwSaveGame::WriteSlot(World, MidwaySlot, Message, true))
		{
			Reason = FString::Printf(TEXT("midway save failed: %s"), *Message);
			return false;
		}
		if (!MwSaveGame::LoadSlot(World, MidwaySlot, Message))
		{
			Reason = FString::Printf(TEXT("midway load failed: %s"), *Message);
			return false;
		}
		return true;
	}

	// The conversation of the actor we were talking to is over: the session and the topic it last answered go away.
	void CloseConversation()
	{
		if (!Runner.Session.IsValid())
		{
			return;
		}
		UE_LOG(LogMw, Display, TEXT("quest_run %s: the conversation with %s is closed"), *Runner.Ids[Runner.Quest],
			*Runner.SessionActor);
		Runner.Session.Reset();
		Runner.SessionActor.Reset();
		Runner.SessionTopic.Reset();
	}

	// ------------------------------------------------------------------ the lines of the log

	void StepLine(int32 Number, const FRouteStep& Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("quest_run %s step %d %s %s"), *Runner.Ids[Runner.Quest], Number, *Step.Op, *Detail);
	}

	/* Decision 5: before every quest the roll of `random100` is fixed. The cvar fixes the roll of every frame the
		game instance ticks, and the world state gets the value right away, so the first INFO the filter tests
		already answers with it. The value is printed once per quest, so two runs of the same set can be compared
		line by line. */
	void FixRandom100(UMwWorldState* State, const FString& Id)
	{
		if (IConsoleVariable* Cvar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.random100")))
		{
			Cvar->Set(FixedRandom100);
		}
		State->SetGlobal(TEXT("random100"), static_cast<double>(FixedRandom100));
		UE_LOG(LogMw, Display, TEXT("quest_run %s: random100 fixed to %d"), *Id, FixedRandom100);
	}

	bool EndQuest(bool bOk, const FString& Reason)
	{
		const FString& Id = Runner.Ids[Runner.Quest];
		if (bOk)
		{
			UE_LOG(LogMw, Display, TEXT("quest_run %s: PASS seeded: %s"), *Id,
				Runner.SeedLines.Num() > 0 ? *FString::Join(Runner.SeedLines, TEXT(" ")) : TEXT("none"));
			++Runner.Passed;
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("quest_run %s: FAIL step %d %s %s"), *Id, Runner.Step + 1, *Runner.FailOp, *Reason);
		}
		++Runner.Quest;
		Runner.Step = 0;
		Runner.Phase = FRunner::EPhase::Reset;
		Runner.Session.Reset();
		Runner.SessionActor.Reset();
		Runner.CellKey.Reset();
		Runner.SessionTopic.Reset();
		Runner.MidwayActor.Reset();
		Runner.MidwayTopic.Reset();
		Runner.MidwayStep = 0;
		Runner.SeedLines.Reset();
		Runner.PlayerLevel = 1;
		Runner.PlayerRace.Reset();
		Runner.bFemale = false;
		Runner.PlayerCell.Reset();
		Runner.CrimeLevel = 0;
		Runner.bTalkedToPc = false;
		return true;
	}

	bool FinishBatch()
	{
		UE_LOG(LogMw, Display, TEXT("quest_batch: %d/%d"), Runner.Passed, Runner.Ids.Num());
		if (Runner.bQuit)
		{
			const bool bFailed = Runner.Passed < Runner.Ids.Num();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	bool TickQuest(float)
	{
		UWorld* World = QuestWorld();
		if (World == nullptr)
		{
			return true;
		}
		AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
		UMwGameInstance* Instance = World->GetGameInstance() ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		UMwWorldState* State = UMwWorldState::Get(World);
		if (Mode == nullptr || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
		{
			if (--Runner.WaitFrames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Error, TEXT("quest_run: no game mode, game instance or world state"));
			return FinishBatch();
		}

		if (Runner.Phase == FRunner::EPhase::Travel)
		{
			const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			const bool bArrived = FObjectKey(World) != Runner.FromWorld;
			if (bArrived && Mode->HasScene() && Mode->IsSceneReady() && (Loader == nullptr || Loader->IsIdle()))
			{
				// The cell of the goto is built: the same step runs again and puts the pawn at the reference.
				Runner.Phase = FRunner::EPhase::Step;
				return true;
			}
			if (--Runner.TravelFrames > 0)
			{
				return true;
			}
			Runner.Session.Reset();
			Runner.FailOp = TEXT("goto");
			return EndQuest(false, FString::Printf(TEXT("cell %s did not build"), *Runner.TravelCell));
		}

		/* The midway save and load of spec 9 point 4. It is looked at before the general wait for the scene: the
		   load opens a travel, and the frames of that travel belong to the midway wait, not to Runner.WaitFrames,
		   which would otherwise end the whole batch. */
		if (Runner.Phase == FRunner::EPhase::Midway)
		{
			if (!Mode->HasScene() || !Mode->IsSceneReady())
			{
				if (--Runner.MidwayFrames > 0)
				{
					return true;
				}
				Runner.FailOp = TEXT("midway");
				return EndQuest(false, TEXT("the scene of the midway save never became ready"));
			}
			FString Reason;
			if (!MidwaySaveAndLoad(World, Reason))
			{
				Runner.FailOp = TEXT("midway");
				return EndQuest(false, Reason);
			}
			Runner.MidwayFrames = 1800;
			Runner.Phase = FRunner::EPhase::MidwayWait;
			return true;
		}

		if (Runner.Phase == FRunner::EPhase::MidwayWait)
		{
			UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			const bool bReady = Mode->HasScene() && Mode->IsSceneReady() && (Loader == nullptr || Loader->IsIdle())
				&& (Ui == nullptr || !Ui->bLoadingVisible());
			if (bReady)
			{
				UE_LOG(LogMw, Display, TEXT("quest_run %s: midway save+load at step %d"), *Runner.Ids[Runner.Quest],
					Runner.MidwayStep);
				Runner.Phase = FRunner::EPhase::Step;
				return true;
			}
			if (--Runner.MidwayFrames > 0)
			{
				return true;
			}
			Runner.FailOp = TEXT("midway");
			return EndQuest(false, TEXT("the cells of the midway load never became ready"));
		}

		if (!Mode->HasScene() || !Mode->IsSceneReady())
		{
			if (--Runner.WaitFrames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Error, TEXT("quest_run: the scene never became ready"));
			return FinishBatch();
		}

		if (Runner.Quest >= Runner.Ids.Num())
		{
			return FinishBatch();
		}

		if (Runner.Phase == FRunner::EPhase::Reset)
		{
			State->ResetToWorldStart(Instance->Content.Get());
			FixRandom100(State, Runner.Ids[Runner.Quest]);
			Runner.Phase = FRunner::EPhase::Step;
			Runner.Step = 0;
			return true;
		}

		const FRoute* Route = Runner.Routes.Find(Runner.Ids[Runner.Quest].ToLower());
		if (Route == nullptr)
		{
			Runner.FailOp = TEXT("route");
			return EndQuest(false, TEXT("no route in quest_routes.json"));
		}
		if (!Route->Reason.IsEmpty())
		{
			Runner.FailOp = TEXT("route");
			return EndQuest(false, FString::Printf(TEXT("the route is not playable: %s"), *Route->Reason));
		}
		if (Runner.Step >= Route->Steps.Num())
		{
			return EndQuest(true, FString());
		}

		const FRouteStep& Step = Route->Steps[Runner.Step];
		const FMwContent& Content = *Instance->Content;
		FString Detail;
		FString Reason;
		bool bOk = true;

		if (Step.Op == TEXT("goto"))
		{
			/* A goto leaves the room, so the conversation of the speaker we were talking to is over. The simulator
			   of tools/tes3tool/quest_routes.py closes it the same way (close_session before a goto), and OpenMW
			   ends the dialogue when the player moves to another cell. Without this the session of the old speaker
			   stays open, its button list is the one of the last answer, and a later choose of the new speaker has
			   nothing to click (runtime step 28 portion 3b, HR_RedasTomb). */
			CloseConversation();
			const FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, Step.Cell);
			const FString Key = Target.Kind == EMwCellKind::Interior ? Target.File : Step.Cell;
			const AMwCell* BuiltCell = FindCell(World, Key);
			if (Target.Kind == EMwCellKind::None)
			{
				bOk = false;
				Reason = FString::Printf(TEXT("the scene has no cell %s"), *Step.Cell);
			}
			else if (BuiltCell == nullptr)
			{
				Runner.FromWorld = FObjectKey(World);
				Runner.TravelCell = Step.Cell;
				Runner.TravelFrames = 1800;
				Instance->Travel(World, Target);
				Runner.Phase = FRunner::EPhase::Travel;
				StepLine(Runner.Step + 1, Step, FString::Printf(TEXT("travelling to %s"), *Step.Cell));
				return true;
			}
			else
			{
				// The key the built cell answers by, which is what the components of the cell carry.
				Runner.CellKey = Key;
				UMwActorColliderComponent* Actor = FindActor(World, Key, Step.BaseId);
				UMwActivatableComponent* Item = FindActivatable(World, Key, Step.RefNum, Step.BaseId);
				if (Actor == nullptr && Item == nullptr)
				{
					bOk = false;
					Reason = FString::Printf(TEXT("no built reference %s ref %u in %s"), *Step.BaseId,
						Step.RefNum, *Step.Cell);
				}
				else
				{
					PlacePawn(World, Step.PosMw, BuiltCell->PlacementOffset);
					Detail = FString::Printf(TEXT("%s ref %u %s at %s"), *Step.Cell, Step.RefNum, *Step.BaseId,
						*Step.PosMw.ToString());
				}
			}
		}
		else if (Step.Op == TEXT("seed"))
		{
			bOk = ApplySeed(State, Content, Step, Reason);
			if (bOk)
			{
				// A seed of the player (level, crime level, ...) names no record, so it is said without an id.
				const FString Who = Step.Id.IsEmpty() ? Step.What : FString::Printf(TEXT("%s %s"), *Step.What, *Step.Id);
				Runner.SeedLines.Add(Who);
				const FString Amount = Step.Count > 0 ? FString::Printf(TEXT("x%d"), Step.Count)
					: (Step.Index > 0 ? FString::Printf(TEXT("index %d"), Step.Index)
						: FString::Printf(TEXT("value %.0f"), Step.Value));
				Detail = FString::Printf(TEXT("%s %s"), *Who, *Amount);
			}
		}
		else if (Step.Op == TEXT("talk") || Step.Op == TEXT("ask") || Step.Op == TEXT("choose"))
		{
			if (!OpenConversation(World, State, Content, Step, Reason))
			{
				bOk = false;
			}
			else if (Step.Op == TEXT("ask"))
			{
				Runner.Session->RefreshPlayerFromWorld();
Runner.Session->AskTopic(Step.Topic);
				Runner.SessionTopic = Step.Topic;
				Detail = FString::Printf(TEXT("%s info %s: %s"), *Step.Topic, *Step.Info, *LastAnswer(*Runner.Session));
			}
			else if (Step.Op == TEXT("choose"))
			{
				if (Runner.SessionTopic.IsEmpty())
				{
					bOk = false;
					Reason = TEXT("choose before any topic was asked");
				}
				else
				{
					// The click can only land on a button the last answer really showed: the Choice lines the
					// session has open. A goto or another speaker closed the conversation, so nothing is offered.
					FString Offered;
					bool bOffered = false;
					for (const FMwDialogueChoice& Button : Runner.Session->View().Choices)
					{
						if (!Offered.IsEmpty())
						{
							Offered += TEXT(", ");
						}
						Offered += FString::Printf(TEXT("%d"), Button.Number);
						if (Button.Number == Step.Number)
						{
							bOffered = true;
						}
					}
					if (!bOffered)
					{
						bOk = false;
						Reason = FString::Printf(TEXT("choice %d not offered (offered: %s)"), Step.Number,
							Offered.IsEmpty() ? TEXT("none") : *Offered);
					}
					if (bOk)
					{
						Runner.Session->RefreshPlayerFromWorld();
						Runner.Session->Choose(Step.Number);
						if (!Step.Topic.IsEmpty())
						{
							Runner.SessionTopic = Step.Topic;
						}
						Detail = FString::Printf(TEXT("choice %d info %s: %s"), Step.Number, *Step.Info,
							*LastAnswer(*Runner.Session));
					}
				}
			}
			else
			{
				Detail = FString::Printf(TEXT("greeting: %s"), *LastAnswer(*Runner.Session));
			}
		}
		else if (Step.Op == TEXT("activate"))
		{
			UMwActivatableComponent* Item = FindActivatable(World, Step.Cell, Step.RefNum, Step.Ref);
			if (Item == nullptr)
			{
				bOk = false;
				Reason = FString::Printf(TEXT("no built activatable reference %s in %s"), *Step.Ref, *Step.Cell);
			}
			else
			{
				FMwLookTarget Target;
				Target.Activatable = Item;
				FString Message;
				const bool bDone = MwActivate(World, Target, Message, EMwActivateSource::Player);
				Detail = FString::Printf(TEXT("%s %s"), *Item->Describe(), bDone ? TEXT("activated") : TEXT("nothing"));
				if (!bDone)
				{
					bOk = false;
					Reason = FString::Printf(TEXT("activate did nothing: %s"), *Message);
				}
			}
		}
		else
		{
			bOk = false;
			Reason = FString::Printf(TEXT("unknown step op %s"), *Step.Op);
		}

		if (!bOk)
		{
			Runner.FailOp = Step.Op;
			return EndQuest(false, Reason);
		}

		StepLine(Runner.Step + 1, Step, Detail);

		if (Step.bExpect)
		{
			const int32 Actual = State->JournalIndex(Runner.Ids[Runner.Quest]);
			if (Actual != Step.Expect)
			{
				Runner.FailOp = Step.Op;
				const FString Info = Runner.Session.IsValid() ? LastAnswer(*Runner.Session) : FString();
				FString Mismatch = FString::Printf(TEXT("journal at %d expected %d"), Actual, Step.Expect);
				if (!Info.IsEmpty())
				{
					Mismatch += FString::Printf(TEXT(" info: %s"), *Info);
				}
				return EndQuest(false, Mismatch);
			}
		}

		++Runner.Step;

		/* Spec 9 point 4: the save and the load of the middle of the route. They come after step floor(N/2), at the
		   first boundary from that point on where the conversation is closed and the cells of the cell are built: a
		   dialogue session is not part of the save (spec 9 point 4), and closing it in the middle of an ask-choose
		   chain leaves the next choose with nothing to click - the first attempt of the mode failed BM_Falmer,
		   BM_Tymvaul and HT_FyrMessage exactly there. A route of one step has no middle. */
		if (GMwQuestSaveMidway.GetValueOnGameThread() != 0 && Route->Steps.Num() > 1
			&& Runner.Step >= Route->Steps.Num() / 2 && Runner.MidwayStep == 0 && Runner.Session == nullptr)
		{
			Runner.MidwayStep = Runner.Step;
			Runner.Phase = FRunner::EPhase::Midway;
			return true;
		}
		return true;
	}
}

namespace MwQuestRun
{
	bool IsRunning()
	{
		return Runner.bStarted && Runner.Quest < Runner.Ids.Num();
	}

	void Start(const TArray<FString>& Args, bool bBatch)
	{
		FString Path;
		for (const FString& Arg : Args)
		{
			if (Arg == TEXT("quit"))
			{
				Runner.bQuit = true;
				continue;
			}
			if (bBatch)
			{
				Path = Arg;
			}
			else
			{
				Runner.Ids.Add(Arg);
			}
		}
		if (bBatch)
		{
			if (Path.IsEmpty())
			{
				UE_LOG(LogMw, Error, TEXT("quest_batch: FAIL no file of ids given"));
				ExitOnQuit();
				return;
			}
			const FString Full = ResolveIdFile(Path);
			FString Error;
			if (!LoadIdFile(Full, Runner.Ids, Error))
			{
				UE_LOG(LogMw, Error, TEXT("quest_batch: FAIL %s"), *Error);
				ExitOnQuit();
				return;
			}
		}
		if (Runner.Ids.Num() == 0)
		{
			UE_LOG(LogMw, Error, TEXT("quest_run: FAIL no quest id given"));
			ExitOnQuit();
			return;
		}
		FString Error;
		if (!LoadRoutes(Runner.Ids, Error))
		{
			UE_LOG(LogMw, Error, TEXT("quest_run: FAIL %s"), *Error);
			ExitOnQuit();
			return;
		}
		/* Decision 5: the roll of random100 is fixed before every quest of the batch (FixRandom100 below), so a
		dialogue that tests it answers the same way in every run of the set. */
		UE_LOG(LogMw, Display, TEXT("quest_run: %d quests from %s, midway save+load %s"), Runner.Ids.Num(), *RoutesFile(),
			GMwQuestSaveMidway.GetValueOnGameThread() != 0 ? TEXT("on") : TEXT("off"));
		Runner.bStarted = true;
		Runner.Phase = FRunner::EPhase::Reset;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float Delta) -> bool
		{
			return TickQuest(Delta);
		}));
	}
}
