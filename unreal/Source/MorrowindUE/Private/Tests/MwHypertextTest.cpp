#include "CoreMinimal.h"
#include "Data/MwDialogue.h"
#include "Data/MwHypertext.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// Synthetic checks for topic links and substitutions, with a separate check of installed record ids.

// A string field of the fixture; a null field and a missing one are both the empty string.
static FString MwHypertextField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
{
	const TSharedPtr<FJsonValue> Value = Obj->TryGetField(Field);
	return Value.IsValid() ? Value->AsString() : FString();
}

// An array field of strings (a topic list, a seed list of one keyword).
static TArray<FString> MwHypertextStrings(const TSharedPtr<FJsonValue>& Value)
{
	TArray<FString> Out;
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Value.IsValid() && Value->TryGetArray(Values) && Values != nullptr)
	{
		for (const TSharedPtr<FJsonValue>& Item : *Values)
		{
			Out.Add(Item->AsString());
		}
	}
	return Out;
}

// The runs of a laid out text: plain, keyword or explicit, with the topic id the link carries.
static void MwHypertextTestRuns(FAutomationTestBase& Test, const FString& Case, const FString& Field,
								const TSharedPtr<FJsonObject>& Exp,
								const TArray<MwHypertext::FRun>& Got)
{
	const TArray<TSharedPtr<FJsonValue>>* ExpRuns = nullptr;
	if (!Test.TestTrue(Case + Field, Exp->TryGetArrayField(Field, ExpRuns) && ExpRuns != nullptr))
	{
		return;
	}
	Test.TestEqual(Case + Field + TEXT(" count"), Got.Num(), ExpRuns->Num());
	for (int32 I = 0; I < ExpRuns->Num() && I < Got.Num(); ++I)
	{
		const TSharedPtr<FJsonObject> ExpRun = (*ExpRuns)[I]->AsObject();
		if (!Test.TestTrue(Case + Field + FString::Printf(TEXT(" run %d object"), I), ExpRun.IsValid()))
		{
			continue;
		}
		const FString RunCase = Case + FString::Printf(TEXT(" run %d"), I);
		Test.TestEqual(RunCase + TEXT(" text"), Got[I].Text, ExpRun->GetStringField(TEXT("text")));
		Test.TestEqual(RunCase + TEXT(" kind"), MwHypertext::RunKindName(Got[I].Kind),
					   ExpRun->GetStringField(TEXT("kind")));
		Test.TestEqual(RunCase + TEXT(" topic"), Got[I].Topic, MwHypertextField(ExpRun, TEXT("topic")));
	}
}

// The values of the fixture: every name of the if-chain, a null value being the getter that throws. Without a
// values field the case runs on the sample values of the first scene.
static MwHypertext::FTextVariables MwHypertextValues(const TSharedPtr<FJsonObject>& Exp, const TCHAR* Name)
{
	MwHypertext::FTextVariables Values = MwHypertext::DefaultVariables();
	const TSharedPtr<FJsonValue> Field = Exp->TryGetField(Name);
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Field.IsValid() || !Field->TryGetObject(Object) || Object == nullptr)
	{
		return Values;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Object)->Values)
	{
		if (Pair.Value.IsValid() && Pair.Value->Type == EJson::String)
		{
			Values.Values.Add(Pair.Key, TOptional<FString>(Pair.Value->AsString()));
		}
		else
		{
			Values.Values.Add(Pair.Key, TOptional<FString>());
		}
	}
	return Values;
}

// The data dir of config/paths.json: the ESMs the fixture texts come from. Empty when the repository has no
// paths.json or names no data dir.
static FString MwHypertextDataDir()
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"),
															  TEXT("paths.json"))))
	{
		return FString();
	}
	TSharedPtr<FJsonObject> Json;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
	{
		return FString();
	}
	const FString DataDir = MwHypertextField(Json, TEXT("morrowind_data_path"));
	if (DataDir.IsEmpty())
	{
		return FString();
	}
	FString Absolute = DataDir;
	if (!FPaths::IsRelative(*Absolute))
	{
		return FPaths::ConvertRelativePathToFull(Absolute);
	}
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), Absolute));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwHypertextTest, "MorrowindUE.Data.Hypertext", MW_TEST_FLAGS)

bool FMwHypertextTest::RunTest(const FString&)
{
	{
		MwHypertext::FKeywordSearch Search;
		TestTrue(TEXT("seed a single-character keyword"), Search.Seed(TEXT("x"), TEXT("first")));
		TestFalse(TEXT("normalized duplicate is rejected"), Search.Seed(TEXT("X"), TEXT("second")));
		FString Out;
		TestTrue(TEXT("normalized keyword can be found"), Search.ContainsKeyword(TEXT("X"), Out));
		TestEqual(TEXT("duplicate preserves the first value"), Out, TEXT("first"));
		const TArray<MwHypertext::FMatch> Matches = Search.Highlight(TEXT("before x"));
		TestEqual(TEXT("single-character keyword at the end"), Matches.Num(), 1);
		if (Matches.Num() == 1)
		{
			TestEqual(TEXT("last keyword begin"), Matches[0].Begin, 7);
			TestEqual(TEXT("last keyword end"), Matches[0].End, 8);
			TestEqual(TEXT("last keyword value"), Matches[0].Value, TEXT("first"));
		}
	}

	{
		MwHypertext::FKeywordSearch AsciiSearch;
		AsciiSearch.Seed(TEXT("x"), TEXT("one"));
		TestEqual(TEXT("one-character input matches"), AsciiSearch.Highlight(TEXT("x")).Num(), 1);
		AsciiSearch.Seed(TEXT("rune\u00c9"), TEXT("upper"));
		FString Value;
		TestFalse(TEXT("Unicode case-sensitive ContainsKeyword"), AsciiSearch.ContainsKeyword(TEXT("rune\u00e9"), Value));
		TestEqual(TEXT("Unicode case-sensitive Highlight"), AsciiSearch.Highlight(TEXT("rune\u00e9")).Num(), 0);
		TArray<MwHypertext::FMarkupSpan> Spans;
		FString Stripped = MwHypertext::StripTopicMarkup(TEXT("@a@b# tail#"), Spans);
		TestEqual(TEXT("StripTopicMarkup strips markup"), Stripped, TEXT("a@b tail#"));
		TestEqual(TEXT("StripTopicMarkup span count"), Spans.Num(), 1);
	}

	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("hypertext.json"));
	if (!TestNotNull(TEXT("hypertext.json"), Json.Get()))
	{
		return false;
	}

	// The character the Construction Set marks the standard form of a translated topic id with.
	TestEqual(TEXT("the pseudo asterisk"), static_cast<int32>(MwHypertext::PseudoAsterisk),
			  Json->GetIntegerField(TEXT("pseudo_asterisk")));

	// The names of the if-chain of fixDefinesReal, in its order.
	const TArray<TSharedPtr<FJsonValue>>* ExpNames = nullptr;
	if (TestTrue(TEXT("variable_names"), Json->TryGetArrayField(TEXT("variable_names"), ExpNames)
										&& ExpNames != nullptr))
	{
		const TArray<FString>& Names = MwHypertext::VariableNames();
		TestEqual(TEXT("variable name count"), Names.Num(), ExpNames->Num());
		for (int32 I = 0; I < Names.Num() && I < ExpNames->Num(); ++I)
		{
			TestEqual(FString::Printf(TEXT("variable name %d"), I), Names[I], (*ExpNames)[I]->AsString());
		}
		// The chain tries the longer name before the shorter one it overlaps with.
		TestTrue(TEXT("nextpcrank before pcrank"), Names.IndexOfByKey(TEXT("nextpcrank"))
													 < Names.IndexOfByKey(TEXT("pcrank")));
		TestTrue(TEXT("pcname before name"), Names.IndexOfByKey(TEXT("pcname")) < Names.IndexOfByKey(TEXT("name")));
	}

	// The sample values of the first scene, and the compare the topic lists are sorted with.
	TSharedPtr<FJsonObject> ExpValues;
	{
		const TSharedPtr<FJsonObject>* ExpValuesPtr = nullptr;
		if (Json->TryGetObjectField(TEXT("default_values"), ExpValuesPtr) && ExpValuesPtr != nullptr
			&& (*ExpValuesPtr).IsValid())
		{
			ExpValues = *ExpValuesPtr;
		}
	}
	if (TestTrue(TEXT("default_values"), ExpValues.IsValid()))
	{
		const MwHypertext::FTextVariables Values = MwHypertext::DefaultVariables();
		TestEqual(TEXT("default value count"), Values.Values.Num(), ExpValues->Values.Num());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpValues->Values)
		{
			const TOptional<FString>* Got = Values.Values.Find(Pair.Key);
			if (!TestTrue(TEXT("the C++ knows the name"), Got != nullptr))
			{
				continue;
			}
			if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::String)
			{
				TestFalse(TEXT("no value for ") + Pair.Key, Got->IsSet());
			}
			else
			{
				TestTrue(TEXT("a value for ") + Pair.Key, Got->IsSet());
				TestEqual(Pair.Key, Got->GetValue(), Pair.Value->AsString());
			}
		}
	}
	TestTrue(TEXT("ciLess sorts the topic ids of an actor"),
			 MwHypertext::CiLess(TEXT("Bitter Coast region"), TEXT("ring"))
			 && MwHypertext::CiLess(TEXT("ring"), TEXT("Ring2")));
	// The lower-cased strings decide, and the ids as they are break a tie: "Ring" comes before "ring".
	TestFalse(TEXT("ciLess breaks a tie with the id as it is"), MwHypertext::CiLess(TEXT("ring"), TEXT("Ring")));
	TestTrue(TEXT("ciLess puts Ring before ring"), MwHypertext::CiLess(TEXT("Ring"), TEXT("ring")));
	TestEqual(TEXT("toLower is A-Z only"), MwHypertext::LowerCase(TEXT("RiNg \u00c9lf 12")),
			  FString(TEXT("ring \u00c9lf 12")));

	// The keyword search: the keywords seeded in the order of the case, one text, one containsKeyword walk.
	const TArray<TSharedPtr<FJsonValue>>* Searches = nullptr;
	if (TestTrue(TEXT("searches"), Json->TryGetArrayField(TEXT("searches"), Searches) && Searches != nullptr))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Searches)
		{
			const TSharedPtr<FJsonObject> Exp = Value->AsObject();
			if (!TestNotNull(TEXT("search case"), Exp.Get()))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("search %s"), *Exp->GetStringField(TEXT("name")));
			MwHypertext::FKeywordSearch Search;
			bool bSeeded = true;
			const TArray<TSharedPtr<FJsonValue>>* Seeds = nullptr;
			if (Exp->TryGetArrayField(TEXT("seed"), Seeds) && Seeds != nullptr)
			{
				for (const TSharedPtr<FJsonValue>& SeedValue : *Seeds)
				{
					const TArray<TSharedPtr<FJsonValue>> Pair = SeedValue->AsArray();
					if (Pair.Num() != 2)
					{
						continue;
					}
					if (!Search.Seed(Pair[0]->AsString(), Pair[1]->AsString()))
					{
						bSeeded = false;
						break;   // the C++ throws here, and the seeds after it never happen
					}
				}
			}
			TestEqual(Case + TEXT(" seed threw"), Exp->GetStringField(TEXT("error")).IsEmpty(), bSeeded);

			const FString Text = Exp->GetStringField(TEXT("text"));
			const TArray<MwHypertext::FMatch> Got = Search.Highlight(Text);
			const TArray<TSharedPtr<FJsonValue>>* ExpMatches = nullptr;
			if (TestTrue(Case + TEXT(" matches"), Exp->TryGetArrayField(TEXT("matches"), ExpMatches)
											&& ExpMatches != nullptr))
			{
				TestEqual(Case + TEXT(" match count"), Got.Num(), ExpMatches->Num());
				for (int32 I = 0; I < ExpMatches->Num() && I < Got.Num(); ++I)
				{
					const TSharedPtr<FJsonObject> ExpMatch = (*ExpMatches)[I]->AsObject();
					if (!TestTrue(Case + TEXT(" match object"), ExpMatch.IsValid()))
					{
						continue;
					}
					const FString MatchCase = Case + FString::Printf(TEXT(" match %d"), I);
					TestEqual(MatchCase + TEXT(" begin"), Got[I].Begin, ExpMatch->GetIntegerField(TEXT("begin")));
					TestEqual(MatchCase + TEXT(" end"), Got[I].End, ExpMatch->GetIntegerField(TEXT("end")));
					TestEqual(MatchCase + TEXT(" text"), Text.Mid(Got[I].Begin, Got[I].End - Got[I].Begin),
							  ExpMatch->GetStringField(TEXT("text")));
					TestEqual(MatchCase + TEXT(" value"), Got[I].Value, ExpMatch->GetStringField(TEXT("value")));
				}
			}
			const TArray<TSharedPtr<FJsonValue>>* Contains = nullptr;
			if (Exp->TryGetArrayField(TEXT("contains"), Contains) && Contains != nullptr)
			{
				for (const TSharedPtr<FJsonValue>& ContainsValue : *Contains)
				{
					const TSharedPtr<FJsonObject> ExpFound = ContainsValue->AsObject();
					if (!TestTrue(Case + TEXT(" contains object"), ExpFound.IsValid()))
					{
						continue;
					}
					const FString Keyword = ExpFound->GetStringField(TEXT("keyword"));
					FString GotValue;
					const bool bFound = Search.ContainsKeyword(Keyword, GotValue);
					const FString FoundCase = Case + FString(TEXT(" contains ")) + Keyword;
					TestEqual(FoundCase + TEXT(" found"), bFound, ExpFound->GetBoolField(TEXT("found")));
					if (bFound)
					{
						TestEqual(FoundCase + TEXT(" value"), GotValue, MwHypertextField(ExpFound, TEXT("value")));
					}
				}
			}
		}
	}

	// The @...# markup: the @ and the # go away, the span keeps its text without the trailing asterisks.
	const TArray<TSharedPtr<FJsonValue>>* Markup = nullptr;
	if (TestTrue(TEXT("markup"), Json->TryGetArrayField(TEXT("markup"), Markup) && Markup != nullptr))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Markup)
		{
			const TSharedPtr<FJsonObject> Exp = Value->AsObject();
			if (!TestNotNull(TEXT("markup case"), Exp.Get()))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("markup %s"), *Exp->GetStringField(TEXT("text")));
			TArray<MwHypertext::FMarkupSpan> Spans;
			TestEqual(Case + TEXT(" stripped"), MwHypertext::StripTopicMarkup(Exp->GetStringField(TEXT("text")),
																			  Spans),
					  Exp->GetStringField(TEXT("stripped")));
			const TArray<TSharedPtr<FJsonValue>>* ExpSpans = nullptr;
			if (!TestTrue(Case + TEXT(" spans"), Exp->TryGetArrayField(TEXT("spans"), ExpSpans)
											&& ExpSpans != nullptr))
			{
				continue;
			}
			TestEqual(Case + TEXT(" span count"), Spans.Num(), ExpSpans->Num());
			for (int32 I = 0; I < ExpSpans->Num() && I < Spans.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> ExpSpan = (*ExpSpans)[I]->AsObject();
				if (!TestTrue(Case + TEXT(" span object"), ExpSpan.IsValid()))
				{
					continue;
				}
				const FString SpanCase = Case + FString::Printf(TEXT(" span %d"), I);
				TestEqual(SpanCase + TEXT(" display"), Spans[I].Display, ExpSpan->GetStringField(TEXT("display")));
				TestEqual(SpanCase + TEXT(" begin"), Spans[I].Begin, ExpSpan->GetIntegerField(TEXT("begin")));
				TestEqual(SpanCase + TEXT(" end"), Spans[I].End, ExpSpan->GetIntegerField(TEXT("end")));
				TestEqual(SpanCase + TEXT(" topic"), Spans[I].Topic, ExpSpan->GetStringField(TEXT("topic")));
			}
		}
	}

	// The runs of a reply and of a journal entry.
	const TArray<TSharedPtr<FJsonValue>>* RunCases = nullptr;
	if (TestTrue(TEXT("runs"), Json->TryGetArrayField(TEXT("runs"), RunCases) && RunCases != nullptr))
	{
		for (const TSharedPtr<FJsonValue>& Value : *RunCases)
		{
			const TSharedPtr<FJsonObject> Exp = Value->AsObject();
			if (!TestNotNull(TEXT("run case"), Exp.Get()))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("runs %s"), *Exp->GetStringField(TEXT("name")));
			const TArray<FString> Topics = MwHypertextStrings(Exp->TryGetField(TEXT("topics")));
			const FString Text = Exp->GetStringField(TEXT("text"));
			const bool bTranslation = Exp->GetBoolField(TEXT("translation"));
			const TArray<MwHypertext::FRun> Got = Exp->GetBoolField(TEXT("journal"))
													 ? MwHypertext::JournalRuns(Text, Topics, bTranslation)
													 : MwHypertext::DialogueRuns(Text, Topics, bTranslation);
			MwHypertextTestRuns(*this, Case + FString(TEXT(" ")), TEXT("runs"), Exp, Got);
		}
	}

	// The text variables of fixDefinesReal.
	const TArray<TSharedPtr<FJsonValue>>* Defines = nullptr;
	if (TestTrue(TEXT("defines"), Json->TryGetArrayField(TEXT("defines"), Defines) && Defines != nullptr))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Defines)
		{
			const TSharedPtr<FJsonObject> Exp = Value->AsObject();
			if (!TestNotNull(TEXT("define case"), Exp.Get()))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("defines %s"), *Exp->GetStringField(TEXT("name")));
			const MwHypertext::FTextVariables Values = MwHypertextValues(Exp, TEXT("values"));
			TMap<FString, FString> Globals;
			const TSharedPtr<FJsonObject>* ExpGlobals = nullptr;
			if (Exp->TryGetObjectField(TEXT("globals"), ExpGlobals) && ExpGlobals != nullptr
				&& (*ExpGlobals).IsValid())
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*ExpGlobals)->Values)
				{
					Globals.Add(Pair.Key, Pair.Value->AsString());
				}
			}
			TestEqual(Case, MwHypertext::FixDefines(Exp->GetStringField(TEXT("text")), Values,
													Exp->GetBoolField(TEXT("dialogue")), &Globals),
					  Exp->GetStringField(TEXT("out")));
		}
	}

	// The first scene of Morrowind.esm: what Fargoth says first, and the two MS_FargothRing journal entries.
	TSharedPtr<FJsonObject> Scene;
	{
		const TSharedPtr<FJsonObject>* ScenePtr = nullptr;
		if (Json->TryGetObjectField(TEXT("scene"), ScenePtr) && ScenePtr != nullptr && (*ScenePtr).IsValid())
		{
			Scene = *ScenePtr;
		}
	}
	if (!TestNotNull(TEXT("scene"), Scene.Get()))
	{
		return true;
	}
	const TArray<FString> KnownTopics = MwHypertextStrings(Scene->TryGetField(TEXT("known_topics")));
	TestEqual(TEXT("the greeting of the scene needs no variables"),
			  MwHypertext::FixDefines(Scene->GetStringField(TEXT("greeting_text")),
									  MwHypertext::DefaultVariables()),
			  Scene->GetStringField(TEXT("greeting_substituted")));
	MwHypertextTestRuns(*this, TEXT("scene greeting "), TEXT("greeting_runs"), Scene,
						MwHypertext::DialogueRuns(Scene->GetStringField(TEXT("greeting_substituted")),
												  KnownTopics));
	// The journal window of a fresh player has logged nothing, so it links nothing; with the topics the
	// greetings made known, both entries link the ring.
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (TestTrue(TEXT("journal entries"), Scene->TryGetArrayField(TEXT("entries"), Entries)
										&& Entries != nullptr))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Entries)
		{
			const TSharedPtr<FJsonObject> Exp = Value->AsObject();
			if (!TestTrue(TEXT("entry object"), Exp.IsValid()))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("journal %d "), Exp->GetIntegerField(TEXT("index")));
			const FString Text = Exp->GetStringField(TEXT("text"));
			MwHypertextTestRuns(*this, Case, TEXT("runs_no_logged_topic"), Exp,
								MwHypertext::JournalRuns(Text, TArray<FString>()));
			MwHypertextTestRuns(*this, Case, TEXT("runs_known_topics"), Exp,
								MwHypertext::JournalRuns(Text, KnownTopics));
		}
	}

	// Fixture prose is synthetic. Check live records by id and journal index.
	const FString DataDir = MwHypertextDataDir();
	const FString EsmPath = FPaths::Combine(DataDir, TEXT("Morrowind.esm"));
	if (DataDir.IsEmpty() || !FPaths::FileExists(EsmPath))
	{
		AddInfo(TEXT("no Data Files: installed record checks did not run"));
	}
	else
	{
		MwDialogue::FStore Store;
		FString Error;
		if (!TestTrue(TEXT("Morrowind.esm reads"), MwDialogue::AddEsm(Store, EsmPath, Error)))
		{
			AddError(Error);
			return false;
		}
		const FString GreetingId = Scene->GetStringField(TEXT("greeting_info"));
		const FString GreetingTopic = Scene->GetStringField(TEXT("greeting_topic"));
		const TArray<const MwDialogue::FInfo*> Greetings = Store.InfosOf(GreetingTopic);
		TestTrue(TEXT("greeting present"), Greetings.ContainsByPredicate([&GreetingId](const MwDialogue::FInfo* Info)
		{
			return Info != nullptr && !Info->bDeleted && !Info->Text.IsEmpty() && Info->Id == GreetingId;
		}));
		const FString JournalTopic = Scene->GetStringField(TEXT("journal_topic"));
		const TArray<const MwDialogue::FInfo*> Journal = Store.InfosOf(JournalTopic);
		if (Entries != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Entry : *Entries)
			{
				const TSharedPtr<FJsonObject> Expected = Entry->AsObject();
				if (!TestTrue(TEXT("journal fixture entry is an object"), Expected.IsValid()))
				{
					continue;
				}
				const int32 Index = Expected->GetIntegerField(TEXT("index"));
				TestTrue(TEXT("journal INFO index is installed"), Journal.ContainsByPredicate([Index](const MwDialogue::FInfo* Info)
				{
					return Info != nullptr && !Info->bDeleted && !Info->Text.IsEmpty() && Info->JournalIndex == Index;
				}));
			}
		}
	}

	return true;
}
