#include "World/MwCell.h"
#include "World/MwNpcComponent.h"
#include "World/MwWorldSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/MwBodies.h"
#include "Data/MwCachePaths.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/RotationMatrix.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"

// Runtime step 14: a cell document with NPC_ references puts a person in the world. The fixture content (tests/
// runtime_fixtures.py) has a cell of its own for the actors - Fargoth, a Wood Elf of 1.25 reference scale, and a
// mudcrab - and the two NIFs Fargoth is built from are written here: a skeleton of two nodes and a part of one
// shape. The test asks for that cell and looks for the component, its place, its scale and its mesh.

namespace
{
	// The NIF writer of MwNifTest: a header, the blocks and the roots, enough for the reader of Data/MwNif.cpp.
	struct FMwNpcTestNifWriter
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
		// The start of a block of an NiAVObject: its type, its name and its links, its flags and its own transform,
		// its properties and its bound sphere (the order ReadAVObject reads).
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

	// The skeleton: a root and the bone the part hangs on. Every node of the skeleton NIF is a bone.
	TArray<uint8> MwNpcTestSkeleton()
	{
		FMwNpcTestNifWriter W;
		W.Header(2);
		W.Node("NiNode", "Root", FVector3f(0.0f, 0.0f, 0.0f), {1});
		W.Node("NiNode", "Head", FVector3f(0.0f, 0.0f, 100.0f), {});
		W.Roots();
		return W.Bytes;
	}

	// The part: one shape of three vertices, without a skin, so it hangs whole on the bone of its part type.
	TArray<uint8> MwNpcTestPart()
	{
		FMwNpcTestNifWriter W;
		W.Header(3);
		W.Node("NiNode", "Root", FVector3f(0.0f, 0.0f, 0.0f), {1});
		// 1: the shape: its data is block 2 and it has no skin. Flags 0: a shape that is shown (bit 0 hides it).
		W.Object("NiTriShape", "Tri Head", 0, FVector3f(0.0f, 0.0f, 0.0f));
		W.Put<int32>(2); W.Put<int32>(-1);
		// 2: its data: three vertices, their normals, one uv set and one triangle
		W.Str("NiTriShapeData");
		W.Put<uint16>(3);
		W.Put<uint32>(1); for (int32 I = 0; I < 9; ++I) { W.Put(float(I)); }
		W.Put<uint32>(1); for (int32 I = 0; I < 3; ++I) { W.Put(0.f); W.Put(0.f); W.Put(1.f); }
		W.Put(0.f); W.Put(0.f); W.Put(0.f); W.Put(5.f);
		W.Put<uint32>(1); for (int32 I = 0; I < 12; ++I) { W.Put(0.5f); }
		W.Put<uint16>(1); W.Put<uint32>(1); for (int32 I = 0; I < 6; ++I) { W.Put(float(I) / 10.f); }
		W.Put<uint16>(1); W.Put<uint32>(3); W.Put<uint16>(0); W.Put<uint16>(2); W.Put<uint16>(1);
		W.Put<uint16>(0);
		W.Roots();
		return W.Bytes;
	}

	// The Data Files of the test: the skeleton and the part the fixture NPC is built from, under Saved.
	FString MwNpcTestDataFiles(FString& Error)
	{
		const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MwNpcTest"), TEXT("data")));
		IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes/b")), true);
		if (!FFileHelper::SaveArrayToFile(MwNpcTestSkeleton(), *(Dir / TEXT("meshes/base_anim.nif"))))
		{
			Error = TEXT("the skeleton NIF was not written");
			return FString();
		}
		if (!FFileHelper::SaveArrayToFile(MwNpcTestPart(), *(Dir / TEXT("meshes/b/head.nif"))))
		{
			Error = TEXT("the part NIF was not written");
			return FString();
		}
		return Dir;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNpcWorldTest, "MorrowindUE.World.Npcs", MW_TEST_FLAGS)

bool FMwNpcWorldTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	if (!TestNotNull(TEXT("subsystem in a game world"), Loader))
	{
		return false;
	}
	FString Error;
	const FString DataDir = MwNpcTestDataFiles(Error);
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
	// The content of the fixture: Fargoth (a Wood Elf with a head and a hair), the Wood Elf race and the mudcrab.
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

	// The rule of Data/MwBodies.h over the fixture records: what the build is expected to place.
	const FMwEsmNpc* Fargoth = Shared->Npcs.Find(TEXT("fargoth"));
	const FMwEsmRace* WoodElf = Shared->Races.Find(TEXT("wood elf"));
	if (!TestNotNull(TEXT("the NPC_ record of the fixture"), Fargoth) || !TestNotNull(TEXT("the race of the fixture"), WoodElf))
	{
		return false;
	}
	TestEqual(TEXT("the skeleton of a male of a race that is no beast"), MwBodies::NpcSkeleton(*Fargoth, WoodElf),
		FString(MwBodies::BaseAnimModel));

	Loader->RequestCell(FIntPoint(2, 0));
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("idle: the person of the cell is built"), Loader->IsIdle());

	const FMwLoadStats& Stats = Loader->GetStats();
	TestEqual(TEXT("cells ready"), Stats.CellsReady, 1);
	TestEqual(TEXT("one person of the cell"), Stats.Npcs, 1);
	TestEqual(TEXT("one person shown"), Stats.NpcsBuilt, 1);
	TestEqual(TEXT("no person failed"), Stats.NpcsFailed, 0);
	// The creature references of the cell are built as creatures now (runtime step 15), so no actor reference of the
	// cell is a skipped one.
	TestEqual(TEXT("no actor of the cell is skipped"), Stats.Skipped.FindRef(TEXT("actor")), 0);
	TestEqual(TEXT("two creatures of the cell"), Stats.Creatures, 2);

	AMwCell* Cell = Loader->FindCell(FIntPoint(2, 0));
	if (!TestNotNull(TEXT("cell 2,0"), Cell))
	{
		return false;
	}
	TArray<UMwNpcComponent*> People;
	Cell->GetComponents(People);
	if (!TestEqual(TEXT("one component for the person"), People.Num(), 1))
	{
		return false;
	}
	UMwNpcComponent* Npc = People[0];
	TestEqual(TEXT("the record behind the component"), Npc->BaseId, FString(TEXT("fargoth")));
	TestEqual(TEXT("the race of the record"), Npc->Race, FString(TEXT("Wood Elf")));
	TestFalse(TEXT("Fargoth is no woman"), Npc->bFemale);
	TestEqual(TEXT("the skeleton it was built on"), Npc->Skeleton, FString(MwBodies::BaseAnimModel));
	TestEqual(TEXT("the head is the one part of the fixture"), Npc->Parts, 1);

	// The place and the turn of the reference, and the scale the race gives it: the height of the Wood Elf on z,
	// its weight on x and y, the 1.25 of the reference on all three. The fixture turns Fargoth 1.5 radians.
	const FVector WantLocation = MwCoords::ToUePosition(FVector(6.0, 7.0, 8.0));
	TestTrue(TEXT("the place of the reference"), Npc->GetComponentLocation().Equals(WantLocation, 1e-3));
	const FQuat WantRotation = MwCoords::ToUeRotation(FVector(0.0, 0.0, FMath::RadiansToDegrees(1.5)));
	TestTrue(TEXT("the turn of the reference"), Npc->GetComponentQuat().Equals(WantRotation, 1e-4));
	const FVector WantScale = MwBodies::NpcScale(WoodElf, false, 1.25);
	TestTrue(TEXT("the scale of the race over the reference"), Npc->GetComponentScale().Equals(WantScale, 1e-4));

	// The mesh: the skeleton's two bones and the one shape of the part, drawn with the neutral material.
	USkeletalMesh* Mesh = Npc->GetSkeletalMeshAsset();
	if (TestNotNull(TEXT("a skeletal mesh was built"), Mesh))
	{
		const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
		TestEqual(TEXT("two bones: the root and the head"), Skeleton.GetNum(), 2);
		TestEqual(TEXT("the bone the part hangs on"), Skeleton.GetBoneName(1).ToString(), FString(TEXT("Head")));
		TestEqual(TEXT("one section: the shape of the part"), Npc->GetNumMaterials(), 1);
	}
	TestEqual(TEXT("a person does not collide by itself"), Npc->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	// The person is a ray tracing primitive (World/MwCell.cpp, AMwCell::AddNpc): step 15 took the actors out of ray
	// tracing over the hitches of a fly-over, the acceptance showed the hitches do not depend on it, and the owner
	// asked for the actors back in the lighting (MwCreatureWorldTest checks the creatures).
	TestTrue(TEXT("the person is visible in ray tracing"), Npc->bVisibleInRayTracing);
	// Runtime step 18: an actor of a cell the loader streamed in is given to the engine with the update rate of
	// MwAnimConfigureComponent - its pose is ticked only while it is drawn, and the engine may update it less often
	// when it is small on the screen. The idle itself is the pose of the KF, which mw.verify_anim and the game runs
	// check; the Data Files of this test have no KF, so there is no anim instance to look at here.
	TestEqual(TEXT("the pose is ticked only while the person is drawn"), Npc->VisibilityBasedAnimTickOption,
	          EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered);
	TestTrue(TEXT("the engine updates the animation of a far person less often"),
	         Npc->bEnableUpdateRateOptimizations != 0);
	// The skeleton NIF of this test stores no NiBoxBV, so the person has no box to walk into - the zero box OpenMW
	// keeps for a NPC whose skeleton has none (Data/MwActorBox.h). MwCreatureWorldTest checks a box that is there.
	TestFalse(TEXT("a skeleton with no NiBoxBV gives no collider"), Npc->Collider.IsValid());

	// The person goes with its cell.
	const TWeakObjectPtr<UMwNpcComponent> Weak = Npc;
	Loader->UnloadCell(FIntPoint(2, 0));
	for (int32 Step = 0; Step < 200 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
	}
	TestNull(TEXT("the cell is gone"), Loader->FindCell(FIntPoint(2, 0)));
	TestFalse(TEXT("the component went with it"), Weak.IsValid());
	return true;
}
