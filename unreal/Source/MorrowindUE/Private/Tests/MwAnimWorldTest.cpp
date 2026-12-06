#include "World/MwAnimInstance.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/MwAnimSource.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"

// Runtime step 17: the pose Data/MwAnim.cpp computes for a bone of a KF reaches the bones of the component.
// Runtime step 18: the model has two KF layers, and a group comes from the last of them that has it.
// The fixtures are the two synthetic KFs of tests/runtime_fixtures.py (anim/keys.kf, the base layer, written here
// as meshes/xbase_anim.kf, and anim/layers.kf, the layer of the model itself, as meshes/xtest_anim.kf); the mesh
// is a skeleton of the same bone names built here by hand. The test expects the poses of the fixtures in Unreal's
// units and axes, worked out from the numbers of the JSON and not from MwAnimSource: a NIF rotation is mirrored in
// Y (q -> (-x, y, -z, w), the same mirror as the rotation matrix of the bind pose), and a NIF position is
// (x, -y, z) in cm.

namespace
{
	// The mesh: the bones the fixture KF drives, one bone it does not drive, and a shape weighted to the first of
	// them, so the mesh has the section a skinned mesh needs.
	FMwSkinnedMesh MwAnimTestMesh()
	{
		FMwSkinnedMesh Mesh;
		auto Add = [&Mesh](const TCHAR* Name, int32 Parent, FVector Translation) {
			FMwSkinnedBone& Bone = Mesh.Bones.AddDefaulted_GetRef();
			Bone.Name = FName(Name);
			Bone.Parent = Parent;
			Bone.LocalPose = FTransform(FQuat::Identity, Translation, FVector::OneVector);
		};
		Add(TEXT("Root Bone"), INDEX_NONE, FVector::ZeroVector);
		Add(TEXT("Bone Linear"), 0, FVector(0.0, 0.0, 50.0));
		Add(TEXT("Bone Quadratic"), 0, FVector(0.0, 0.0, 60.0));
		Add(TEXT("Bone Tcb"), 0, FVector(0.0, 0.0, 70.0));
		Add(TEXT("Bone Xyz"), 0, FVector(0.0, 0.0, 80.0));
		Add(TEXT("Bone Constant"), 0, FVector(0.0, 0.0, 90.0));
		Add(TEXT("Bone Not Driven"), 0, FVector(10.0, 20.0, 100.0));

		FMwSkinnedSection& Section = Mesh.Sections.AddDefaulted_GetRef();
		Section.Slot = FName(TEXT("slot"));
		const FVector Corners[3] = {FVector(-10.0, 0.0, 50.0), FVector(10.0, 0.0, 50.0), FVector(0.0, 10.0, 60.0)};
		for (const FVector& Corner : Corners)
		{
			Section.Positions.Add(FVector3f(Corner));
			Section.Normals.Add(FVector3f::UpVector);
			Section.UVs.Add(FVector2f(0.5f, 0.5f));
			// Every vertex hangs on "Bone Linear", the bone whose pose the test reads back.
			TArray<TPair<int32, float>> Weights;
			Weights.Add(TPair<int32, float>(1, 1.0f));
			Section.Influences.Add(Weights);
		}
		Section.Indices = {0, 1, 2};
		return Mesh;
	}

	int32 MwAnimTestBone(const FMwSkinnedMesh& Mesh, const TCHAR* Name)
	{
		for (int32 B = 0; B < Mesh.Bones.Num(); ++B)
		{
			if (Mesh.Bones[B].Name == FName(Name))
			{
				return B;
			}
		}
		return INDEX_NONE;
	}

	// q and -q are the same turn, so two quaternions agree when the absolute cosine of the angle between them is 1.
	double QuatDot(const FQuat& A, const FQuat& B)
	{
		return A.X * B.X + A.Y * B.Y + A.Z * B.Z + A.W * B.W;
	}

	// The pose of a bone of the fixture, in Unreal's units and axes: the quaternion of the file mirrored in Y and
	// the position of it mirrored in Y and turned to cm.
	FQuat MwAnimTestRotation(const TArray<TSharedPtr<FJsonValue>>& Q)
	{
		return FQuat(-Q[0]->AsNumber(), Q[1]->AsNumber(), -Q[2]->AsNumber(), Q[3]->AsNumber()).GetNormalized();
	}

	FVector MwAnimTestTranslation(const TArray<TSharedPtr<FJsonValue>>& T)
	{
		return MwCoords::ToUePosition(FVector(T[0]->AsNumber(), T[1]->AsNumber(), T[2]->AsNumber()));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwAnimWorldTest, "MorrowindUE.World.Anim", MW_TEST_FLAGS)

bool FMwAnimWorldTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("anim.json"));
	if (!TestNotNull(TEXT("anim.json"), Json.Get()))
	{
		return false;
	}
	// The two KFs of the fixture, put where Data Files expects the layers of a model: the x-prefixed names of its
	// skeleton and of the model itself.
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MwAnimTest"), TEXT("data")));
	IFileManager::Get().MakeDirectory(*(Dir / TEXT("meshes")), true);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("the fixture KF is there"),
		FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("anim"), TEXT("keys.kf")))))
	{
		return false;
	}
	if (!TestTrue(TEXT("the base layer is written as meshes/xbase_anim.kf"),
		FFileHelper::SaveArrayToFile(Bytes, *(Dir / TEXT("meshes/xbase_anim.kf")))))
	{
		return false;
	}
	TArray<uint8> LayerBytes;
	if (!TestTrue(TEXT("the fixture layer KF is there"),
		FFileHelper::LoadFileToArray(LayerBytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("anim"), TEXT("layers.kf")))))
	{
		return false;
	}
	if (!TestTrue(TEXT("the layer of the model is written as meshes/xtest_anim.kf"),
		FFileHelper::SaveArrayToFile(LayerBytes, *(Dir / TEXT("meshes/xtest_anim.kf")))))
	{
		return false;
	}
	FString Error;
	TSharedPtr<FMwDataFiles> Files = MakeShared<FMwDataFiles>();
	if (!TestTrue(TEXT("Data Files open"), Files->Open(Dir, {}, Error)))
	{
		return false;
	}
	// The layers of a model named meshes/test_anim.nif: the base skeleton first, then the model (npcanimation.cpp
	// updateNpcBase). The fixture stands for a female NPC here: her own KF has no idle, so her idle is the base one.
	const TSharedPtr<FMwAnimSource> Source = MwAnimSource::Load(*Files, TEXT("meshes/test_anim.nif"), Error);
	if (!TestNotNull(TEXT("the KF layers of the model are read"), Source.Get()))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("the model the layers were found for"), Source->Model, FString(TEXT("meshes/test_anim.nif")));
	TestEqual(TEXT("the KF names the files the layers were found as"), Source->FilesLabel(),
		FString(TEXT("meshes/xbase_anim.kf,meshes/xtest_anim.kf")));
	TestEqual(TEXT("the layers of the model"), Source->Layers.Num(), 2);
	if (Source->Layers.Num() != 2)
	{
		return false;
	}
	TestEqual(TEXT("the base layer drives the bones of its KF"), Source->Layers[0]->Bones.Num(), 5);
	TestEqual(TEXT("the layer of the model drives its own"), Source->Layers[1]->Bones.Num(), 2);
	MwAnim::FGroup Loop;
	int32 Layer = INDEX_NONE;
	if (!TestTrue(TEXT("the layers have the idle group"), Source->Group(TEXT("idle"), Loop, Layer)))
	{
		return false;
	}
	// idle belongs to the base layer: the layer of the model has idle4 and walk forward and no idle, as
	// xbase_anim_female.kf has in the game (npcanimation.cpp:515-524, animation.cpp:815 play).
	TestEqual(TEXT("idle comes from the base layer"), Layer, 0);
	// The groups of anim.json: the same numbers the reference of the fixture gives.
	const TSharedPtr<FJsonObject>* Groups = nullptr;
	if (TestTrue(TEXT("anim.json has the groups"), Json->TryGetObjectField(TEXT("groups"), Groups)))
	{
		const TSharedPtr<FJsonObject>* Idle = nullptr;
		if (TestTrue(TEXT("the groups have idle"), (*Groups)->TryGetObjectField(TEXT("idle"), Idle)))
		{
			TestEqual(TEXT("idle start"), double(Loop.Start), (*Idle)->GetNumberField(TEXT("start")), 1e-4);
			TestEqual(TEXT("idle stop"), double(Loop.Stop), (*Idle)->GetNumberField(TEXT("stop")), 1e-4);
			TestEqual(TEXT("idle loop start"), double(Loop.LoopStart), (*Idle)->GetNumberField(TEXT("loop_start")), 1e-4);
			TestEqual(TEXT("idle loop stop"), double(Loop.LoopStop), (*Idle)->GetNumberField(TEXT("loop_stop")), 1e-4);
		}
	}

	// The group both layers have belongs to the last of them, with the numbers of that layer.
	const TSharedPtr<FJsonObject>* Resolved = nullptr;
	const TSharedPtr<FJsonObject>* Layers = nullptr;
	if (TestTrue(TEXT("anim.json has the resolved groups"), Json->TryGetObjectField(TEXT("resolved"), Resolved))
		&& TestTrue(TEXT("anim.json has the second layer"), Json->TryGetObjectField(TEXT("layers"), Layers)))
	{
		const TSharedPtr<FJsonObject>* Want = nullptr;
		if (TestTrue(TEXT("the resolved groups have walk forward"),
			(*Resolved)->TryGetObjectField(TEXT("walk forward"), Want)))
		{
			MwAnim::FGroup Walk;
			int32 WalkLayer = INDEX_NONE;
			if (TestTrue(TEXT("the layers have the walk forward group"), Source->Group(TEXT("walk forward"), Walk,
				WalkLayer)))
			{
				TestEqual(TEXT("walk forward comes from the layer of the model"), WalkLayer, 1);
				TestEqual(TEXT("walk forward start"), double(Walk.Start), (*Want)->GetNumberField(TEXT("start")), 1e-4);
				TestEqual(TEXT("walk forward loop stop"), double(Walk.LoopStop),
					(*Want)->GetNumberField(TEXT("loop_stop")), 1e-4);
				// The base KF has the group too, at other times: the last layer is the one that answers.
				MwAnim::FGroup BaseWalk;
				if (TestTrue(TEXT("the base layer has walk forward as well"), Source->Layers[0]->Group(TEXT("walk forward"), BaseWalk)))
				{
					TestTrue(TEXT("and its numbers are different"), FMath::Abs(double(BaseWalk.Start) - Walk.Start) > 0.1f);
				}
			}
		}
		// A group only the second layer has is its own.
		MwAnim::FGroup Idle4;
		if (TestTrue(TEXT("the layers have the idle4 group of the second layer"), Source->Group(TEXT("idle4"), Idle4, Layer)))
		{
			TestEqual(TEXT("idle4 comes from the layer of the model"), Layer, 1);
			const TSharedPtr<FJsonObject>* WantIdle4 = nullptr;
			if (TestTrue(TEXT("the layer has idle4"), (*Layers)->TryGetObjectField(TEXT("groups"), WantIdle4)
				&& (*WantIdle4)->TryGetObjectField(TEXT("idle4"), WantIdle4)))
			{
				TestEqual(TEXT("idle4 start"), double(Idle4.Start), (*WantIdle4)->GetNumberField(TEXT("start")), 1e-4);
			}
		}
		TestTrue(TEXT("a group no layer has is no group"), !Source->Group(TEXT("nothing of the fixture"), Idle4, Layer));
	}

	// The mesh, the layers on it, and the component that shows it.
	const FMwSkinnedMesh Mesh = MwAnimTestMesh();
	FMwAnimBinding Binding;
	MwAnimSource::Bind(*Source, Mesh, Binding);
	TestEqual(TEXT("one binding per layer"), Binding.Layers.Num(), Source->Layers.Num());
	if (Binding.Layers.Num() == Source->Layers.Num())
	{
		TestEqual(TEXT("every bone of the base layer drives a bone of the mesh"), Binding.Layers[0].Matched,
			Source->Layers[0]->Bones.Num());
		TestEqual(TEXT("no bone of the base layer is left without one"), Binding.Layers[0].Unmatched, 0);
		// The layer of the model drives one bone the mesh has and one it has not (addAnimSource warns and moves on).
		TestEqual(TEXT("the layer of the model drives the bone it shares with the base"), Binding.Layers[1].Matched, 1);
		TestEqual(TEXT("and names one bone the mesh has not"), Binding.Layers[1].Unmatched, 1);
	}

	FString MeshError;
	USkeletalMesh* Built = FMwSkeletalMeshBuilder::Build(GetTransientPackage(), Mesh, MeshError);
	if (!TestNotNull(TEXT("the skeletal mesh is built"), Built))
	{
		AddError(MeshError);
		return false;
	}

	FMwTestWorld TestWorld;
	AActor* Owner = TestWorld.World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("an actor in the test world"), Owner))
	{
		return false;
	}
	USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(Owner);
	Component->RegisterComponent();
	Component->SetSkeletalMesh(Built, false);
	// The first pose of the fixture: the bones of the KF at one time of its idle group.
	const TArray<TSharedPtr<FJsonValue>>* Poses = nullptr;
	if (!TestTrue(TEXT("anim.json has the poses"), Json->TryGetArrayField(TEXT("poses"), Poses)) || !Poses->Num())
	{
		return false;
	}
	const TSharedPtr<FJsonObject> Sample = (*Poses)[0]->AsObject();
	const float Time = float(Sample->GetNumberField(TEXT("time")));
	const TSharedPtr<FJsonObject>* SampleBones = nullptr;
	if (!TestTrue(TEXT("the pose names the bones it gives"), Sample->TryGetObjectField(TEXT("bones"), SampleBones)))
	{
		return false;
	}

	// The actor plays the idle, held at that time of it.
	UMwAnimInstance* Instance = MwAnimPlay(Component, Source, Binding, TEXT("idle"), 0.0f, Time);
	if (!TestNotNull(TEXT("the component plays the KF"), Instance))
	{
		return false;
	}
	Component->TickAnimation(0.0f, false);
	Component->RefreshBoneTransforms();

	const TArray<FTransform> Local = Component->GetBoneSpaceTransforms();
	const TArray<FTransform>& ComponentSpace = Component->GetCachedComponentSpaceTransforms();
	if (!TestTrue(TEXT("the component has a pose for every bone"), Local.Num() >= Mesh.Bones.Num()))
	{
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*SampleBones)->Values)
	{
		const int32 Bone = MwAnimTestBone(Mesh, *Entry.Key);
		if (!TestTrue(FString::Printf(TEXT("the mesh has the bone %s of the KF"), *Entry.Key), Bone != INDEX_NONE))
		{
			continue;
		}
		const TSharedPtr<FJsonObject> Want = Entry.Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>* WantRotation = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* WantTranslation = nullptr;
		if (!Want->TryGetArrayField(TEXT("rotation"), WantRotation) ||
			!Want->TryGetArrayField(TEXT("translation"), WantTranslation))
		{
			AddError(FString::Printf(TEXT("the pose of %s has no rotation or no translation"), *Entry.Key));
			continue;
		}
		const FQuat WantQuat = MwAnimTestRotation(*WantRotation);
		const FVector WantPosition = MwAnimTestTranslation(*WantTranslation);
		// The bone hangs on the root, whose bind pose is the identity, so its local pose is also its place in the
		// component: what the skinning of the frame is built from.
		const FTransform& Got = Local[Bone];
		TestEqual(FString::Printf(TEXT("%s: the rotation of the KF reaches the bone"), *Entry.Key),
			FMath::Abs(QuatDot(Got.GetRotation(), WantQuat)), 1.0, 1e-4);
		TestEqual(FString::Printf(TEXT("%s: the position of the KF reaches the bone"), *Entry.Key),
			FVector::Dist(Got.GetTranslation(), WantPosition), 0.0, 1e-3);
		double WantScale = 1.0;
		if (Want->TryGetNumberField(TEXT("scale"), WantScale) && WantScale > 0.0)
		{
			TestEqual(FString::Printf(TEXT("%s: the scale of the KF reaches the bone"), *Entry.Key),
				Got.GetScale3D().X, WantScale, 1e-4);
		}
		if (Bone < ComponentSpace.Num())
		{
			TestEqual(FString::Printf(TEXT("%s: the bone of the component is where the KF puts it"), *Entry.Key),
				FVector::Dist(ComponentSpace[Bone].GetTranslation(), WantPosition), 0.0, 1e-3);
		}
	}

	// A bone the KF does not drive keeps the pose the mesh was built in.
	const int32 Untouched = MwAnimTestBone(Mesh, TEXT("Bone Not Driven"));
	if (TestTrue(TEXT("the mesh has the bone the KF does not drive"), Untouched != INDEX_NONE))
	{
		TestEqual(TEXT("an undriven bone keeps its bind position"),
			FVector::Dist(Local[Untouched].GetTranslation(), FVector(10.0, 20.0, 100.0)), 0.0, 1e-3);
		TestEqual(TEXT("an undriven bone keeps its bind rotation"),
			FMath::Abs(QuatDot(Local[Untouched].GetRotation(), FQuat::Identity)), 1.0, 1e-4);
	}

	// The group the second layer took over plays with the keys of that layer, not with those of the base KF:
	// resetActiveGroups puts the controllers of one source - the last that has the group - on the bones.
	const TSharedPtr<FJsonObject>* LayerJson = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* LayerPoses = nullptr;
	if (TestTrue(TEXT("anim.json has the second layer"), Json->TryGetObjectField(TEXT("layers"), LayerJson))
		&& TestTrue(TEXT("the layer has its poses"), (*LayerJson)->TryGetArrayField(TEXT("poses"), LayerPoses))
		&& LayerPoses->Num())
	{
		const TSharedPtr<FJsonObject> LayerSample = (*LayerPoses)[0]->AsObject();
		const float LayerTime = float(LayerSample->GetNumberField(TEXT("time")));
		UMwAnimInstance* Walk = MwAnimPlay(Component, Source, Binding, TEXT("walk forward"), 0.0f, LayerTime);
		if (TestNotNull(TEXT("the component plays the group of the second layer"), Walk))
		{
			TestEqual(TEXT("the group of the second layer plays that layer"), Walk->Layer(), 1);
			Component->TickAnimation(0.0f, false);
			Component->RefreshBoneTransforms();
			const int32 Linear = MwAnimTestBone(Mesh, TEXT("Bone Linear"));
			const TSharedPtr<FJsonObject>* LayerBones = nullptr;
			TSharedPtr<FJsonValue> WantValue;
			if (TestTrue(TEXT("the mesh has the bone both layers drive"), Linear != INDEX_NONE)
				&& LayerSample->TryGetObjectField(TEXT("bones"), LayerBones))
			{
				WantValue = (*LayerBones)->TryGetField(TEXT("Bone Linear"));
			}
			if (WantValue.IsValid())
			{
				const TSharedPtr<FJsonObject> Want = WantValue->AsObject();
				const TArray<TSharedPtr<FJsonValue>>* WantRotation = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* WantTranslation = nullptr;
				const TArray<FTransform>& WalkLocal = Component->GetBoneSpaceTransforms();
				if (Want->TryGetArrayField(TEXT("rotation"), WantRotation)
					&& Want->TryGetArrayField(TEXT("translation"), WantTranslation)
					&& TestTrue(TEXT("the component has a pose for the bone"), Linear < WalkLocal.Num()))
				{
					const FTransform& Got = WalkLocal[Linear];
					TestEqual(TEXT("walk forward: the rotation of the second layer reaches the bone"),
						FMath::Abs(QuatDot(Got.GetRotation(), MwAnimTestRotation(*WantRotation))), 1.0, 1e-4);
					TestEqual(TEXT("walk forward: the position of the second layer reaches the bone"),
						FVector::Dist(Got.GetTranslation(), MwAnimTestTranslation(*WantTranslation)), 0.0, 1e-3);
					double WantScale = 1.0;
					if (Want->TryGetNumberField(TEXT("scale"), WantScale) && WantScale > 0.0)
					{
						TestEqual(TEXT("walk forward: the scale of the second layer reaches the bone"),
							Got.GetScale3D().X, WantScale, 1e-4);
					}
				}
			}
		}
	}
	return true;
}
