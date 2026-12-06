// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptRunner.h"
#include "World/MwScriptWorld.h"
#include "World/MwWorldState.h"

/* The world a result script runs against in the game: World/MwScriptWorld.cpp, the real IWorld over
   UMwWorldState and the content of the load order (runtime step 24 portion 3).

   The scene is the ring quest of Fargoth, the same three INFOs Tests/MwScriptRunnerTest.cpp runs against the
   fake world and tools/tes3tool/mwinterp.py runs against its own: the answer about the ring, which writes the
   journal at 10 and asks a question, and the answer that takes the ring. Here the world is the state of the
   game: the inventory of the player and the store of Fargoth, the journal of the load order, the disposition
   of the NPC_ records, and the locals of the script of the person. The action log has to be the same text. */

namespace MwScriptWorldTest
{
	// Where the ESM of the data check is: <repo>/runtime/mw, or the Data Files folder of config/paths.json.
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
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")),
												  TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// The INFO of the store with that INAM, in the order of the topics.
	static const MwDialogue::FInfo* FindInfo(const MwDialogue::FStore& Store, const FString& Id)
	{
		for (const FString& Key : Store.Order)
		{
			const MwDialogue::FDialogue* Topic = Store.Topics.Find(Key);
			if (Topic == nullptr)
			{
				continue;
			}
			for (const MwDialogue::FInfo& Info : Topic->Infos)
			{
				if (Info.Id == Id)
				{
					return &Info;
				}
			}
		}
		return nullptr;
	}

	// One INFO of the dialogue, over the real world: the locals of the actor come from the state and go back.
	static MwScriptRunner::FReport RunInfo(FMwScriptWorld& World, const MwDialogue::FInfo& Info,
										   const TMap<FString, TCHAR>* Locals, const FString& Actor,
										   UMwWorldState& State)
	{
		const MwScript::FContext Context;
		MwScript::FParseResult Parsed = MwScript::Parse(Info.ResultScript, Info.Id, Context, false, Locals);
		MwScriptRunner::FReport Failed;
		if (!Parsed.Ok())
		{
			Failed.bCompleted = false;
			Failed.Errors.Add(TEXT("parse_error"));
			return Failed;
		}
		// DialogueManager::compile: the locals of the script of the actor, its reference's values and all.
		MwScriptRunner::FScriptInstance Instance = World.MakeInstance(Actor, Locals, Info.Id);
		MwScriptRunner::FInterpreter Interpreter(World, Actor, Instance);
		const MwScriptRunner::FReport Report = Interpreter.Run(Parsed.Body);
		World.CommitLocals(Actor, Interpreter.GetInstance());
		return Report;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptWorldTest, "MorrowindUE.World.MwScriptWorld.RingQuest", MW_TEST_FLAGS)

bool FMwScriptWorldTest::RunTest(const FString&)
{
	using namespace MwScriptWorldTest;

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}

	// The content of the load order: the GLOB records, the NPC_ records and the GMST records the world reads.
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{ EsmPath }, Content, Error)))
	{
		return false;
	}

	// The state of the game, driven directly on a game instance of its own (MwWorldStateTest does the same).
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	FString StoreError;
	const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);
	if (!TestNotNull(TEXT("the dialogue store of the load order"), Store))
	{
		return false;
	}

	// The three INFOs of the scene, the same INAMs Tests/MwScriptRunnerTest.cpp picks.
	const MwDialogue::FInfo* AskRing = MwScriptWorldTest::FindInfo(*Store, TEXT("2507536232473510507"));
	const MwDialogue::FInfo* GiveRing = MwScriptWorldTest::FindInfo(*Store, TEXT("3245423813243151497"));
	if (!TestTrue(TEXT("the two INFOs are in the file"), AskRing != nullptr && GiveRing != nullptr))
	{
		return false;
	}
	const TMap<FString, TCHAR>* Locals = Store->ScriptLocalsFor(TEXT("LocalState"));
	if (!TestTrue(TEXT("LocalState declares state"), Locals != nullptr && Locals->Contains(TEXT("state"))))
	{
		return false;
	}

	// The journal of the load order: the topic and the indexes its INFOs hold.
	const MwDialogue::FDialogue* Journal = Store->Topic(TEXT("MS_FargothRing"));
	if (!TestNotNull(TEXT("MS_FargothRing is a topic of the store"), Journal))
	{
		return false;
	}
	TestEqual(TEXT("and of the journal type"), Journal->TypeName, FString(TEXT("journal")));

	// The player stands in Fargoth's house with the ring in their pack.
	TestTrue(TEXT("the player has the ring"), State->Give(TEXT("ring_keley"), 1));
	TestEqual(TEXT("one ring"), State->Count(TEXT("ring_keley")), 1);

	// The two people of the scene, at the disposition their NPC_ record gives them.
	FMwScriptWorld World(*State, Content, Store);
	const int32 FargothBase = World.GetDisposition(TEXT("fargoth"));
	const int32 ArrilleBase = World.GetDisposition(TEXT("arrille"));
	TestTrue(TEXT("Fargoth is an NPC of the load order"), FargothBase != 0);
	TestTrue(TEXT("Arrille is one too"), ArrilleBase != 0);

	// The store of Fargoth starts from the NPCO lines of his record; a ring is not among them. The world
	// seeds it the first time an instruction asks for it, GetItemCount included.
	TestEqual(TEXT("Fargoth does not have the ring yet"), World.ItemCount(TEXT("fargoth"), TEXT("ring_keley")),
		static_cast<int64>(0));
	const TArray<UMwWorldState::FSlot>* FargothBefore = State->NpcSlots(TEXT("fargoth"));
	if (!TestTrue(TEXT("his NPCO lines are seeded"), FargothBefore != nullptr && FargothBefore->Num() > 0))
	{
		return false;
	}
	const int32 WornCount = FargothBefore->Num();

	// The player asks about the ring and then hands it over.
	const MwScriptRunner::FReport First = MwScriptWorldTest::RunInfo(World, *AskRing, Locals, TEXT("fargoth"), *State);
	TestTrue(TEXT("the first reply ran on the real world"), First.bCompleted);
	TestEqual(TEXT("with nothing unsupported"), First.Unsupported.Num(), 0);
	TestEqual(TEXT("the journal is at 10"), State->JournalIndex(TEXT("MS_FargothRing")), 10);
	TestEqual(TEXT("and the answer offered two buttons"), World.Choices().Num(), 2);

	World.ResetDialogue();
	const MwScriptRunner::FReport Second = MwScriptWorldTest::RunInfo(World, *GiveRing, Locals, TEXT("fargoth"), *State);
	TestTrue(TEXT("the second reply ran"), Second.bCompleted);
	TestEqual(TEXT("with nothing unsupported"), Second.Unsupported.Num(), 0);

	// The ring left the pack of the player and is in the store of Fargoth.
	TestEqual(TEXT("the player has no ring left"), State->Count(TEXT("ring_keley")), 0);
	TestEqual(TEXT("Fargoth has it"), State->NpcCount(TEXT("fargoth"), TEXT("ring_keley")), 1);
	if (const TArray<UMwWorldState::FSlot>* After = State->NpcSlots(TEXT("fargoth")))
	{
		// What the script added is one stack more than the record gave him; his NPCO lines are still his.
		TestEqual(TEXT("one stack more than the record"), After->Num(), WornCount + 1);
	}

	// The journal of the world, and the two entries the INFOs wrote.
	TestEqual(TEXT("the journal is at 100"), State->JournalIndex(TEXT("MS_FargothRing")), 100);
	TestEqual(TEXT("two entries"), State->JournalEntries().Num(), 2);
	if (State->JournalEntries().Num() == 2)
	{
		// Step 27: an entry is the INFO of its journal index (JournalEntry::idFromIndex), not the number.
		TestEqual(TEXT("the first is the INFO of index 10"), State->JournalEntries()[0].InfoId,
				  FString(TEXT("107293085298027187")));
		TestEqual(TEXT("of that topic"), State->JournalEntries()[0].Topic, FString(TEXT("MS_FargothRing")));
		TestEqual(TEXT("said by Fargoth"), State->JournalEntries()[0].ActorName, FString(TEXT("fargoth")));
		const MwDialogue::FInfo* FirstInfo = nullptr;
		for (const MwDialogue::FInfo* Info : Store->InfosOf(TEXT("MS_FargothRing")))
		{
			if (Info->Id == State->JournalEntries()[0].InfoId)
			{
				FirstInfo = Info;
				break;
			}
		}
		TestTrue(TEXT("and its text is the response of that INFO"),
				 FirstInfo != nullptr && State->JournalEntries()[0].Text == FirstInfo->Text);
		TestEqual(TEXT("the second is the INFO of index 100"), State->JournalEntries()[1].InfoId,
				  FString(TEXT("28408258022762328016")));
	}

	// The disposition of the two people: the base of the record, raised by what the script said.
	TestEqual(TEXT("Fargoth is 50 higher"), World.GetDisposition(TEXT("fargoth")), FargothBase + 50);
	TestEqual(TEXT("Arrille 40 higher"), World.GetDisposition(TEXT("arrille")), ArrilleBase + 40);

	// The local of Fargoth's own script, kept by the reference and not by the run.
	const TMap<FString, double>* Written = State->ScriptLocals(TEXT("fargoth"));
	if (!TestNotNull(TEXT("the locals of Fargoth's reference"), Written))
	{
		return false;
	}
	TestEqual(TEXT("state is -1"), Written->FindRef(TEXT("state")), -1.0);

	// The lines the world has to say: the journal entry twice and the ring leaving the pack.
	bool bJournalSaid = false;
	bool bRemovedSaid = false;
	for (const FString& Line : World.Messages())
	{
		if (Line.Equals(Content.GmstText(TEXT("sJournalEntry"), TEXT("Journal entry added.")), ESearchCase::IgnoreCase))
		{
			bJournalSaid = true;
		}
		if (Line.Contains(TEXT("removed from your inventory")))
		{
			bRemovedSaid = true;
		}
	}
	TestTrue(TEXT("the journal entry was announced"), bJournalSaid);
	TestTrue(TEXT("the ring leaving the pack was announced"), bRemovedSaid);
	TestEqual(TEXT("no reference the world does not know"), World.UnknownRefs().Num(), 0);

	// The action log: the same text the reference interpreter writes for the same two replies.
	FString Log;
	for (const FString& Line : World.ActionLog())
	{
		Log += Line + TEXT("\n");
	}
	const FString Want = FString::Printf(TEXT(
		"journal_entry topic=\"MS_FargothRing\" index=10 actor=\"fargoth\"\n"
		"choice text=\"Uhhh. No, sorry. No ring.\" choice=1\n"
		"choice text=\"Yes, I found it! Here take it.\" choice=2\n"
		"journal_entry topic=\"MS_FargothRing\" index=100 actor=\"fargoth\"\n"
		"additem ref=\"fargoth\" item=\"ring_keley\" count=1\n"
		"removeitem ref=\"player\" item=\"ring_keley\" count=1 removed=1\n"
		"set_local script=\"3245423813243151497\" name=\"state\" value=-1\n"
		"moddisposition ref=\"fargoth\" value=50 disposition=%d\n"
		"moddisposition ref=\"arrille\" value=40 disposition=%d\n"),
		FargothBase + 50, ArrilleBase + 40);
	TestEqual(TEXT("the action log of the ring quest on the real world"), Log, Want);
	return true;
}

/* The six instructions of runtime step 24 portion 4 over the real world: the reputation of a person and of
   the player, the factions of the player (rank and reputation), and the flag Enable and Disable leave. The
   factions of config/player.json are only the start value: SeedPlayerFactions writes them once and a script
   that joins or raises a faction afterwards wins, which is what the dialogue filter then reads. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptWorldStatsTest,
	"MorrowindUE.World.MwScriptWorld.PlayerStats", MW_TEST_FLAGS)

bool FMwScriptWorldStatsTest::RunTest(const FString&)
{
	using namespace MwScriptWorldTest;

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{ EsmPath }, Content, Error)))
	{
		return false;
	}
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	FString StoreError;
	const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);

	FMwScriptWorld World(*State, Content, Store);

	// SetDisposition: the base disposition of the person, not clamped (mwscript_statsextensions.cpp:719-733).
	const int32 FargothBase = World.GetDisposition(TEXT("fargoth"));
	World.SetDisposition(TEXT("fargoth"), 120);
	TestEqual(TEXT("120, not clamped to 100"), World.GetDisposition(TEXT("fargoth")), 120);
	// A reference that is not an NPC_ record is logged and skipped.
	World.SetDisposition(TEXT("scamp"), 30);
	TestEqual(TEXT("the creature keeps nothing"), State->NpcDisposition(TEXT("scamp"), MwDialogue::FNpcBrief()), 0);

	// ModReputation: the reputation of the NPC_ record until a script moves it.
	const int32 RepBase = World.GetReputation(TEXT("fargoth"));
	World.ModReputation(TEXT("fargoth"), 5);
	TestEqual(TEXT("5 higher"), World.GetReputation(TEXT("fargoth")), RepBase + 5);
	World.ModReputation(TEXT("player"), 3);
	TestEqual(TEXT("the player has a reputation too"), State->Reputation(TEXT("player")), 3);

	// The factions: the character of the config is the start value, the state is the truth after it.
	FMwPlayer Character = FMwPlayer::Default();
	Character.Factions.Add({ TEXT("Thieves Guild"), 2 });
	State->SeedPlayerFactions(Character);
	TestEqual(TEXT("the rank the file gives"), State->PlayerFactionRank(TEXT("thieves guild")), 2);
	// Seeding again does not undo what a script did.
	World.PcRaiseRank(TEXT("fargoth"), TEXT("thieves guild"));
	TestEqual(TEXT("one rank up"), State->PlayerFactionRank(TEXT("thieves guild")), 3);
	State->SeedPlayerFactions(Character);
	TestEqual(TEXT("and the seed does not write it back"), State->PlayerFactionRank(TEXT("thieves guild")), 3);
	World.PcJoinFaction(TEXT("fargoth"), TEXT("Thieves Guild"));
	TestEqual(TEXT("a member stays a member"), State->PlayerFactionRank(TEXT("thieves guild")), 3);
	World.PcJoinFaction(TEXT("fargoth"), TEXT("Blade"));
	TestEqual(TEXT("a new faction starts at 0"), State->PlayerFactionRank(TEXT("blade")), 0);
	World.ModPcFactionRep(TEXT("fargoth"), TEXT("thieves guild"), 20);
	TestEqual(TEXT("the faction reputation of the player"), State->PlayerFactionRep(TEXT("thieves guild")), 20);
	// The faction of the actor, which the forms without an argument use (getDialogueActorFaction).
	FString ActorFaction;
	const bool bHasFaction = World.ActorFaction(TEXT("fargoth"), ActorFaction);
	TestEqual(TEXT("the faction of the NPC_ record, or none"), bHasFaction, !ActorFaction.IsEmpty());

	// Enable and Disable: the flag of the reference, and the early return of the second call.
	TestFalse(TEXT("Fargoth starts enabled"), State->IsDisabled(TEXT("fargoth")));
	World.SetDisabled(TEXT("fargoth"), true);
	TestTrue(TEXT("Disable turns him off"), State->IsDisabled(TEXT("fargoth")));
	World.SetDisabled(TEXT("fargoth"), true);
	TestTrue(TEXT("and the second call changes nothing"), State->IsDisabled(TEXT("fargoth")));
	World.SetDisabled(TEXT("fargoth"), false);
	TestFalse(TEXT("Enable shows him again"), State->IsDisabled(TEXT("fargoth")));

	// The action log of all of it, line by line: the text of mwinterp.py.
	FString Log;
	for (const FString& Line : World.ActionLog())
	{
		Log += Line + TEXT("\n");
	}
	TestTrue(TEXT("the log names the instructions"), Log.Contains(TEXT("setdisposition ref=\"fargoth\" disposition=120\n")));
	TestTrue(TEXT("the reputation"), Log.Contains(FString::Printf(TEXT("modreputation ref=\"fargoth\" value=5 reputation=%d\n"), RepBase + 5)));
	TestTrue(TEXT("the rank"), Log.Contains(TEXT("pcraiserank faction=\"thieves guild\" rank=3 joined=0\n")));
	TestTrue(TEXT("the faction reputation"), Log.Contains(TEXT("modpcfacrep faction=\"thieves guild\" value=20 reputation=20\n")));
	TestTrue(TEXT("and Enable and Disable"),
		Log.Contains(TEXT("disable ref=\"fargoth\"\ndisable_noop ref=\"fargoth\"\nenable ref=\"fargoth\"\n")));
	return true;
}

/* Runtime step 41: the stat functions of a result script over the world of the game. Fargoth's script raises his
   strength and hurts him; the player's destruction goes up through player->. The changed values land in the world
   state (UMwWorldState::ActorStats and the player's stats), and none of the names is unsupported any more. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptWorldActorStatsTest,
	"MorrowindUE.World.MwScriptWorld.ActorStats", MW_TEST_FLAGS)

bool FMwScriptWorldActorStatsTest::RunTest(const FString&)
{
	using namespace MwScriptWorldTest;

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{ EsmPath }, Content, Error)))
	{
		return false;
	}
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	FString StoreError;
	const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);
	FMwScriptWorld World(*State, Content, Store);

	FMwActorStats Before;
	if (!TestTrue(TEXT("fargoth has stats"), State->ActorStats(Content, TEXT("fargoth"), Before)))
	{
		return false;
	}
	const int32 DestructionBefore = State->PlayerStats(&Content).Skills[10].Value();

	const FString Source = TEXT("float h\nModStrength 5\nModCurrentHealth -10\nset h to GetHealth\n"
		"if ( GetHealthGetRatio < 1 )\nplayer->ModDestruction 3\nendif\n");
	const MwScript::FContext Context;
	MwScript::FParseResult Parsed = MwScript::Parse(Source, TEXT("stats_test"), Context, false, nullptr);
	if (!TestTrue(TEXT("the script parses"), Parsed.Ok()))
	{
		return false;
	}
	MwScriptRunner::FScriptInstance Script = World.MakeInstance(TEXT("fargoth"), nullptr, TEXT("stats_test"));
	MwScriptRunner::FInterpreter Interpreter(World, TEXT("fargoth"), Script);
	const MwScriptRunner::FReport Report = Interpreter.Run(Parsed.Body);
	TestTrue(TEXT("the script ran to the end"), Report.bCompleted);
	for (const TPair<FString, int32>& Name : Report.Unsupported)
	{
		AddError(FString::Printf(TEXT("still unsupported: %s"), *Name.Key));
	}

	FMwActorStats After;
	State->ActorStats(Content, TEXT("fargoth"), After);
	TestEqual(TEXT("ModStrength 5"), After.Attributes[0].Value(), Before.Attributes[0].Value() + 5);
	TestEqual(TEXT("ModCurrentHealth -10"), After.Health.Current, Before.Health.Current - 10.f);
	TestEqual(TEXT("player->ModDestruction 3 (the ratio was below 1)"),
		State->PlayerStats(&Content).Skills[10].Value(), DestructionBefore + 3);
	return true;
}
