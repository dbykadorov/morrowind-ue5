/* Runtime step 42: the three ESM fields the growth step needs - the AIDT services of an NPC (0x4000 = Training),
   the CLDT services of a class and the NoSleep flag of a cell - are checked against the three ESMs of the load
   order: Morrowind.esm, Tribunal.esm and Bloodmoon.esm. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

static FString D1JoinFirst(const TArray<FString>& Ids, int32 Count)
{
	TArray<FString> First;
	for (int32 I = 0; I < Count && I < Ids.Num(); ++I)
	{
		First.Add(Ids[I]);
	}
	return FString::Join(First, TEXT(", "));
}

static FString D1EsmPath(const FString& Name)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmServicesTest, "MorrowindUE.Data.EsmServices", MW_TEST_FLAGS)

bool FMwEsmServicesTest::RunTest(const FString&)
{
	const FString Morrowind = D1EsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = D1EsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = D1EsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the records are not checked"));
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	// NPCs with the Training service (0x4000).
	TArray<FString> Trainers;
	for (const auto& Pair : Content.Npcs)
	{
		if (Pair.Value.Services & 0x4000)
		{
			Trainers.Add(Pair.Key);
		}
	}
	Trainers.Sort();
	AddInfo(FString::Printf(TEXT("trainers: %d"), Trainers.Num()));
	AddInfo(TEXT("first 15 ids: ") + D1JoinFirst(Trainers, 15));
	TestTrue(TEXT("at least 50 trainers"), Trainers.Num() >= 50);

	const FMwEsmNpc* Fargoth = Content.Npcs.Find(TEXT("fargoth"));
	if (TestTrue(TEXT("fargoth exists"), Fargoth != nullptr))
	{
		TestEqual(TEXT("fargoth has no training service"), Fargoth->Services & 0x4000, 0);
	}

	// Classes with services.
	int32 ClassCount = 0;
	for (const auto& Pair : Content.Classes)
	{
		if (Pair.Value.Services != 0)
		{
			++ClassCount;
		}
	}
	AddInfo(FString::Printf(TEXT("classes with services: %d"), ClassCount));
	TestTrue(TEXT("at least one class with services"), ClassCount >= 1);

	// Cells that do not sleep.
	TArray<FString> NoSleepCells;
	for (const auto& Pair : Content.Interiors)
	{
		if (Pair.Value.Env.NoSleep())
		{
			NoSleepCells.Add(Pair.Value.Name);
		}
	}
	NoSleepCells.Sort();
	AddInfo(FString::Printf(TEXT("no-sleep cells: %d"), NoSleepCells.Num()));
	AddInfo(TEXT("no-sleep cell names: ") + D1JoinFirst(NoSleepCells, 10));
	TestTrue(TEXT("at least one no-sleep cell"), NoSleepCells.Num() >= 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmTravelTest, "MorrowindUE.Data.EsmTravel", MW_TEST_FLAGS)

bool FMwEsmTravelTest::RunTest(const FString&)
{
	const FString Morrowind = D1EsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = D1EsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = D1EsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the records are not checked"));
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	// NPCs with travel destinations.
	TArray<FString> NpcIds;
	for (const auto& Pair : Content.Npcs)
	{
		if (Pair.Value.Destinations.Num() > 0)
		{
			NpcIds.Add(Pair.Key);
		}
	}
	NpcIds.Sort();
	AddInfo(FString::Printf(TEXT("npcs with destinations: %d"), NpcIds.Num()));
	AddInfo(TEXT("first 15 ids: ") + D1JoinFirst(NpcIds, 15));
	TestTrue(TEXT("at least 20 npcs with destinations"), NpcIds.Num() >= 20);

	// Destinations of NPCs that name an interior cell.
	int32 CellCount = 0;
	TArray<FString> CellNames;
	for (const auto& Pair : Content.Npcs)
	{
		for (const FMwEsmTravelDest& Dest : Pair.Value.Destinations)
		{
			if (!Dest.CellName.IsEmpty())
			{
				++CellCount;
				if (CellNames.Num() < 5)
				{
					CellNames.Add(Dest.CellName);
				}
			}
		}
	}
	AddInfo(FString::Printf(TEXT("destinations with a cell: %d"), CellCount));
	AddInfo(TEXT("cells: ") + FString::Join(CellNames, TEXT(", ")));
	TestTrue(TEXT("at least 10 destinations with a cell name"), CellCount >= 10);

	// NPCs with a destination in the Seyda Neen grid (-2,-9).
	TArray<FString> SeydaNpcs;
	for (const auto& Pair : Content.Npcs)
	{
		for (const FMwEsmTravelDest& Dest : Pair.Value.Destinations)
		{
			if (FMath::FloorToInt(Dest.PosMw.X / 8192.0) == -2 && FMath::FloorToInt(Dest.PosMw.Y / 8192.0) == -9)
			{
				SeydaNpcs.Add(Pair.Key);
				break;
			}
		}
	}
	SeydaNpcs.Sort();
	AddInfo(FString::Printf(TEXT("npcs with destinations in Seyda Neen grid: %d"), SeydaNpcs.Num()));
	AddInfo(TEXT("seyda ids: ") + D1JoinFirst(SeydaNpcs, 15));

	const FMwEsmNpc* Fargoth = Content.Npcs.Find(TEXT("fargoth"));
	if (TestTrue(TEXT("fargoth exists"), Fargoth != nullptr))
	{
		TestEqual(TEXT("fargoth has no travel destinations"), Fargoth->Destinations.Num(), 0);
	}

	const FMwEsmNpc* Darvame = Content.Npcs.Find(TEXT("darvame hleran"));
	if (TestTrue(TEXT("darvame hleran exists"), Darvame != nullptr))
	{
		TestTrue(TEXT("darvame hleran has at least 2 destinations"), Darvame->Destinations.Num() >= 2);
		bool bBalmora = false;
		for (const FMwEsmTravelDest& Dest : Darvame->Destinations)
		{
			AddInfo(FString::Printf(TEXT("%f,%f,%f cell=%s grid=%d,%d"), Dest.PosMw.X, Dest.PosMw.Y, Dest.PosMw.Z, *Dest.CellName, FMath::FloorToInt(Dest.PosMw.X / 8192.0), FMath::FloorToInt(Dest.PosMw.Y / 8192.0)));
			if (FMath::FloorToInt(Dest.PosMw.X / 8192.0) == -3 && FMath::FloorToInt(Dest.PosMw.Y / 8192.0) == -3)
			{
				bBalmora = true;
			}
		}
		TestTrue(TEXT("some destination of darvame hleran is in Balmora"), bBalmora);
	}

	const FMwEsmCreature* Scamp = Content.Creatures.Find(TEXT("scamp_creeper"));
	if (TestTrue(TEXT("scamp_creeper exists"), Scamp != nullptr))
	{
		AddInfo(FString::Printf(TEXT("scamp_creeper services: 0x%04x"), Scamp->Services));
		TestTrue(TEXT("scamp_creeper has services"), (Scamp->Services & 0x27FF) != 0);
	}

	return true;
}
