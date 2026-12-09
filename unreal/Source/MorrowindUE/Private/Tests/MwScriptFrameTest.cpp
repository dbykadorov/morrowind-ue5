// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwEsmReader.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwScriptFakeWorld.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptFrame.h"
#include "World/MwScriptRunner.h"

/* The frame model of step 25: World/MwScriptFrame.cpp against the reference tools/tes3tool/mwinterp.py.

   The first two tests are the comparison of decision 6: every SCPT of Morrowind.esm, and the 25 scripts of the
   Seyda Neen cells, run for three frames on the same neutral world the survey uses (CharGenState -1, the GLOB
   and the journal data of the report, one reference `dummy` carrying the script, the player at its origin), and
   compared row by row with runtime/cache/reports/mwinterp_object_survey.json and ..._seyda_neen.json, which
   `mwinterp.py --object-survey` writes - the ue step of scripts/checks.py runs it before the editor, as it runs
   the other two reports. The totals are read from the JSON, not hard-coded.

   The third test is the six scenarios of tests/test_mwinterp_frames.py that use the real SCPT text of the town -
   CharGenDisable, Main, treestumpScript, Bed_Standard, SignRotate, Sound_Boat_Creak - with the same logs. */

namespace MwScriptFrameTest
{
	using namespace MwScript;
	using namespace MwScriptRunner;
	using namespace MwScriptFrame;
	using namespace MwScriptFake;

	// The seconds of one frame of the survey.
	const double Dt = 1.0 / 60.0;

	/* One row of the survey: what the reference recorded for one SCPT. */
	struct FRow
	{
		FString Key;
		TArray<FString> Locals;
		bool bParsed = false;
		bool bCompleted = false;
		TMap<FString, int32> Unsupported;
		TArray<FString> Errors;
		FString Hash;
		FString Actions;
		bool bUsed = false;
	};

	/* The reports folder: <repo>/runtime/cache/reports, and the cache_dir of config/paths.json for a worktree
	   that has no runtime folder of its own (the same fallback scripts/checks.py uses for the ESM). */
	static FString SurveyReportPath(const FString& Name)
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("cache"), TEXT("reports"), Name);
		if (FPaths::FileExists(Direct))
		{
			return FPaths::ConvertRelativePathToFull(Direct);
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("cache_dir")), TEXT("reports"), Name);
			if (FPaths::FileExists(Other))
			{
				return FPaths::ConvertRelativePathToFull(Other);
			}
		}
		return FString();
	}

	// One SCPT of the file: its id and its source (loadscpt.cpp: SCHD names it, SCTX holds it).
	struct FScpt
	{
		FString Id;
		FString Text;
	};

	static bool ReadScpts(const FString& EsmPath, TArray<FScpt>& OutScripts, FString& Error)
	{
		return MwForEachEsmRecord(EsmPath, [&](const FMwEsmRecord& Rec) -> bool
		{
			if (Rec.Type != TEXT("SCPT"))
			{
				return true;
			}
			FScpt Script;
			for (const FMwEsmSub& Sub : MwEsmSubrecords(Rec.Data))
			{
				if (Sub.Type == TEXT("SCHD") && Script.Id.IsEmpty())
				{
					Script.Id = MwEsmString(Rec.Data, Sub);
				}
				else if (Sub.Type == TEXT("SCTX"))
				{
					Script.Text = MwEsmString(Rec.Data, Sub);
				}
			}
			if (!Script.Id.IsEmpty())
			{
				OutScripts.Add(Script);
			}
			return true;
		}, Error);
	}

	/* The world one SCPT is surveyed on: mwinterp.neutral_object_world. Only the script itself is a script of
	   the world, so `StartScript` of another name is a log line and nothing else. */
	static void SeedSurveyWorld(FFakeWorld& World, const TMap<FString, FGlobal>& Globals,
		const TMap<FString, TSet<int32>>& JournalData, const FScpt& Script, const TArray<FString>& Locals)
	{
		World.bFrameModel = true;
		World.Globals = Globals;
		if (FGlobal* Glob = World.Globals.Find(TEXT("chargenstate")))
		{
			// The value OpenMW gives a new game that skips character generation (mwworld_worldimp.cpp:230-236).
			Glob->Value = -1.0;
		}
		World.JournalData = JournalData;
		TMap<FString, TCHAR> LocalTypes;
		for (const FString& Name : Locals)
		{
			// mwinterp.ScriptInstance takes a list of names as short locals.
			LocalTypes.Add(Name, TEXT('s'));
		}
		World.AddScript(Script.Id, Script.Text, LocalTypes);
		World.PlayerPos = FVector::ZeroVector;
		World.PlayerCell = TEXT("survey");
		World.AddRef(TEXT("dummy"), Script.Id, TEXT("survey"));
	}

	// What the three frames of one row did, in the shape the row of the report has.
	struct FRunTotals
	{
		bool bRan = false;
		bool bParsed = false;
		bool bCompleted = false;
		int32 Steps = 0;
		TMap<FString, int32> Unsupported;
		TArray<FString> Errors;
	};

	static FRunTotals RunSurveyFrames(FFakeWorld& World, int32 Frames)
	{
		FRunTotals Totals;
		TArray<FScriptRun> Runs;
		for (int32 i = 0; i < Frames; ++i)
		{
			const MwScriptFrame::FFrameReport Report = World.FrameRun(Dt);
			Runs.Append(Report.Global);
			Runs.Append(Report.Local);
		}
		Totals.bRan = Runs.Num() > 0;
		Totals.bParsed = Totals.bRan;
		Totals.bCompleted = Totals.bRan;
		for (const FScriptRun& Run : Runs)
		{
			Totals.bParsed &= Run.bParsed;
			Totals.bCompleted &= Run.bCompleted;
			Totals.Steps += Run.Steps;
			for (const TPair<FString, int32>& Pair : Run.Unsupported)
			{
				Totals.Unsupported.FindOrAdd(Pair.Key) += Pair.Value;
			}
			Totals.Errors.Append(Run.Errors);
		}
		Totals.Errors.Sort();
		return Totals;
	}

	/* The distinct names of the whole survey. Every container of UE - TSet, TMap and even TArray::AddUnique -
	   compares an FString without regard to case, and the reference keeps the member names as the scripts spell
	   them: "member Aryni Orethi.agreedWife" and "member aryni orethi.agreedWife" are two names there. So the
	   array is filled by hand, with a comparison that is not. */
	static void AddName(TArray<FString>& Names, const FString& Name)
	{
		for (const FString& Other : Names)
		{
			if (Name.Equals(Other, ESearchCase::CaseSensitive))
			{
				return;
			}
		}
		Names.Add(Name);
	}

	static bool HasName(const TArray<FString>& Names, const FString& Name)
	{
		for (const FString& Other : Names)
		{
			if (Name.Equals(Other, ESearchCase::CaseSensitive))
			{
				return true;
			}
		}
		return false;
	}

	// The unsupported names of a run as one text, sorted by name: "a:1, b:2".
	static FString UnsupportedText(const TMap<FString, int32>& Counts)
	{
		TArray<FString> Parts;
		for (const TPair<FString, int32>& Pair : Counts)
		{
			Parts.Add(FString::Printf(TEXT("%s:%d"), *Pair.Key, Pair.Value));
		}
		Parts.Sort();
		return FString::Join(Parts, TEXT(", "));
	}

	/* One whole survey: read the report, run every SCPT the file has on the same world, compare. The caller
		only names the JSON, so the ESM survey and the town survey share the comparison. */
	static bool RunSurveyComparison(class FAutomationTestBase& Test, const FString& ReportName,
		const FString& EsmPath)
	{
		const FString ReportPath = SurveyReportPath(ReportName);
		if (ReportPath.IsEmpty())
		{
			Test.AddWarning(FString::Printf(TEXT("no runtime/cache/reports/%s: the frame comparison is skipped. "
				"Write it with python tools/tes3tool/mwinterp.py --object-survey <Morrowind.esm>"), *ReportName));
			return true;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!Test.TestTrue(TEXT("the survey report reads"),
			FFileHelper::LoadFileToString(Text, *ReportPath)
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid()))
		{
			return false;
		}

		// The seed of the world the survey ran every script on.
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

		TMap<FString, FRow> Expected;
		TArray<FString> WantNames;
		for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("rows")))
		{
			const TSharedPtr<FJsonObject> RowJson = Value->AsObject();
			FRow Row;
			Row.Key = RowJson->GetStringField(TEXT("key"));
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
					WantNames.Add(Pair.Key);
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
			Expected.Add(Row.Key, Row);
		}
		const int32 Frames = static_cast<int32>(Json->GetNumberField(TEXT("frames")));

		TArray<FScpt> Scripts;
		FString Error;
		if (!Test.TestTrue(TEXT("the SCPT records of the file read"), ReadScpts(EsmPath, Scripts, Error)))
		{
			return false;
		}

		int32 Ran = 0;
		int32 Parsed = 0;
		int32 Clean = 0;
		int32 WithUnsupported = 0;
		int32 RuntimeErrors = 0;
		int32 UnsupportedUses = 0;
		/* The distinct names of the whole survey. TSet and TMap hash FString without regard to case, and the
		   reference keeps the member names as the scripts spell them - one of them appears with two casings -
		   so this is an array, whose comparison is case-sensitive. */
		TArray<FString> UnsupportedNames;
		TArray<FString> Mismatches;
		for (const FScpt& Script : Scripts)
		{
			const FString Key = Script.Id.ToLower();
			FRow* Row = Expected.Find(Key);
			if (Row == nullptr || Row->bUsed)
			{
				// The town survey holds only the 25 scripts of the cells: the rest of the file is not its business.
				continue;
			}
			FFakeWorld World;
			SeedSurveyWorld(World, SeedGlobals, SeedJournal, Script, Row->Locals);
			const FRunTotals Got = RunSurveyFrames(World, Frames);
			const FString GotHash = World.ActionHash();
			const FString GotUnsupported = UnsupportedText(Got.Unsupported);
			const FString WantUnsupported = UnsupportedText(Row->Unsupported);
			++Ran;
			if (Got.bParsed)
			{
				++Parsed;
				for (const TPair<FString, int32>& Pair : Got.Unsupported)
				{
					AddName(UnsupportedNames, Pair.Key);
					UnsupportedUses += Pair.Value;
				}
				if (!Got.Errors.IsEmpty())
				{
					++RuntimeErrors;
				}
				else if (!Got.Unsupported.IsEmpty())
				{
					++WithUnsupported;
				}
				else
				{
					++Clean;
				}
			}
			const bool bSame = Got.bParsed == Row->bParsed && Got.bCompleted == Row->bCompleted
				&& GotHash == Row->Hash && GotUnsupported == WantUnsupported
				&& FString::Join(Got.Errors, TEXT(",")) == FString::Join(Row->Errors, TEXT(","));
			if (bSame)
			{
				Row->bUsed = true;
				continue;
			}
			if (Mismatches.Num() < 10)
			{
				Mismatches.Add(FString::Printf(TEXT("SCPT %s\nC++:\n%s\nreference:\n%s\nC++ hash %s, report hash %s"),
					*Key, *World.ActionText(), *Row->Actions, *GotHash, *Row->Hash));
			}
		}

		int32 Unused = 0;
		for (const TPair<FString, FRow>& Pair : Expected)
		{
			if (!Pair.Value.bUsed)
			{
				++Unused;
			}
		}

		const TSharedPtr<FJsonObject>* TotalsJson = nullptr;
		int32 WantScripts = 0, WantParsed = 0, WantClean = 0, WantUnsupportedScripts = 0, WantErrors = 0;
		int32 WantUses = 0;
		if (Json->TryGetObjectField(TEXT("totals"), TotalsJson) && TotalsJson != nullptr)
		{
			WantScripts = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("scripts")));
			WantParsed = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("parsed")));
			WantClean = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("clean")));
			WantUnsupportedScripts = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("with_unsupported")));
			WantErrors = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("runtime_errors")));
			WantUses = static_cast<int32>((*TotalsJson)->GetNumberField(TEXT("unsupported_total")));
		}
		const int32 WantDistinct = static_cast<int32>(Json->GetNumberField(TEXT("unsupported_distinct")));

		Test.TestEqual(TEXT("every row of the report was run"), Unused, 0);
		Test.TestEqual(TEXT("the survey ran this many scripts"), Ran, WantScripts);
		Test.TestEqual(TEXT("and the same number parsed"), Parsed, WantParsed);
		Test.TestEqual(TEXT("clean with only supported names"), Clean, WantClean);
		Test.TestEqual(TEXT("needing at least one unsupported name"), WithUnsupported, WantUnsupportedScripts);
		Test.TestEqual(TEXT("stopping with a runtime error"), RuntimeErrors, WantErrors);
		Test.TestEqual(TEXT("unsupported name uses"), UnsupportedUses, WantUses);
		Test.TestEqual(TEXT("distinct unsupported names"), UnsupportedNames.Num(), WantDistinct);
		if (UnsupportedNames.Num() != WantDistinct)
		{
			// Which spellings the run did not produce: the reference keeps the member names as the scripts spell them.
			for (const FString& Name : WantNames)
			{
				if (!HasName(UnsupportedNames, Name))
				{
					Test.AddError(FString::Printf(TEXT("MwScriptFrame: the run never named %s"), *Name));
				}
			}
		}

		if (Mismatches.Num() > 0)
		{
			UE_LOG(LogTemp, Error, TEXT("MwScriptFrame: %d of %d scripts differ from the Python reference in %s"),
				Mismatches.Num(), Ran, *ReportName);
			for (const FString& Mismatch : Mismatches)
			{
				// The first ten with both action texts.
				Test.AddError(FString::Printf(TEXT("MwScriptFrame: %s"), *Mismatch));
			}
			return false;
		}
		UE_LOG(LogTemp, Display, TEXT("MwScriptFrame: %s %d of %d SCPT ran %d frames, %d clean, "
			"%d with unsupported, %d errors, %d unsupported uses, %d distinct names - as the Python reference"),
			*ReportName, Parsed, Ran, Frames, Clean, WithUnsupported, RuntimeErrors, UnsupportedUses,
			UnsupportedNames.Num());
		return true;
	}
}

// --------------------------------------------------------------------------- every SCPT of the file

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptObjectSurveyTest, "MorrowindUE.World.MwScriptFrame.ObjectSurvey",
	MW_TEST_FLAGS)

bool FMwScriptObjectSurveyTest::RunTest(const FString&)
{
	using namespace MwScriptFrameTest;
	const FString EsmPath = MorrowindEsmPath();
	if (EsmPath.IsEmpty())
	{
		AddWarning(TEXT("no Morrowind.esm: the object scripts are not run"));
		return true;
	}
	return RunSurveyComparison(*this, TEXT("mwinterp_object_survey.json"), EsmPath);
}

// --------------------------------------------------------------------------- the scripts of the town

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptSeydaNeenTest, "MorrowindUE.World.MwScriptFrame.SeydaNeen",
	MW_TEST_FLAGS)

bool FMwScriptSeydaNeenTest::RunTest(const FString&)
{
	using namespace MwScriptFrameTest;
	const FString EsmPath = MorrowindEsmPath();
	if (EsmPath.IsEmpty())
	{
		AddWarning(TEXT("no Morrowind.esm: the scripts of the Seyda Neen cells are not run"));
		return true;
	}
	return RunSurveyComparison(*this, TEXT("mwinterp_object_survey_seyda_neen.json"), EsmPath);
}

// --------------------------------------------------------------------------- the six scenarios

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptFrameScenariosTest, "MorrowindUE.World.MwScriptFrame.Scenarios",
	MW_TEST_FLAGS)

bool FMwScriptFrameScenariosTest::RunTest(const FString&)
{
	using namespace MwScriptFrameTest;

	/* The six scenarios of tests/test_mwinterp_frames.py, with the text of the SCPT records of the file. The
	   logs are the canonical action text of the reference, frame number included. */
	static const TCHAR* CharGenDisable = LR"(begin CharGenDisable

;goes on objects to disable in CharGen

if ( CharGenState >= 0 )
	return
else
	disable
endif

end)";

	static const TCHAR* SoundBoatCreak = LR"(begin Sound_Boat_Creak

if ( CellChanged == 0 )
	if ( GetSoundPlaying "Boat Creak" == 0 )
		PlayLoopSound3DVP "Boat Creak" 0.4, 1.0
	endif
endif

end)";

	static const TCHAR* BedStandard = LR"(begin Bed_Standard

;used for standard beds the player can activate and sleep in

if ( MenuMode == 0)

	if ( OnActivate == 1 )

		ShowRestMenu

	endif

endif

end)";

	static const TCHAR* TreestumpScript = LR"(Begin treestumpScript

short setonce

if ( OnActivate == 0 )
	return
endif

if ( GetJournalIndex "MS_Lookout" >= 20 )
	if ( GetJournalIndex "MS_Lookout" < 40 )
		if ( fargothwalk >= 2 )
			if ( setonce == 0 )
				Journal "MS_Lookout" 40
				set setonce to -1
			endif
		endif
	endif
endif

Activate

End treestumpScript)";

	static const TCHAR* Main = LR"(begin Main
;*****************************************************
;*
;*    this script starts when the game is run
;*
;*****************************************************

if ( MenuMode == 0 )
	Set Random100 to Random, 101
endif

;start character generation

if  ( CharGenState == 1 )				;the game sets CharGenState to 1 when NEW GAME is selected

	StartScript Startup
	StartScript VampireCheck	

	if ( ScriptRunning, CharGen == 0 )
		StartScript CharGen
	endif

endif

;*****************************************************
;*
;*    section for sleeping
;*
;*****************************************************

;if ( GetPCSleep == 1 )
	
	
;endif


;**********************************************************************
;
;				Crime Stuff
;
;**********************************************************************


end)";

	// -- CharGenDisable: decision 1, the 22 objects of the creation take themselves out of the world.
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		World.AddScript(TEXT("CharGenDisable"), CharGenDisable, TMap<FString, TCHAR>());
		World.AddRef(TEXT("dummy"), TEXT("CharGenDisable"), TEXT("town"));
		for (int32 i = 0; i < 3; ++i)
		{
			World.FrameRun(Dt);
		}
		TestEqual(TEXT("CharGenDisable at CharGenState -1: disable, then the no-ops"), Log(World),
			FString(TEXT("disable frame=0 ref=\"dummy\"\n"
				"disable_noop frame=1 ref=\"dummy\"\n"
				"disable_noop frame=2 ref=\"dummy\"")));
		TestTrue(TEXT("the reference is out of the world"), World.Refs.FindChecked(TEXT("dummy"))->bDisabled);
	}
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), 0.0 });
		World.AddScript(TEXT("CharGenDisable"), CharGenDisable, TMap<FString, TCHAR>());
		World.AddRef(TEXT("dummy"), TEXT("CharGenDisable"), TEXT("town"));
		World.FrameRun(Dt);
		World.FrameRun(Dt);
		TestEqual(TEXT("at CharGenState 0 the script returns and nothing is disabled"), Log(World), FString());
	}

	// -- Main: Random100 every frame, and nothing of the creation started at CharGenState -1.
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("random100"), FGlobal{ TEXT('s'), 0.0 });
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		World.AddScript(TEXT("Main"), Main, TMap<FString, TCHAR>());
		World.AddStartup({ TEXT("Main") });
		for (int32 i = 0; i < 3; ++i)
		{
			World.FrameRun(Dt);
		}
		// The roll is the deterministic one of World.roll, so the three numbers are the reference's.
		TestEqual(TEXT("Main sets Random100 every frame"), Log(World),
			FString(TEXT("start_script frame=-1 name=\"main\" target=\"player\" known=1\n"
				"set_global frame=0 name=\"Random100\" type=\"s\" value=70\n"
				"set_global frame=1 name=\"Random100\" type=\"s\" value=92\n"
				"set_global frame=2 name=\"Random100\" type=\"s\" value=69")));
		TestTrue(TEXT("and Main is still running"), World.ScriptRunning(TEXT("Main")));
		TestFalse(TEXT("no script of the creation was started"), World.ScriptRunning(TEXT("CharGen")));
	}

	// -- treestumpScript: the journal at index 20, and the activation the script asks for.
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		World.Globals.Add(TEXT("fargothwalk"), FGlobal{ TEXT('s'), 2.0 });
		World.Journal.Add(TEXT("ms_lookout"), 20);
		World.JournalData.Add(TEXT("ms_lookout"), TSet<int32>{ 20, 40 });
		World.AddScript(TEXT("treestumpScript"), TreestumpScript, TMap<FString, TCHAR>());
		MwScriptFrame::FFrameRef* Stump = World.AddRef(TEXT("flora_treestump_unique"),
			TEXT("treestumpScript"), TEXT("Fargoth's Cellar"));
		World.FrameRun(Dt);
		TestEqual(TEXT("the first frame: OnActivate is 0, the script returns"), Log(World), FString());
		// The script has read OnActivate once, so from here the activation goes to it.
		TestFalse(TEXT("the second activation is deferred to the script"), World.PressActivate(Stump));
		World.FrameRun(Dt);
		TestEqual(TEXT("the stump writes the journal and activates itself"), Log(World),
			FString(TEXT("activate_deferred frame=0 ref=\"flora_treestump_unique\"\n"
				"journal_entry frame=1 topic=\"MS_Lookout\" index=40 actor=\"flora_treestump_unique\"\n"
				"set_local frame=1 script=\"treestumpscript\" name=\"setonce\" value=-1\n"
				"activate_default frame=1 ref=\"flora_treestump_unique\"")));
		TestEqual(TEXT("the journal is at 40"), World.JournalIndex(TEXT("MS_Lookout")), 40);
		World.FrameRun(Dt);
		TestEqual(TEXT("and nothing is activated again"), Log(World),
			FString(TEXT("activate_deferred frame=0 ref=\"flora_treestump_unique\"\n"
				"journal_entry frame=1 topic=\"MS_Lookout\" index=40 actor=\"flora_treestump_unique\"\n"
				"set_local frame=1 script=\"treestumpscript\" name=\"setonce\" value=-1\n"
				"activate_default frame=1 ref=\"flora_treestump_unique\"")));
	}

	// -- Bed_Standard: its rest menu is a system the model does not have.
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		World.AddScript(TEXT("Bed_Standard"), BedStandard, TMap<FString, TCHAR>());
		MwScriptFrame::FFrameRef* Bed = World.AddRef(TEXT("bed_standard_01"), TEXT("Bed_Standard"),
			TEXT("Seyda Neen, Fargoth's Cellar"));
		World.FrameRun(Dt);
		TestEqual(TEXT("nothing is activated: the bed waits"), Log(World), FString());
		World.PressActivate(Bed);
		World.FrameRun(Dt);
		TestTrue(TEXT("the bed hands the menu path to the missing rest menu"),
			Log(World).Contains(TEXT("activate_deferred frame=0 ref=\"bed_standard_01\"")));
		TestTrue(TEXT("and the rest menu is the system the model does not have"),
			Log(World).Contains(TEXT("unsupported frame=1 name=\"showrestmenu\"")));
	}

	// -- SignRotate: the swing, and the axis of the 'c' argument.
	{
		static const TCHAR* SignRotate = LR"(begin SignRotate

float 	  timer
float    swingTime
float    swingSpeed
float	startAngle

DontSaveObject

set startAngle to GetStartingAngle, y

if ( MenuMode == 1 )
	return
endif

if ( GetDistance, Player > 2000 )
	return
endif

	set swingTime to 1
	;set swingSpeed to 30

	set timer to ( timer + GetSecondsPassed )

	;rotate forward 
	if ( timer < swingTime )

		Rotate	y, 2

	;rotate backward 
	elseif ( timer < (swingTime * 3)  )

                 Rotate	y, -2
                
	;forward again 
	elseif ( timer < (swingTime * 4 ) )
                     Rotate	y, 2

	;reset timer back to zero
	else
           set timer to 0
           SetAngle, y, GetStartingAngle, y
	endif

end SignRotate)";
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		const TMap<FString, TCHAR> Locals = { { TEXT("timer"), TEXT('f') }, { TEXT("swingtime"), TEXT('f') },
			{ TEXT("swingspeed"), TEXT('f') }, { TEXT("startangle"), TEXT('f') } };
		World.AddScript(TEXT("SignRotate"), SignRotate, Locals);
		MwScriptFrame::FFrameRef* Sign = World.AddRef(TEXT("sign_01"), TEXT("SignRotate"),
			TEXT("Seyda Neen"));
		for (int32 i = 0; i < 50; ++i)
		{
			World.FrameRun(Dt);
		}
		// `Rotate, y, 2` is the axis "y" of the 'c' argument: the second angle of ESM::Position::rot.
		TestEqual(TEXT("the yaw swung 50 times 2 degrees"), Sign->Rot.Y, 100.0, 0.0001);
		TestEqual(TEXT("and the pitch did not move"), Sign->Rot.X, 0.0, 0.0001);
		// far away: the script returns before the timer moves
		World.PlayerPos = FVector(0.0, 0.0, 5000.0);
		const double Timer = Sign->Instance.Get(TEXT("timer")).AsFloat();
		World.FrameRun(Dt);
		TestEqual(TEXT("the timer stands while the player is far"),
			Sign->Instance.Get(TEXT("timer")).AsFloat(), Timer, 0.0001);
	}

	// -- Sound_Boat_Creak: the loop sound after a cell change, with the volume and the pitch of the 'cff'.
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("chargenstate"), FGlobal{ TEXT('f'), -1.0 });
		World.AddScript(TEXT("Sound_Boat_Creak"), SoundBoatCreak, TMap<FString, TCHAR>());
		World.AddRef(TEXT("boat_01"), TEXT("Sound_Boat_Creak"), TEXT("Seyda Neen, Balmora Longwood"));
		World.FrameRun(Dt, false, true);
		TestEqual(TEXT("the frame of the cell change plays nothing"), Log(World), FString());
		World.FrameRun(Dt);
		TestEqual(TEXT("the next frame starts the loop, at 0.4 and 1.0"), Log(World),
			FString(TEXT("sound_play frame=1 ref=\"boat_01\" sound=\"boat creak\" loop=1 volume=0.4 pitch=1.0")));
		World.FrameRun(Dt);
		TestEqual(TEXT("GetSoundPlaying keeps it from starting again"), Log(World),
			FString(TEXT("sound_play frame=1 ref=\"boat_01\" sound=\"boat creak\" loop=1 volume=0.4 pitch=1.0")));
	}
	return true;
}

// --------------------------------------------------------------------------- GetPCCell

// GetPCCell compares the current cell name with a case-insensitive prefix.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptGetPCCellTest, "MorrowindUE.Script.Frame.GetPCCell", MW_TEST_FLAGS)

bool FMwScriptGetPCCellTest::RunTest(const FString&)
{
	using namespace MwScriptFrameTest;

	// One SCPT that writes the answer of GetPCCell into the global `pccellprobe`.
	static const TCHAR* Source = LR"(begin Pccellprobe

if ( GetPCCell "Balmora" == 1 )
	set pccellprobe to 1
else
	set pccellprobe to 0
endif

end)";

	// One run of the script on a world whose player stands in `PlayerCell`, and the value the global holds.
	auto Probe = [](const FString& PlayerCell) -> int32
	{
		FFakeWorld World;
		World.bFrameModel = true;
		World.Globals.Add(TEXT("pccellprobe"), FGlobal{ TEXT('s'), 0.0 });
		World.PlayerCellName = PlayerCell;
		World.AddScript(TEXT("Pccellprobe"), Source, TMap<FString, TCHAR>());
		World.AddStartup({ TEXT("Pccellprobe") });
		World.FrameRun(Dt);
		return static_cast<int32>(World.Globals.FindChecked(TEXT("pccellprobe")).Value);
	};

	// No player cell at all: the name is empty, so no prefix can match and the answer is false.
	TestEqual(TEXT("no player cell: GetPCCell is false"), Probe(FString()), 0);

	// The prefix of the current named cell, in either casing: true.
	TestEqual(TEXT("the prefix of the named cell, as the cell spells it: true"),
		Probe(TEXT("Balmora, Guildclan Hall")), 1);
	TestEqual(TEXT("the same prefix in lower case: true"),
		Probe(TEXT("balmora, guildclan hall")), 1);
	TestEqual(TEXT("the prefix in upper case: true"),
		Probe(TEXT("BALMORA, GUILDCLAN HALL")), 1);

	// An unrelated name, and a substring from the middle of the cell: both false.
	TestEqual(TEXT("an unrelated cell name: false"), Probe(TEXT("Seyda Neen")), 0);
	TestEqual(TEXT("a middle substring of the cell name: false"),
		Probe(TEXT("West Balmora")), 0);
	return true;
}
