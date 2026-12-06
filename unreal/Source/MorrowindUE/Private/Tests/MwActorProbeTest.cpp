#include "Build/MwSkeletalMeshBuilder.h"
#include "Components/BoxComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "World/MwActorProbe.h"

// Runtime step 13: the smallest skinned mesh through the two ways of showing an actor - the skeletal mesh built at
// runtime, and the cpu skinning of the reference pose.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwActorProbeTest, "MorrowindUE.World.ActorProbe", MW_TEST_FLAGS)

bool FMwActorProbeTest::RunTest(const FString&)
{
	// Two bones, one section, three vertices. The vertices are already where the reference pose puts them, as
	// MwNifSkinned places them; bone 1 hangs on bone 0, 10 units up.
	FMwSkinnedMesh Mesh;
	Mesh.Bones.Add({FName(TEXT("root")), INDEX_NONE, FTransform::Identity});
	Mesh.Bones.Add({FName(TEXT("Bip01")), 0, FTransform(FVector(0.0, 0.0, 10.0))});
	FMwSkinnedSection& Section = Mesh.Sections.AddDefaulted_GetRef();
	Section.Slot = FName(TEXT("mw_test"));
	Section.Positions = {FVector3f(0.f, 0.f, 0.f), FVector3f(1.f, 0.f, 2.f), FVector3f(0.f, 4.f, 0.f)};
	Section.Normals = {FVector3f(0.f, 0.f, 1.f), FVector3f(0.f, 1.f, 0.f), FVector3f(1.f, 0.f, 0.f)};
	Section.UVs = {FVector2f(0.f, 1.f), FVector2f(1.f, 1.f), FVector2f(1.f, 0.f)};
	Section.Indices = {0, 1, 2};
	Section.Influences.Add({{0, 1.f}});
	Section.Influences.Add({{1, 1.f}});
	Section.Influences.Add({{0, 0.5f}, {1, 0.5f}});

	FMwTestWorld TestWorld;
	FString Error;
	USkeletalMesh* Built = FMwSkeletalMeshBuilder::Build(TestWorld.World, Mesh, Error);
	if (!TestNotNull(TEXT("the built mesh: ") + Error, Built))
	{
		return false;
	}
	TestEqual(TEXT("bones in the reference skeleton"), Built->GetRefSkeleton().GetNum(), 2);
	FSkeletalMeshRenderData* RenderData = Built->GetResourceForRendering();
	TestNotNull(TEXT("render data"), RenderData);
	if (!RenderData)
	{
		return false;
	}
	TestEqual(TEXT("one lod"), RenderData->LODRenderData.Num(), 1);
	if (RenderData->LODRenderData.Num() > 0)
	{
		const FSkeletalMeshLODRenderData& Lod = RenderData->LODRenderData[0];
		TestEqual(TEXT("vertices in the lod"), int32(Lod.GetNumVertices()), 3);
		TestEqual(TEXT("one section"), Lod.RenderSections.Num(), 1);
		if (Lod.RenderSections.Num() > 0)
		{
			// The section of a built actor is in ray tracing (Build/MwSkeletalMeshBuilder.cpp): the ray tracing geometry
			// of a skinned component is built section by section, so this flag decides whether Lumen sees the actor at
			// all, whatever the flag of the component says (runtime step 16, decision 3).
			TestTrue(TEXT("the section of the built actor is in ray tracing"), Lod.RenderSections[0].bVisibleInRayTracing);
		}
	}
	TestEqual(TEXT("one material"), Built->GetMaterials().Num(), 1);
	if (Built->GetMaterials().Num() > 0)
	{
		TestEqual(TEXT("the slot of the section"), Built->GetMaterials()[0].MaterialSlotName, FName(TEXT("mw_test")));
	}

	// The cpu skinning with the reference pose: every matrix undoes the reference pose of the bone and puts it back,
	// so the vertices and normals come back as they were.
	TArray<FTransform> Local, ComponentSpace, ReferenceSpace;
	for (const FMwSkinnedBone& Bone : Mesh.Bones)
	{
		Local.Add(Bone.LocalPose);
	}
	MwBoneComponentSpace(Mesh.Bones, Local, ComponentSpace);
	ReferenceSpace = ComponentSpace;
	TArray<FMatrix> Skinning;
	MwSkinningMatrices(ReferenceSpace, ComponentSpace, Skinning);
	TestEqual(TEXT("one matrix per bone"), Skinning.Num(), 2);
	TArray<FVector> Positions, Normals;
	MwSkinSection(Section, Skinning, Positions, Normals);
	for (int32 V = 0; V < Section.Positions.Num(); ++V)
	{
		TestTrue(FString::Printf(TEXT("vertex %d keeps its reference position"), V),
			FVector::Dist(Positions[V], FVector(Section.Positions[V])) < 1e-3);
		TestTrue(FString::Printf(TEXT("normal %d keeps its reference direction"), V),
			FVector::Distance(Normals[V], FVector(Section.Normals[V])) < 1e-3);
	}

	// The same function with bone 1 moved 10 units up: its own vertex follows it, the vertex of both bones moves
	// half the way, the vertex of the root stays.
	Local[1] = FTransform(FVector(0.0, 0.0, 20.0));
	MwBoneComponentSpace(Mesh.Bones, Local, ComponentSpace);
	MwSkinningMatrices(ReferenceSpace, ComponentSpace, Skinning);
	MwSkinSection(Section, Skinning, Positions, Normals);
	TestTrue(TEXT("the vertex of the root stays"), Positions[0].Equals(FVector::ZeroVector, 1e-3));
	TestTrue(TEXT("the vertex of bone 1 follows it"), FMath::Abs(Positions[1].Z - 12.0) < 1e-3);
	TestTrue(TEXT("a vertex of both bones moves half the way"), FMath::Abs(Positions[2].Z - 5.0) < 1e-3);

	// The skeleton an NPC is skinned to: the base skeleton of its sex, and its own NIF when the record has a model.
	TestEqual(TEXT("a man takes the male skeleton"), MwNpcSkeletonFile(FString(), false), FString(TEXT("meshes/base_anim.nif")));
	TestEqual(TEXT("a woman takes the female skeleton"), MwNpcSkeletonFile(FString(), true), FString(TEXT("meshes/base_anim_female.nif")));
	TestEqual(TEXT("a record of its own is skinned to itself, as a Data Files path"),
		MwNpcSkeletonFile(TEXT("Meshes\\r\\CaveMudcrab.NIF"), false), FString(TEXT("meshes/r/cavemudcrab.nif")));

	// The grid of a run: four copies 200 cm apart, centred on the middle of the grid and laid out along the way the
	// camera looked (its pitch taken out).
	const FVector Middle = FVector::ZeroVector;
	const FVector East = MwProbeGridPoint(Middle, FVector::ForwardVector, 0, 2);
	const FVector South = MwProbeGridPoint(Middle, FVector::ForwardVector, 1, 2);
	TestTrue(TEXT("the first copy is half a spacing back and half a spacing across"), East.Equals(FVector(-100.0, 100.0, 0.0), 1e-3));
	TestEqual(TEXT("copies next to each other are 200 cm apart"), FVector::Dist(East, South), ActorProbeSpacingCm, 1e-6);
	double Across = 0.0, Along = 0.0;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const FVector Point = MwProbeGridPoint(Middle, FVector::ForwardVector, Index, 2);
		Across += Point.Y;
		Along += Point.X;
	}
	TestEqual(TEXT("the grid is centred on its middle"), FMath::Abs(Across) + FMath::Abs(Along), 0.0, 1e-6);
	TestTrue(TEXT("a lone copy stands on the middle, however the camera was pitched"),
		MwProbeGridPoint(Middle, FRotator(-40.0, 90.0, 0.0).Vector(), 0, 1).Equals(Middle, 1e-6));

	// The copy stood on the ground: only its own Z changes, and by the way from the ground to the bottom of its bounds.
	const FBox High(FVector(-50.0, -50.0, 500.0), FVector(50.0, 50.0, 700.0));
	const FVector Stood = MwProbeStandPoint(High, FVector(0.0, 0.0, 500.0), 0.0);
	TestTrue(TEXT("the copy comes down to the ground"), Stood.Equals(FVector(0.0, 0.0, 0.0), 1e-3));
	TestEqual(TEXT("its bounds bottom is on the ground"), Stood.Z + (High.Min.Z - 500.0), 0.0, 1e-3);

	// The camera of a run: 600 cm from the centre of the copies horizontally, 200 cm above the ground they stand on,
	// pitched down at their centre.
	const FBox Copies(FVector(-100.0, -100.0, 0.0), FVector(100.0, 100.0, 180.0));
	const FTransform Look = MwProbeCameraView(Copies, FVector::ForwardVector);
	TestEqual(TEXT("600 cm from the centre horizontally"),
		FVector2D::Distance(FVector2D(Look.GetLocation().X, Look.GetLocation().Y), FVector2D(Copies.GetCenter().X, Copies.GetCenter().Y)),
		ActorProbeCameraCm, 1e-6);
	TestEqual(TEXT("200 cm above the ground of the grid"), Look.GetLocation().Z, Copies.Min.Z + ActorProbeCameraUpCm, 1e-6);
	TestTrue(TEXT("it looks at the centre of the copies"),
		Look.GetRotation().Vector().Equals((Copies.GetCenter() - Look.GetLocation()).GetSafeNormal(), 1e-6));
	TestTrue(TEXT("the pitch is down, not at the sky"), Look.Rotator().Pitch < 0.0);
	TestTrue(TEXT("the camera is behind the grid, not in front of it"),
		FVector::DotProduct(Look.GetLocation() - Copies.GetCenter(), FVector::ForwardVector) < 0.0);
	return true;
}

namespace
{
	// A model of the cpu way for the test world: a box 100 cm wide and 200 cm tall, its bottom on the origin of the
	// actor, one section and no material (the default one draws it).
	TSharedPtr<FMwProbeModel> ProbeBoxModel()
	{
		const FVector Corner[8] = {
			FVector(-50.0, -50.0, 0.0), FVector(50.0, -50.0, 0.0), FVector(50.0, 50.0, 0.0), FVector(-50.0, 50.0, 0.0),
			FVector(-50.0, -50.0, 200.0), FVector(50.0, -50.0, 200.0), FVector(50.0, 50.0, 200.0), FVector(-50.0, 50.0, 200.0),
		};
		const int32 Face[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {2, 3, 7, 6}, {1, 2, 6, 5}, {0, 3, 7, 4}};
		const FVector Normal[6] = {
			-FVector::UpVector, FVector::UpVector, FVector(0.0, -1.0, 0.0), FVector(0.0, 1.0, 0.0),
			FVector(1.0, 0.0, 0.0), FVector(-1.0, 0.0, 0.0),
		};
		TSharedPtr<FMwProbeModel> Model = MakeShared<FMwProbeModel>();
		FMwProbeSection& Section = Model->Sections.AddDefaulted_GetRef();
		for (int32 F = 0; F < 6; ++F)
		{
			const int32 First = Section.Positions.Num();
			for (int32 V = 0; V < 4; ++V)
			{
				Section.Positions.Add(Corner[Face[F][V]]);
				Section.Normals.Add(Normal[F]);
				Section.Uvs.Add(FVector2D(0.0, 1.0));
				Section.Colors.Add(FLinearColor::White);
				Section.Tangents.Add(FProcMeshTangent(1.0f, 0.0f, 0.0f));
			}
			for (const int32 CornerOfFace : {First, First + 1, First + 2, First, First + 2, First + 3})
			{
				Section.Indices.Add(CornerOfFace);
			}
		}
		return Model;
	}
}

// Runtime step 13: the ground a copy is stood on and the camera that looks at it, in a game world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwActorProbeViewTest, "MorrowindUE.World.ActorProbeView", MW_TEST_FLAGS)

bool FMwActorProbeViewTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UWorld* World = TestWorld.World;

	// A slab of floor with its top on z = 0: the ground the ray of the probe finds.
	AActor* Floor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("the floor of the test world"), Floor))
	{
		return false;
	}
	UBoxComponent* Slab = NewObject<UBoxComponent>(Floor, TEXT("Slab"));
	Slab->SetBoxExtent(FVector(1000.0, 1000.0, 50.0));
	Slab->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Slab->SetCollisionResponseToAllChannels(ECR_Block);
	Slab->RegisterComponent();
	Slab->SetWorldLocation(FVector(0.0, 0.0, -50.0));
	Floor->SetRootComponent(Slab);
	MwProcessGameThreadTasks();

	// A copy of the cpu way, spawned an eye's height above the floor as the grid of a run is.
	AMwActorProbe* Copy = World->SpawnActor<AMwActorProbe>(AMwActorProbe::StaticClass(), FTransform(FVector(0.0, 0.0, 500.0)));
	if (!TestNotNull(TEXT("the copy"), Copy))
	{
		return false;
	}
	Copy->ShowCpu(ProbeBoxModel());
	const FBox High = Copy->ProbeBounds();
	TestTrue(TEXT("the bounds of the copy reach from its origin up"),
		High.Min.Equals(FVector(-50.0, -50.0, 500.0), 1e-3) && High.Max.Equals(FVector(50.0, 50.0, 700.0), 1e-3));
	TestTrue(TEXT("the cpu copy is drawn by its procedural mesh"),
		Copy->ProbeMesh() == Copy->FindComponentByClass<UProceduralMeshComponent>());

	// The ground under the point of the grid, then the copy stood on it.
	double GroundZ = 0.0;
	if (!TestTrue(TEXT("the ground under the copy"), MwProbeGroundZ(World, FVector(0.0, 0.0, 500.0), GroundZ)))
	{
		return false;
	}
	TestEqual(TEXT("the ray hits the top of the slab"), GroundZ, 0.0, 1e-3);
	double FarZ = 0.0;
	TestFalse(TEXT("no ground where there is no floor"), MwProbeGroundZ(World, FVector(50000.0, 50000.0, 0.0), FarZ));
	Copy->SetActorLocation(MwProbeStandPoint(High, Copy->GetActorLocation(), GroundZ), false, nullptr, ETeleportType::TeleportPhysics);
	const FBox OnFloor = Copy->ProbeBounds();
	TestEqual(TEXT("the copy stands on the floor"), OnFloor.Min.Z, 0.0, 1e-3);
	TestEqual(TEXT("and is 200 cm tall"), OnFloor.Max.Z, 200.0, 1e-3);

	// The camera the run is placed at: it hangs above the ground of the grid and looks down at the copy.
	const FTransform Look = MwProbeCameraView(OnFloor, FVector::ForwardVector);
	TestEqual(TEXT("the camera is 200 cm above the ground"), Look.GetLocation().Z, 200.0, 1e-3);
	TestEqual(TEXT("600 cm from the copy"),
		FVector2D::Distance(FVector2D(Look.GetLocation().X, Look.GetLocation().Y), FVector2D(OnFloor.GetCenter().X, OnFloor.GetCenter().Y)),
		ActorProbeCameraCm, 1e-6);
	TestTrue(TEXT("the copy is in front of it"),
		FVector::DotProduct(OnFloor.GetCenter() - Look.GetLocation(), Look.GetRotation().Vector()) > 0.0);
	return true;
}
