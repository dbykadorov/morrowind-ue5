#include "World/MwNpcBuilder.h"
#include "Data/MwContent.h"
#include "Data/MwDataFiles.h"
#include "Data/MwEquipment.h"
#include "Data/MwEsmParse.h"
#include "Data/MwLeveled.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"

// Runtime step 19, portion 4: an NPC is built from the parts Data/MwEquipment.h DressNpc chose for it, not from the
// parts of its race. The fixture is written here in full - a person of a race with the skin of its chest and its
// groin, a CLOT shirt that covers the chest, and a pair of pants an inventory line names through a leveled list
// (LEVI), which the seed of the reference rolls. The mesh that comes out of the builder is the shirt's and the
// pants', and the skin of the race is not in it; the same person with an empty bag is built from the skin again,
// under another key.

namespace
{
	// The NIF writer of MwNpcWorldTest: a header, the blocks and the roots, enough for the reader of Data/MwNif.cpp.
	struct FMwNpcDressTestNifWriter
	{
		TArray<uint8> Bytes;
		template <typename T> void Put(T V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), sizeof(T)); }
		void Str(const char* S) { Put<uint32>(FCStringAnsi::Strlen(S)); Bytes.Append(reinterpret_cast<const uint8*>(S), FCStringAnsi::Strlen(S)); }
		void Header(int32 Blocks)
		{
			const char Text[] = "NetImmerse File Format, Version 4.0.0.2\n";
			Bytes.Append(reinterpret_cast<const uint8*>(Text), sizeof(Text) - 1);
			Put<uint32>(0x4000002);
			Put<uint32>(Blocks);
		}
		void Roots() { Put<uint32>(1); Put<int32>(0); }
		void Object(const char* Type, const char* Name, uint16 Flags, FVector3f Translation)
		{
			Str(Type); Str(Name);
			Put<int32>(-1); Put<int32>(-1); // no extra data, no controller
			Put<uint16>(Flags);
			Put(Translation.X); Put(Translation.Y); Put(Translation.Z);
			const float Rot[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};
			for (float R : Rot) { Put(R); }
			Put(1.f);
			Put(0.f); Put(0.f); Put(0.f); // velocity
			Put<uint32>(0); // no properties
			Put<uint32>(1); Put<int32>(0); // a bound sphere follows
			Put(0.f); Put(0.f); Put(0.f); Put(100.f);
		}
		void Node(const char* Type, const char* Name, FVector3f Translation, TArray<int32> Children)
		{
			Object(Type, Name, 0, Translation);
			Put<uint32>(Children.Num());
			for (int32 Child : Children) { Put(Child); }
			Put<uint32>(0); // no effects
		}
	};

	// The skeleton: a root and the three bones the parts of the fixture hang on.
	TArray<uint8> MwNpcDressTestSkeleton()
	{
		FMwNpcDressTestNifWriter W;
		W.Header(4);
		W.Node("NiNode", "Root", FVector3f(0.0f, 0.0f, 0.0f), {1, 2, 3});
		W.Node("NiNode", "Head", FVector3f(0.0f, 0.0f, 100.0f), {});
		W.Node("NiNode", "Chest", FVector3f(0.0f, 0.0f, 80.0f), {});
		W.Node("NiNode", "Groin", FVector3f(0.0f, 0.0f, 50.0f), {});
		W.Roots();
		return W.Bytes;
	}

	// One part: a root and a shape of `Verts` vertices and `Verts / 3` triangles, without a skin, so it hangs
	// whole on the bone of its part type. The vertex count is how the test tells one part from another: the shirt
	// and the pants of the fixture have counts the skin of the race does not.
	TArray<uint8> MwNpcDressTestPart(int32 Verts)
	{
		FMwNpcDressTestNifWriter W;
		W.Header(3);
		W.Node("NiNode", "Root", FVector3f(0.0f, 0.0f, 0.0f), {1});
		W.Object("NiTriShape", "Tri Part", 0, FVector3f(0.0f, 0.0f, 0.0f));
		W.Put<int32>(2); W.Put<int32>(-1);
		W.Str("NiTriShapeData");
		W.Put<uint16>(Verts);
		W.Put<uint32>(1); for (int32 I = 0; I < Verts * 3; ++I) { W.Put(float(I)); }
		W.Put<uint32>(1); for (int32 I = 0; I < Verts; ++I) { W.Put(0.f); W.Put(0.f); W.Put(1.f); }
		W.Put(0.f); W.Put(0.f); W.Put(0.f); W.Put(5.f);
		W.Put<uint32>(1); for (int32 I = 0; I < Verts * 4; ++I) { W.Put(0.5f); }
		W.Put<uint16>(1); W.Put<uint32>(1); for (int32 I = 0; I < Verts * 2; ++I) { W.Put(float(I) / 10.f); }
		W.Put<uint16>(Verts / 3); W.Put<uint32>(Verts);
		for (int32 I = 0; I < Verts; ++I) { W.Put<uint16>(I); }
		W.Put<uint16>(0);
		W.Roots();
		return W.Bytes;
	}

	// The Data Files of the test: the skeleton and the five parts, under Saved.
	FString MwNpcDressTestDataFiles(FString& Error)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MwNpcDressTest"), TEXT("data")));
		IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes/b")), true);
		IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes/c")), true);
		struct FFile { const TCHAR* Path; TArray<uint8> Bytes; };
		const FFile Files[] = {
			{TEXT("meshes/base_anim.nif"), MwNpcDressTestSkeleton()},
			{TEXT("meshes/b/head.nif"), MwNpcDressTestPart(3)},
			{TEXT("meshes/b/chest.nif"), MwNpcDressTestPart(3)},
			{TEXT("meshes/b/groin.nif"), MwNpcDressTestPart(3)},
			{TEXT("meshes/c/shirt.nif"), MwNpcDressTestPart(6)},
			{TEXT("meshes/c/pants.nif"), MwNpcDressTestPart(9)},
		};
		for (const FFile& File : Files)
		{
			if (!FFileHelper::SaveArrayToFile(File.Bytes, *(Dir / File.Path)))
			{
				Error = FString::Printf(TEXT("%s was not written"), File.Path);
				return FString();
			}
		}
		return Dir;
	}

	// One BODY record of the fixture: its id, the part of the body it covers (the number of loadarmo.hpp and
	// MwBodies.h), its kind (0 skin, 1 clothing) and its model.
	FMwEsmBodyPart MwNpcDressTestBody(const FString& Id, int32 Part, int32 Type, const FString& Model)
	{
		FMwEsmBodyPart Body;
		Body.Id = Id;
		Body.Model = Model;
		Body.Race = TEXT("Wood Elf");
		Body.Part = Part;
		Body.Type = Type;
		return Body;
	}

	// One CLOT record: its id, its CTDT type (0 pants, 2 shirt of loadclot.hpp), its value and the one part
	// reference it carries for a male NPC.
	FMwEsmWearable MwNpcDressTestClothing(const FString& Id, int32 Type, double Value, int32 Part, const FString& Body)
	{
		FMwEsmWearable Item;
		Item.Record = TEXT("CLOT");
		Item.bArmor = false;
		Item.Id = Id;
		Item.Name = Id;
		Item.Model = TEXT("c\\shirt.nif");
		Item.Type = Type;
		Item.Value = Value;
		FMwEsmPartRef Ref;
		Ref.Part = Part;
		Ref.Male = Body;
		Item.Parts.Add(Ref);
		return Item;
	}

	// The part of the dress that draws that part type, null when nothing does.
	const MwBodies::FPart* MwNpcDressTestPartOf(const MwEquipment::FDress& Dress, const FString& Type)
	{
		for (const MwBodies::FPart& Part : Dress.Parts)
		{
			if (Part.Type == Type)
			{
				return &Part;
			}
		}
		return nullptr;
	}

	// One build through the builder: the model of that NPC, or null with the reason in Error.
	const FMwNpcModel* MwNpcDressTestBuild(UMwNpcBuilder* Builder, const FMwEsmNpc& Npc, const FMwEsmRace& Race,
										   TConstArrayView<FMwEsmBodyPart> Bodies, const MwEquipment::FDress& Dress,
										   UObject* Outer, FString& Error)
	{
		const FString Key = Builder->Request(Npc, &Race, Bodies, Dress, Outer);
		UMwNpcBuilder::FStepInfo Info;
		for (int32 Step = 0; Step < 400; ++Step)
		{
			Builder->Step(50.0, Info, 0, 0, 0);
			MwProcessGameThreadTasks();
			if (const FMwNpcModel* Model = Builder->Find(Key))
			{
				return Model;
			}
			if (Builder->Failed(Key, Error))
			{
				return nullptr;
			}
			FPlatformProcess::Sleep(0.001f);
		}
		Error = TEXT("the build never finished");
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNpcDressTest, "MorrowindUE.World.NpcDress", MW_TEST_FLAGS)

bool FMwNpcDressTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	FString Error;
	const FString DataDir = MwNpcDressTestDataFiles(Error);
	if (DataDir.IsEmpty())
	{
		AddError(Error);
		return false;
	}
	TSharedPtr<FMwDataFiles> Files = MakeShared<FMwDataFiles>();
	if (!TestTrue(TEXT("Data Files open"), Files->Open(DataDir, {}, Error)))
	{
		return false;
	}

	// The records: the skin of a Wood Elf (chest, groin, head), a shirt that covers the chest, and pants an
	// inventory line names through a leveled list. The part numbers are those of loadarmo.hpp: 0 head, 3 chest,
	// 4 groin.
	FMwContent Content;
	const FMwEsmBodyPart Bodies[] = {
		MwNpcDressTestBody(TEXT("race_head"), 0, 0, TEXT("b\\head.nif")),
		MwNpcDressTestBody(TEXT("race_chest"), 3, 0, TEXT("b\\chest.nif")),
		MwNpcDressTestBody(TEXT("race_groin"), 4, 0, TEXT("b\\groin.nif")),
		MwNpcDressTestBody(TEXT("shirt_body"), 3, 1, TEXT("c\\shirt.nif")),
		MwNpcDressTestBody(TEXT("pants_body"), 4, 1, TEXT("c\\pants.nif")),
	};
	for (const FMwEsmBodyPart& Body : Bodies)
	{
		Content.BodyParts.Add(Body.Id.ToLower(), Body);
	}
	Content.Wearables.Add(TEXT("test_shirt"),
		MwNpcDressTestClothing(TEXT("test_shirt"), 2, 5.0, 3, TEXT("shirt_body")));
	Content.Wearables.Add(TEXT("test_pants"),
		MwNpcDressTestClothing(TEXT("test_pants"), 0, 7.0, 4, TEXT("pants_body")));
	// The leveled list of the pants: one entry of level 1, no chance to name nothing, no Each and no AllLevels
	// (the DATA flags of loadlevlist.hpp), so a player of level 1 always draws that one item.
	FMwEsmLeveledItem List;
	List.Id = TEXT("test_levi_pants");
	List.Flags = 0;
	List.ChanceNone = 0;
	List.Entries.Add({TEXT("test_pants"), 1});
	Content.LeveledItems.Add(List.Id.ToLower(), List);
	Content.Objects.Add(List.Id.ToLower(), FMwContentObject{TEXT("LEVI"), FString()});
	Content.Objects.Add(TEXT("test_pants"), FMwContentObject{TEXT("CLOT"), TEXT("c\\pants.nif")});

	TArray<FMwEsmBodyPart> BodyRecords;
	for (const FMwEsmBodyPart& Body : Bodies)
	{
		BodyRecords.Add(Body);
	}

	FMwEsmRace Race;
	Race.Id = TEXT("Wood Elf");
	FMwEsmNpc Npc;
	Npc.Id = TEXT("dressed");
	Npc.Name = TEXT("Dressed");
	Npc.Race = TEXT("Wood Elf");
	Npc.Head = TEXT("race_head");
	Npc.Inventory.Add({1, TEXT("test_shirt")});
	Npc.Inventory.Add({1, TEXT("test_levi_pants")});

	// The rule: what the reference wears, and the parts those items draw. The seed is the one of a reference of a
	// cell (MwLeveled::ReferenceSeed), so the leveled line of the inventory rolls the same way every load.
	const uint64 Seed = MwLeveled::ReferenceSeed(TEXT("12,-7"), TEXT("00000123"));
	const MwEquipment::FDress Dress = MwEquipment::DressNpc(Npc, Content, BodyRecords, Seed);
	TestEqual(TEXT("no part reference is missing a BODY record"), Dress.Missing, 0);
	TestEqual(TEXT("two items are worn"), Dress.Worn.Num(), 2);
	if (Dress.Worn.Num() == 2)
	{
		// The leveled line stands for the pants, and the slots read in the order updateParts walks them.
		TestEqual(TEXT("what the reference wears"), FString::Join(Dress.Worn, TEXT(",")),
			FString(TEXT("shirt=test_shirt,pants=test_pants")));
	}
	const MwBodies::FPart* Chest = MwNpcDressTestPartOf(Dress, TEXT("Cuirass"));
	const MwBodies::FPart* Groin = MwNpcDressTestPartOf(Dress, TEXT("Groin"));
	const MwBodies::FPart* Head = MwNpcDressTestPartOf(Dress, TEXT("Head"));
	if (!TestTrue(TEXT("the chest and the groin are drawn"), Chest != nullptr && Groin != nullptr)
		|| !TestNotNull(TEXT("the head is drawn"), Head))
	{
		return false;
	}
	TestEqual(TEXT("the chest is the shirt's, not the skin"), Chest->Body, FString(TEXT("shirt_body")));
	TestEqual(TEXT("the shirt model"), Chest->Model, FString(TEXT("meshes/c/shirt.nif")));
	TestEqual(TEXT("the shirt hangs on the chest bone"), Chest->Bone, FString(TEXT("Chest")));
	TestEqual(TEXT("the groin is the pants'"), Groin->Body, FString(TEXT("pants_body")));
	TestEqual(TEXT("the head is still the head of the record"), Head->Body, FString(TEXT("race_head")));
	TestEqual(TEXT("three parts draw the person"), Dress.Parts.Num(), 3);

	// The same person with nothing to wear: the skin of the race again, and another model key.
	FMwEsmNpc Bare;
	Bare.Id = TEXT("bare");
	Bare.Race = TEXT("Wood Elf");
	Bare.Head = TEXT("race_head");
	const MwEquipment::FDress BareDress = MwEquipment::DressNpc(Bare, Content, BodyRecords, Seed);
	TestEqual(TEXT("the bare person wears nothing"), BareDress.Worn.Num(), 0);
	const MwBodies::FPart* BareChest = MwNpcDressTestPartOf(BareDress, TEXT("Cuirass"));
	if (!TestNotNull(TEXT("the bare chest is drawn"), BareChest))
	{
		return false;
	}
	TestEqual(TEXT("the bare chest is the skin of the race"), BareChest->Body, FString(TEXT("race_chest")));

	UMwNpcBuilder* Builder = NewObject<UMwNpcBuilder>(GetTransientPackage());
	Builder->AddToRoot();
	if (!TestTrue(TEXT("the builder starts"), Builder->Initialize(Files, Error)))
	{
		Builder->RemoveFromRoot();
		AddError(Error);
		return false;
	}
	const FString DressedKey = Builder->KeyOf(Npc, &Race, BodyRecords, Dress);
	const FString BareKey = Builder->KeyOf(Bare, &Race, BodyRecords, BareDress);
	TestFalse(TEXT("the worn parts are part of the model key"), DressedKey == BareKey);

	const FMwNpcModel* Model = MwNpcDressTestBuild(Builder, Npc, Race, BodyRecords, Dress, TestWorld.World, Error);
	if (!TestNotNull(TEXT("the dressed person is built"), Model))
	{
		Builder->RemoveFromRoot();
		AddError(Error);
		return false;
	}
	// The mesh: the head of the record and the two clothes, and not the skin of the race. The vertex counts of the
	// fixture parts say which of them went in: 3 for the head, 6 for the shirt, 9 for the pants, 3 for each skin.
	TestEqual(TEXT("three parts were placed"), Model->Parts, 3);
	TestEqual(TEXT("the mesh is the shirt and the pants, not the skin"), Model->Vertices, 3 + 6 + 9);
	TestEqual(TEXT("the model names what it wears"), Model->Worn, FString(TEXT("shirt=test_shirt,pants=test_pants")));
	if (TestNotNull(TEXT("a skeletal mesh was built"), Model->Mesh.Get()))
	{
		// Root, Head, Chest and Groin: the bones of the skeleton the parts were placed on.
		TestEqual(TEXT("four bones"), Model->Mesh->GetRefSkeleton().GetNum(), 4);
	}

	const FMwNpcModel* BareModel = MwNpcDressTestBuild(Builder, Bare, Race, BodyRecords, BareDress, TestWorld.World, Error);
	if (!TestNotNull(TEXT("the bare person is built"), BareModel))
	{
		Builder->RemoveFromRoot();
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the bare mesh is the skin of the race"), BareModel->Vertices, 3 + 3 + 3);
	Builder->RemoveFromRoot();
	return true;
}
