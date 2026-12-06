#include "World/MwCell.h"
#include "World/MwCreatureComponent.h"
#include "World/MwNpcComponent.h"
#include "World/MwWorldSubsystem.h"
#include "Components/BoxComponent.h"
#include "Data/MwActorBox.h"
#include "Data/MwBodies.h"
#include "Data/MwCachePaths.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"

// Runtime step 15: a cell document with creature references puts creatures in the world, and a box to walk into
// under every actor. The fixture cell 2,0 (tests/fixtures/runtime/content/M.esm) holds three actors: Fargoth, a
// mudcrab reference of its own at scale 2, and a reference to the leveled list ex_crab_lev+0, which at the level of
// a new game draws the mudcrab of the file (Data/MwLeveled.h, checked against Python in MwLeveledTest). The NIFs
// are written here: a skeleton and a body part for the person, and one creature model carrying a NiBoxBV - the box
// of Data/MwActorBox.h, in Morrowind units, which the collider of the actor is made of.

namespace
{
	// The box the creature model carries, in Morrowind units: half x and y 10 apart, so actor.cpp:62 does not
	// accept the setting and the creature gets a box that turns with it (43 of the 51 models of Morrowind.esm do).
	const FVector CreatureBoxCenter(0.0, 0.0, 50.0);
	const FVector CreatureBoxHalf(20.0, 30.0, 50.0);
	// The box of the person's skeleton: centred and square, so it follows the setting and stays aligned (the three
	// skeletons of Morrowind.esm are like this).
	const FVector SkeletonBoxCenter(0.0, 0.0, 60.0);
	const FVector SkeletonBoxHalf(20.0, 20.0, 60.0);

	// Writes the NIFs the test reads: the same blocks MwNifTest and MwNpcWorldTest write, with an optional NiBoxBV on
	// an object (kind, centre, the three axes, the half sizes) - what Data/MwActorBox.h reads.
	struct FMwCreatureTestNifWriter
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
		void Roots(int32 Count = 1) { Put<uint32>(Count); for (int32 I = 0; I < Count; ++I) { Put<int32>(I); } }
		// The start of a block of an NiAVObject: its type, its name and its links, its flags and its own transform,
		// its properties and its bound (a NiBoxBV when BoxHalf is not zero, a NiSphereBV otherwise).
		void Object(const char* Type, const char* Name, uint16 Flags, FVector BoxCenter, FVector BoxHalf)
		{
			Str(Type); Str(Name);
			Put<int32>(-1); Put<int32>(-1); // no extra data, no controller
			Put<uint16>(Flags);
			Put(0.f); Put(0.f); Put(0.f);
			const float Rot[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};
			for (float R : Rot) { Put(R); }
			Put(1.f);
			Put(0.f); Put(0.f); Put(0.f); // velocity
			Put<uint32>(0); // no properties
			if (BoxHalf.IsZero())
			{
				Put<uint32>(1); Put<int32>(0); // a bound sphere follows
				Put(0.f); Put(0.f); Put(0.f); Put(100.f);
				return;
			}
			Put<uint32>(1); Put<int32>(1);
			Put((float)BoxCenter.X); Put((float)BoxCenter.Y); Put((float)BoxCenter.Z);
			const float Axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
			for (float A : Axes) { Put(A); }
			Put((float)BoxHalf.X); Put((float)BoxHalf.Y); Put((float)BoxHalf.Z);
		}
		void Node(const char* Type, const char* Name, TArray<int32> Children, FVector BoxCenter = FVector::ZeroVector,
			FVector BoxHalf = FVector::ZeroVector)
		{
			Object(Type, Name, 0x0002, BoxCenter, BoxHalf); // the flags a box node of Morrowind.esm carries
			Put<uint32>(Children.Num());
			for (int32 Child : Children) { Put(Child); }
			Put<uint32>(0); // no effects
		}
		// One shape of three vertices and one triangle, without a skin, with its data in the block after it.
		void Shape(int32 DataBlock)
		{
			Object("NiTriShape", "Tri Body", 0, FVector::ZeroVector, FVector::ZeroVector);
			Put<int32>(DataBlock); Put<int32>(-1);
		}
		void ShapeData()
		{
			Str("NiTriShapeData");
			Put<uint16>(3);
			Put<uint32>(1); for (int32 I = 0; I < 9; ++I) { Put(float(I)); }
			Put<uint32>(1); for (int32 I = 0; I < 3; ++I) { Put(0.f); Put(0.f); Put(1.f); }
			Put(0.f); Put(0.f); Put(0.f); Put(5.f);
			Put<uint32>(1); for (int32 I = 0; I < 12; ++I) { Put(0.5f); }
			Put<uint16>(1); Put<uint32>(1); for (int32 I = 0; I < 6; ++I) { Put(float(I) / 10.f); }
			Put<uint16>(1); Put<uint32>(3); Put<uint16>(0); Put<uint16>(2); Put<uint16>(1);
			Put<uint16>(0);
		}
	};

	// The creature model: a node that carries the NiBoxBV and the one shape of the creature, which is its own
	// skeleton (MwNifToSkinned).
	TArray<uint8> MwCreatureTestModel(const FVector& BoxCenter, const FVector& BoxHalf)
	{
		FMwCreatureTestNifWriter W;
		W.Header(3);
		W.Node("NiNode", "Bounding Box", {1}, BoxCenter, BoxHalf);
		W.Shape(2);
		W.ShapeData();
		W.Roots();
		return W.Bytes;
	}

	// The skeleton of a person: a root that carries the NiBoxBV of the skeleton and the bone the part hangs on.
	TArray<uint8> MwCreatureTestSkeleton(const FVector& BoxCenter, const FVector& BoxHalf)
	{
		FMwCreatureTestNifWriter W;
		W.Header(2);
		W.Node("NiNode", "Root", {1}, BoxCenter, BoxHalf);
		W.Node("NiNode", "Head", {});
		W.Roots();
		return W.Bytes;
	}

	// A part of the person: one shape, no skin, so it hangs whole on the bone of its part type.
	TArray<uint8> MwCreatureTestPart()
	{
		FMwCreatureTestNifWriter W;
		W.Header(3);
		W.Node("NiNode", "Root", {1});
		W.Shape(2);
		W.ShapeData();
		W.Roots();
		return W.Bytes;
	}

	// The Data Files of the test: the creature model and the two NIFs the person is built from, under Saved.
	FString MwCreatureTestDataFiles(FString& Error)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(),
			TEXT("MwCreatureTest"), TEXT("data")));
		IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes/r")), true);
		IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes/b")), true);
		if (!FFileHelper::SaveArrayToFile(MwCreatureTestModel(CreatureBoxCenter, CreatureBoxHalf),
			*(Dir / TEXT("meshes/r/crab.nif"))))
		{
			Error = TEXT("the creature NIF was not written");
			return FString();
		}
		if (!FFileHelper::SaveArrayToFile(MwCreatureTestSkeleton(SkeletonBoxCenter, SkeletonBoxHalf),
			*(Dir / TEXT("meshes/base_anim.nif"))))
		{
			Error = TEXT("the skeleton NIF was not written");
			return FString();
		}
		if (!FFileHelper::SaveArrayToFile(MwCreatureTestPart(), *(Dir / TEXT("meshes/b/head.nif"))))
		{
			Error = TEXT("the part NIF was not written");
			return FString();
		}
		return Dir;
	}

	// The half sizes a collider of the model has at the scale of one reference, in UE cm.
	FVector MwCreatureTestExtent(const FVector& Half, const FVector& Scale)
	{
		return Half * Scale * MwCoords::UnitsToCm;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCreatureWorldTest, "MorrowindUE.World.Creatures", MW_TEST_FLAGS)

bool FMwCreatureWorldTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	if (!TestNotNull(TEXT("subsystem in a game world"), Loader))
	{
		return false;
	}
	FString Error;
	const FString DataDir = MwCreatureTestDataFiles(Error);
	if (DataDir.IsEmpty())
	{
		AddError(Error.IsEmpty() ? TEXT("the Data Files of the test were not written") : Error);
		return false;
	}
	TSharedPtr<FMwDataFiles> Files = MakeShared<FMwDataFiles>();
	if (!TestTrue(TEXT("Data Files open"), Files->Open(DataDir, {}, Error)))
	{
		return false;
	}
	FMwContent Content;
	FString ContentError;
	if (!TestTrue(TEXT("content of the fixture"), MwLoadContent({FPaths::Combine(MwTest::FixtureDir(), TEXT("content/M.esm"))}, Content, ContentError)))
	{
		return false;
	}
	const TSharedRef<const FMwContent> Shared = MakeShared<const FMwContent>(MoveTemp(Content));

	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	Paths.bCellsFromEsm = true;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {}, {}, Error, Shared));
	Loader->SetDataFiles(Files);

	Loader->RequestCell(FIntPoint(2, 0));
	// The queue of the actors during play: one of them may get its component in a frame
	// (mw.Load.NpcPerFrame), so the three actors of the cell arrive over several frames. The same limit stays for an
	// island cell behind a loading screen; only the actors of an interior are built without it (Pump).
	int32 PlaySteps = 0, PlayMaxShown = 0;
	for (; PlaySteps < 2000 && !Loader->IsIdle(); ++PlaySteps)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
		PlayMaxShown = FMath::Max(PlayMaxShown, Loader->NpcShownLastFrame());
	}
	TestTrue(TEXT("idle: the actors of the cell are built"), Loader->IsIdle());
	TestEqual(TEXT("one actor gets its component per frame while cells stream during play"), PlayMaxShown, 1);

	const FMwLoadStats& Stats = Loader->GetStats();
	TestEqual(TEXT("cells ready"), Stats.CellsReady, 1);
	TestEqual(TEXT("one person of the cell"), Stats.Npcs, 1);
	TestEqual(TEXT("one person shown"), Stats.NpcsBuilt, 1);
	// The two creature references: the CREA one and the leveled one, which draws the mudcrab of the file.
	TestEqual(TEXT("two creatures of the cell"), Stats.Creatures, 2);
	TestEqual(TEXT("both creatures shown"), Stats.CreaturesBuilt, 2);
	TestEqual(TEXT("no creature failed"), Stats.CreaturesFailed, 0);
	TestEqual(TEXT("the leveled reference drew a creature"), Stats.LeveledNone, 0);
	// Runtime step 15: every actor reference of the cell stands in the npcs or the creatures list of its document,
	// so none of them is a skipped actor any more.
	TestEqual(TEXT("no actor is skipped"), Stats.Skipped.FindRef(TEXT("actor")), 0);

	AMwCell* Cell = Loader->FindCell(FIntPoint(2, 0));
	if (!TestNotNull(TEXT("cell 2,0"), Cell))
	{
		return false;
	}
	TArray<UMwCreatureComponent*> Creatures;
	Cell->GetComponents(Creatures);
	if (!TestEqual(TEXT("one component per creature"), Creatures.Num(), 2))
	{
		return false;
	}
	// The model of a creature is its own skeleton: both references name the mudcrab, so they share one model.
	const UMwCreatureComponent* Direct = nullptr;
	const UMwCreatureComponent* Leveled = nullptr;
	for (UMwCreatureComponent* Creature : Creatures)
	{
		if (Creature->ListId.IsEmpty())
		{
			Direct = Creature;
		}
		else
		{
			Leveled = Creature;
		}
	}
	if (!TestNotNull(TEXT("the creature of the CREA reference"), Direct) ||
		!TestNotNull(TEXT("the creature of the leveled reference"), Leveled))
	{
		return false;
	}
	TestEqual(TEXT("the record behind the direct reference"), Direct->BaseId, FString(TEXT("mudcrab")));
	TestEqual(TEXT("the list the leveled reference named"), Leveled->ListId, FString(TEXT("ex_crab_lev+0")));
	TestEqual(TEXT("and the creature it drew"), Leveled->BaseId, FString(TEXT("mudcrab")));
	TestEqual(TEXT("the model of the CREA record"), Direct->Model, FString(TEXT("meshes/r/crab.nif")));
	TestEqual(TEXT("one model for both references"), Direct->ModelKey, Leveled->ModelKey);
	TestEqual(TEXT("the mesh of the model was built"), Direct->GetNumMaterials(), 1);
	// Both actors are ray tracing primitives (World/MwCell.cpp): step 15 took them out over the hitches of a fly-over,
	// the acceptance of that step showed the hitches do not depend on the flag (3, 3 and 1 hitches out against 1, 2 and
	// 1 in), and the owner asked for the actors back in the lighting (runtime step 16, decision 3).
	TestTrue(TEXT("the creature is visible in ray tracing"), Direct->bVisibleInRayTracing);
	TestTrue(TEXT("and the creature of the list"), Leveled->bVisibleInRayTracing);

	// Where the references put them, and the scale of the reference (a creature has no scale of its own).
	const FVector DirectAt = MwCoords::ToUePosition(FVector(9.0, 9.0, 9.0));
	const FVector LeveledAt = MwCoords::ToUePosition(FVector(11.0, 12.0, 13.0));
	TestTrue(TEXT("the place of the CREA reference"), Direct->GetComponentLocation().Equals(DirectAt, 1e-3));
	TestTrue(TEXT("the place of the leveled reference"), Leveled->GetComponentLocation().Equals(LeveledAt, 1e-3));
	TestTrue(TEXT("the scale of the CREA reference"), Direct->GetComponentScale().Equals(FVector(2.0), 1e-4));
	TestTrue(TEXT("the leveled reference has no scale of its own"), Leveled->GetComponentScale().Equals(FVector(1.0), 1e-4));

	// The colliders: one box per creature, of the NiBoxBV of the model at the scale of the reference. The box of
	// this model is not square, so it turns with the actor (actor.cpp:61-88).
	const UBoxComponent* DirectBox = Direct->Collider.Get();
	const UBoxComponent* LeveledBox = Leveled->Collider.Get();
	if (!TestNotNull(TEXT("a collider for the creature of its own"), DirectBox) ||
		!TestNotNull(TEXT("a collider for the creature of the list"), LeveledBox))
	{
		return false;
	}
	TestEqual(TEXT("the box of the model at the scale of the reference"),
		DirectBox->GetScaledBoxExtent(), MwCreatureTestExtent(CreatureBoxHalf, FVector(2.0)), 1e-3f);
	TestEqual(TEXT("the box of the model at scale 1"),
		LeveledBox->GetScaledBoxExtent(), MwCreatureTestExtent(CreatureBoxHalf, FVector(1.0)), 1e-3f);
	// The centre offset turns with the box, as it does in actor.cpp (getScaledMeshTranslation).
	const FQuat LeveledRotation = MwCoords::ToUeRotation(FVector(0.0, 0.0, 45.0));
	TestTrue(TEXT("the box turns with the actor"), LeveledBox->GetComponentQuat().Equals(LeveledRotation, 1e-4));
	const FVector WantLeveledBoxAt = LeveledAt + LeveledRotation.RotateVector(CreatureBoxCenter * MwCoords::UnitsToCm);
	TestTrue(TEXT("the centre of the box"), LeveledBox->GetComponentLocation().Equals(WantLeveledBoxAt, 1e-3));
	TestEqual(TEXT("the collider blocks the pawn"),
		LeveledBox->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
	// Runtime step 22: the box answers the look ray too, which is how the HUD knows who the player looks at
	// (Game/MwDoorLook.cpp); the skeletal component under it still does not collide at all.
	TestEqual(TEXT("and the look ray of the pawn"), LeveledBox->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("with no body to simulate"), LeveledBox->IsSimulatingPhysics(), false);
	TestEqual(TEXT("the skeletal component itself does not collide"),
		Leveled->GetCollisionEnabled(), ECollisionEnabled::NoCollision);

	// The person of the cell has a box too: the skeleton's, scaled by the race over the reference, and it does not
	// turn with the actor (the skeleton's box is square and centred, so actor.cpp takes the setting: Aabb).
	TArray<UMwNpcComponent*> People;
	Cell->GetComponents(People);
	if (!TestEqual(TEXT("one component for the person"), People.Num(), 1))
	{
		return false;
	}
	UMwNpcComponent* Npc = People[0];
	const FMwEsmNpc* Fargoth = Shared->Npcs.Find(TEXT("fargoth"));
	const FMwEsmRace* WoodElf = Shared->Races.Find(TEXT("wood elf"));
	if (!TestNotNull(TEXT("the NPC_ record of the fixture"), Fargoth) ||
		!TestNotNull(TEXT("the race of the fixture"), WoodElf))
	{
		return false;
	}
	const FVector NpcScale = MwBodies::NpcScale(WoodElf, false, 1.25);
	const UBoxComponent* NpcBox = Npc->Collider.Get();
	if (TestNotNull(TEXT("a collider for the person"), NpcBox))
	{
		TestEqual(TEXT("the box of the skeleton at the scale of the race"), NpcBox->GetScaledBoxExtent(),
			MwCreatureTestExtent(SkeletonBoxHalf, NpcScale), 1e-3f);
		TestTrue(TEXT("an aligned box does not turn with the actor"),
			NpcBox->GetComponentQuat().Equals(FQuat::Identity, 1e-4));
		TestFalse(TEXT("the person is turned, the box is not"),
			Npc->GetComponentQuat().Equals(FQuat::Identity, 1e-4));
	}

	// The actors and their boxes go with the cell.
	TWeakObjectPtr<UMwCreatureComponent> WeakCreature = const_cast<UMwCreatureComponent*>(Direct);
	TWeakObjectPtr<UBoxComponent> WeakBox = const_cast<UBoxComponent*>(DirectBox);
	Loader->UnloadCell(FIntPoint(2, 0));
	for (int32 Step = 0; Step < 200 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
	}
	TestNull(TEXT("the cell is gone"), Loader->FindCell(FIntPoint(2, 0)));
	TestFalse(TEXT("the creature went with it"), WeakCreature.IsValid());
	TestFalse(TEXT("and its box with it"), WeakBox.IsValid());

	// The same cell again while the loading screen is up (SetStartupMode is what AMwGameMode sets for the whole time a
	// travel waits for its cells). The queue lifts its per-frame limits for the actors of an interior only: the cell
	// here is an island one, so its people still arrive one per frame - the frames of the fly-over start there, and a
	// burst of skinned components in one of them is a hitch on the render thread.
	Loader->SetStartupMode(true);
	Loader->RequestCell(FIntPoint(2, 0));
	int32 StartupSteps = 0, StartupMaxShown = 0;
	for (; StartupSteps < 2000 && !Loader->IsIdle(); ++StartupSteps)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
		StartupMaxShown = FMath::Max(StartupMaxShown, Loader->NpcShownLastFrame());
	}
	Loader->SetStartupMode(false);
	TestTrue(TEXT("idle again: the actors of the cell are built"), Loader->IsIdle());
	AMwCell* Again = Loader->FindCell(FIntPoint(2, 0));
	if (TestNotNull(TEXT("the cell is loaded again"), Again))
	{
		TArray<UMwNpcComponent*> AgainPeople;
		TArray<UMwCreatureComponent*> AgainCreatures;
		Again->GetComponents(AgainPeople);
		Again->GetComponents(AgainCreatures);
		TestEqual(TEXT("the person of the cell again"), AgainPeople.Num(), 1);
		TestEqual(TEXT("the two creatures of the cell again"), AgainCreatures.Num(), 2);
		TestTrue(TEXT("and again in ray tracing"), AgainPeople.Num() > 0 && AgainPeople[0]->bVisibleInRayTracing);
	}
	TestEqual(TEXT("an island cell keeps its one actor per frame behind the loading screen"), StartupMaxShown, 1);
	return true;
}
