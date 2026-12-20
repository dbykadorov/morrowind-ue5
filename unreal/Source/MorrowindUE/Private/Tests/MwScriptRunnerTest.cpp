// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwDialogue.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptRunner.h"
#include "Tests/MwScriptFakeWorld.h"

/* The runner of MWScript: World/MwScriptRunner.cpp against the cases of tests/test_mwinterp.py, which is the
   reference interpreter (tools/tes3tool/mwinterp.py) walking the tree of mwscript.py.

   The first test is the rules of that reference one by one: the types of the values, the truncation of a
   store, the test of an if read as an integer, integer division, the step limit, the instructions, and what an
   unsupported name does. The second is the ring quest of Fargoth, the scene of
   ai/plans/160-roadmap-first-playable.md: the same three INFOs, the same world, the same action log. The third
   runs every result script of Morrowind.esm and compares the whole action log with
   runtime/cache/reports/mwinterp_actions.json, which tools/tes3tool/mwinterp.py writes (the ue step of
   scripts/checks.py runs it before the editor, as it runs mwscript.py --parse-report for Tests/MwScriptTest). */

namespace MwScriptRunnerTest
{
	using namespace MwScript;
	using namespace MwScriptRunner;

	using namespace MwScriptFake;

	// The key of a row of the report without the number of the repeat: the topic and the INAM of the INFO.
	static FString GroupKey(const FString& Key)
	{
		int32 At = 0;
		return Key.FindLastChar(TEXT('|'), At) ? Key.Left(At) : Key;
	}

	/* The id the survey gives an INFO: the INAM is written as a decimal string, and mwscript_survey reads the
	   four bytes it starts with as a little-endian number (the same conversion Tests/MwScriptTest.cpp uses). */
	static FString SurveyInfoId(const FString& Id)
	{
		uint32 Raw = 0;
		for (int32 i = 0; i < 4 && i < Id.Len(); ++i)
		{
			Raw |= (static_cast<uint32>(static_cast<uint8>(Id[i])) << (8 * i));
		}
		return FString::Printf(TEXT("%u"), Raw);
	}

	/* The fake world that keeps a death table: GetDeadCount reads IWorld::NpcDeadCount, and the real world
	   (World/MwScriptWorld.cpp) answers it from UMwWorldState::NpcDeadCount, a lookup of the lower-cased id. */
	class FDeadFakeWorld : public FFakeWorld
	{
	public:
		// lower-cased npc id -> the deaths recorded under it.
		TMap<FString, int32> DeadCounts;

		int32 NpcDeadCount(const FString& NpcId) const override
		{
			return DeadCounts.FindRef(NpcId.ToLower());
		}
	};
}

// --------------------------------------------------------------------------- the rules of the reference

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptRunnerTest, "MorrowindUE.World.MwScriptRunner.Run", MW_TEST_FLAGS)

bool FMwScriptRunnerTest::RunTest(const FString&)
{
	using namespace MwScriptRunnerTest;

	// test_a_declaration_makes_a_local_and_a_local_starts_at_zero
	{
		FFakeWorld World;
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("short state\nfloat height\n"), FString(), nullptr,
			FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("the script completed"), Report.bCompleted);
		TestEqual(TEXT("a short local starts at 0"), Instance.Get(TEXT("state")).AsInt(), static_cast<int64>(0));
		TestEqual(TEXT("a float local starts at 0.0"), Instance.Get(TEXT("height")).AsFloat(), 0.0);
		TestTrue(TEXT("and is a float value"), Instance.Get(TEXT("height")).bFloat);
	}

	// test_set_writes_a_local_and_a_short_truncates_a_float, and test_set_widens_an_integer_into_a_float_local
	{
		FFakeWorld World;
		FScriptInstance Instance;
		Run(World, TEXT("short state\nset state to 2.9\n"), FString(), nullptr, FString(TEXT("player")), 200000,
			&Instance);
		TestEqual(TEXT("a short local truncates a float"), Instance.Get(TEXT("state")).AsInt(),
			static_cast<int64>(2));
		Run(World, TEXT("float f\nset f to 3\n"), FString(), nullptr, FString(TEXT("player")), 200000,
			&Instance);
		TestEqual(TEXT("a float local widens an integer"), Instance.Get(TEXT("f")).AsFloat(), 3.0);
	}

	// test_set_reads_a_global_of_the_world_and_writes_it_back
	{
		FFakeWorld World;
		World.Globals.Add(TEXT("myglobal"), FGlobal{ TEXT('s'), 7.0 });
		const FReport Report = Run(World, TEXT("set myglobal to myglobal + 1\n"));
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the global grew"), static_cast<int64>(World.Globals[TEXT("myglobal")].Value),
			static_cast<int64>(8));
		TestEqual(TEXT("and one entry was logged"), Log(World),
			FString(TEXT("set_global name=\"myglobal\" type=\"s\" value=8")));
	}

	// test_set_to_an_unknown_variable_does_nothing_and_is_logged
	{
		FFakeWorld World;
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set nosuchthing to 3\n"), FString(), nullptr,
			FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("no local was written"), Instance.GetValues().Num(), 0);
		TestEqual(TEXT("and the line is logged"), Log(World),
			FString(TEXT("unknown_variable name=\"nosuchthing\" line=1")));
	}

	// test_if_elseif_else_picks_one_clause
	{
		const TMap<FString, TCHAR> Locals = { { TEXT("hit"), TEXT('s') } };
		const int32 Cases[] = { 1, 2, 9 };
		const int32 Want[] = { 1, 2, 3 };
		for (int32 i = 0; i < 3; ++i)
		{
			FFakeWorld World;
			FScriptInstance Instance;
			const FString Source = FString::Printf(TEXT("short x\nset x to %d\n"
				"if ( x == 1 )\n  set hit to 1\nelseif ( x == 2 )\n  set hit to 2\n"
				"else\n  set hit to 3\nendif\n"), Cases[i]);
			const FReport Report = Run(World, Source, FString(), &Locals, FString(TEXT("player")), 200000,
				&Instance);
			TestTrue(TEXT("completed"), Report.bCompleted);
			TestEqual(*FString::Printf(TEXT("x = %d takes the %d clause"), Cases[i], Want[i]),
				Instance.Get(TEXT("hit")).AsInt(), static_cast<int64>(Want[i]));
		}
	}

	// test_a_float_test_is_truncated_before_the_compare_to_zero
	{
		const TMap<FString, TCHAR> Locals = { { TEXT("hit"), TEXT('s') } };
		FFakeWorld World;
		FScriptInstance Instance;
		Run(World, TEXT("float f\nset f to 0.5\nif f\n  set hit to 1\nelse\n  set hit to 2\nendif\n"),
			FString(), &Locals, FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("OpSkipZero reads mInteger: 0.5 is false"), Instance.Get(TEXT("hit")).AsInt(),
			static_cast<int64>(2));
		Run(World, TEXT("float f\nset f to 1.5\nif f\n  set hit to 1\nelse\n  set hit to 2\nendif\n"),
			FString(), &Locals, FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("and 1.5 is true"), Instance.Get(TEXT("hit")).AsInt(), static_cast<int64>(1));
	}

	// test_while_runs_until_the_test_fails
	{
		FFakeWorld World;
		FScriptInstance Instance;
		Run(World, TEXT("long i\nset i to 0\nwhile ( i < 4 )\n  set i to i + 1\nendwhile\n"), FString(),
			nullptr, FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("the loop ran four times"), Instance.Get(TEXT("i")).AsInt(), static_cast<int64>(4));
	}

	// test_return_ends_the_script_like_setpc_minus_one
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("hit"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set hit to 1\nreturn\nset hit to 2\n"), FString(), &Locals,
			FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("the script returned"), Report.bReturned);
		TestTrue(TEXT("and completed"), Report.bCompleted);
		TestEqual(TEXT("the rest did not run"), Instance.Get(TEXT("hit")).AsInt(), static_cast<int64>(1));
	}

	// test_a_step_limit_stops_an_endless_loop
	{
		FFakeWorld World;
		const FReport Report = Run(World, TEXT("long i\nset i to 0\nwhile ( i == 0 )\n  set i to i\nendwhile\n"),
			FString(), nullptr, FString(TEXT("player")), 50);
		TestFalse(TEXT("the step limit ended the script"), Report.bCompleted);
		TestEqual(TEXT("and named it"), ErrorsText(Report), FString(TEXT("step_limit")));
	}

	// test_integer_division_truncates_toward_zero_and_float_division_does_not
	{
		FFakeWorld World;
		TestEqual(TEXT("7 / 2 is 3"), ValueOf(World, TEXT("7 / 2")).AsInt(), static_cast<int64>(3));
		World.Log.Reset();
		TestEqual(TEXT("-7 / 2 is -3, not -4"), ValueOf(World, TEXT("-7 / 2")).AsInt(), static_cast<int64>(-3));
		World.Log.Reset();
		TestEqual(TEXT("7.0 / 2 is 3.5"), ValueOf(World, TEXT("7.0 / 2")).AsFloat(), 3.5);
	}

	// test_one_float_operand_makes_the_whole_expression_float
	{
		FFakeWorld World;
		TestEqual(TEXT("1 + 2.5 is 3.5"), ValueOf(World, TEXT("1 + 2.5")).AsFloat(), 3.5);
		World.Log.Reset();
		TestEqual(TEXT("2 * 3 is 6"), ValueOf(World, TEXT("2 * 3")).AsInt(), static_cast<int64>(6));
	}

	// test_a_name_that_is_nothing_is_the_number_zero_and_is_counted
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		Run(World, TEXT("set probe to nosuchname + 1\n"), FString(), &Locals, FString(TEXT("player")), 200000,
			&Instance);
		TestEqual(TEXT("the name is the number 0"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(1));
		TestEqual(TEXT("and counted"), World.UnknownNames.FindRef(TEXT("nosuchname")), 1);
	}

	// test_division_by_zero_ends_the_script
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set probe to 1 / 0\nset probe to 9\n"), FString(), &Locals,
			FString(TEXT("player")), 200000, &Instance);
		TestFalse(TEXT("the script stopped"), Report.bCompleted);
		TestEqual(TEXT("with the cause"), ErrorsText(Report), FString(TEXT("division_by_zero")));
		TestEqual(TEXT("and the local kept 0"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(0));
	}

	// test_journal_adds_an_entry_the_journal_knows_and_moves_the_index
	{
		FFakeWorld World;
		World.JournalData.Add(TEXT("ms_fargothring"), TSet<int32>{ 10, 100 });
		const FReport Report = Run(World, TEXT("Journal MS_FargothRing 10\n"), FString(), nullptr,
			FString(TEXT("fargoth")));
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the index moved"), World.JournalIndex(TEXT("MS_FargothRing")), 10);
		TestEqual(TEXT("and the entry was added"), Log(World),
			FString(TEXT("journal_entry topic=\"MS_FargothRing\" index=10 actor=\"fargoth\"")));
	}

	// test_journal_of_an_unknown_index_only_moves_the_index_up
	{
		FFakeWorld World;
		World.JournalData.Add(TEXT("ms_fargothring"), TSet<int32>{ 10 });
		Run(World, TEXT("Journal MS_FargothRing 40\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the index moved up"), World.JournalIndex(TEXT("MS_FargothRing")), 40);
		TestEqual(TEXT("with no entry: the index moved and the journal says it knew nothing"), Log(World),
			FString(TEXT("journal_index topic=\"MS_FargothRing\" index=40\n"
				"journal_unknown_entry topic=\"MS_FargothRing\" index=40 actor=\"fargoth\"")));
		Run(World, TEXT("Journal MS_FargothRing 20\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("and the index never goes down"), World.JournalIndex(TEXT("MS_FargothRing")), 40);
	}

	// test_getjournalindex_is_zero_for_a_quest_never_heard_of
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set probe to GetJournalIndex MS_FargothRing\n"), FString(),
			&Locals, FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("an unknown quest is at 0"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(0));
		TestEqual(TEXT("and the function is supported"), UnsupportedText(Report), FString());
	}

	/* GetDeadCount reads the death table (IWorld::NpcDeadCount); the real world normalizes the id to the
	   lower case (UMwWorldState::NpcDeadCount). The fake keeps a table so a nonzero count catches an
	   implementation that pushes zero for every id. */
	{
		FDeadFakeWorld World;
		World.DeadCounts.Add(TEXT("fargoth"), 2);
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set probe to GetDeadCount \"Fargoth\"\n"), FString(),
			&Locals, FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the mixed-case id finds the two deaths recorded under the lower-cased id"),
			Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(2));
		TestEqual(TEXT("and the function is supported"), UnsupportedText(Report), FString());
		Run(World, TEXT("set probe to GetDeadCount \"arrille\"\n"), FString(), &Locals,
			FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("an id nobody died under counts 0"), Instance.Get(TEXT("probe")).AsInt(),
			static_cast<int64>(0));
	}

	// test_journal_index_can_drive_a_condition
	{
		FFakeWorld World;
		World.JournalData.Add(TEXT("ms_fargothring"), TSet<int32>{ 10 });
		Run(World, TEXT("Journal MS_FargothRing 10\n"));
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		Run(World, TEXT("if ( GetJournalIndex MS_FargothRing == 10 )\n  set probe to 1\nendif\n"), FString(),
			&Locals, FString(TEXT("player")), 200000, &Instance);
		TestEqual(TEXT("the condition read the index"), Instance.Get(TEXT("probe")).AsInt(),
			static_cast<int64>(1));
	}

	// test_additem_goes_to_the_implicit_reference_and_getitemcount_counts_it
	{
		FFakeWorld World;
		Run(World, TEXT("AddItem \"ring_keley\" 2\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the item went to the speaker"), World.ItemCount(TEXT("fargoth"), TEXT("ring_keley")),
			static_cast<int64>(2));
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		Run(World, TEXT("set probe to GetItemCount \"ring_keley\"\n"), FString(), &Locals,
			FString(TEXT("fargoth")), 200000, &Instance);
		TestEqual(TEXT("and was counted"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(2));
	}

	// test_an_explicit_reference_names_the_container
	{
		FFakeWorld World;
		Run(World, TEXT("player->AddItem \"ring_keley\" 1\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the explicit reference holds it"), World.ItemCount(TEXT("player"), TEXT("ring_keley")),
			static_cast<int64>(1));
		TestFalse(TEXT("and not the speaker"), World.Inventories.Contains(TEXT("fargoth")));
	}

	// test_additem_of_zero_is_a_noop_and_a_negative_count_is_the_uint16_of_it
	{
		FFakeWorld World;
		Run(World, TEXT("AddItem \"a\" 0\nAddItem \"b\" -1\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("a negative count is the uint16 of it"), World.ItemCount(TEXT("fargoth"), TEXT("b")),
			static_cast<int64>(65535));
		TestEqual(TEXT("and the zero is logged as a no-op"), Log(World), FString(
			TEXT("additem_noop ref=\"fargoth\" item=\"a\" count=0\nadditem ref=\"fargoth\" item=\"b\" count=65535")));
	}

	// test_the_small_gold_ids_are_one_item_in_the_store
	{
		FFakeWorld World;
		Run(World, TEXT("AddItem \"gold_005\" 2\nAddItem \"gold_010\" 1\n"), FString(), nullptr,
			FString(TEXT("player")));
		TestEqual(TEXT("the small gold ids are gold_001"), World.ItemCount(TEXT("player"), TEXT("gold_001")),
			static_cast<int64>(3));
	}

	// test_item_ids_of_the_inventory_are_case_insensitive
	{
		// ContainerStore compares ids with Misc::StringUtils::ciEqual (mwscript_containerextensions.cpp), and
		// mwinterp.py keys a container by the lower-cased id: "bk_TreasuryOrders" is the seeded bk_treasuryorders.
		FFakeWorld World;
		Run(World, TEXT("AddItem \"bk_TreasuryOrders\" 1\nRemoveItem \"bk_treasuryorders\" 1\n"), FString(), nullptr,
			FString(TEXT("player")));
		TestEqual(TEXT("the item added in one case is removed in another"),
			World.ItemCount(TEXT("player"), TEXT("bk_treasuryorders")), static_cast<int64>(0));
		TestEqual(TEXT("and the log names the lower-cased id"), Log(World), FString(
			TEXT("additem ref=\"player\" item=\"bk_treasuryorders\" count=1\n"
				"removeitem ref=\"player\" item=\"bk_treasuryorders\" count=1 removed=1")));
		FFakeWorld Gold;
		Run(Gold, TEXT("AddItem \"Gold_010\" 1\nRemoveItem \"Gold_001\" 0\n"), FString(), nullptr,
			FString(TEXT("player")));
		TestEqual(TEXT("the gold folding applies whatever the case"), Log(Gold), FString(
			TEXT("additem ref=\"player\" item=\"gold_001\" count=1\n"
				"removeitem_noop ref=\"player\" item=\"gold_001\" count=0")));
	}

	// test_removeitem_removes_what_is_there_and_no_more
	{
		FFakeWorld World;
		World.Inventories.Add(TEXT("player"), TArray<TPair<FString, int64>>{ TPair<FString, int64>(TEXT("ring_keley"), 1) });
		Run(World, TEXT("player->RemoveItem \"ring_keley\" 5\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the stack is gone"), World.ItemCount(TEXT("player"), TEXT("ring_keley")),
			static_cast<int64>(0));
		TestEqual(TEXT("and only what was there was removed"), Log(World),
			FString(TEXT("removeitem ref=\"player\" item=\"ring_keley\" count=5 removed=1")));
	}

	// test_addtopic_records_a_known_topic
	{
		FFakeWorld World;
		Run(World, TEXT("AddTopic \"Fargoth's hiding place\"\n"));
		TestTrue(TEXT("the topic is known"), World.Topics.Contains(TEXT("fargoth's hiding place")));
		TestEqual(TEXT("and logged with the text the script wrote"), Log(World),
			FString(TEXT("addtopic topic=\"Fargoth's hiding place\"")));
	}

	// test_messagebox_records_the_box_and_its_buttons
	{
		FFakeWorld World;
		Run(World, TEXT("messagebox \"You have nothing to say.\" \"Leave\"\n"));
		TestEqual(TEXT("one box"), World.Boxes.Num(), 1);
		TestEqual(TEXT("with its buttons"), Log(World),
			FString(TEXT("messagebox message=\"You have nothing to say.\" buttons=[\"Leave\"]")));
	}

	// test_choice_records_the_pairs_of_text_and_index
	{
		FFakeWorld World;
		Run(World, TEXT("choice \"Uhhh. No, sorry. No ring.\" 1 \"Yes, I found it! Here take it.\" 2\n"));
		TestEqual(TEXT("two choices"), World.Choices.Num(), 2);
		TestEqual(TEXT("the second one"), World.Choices[1].Value, static_cast<int64>(2));
	}

	// test_moddisposition_moves_the_disposition_of_the_implicit_reference
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		World.NpcIds.Add(TEXT("fargoth"));
		World.Dispositions.Add(TEXT("fargoth"), 50);
		Run(World, TEXT("moddisposition 5\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("50 + 5"), World.Dispositions.FindRef(TEXT("fargoth")), 55);
	}

	// test_moddisposition_of_a_creature_does_nothing
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		const FReport Report = Run(World, TEXT("moddisposition 5\n"), FString(), nullptr, FString(TEXT("scamp")));
		TestEqual(TEXT("the creature has no disposition"), World.Dispositions.Num(), 0);
		TestEqual(TEXT("and the attempt is logged"), Log(World),
			FString(TEXT("moddisposition_not_npc ref=\"scamp\" value=5")));
		TestTrue(TEXT("the script went on"), Report.bCompleted);
	}

	// test_getdisposition_reads_it_back
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		World.NpcIds.Add(TEXT("fargoth"));
		World.Dispositions.Add(TEXT("fargoth"), 55);
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		Run(World, TEXT("set probe to GetDisposition\n"), FString(), &Locals, FString(TEXT("fargoth")), 200000,
			&Instance);
		TestEqual(TEXT("the base disposition"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(55));
	}

	// test_goodbye_is_recorded
	{
		FFakeWorld World;
		Run(World, TEXT("Goodbye\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestTrue(TEXT("the dialogue ends"), World.bGoodbye);
		TestEqual(TEXT("and is logged"), Log(World), FString(TEXT("goodbye ref=\"fargoth\"")));
	}

	/* Step 24 portion 4, decision 6: the six instructions the reference adds. Each case is the pytest case of
	   the same name in tests/test_mwinterp.py, and the logged text is the text of mwinterp.py. */

	// test_setdisposition_sets_the_base_disposition_and_does_not_clamp
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		World.NpcIds.Add(TEXT("fargoth"));
		World.Dispositions.Add(TEXT("fargoth"), 50);
		Run(World, TEXT("SetDisposition 120\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("120, not clamped to 100"), World.Dispositions.FindRef(TEXT("fargoth")), 120);
		TestEqual(TEXT("and logged"), Log(World),
			FString(TEXT("setdisposition ref=\"fargoth\" disposition=120")));
	}

	// test_setdisposition_of_a_creature_does_nothing
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		const FReport Report = Run(World, TEXT("SetDisposition 30\n"), FString(), nullptr,
			FString(TEXT("scamp")));
		TestEqual(TEXT("the creature has no disposition"), World.Dispositions.Num(), 0);
		TestEqual(TEXT("and the attempt is logged"), Log(World),
			FString(TEXT("setdisposition_not_npc ref=\"scamp\" value=30")));
		TestTrue(TEXT("the script went on"), Report.bCompleted);
	}

	// test_modreputation_moves_the_reputation_of_the_implicit_reference
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		World.NpcIds.Add(TEXT("fargoth"));
		Run(World, TEXT("ModReputation 5\nModReputation -2\n"), FString(), nullptr,
			FString(TEXT("fargoth")));
		TestEqual(TEXT("5 - 2"), World.Reputations.FindRef(TEXT("fargoth")), 3);
		TestEqual(TEXT("the second entry"), Log(World),
			FString(TEXT("modreputation ref=\"fargoth\" value=5 reputation=5\n"
				"modreputation ref=\"fargoth\" value=-2 reputation=3")));
	}

	// test_modreputation_of_an_explicit_reference_reaches_the_player
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		World.NpcIds.Add(TEXT("fargoth"));
		World.NpcIds.Add(TEXT("player"));
		Run(World, TEXT("player->ModReputation 3\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the player's reputation"), World.Reputations.FindRef(TEXT("player")), 3);
		TestEqual(TEXT("and the speaker's is untouched"), World.Reputations.Num(), 1);
	}

	// test_modreputation_of_a_creature_is_recorded_and_skipped
	{
		FFakeWorld World;
		World.bNpcIdsKnown = true;
		Run(World, TEXT("ModReputation 5\n"), FString(), nullptr, FString(TEXT("scamp")));
		TestEqual(TEXT("no reputation"), World.Reputations.Num(), 0);
		TestEqual(TEXT("and the attempt logged"), Log(World),
			FString(TEXT("modreputation_not_npc ref=\"scamp\" value=5")));
	}

	// test_pcjoinfaction_takes_the_faction_of_the_actor_when_the_argument_is_left_out
	{
		FFakeWorld World;
		World.NpcFactions.Add(TEXT("fargoth"), TEXT("Thieves Guild"));
		Run(World, TEXT("PCJoinFaction\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("rank 0 in the faction of the actor"), World.FactionRanks.FindRef(TEXT("thieves guild")), 0);
		TestEqual(TEXT("lower-cased, as lowerCaseInPlace does"), Log(World),
			FString(TEXT("pcjoinfaction faction=\"thieves guild\" rank=0")));
	}

	// test_pcjoinfaction_of_a_named_faction_joins_it_and_changes_a_member_not
	{
		FFakeWorld World;
		World.FactionRanks.Add(TEXT("thieves guild"), 3);
		Run(World, TEXT("PCJoinFaction \"Thieves Guild\"\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("joinFaction leaves a member alone"), World.FactionRanks.FindRef(TEXT("thieves guild")), 3);
	}

	// test_pcraiserank_joins_a_faction_the_player_is_not_in
	{
		FFakeWorld World;
		Run(World, TEXT("PCRaiseRank \"Thieves Guild\"\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("the player joined at rank 0"), World.FactionRanks.FindRef(TEXT("thieves guild")), 0);
		TestEqual(TEXT("and the log says it joined"), Log(World),
			FString(TEXT("pcraiserank faction=\"thieves guild\" rank=0 joined=1")));
	}

	// test_pcraiserank_steps_one_rank_up_and_stops_at_the_last
	{
		FFakeWorld World;
		World.FactionRanks.Add(TEXT("thieves guild"), 2);
		Run(World, TEXT("PCRaiseRank \"Thieves Guild\"\nPCRaiseRank \"Thieves Guild\"\n"), FString(), nullptr,
			FString(TEXT("fargoth")));
		TestEqual(TEXT("two ranks up"), World.FactionRanks.FindRef(TEXT("thieves guild")), 4);
		World.FactionRanks.Add(TEXT("thieves guild"), 9);
		Run(World, TEXT("PCRaiseRank \"Thieves Guild\"\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestEqual(TEXT("and no past the last rank"), World.FactionRanks.FindRef(TEXT("thieves guild")), 9);
	}

	// test_a_faction_instruction_without_any_faction_is_recorded
	{
		FFakeWorld World;
		const FReport Report = Run(World, TEXT("PCJoinFaction\nPCRaiseRank\nModPCFacRep 5\n"), FString(),
			nullptr, FString(TEXT("scamp")));
		TestEqual(TEXT("three times no faction was known"), Log(World),
			FString(TEXT("pcjoinfaction_no_faction ref=\"scamp\"\n")
				TEXT("pcraiserank_no_faction ref=\"scamp\"\n")
				TEXT("modpcfacrep_no_faction ref=\"scamp\"")));
		TestTrue(TEXT("the script went on"), Report.bCompleted);
	}

	// test_modpcfacrep_moves_the_faction_reputation_of_the_player
	{
		FFakeWorld World;
		World.NpcFactions.Add(TEXT("fargoth"), TEXT("Thieves Guild"));
		World.FactionReputations.Add(TEXT("thieves guild"), 5);
		Run(World, TEXT("ModPCFacRep 20\nModPCFacRep -30 \"Thieves Guild\"\n"), FString(), nullptr,
			FString(TEXT("fargoth")));
		TestEqual(TEXT("5 + 20 - 30"), World.FactionReputations.FindRef(TEXT("thieves guild")), -5);
		TestEqual(TEXT("the second entry"), Log(World),
			FString(TEXT("modpcfacrep faction=\"thieves guild\" value=20 reputation=25\n"
				"modpcfacrep faction=\"thieves guild\" value=-30 reputation=-5")));
	}

	// test_disable_and_enable_move_the_flag_of_a_reference
	{
		FFakeWorld World;
		Run(World, TEXT("Disable \"fargoth\"\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestTrue(TEXT("the reference is disabled"), World.Disabled.Contains(TEXT("fargoth")));
		Run(World, TEXT("Enable\n"), FString(), nullptr, FString(TEXT("fargoth")));
		TestFalse(TEXT("and enabled again"), World.Disabled.Contains(TEXT("fargoth")));
		TestEqual(TEXT("two entries"), Log(World),
			FString(TEXT("disable ref=\"fargoth\"\nenable ref=\"fargoth\"")));
	}

	// test_disable_of_an_already_disabled_reference_is_a_no_op
	{
		FFakeWorld World;
		World.Disabled.Add(TEXT("fargoth"));
		Run(World, TEXT("Disable \"fargoth\"\nEnable \"nobody\"\n"), FString(), nullptr,
			FString(TEXT("fargoth")));
		TestEqual(TEXT("both are the early return of World::enable and World::disable"), Log(World),
			FString(TEXT("disable_noop ref=\"fargoth\"\nenable_noop ref=\"nobody\"")));
	}

	// test_an_explicit_reference_disables_another_reference
	{
		FFakeWorld World;
		Run(World, TEXT("fargoth->Disable\n"), FString(), nullptr, FString(TEXT("arrille")));
		TestTrue(TEXT("the named reference, not the speaker"), World.Disabled.Contains(TEXT("fargoth")));
		TestEqual(TEXT("and logged"), Log(World), FString(TEXT("disable ref=\"fargoth\"")));
	}

	// test_an_unknown_instruction_is_recorded_and_the_script_goes_on
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("StartCombat \"fargoth\"\nset probe to 1\nDisablePlayerControls\n"),
			FString(), &Locals, FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the script went on"), Instance.Get(TEXT("probe")).AsInt(), static_cast<int64>(1));
		TestEqual(TEXT("both names counted"), UnsupportedText(Report),
			FString(TEXT("disableplayercontrols:1, startcombat:1")));
	}

	// test_an_unknown_function_in_an_expression_is_recorded_and_pushes_zero
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("probe"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set probe to GetDisabled + 1\n"), FString(), &Locals,
			FString(TEXT("player")), 200000, &Instance);
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the unknown function pushed 0"), Instance.Get(TEXT("probe")).AsInt(),
			static_cast<int64>(1));
		TestEqual(TEXT("and was counted"), UnsupportedText(Report), FString(TEXT("getdisabled:1")));
	}

	// test_a_member_of_an_explicit_reference_is_recorded_as_unsupported
	{
		FFakeWorld World;
		const FReport Report = Run(World, TEXT("set fargoth.attack to 1\n"));
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the member is named"), UnsupportedText(Report),
			FString(TEXT("member fargoth.attack:1")));
	}

	// test_a_result_script_gets_the_locals_of_the_speaker_script
	{
		FFakeWorld World;
		const TMap<FString, TCHAR> Locals = { { TEXT("state"), TEXT('s') } };
		FScriptInstance Instance;
		const FReport Report = Run(World, TEXT("set state to -1\n"), FString(), &Locals,
			FString(TEXT("fargoth")), 200000, &Instance);
		TestTrue(TEXT("completed"), Report.bCompleted);
		TestEqual(TEXT("the local of the actor's script"), Instance.Get(TEXT("state")).AsInt(),
			static_cast<int64>(-1));
		TestFalse(TEXT("and not an unknown variable"), Log(World).Contains(TEXT("unknown_variable")));
	}

	return true;
}

// --------------------------------------------------------------------------- the ring quest of Fargoth

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptRingTest, "MorrowindUE.World.MwScriptRunner.RingQuest", MW_TEST_FLAGS)

bool FMwScriptRingTest::RunTest(const FString&)
{
	using namespace MwScriptRunnerTest;

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	MwDialogue::FStore Store;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads"), MwDialogue::AddEsm(Store, EsmPath, Error)))
	{
		return false;
	}

	/* The three INFOs of the scene, the same ones tests/test_mwinterp.py picks with the filter of dialogue.py:
	   the greeting of Fargoth, the `ring` topic whose result writes the journal and asks a question, and the
	   answer that takes the ring. An INFO id is the INAM as the file wrote it, a decimal string. */
	auto FindInfo = [&Store](const FString& Id) -> const MwDialogue::FInfo*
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
	};
	const MwDialogue::FInfo* Greeting = FindInfo(TEXT("31191105114705102"));
	const MwDialogue::FInfo* AskRing = FindInfo(TEXT("2507536232473510507"));
	const MwDialogue::FInfo* GiveRing = FindInfo(TEXT("3245423813243151497"));
	if (!TestTrue(TEXT("the three INFOs are in the file"),
		Greeting != nullptr && AskRing != nullptr && GiveRing != nullptr))
	{
		return false;
	}

	// The locals of the script of Fargoth: LocalState, the script that holds `state`.
	const TMap<FString, TCHAR>* Locals = Store.ScriptLocalsFor(TEXT("LocalState"));
	if (!TestTrue(TEXT("LocalState declares its locals"), Locals != nullptr && Locals->Contains(TEXT("state"))))
	{
		return false;
	}

	/* The world of the Python fixture: the journal knows the indexes 10 and 100 of MS_FargothRing, Fargoth and
	   Arille stand at their base disposition of 50, and the three ids are the only NPCs. */
	FFakeWorld World;
	World.JournalData.Add(TEXT("ms_fargothring"), TSet<int32>{ 10, 100 });
	World.Dispositions.Add(TEXT("fargoth"), 50);
	World.Dispositions.Add(TEXT("arrille"), 50);
	World.bNpcIdsKnown = true;
	World.NpcIds.Add(TEXT("fargoth"));
	World.NpcIds.Add(TEXT("arrille"));
	World.NpcIds.Add(TEXT("player"));
	World.Inventories.Add(TEXT("player"), TArray<TPair<FString, int64>>{ TPair<FString, int64>(TEXT("ring_keley"), 1) });

	// The player greets him, asks about the ring, and picks "Yes, I found it! Here take it."
	FScriptInstance Instance;
	const FReport First = Run(World, AskRing->ResultScript, AskRing->Id, Locals, FString(TEXT("fargoth")),
		200000, &Instance);
	TestTrue(TEXT("the first reply completed"), First.bCompleted);
	TestEqual(TEXT("with nothing unsupported"), UnsupportedText(First), FString());
	TestEqual(TEXT("the journal is at 10"), World.JournalIndex(TEXT("MS_FargothRing")), 10);
	TestEqual(TEXT("and the box asked two questions"), World.Choices.Num(), 2);

	const FReport Second = Run(World, GiveRing->ResultScript, GiveRing->Id, Locals, FString(TEXT("fargoth")),
		200000, &Instance);
	TestTrue(TEXT("the second reply completed"), Second.bCompleted);
	TestEqual(TEXT("with nothing unsupported"), UnsupportedText(Second), FString());

	// The journal, the ring, the disposition and the local of Fargoth's own script.
	TestEqual(TEXT("the journal is at 100"), World.JournalIndex(TEXT("MS_FargothRing")), 100);
	TestEqual(TEXT("the ring is on Fargoth"), World.ItemCount(TEXT("fargoth"), TEXT("ring_keley")),
		static_cast<int64>(1));
	TestEqual(TEXT("and out of the player's pack"), World.ItemCount(TEXT("player"), TEXT("ring_keley")),
		static_cast<int64>(0));
	TestEqual(TEXT("Fargoth is at 100"), World.Dispositions.FindRef(TEXT("fargoth")), 100);
	TestEqual(TEXT("Arille at 90"), World.Dispositions.FindRef(TEXT("arrille")), 90);
	TestEqual(TEXT("and the local state is -1"), Instance.Get(TEXT("state")).AsInt(), static_cast<int64>(-1));

	// The action log the reference writes for the same two replies (mwinterp.action_text).
	const FString Want = TEXT(
		"journal_entry topic=\"MS_FargothRing\" index=10 actor=\"fargoth\"\n"
		"choice text=\"Uhhh. No, sorry. No ring.\" choice=1\n"
		"choice text=\"Yes, I found it! Here take it.\" choice=2\n"
		"journal_entry topic=\"MS_FargothRing\" index=100 actor=\"fargoth\"\n"
		"additem ref=\"fargoth\" item=\"ring_keley\" count=1\n"
		"removeitem ref=\"player\" item=\"ring_keley\" count=1 removed=1\n"
		"set_local script=\"3245423813243151497\" name=\"state\" value=-1\n"
		"moddisposition ref=\"fargoth\" value=50 disposition=100\n"
		"moddisposition ref=\"arrille\" value=40 disposition=90");
	TestEqual(TEXT("the action log of the ring quest"), Log(World), Want);
	return true;
}

// --------------------------------------------------------------------------- every result script of the ESM

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptActionsTest, "MorrowindUE.World.MwScriptRunner.ResultScripts",
	MW_TEST_FLAGS)

bool FMwScriptActionsTest::RunTest(const FString&)
{
	using namespace MwScriptRunnerTest;

	/* The report the Python reference writes: the ue check of scripts/checks.py runs
	   `mwinterp.py --actions-report` before the editor, and tests/test_mwinterp.py writes the same file. A
	   worktree that never ran either is missing it, exactly as for mwscript_parse.json. */
	const FString ReportPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		FPaths::ProjectDir(), TEXT(".."), TEXT("runtime"), TEXT("cache"), TEXT("reports"),
		TEXT("mwinterp_actions.json")));
	if (!FPaths::FileExists(ReportPath))
	{
		AddWarning(TEXT("no runtime/cache/reports/mwinterp_actions.json: the whole-ESM runner check is skipped. "
			"Write it with python tools/tes3tool/mwinterp.py --actions-report <Morrowind.esm>"));
		return true;
	}
	const FString EsmPath = MorrowindEsmPath();
	if (EsmPath.IsEmpty())
	{
		AddWarning(TEXT("no Morrowind.esm: the result scripts are not run"));
		return true;
	}

	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (!TestTrue(TEXT("the report reads"),
		FFileHelper::LoadFileToString(Text, *ReportPath)
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid()))
	{
		return false;
	}

	// The seed of the world the survey runs every script on.
	TMap<FString, FGlobal> SeedGlobals;
	const TSharedPtr<FJsonObject>* GlobJson = nullptr;
	if (Json->TryGetObjectField(TEXT("globals"), GlobJson) && GlobJson != nullptr)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*GlobJson)->Values)
		{
			FGlobal Glob;
			Glob.Type = Pair.Value->AsObject()->GetStringField(TEXT("type"))[0];
			Glob.Value = Pair.Value->AsObject()->GetNumberField(TEXT("value"));
			SeedGlobals.Add(Pair.Key, Glob);
		}
	}
	TMap<FString, TSet<int32>> SeedJournal;
	const TSharedPtr<FJsonObject>* JournalJson = nullptr;
	if (Json->TryGetObjectField(TEXT("journal_data"), JournalJson) && JournalJson != nullptr)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*JournalJson)->Values)
		{
			TSet<int32> Indexes;
			for (const TSharedPtr<FJsonValue>& Value : Pair.Value->AsArray())
			{
				Indexes.Add(static_cast<int32>(Value->AsNumber()));
			}
			SeedJournal.Add(Pair.Key, Indexes);
		}
	}

	/* One row of the report: what the reference recorded for one INFO. The INAM index of an INFO is not unique
	   in the file, so the rows are grouped by topic and index and matched as a set, as in
	   Tests/MwScriptTest.cpp. */
	struct FRow
	{
		FString Key;
		FString Speaker;
		TArray<FString> Locals;
		bool bParsed = false;
		bool bCompleted = false;
		TMap<FString, int32> Unsupported;
		TArray<FString> Errors;
		FString Hash;
		FString Actions;
		bool bUsed = false;
	};
	TMap<FString, TArray<FRow>> Expected;
	int32 ReportRows = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("rows")))
	{
		const TSharedPtr<FJsonObject> RowJson = Value->AsObject();
		FRow Row;
		Row.Key = RowJson->GetStringField(TEXT("key"));
		Row.Speaker = RowJson->GetStringField(TEXT("speaker"));
		Row.bParsed = RowJson->GetBoolField(TEXT("parsed"));
		Row.bCompleted = RowJson->GetBoolField(TEXT("completed"));
		Row.Hash = RowJson->GetStringField(TEXT("hash"));
		Row.Actions = RowJson->GetStringField(TEXT("actions"));
		const TSharedPtr<FJsonObject>* UnsupportedJson = nullptr;
		if (RowJson->TryGetObjectField(TEXT("unsupported"), UnsupportedJson) && UnsupportedJson != nullptr)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*UnsupportedJson)->Values)
			{
				Row.Unsupported.Add(Pair.Key, static_cast<int32>(Pair.Value->AsNumber()));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Errors = nullptr;
		if (RowJson->TryGetArrayField(TEXT("errors"), Errors) && Errors != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& One : *Errors)
			{
				Row.Errors.Add(One->AsString());
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Locals = nullptr;
		if (RowJson->TryGetArrayField(TEXT("locals"), Locals) && Locals != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& One : *Locals)
			{
				Row.Locals.Add(One->AsString());
			}
		}
		Expected.FindOrAdd(GroupKey(Row.Key)).Add(Row);
		++ReportRows;
	}

	MwDialogue::FStore Store;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads"), MwDialogue::AddEsm(Store, EsmPath, Error)))
	{
		return false;
	}

	/* Every INFO of the file with a result script, run the way mwinterp.survey runs it: parsed with no "End"
	   and an empty Context, the topic as the name of the instance, the speaker as the implicit reference and
	   the locals of the script of that actor. The world is seeded from the report, since it is the world the
	   survey used; the actor -> script map of the store comes with portion 3. */
	int32 Scripts = 0;
	int32 Parsed = 0;
	int32 Clean = 0;
	int32 WithUnsupported = 0;
	int32 RuntimeErrors = 0;
	int32 UnsupportedUses = 0;
	TSet<FString> UnsupportedNames;
	TArray<FString> Mismatches;
	for (const FString& Key : Store.Order)
	{
		const MwDialogue::FDialogue* Topic = Store.Topics.Find(Key);
		if (Topic == nullptr)
		{
			continue;
		}
		for (const MwDialogue::FInfo& Info : Topic->Infos)
		{
			if (Info.ResultScript.IsEmpty())
			{
				continue;
			}
			++Scripts;
			const FString Group = Key + TEXT("|") + SurveyInfoId(Info.Id);
			TArray<FRow>* Rows = Expected.Find(Group);
			if (Rows == nullptr)
			{
				Mismatches.Add(FString::Printf(TEXT("INFO %s: not in the report"), *Group));
				continue;
			}
			// The repeats of one key are matched as a set: try each row that is still free.
			bool bMatched = false;
			FString FirstDiff;
			for (FRow& Row : *Rows)
			{
				if (Row.bUsed)
				{
					continue;
				}
				FFakeWorld World;
				World.Globals = SeedGlobals;
				World.JournalData = SeedJournal;
				TMap<FString, TCHAR> Locals;
				for (const FString& Name : Row.Locals)
				{
					// mwinterp.ScriptInstance takes a list of names as short locals.
					Locals.Add(Name, TEXT('s'));
				}
				MwScript::FParseResult ParsedResult;
				const FReport Report = RunSource(World, Info.ResultScript, Topic->Id,
					Locals.IsEmpty() ? static_cast<const TMap<FString, TCHAR>*>(nullptr) : &Locals,
					Row.Speaker.IsEmpty() ? FString(TEXT("player")) : Row.Speaker, 200000, &ParsedResult);
				const bool bGotParsed = ParsedResult.Ok();
				const FString GotHash = World.ActionHash();
				const FString GotUnsupported = UnsupportedText(Report);
				FString WantUnsupported;
				{
					TArray<FString> Parts;
					for (const TPair<FString, int32>& Pair : Row.Unsupported)
					{
						Parts.Add(FString::Printf(TEXT("%s:%d"), *Pair.Key, Pair.Value));
					}
					Parts.Sort();
					WantUnsupported = FString::Join(Parts, TEXT(", "));
				}
				const bool bSame = bGotParsed == Row.bParsed && Report.bCompleted == Row.bCompleted
					&& GotHash == Row.Hash && GotUnsupported == WantUnsupported
					&& ErrorsText(Report) == FString::Join(Row.Errors, TEXT(","));
				if (bSame)
				{
					Row.bUsed = true;
					bMatched = true;
					if (bGotParsed)
					{
						++Parsed;
						for (const TPair<FString, int32>& Pair : Report.Unsupported)
						{
							UnsupportedNames.Add(Pair.Key);
							UnsupportedUses += Pair.Value;
						}
						if (!Report.Errors.IsEmpty())
						{
							++RuntimeErrors;
						}
						else if (!Report.Unsupported.IsEmpty())
						{
							++WithUnsupported;
						}
						else
						{
							++Clean;
						}
					}
					break;
				}
				if (FirstDiff.IsEmpty())
				{
					FirstDiff = FString::Printf(TEXT("INFO %s\nC++:\n%s\nreference:\n%s\nC++ hash %s, report hash %s"),
						*Group, *World.ActionText(), *Row.Actions, *GotHash, *Row.Hash);
				}
			}
			if (!bMatched)
			{
				Mismatches.Add(FirstDiff.IsEmpty()
					? FString::Printf(TEXT("INFO %s: every row of the group was used by another INFO"), *Group)
					: FirstDiff);
			}
		}
	}

	// Every row of the report must have been run.
	int32 Unused = 0;
	for (TPair<FString, TArray<FRow>>& Pair : Expected)
	{
		for (const FRow& Row : Pair.Value)
		{
			if (!Row.bUsed)
			{
				++Unused;
			}
		}
	}

	/* The totals the survey counts. They are read from the report, not hard-coded: the numbers of
	   runtime/cache/reports/mwinterp_survey.txt have to come out of the C++ run as well. */
	const TSharedPtr<FJsonObject>* TotalsJson = nullptr;
	int32 WantParsed = 0, WantClean = 0, WantUnsupportedScripts = 0, WantErrors = 0, WantUses = 0;
	if (Json->TryGetObjectField(TEXT("totals"), TotalsJson) && TotalsJson != nullptr)
	{
		WantParsed = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("parsed")));
		WantClean = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("clean")));
		WantUnsupportedScripts = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("with_unsupported")));
		WantErrors = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("runtime_errors")));
		WantUses = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("unsupported_total")));
	}
	const int32 WantDistinct = static_cast<int32>(Json->GetNumberField(TEXT("unsupported_distinct")));

	TestEqual(TEXT("every result script of the file is in the store"), Scripts, ReportRows);
	TestEqual(TEXT("and the same number parsed"), Parsed, WantParsed);
	TestEqual(TEXT("complete with only supported instructions"), Clean, WantClean);
	TestEqual(TEXT("needing at least one unsupported instruction"), WithUnsupported, WantUnsupportedScripts);
	TestEqual(TEXT("stopping with a runtime error"), RuntimeErrors, WantErrors);
	TestEqual(TEXT("unsupported instruction uses"), UnsupportedUses, WantUses);
	TestEqual(TEXT("distinct unsupported names"), UnsupportedNames.Num(), WantDistinct);
	TestEqual(TEXT("and every row of the report was run"), Unused, 0);

	if (Mismatches.Num() > 0)
	{
		UE_LOG(LogTemp, Error, TEXT("MwScriptRunner: %d of %d result scripts differ from the Python reference"),
			Mismatches.Num(), Scripts);
		for (int32 i = 0; i < FMath::Min(Mismatches.Num(), 10); ++i)
		{
			// The first ten with both action texts.
			AddError(FString::Printf(TEXT("MwScriptRunner: %s"), *Mismatches[i]));
		}
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("MwScriptRunner: %d result scripts, %d parsed, %d clean, %d with unsupported, "
		"%d errors, %d unsupported uses, %d distinct names - as the Python reference"),
		Scripts, Parsed, Clean, WithUnsupported, RuntimeErrors, UnsupportedUses, UnsupportedNames.Num());
	return true;
}
