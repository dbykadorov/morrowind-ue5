// Copyright (c) Morrowind Contributors. See LICENSE.

// The save format of roadmap stage 9, portion S1 (Data/MwSaveFormat.h): the round trip of a state where every
// field the format writes holds something, the tripwire for a field added to UMwWorldState and forgotten in the
// format, the refusals of a broken file and of a newer format, the unknown key that is only a warning, and the
// doubles that come back exactly as they were written.

#include "Components/BoxComponent.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDialogue.h"
#include "Data/MwEnvironment.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Data/MwPlayer.h"
#include "Data/MwSaveFormat.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptWorld.h"
#include "World/MwWorldState.h"

namespace MwSaveTest
{
	/* A dialogue store of two topics, enough for the journal of the round trip: one quest topic with two INFOs
	   that carry a journal index, and one plain topic with the answer an actor gave. The texts hold no %defines,
	   so the entry the journal keeps is the text of the INFO as it is. */
	MwDialogue::FStore MakeStore()
	{
		MwDialogue::FStore Store;

		MwDialogue::FDialogue Quest;
		Quest.Id = TEXT("MS_FargothRing");
		Quest.TypeName = TEXT("journal");
		MwDialogue::FInfo First;
		First.Id = TEXT("info_ring_1");
		First.JournalIndex = 1;
		First.Text = TEXT("I found the ring in the water.");
		First.QuestStatus = TEXT("none");
		MwDialogue::FInfo Second;
		Second.Id = TEXT("info_ring_2");
		Second.JournalIndex = 2;
		Second.Text = TEXT("Tharen wants the ring back.");
		Second.QuestStatus = TEXT("finished");
		Quest.Infos = {First, Second};
		Store.Topics.Add(TEXT("ms_fargothring"), Quest);
		Store.Order.Add(TEXT("ms_fargothring"));

		MwDialogue::FDialogue Topic;
		Topic.Id = TEXT("ring");
		Topic.TypeName = TEXT("topic");
		MwDialogue::FInfo Answer;
		Answer.Id = TEXT("info_answer_1");
		Answer.JournalIndex = -1;
		Answer.Text = TEXT("A ring, yes, I saw one in the water.");
		Topic.Infos = {Answer};
		Store.Topics.Add(TEXT("ring"), Topic);
		Store.Order.Add(TEXT("ring"));

		return Store;
	}

	// The script records the tests give the frame world: one the startup starts, two started on a reference.
	FMwContent TestContent()
	{
		FMwContent Content;
		Content.Files = { TEXT("Morrowind.esm"), TEXT("Tribunal.esm") };
		Content.ScriptSources.Add(TEXT("main"), TEXT("Begin Main\n short timer\n set timer to 1\nEnd Main"));
		Content.ScriptSources.Add(TEXT("sign_rotate"), TEXT("Begin SignRotate\n float angle\n short timer\n set angle to 45.5\n set timer to 2\nEnd SignRotate"));
		Content.ScriptSources.Add(TEXT("quest_start"), TEXT("Begin QuestStart\n long state\n float seconds\n set state to 3\n set seconds to 1e-9\nEnd QuestStart"));
		return Content;
	}

	/* Two global scripts that run besides the one the startup started: the scripts section of spec 6.1 writes
	   every running script with its target and the values its locals hold. */
	void FillScripts(FMwScriptWorld& FrameWorld)
	{
		FrameWorld.AddStartup();
		FString Error;
		FrameWorld.RestoreGlobalScript(TEXT("sign_rotate"), TEXT("sign_01"),
										 { TPair<FString, double>(TEXT("angle"), 45.0),
										   TPair<FString, double>(TEXT("timer"), 2.0) }, Error);
			FrameWorld.RestoreGlobalScript(TEXT("quest_start"), TEXT("fargoth"),
										 { TPair<FString, double>(TEXT("state"), 3.0),
										   TPair<FString, double>(TEXT("seconds"), 1e-9) }, Error);
	}

	// A world in which every field the format writes holds something.
	void FillState(UMwWorldState& State, const MwDialogue::FStore& Store, FMwEnvironment& Environment,
				   FMwScriptWorld& FrameWorld)
	{
		FMwGameTime Clock;
		Clock.Hour = 10.5;
		Clock.Day = 16;
		Clock.Month = 7;
		Clock.Year = 42;
		Clock.DaysPassed = 1;
		State.SetGameClock(Clock);

		// The taken references and the inventory they left behind.
		State.Take(TEXT("0,0"), 12, TEXT("ring_fargoth"), 1);
		State.Take(TEXT("Seyda Neen"), 5, TEXT("bucket"), 2);

		// An opened container: what the barrel the player looked into holds.
		MwItems::FContents Contents;
		MwLeveled::FInventoryEntry Entry;
		Entry.Id = TEXT("bread");
		Entry.Count = 3;
		Contents.Items.Add(Entry);
		MwLeveled::FInventoryRoll Roll;
		Roll.Id = TEXT("bread");
		Roll.Count = 3;
		Roll.Kind = MwLeveled::EKind::Item;
		Roll.Why = TEXT("each");
		Roll.Depth = 0;
		Roll.List = TEXT("levi_bread");
		Contents.Rolls.Add(Roll);
		Contents.Seed = 1234567890123456789ULL;
		Contents.State = 9876543210987654321ULL;
		State.SetContainer(TEXT("Seyda Neen"), 7, Contents);

		State.Give(TEXT("ring"), 2);

		FMwPlayer Character;
		Character.Name = TEXT("Terun Marbrus");
		Character.Race = TEXT("Dark Elf");
		Character.bFemale = false;
		Character.Class = TEXT("Alchemist");
		Character.Level = 1;
		FMwPlayerFaction Faction;
		Faction.Id = TEXT("Thieves Guild");
		Faction.Rank = 2;
		Character.Factions.Add(Faction);
		State.SetPlayer(Character);

		State.LearnTopic(TEXT("Ring"));
		State.SetNpcDisposition(TEXT("Fargoth"), 60);
		State.SetNpcDead(TEXT("barbarian"), 1);
		State.SetReputation(TEXT("player"), 3);
		State.SetPlayerFactionRank(TEXT("Thieves Guild"), 2);
		State.SetPlayerFactionRep(TEXT("Thieves Guild"), 10);
		State.SetPlayerFactionsSeeded(true);
		State.SetDisabled(TEXT("door_01"), true);

		// The journal: two quest entries and the answer of one topic.
		State.AddJournalEntry(Store, TEXT("MS_FargothRing"), 1, TEXT("player"));
		State.AddJournalEntry(Store, TEXT("MS_FargothRing"), 2, TEXT("Fargoth"));
		State.AddTopicEntry(Store, TEXT("ring"), TEXT("info_answer_1"), TEXT("Fargoth"));

		// The inventory of a person a script touched, and the frame world that rolled it.
		UMwWorldState::FSlot NpcSlot;
		NpcSlot.Id = TEXT("ring");
		NpcSlot.Count = 1;
		State.SetNpcSlots(TEXT("fargoth"), {NpcSlot});
		FrameWorld.MarkNpcSeeded(TEXT("fargoth"));

		State.SetGlobal(TEXT("quest_flag"), 1.0);
		State.SetGlobal(TEXT("random100"), 42.0);

		// The locals of two references.
		TSharedPtr<TMap<FString, double>> FirstLocals = State.MutableScriptLocals(TEXT("fargoth"));
		FirstLocals->Add(TEXT("state"), -1.0);
		FirstLocals->Add(TEXT("timer"), 0.1);
		TSharedPtr<TMap<FString, double>> SecondLocals = State.MutableScriptLocals(TEXT("npc_two"));
		SecondLocals->Add(TEXT("seconds"), 1e-9);

		FillScripts(FrameWorld);

		Environment.Time = Clock;
		Environment.Timescale = 30.0;
		Environment.Weather.Current = 3;
		Environment.Weather.Next = 5;
		Environment.Weather.Queued = 1;
		Environment.Weather.Factor = 0.25;
		Environment.Region = TEXT("vardenfell");
		Environment.RegionWeather.Add(TEXT("brenn"), 4);
		Environment.RegionWeather.Add(TEXT("vardenfell"), 3);
		Environment.HoursToWeatherChange = 1.5;
		Environment.WindSpeed = 12.5;
		Environment.CurrentWindSpeed = 7.0;
		Environment.NextWindSpeed = -0.0;
		Environment.Random.Initialize(987654);
	}

	MwSave::FPlayerSection TestPlayer()
	{
		MwSave::FPlayerSection Player;
		Player.CellKey = TEXT("Seyda Neen");
		Player.Pos = FVector(100.5, -20.25, 3000.0);
		Player.Rot = FVector(0.0, 0.0, 90.0);
		Player.Mode = TEXT("walk");
		return Player;
	}

	// The text of a state with the real clock of the header cut out: two captures a second apart must compare.
	FString SnapshotText(const MwSave::FSnapshot& Snapshot, const FString& Stamp)
	{
		MwSave::FSnapshot Copy = Snapshot;
		Copy.Header.SavedAt = Stamp;
		return MwSave::ToJson(Copy);
	}
}

// ------------------------------------------------------------------ the round trip of every field

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveRoundTripTest, "MorrowindUE.Save.RoundTrip", MW_TEST_FLAGS)
bool FMwSaveRoundTripTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	FMwEnvironment Environment;
	MwSaveTest::FillState(*State, Store, Environment, FrameWorld);
	const MwSave::FPlayerSection Player = MwSaveTest::TestPlayer();

	const MwSave::FSnapshot Before = MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("test"));
	const FString TextA = MwSaveTest::SnapshotText(Before, TEXT("2026-11-17 08:00:00"));

	// Read the whole file, then apply it to a state that has nothing in it.
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!MwSave::FromJson(TextA, Parsed, Error, Warnings))
	{
		AddError(FString::Printf(TEXT("the file the format wrote does not read back: %s"), *Error));
		return false;
	}
	if (!TestTrue(TEXT("no warning about a key the writer itself wrote"), Warnings.IsEmpty()))
	{

	}

	UMwWorldState* Clean = NewObject<UMwWorldState>(Instance);
	FMwEnvironment CleanEnvironment;
	FMwScriptWorld CleanFrameWorld(*Clean, Content, &Store);
	if (!MwSave::Apply(Parsed, *Clean, CleanEnvironment, &Store, &CleanFrameWorld, Error))
	{
		AddError(FString::Printf(TEXT("the snapshot did not apply: %s"), *Error));
		return false;
	}

	const MwSave::FSnapshot After = MwSave::Capture(*Clean, CleanEnvironment, &Content, &CleanFrameWorld, Player, TEXT("test"));
	const FString TextB = MwSaveTest::SnapshotText(After, TEXT("2026-11-17 08:00:00"));

	TestEqual(TEXT("the world, the environment and the player read back as they were written"), TextB, TextA);

	// Every field the round trip filled is still filled after the load.
	TestEqual(TEXT("two taken references"), Clean->TakenCount(), 2);
	TestEqual(TEXT("one opened container"), Clean->OpenedContainers().Num(), 1);
	TestEqual(TEXT("three stacks of inventory"), Clean->SlotCount(), 3);
	TestEqual(TEXT("the ring is still in the bag"), Clean->Count(TEXT("ring")), 2);
	TestEqual(TEXT("one known topic"), Clean->KnownTopics().Num(), 1);
	TestEqual(TEXT("one disposition"), Clean->Dispositions().Num(), 1);
	TestEqual(TEXT("one dead reference"), Clean->DeadReferences().Num(), 1);
	TestEqual(TEXT("one reputation"), Clean->ReputationTable().Num(), 1);
	TestEqual(TEXT("one faction rank"), Clean->PlayerFactionRanks().Num(), 1);
	TestEqual(TEXT("one faction reputation"), Clean->FactionReputationTable().Num(), 1);
	TestEqual(TEXT("one disabled reference"), Clean->DisabledRefs().Num(), 1);
	TestEqual(TEXT("two journal entries"), Clean->JournalEntries().Num(), 2);
	TestEqual(TEXT("one quest"), Clean->JournalModel().Quests().Num(), 1);
	TestEqual(TEXT("one topic"), Clean->JournalModel().Topics().Num(), 1);
	TestEqual(TEXT("one npc inventory"), Clean->NpcInventoryTable().Num(), 1);
	TestEqual(TEXT("one seeded npc"), CleanFrameWorld.SeededNpcIds().Num(), 1);
	TestEqual(TEXT("three running global scripts"), CleanFrameWorld.RunningGlobalScripts(), 3);
	TestTrue(TEXT("the script the startup started still runs"), CleanFrameWorld.IsGlobalScriptRunning(TEXT("main")));
	TestEqual(TEXT("two globals"), Clean->GlobalValues().Num(), 2);
	TestEqual(TEXT("two references with locals"), Clean->ScriptLocalsTable().Num(), 2);
	TestEqual(TEXT("the quest index"), Clean->JournalIndex(TEXT("MS_FargothRing")), 2);
	TestEqual(TEXT("the weather of the region"), CleanEnvironment.Weather.Current, 3);
	TestEqual(TEXT("the seed of the random stream"), CleanEnvironment.Random.GetCurrentSeed(), 987654);
	return true;
}

// ------------------------------------------------------------------ the gamehour global of a stale clock

/* Spec 6.2: the clock of the world is authoritative. A save written by an older build could hold stale
   "gamehour", "day" and "month" globals (9, 16, 7) beside a World.Clock of 7.25 on day 1 of month 8, a
   date rollover the older build never mirrored; the load applies the globals first and the clock after,
   so the clock wins and the globals read 7.25, 1 and 8 again. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveScriptClockTest, "MorrowindUE.Save.ScriptClock", MW_TEST_FLAGS)
bool FMwSaveScriptClockTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	FMwEnvironment Environment;
	MwSaveTest::FillState(*State, Store, Environment, FrameWorld);

	// The globals a script reads: gamehour 9, day 16 and month 7 (stale), and dayspassed 41, then the
	// clock moves to 7.25 on day 1 of month 8.
	State->SetGlobal(TEXT("gamehour"), 9.0);
	State->SetGlobal(TEXT("day"), 16.0);
	State->SetGlobal(TEXT("month"), 7.0);
	State->SetGlobal(TEXT("dayspassed"), 41.0);
	FMwGameTime Clock = State->GameClock();
	Clock.Hour = 7.25;
	Clock.Day = 1;
	Clock.Month = 8;
	Clock.DaysPassed = 8;
	State->SetGameClock(Clock);
	TestEqual(TEXT("the clock mirrors into the gamehour global"), State->Global(TEXT("gamehour")), 7.25);
	TestEqual(TEXT("the clock mirrors into the day global"), State->Global(TEXT("day")), 1.0);
	TestEqual(TEXT("the clock mirrors into the month global"), State->Global(TEXT("month")), 8.0);
	TestEqual(TEXT("dayspassed keeps its value"), State->Global(TEXT("dayspassed")), 41.0);

	// The stale snapshot: the globals written as 9, 16 and 7 while the clock of the world holds 7.25
	// on day 1 of month 8. Restore the stale date deliberately before the capture.
	State->SetGlobal(TEXT("gamehour"), 9.0);
	State->SetGlobal(TEXT("day"), 16.0);
	State->SetGlobal(TEXT("month"), 7.0);
	Environment.Time = Clock;
	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
													  MwSaveTest::TestPlayer(), TEXT("test"));

	UMwWorldState* Clean = NewObject<UMwWorldState>(Instance);
	FMwEnvironment CleanEnvironment;
	FMwScriptWorld CleanFrameWorld(*Clean, Content, &Store);
	FString Error;
	if (!MwSave::Apply(Snapshot, *Clean, CleanEnvironment, &Store, &CleanFrameWorld, Error))
	{
		AddError(FString::Printf(TEXT("the snapshot did not apply: %s"), *Error));
		return false;
	}

	TestEqual(TEXT("the clock wins over the stale gamehour global"), Clean->Global(TEXT("gamehour")), 7.25);
	TestEqual(TEXT("the clock wins over the stale day global"), Clean->Global(TEXT("day")), 1.0);
	TestEqual(TEXT("the clock wins over the stale month global"), Clean->Global(TEXT("month")), 8.0);
	TestEqual(TEXT("dayspassed reads back"), Clean->Global(TEXT("dayspassed")), 41.0);
	TestEqual(TEXT("the environment takes the hour of the clock"), CleanEnvironment.Time.Hour, 7.25);
	return true;
}

// ------------------------------------------------------------------ the scripts of a reset (S3)

/* Spec 6.2 point 3: a load runs ResetToWorldStart before it applies the file. Before S3 the reset only added the
   startup scripts to whatever was already running: a script the player started after the save stayed running with
   the locals of its run, and the locals of Main kept the values the world had written. After the reset the global
   scripts are exactly those of a new game: all stopped, the startup ones started again with fresh locals. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveResetScriptsTest, "MorrowindUE.Save.ResetScripts", MW_TEST_FLAGS)
bool FMwSaveResetScriptsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	/* The frame world of the state is what a load resets, so the test builds it through UMwWorldState. The load
	   order has no ESM file to read: the dialogue store of an empty order is empty, and ScriptFrameWorld still
	   makes the frame world of the script records it carries. */
	FMwContent Content;
	Content.ScriptSources.Add(TEXT("main"), TEXT("Begin Main\n short timer\n set timer to 1\nEnd Main"));
	Content.ScriptSources.Add(TEXT("sign_rotate"), TEXT("Begin SignRotate\n float angle\n short timer\nEnd SignRotate"));
	FMwEnvironment Environment;
	FString Error;
	FMwScriptWorld* FrameWorld = State->ScriptFrameWorld(Content, Error);
	if (!TestNotNull(TEXT("the frame world of the load order"), FrameWorld))
	{
		return false;
	}
	// ScriptFrameWorld ran AddStartup: Main is running. A script the player started on a reference is added on top,
	// and Main's own local holds a value the world wrote.
	FrameWorld->RestoreGlobalScript(TEXT("sign_rotate"), TEXT("sign_01"),
		{ TPair<FString, double>(TEXT("angle"), 45.0), TPair<FString, double>(TEXT("timer"), 2.0) }, Error);
	FrameWorld->RestoreGlobalScript(TEXT("main"), TEXT("player"),
		{ TPair<FString, double>(TEXT("timer"), 7.0) }, Error);
	TestEqual(TEXT("two global scripts run before the reset"), FrameWorld->RunningGlobalScripts(), 2);

	State->ResetToWorldStart(&Content);

	TestEqual(TEXT("only the startup script runs after the reset"), FrameWorld->RunningGlobalScripts(), 1);
	TestTrue(TEXT("Main runs, as in a new game"), FrameWorld->IsGlobalScriptRunning(TEXT("main")));
	TestFalse(TEXT("the script the player started is gone"), FrameWorld->IsGlobalScriptRunning(TEXT("sign_rotate")));

	TArray<FMwGlobalScriptSave> Running;
	FrameWorld->RunningGlobalScriptsSnapshot(Running);
	if (!TestEqual(TEXT("one running script"), Running.Num(), 1))
	{
		return false;
	}
	bool bFreshLocals = false;
	for (const FMwGlobalScriptSave& Script : Running)
	{
		for (const TPair<FString, double>& Local : Script.Locals)
		{
			if (Local.Key == TEXT("timer") && Local.Value == 0.0)
			{
				bFreshLocals = true;
			}
			if (Local.Key == TEXT("timer") && Local.Value == 7.0)
			{
				AddError(TEXT("the local of Main kept the value the old run wrote"));
				return false;
			}
		}
	}
	TestTrue(TEXT("the locals of Main are the fresh ones of a new game"), bFreshLocals);

	// The scripts of the reset are the scripts of a world that has never played.
	UMwWorldState* Fresh = NewObject<UMwWorldState>(Instance);
	FMwScriptWorld* FreshWorld = Fresh->ScriptFrameWorld(Content, Error);
	if (!TestNotNull(TEXT("the frame world of a new game"), FreshWorld))
	{
		return false;
	}
	const MwSave::FSnapshot AfterReset = MwSave::Capture(*State, Environment, &Content, FrameWorld,
		MwSaveTest::TestPlayer(), TEXT("reset"));
	const MwSave::FSnapshot NewGame = MwSave::Capture(*Fresh, Environment, &Content, FreshWorld,
		MwSaveTest::TestPlayer(), TEXT("reset"));
	MwSave::FSnapshot OnlyScriptsAfter = AfterReset;
	MwSave::FSnapshot OnlyScriptsNew = NewGame;
	OnlyScriptsAfter.World = MwSave::FWorldSection();
	OnlyScriptsAfter.Environment = MwSave::FEnvironmentSection();
	OnlyScriptsNew.World = MwSave::FWorldSection();
	OnlyScriptsNew.Environment = MwSave::FEnvironmentSection();
	TestEqual(TEXT("the scripts section of the reset is the scripts section of a new game"),
		MwSaveTest::SnapshotText(OnlyScriptsAfter, TEXT("2026-11-17 08:00:00")),
		MwSaveTest::SnapshotText(OnlyScriptsNew, TEXT("2026-11-17 08:00:00")));
	return true;
}

// ------------------------------------------------------------------ the forgotten field

/* Two guards. The first is the static_assert in Data/MwSaveFormat.cpp: a field added to UMwWorldState changes its
   size, and the build stops with "UMwWorldState grew". The second is this test: it prints the size and counts the
   keys of the world section against the manifest of the writer, so a key the manifest promises but the writer
   does not put in the file is caught too. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveFieldGuardTest, "MorrowindUE.Save.FieldGuard", MW_TEST_FLAGS)
bool FMwSaveFieldGuardTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	const size_t OwnSize = sizeof(UMwWorldState) - sizeof(UGameInstanceSubsystem);
	if (OwnSize != MwSave::WorldStateFieldSize)
	{
		AddError(FString::Printf(TEXT("UMwWorldState owns %zu bytes of fields and MwSave::WorldStateFieldSize says "
						"%zu (the object is %zu, its base %zu): the format must write every field of the state"),
						OwnSize, MwSave::WorldStateFieldSize, sizeof(UMwWorldState), sizeof(UGameInstanceSubsystem)));
		return false;
	}

	FMwContent Content;
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, nullptr);
	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("guard"));
	const FString Text = MwSave::ToJson(Snapshot);

	for (const FString& Name : MwSave::WorldFieldNames())
	{
		if (!Text.Contains(FString::Printf(TEXT("\"%s\":"), *Name)))
		{
			AddError(FString::Printf(TEXT("the world section does not write \"%s\""), *Name));
			return false;
		}
	}

	TSharedPtr<FJsonObject> Root;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root);
	const TSharedPtr<FJsonObject>* World = nullptr;
	if (Root.IsValid() && Root->TryGetObjectField(TEXT("world"), World))
	{
		TestEqual(TEXT("the number of keys of the world section"), static_cast<int32>((*World)->Values.Num()),
					static_cast<int32>(MwSave::WorldFieldNames().Num()));
	}

	return true;
}

// ------------------------------------------------------------------ the refusals

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveBrokenFileTest, "MorrowindUE.Save.BrokenFile", MW_TEST_FLAGS)
bool FMwSaveBrokenFileTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	FMwContent Content;
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, nullptr);
	const MwSave::FPlayerSection Player = MwSaveTest::TestPlayer();
	const FString Before = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("x")));

	const TArray<FString> Bad = {
		TEXT("{ \"format\": 1, \"world\": { "),
		TEXT("{ \"format\": 5, \"world\": {} }"),
		TEXT("{ \"format\": 1, \"world\": { \"taken\": { \"cell\": \"0,0\" } } }"),
		TEXT("{ \"format\": 1, \"world\": { \"taken\": [ { \"cell\": 5 } ] } }"),
		TEXT("not json at all"),
		TEXT("")
	};

	for (const FString& Text : Bad)
	{
		MwSave::FSnapshot Parsed;
		FString Error;
		TArray<FString> Warnings;
		const bool bRead = MwSave::FromJson(Text, Parsed, Error, Warnings);
		TestFalse(FString::Printf(TEXT("a broken file is refused: %.40s"), *Text), bRead);
		TestTrue(TEXT("the refusal says what is wrong"), !Error.IsEmpty());
		// Apply is only reached when the whole file read, so the state is untouched.
		const FString After = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("x")));
		TestEqual(TEXT("the state of the world did not change"), After, Before);
	}

	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	TestFalse(TEXT("format 5 is refused"), MwSave::FromJson(TEXT("{ \"format\": 5 }"), Parsed, Error, Warnings));
	TestTrue(TEXT("the message names the format"), Error.Contains(TEXT("format 5")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveUnknownKeyTest, "MorrowindUE.Save.UnknownKey", MW_TEST_FLAGS)
bool FMwSaveUnknownKeyTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };

	// A key of a future version, and keys that are missing: both are warnings, the rest is applied.
	const FString Text = TEXT("{\n  \"format\": 1,\n  \"slot\": \"future\",\n  \"world\": {\n"
		"    \"taken\": [{\"cell\": \"0,0\", \"ref\": 3, \"id\": \"ring\", \"count\": 1}],\n"
		"    \"mystery_box\": {\"a\": 1},\n"
		"    \"globals\": [{\"id\": \"flag\", \"value\": 7.5}]\n  },\n"
		"  \"environment\": { \"timescale\": 20.0 },\n"
		"  \"player\": { \"cell\": \"Seyda Neen\", \"pos\": [1, 2, 3], \"rot\": [0, 0, 90] }\n}\n");

	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(FString::Printf(TEXT("the file did not read: %s"), *Error));
		return false;
	}
	TestTrue(TEXT("the unknown key is a warning"), Warnings.Num() >= 1);
	bool bNamed = false;
	for (const FString& Warning : Warnings)
	{
		if (Warning.Contains(TEXT("mystery_box")))
		{
			bNamed = true;
		}
	}
	TestTrue(TEXT("one of the warnings names the unknown key"), bNamed);

	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	if (!MwSave::Apply(Parsed, *State, Environment, &Store, &FrameWorld, Error))
	{
		AddError(FString::Printf(TEXT("the snapshot did not apply: %s"), *Error));
		return false;
	}
	TestEqual(TEXT("the taken reference is there"), State->TakenCount(), 1);
	TestEqual(TEXT("the global is there"), State->Global(TEXT("flag")), 7.5);
	TestEqual(TEXT("the timescale is there"), Environment.Timescale, 20.0);
	TestEqual(TEXT("the journal is empty: it was not in the file"), State->JournalEntries().Num(), 0);
	return true;
}

// ------------------------------------------------------------------ the doubles

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveDoubleTest, "MorrowindUE.Save.DoubleRoundTrip", MW_TEST_FLAGS)
bool FMwSaveDoubleTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	const TArray<double> Values = { 0.1, 1e-9, 123456.789, -0.0, 1.0 / 3.0, 1e300, -1e-300, 9007199254740993.0 };
	for (double Value : Values)
	{
		State->SetGlobal(TEXT("one"), Value);
		FMwContent Content;
		FMwEnvironment Environment;
		FMwScriptWorld FrameWorld(*State, Content, nullptr);
		const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
															MwSaveTest::TestPlayer(), TEXT("double")));

		MwSave::FSnapshot Parsed;
		FString Error;
		TArray<FString> Warnings;
		if (!MwSave::FromJson(Text, Parsed, Error, Warnings))
		{
			AddError(FString::Printf(TEXT("the file with %.17g did not read: %s"), Value, *Error));
			return false;
		}

		UMwWorldState* Clean = NewObject<UMwWorldState>(Instance);
		FMwEnvironment CleanEnvironment;
		FMwScriptWorld CleanFrameWorld(*Clean, Content, nullptr);
		if (!MwSave::Apply(Parsed, *Clean, CleanEnvironment, nullptr, &CleanFrameWorld, Error))
		{
			AddError(FString::Printf(TEXT("the file with %.17g did not apply: %s"), Value, *Error));
			return false;
		}

		const double Back = Clean->Global(TEXT("one"), 0.0);
		TestEqual(FString::Printf(TEXT("%.17g reads back as itself"), Value), Back, Value);
		const FString TextB = MwSave::ToJson(MwSave::Capture(*Clean, CleanEnvironment, &Content, &CleanFrameWorld,
															MwSaveTest::TestPlayer(), TEXT("double")));
		TestEqual(TEXT("the text of the same number is the same text"), TextB, Text);
	}

	// The way the numbers are written: no loss and no trailing zeros.
	State->SetGlobal(TEXT("a"), 0.1);
	State->SetGlobal(TEXT("b"), 1e-9);
	State->SetGlobal(TEXT("c"), 123456.789);
	State->SetGlobal(TEXT("d"), -0.0);
	FMwContent Content;
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, nullptr);
	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("double")));
	TestTrue(TEXT("0.1 is written as 0.1"), Text.Contains(TEXT("\"value\": 0.1")));
	TestTrue(TEXT("1e-9 is written as 1e-09"), Text.Contains(TEXT("1e-09")));
	TestTrue(TEXT("123456.789 is written as 123456.789"), Text.Contains(TEXT("123456.789")));
	TestTrue(TEXT("a negative zero keeps its sign"), Text.Contains(TEXT("-0.0")));
	return true;
}

// ------------------------------------------------------------------ the scripts of the frame world (S2)

/* Spec 6.1 scripts and spec 9 point 5: the global scripts that run, the reference StartScript named and the
   values their locals hold. ResetToWorldStart calls AddStartup before a load applies the file, so Main and the
   SSCR records are already running: Apply must not start them a second time, it only writes the locals the file
   carries. The positions and angles a script gave a reference are not in the file: the world loses them when the
   cell of the reference is unloaded (World/MwWorldSubsystem.cpp CollectScriptRefs builds the reference from the
   cell record again), so there is nothing to remember (spec 3, not a goal). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveScriptsTest, "MorrowindUE.Save.Scripts", MW_TEST_FLAGS)
bool FMwSaveScriptsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	MwSaveTest::FillScripts(FrameWorld);

	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("scripts"));
	const FString Text = MwSave::ToJson(Snapshot);

	if (!TestEqual(TEXT("three global scripts run"), Snapshot.Scripts.Globals.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("the scripts are written in the order of their name"), Snapshot.Scripts.Globals[0].Name, TEXT("main"));
	TestEqual(TEXT("the script of the startup keeps the player as its target"), Snapshot.Scripts.Globals[0].Target, TEXT("player"));
	TestEqual(TEXT("the second script is quest_start"), Snapshot.Scripts.Globals[1].Name, TEXT("quest_start"));
	TestEqual(TEXT("its target is the reference StartScript named"), Snapshot.Scripts.Globals[1].Target, TEXT("fargoth"));
	TestEqual(TEXT("two locals of that script"), Snapshot.Scripts.Globals[1].Locals.Num(), 2);
	TestTrue(TEXT("a reference a script turned is not written: the world does not remember it"), Snapshot.Scripts.Refs.IsEmpty());

	// A load into a world that has just been reset: AddStartup already ran, Main is there once.
	UMwWorldState* Clean = NewObject<UMwWorldState>(Instance);
	FMwEnvironment CleanEnvironment;
	FMwScriptWorld CleanFrameWorld(*Clean, Content, &Store);
	CleanFrameWorld.AddStartup();
	FString Error;
	if (!MwSave::Apply(Snapshot, *Clean, CleanEnvironment, &Store, &CleanFrameWorld, Error))
	{
		AddError(FString::Printf(TEXT("the scripts of the file did not apply: %s"), *Error));
		return false;
	}
	TestEqual(TEXT("the startup script is not started a second time"), CleanFrameWorld.RunningGlobalScripts(), 3);
	TestTrue(TEXT("Main still runs"), CleanFrameWorld.IsGlobalScriptRunning(TEXT("main")));
	TestTrue(TEXT("the script the file names runs"), CleanFrameWorld.IsGlobalScriptRunning(TEXT("sign_rotate")));

	const MwSave::FSnapshot After = MwSave::Capture(*Clean, CleanEnvironment, &Content, &CleanFrameWorld,
													MwSaveTest::TestPlayer(), TEXT("scripts"));
	TestEqual(TEXT("the scripts read back as they were written"), MwSave::ToJson(After), Text);

	// The same file applied again changes nothing.
	if (!MwSave::Apply(Snapshot, *Clean, CleanEnvironment, &Store, &CleanFrameWorld, Error))
	{
		AddError(FString::Printf(TEXT("the second apply failed: %s"), *Error));
		return false;
	}
	const MwSave::FSnapshot Twice = MwSave::Capture(*Clean, CleanEnvironment, &Content, &CleanFrameWorld,
													MwSaveTest::TestPlayer(), TEXT("scripts"));
	TestEqual(TEXT("a second load of the same file gives the same scripts"), MwSave::ToJson(Twice), Text);
	TestEqual(TEXT("still three running scripts, not five"), CleanFrameWorld.RunningGlobalScripts(), 3);

	// A script the load order does not have is refused with a message, not dropped in silence (spec 3 anti-goal).
	MwSave::FSnapshot Unknown = Snapshot;
	MwSave::FScriptGlobal Ghost;
	Ghost.Name = TEXT("no_such_script");
	Ghost.Target = TEXT("player");
	Unknown.Scripts.Globals.Add(Ghost);
	UMwWorldState* Other = NewObject<UMwWorldState>(Instance);
	FMwEnvironment OtherEnvironment;
	FMwScriptWorld OtherFrameWorld(*Other, Content, &Store);
	const FString Before = MwSave::ToJson(MwSave::Capture(*Other, OtherEnvironment, &Content, &OtherFrameWorld,
															MwSaveTest::TestPlayer(), TEXT("scripts")));
	FString RefuseError;
	TestFalse(TEXT("a script with no record is refused"),
				MwSave::Apply(Unknown, *Other, OtherEnvironment, &Store, &OtherFrameWorld, RefuseError));
	TestTrue(TEXT("the message names the script"), RefuseError.Contains(TEXT("no_such_script")));
	TestEqual(TEXT("the world of the refused load is unchanged"),
				MwSave::ToJson(MwSave::Capture(*Other, OtherEnvironment, &Content, &OtherFrameWorld,
												MwSaveTest::TestPlayer(), TEXT("scripts"))), Before);
	return true;
}

// ------------------------------------------------------------------ the stats (runtime step 41, format 2)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveStatsTest, "MorrowindUE.Save.Stats", MW_TEST_FLAGS)
bool FMwSaveStatsTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);

	FMwPlayer Character = FMwPlayer::Default();
	Character.Birthsign = TEXT("Wombburned");
	State->SetPlayer(Character);
	FMwActorStats Player;
	Player.Level = 3;
	Player.Attributes[0].Base = 61;
	Player.Skills[10].Base = 46;
	Player.Skills[10].Modifier = -2;
	Player.Health.Base = 49.f;
	Player.Health.Current = 40.f;
	Player.FortifyMaxMagicka = 5.f;
	Player.Abilities = { TEXT("fay ability") };
	State->SetPlayerStats(Player);
	State->PlayerProgress().Progress = 7;
	State->PlayerProgress().SkillIncreases[2] = 3;
	State->PlayerProgress().SkillProgress[10] = 12.5f;
	FMwActorStats Fargoth;
	Fargoth.Attributes[0].Base = 77;
	State->SetActorStats(TEXT("Fargoth"), Fargoth);

	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), TEXT("s")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("format 2 reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("format 2 applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("birthsign"), Loaded->Player().Birthsign, FString(TEXT("Wombburned")));
	TestTrue(TEXT("the player stats came back"), Loaded->HasPlayerStats());
	const FMwActorStats& Back = Loaded->CachedStats();
	TestEqual(TEXT("level"), Back.Level, 3);
	TestEqual(TEXT("strength"), Back.Attributes[0].Base, 61);
	TestEqual(TEXT("destruction"), Back.Skills[10].Base, 46);
	TestEqual(TEXT("destruction modifier"), Back.Skills[10].Modifier, -2);
	TestEqual(TEXT("health base"), Back.Health.Base, 49.f);
	TestEqual(TEXT("health current"), Back.Health.Current, 40.f);
	TestEqual(TEXT("fortify"), Back.FortifyMaxMagicka, 5.f);
	TestEqual(TEXT("abilities"), Back.Abilities.Num(), 1);
	TestEqual(TEXT("progress"), Loaded->LevelProgress().Progress, 7);
	TestEqual(TEXT("willpower increases"), Loaded->LevelProgress().SkillIncreases[2], 3);
	TestEqual(TEXT("destruction progress"), Loaded->LevelProgress().SkillProgress[10], 12.5f);
	const FMwActorStats* Changed = Loaded->ChangedActorStats().Find(TEXT("fargoth"));
	if (TestNotNull(TEXT("fargoth came back"), Changed))
	{
		TestEqual(TEXT("fargoth strength"), Changed->Attributes[0].Base, 77);
	}

	// A format 1 file: no stats keys, no warnings about them, and the stats are built from the character later.
	const FString Old = TEXT("{ \"format\": 1, \"world\": { \"player\": { \"name\": \"N\", \"race\": \"Dark Elf\", \"female\": false, "
		"\"class\": \"\", \"level\": 1, \"factions\": [] } } }");
	MwSave::FSnapshot OldParsed;
	TArray<FString> OldWarnings;
	if (!TestTrue(TEXT("format 1 reads"), MwSave::FromJson(Old, OldParsed, Error, OldWarnings)))
	{
		AddError(Error);
		return false;
	}
	for (const FString& Warning : OldWarnings)
	{
		TestFalse(FString::Printf(TEXT("no warning about the stats: %s"), *Warning),
				  Warning.Contains(TEXT("stats")) || Warning.Contains(TEXT("progress")) || Warning.Contains(TEXT("birthsign")));
	}
	TestFalse(TEXT("format 1 has no player stats"), OldParsed.World.bHasPlayerStats);
	TestEqual(TEXT("format 1 gets the default birthsign"), OldParsed.World.Player.Birthsign, FMwPlayer::Default().Birthsign);
	return true;
}

/* A save whose character level (1) and serialized stats level (3) disagree: the stats win, and the character
   level follows them through Apply, so the HUD and the stats never show two levels. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSavePlayerLevelTest, "MorrowindUE.Save.PlayerLevel", MW_TEST_FLAGS)
bool FMwSavePlayerLevelTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*Loaded, Content, &Store);

	MwSave::FSnapshot Snapshot;
	Snapshot.World.Player.Level = 1;
	Snapshot.World.bHasPlayerStats = true;
	Snapshot.World.PlayerStats.Level = 3;

	FString Error;
	if (!TestTrue(TEXT("the mismatched save applies"), MwSave::Apply(Snapshot, *Loaded, Environment, &Store, &FrameWorld, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the character level follows the serialized stats"), Loaded->Player().Level, 3);
	TestEqual(TEXT("the stats keep their level"), Loaded->CachedStats().Level, 3);
	return true;
}

// ------------------------------------------------------------------ the growth (runtime step 42, format 3)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveGrowthTest, "MorrowindUE.Save.Growth", MW_TEST_FLAGS)
bool FMwSaveGrowthTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	State->PlayerReadBooks() = { TEXT("bookskill_alteration1"), TEXT("bookskill_acrobatics1") };
	State->PlayerMoveCounters().SecondsRunning = 0.75f;
	State->PlayerMoveCounters().SecondsSwimming = 0.25f;

	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), TEXT("s")));
	TestTrue(TEXT("the books are sorted in the file"),
		Text.Find(TEXT("bookskill_acrobatics1")) < Text.Find(TEXT("bookskill_alteration1")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("format 3 reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("format 3 applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("two books"), Loaded->PlayerReadBooks().Num(), 2);
	TestTrue(TEXT("alteration book"), Loaded->PlayerReadBooks().Contains(TEXT("bookskill_alteration1")));
	TestEqual(TEXT("seconds of running"), Loaded->PlayerMoveCounters().SecondsRunning, 0.75f);
	TestEqual(TEXT("seconds of swimming"), Loaded->PlayerMoveCounters().SecondsSwimming, 0.25f);

	// Review Focus 3: a format 2 file has no books and no counters; it loads, and a book can be read again.
	MwSave::FSnapshot Old;
	TArray<FString> OldWarnings;
	if (!TestTrue(TEXT("format 2 reads"), MwSave::FromJson(TEXT("{ \"format\": 2, \"world\": {} }"), Old, Error, OldWarnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("format 2 has no books"), Old.World.ReadBooks.Num(), 0);
	TestEqual(TEXT("format 2 has no running"), Old.World.SecondsRunning, 0.f);
	return true;
}

// ------------------------------------------------------------------ the merchants (runtime step 43, format 4)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveTradeTest, "MorrowindUE.Save.Trade", MW_TEST_FLAGS)
bool FMwSaveTradeTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	UMwWorldState::FMerchant Arrille;
	Arrille.Gold = 450;
	Arrille.LastRestockHours = 36.5;
	State->SetMerchant(TEXT("Arrille"), Arrille);
	UMwWorldState::FMerchant Creeper;
	Creeper.Gold = 7;
	Creeper.LastRestockHours = 2.0;
	State->SetMerchant(TEXT("scamp_creeper"), Creeper);

	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), TEXT("s")));
	TestTrue(TEXT("the merchants are sorted in the file"), Text.Find(TEXT("arrille")) < Text.Find(TEXT("scamp_creeper")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("format 4 reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("format 4 applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("two merchants"), Loaded->MerchantTable().Num(), 2);
	TestEqual(TEXT("the gold of arrille"), Loaded->MerchantGold(Content, TEXT("ARRILLE")), 450);
	const UMwWorldState::FMerchant* Back = Loaded->MerchantTable().Find(TEXT("arrille"));
	TestTrue(TEXT("the restock hour of arrille"), Back != nullptr && Back->LastRestockHours == 36.5);
	TestEqual(TEXT("the gold of the creeper"), Loaded->MerchantGold(Content, TEXT("scamp_creeper")), 7);

	// A format 3 file has no merchants: every merchant has the gold of its record (0 without the record here).
	MwSave::FSnapshot Old;
	TArray<FString> OldWarnings;
	if (!TestTrue(TEXT("format 3 reads"), MwSave::FromJson(TEXT("{ \"format\": 3, \"world\": {} }"), Old, Error, OldWarnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("format 3 has no merchants"), Old.World.Merchants.Num(), 0);
	TestEqual(TEXT("an unknown merchant has the record gold"), Loaded->MerchantGold(Content, TEXT("nobody")), 0);
	return true;
}

// ------------------------------------------------------------------ the combat health of one reference

/* The first slice of the generic runtime combat: the damage of one placed reference, kept per reference under the
   reserved "combat|" key of the changed stats table, and the death count of the base id it bumps. The per-ref
   record is the only thing written: the base record of SetActorStats keeps its health, and a copy of the same
   record that combat never touched still reads the base health. The save of roadmap stage 9 writes the changed
   stats table verbatim, so the per-ref records and the death count come back through Capture/FromJson/Apply. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveActorCombatTest, "MorrowindUE.Save.ActorCombat", MW_TEST_FLAGS)
bool FMwSaveActorCombatTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);

	// A new weapon replaces the occupied hand and leaves the old weapon in the pack.
	FMwEsmItem FirstWeapon;
	FirstWeapon.Id = TEXT("test_weapon_a");
	FirstWeapon.Record = TEXT("WEAP");
	Content.Items.Add(FirstWeapon.Id, FirstWeapon);
	FMwEsmItem SecondWeapon = FirstWeapon;
	SecondWeapon.Id = TEXT("test_weapon_b");
	Content.Items.Add(SecondWeapon.Id, SecondWeapon);
	State->Give(FirstWeapon.Id, 1);
	State->Give(SecondWeapon.Id, 1);
	TestTrue(TEXT("equip first weapon"), State->TogglePlayerEquipment(Content, FirstWeapon.Id));
	TestTrue(TEXT("replace the first weapon"), State->TogglePlayerEquipment(Content, SecondWeapon.Id));
	TestFalse(TEXT("displaced weapon is unequipped"), State->IsPlayerItemEquipped(FirstWeapon.Id));
	TestTrue(TEXT("replacement weapon is equipped"), State->IsPlayerItemEquipped(SecondWeapon.Id));
	TestEqual(TEXT("displaced weapon remains in the pack"), State->Count(FirstWeapon.Id), 1);

	// The synthetic base record of "target": 30 of 30 health.
	FMwActorStats Base;
	Base.Health.Base = 30.f;
	Base.Health.Current = 30.f;
	State->SetActorStats(TEXT("target"), Base);

	// The synthetic item record and the NPCO line of the base record: the loot a dead reference keeps.
	FMwEsmItem Loot;
	Loot.Record = TEXT("MISC");
	Loot.Kind = TEXT("misc");
	Loot.Id = TEXT("test_loot");
	Loot.Name = TEXT("Test Loot");
	Content.Items.Add(TEXT("test_loot"), Loot);
	FMwEsmNpc TargetNpc;
	TargetNpc.Id = TEXT("target");
	FMwEsmNpcItem LootLine;
	LootLine.Id = TEXT("test_loot");
	LootLine.Count = 2;
	TargetNpc.Inventory.Add(LootLine);
	Content.Npcs.Add(TEXT("target"), TargetNpc);

	// A hit of 12 on reference 11 of cell "test": 18 left, not killed.
	float Health = 0.f;
	bool bKilled = false;
	if (!TestTrue(TEXT("the hit on reference 11 is a real hit"),
				  State->ApplyActorCombatDamage(Content, TEXT("test"), 11, TEXT("target"), 12.f, Health, bKilled)))
	{
		return false;
	}
	TestEqual(TEXT("the health after the hit"), Health, 18.f);
	TestFalse(TEXT("the hit did not kill"), bKilled);

	// Reference 12 of the same record: combat never touched it, so it still reads the base health.
	FMwActorStats Untouched;
	if (TestTrue(TEXT("reference 12 builds its stats"),
				 State->ActorCombatStats(Content, TEXT("test"), 12, TEXT("target"), Untouched)))
	{
		TestEqual(TEXT("reference 12 keeps the base health"), Untouched.Health.Current, 30.f);
	}

	// Not real hits: zero and negative damage, and reference number zero.
	TestFalse(TEXT("zero damage is refused"),
			  State->ApplyActorCombatDamage(Content, TEXT("test"), 11, TEXT("target"), 0.f, Health, bKilled));
	TestFalse(TEXT("negative damage is refused"),
			  State->ApplyActorCombatDamage(Content, TEXT("test"), 11, TEXT("target"), -5.f, Health, bKilled));
	TestFalse(TEXT("reference zero is refused"),
			  State->ApplyActorCombatDamage(Content, TEXT("test"), 0, TEXT("target"), 12.f, Health, bKilled));

	// A hit of 20 on reference 11 takes it from 18 to zero: killed, and the death count of the base id is 1.
	if (!TestTrue(TEXT("the killing hit is a real hit"),
				  State->ApplyActorCombatDamage(Content, TEXT("test"), 11, TEXT("target"), 20.f, Health, bKilled, TEXT("test_weapon"))))
	{
		return false;
	}
	TestEqual(TEXT("the health after the killing hit"), Health, 0.f);
	TestTrue(TEXT("the killing hit killed"), bKilled);
	TestEqual(TEXT("the death count of the base id"), State->NpcDeadCount(TEXT("target")), 1);

	// A strike on the dead reference is not a real hit and does not bump the count.
	TestFalse(TEXT("a hit on a corpse is refused"),
			  State->ApplyActorCombatDamage(Content, TEXT("test"), 11, TEXT("target"), 12.f, Health, bKilled));
	TestEqual(TEXT("the death count did not bump"), State->NpcDeadCount(TEXT("target")), 1);

	// The corpse of the dead reference keeps its loot; the living reference 12 has no corpse.
	TestFalse(TEXT("the living reference has no corpse loot"),
			  State->OpenActorCorpse(TEXT("test"), 12, TEXT("target"), Content));
	if (TestTrue(TEXT("the dead reference opens its corpse"),
				 State->OpenActorCorpse(TEXT("test"), 11, TEXT("target"), Content)))
	{
		if (const MwItems::FContents* Corpse = State->ContainerContents(TEXT("test"), 11))
		{
			int32 Remaining = 0;
			for (const MwLeveled::FInventoryEntry& Entry : Corpse->Items)
			{
				if (Entry.Id.Equals(TEXT("test_loot"), ESearchCase::IgnoreCase))
				{
					Remaining += Entry.Count;
				}
			}
			TestEqual(TEXT("the corpse holds the two loot"), Remaining, 2);
		}
		TestTrue(TEXT("one loot goes to the player"), State->TakeFrom(TEXT("test"), 11, TEXT("test_loot"), 1));
		if (const MwItems::FContents* Corpse = State->ContainerContents(TEXT("test"), 11))
		{
			int32 Remaining = 0;
			for (const MwLeveled::FInventoryEntry& Entry : Corpse->Items)
			{
				if (Entry.Id.Equals(TEXT("test_loot"), ESearchCase::IgnoreCase))
				{
					Remaining += Entry.Count;
				}
			}
			TestEqual(TEXT("the corpse keeps the other loot"), Remaining, 1);
		}
		TestEqual(TEXT("the player carries the loot"), State->Count(TEXT("test_loot")), 1);
	}

	// The save writes the changed stats table and the dead references verbatim: both come back.
	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("s")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("the file applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	FMwActorStats Back;
	if (TestTrue(TEXT("the loaded reference 11 builds its stats"),
				 Loaded->ActorCombatStats(Content, TEXT("test"), 11, TEXT("target"), Back)))
	{
		TestEqual(TEXT("the loaded reference 11 is dead"), Back.Health.Current, 0.f);
	}
	if (TestTrue(TEXT("the loaded reference 12 builds its stats"),
				 Loaded->ActorCombatStats(Content, TEXT("test"), 12, TEXT("target"), Back)))
	{
		TestEqual(TEXT("the loaded reference 12 keeps the base health"), Back.Health.Current, 30.f);
	}
	// The corpse comes back with what is left of it: the reopened corpse is the saved one, not a new roll.
	if (TestTrue(TEXT("the loaded corpse opens again"),
				 Loaded->OpenActorCorpse(TEXT("test"), 11, TEXT("target"), Content)))
	{
		if (const MwItems::FContents* Corpse = Loaded->ContainerContents(TEXT("test"), 11))
		{
			int32 Remaining = 0;
			for (const MwLeveled::FInventoryEntry& Entry : Corpse->Items)
			{
				if (Entry.Id.Equals(TEXT("test_loot"), ESearchCase::IgnoreCase))
				{
					Remaining += Entry.Count;
				}
			}
			TestEqual(TEXT("the reopened corpse keeps the other loot"), Remaining, 1);
		}
	}
	TestEqual(TEXT("the player keeps the loot after the load"), Loaded->Count(TEXT("test_loot")), 1);
	TestEqual(TEXT("the loaded base record keeps its health"), Loaded->ChangedActorStats().FindRef(TEXT("target")).Health.Current, 30.f);
	TestEqual(TEXT("the loaded death count is the same 1"), Loaded->NpcDeadCount(TEXT("target")), 1);
	TestFalse(TEXT("another reference has no pending death"), Loaded->ConsumeActorCombatDeath(TEXT("test"), 12, TEXT("target")));
	/* The last-hit item survives the save: reference 12 was never hit, a wrong weapon does not match, and the
	   stored "test_weapon" is consumed exactly once, case-insensitively. */
	TestFalse(TEXT("the untouched reference has no hit item"),
			  Loaded->ConsumeActorCombatHit(TEXT("test"), 12, TEXT("target"), TEXT("test_weapon")));
	TestFalse(TEXT("a wrong weapon cannot consume the hit"),
			  Loaded->ConsumeActorCombatHit(TEXT("test"), 11, TEXT("target"), TEXT("other_weapon")));
	TestTrue(TEXT("the stored weapon is consumed case-insensitively"),
			  Loaded->ConsumeActorCombatHit(TEXT("test"), 11, TEXT("target"), TEXT("TEST_WEAPON")));
	TestFalse(TEXT("the consumed hit is gone"),
			  Loaded->ConsumeActorCombatHit(TEXT("test"), 11, TEXT("target"), TEXT("test_weapon")));
	/* The pending death survives the save and the real interpreter reads it: the result script of the
	   reference runs twice over the same frame reference, and the local reads 1 then 0. */
	{
		MwScriptFrame::FFrameRef TargetRef;
		TargetRef.BaseId = TEXT("target");
		TargetRef.CombatRefNum = 11;
		TargetRef.CombatCellKey = TEXT("test");
		const MwScript::FContext Context;
		const MwScript::FParseResult DeathScript = MwScript::Parse(TEXT("short fired\nset fired to OnDeath\n"),
																  TEXT("death_test"), Context, false, nullptr);
		if (TestTrue(TEXT("the result script parses"), DeathScript.Ok()))
		{
			MwScriptRunner::FScriptInstance DeathLocals(TEXT("death_test"));
			DeathLocals.Declare(TCHAR('s'), TEXT("fired"));
			MwScriptRunner::FInterpreter First(LoadedFrame, TEXT("target"), DeathLocals);
			First.SetFrameWorld(&LoadedFrame, &TargetRef);
			const MwScriptRunner::FReport FirstReport = First.Run(DeathScript.Body);
			TestTrue(TEXT("the first run completes"), FirstReport.bCompleted);
			TestEqual(TEXT("no name is unsupported in the first run"), FirstReport.Unsupported.Num(), 0);
			TestEqual(TEXT("the first run reads the pending death"), DeathLocals.Get(TEXT("fired")).AsInt(), int64{1});
			MwScriptRunner::FInterpreter Second(LoadedFrame, TEXT("target"), DeathLocals);
			Second.SetFrameWorld(&LoadedFrame, &TargetRef);
			const MwScriptRunner::FReport SecondReport = Second.Run(DeathScript.Body);
			TestTrue(TEXT("the second run completes"), SecondReport.bCompleted);
			TestEqual(TEXT("no name is unsupported in the second run"), SecondReport.Unsupported.Num(), 0);
			TestEqual(TEXT("the second run reads no death"), DeathLocals.Get(TEXT("fired")).AsInt(), int64{0});
		}
	}
	TestEqual(TEXT("reading the event keeps the death count"), Loaded->NpcDeadCount(TEXT("target")), 1);
	return true;
}

// ------------------------------------------------------------------ the known spells of the player

/* Runtime step 45: the real interpreter grants a SPEL record with AddSpell and reads it back with GetSpell;
   the save writes the granted list of the player stats, and RemoveSpell over the loaded world takes it back. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveScriptSpellbookTest, "MorrowindUE.Save.ScriptSpellbook", MW_TEST_FLAGS)
bool FMwSaveScriptSpellbookTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	// The synthetic SPEL record the script can grant: only a record of the load order is grantable.
	FMwEsmSpell Spell;
	Spell.Id = TEXT("demo_spell");
	Spell.Name = TEXT("Demo Spell");
	// A blight (ST_Blight) carrying Corprus (MGEF 132): the disease the Temple quests ask about.
	Spell.Type = 2;
	Spell.Effects.AddDefaulted_GetRef().Effect = 132;
	Content.Spells.Add(TEXT("demo_spell"), Spell);
	State->SetPlayerStats(FMwActorStats());
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);

	// The real parser and the real interpreter: the player grants the spell and reads it back as 1.
	const MwScript::FContext Context;
	const MwScript::FParseResult GrantScript = MwScript::Parse(
		TEXT("short known\nplayer->AddSpell demo_spell\nset known to player->GetSpell demo_spell\n"),
		TEXT("spell_test"), Context, false, nullptr);
	if (!TestTrue(TEXT("the spell script parses"), GrantScript.Ok()))
	{
		return false;
	}
	MwScriptRunner::FScriptInstance Locals(TEXT("spell_test"));
	Locals.Declare(TCHAR('s'), TEXT("known"));
	MwScriptRunner::FInterpreter Grant(FrameWorld, TEXT("player"), Locals);
	const MwScriptRunner::FReport GrantReport = Grant.Run(GrantScript.Body);
	TestTrue(TEXT("the grant script completes"), GrantReport.bCompleted);
	TestEqual(TEXT("no name is unsupported in the grant script"), GrantReport.Unsupported.Num(), 0);
	TestEqual(TEXT("the player reads the spell back"), Locals.Get(TEXT("known")).AsInt(), int64{1});

	// The save writes the granted list of the player stats: the loaded world knows the spell too.
	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("s")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("the file applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	bool bKnown = true;
	if (!TestTrue(TEXT("the loaded world answers the spell question"),
				  LoadedFrame.GetKnownSpell(TEXT("player"), TEXT("DEMO_SPELL"), bKnown)))
	{
		return false;
	}
	TestTrue(TEXT("the loaded player knows the spell"), bKnown);

	// The loaded world fills the disease view of the dialogue from the known spells: a blight with Corprus.
	MwDialogue::FPlayer Diseases;
	LoadedFrame.FillPlayerDiseases(Diseases);
	TestTrue(TEXT("the blight membership is set"), Diseases.bBlightDisease.IsSet());
	TestTrue(TEXT("the player carries the blight"), Diseases.bBlightDisease.GetValue());
	TestTrue(TEXT("the corprus membership is set"), Diseases.bCorprus.IsSet());
	TestTrue(TEXT("the player carries corprus"), Diseases.bCorprus.GetValue());
	TestTrue(TEXT("the common disease membership is set"), Diseases.bCommonDisease.IsSet());
	TestFalse(TEXT("the player carries no common disease"), Diseases.bCommonDisease.GetValue());

	// The real filter answers Function_PcCorprus == 1 from that filled view.
	MwDialogue::FCondition Corprus;
	Corprus.Function = TEXT("Function_PcCorprus");
	Corprus.Compare = TEXT("==");
	Corprus.Value = 1.0;
	const MwDialogue::FSpeaker Nobody;
	const MwDialogue::FState DialogueState;
	FString Why;
	TestTrue(TEXT("the filter sees the corprus"),
			 MwDialogue::TestCondition(Corprus, Nobody, Diseases, DialogueState, true, Why));

	// The real RemoveSpell opcode over the loaded world takes the spell back.
	const MwScript::FParseResult RemoveScript = MwScript::Parse(TEXT("RemoveSpell demo_spell\n"),
																TEXT("spell_remove"), Context, false, nullptr);
	if (!TestTrue(TEXT("the remove script parses"), RemoveScript.Ok()))
	{
		return false;
	}
	MwScriptRunner::FScriptInstance RemoveLocals(TEXT("spell_remove"));
	MwScriptRunner::FInterpreter Remove(LoadedFrame, TEXT("player"), RemoveLocals);
	const MwScriptRunner::FReport RemoveReport = Remove.Run(RemoveScript.Body);
	TestTrue(TEXT("the remove script completes"), RemoveReport.bCompleted);
	TestEqual(TEXT("no name is unsupported in the remove script"), RemoveReport.Unsupported.Num(), 0);
	bKnown = true;
	if (!TestTrue(TEXT("the loaded world still answers the spell question"),
				  LoadedFrame.GetKnownSpell(TEXT("player"), TEXT("demo_spell"), bKnown)))
	{
		return false;
	}
	TestFalse(TEXT("the loaded player no longer knows the spell"), bKnown);

	// The disease view recomputes without the spell: no blight, no corprus, no common disease.
	MwDialogue::FPlayer RemovedDiseases;
	LoadedFrame.FillPlayerDiseases(RemovedDiseases);
	TestTrue(TEXT("the blight membership is still set"), RemovedDiseases.bBlightDisease.IsSet());
	TestFalse(TEXT("the player carries no blight anymore"), RemovedDiseases.bBlightDisease.GetValue());
	TestTrue(TEXT("the corprus membership is still set"), RemovedDiseases.bCorprus.IsSet());
	TestFalse(TEXT("the player carries no corprus anymore"), RemovedDiseases.bCorprus.GetValue());
	TestTrue(TEXT("the common disease membership is still set"), RemovedDiseases.bCommonDisease.IsSet());
	TestFalse(TEXT("the player carries no common disease anymore"), RemovedDiseases.bCommonDisease.GetValue());
	Why.Empty();
	TestFalse(TEXT("the filter no longer sees the corprus"),
			  MwDialogue::TestCondition(Corprus, Nobody, RemovedDiseases, DialogueState, true, Why));
	return true;
}

// ------------------------------------------------------------------ the cleared follow package

/* Runtime step 45: a follow record that has stopped following (bFollowing false) with an empty destination
   cell is a legitimate state (e.g. after an AiWander) and must survive the file untouched: the identity of
   the record is (OriginCell, RefNum), never the current cell. The same record with bFollowing true and the
   empty destination is refused by the reader. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveClearedFollowPackageTest, "MorrowindUE.Save.ClearedFollowPackage", MW_TEST_FLAGS)
bool FMwSaveClearedFollowPackageTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);

	// The fixture: an arrived follower of reference 11, first seen in "0,0", now standing in "1,0", with no
	// destination left.
	FMwActorFollow Follow;
	Follow.OriginCell = TEXT("0,0");
	Follow.BaseId = TEXT("test_follower");
	Follow.CurrentCell = TEXT("1,0");
	Follow.DestinationCell.Empty();
	Follow.RefNum = 11;
	Follow.CurrentPosMw = FVector(128.5, -64.0, 3000.0);
	Follow.DestinationPosMw = FVector(0.0, 0.0, 0.0);
	Follow.RefScale = 1.25f;
	Follow.CurrentYawMw = 90.0;
	Follow.bFollowing = false;
	TestTrue(TEXT("the cleared record registers"), State->SetActorFollow(Follow));

	// The round trip through the file.
	const MwSave::FPlayerSection Player = MwSaveTest::TestPlayer();
	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("test"));
	const FString Text = MwSave::ToJson(Snapshot);

	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the parsed snapshot holds the one record"), Parsed.World.ActorFollows.Num(), 1);
	if (!TestTrue(TEXT("the record applies"),
				  MwSave::Apply(Parsed, *Loaded, Environment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}

	// The physical identity and the inactive flag come back exactly as they were written.
	const TArray<FMwActorFollow>& Records = Loaded->ActorFollowRecords();
	if (!TestEqual(TEXT("the loaded state holds one follow record"), Records.Num(), 1))
	{
		return false;
	}
	const FMwActorFollow& Back = Records[0];
	TestEqual(TEXT("the origin cell is the identity, not the current cell"), Back.OriginCell, TEXT("0,0"));
	TestEqual(TEXT("the reference number is the identity"), Back.RefNum, 11u);
	TestEqual(TEXT("the current cell says where the actor stands now"), Back.CurrentCell, TEXT("1,0"));
	TestEqual(TEXT("the base id is kept"), Back.BaseId, TEXT("test_follower"));
	TestEqual(TEXT("the destination cell stays empty"), Back.DestinationCell, TEXT(""));
	TestEqual(TEXT("the position is kept"), Back.CurrentPosMw, Follow.CurrentPosMw);
	TestEqual(TEXT("the scale is kept"), Back.RefScale, Follow.RefScale);
	TestEqual(TEXT("the yaw is kept"), Back.CurrentYawMw, Follow.CurrentYawMw);
	TestFalse(TEXT("the follower is still inactive"), Back.bFollowing);

	// The same fixture with bFollowing true and the empty destination: an active follower needs a destination,
	// so the reader refuses the row.
	FMwActorFollow Active = Follow;
	Active.bFollowing = true;
	TestFalse(TEXT("an active follower with an empty destination is refused at write time"),
			  State->SetActorFollow(Active));
	MwSave::FSnapshot ActiveSnapshot = Snapshot;
	ActiveSnapshot.World.ActorFollows = { Active };
	const FString ActiveText = MwSave::ToJson(ActiveSnapshot);
	MwSave::FSnapshot ActiveParsed;
	FString ActiveError;
	TArray<FString> ActiveWarnings;
	TestFalse(TEXT("an active follower with an empty destination is refused"),
			  MwSave::FromJson(ActiveText, ActiveParsed, ActiveError, ActiveWarnings));
	TestTrue(TEXT("the refusal names the missing destination"),
			 ActiveError.Contains(TEXT("an active follower needs a destination")));
	return true;
}

// ------------------------------------------------------------------ the levitation dose in the file

/* The supported dose of TryDrinkLevitationPotion: an owned ALCH with exactly one Levitation effect (id 10) at
   self range, 45 seconds and a fixed magnitude of 15. The drink consumes exactly one unit and the dose lives in
   the player stats, so the save writes levitation_seconds and levitation_magnitude and the loaded world ticks
   the same dose down. The unsupported and the unowned id change nothing. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveLevitationPotionTest, "MorrowindUE.Save.LevitationPotion", MW_TEST_FLAGS)
bool FMwSaveLevitationPotionTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };

	// The synthetic ALCH record of the supported dose: one Levitation effect, self range, 45 seconds, fixed 15.
	FMwEsmItem Potion;
	Potion.Id = TEXT("test_levi_potion");
	Potion.Record = TEXT("ALCH");
	FMwEsmEffect Dose;
	Dose.Effect = 10;
	Dose.Range = 0;
	Dose.Duration = 45;
	Dose.MagnitudeMin = 15;
	Dose.MagnitudeMax = 15;
	Potion.Effects.Add(Dose);
	Content.Items.Add(TEXT("test_levi_potion"), Potion);

	// An owned ALCH the dose does not support: two effects, so the drink refuses it and consumes nothing.
	FMwEsmItem Unsupported;
	Unsupported.Id = TEXT("test_two_effect_potion");
	Unsupported.Record = TEXT("ALCH");
	Unsupported.Effects.Add(Dose);
	Unsupported.Effects.Add(Dose);
	Content.Items.Add(TEXT("test_two_effect_potion"), Unsupported);

	State->Give(TEXT("test_levi_potion"), 2);
	State->Give(TEXT("test_two_effect_potion"), 1);
	// The synthetic test state: the stats are set directly, so no race or class content is needed to build them.
	State->SetPlayerStats(FMwActorStats());

	// The drink consumes exactly one of the two units and the dose takes hold at the fixed magnitude.
	if (!TestTrue(TEXT("the supported dose is drunk"), State->TryDrinkLevitationPotion(Content, TEXT("test_levi_potion"))))
	{
		return false;
	}
	TestEqual(TEXT("exactly one unit is consumed"), State->Count(TEXT("test_levi_potion")), 1);
	TestEqual(TEXT("the effective magnitude is the fixed 15"), State->PlayerLevitationMagnitude(), 15.f);
	TestEqual(TEXT("the dose holds 45 seconds"), State->CachedStats().LevitationSeconds, 45.f);

	// Five seconds pass: 40 remain and the magnitude stays.
	State->TickPlayerLevitation(5.f);
	TestEqual(TEXT("five seconds leave 40"), State->CachedStats().LevitationSeconds, 40.f);
	TestEqual(TEXT("the magnitude stays while the dose holds"), State->PlayerLevitationMagnitude(), 15.f);

	// The save writes the remaining dose: the loaded world holds 40 seconds at magnitude 15.
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("s")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("the file applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the loaded dose holds the remaining 40 seconds"), Loaded->CachedStats().LevitationSeconds, 40.f);
	TestEqual(TEXT("the loaded dose keeps the magnitude 15"), Loaded->PlayerLevitationMagnitude(), 15.f);

	// The loaded dose ticks down the same way: 41 more seconds expire it to zero seconds and zero magnitude.
	Loaded->TickPlayerLevitation(41.f);
	TestEqual(TEXT("the loaded dose expires to zero seconds"), Loaded->CachedStats().LevitationSeconds, 0.f);
	TestEqual(TEXT("the expired dose answers no magnitude"), Loaded->PlayerLevitationMagnitude(), 0.f);

	// The refusals change nothing: an id the player does not own, and the owned but unsupported ALCH.
	TestFalse(TEXT("an unowned id is refused"),
			  State->TryDrinkLevitationPotion(Content, TEXT("test_not_owned_potion")));
	TestEqual(TEXT("the unowned refusal leaves the count unchanged"), State->Count(TEXT("test_not_owned_potion")), 0);
	TestFalse(TEXT("the unsupported dose is refused"),
			  State->TryDrinkLevitationPotion(Content, TEXT("test_two_effect_potion")));
	TestEqual(TEXT("the unsupported refusal leaves the count unchanged"), State->Count(TEXT("test_two_effect_potion")), 1);
	TestEqual(TEXT("the refused drinks leave the dose untouched"), State->CachedStats().LevitationSeconds, 40.f);
	return true;
}

// --------------------------------------------------------------- the Restore Health dose in the file

/* The supported dose of TryDrinkRestoreHealthPotion: an owned ALCH with exactly one self-target Restore Health
   effect (id 75) for 5 seconds at a fixed magnitude of 2. The drink consumes exactly one unit and the dose
   lives in the player stats, so the save writes restore_health_seconds and restore_health_magnitude and the
   loaded world ticks the same dose down: it heals up to the base, expires, and dies out on a dead player
   without ever resurrecting it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveRestoreHealthPotionTest, "MorrowindUE.Save.RestoreHealthPotion", MW_TEST_FLAGS)
bool FMwSaveRestoreHealthPotionTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	UMwWorldState* Loaded = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State) || !TestNotNull(TEXT("the second world state"), Loaded))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content;
	Content.Files = { TEXT("Morrowind.esm") };

	// The synthetic ALCH record of the supported dose: one Restore Health effect, self range, 5 seconds, fixed 2.
	FMwEsmItem Potion;
	Potion.Id = TEXT("test_restore_potion");
	Potion.Record = TEXT("ALCH");
	FMwEsmEffect Dose;
	Dose.Effect = 75;
	Dose.Range = 0;
	Dose.Duration = 5;
	Dose.MagnitudeMin = 2;
	Dose.MagnitudeMax = 2;
	Potion.Effects.Add(Dose);
	Content.Items.Add(TEXT("test_restore_potion"), Potion);

	State->Give(TEXT("test_restore_potion"), 2);
	// The synthetic test state: the stats are set directly, so no race or class content is needed to build them.
	// The current health sits below the base, so the heal has somewhere to go.
	FMwActorStats Stats;
	Stats.Health.Base = 105.f;
	Stats.Health.Current = 100.f;
	State->SetPlayerStats(Stats);

	// The drink consumes exactly one of the two units and the dose takes hold at the fixed magnitude.
	if (!TestTrue(TEXT("the supported dose is drunk"), State->TryDrinkRestoreHealthPotion(Content, TEXT("test_restore_potion"))))
	{
		return false;
	}
	TestEqual(TEXT("exactly one unit is consumed"), State->Count(TEXT("test_restore_potion")), 1);
	TestEqual(TEXT("the dose holds 5 seconds"), State->CachedStats().RestoreHealthSeconds, 5.f);
	TestEqual(TEXT("the effective magnitude is the fixed 2"), State->CachedStats().RestoreHealthMagnitude, 2.f);

	// Two seconds pass: the dose heals 2 * 2 = 4 current health and 3 seconds remain.
	State->TickPlayerRestoreHealth(2.f);
	TestEqual(TEXT("the dose heals +4 over two seconds"), State->CachedStats().Health.Current, 104.f);
	TestEqual(TEXT("two seconds leave 3"), State->CachedStats().RestoreHealthSeconds, 3.f);

	// The second drink while the dose is active is refused, and the potion is not wasted on a refresh.
	TestFalse(TEXT("the second drink while the dose is active is refused"),
			  State->TryDrinkRestoreHealthPotion(Content, TEXT("test_restore_potion")));
	TestEqual(TEXT("the refused drink consumes nothing"), State->Count(TEXT("test_restore_potion")), 1);
	TestEqual(TEXT("the refused drink leaves the dose untouched"), State->CachedStats().RestoreHealthSeconds, 3.f);

	// The save writes the remaining dose and the healed health: the loaded world holds 3 seconds at magnitude 2.
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	const FString Text = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("s")));
	MwSave::FSnapshot Parsed;
	FString Error;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the file reads"), MwSave::FromJson(Text, Parsed, Error, Warnings)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("no warnings"), Warnings.Num(), 0);
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FMwEnvironment LoadedEnvironment;
	if (!TestTrue(TEXT("the file applies"), MwSave::Apply(Parsed, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the loaded dose holds the remaining 3 seconds"), Loaded->CachedStats().RestoreHealthSeconds, 3.f);
	TestEqual(TEXT("the loaded dose keeps the magnitude 2"), Loaded->CachedStats().RestoreHealthMagnitude, 2.f);
	TestEqual(TEXT("the loaded health keeps the healed 104"), Loaded->CachedStats().Health.Current, 104.f);

	// The loaded dose expires: the elapsed seconds clamp to the remaining 3, so the heal is +6 and clamps to
	// the base 105 (104 + 6 = 110), and seconds and magnitude go back to zero.
	Loaded->TickPlayerRestoreHealth(10.f);
	TestEqual(TEXT("the heal clamps to the base"), Loaded->CachedStats().Health.Current, 105.f);
	TestEqual(TEXT("the dose expires to zero seconds"), Loaded->CachedStats().RestoreHealthSeconds, 0.f);
	TestEqual(TEXT("the expired dose answers no magnitude"), Loaded->CachedStats().RestoreHealthMagnitude, 0.f);

	// Death while the dose is active: the dead player loses the dose on the next tick and never resurrects.
	FMwActorStats Dying = State->CachedStats();
	Dying.Health.Current = 0.f;
	State->SetPlayerStats(Dying);
	State->TickPlayerRestoreHealth(1.f);
	TestEqual(TEXT("the death clears the seconds"), State->CachedStats().RestoreHealthSeconds, 0.f);
	TestEqual(TEXT("the death clears the magnitude"), State->CachedStats().RestoreHealthMagnitude, 0.f);
	TestEqual(TEXT("the dose never resurrects"), State->CachedStats().Health.Current, 0.f);
	return true;
}

// ------------------------------------------------------------------ the angle of a script reference survives the file

/* The rotations a script assigned to references that are not actors (MwSave::FScriptRefState): the frame world
   keeps them in StoredRefRotations while the cell is loaded, Capture writes them, Apply restores them, and the
   next BeginFrame of a rebuilt reference - a new component under a new StableId, the same physical key, refnum
   and base id - turns the component and the frame reference again. A second reference of the same base with
   another refnum is not in the file and stays where the cell record put it. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSaveScriptRefRotationTest, "MorrowindUE.Save.ScriptRefRotation", MW_TEST_FLAGS)
bool FMwSaveScriptRefRotationTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}

	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);

	// A transient movable box the reference stands on: the angle of the script is written to it.
	UBoxComponent* Gate = NewObject<UBoxComponent>(Instance, TEXT("Gate"));
	Gate->SetMobility(EComponentMobility::Movable);

	FMwScriptRefDesc Desc;
	Desc.CellKey = TEXT("test_rotation");
	Desc.BaseId = TEXT("gate");
	Desc.RefNum = 11;
	Desc.StableId = 41;
	Desc.Live = Gate;

	FMwFrameClock Clock;
	Clock.ActiveCells.Add(TEXT("test_rotation"));
	FrameWorld.BeginFrame(Clock, {Desc});

	TArray<MwScriptFrame::FFrameRef*> Refs;
	static_cast<MwScriptFrame::IFrameWorld&>(FrameWorld).ActiveRefs(Refs);
	if (!TestEqual(TEXT("the reference of the active cell is listed"), Refs.Num(), 1))
	{
		return false;
	}
	static_cast<MwScriptFrame::IFrameWorld&>(FrameWorld).ApplySetAngle(*Refs[0], 0, 20.0);
	TestTrue(TEXT("the component turns with the angle of the script"),
			 Gate->GetComponentQuat().Equals(MwCoords::ToUeRotation(FVector(20.0, 0.0, 0.0)), 1e-4));

	// The cell unloads: the frame reference goes, the kept angle stays.
	FrameWorld.BeginFrame(Clock, {});

	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
														MwSaveTest::TestPlayer(), TEXT("rotation"));
	if (!TestEqual(TEXT("the turned reference is written"), Snapshot.Scripts.Refs.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("the record names the cell"), Snapshot.Scripts.Refs[0].Cell, TEXT("test_rotation"));
	TestEqual(TEXT("the record names the reference number"), Snapshot.Scripts.Refs[0].RefNum, 11u);
	TestEqual(TEXT("the record names the base"), Snapshot.Scripts.Refs[0].Id, TEXT("gate"));
	TestTrue(TEXT("the record holds the angle"), Snapshot.Scripts.Refs[0].Rot.Equals(FVector(20.0, 0.0, 0.0), 1e-4));

	// Apply to a fresh world, then rebuild the reference with a fresh component and a fresh StableId.
	UMwWorldState* Loaded = NewObject<UMwWorldState>(Instance);
	FMwEnvironment LoadedEnvironment;
	FMwScriptWorld LoadedFrame(*Loaded, Content, &Store);
	FString Error;
	if (!TestTrue(TEXT("the file applies"), MwSave::Apply(Snapshot, *Loaded, LoadedEnvironment, &Store, &LoadedFrame, Error)))
	{
		AddError(Error);
		return false;
	}

	UBoxComponent* FreshGate = NewObject<UBoxComponent>(Instance, TEXT("FreshGate"));
	FreshGate->SetMobility(EComponentMobility::Movable);
	UBoxComponent* OtherGate = NewObject<UBoxComponent>(Instance, TEXT("OtherGate"));
	OtherGate->SetMobility(EComponentMobility::Movable);

	FMwScriptRefDesc FreshDesc = Desc;
	FreshDesc.StableId = 42;
	FreshDesc.Live = FreshGate;
	FMwScriptRefDesc OtherDesc = Desc;
	OtherDesc.RefNum = 12;
	OtherDesc.StableId = 43;
	OtherDesc.Live = OtherGate;

	FMwFrameClock FreshClock;
	FreshClock.ActiveCells.Add(TEXT("test_rotation"));
	LoadedFrame.BeginFrame(FreshClock, {FreshDesc, OtherDesc});

	TArray<MwScriptFrame::FFrameRef*> FreshRefs;
	static_cast<MwScriptFrame::IFrameWorld&>(LoadedFrame).ActiveRefs(FreshRefs);
	if (!TestEqual(TEXT("both references run in the loaded world"), FreshRefs.Num(), 2))
	{
		return false;
	}
	const MwScriptFrame::FFrameRef* Turned = FreshRefs[0]->CombatRefNum == 11 ? FreshRefs[0] : FreshRefs[1];
	const MwScriptFrame::FFrameRef* Unturned = FreshRefs[0] == Turned ? FreshRefs[1] : FreshRefs[0];
	TestTrue(TEXT("the rebuilt reference keeps the angle of the script"),
			 Turned->Rot.Equals(FVector(20.0, 0.0, 0.0), 1e-4));
	TestTrue(TEXT("the rebuilt component turns with it"),
			 FreshGate->GetComponentQuat().Equals(MwCoords::ToUeRotation(FVector(20.0, 0.0, 0.0)), 1e-4));
	TestTrue(TEXT("the other reference of the same base stays at zero"),
			 Unturned->Rot.Equals(FVector::ZeroVector, 1e-4));
	return true;
}
