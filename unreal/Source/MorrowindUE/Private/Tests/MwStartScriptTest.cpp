// Copyright (c) Morrowind Contributors. See LICENSE.

/* Runtime step 29: the SSCR records of the load order (ESM::StartScript) are read into FMwContent::StartScripts,
   FMwScriptWorld::AddStartup starts them at a new game and UMwWorldState::ResetToWorldStart starts them again, and
   the scene key `exterior_files` keeps the exterior grids of the files it lists out of the scene. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwSceneSource.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptWorld.h"
#include "World/MwWorldState.h"

static FString Step29EsmPath(const FString& Name)
{
	const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
	const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), Name);
	if (FPaths::FileExists(Direct))
	{
		return Direct;
	}
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
	{
		const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), Name);
		if (FPaths::FileExists(Other))
		{
			return Other;
		}
	}
	return FString();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStartScriptRecordsTest, "MorrowindUE.Data.StartScripts", MW_TEST_FLAGS)

bool FMwStartScriptRecordsTest::RunTest(const FString&)
{
	const FString Morrowind = Step29EsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = Step29EsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = Step29EsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		// The data of this repository has no expansions: nothing to read here.
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	int32 Found = 0;
	for (const TPair<FString, FString>& Script : Content.StartScripts)
	{
		if (Script.Key == TEXT("tribunalmain") || Script.Key == TEXT("marktrstartscript")
			|| Script.Key == TEXT("tribfabattackcheck") || Script.Key == TEXT("bmstartupscript"))
		{
			++Found;
		}
	}
	TestEqual(TEXT("the four start scripts of the expansions"), Found, 4);

	// The Solstheim grids are defined by Bloodmoon.esm, the Vvardenfell ones by Morrowind.esm.
	const FMwContentCell* Solstheim = Content.Exteriors.Find(FIntPoint(-22, 19));
	TestTrue(TEXT("the Solstheim grid -22,19 is in the content"), Solstheim != nullptr);
	if (Solstheim != nullptr)
	{
		TestEqual(TEXT("Bloodmoon.esm defines it"), Solstheim->DefiningFile, 2);
	}
	const FMwContentCell* SeydaNeen = Content.Exteriors.Find(FIntPoint(-2, -9));
	TestTrue(TEXT("the Seyda Neen grid -2,-9 is in the content"), SeydaNeen != nullptr);
	if (SeydaNeen != nullptr)
	{
		TestEqual(TEXT("Morrowind.esm defines it"), SeydaNeen->DefiningFile, 0);
	}

	// all_exterior with and without exterior_files.
	FMwSceneDesc All, Filtered;
	Error.Reset();
	TestTrue(TEXT("all_exterior without the key"), MwSceneFromConfig(TEXT("{\"name\": \"s\", \"cells\": \"all_exterior\"}"), Content, All, Error));
	Error.Reset();
	TestTrue(TEXT("all_exterior with the key"), MwSceneFromConfig(TEXT("{\"name\": \"s\", \"cells\": \"all_exterior\", \"exterior_files\": [\"Morrowind.esm\"]}"), Content, Filtered, Error));
	TestTrue(TEXT("the filtered scene is smaller"), Filtered.Cells.Num() < All.Cells.Num());
	TestTrue(TEXT("the Solstheim grid is out of the filtered scene"), !Filtered.Cells.Contains(FIntPoint(-22, 19)));
	TestTrue(TEXT("the Vvardenfell grid stays in it"), Filtered.Cells.Contains(FIntPoint(-2, -9)));
	Error.Reset();
	TestFalse(TEXT("a file of no load order fails the scene"), MwSceneFromConfig(TEXT("{\"name\": \"s\", \"cells\": \"all_exterior\", \"exterior_files\": [\"Nope.esm\"]}"), Content, Filtered, Error));
	TestTrue(TEXT("the error names the file"), Error.Contains(TEXT("Nope.esm")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStartScriptRunTest, "MorrowindUE.World.StartScriptsRun", MW_TEST_FLAGS)

bool FMwStartScriptRunTest::RunTest(const FString&)
{
	/* The real Morrowind.esm gives the script world the dialogue store it needs; the start script of an expansion is
	   added by hand, so the test does not depend on the expansions being installed. */
	const FString Morrowind = Step29EsmPath(TEXT("Morrowind.esm"));
	if (Morrowind.IsEmpty())
	{
		return true;
	}
	FMwContent Content;
	FString LoadError;
	if (!TestTrue(TEXT("Morrowind.esm reads"), MwLoadContent({ Morrowind }, Content, LoadError)))
	{
		return false;
	}
	Content.StartScripts.Add(TPair<FString, FString>(TEXT("tribunalmain"), TEXT("Tribunal.esm")));
	Content.ScriptSources.Add(TEXT("tribunalmain"), TEXT("begin end"));

	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();

	FString Error;
	FMwScriptWorld* World = State->ScriptFrameWorld(Content, Error);
	if (!TestNotNull(TEXT("the script world of the load order"), World))
	{
		return false;
	}
	TestTrue(TEXT("main runs at the start of a new game"), World->IsGlobalScriptRunning(TEXT("Main")));
	TestTrue(TEXT("the SSCR script of Tribunal runs too"), World->IsGlobalScriptRunning(TEXT("tribunalmain")));
	TestEqual(TEXT("two global scripts run at the start"), World->RunningGlobalScripts(), 2);

	// The reset of mw.quest_batch starts them again: AddStartup notes every script it starts.
	World->SetLogNotes(true);
	int32 Before = 0;
	for (const FString& Line : World->ActionLog())
	{
		if (Line.Contains(TEXT("start_script")))
		{
			++Before;
		}
	}
	State->ResetToWorldStart(&Content);
	int32 After = 0;
	for (const FString& Line : World->ActionLog())
	{
		if (Line.Contains(TEXT("start_script")))
		{
			++After;
		}
	}
	TestTrue(TEXT("the reset starts the scripts of the load order again"), After > Before);
	TestTrue(TEXT("the scripts still run after the reset"), World->IsGlobalScriptRunning(TEXT("Main"))
			&& World->IsGlobalScriptRunning(TEXT("tribunalmain")));
	return true;
}
