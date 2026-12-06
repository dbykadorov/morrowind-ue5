#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "Data/MwCellSource.h"
#include "Data/MwCellDoc.h"
#include "Data/MwContent.h"
#include "Tests/MwTestUtil.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellSourceTest, "MorrowindUE.Data.CellSource", MW_TEST_FLAGS)

namespace
{
	bool LoadJsonFile(const FString& Path, FString& Out)
	{
		FFileHelper::LoadFileToString(Out, *Path);
		return true;
	}
}

bool FMwCellSourceTest::RunTest(const FString&)
{
	FString Error;
	FMwContent Content;
	FString MPath = FPaths::Combine(MwTest::FixtureDir(), TEXT("content/M.esm"));
	bool bLoadOk = MwLoadContent(TArray<FString>{MPath}, Content, Error);
	TestTrue(TEXT("MwLoadContent"), bLoadOk);
	if (!bLoadOk)
	{
		return true;
	}

	TArray<FString> Cells;
	Cells.Add(FPaths::Combine(MwTest::FixtureDir(), TEXT("cellsource/M/0_0.cell.json")));
	Cells.Add(FPaths::Combine(MwTest::FixtureDir(), TEXT("cellsource/M/1_0.cell.json")));
	// The cell of the fixture that holds the actors: one person and one creature (runtime step 14).
	Cells.Add(FPaths::Combine(MwTest::FixtureDir(), TEXT("cellsource/M/2_0.cell.json")));

	for (const FString& Path : Cells)
	{
		FString Json;
		LoadJsonFile(Path, Json);
		FMwCellDoc Parsed;
		FString ParseErr;
		bool bParseOk = MwParseCellDoc(Json, Parsed, ParseErr);
		TestTrue(FString::Printf(TEXT("Parse %s"), *FPaths::GetCleanFilename(Path)), bParseOk);
		if (!bParseOk)
		{
			continue;
		}
		FMwCellDoc Built;
		bool bOk = false;
		if (Parsed.Grid.IsSet())
		{
			bOk = MwCellDocFromContent(Content, Parsed.Grid.GetValue(), Built);
		}
		else if (Parsed.Interior.IsSet())
		{
			bOk = MwCellDocFromContent(Content, Parsed.Interior.GetValue().Name, Built);
		}
		TestTrue(FString::Printf(TEXT("MwCellDocFromContent %s"), *FPaths::GetCleanFilename(Path)), bOk);
		if (!bOk)
		{
			continue;
		}
		TArray<FString> Diff = MwCellDocDiff(Parsed, Built);
		for (const FString& Line : Diff) { AddError(FPaths::GetCleanFilename(Path) + TEXT(": ") + Line); }
		TestTrue(FString::Printf(TEXT("no differences in %s"), *FPaths::GetCleanFilename(Path)), Diff.IsEmpty());
	}

	{
		FMwCellDoc A;
		FMwRef R;
		R.Id = TEXT("1");
		R.BaseId = TEXT("test");
		R.Pos = FVector(1.0, 2.0, 3.0);
		A.Refs.Add(R);
		FMwCellDoc B = A;
		B.Refs[0].Pos.X += 1.0;
		TArray<FString> Diff = MwCellDocDiff(A, B);
		TestTrue(TEXT("MwCellDocDiff detects difference"), Diff.Num() > 0);
	}

	// The people and the creatures of a cell: the one NPC_ reference, and the CREA and LEVC references next to
	// it (runtime steps 14 and 15).
	{
		FString Json;
		LoadJsonFile(FPaths::Combine(MwTest::FixtureDir(), TEXT("cellsource/M/2_0.cell.json")), Json);
		FMwCellDoc Parsed;
		FString ParseErr;
		if (TestTrue(TEXT("Parse 2_0.cell.json"), MwParseCellDoc(Json, Parsed, ParseErr)))
		{
			TestEqual(TEXT("parsed npcs"), Parsed.Npcs.Num(), 1);
			if (Parsed.Npcs.Num() == 1)
			{
				TestEqual(TEXT("npc id"), Parsed.Npcs[0].Id, FString(TEXT("6")));
				TestEqual(TEXT("npc base id"), Parsed.Npcs[0].BaseId, FString(TEXT("fargoth")));
				TestEqual(TEXT("npc pos"), Parsed.Npcs[0].Pos, FVector(6.0, 7.0, 8.0), 1e-4f);
				TestEqual(TEXT("npc rot"), Parsed.Npcs[0].RotDeg, FVector(0.0, 0.0, 85.943669), 1e-4f);
				TestEqual(TEXT("npc scale"), Parsed.Npcs[0].Scale, 1.25, 1e-6);
			}
			TestEqual(TEXT("parsed creatures"), Parsed.Creatures.Num(), 2);
			if (Parsed.Creatures.Num() == 2)
			{
				TestEqual(TEXT("creature id"), Parsed.Creatures[0].Id, FString(TEXT("7")));
				TestEqual(TEXT("creature base id"), Parsed.Creatures[0].BaseId, FString(TEXT("mudcrab")));
				TestEqual(TEXT("creature pos"), Parsed.Creatures[0].Pos, FVector(9.0, 9.0, 9.0), 1e-4f);
				TestEqual(TEXT("creature scale"), Parsed.Creatures[0].Scale, 2.0, 1e-6);
				TestEqual(TEXT("leveled id"), Parsed.Creatures[1].Id, FString(TEXT("8")));
				TestEqual(TEXT("leveled base id"), Parsed.Creatures[1].BaseId, FString(TEXT("ex_crab_lev+0")));
				TestEqual(TEXT("leveled pos"), Parsed.Creatures[1].Pos, FVector(11.0, 12.0, 13.0), 1e-4f);
				TestEqual(TEXT("leveled rot"), Parsed.Creatures[1].RotDeg, FVector(0.0, 0.0, 45.0), 1e-4f);
				TestEqual(TEXT("leveled scale"), Parsed.Creatures[1].Scale, 1.0, 1e-6);
			}
			FMwCellDoc Built;
			if (TestTrue(TEXT("built 2,0"), MwCellDocFromContent(Content, FIntPoint(2, 0), Built)))
			{
				// The same three references, and the same two lists: the Python document and the C++ one agree.
				TestEqual(TEXT("built refs"), Built.Refs.Num(), 3);
				TestEqual(TEXT("built npcs"), Built.Npcs.Num(), 1);
				TestEqual(TEXT("built npc base id"), Built.Npcs[0].BaseId, FString(TEXT("fargoth")));
				TestEqual(TEXT("built npc scale"), Built.Npcs[0].Scale, 1.25, 1e-6);
				TestEqual(TEXT("built creatures"), Built.Creatures.Num(), 2);
				if (Built.Creatures.Num() == 2)
				{
					TestEqual(TEXT("built creature base id"), Built.Creatures[0].BaseId, FString(TEXT("mudcrab")));
					TestEqual(TEXT("built creature scale"), Built.Creatures[0].Scale, 2.0, 1e-6);
					TestEqual(TEXT("built leveled base id"), Built.Creatures[1].BaseId,
							  FString(TEXT("ex_crab_lev+0")));
					TestEqual(TEXT("built leveled rot"), Built.Creatures[1].RotDeg, FVector(0.0, 0.0, 45.0), 1e-4f);
				}
			}
		}
	}

	// A cell whose creatures differ is a difference of its own.
	{
		FMwCellDoc A;
		FMwCreatureRef Creature;
		Creature.Id = TEXT("7");
		Creature.BaseId = TEXT("mudcrab");
		Creature.Pos = FVector(1.0, 2.0, 3.0);
		Creature.Scale = 1.0;
		A.Creatures.Add(Creature);
		FMwCellDoc B = A;
		B.Creatures[0].Scale = 2.0;
		TestTrue(TEXT("MwCellDocDiff detects a creature difference"), MwCellDocDiff(A, B).Num() > 0);
		FMwCellDoc C;
		TestTrue(TEXT("MwCellDocDiff detects a missing creature"), MwCellDocDiff(A, C).Num() > 0);
		// A creature is not a person: the two lists are counted apart.
		FMwCellDoc D;
		FMwNpcRef Npc;
		Npc.Id = TEXT("7");
		Npc.BaseId = TEXT("mudcrab");
		D.Npcs.Add(Npc);
		TestTrue(TEXT("MwCellDocDiff tells a person from a creature"), MwCellDocDiff(A, D).Num() >= 2);
	}

	// A cell whose people differ is a difference of its own.
	{
		FMwCellDoc A;
		FMwNpcRef Npc;
		Npc.Id = TEXT("1");
		Npc.BaseId = TEXT("fargoth");
		Npc.Pos = FVector(1.0, 2.0, 3.0);
		Npc.Scale = 1.0;
		A.Npcs.Add(Npc);
		FMwCellDoc B = A;
		B.Npcs[0].Scale = 2.0;
		TArray<FString> Diff = MwCellDocDiff(A, B);
		TestTrue(TEXT("MwCellDocDiff detects an npc difference"), Diff.Num() > 0);
		FMwCellDoc C;
		TestTrue(TEXT("MwCellDocDiff detects a missing npc"), MwCellDocDiff(A, C).Num() > 0);
	}

	return true;
}
