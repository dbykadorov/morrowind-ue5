#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwLeveled.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwContentTest, "MorrowindUE.Data.Content", MW_TEST_FLAGS)

bool FMwContentTest::RunTest(const FString&)
{
	FString FixtureDir = MwTest::FixtureDir();
	FString ContentPath = FPaths::Combine(FixtureDir, TEXT("content"));
	FString MasterPath = FPaths::Combine(ContentPath, TEXT("M.esm"));
	FString PluginPath = FPaths::Combine(ContentPath, TEXT("P.esp"));

	TArray<FString> Files;
	Files.Add(MasterPath);
	Files.Add(PluginPath);
	FMwContent Content;
	FString Error;
	bool Ok = MwLoadContent(Files, Content, Error);
	TestTrue(TEXT("Load success"), Ok);
	if (Ok)
	{
		TestEqual(TEXT("Files count"), Content.Files.Num(), 2);
		TestEqual(TEXT("File 0"), FPaths::GetCleanFilename(Content.Files[0]), TEXT("M.esm"));
		TestEqual(TEXT("File 1"), FPaths::GetCleanFilename(Content.Files[1]), TEXT("P.esp"));

		const FMwContentObject* Lamp = Content.Objects.Find(TEXT("lamp"));
		TestTrue(TEXT("lamp exists"), Lamp != nullptr);
		if (Lamp)
		{
			TestEqual(TEXT("lamp type"), Lamp->Type, TEXT("LIGH"));
			TestEqual(TEXT("lamp model"), Lamp->Model, TEXT("l/lamp.nif"));
		}
		const FMwContentObject* Rock = Content.Objects.Find(TEXT("rock"));
		TestTrue(TEXT("rock exists"), Rock != nullptr);
		if (Rock)
		{
			TestEqual(TEXT("rock type"), Rock->Type, TEXT("STAT"));
			TestEqual(TEXT("rock model"), Rock->Model, TEXT("x/rock2.nif"));
		}
		TestTrue(TEXT("tree absent"), !Content.Objects.Contains(TEXT("tree")));

		const FMwContentLight* Light = Content.Lights.Find(TEXT("lamp"));
		TestTrue(TEXT("light exists"), Light != nullptr);
		if (Light)
		{
			TestEqual(TEXT("light radius"), Light->Radius, 256);
		}

		{
			FIntPoint P(0,0);
			const TPair<int32, FMwEsmRecord>* LandPtr = Content.Lands.Find(P);
			TestTrue(TEXT("land 0,0 exists"), LandPtr != nullptr);
			if (LandPtr)
			{
				TestEqual(TEXT("land file"), LandPtr->Key, 1);
			}
		}

		const FString* Tex00 = Content.LandTexture(0, 0);
		TestTrue(TEXT("LandTexture 0,0"), Tex00 && Tex00->Equals(TEXT("a.tga")));
		const FString* Tex10 = Content.LandTexture(1, 0);
		TestTrue(TEXT("LandTexture 1,0"), Tex10 && Tex10->Equals(TEXT("b.tga")));
		const FString* Tex15 = Content.LandTexture(1, 5);
		TestTrue(TEXT("LandTexture 1,5 absent"), Tex15 == nullptr);

		// The actor records of the content: a later file replaces a record with the same lower-cased id.
		TestEqual(TEXT("Npcs count"), Content.Npcs.Num(), 1);
		const FMwEsmNpc* Npc = Content.Npcs.Find(TEXT("fargoth"));
		TestTrue(TEXT("npc exists"), Npc != nullptr);
		if (Npc)
		{
			TestEqual(TEXT("npc name"), Npc->Name, TEXT("Fargoth the Elder"));
			TestEqual(TEXT("npc race"), Npc->Race, TEXT("Wood Elf"));
			TestEqual(TEXT("npc female"), Npc->bFemale, true);
			TestEqual(TEXT("npc head"), Npc->Head, FString());
		}
		TestEqual(TEXT("Creatures count"), Content.Creatures.Num(), 1);
		const FMwEsmCreature* Creature = Content.Creatures.Find(TEXT("mudcrab"));
		TestTrue(TEXT("creature exists"), Creature != nullptr);
		if (Creature)
		{
			TestEqual(TEXT("creature name"), Creature->Name, TEXT("Mudcrab"));
			TestEqual(TEXT("creature model"), Creature->Model, TEXT("r\\crab.nif"));
			// The flags of loadcrea.hpp: the fixture record carries 0x0048, walks and the Base bit every actor
			// of a Bethesda file sets - not Essential (0x80).
			TestEqual(TEXT("creature flags"), static_cast<int32>(Creature->Flags), 0x0048);
			TestEqual(TEXT("creature walks"), Creature->bWalks, true);
			TestEqual(TEXT("creature base"), Creature->bBase, true);
			TestEqual(TEXT("creature not essential"), Creature->bEssential, false);
			TestEqual(TEXT("creature does not fly"), Creature->bFlies, false);
		}
		// The leveled creature lists of the content (runtime step 15).
		TestEqual(TEXT("LeveledCreatures count"), Content.LeveledCreatures.Num(), 1);
		const FMwEsmLeveledCreature* List = Content.LeveledCreatures.Find(TEXT("ex_crab_lev+0"));
		if (TestTrue(TEXT("leveled list exists"), List != nullptr))
		{
			TestEqual(TEXT("list flags"), static_cast<int32>(List->Flags), 0x0001);
			TestEqual(TEXT("list chance none"), List->ChanceNone, 25);
			TestEqual(TEXT("list entries"), List->Entries.Num(), 2);
			if (List->Entries.Num() == 2)
			{
				TestEqual(TEXT("list entry 0"), List->Entries[0].Id, FString(TEXT("mudcrab")));
				TestEqual(TEXT("list entry 0 level"), List->Entries[0].Level, 1);
				TestEqual(TEXT("list entry 1"), List->Entries[1].Id, FString(TEXT("guar")));
				TestEqual(TEXT("list entry 1 level"), List->Entries[1].Level, 5);
			}
			// The rule of Data/MwLeveled.h over that list: at level 1 only the mudcrab is a candidate, and the
			// chance of the list is what can still leave the cell empty.
			int32 Crabs = 0, None = 0;
			for (int32 I = 0; I < 40; ++I)
			{
				MwLeveled::FRng Rng(MwLeveled::ReferenceSeed(TEXT("2,0"), FString::FromInt(I)));
				const MwLeveled::FPick Pick = MwLeveled::PickFromList(*List, Content, 1, Rng);
				if (Pick.Kind == MwLeveled::EKind::Creature && Pick.Id == TEXT("mudcrab")) { ++Crabs; }
				else if (Pick.Kind == MwLeveled::EKind::None && Pick.Why == TEXT("chance_none")) { ++None; }
			}
			TestTrue(TEXT("the list gives crabs and sometimes nothing"), Crabs > 0 && None > 0);
		}
		TestEqual(TEXT("BodyParts count"), Content.BodyParts.Num(), 1);
		const FMwEsmBodyPart* Body = Content.BodyParts.Find(TEXT("b_n_wood elf_m_head_02"));
		TestTrue(TEXT("body part exists"), Body != nullptr);
		if (Body)
		{
			TestEqual(TEXT("body part"), Body->Part, 3);
			TestEqual(TEXT("body part type"), Body->Type, 0);
			TestEqual(TEXT("body part not playable"), Body->bNotPlayable, true);
			TestEqual(TEXT("body part model"), Body->Model, TEXT("b\\head2.nif"));
		}

		// The races of the content: a later file replaces a race, and a beast race is known as one (step 14).
		TestEqual(TEXT("Races count"), Content.Races.Num(), 1);
		const FMwEsmRace* Race = Content.Races.Find(TEXT("wood elf"));
		if (TestTrue(TEXT("wood elf exists"), Race != nullptr))
		{
			TestEqual(TEXT("race name"), Race->Name, TEXT("Wood Elf the Beast"));
			TestEqual(TEXT("race playable"), Race->bPlayable, true);
			TestEqual(TEXT("race beast"), Race->bBeast, true);
			TestEqual(TEXT("race male height"), Race->HeightMale, 1.1, 1e-6);
			TestEqual(TEXT("race female height"), Race->HeightFemale, 1.05, 1e-6);
			TestEqual(TEXT("race male weight"), Race->WeightMale, 1.2, 1e-6);
			TestEqual(TEXT("race female weight"), Race->WeightFemale, 1.1, 1e-6);
			TestEqual(TEXT("race parts"), Race->Parts.Num(), 0);
		}

		{
			FIntPoint P00(0,0);
			const FMwContentCell* Cell = Content.Exteriors.Find(P00);
			TestTrue(TEXT("exterior 0,0 exists"), Cell != nullptr);
			if (Cell)
			{
				TestEqual(TEXT("exterior name"), Cell->Name, TEXT("Town Plugin"));
				TestEqual(TEXT("exterior header"), Cell->HeaderFile, 1);
				TestEqual(TEXT("exterior refs count"), Cell->Refs.Num(), 3);
				if (Cell->Refs.Num() >= 3)
				{
					TestEqual(TEXT("ref0 file"), Cell->Refs[0].File, 0);
					TestEqual(TEXT("ref0 refnum"), Cell->Refs[0].RefNum, 1u);
					TestEqual(TEXT("ref1 file"), Cell->Refs[1].File, 0);
					TestEqual(TEXT("ref1 refnum"), Cell->Refs[1].RefNum, 3u);
					TestEqual(TEXT("ref2 file"), Cell->Refs[2].File, 1);
					TestEqual(TEXT("ref2 refnum"), Cell->Refs[2].RefNum, 1u);
				}
			}
		}
		{
			FIntPoint P10(1,0);
			const FMwContentCell* Cell = Content.Exteriors.Find(P10);
			TestTrue(TEXT("exterior 1,0 exists"), Cell != nullptr);
			if (Cell && Cell->Refs.Num() >= 2)
			{
				TestEqual(TEXT("1,0 ref0 file"), Cell->Refs[0].File, 0);
				TestEqual(TEXT("1,0 ref0 refnum"), Cell->Refs[0].RefNum, 4u);
				TestEqual(TEXT("1,0 ref1 file"), Cell->Refs[1].File, 0);
				TestEqual(TEXT("1,0 ref1 refnum"), Cell->Refs[1].RefNum, 3u);
				TestTrue(TEXT("moved ref pos"), FMath::IsNearlyEqual(Cell->Refs[1].Ref.Pos.X,30.0f,0.001f) && FMath::IsNearlyEqual(Cell->Refs[1].Ref.Pos.Y,30.0f,0.001f) && FMath::IsNearlyEqual(Cell->Refs[1].Ref.Pos.Z,30.0f,0.001f));
			}
		}

		{
			const FMwContentCell* Cell = Content.Interiors.Find(TEXT("room"));
			TestTrue(TEXT("interior room exists"), Cell != nullptr);
			if (Cell)
			{
				TestEqual(TEXT("interior name"), Cell->Name, TEXT("room"));
				TestEqual(TEXT("interior header"), Cell->HeaderFile, 1);
				TestEqual(TEXT("interior refs count"), Cell->Refs.Num(), 2);
				if (Cell->Refs.Num() >= 2)
				{
					TestEqual(TEXT("int ref0 file"), Cell->Refs[0].File, 0);
					TestEqual(TEXT("int ref0 refnum"), Cell->Refs[0].RefNum, 5u);
					TestEqual(TEXT("int ref1 file"), Cell->Refs[1].File, 1);
					TestEqual(TEXT("int ref1 refnum"), Cell->Refs[1].RefNum, 2u);
				}
			}
		}
	}

	{
		TArray<FString> FilesBad;
		FilesBad.Add(PluginPath);
		FilesBad.Add(MasterPath);
		FMwContent C;
		FString Err;
		bool OkBad = MwLoadContent(FilesBad, C, Err);
		TestFalse(TEXT("Master after plugin fails"), OkBad);
		TestTrue(TEXT("Error contains M.esm"), Err.Contains(TEXT("M.esm")));
	}
	{
		TArray<FString> FilesBad;
		FilesBad.Add(PluginPath);
		FMwContent C;
		FString Err;
		bool OkBad = MwLoadContent(FilesBad, C, Err);
		TestFalse(TEXT("Plugin alone fails"), OkBad);
		TestTrue(TEXT("Error contains M.esm"), Err.Contains(TEXT("M.esm")));
	}
	{
		FString Missing = FPaths::Combine(FixtureDir, TEXT("content/nope.esm"));
		TArray<FString> FilesBad;
		FilesBad.Add(Missing);
		FMwContent C;
		FString Err;
		bool OkBad = MwLoadContent(FilesBad, C, Err);
		TestFalse(TEXT("Missing file fails"), OkBad);
		TestTrue(TEXT("Error contains nope.esm"), Err.Contains(TEXT("nope.esm")));
	}

	/* The explicit reference targets of the scripts (the main-quest gate fix): the ids a script names by
	   `id->Func` are collected casefolded, a quoted id keeps its text, a `;` comment names nothing, a member
	   access is not a reference, and an id no script names is left out. */
	{
		TMap<FString, FString> Sources;
		Sources.Add(TEXT("dagoth_doors"), TEXT(
			"begin dagoth_doors\r\n"
			"if ( gate == 1 )\r\n"
			"  Dagoth_door00->Rotate Z -15\r\n"
			"  Dagoth_door01->Rotate Z 15\r\n"
			"  ; an inert ref in a comment: inert_comment->Rotate Z 90\r\n"
			"  \"Dagoth Quoted Door\"->SetAngle 0\r\n"
			"  Dagoth_Member_Only.Member_Step\r\n"
			"endif\r\n"
			"end"));
		Sources.Add(TEXT("some_other_script"), TEXT(
			"begin some_other_script\r\n"
			"set inert_set_line to 0\r\n"
			"Dagoth_door00->GetAngle Z\r\n"
			"end"));
		TSet<FString> Ids;
		MwCollectScriptReferencedIds(Sources, Ids);
		TestTrue(TEXT("explicit target collected"), Ids.Contains(TEXT("dagoth_door00")));
		TestTrue(TEXT("second explicit target collected"), Ids.Contains(TEXT("dagoth_door01")));
		TestTrue(TEXT("quoted target keeps its text"), Ids.Contains(TEXT("dagoth quoted door")));
		TestTrue(TEXT("casefolded"), !Ids.Contains(TEXT("Dagoth_door00")));
		TestFalse(TEXT("comment names nothing"), Ids.Contains(TEXT("inert_comment")));
		TestFalse(TEXT("member access is not a reference"), Ids.Contains(TEXT("dagoth_member_only")));
		TestFalse(TEXT("set line is not a reference"), Ids.Contains(TEXT("inert_set_line")));
		TestTrue(TEXT("no other ids"), Ids.Num() == 3);
	}
	{
		FString MorrowindPath = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
		if (FPaths::FileExists(MorrowindPath))
		{
			TArray<FString> MorrowindFiles;
			MorrowindFiles.Add(MorrowindPath);
			FMwContent C;
			FString Err;
			bool OkMorrowind = MwLoadContent(MorrowindFiles, C, Err);
			TestTrue(TEXT("Morrowind.esm loads"), OkMorrowind);
		}
	}

	return true;
}
