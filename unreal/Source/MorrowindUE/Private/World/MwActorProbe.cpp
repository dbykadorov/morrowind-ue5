#include "World/MwActorProbe.h"
#include "Build/MwMaterialLibrary.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Build/MwTextureBuilder.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Data/MwBodies.h"
#include "Data/MwCachePaths.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Data/MwMaterialDesc.h"
#include "Data/MwNif.h"
#include "Data/MwNifSkinned.h"
#include "Data/MwSceneRules.h"
#include "Data/MwTextureSource.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "World/MwCell.h"
#include "World/MwAnimInstance.h"
#include "World/MwWorldSubsystem.h"
#include "RenderTimer.h"
#include "UnrealClient.h"
#include "MwLog.h"
#include "RHI.h"

FString MwNpcSkeletonFile(const FString& RecordModel, bool bFemale)
{
	// A record with a model of its own is skinned to itself (a creature); a person to the base skeleton of its sex.
	return RecordModel.IsEmpty()
		? FString(bFemale ? TEXT("meshes/base_anim_female.nif") : TEXT("meshes/base_anim.nif"))
		: MwModelKey(RecordModel);
}

void MwBoneComponentSpace(const TArray<FMwSkinnedBone>& Bones, TConstArrayView<FTransform> LocalPoses, TArray<FTransform>& OutComponentSpace)
{
	OutComponentSpace.SetNumUninitialized(Bones.Num());
	for (int32 B = 0; B < Bones.Num(); ++B)
	{
		const int32 Parent = Bones[B].Parent;
		FTransform Here = LocalPoses.IsValidIndex(B) ? LocalPoses[B] : FTransform::Identity;
		if (Parent >= 0 && Parent < B)
		{
			// Unreal transforms take row vectors: the bone's own transform first, then its parent's.
			Here = Here * OutComponentSpace[Parent];
		}
		OutComponentSpace[B] = Here;
	}
}

void MwSkinningMatrices(TConstArrayView<FTransform> ReferenceSpace, TConstArrayView<FTransform> ComponentSpace, TArray<FMatrix>& OutSkinning)
{
	OutSkinning.SetNumUninitialized(ComponentSpace.Num());
	for (int32 B = 0; B < ComponentSpace.Num(); ++B)
	{
		const FMatrix Reference = ReferenceSpace.IsValidIndex(B) ? ReferenceSpace[B].ToMatrixWithScale() : FMatrix::Identity;
		// Row vectors again: the pose of the bone in the reference undone, then where its current pose puts it.
		OutSkinning[B] = Reference.Inverse() * ComponentSpace[B].ToMatrixWithScale();
	}
}

void MwSkinSection(const FMwSkinnedSection& Section, TConstArrayView<FMatrix> Skinning, TArray<FVector>& OutPositions, TArray<FVector>& OutNormals)
{
	OutPositions.SetNumUninitialized(Section.Positions.Num());
	OutNormals.SetNumUninitialized(Section.Normals.Num());
	for (int32 V = 0; V < Section.Positions.Num(); ++V)
	{
		const TArray<TPair<int32, float>>* Weights = Section.Influences.IsValidIndex(V) ? &Section.Influences[V] : nullptr;
		FVector Position = FVector::ZeroVector;
		FVector Normal = FVector::ZeroVector;
		if (Weights && Weights->Num())
		{
			// The rule of MwSkin::SkinPoints: the sum over the bones that weight the vertex.
			for (const TPair<int32, float>& Influence : *Weights)
			{
				if (!Skinning.IsValidIndex(Influence.Key))
				{
					continue;
				}
				const FMatrix& Matrix = Skinning[Influence.Key];
				Position += Matrix.TransformPosition(FVector(Section.Positions[V])) * double(Influence.Value);
				if (Section.Normals.IsValidIndex(V))
				{
					Normal += Matrix.TransformVector(FVector(Section.Normals[V])) * double(Influence.Value);
				}
			}
		}
		else
		{
			// A vertex no bone weights keeps the point the reference pose gave it.
			Position = FVector(Section.Positions[V]);
			Normal = Section.Normals.IsValidIndex(V) ? FVector(Section.Normals[V]) : FVector::UpVector;
		}
		OutPositions[V] = Position;
		OutNormals[V] = Section.Normals.IsValidIndex(V) ? Normal.GetSafeNormal() : FVector::UpVector;
	}
}

// The flat way of a direction: the grid of a probe lies on the ground, whatever the camera was pitched at.
namespace
{
	FVector ActorProbeFlat(const FVector& Direction)
	{
		const FVector Flat = FVector(Direction.X, Direction.Y, 0.0).GetSafeNormal();
		return Flat.IsNearlyZero() ? FVector::ForwardVector : Flat;
	}
}

FVector MwProbeGridPoint(const FVector& Middle, const FVector& Forward, int32 Index, int32 Side)
{
	// Only the flat way of Forward matters: the grid lies on the ground, whatever the camera was pitched at.
	const FVector Flat = ActorProbeFlat(Forward);
	const FVector Right = FVector::CrossProduct(Flat, FVector::UpVector).GetSafeNormal();
	const int32 Row = Index / Side;
	const int32 Column = Index % Side;
	return Middle + Flat * ((Row - (Side - 1) / 2.0) * ActorProbeSpacingCm) + Right * ((Column - (Side - 1) / 2.0) * ActorProbeSpacingCm);
}

FVector MwProbeStandPoint(const FBox& Bounds, const FVector& Location, double GroundZ)
{
	// The bounds of an actor hang off its origin (the bottom of a NIF model is not its origin): the actor goes up by
	// the way from the ground to that bottom, and no further.
	return FVector(Location.X, Location.Y, Location.Z + (GroundZ - Bounds.Min.Z));
}

bool MwProbeGroundZ(UWorld* World, const FVector& Point, double& OutZ)
{
	if (!World)
	{
		return false;
	}
	FHitResult Hit;
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(MwActorProbe), false);
	if (!World->LineTraceSingleByChannel(Hit, Point + FVector(0.0, 0.0, ActorProbeTraceUpCm), Point - FVector(0.0, 0.0, ActorProbeTraceDownCm), ECC_Visibility, Params))
	{
		return false;
	}
	OutZ = Hit.ImpactPoint.Z;
	return true;
}

FTransform MwProbeCameraView(const FBox& Bounds, const FVector& Forward, double DistanceCm)
{
	const FVector Flat = ActorProbeFlat(Forward);
	const FVector Centre = Bounds.GetCenter();
	// Back along the way the grid was laid out, so the camera looks the same way it did when the copies were put. The
	// height over the ground keeps the proportion of the default distance, so a closer camera does not look down on
	// the copies from above.
	const double Up = ActorProbeCameraUpCm * (DistanceCm / ActorProbeCameraCm);
	const FVector From = FVector(Centre.X, Centre.Y, Bounds.Min.Z + Up) - Flat * DistanceCm;
	return FTransform((Centre - From).Rotation(), From);
}

AMwActorProbe::AMwActorProbe()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AMwActorProbe::ShowGpu(USkeletalMesh* Mesh, TConstArrayView<TObjectPtr<UMaterialInterface>> InMaterials)
{
	GpuComponent = NewObject<USkeletalMeshComponent>(this, TEXT("SkeletalMesh"));
	GpuComponent->SetupAttachment(RootComponent);
	GpuComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The copy is measured as an actor of the world is: the same update rate by size on the screen (mw.Anim.URO),
	// and each copy is an actor of its own, so each has the rate its own distance gives.
	MwAnimConfigureComponent(GpuComponent);
	// No animation until PlayAnim gives it one: the component keeps the reference pose of the mesh.
	GpuComponent->SetSkeletalMesh(Mesh, false);
	GpuComponent->RegisterComponent();
	for (int32 Section = 0; Section < InMaterials.Num(); ++Section)
	{
		GpuComponent->SetMaterial(Section, InMaterials[Section]);
	}
	// The bounds of the mesh at once: the probe places its camera from them in the same step it spawns the copy in.
	GpuComponent->UpdateBounds();
}

void AMwActorProbe::ShowCpu(const TSharedPtr<FMwProbeModel>& InModel)
{
	Model = InModel;
	CpuComponent = NewObject<UProceduralMeshComponent>(this, TEXT("ProceduralMesh"));
	CpuComponent->SetupAttachment(RootComponent);
	CpuComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CpuComponent->RegisterComponent();
	for (int32 Section = 0; Section < Model->Sections.Num(); ++Section)
	{
		const FMwProbeSection& Source = Model->Sections[Section];
		CpuComponent->CreateMeshSection_LinearColor(Section, Source.Positions, Source.Indices, Source.Normals, Source.Uvs, Source.Colors, Source.Tangents, false);
		if (Model->Materials.IsValidIndex(Section))
		{
			CpuComponent->SetMaterial(Section, Model->Materials[Section]);
		}
	}
	SkinCpu();
	// The bounds of the sections at once: the component was registered empty, and the probe places the ground and its
	// camera from them before the renderer has seen a frame of the copy.
	CpuComponent->UpdateBounds();
}

void AMwActorProbe::SkinCpu()
{
	if (!Model || !CpuComponent)
	{
		return;
	}
	// The poses of the frame (the reference ones: there is no animation yet) in component space, the matrix of every
	// bone, then every vertex of every section. This is the work the animation of stage 2 will do to every actor.
	MwBoneComponentSpace(Model->Skinned.Bones, Model->LocalPoses, Model->ComponentSpace);
	MwSkinningMatrices(Model->ReferenceSpace, Model->ComponentSpace, Model->Skinning);
	for (int32 Section = 0; Section < Model->Sections.Num() && Section < Model->Skinned.Sections.Num(); ++Section)
	{
		FMwProbeSection& Target = Model->Sections[Section];
		MwSkinSection(Model->Skinned.Sections[Section], Model->Skinning, Target.Positions, Target.Normals);
		CpuComponent->UpdateMeshSection_LinearColor(Section, Target.Positions, Target.Normals, Target.Uvs, Target.Colors, Target.Tangents);
	}
}

void AMwActorProbe::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (CpuComponent)
	{
		SkinCpu();
	}
}

UMwAnimInstance* AMwActorProbe::PlayAnim(const TSharedPtr<FMwAnimSource>& Source, const FMwAnimBinding& Binding,
	const FString& Group, float Phase, float FreezeTime)
{
	// Only the gpu way takes an anim instance: the cpu way of step 13 writes its own vertices from the bone poses.
	if (!GpuComponent)
	{
		return nullptr;
	}
	AnimInstance = MwAnimPlay(GpuComponent, Source, Binding, Group, Phase, FreezeTime);
	return AnimInstance;
}

void AMwActorProbe::SetAnimTime(float Time)
{
	if (AnimInstance)
	{
		AnimInstance->SetTime(Time);
	}
}

void AMwActorProbe::AnimBonePoses(TArray<FTransform>& OutPoses) const
{
	OutPoses.Reset();
	if (!GpuComponent || !AnimInstance)
	{
		UE_LOG(LogMw, Warning, TEXT("anim_probe bones: the copy has no skeletal mesh of its own or no anim instance"));
		return;
	}
	// The local pose of the bones of the mesh: what the node of the KF wrote for this frame. Only the layer that
	// owns the group the copy plays drives bones (runtime step 18).
	const TArray<FTransform> Local = GpuComponent->GetBoneSpaceTransforms();
	const FMwAnimBinding& Binding = AnimInstance->Binding();
	const int32 LayerIndex = AnimInstance->Layer();
	const FMwAnimLayerBinding* LayerBinding = Binding.Layers.IsValidIndex(LayerIndex) ? &Binding.Layers[LayerIndex]
	                                                                                 : nullptr;
	if (Local.Num() == 0 || !LayerBinding || LayerBinding->MeshBone.Num() == 0)
	{
		UE_LOG(LogMw, Warning, TEXT("anim_probe bones: the component has %d bones, the KF drives %d of them"),
			Local.Num(), LayerBinding ? LayerBinding->MeshBone.Num() : 0);
		return;
	}
	for (const int32 MeshBone : LayerBinding->MeshBone)
	{
		if (MeshBone != INDEX_NONE && MeshBone < Local.Num())
		{
			OutPoses.Add(Local[MeshBone]);
		}
	}
}

UPrimitiveComponent* AMwActorProbe::ProbeMesh() const
{
	// Only one of the two is ever set: the way of the run chose it when the copy was shown.
	return GpuComponent ? static_cast<UPrimitiveComponent*>(GpuComponent) : static_cast<UPrimitiveComponent*>(CpuComponent);
}

namespace
{
	// A place of the grid on dry ground: the ground under a point is land when it stands above the water of the map.
// The start of a run can lie in the sea (Seyda Neen at -2,-9 does), and copies standing in the water are not what
// the probe measures: the grid is then moved to the nearest point whose ground is dry.
inline constexpr double ActorProbeLandSearchCm = 1500.0;
// How far above the water the ground must be to count as dry, cm.
inline constexpr double ActorProbeLandMarginCm = 20.0;

// Frames the scene and the camera are waited for, as mw.coc waits (about 10 s at 60 fps).
	constexpr int32 ActorProbeWaitFrames = 600;
	// Frames the screenshot request is waited for, as mw.shots waits after requesting a control frame.
	constexpr int32 ActorProbeShotFrames = 30;
	// Frames the camera is left to itself after it is placed: Lumen and the exposure need the time a camera cut takes
	// (as mw.shots waits), and the copies must be on the screen of the control frame and of the measured frames.
	constexpr int32 ActorProbeSettleFrames = 30;
	// Frames the ring of cells is additionally given around the new camera point before the settle is counted anyway.
	constexpr int32 ActorProbeIdleFrames = 600;
	// Frames a copy is given after its animation is held at a time of the group before the frame of the cycle is
	// asked for: the pose reaches the mesh in one frame, the renderer in another, and Lumen needs a few more.
	constexpr int32 ActorProbeCycleSettleFrames = 12;
	// The seconds a mesh may have been off the screen for and still count as drawn (WasRecentlyRendered).
	constexpr float ActorProbeRenderedSeconds = 0.2f;
	// The priority of the probe's post-process volume: above the unbound volume of the sky, so its own settings win.
	constexpr float ActorProbeVolumePriority = 100.f;
	const TCHAR* ActorProbeGpu = TEXT("gpu");
	const TCHAR* ActorProbeCpu = TEXT("cpu");

	// What a run has reached: the model, the copies on the grid, the camera of the run, the frames it settles, the
	// frames it is measured, the control frame, the end. One stage per step of the ticker, so nothing is done twice.
	enum EActorProbeStage
	{
		ActorProbeStageModel,
		ActorProbeStageSpawn,
		ActorProbeStageCamera,
		ActorProbeStageSettle,
		ActorProbeStageMeasure,
		ActorProbeStageShot,
		ActorProbeStageCycle,
		ActorProbeStageEnd,
	};

	// One run of mw.actor_probe: what was asked, what was built, and the sums of the frames measured.
	struct FMwProbeRun
	{
		// The model file under Data Files, or the NPC_ record when Npc is set (File is empty then).
		FString File;
		FString Npc;
		FString Way;
		// The PNG of the control frame, empty when none was asked for.
		FString Shot;
		int32 Count = 1;
		int32 FramesLeft = 600;
		bool bQuit = false;
		// What the run logs itself as: mw.actor_probe and mw.anim_probe are the same run, and the lines of the cost
		// must say which of them measured what (runtime step 17).
		FString Tag = TEXT("actor_probe");
		// The group the copies play, and the time of it they are held at (-1: they play through it).
		FString Group = TEXT("idle");
		bool bAnim = false;
		float Freeze = -1.0f;
		// Frames of one loop to shoot, and where the cycle of them has reached.
		int32 Cycle = 0;
		int32 CycleIndex = 0;
		int32 CycleFrames = 0;
		bool bCycleShot = false;
		// How far the camera of the run stands from the copies, 0: the distance of the probe (the frames of a cycle
		// are taken closer, so the actor fills the frame).
		double CameraCm = 0.0;
		// The loop of the group the copies play, for the frames of the cycle.
		float LoopStart = 0.0f, LoopStop = 0.0f;
		// The local pose of the bones of the first copy at the previous frame of the cycle, to show the idle moving.
		TArray<FTransform> CycleBones;
		// What the run has reached (EActorProbeStage).
		int32 Stage = ActorProbeStageModel;
		// The parts the NPC was built from, and the frames left of the shot and of the settle.
		int32 Parts = 0;
		int32 ShotFrames = 0;
		int32 WaitFrames = ActorProbeWaitFrames;
		int32 SettleFrames = 0;
		int32 SettleWait = 0;
		TSharedPtr<FMwProbeModel> Model;
		// The copies that were spawned, the box around them all, and the flat way their grid was laid out.
		TArray<TWeakObjectPtr<AMwActorProbe>> Actors;
		TOptional<FBox> Bounds;
		FVector Forward = FVector::ForwardVector;
		// The view taken from the player: the volume that turns motion blur off, the pawn that was stopped, and the
		// movement mode that pawn was left in (to put it back when the run is over).
		TWeakObjectPtr<APostProcessVolume> Volume;
		TWeakObjectPtr<APawn> Pawn;
		TEnumAsByte<EMovementMode> PreviousMode = MOVE_None;
		bool bHeld = false;
		double Last = 0.0;
		double FrameMs = 0.0;
		double GameMs = 0.0;
		double GpuMs = 0.0;
		int32 Frames = 0;
		int64 BeforeMemory = 0;
	};

	// The run in progress (one at a time) and the models and materials of the probe, rooted for the whole process.
	TSharedPtr<FMwProbeRun> GActorProbeRun;
	UMwProbeAssets* GActorProbeAssets = nullptr;

	UMwProbeAssets* ActorProbeAssets()
	{
		if (!IsValid(GActorProbeAssets))
		{
			GActorProbeAssets = NewObject<UMwProbeAssets>(GetTransientPackage(), NAME_None, RF_Transient);
			GActorProbeAssets->AddToRoot();
			FString Error;
			if (!GActorProbeAssets->Library.Initialize(Error))
			{
				UE_LOG(LogMw, Warning, TEXT("actor_probe: %s: the actors would be untextured"), *Error);
			}
		}
		return GActorProbeAssets;
	}

	// The game world of the engine: the one a console command at startup meant, once it is loaded.
	UWorld* ProbeGameWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	// The material of one slot: its texture read from Data Files (kept while the model lives), the instance of the
	// probe's own library for it, else the neutral material.
	UMaterialInterface* ActorProbeMaterial(UMwProbeAssets& Assets, const FMwDataFiles& Files, FMwProbeModel& Model, const FMwSlotDesc& Desc)
	{
		const FString TextureKey = Desc.Texture.IsEmpty() ? FString() : MwTextureKey(Desc.Texture);
		UTexture2D* Texture = nullptr;
		FMwTextureInfo Info;
		if (!TextureKey.IsEmpty())
		{
			FMwLoadedTexture Loaded;
			FString Error;
			if (MwLoadTexture(Files, Desc.Texture, Loaded, Error))
			{
				Texture = Loaded.Format != PF_Unknown
					? FMwTextureBuilder::BuildCompressed(Loaded.Format, Loaded.Blocks, TEXT("actor_probe/") + TextureKey)
					: FMwTextureBuilder::Build(Loaded.Image, TEXT("actor_probe/") + TextureKey);
				Info = Loaded.Info;
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("actor_probe: texture %s: %s"), *Desc.Texture, *Error);
			}
		}
		if (Texture)
		{
			Model.Textures.Add(Texture);
			Assets.Textures.Add(Texture);
		}
		const EMwAlpha Mode = MwAlphaMode(Desc.Alpha, Info);
		UMaterialInterface* Material = Texture
			? Assets.Library.FindOrCreate(MwInstanceKey(TextureKey, Mode, Desc.bVertexColors), Mode, Desc.bVertexColors, Texture)
			: nullptr;
		return Material ? Material : Assets.Library.Neutral();
	}

	// The arrays the cpu way gives UpdateMeshSection, filled with the reference pose.
	void ActorProbeCpuSections(FMwProbeModel& Model)
	{
		for (const FMwSkinnedSection& Source : Model.Skinned.Sections)
		{
			FMwProbeSection& Section = Model.Sections.AddDefaulted_GetRef();
			Section.Positions.SetNumUninitialized(Source.Positions.Num());
			Section.Normals.SetNumUninitialized(Source.Positions.Num());
			Section.Uvs.SetNumUninitialized(Source.Positions.Num());
			Section.Colors.SetNumUninitialized(Source.Positions.Num());
			Section.Tangents.SetNumUninitialized(Source.Positions.Num());
			for (int32 V = 0; V < Source.Positions.Num(); ++V)
			{
				Section.Positions[V] = FVector(Source.Positions[V]);
				const FVector Normal = Source.Normals.IsValidIndex(V) ? FVector(Source.Normals[V]).GetSafeNormal() : FVector::UpVector;
				Section.Normals[V] = Normal;
				Section.Uvs[V] = Source.UVs.IsValidIndex(V) ? FVector2D(Source.UVs[V]) : FVector2D(0.0, 1.0);
				// The vertex colours of a skinned mesh are white (FMwSkeletalMeshBuilder), so they are here too.
				Section.Colors[V] = FLinearColor::White;
				FVector Side = FVector::CrossProduct(FVector::UpVector, Normal).GetSafeNormal();
				if (Side.IsNearlyZero())
				{
					Side = FVector::RightVector;
				}
				Section.Tangents[V] = FProcMeshTangent(float(Side.X), float(Side.Y), float(Side.Z));
			}
			for (const uint32 Index : Source.Indices)
			{
				Section.Indices.Add(int32(Index));
			}
		}
	}

	// What a model of the probe still needs once its skinned data is read: the reference pose of the bones, one
	// material per slot, the skeletal mesh of the gpu way or the sections of the cpu way, and its numbers.
	bool ActorProbeFinish(UWorld* World, const FMwDataFiles& Files, const TSharedPtr<FMwProbeModel>& Model, FString& Error)
	{
		UMwProbeAssets* Assets = ActorProbeAssets();
		// The reference pose of the bones in component space; the poses of the frame start as the reference.
		for (const FMwSkinnedBone& Bone : Model->Skinned.Bones)
		{
			Model->LocalPoses.Add(Bone.LocalPose);
		}
		MwBoneComponentSpace(Model->Skinned.Bones, Model->LocalPoses, Model->ReferenceSpace);
		// The shapes that draw with the same material are joined before the materials, the mesh and the cpu sections
		// are made, so all three follow the same sections (runtime step 18).
		Model->SectionsFrom = FMwSkeletalMeshBuilder::MergeSectionsByMaterial(Model->Skinned);
		for (const FMwSkinnedSection& Source : Model->Skinned.Sections)
		{
			const FMwSlotDesc* Desc = Model->Slots.Find(Source.Slot);
			UMaterialInterface* Material = Desc ? ActorProbeMaterial(*Assets, Files, *Model, *Desc) : Assets->Library.Neutral();
			Model->Materials.Add(Material);
			Assets->Materials.Add(Material);
			Model->Vertices += Source.Positions.Num();
		}
		if (Model->Way == ActorProbeGpu)
		{
			Model->Mesh = FMwSkeletalMeshBuilder::Build(World, Model->Skinned, Error);
			if (!Model->Mesh)
			{
				return false;
			}
			Assets->Meshes.Add(Model->Mesh);
		}
		else
		{
			ActorProbeCpuSections(*Model);
		}
		Model->Bones = Model->Skinned.Bones.Num();
		Model->SectionsBuilt = Model->Skinned.Sections.Num();
		return true;
	}

	// The model of a file for one way, built once and shared by every copy. Null with Error when it cannot be built.
	TSharedPtr<FMwProbeModel> ActorProbeModel(UWorld* World, const FMwDataFiles& Files, const FString& File, const FString& Way, FString& Error)
	{
		UMwProbeAssets* Assets = ActorProbeAssets();
		const FString Key = Way + TEXT(" ") + File.ToLower();
		if (const TSharedPtr<FMwProbeModel>* Found = Assets->Models.Find(Key))
		{
			return *Found;
		}
		const double Start = FPlatformTime::Seconds();
		TSharedPtr<FMwProbeModel> Model = MakeShared<FMwProbeModel>();
		Model->File = File;
		Model->Way = Way;
		Model->Skeleton = File;

		TArray<uint8> Bytes;
		FMwNif Nif;
		if (!Files.Read(File, Bytes))
		{
			Error = TEXT("not in Data Files");
			return nullptr;
		}
		if (!MwParseNif(Bytes, Nif, Error) || !MwNifToSkinned(Nif, Model->Skinned, Model->Slots, Error))
		{
			return nullptr;
		}
		Model->PartsBuilt = 1;
		if (!ActorProbeFinish(World, Files, Model, Error))
		{
			return nullptr;
		}
		Model->BuildMs = int32((FPlatformTime::Seconds() - Start) * 1000.0);
		Assets->Models.Add(Key, Model);
		return Model;
	}

	// A part of an NPC with the name to log when it cannot be placed: its part type, its BODY record and its model.
	struct FActorProbePart
	{
		FMwSkinnedPart Part;
		FString Name;
	};

	// A NIF of the build, read and parsed once: several parts of an NPC share a file (the skins of a race). The map
	// keeps them while the parts are placed; null with Error when the file is not in Data Files or does not parse.
	const FMwNif* ActorProbeNif(TMap<FString, TSharedPtr<FMwNif>>& Parsed, const FMwDataFiles& Files, const FString& File, FString& Error)
	{
		const FString Key = File.ToLower();
		if (const TSharedPtr<FMwNif>* Found = Parsed.Find(Key))
		{
			return Found->Get();
		}
		TArray<uint8> Bytes;
		if (!Files.Read(File, Bytes))
		{
			Error = FString::Printf(TEXT("%s: not in Data Files"), *File);
			return nullptr;
		}
		TSharedPtr<FMwNif> Nif = MakeShared<FMwNif>();
		if (!MwParseNif(Bytes, *Nif, Error))
		{
			Error = FString::Printf(TEXT("%s: %s"), *File, *Error);
			return nullptr;
		}
		Parsed.Add(Key, Nif);
		return Nif.Get();
	}

	// The skinned mesh of the parts of an NPC: the number of parts it was built from, 0 when nothing was placed.
	// MwPartsToSkinned stops at the first part it cannot place, so when it fails the parts are tried one by one:
	// every part that fails on its own is left out with a Warning naming it and the rest are placed.
	int32 ActorProbePlaceParts(const FMwNif& Skeleton, TConstArrayView<FActorProbePart> Parts, FMwSkinnedMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error)
	{
		TArray<FMwSkinnedPart> Placed;
		for (const FActorProbePart& Entry : Parts)
		{
			Placed.Add(Entry.Part);
		}
		if (MwPartsToSkinned(Skeleton, Placed, Out, Slots, Error))
		{
			return Placed.Num();
		}
		const FString Whole = Error;
		TArray<FMwSkinnedPart> Kept;
		for (const FActorProbePart& Entry : Parts)
		{
			FMwSkinnedMesh One;
			TMap<FName, FMwSlotDesc> OneSlots;
			FString OneError;
			if (!MwPartsToSkinned(Skeleton, TConstArrayView<FMwSkinnedPart>(&Entry.Part, 1), One, OneSlots, OneError))
			{
				UE_LOG(LogMw, Warning, TEXT("actor_probe: part %s: %s"), *Entry.Name, *OneError);
				continue;
			}
			Kept.Add(Entry.Part);
		}
		if (Kept.IsEmpty())
		{
			Error = Whole;
			return 0;
		}
		Out = FMwSkinnedMesh();
		Slots.Reset();
		return MwPartsToSkinned(Skeleton, Kept, Out, Slots, Error) ? Kept.Num() : 0;
	}

	// The model of an NPC_ record for one way, built once and shared by every copy: the person OpenMW assembles -
	// the base skeleton of its sex and every part of its race on the bone of the part, the head and the hair from
	// the record. A record with a model of its own (a beast race: base_animKnA.nif) is skinned to that NIF instead of
	// the skeleton of its race, and still wears its parts (npcanimation.cpp updateNpcBase). Null with Error when the
	// record or the skeleton is missing, or when no part of the NPC can be placed.
	TSharedPtr<FMwProbeModel> ActorProbeNpcModel(UWorld* World, const UMwGameInstance& Instance, const FString& Npc, const FString& Way, FString& Error, int32& OutParts)
	{
		UMwProbeAssets* Assets = ActorProbeAssets();
		const FString Key = FString::Printf(TEXT("npc %s %s"), *Npc, *Way);
		if (const TSharedPtr<FMwProbeModel>* Found = Assets->Models.Find(Key))
		{
			OutParts = (*Found)->PartsBuilt;
			return *Found;
		}
		const FMwEsmNpc* Record = Instance.Content.IsValid() ? Instance.Content->Npcs.Find(Npc) : nullptr;
		if (!Record)
		{
			Error = TEXT("no NPC_ record in the content");
			return nullptr;
		}
		const double Start = FPlatformTime::Seconds();
		TSharedPtr<FMwProbeModel> Model = MakeShared<FMwProbeModel>();
		Model->File = Npc;
		Model->Way = Way;
		TMap<FString, TSharedPtr<FMwNif>> Parsed;
		const FString SkeletonFile = MwNpcSkeletonFile(Record->Model, Record->bFemale);
		Model->Skeleton = SkeletonFile;
		const FMwNif* Skeleton = ActorProbeNif(Parsed, *Instance.DataFiles, SkeletonFile, Error);
		if (!Skeleton)
		{
			return nullptr;
		}
		TArray<FActorProbePart> Parts;
		{
			TArray<FMwEsmBodyPart> Bodies;
			Instance.Content->BodyParts.GenerateValueArray(Bodies);
			for (const MwBodies::FPart& Source : MwBodies::NpcParts(*Record, Bodies))
			{
				const FMwNif* Nif = ActorProbeNif(Parsed, *Instance.DataFiles, Source.Model, Error);
				if (!Nif)
				{
					UE_LOG(LogMw, Warning, TEXT("actor_probe npc %s: part %s: %s"), *Npc, *Source.Body, *Error);
					continue;
				}
				Parts.Add({{Nif, Source.Bone, Source.Filter}, FString::Printf(TEXT("%s %s (%s)"), *Source.Type, *Source.Body, *Source.Model)});
			}
		}
		OutParts = ActorProbePlaceParts(*Skeleton, Parts, Model->Skinned, Model->Slots, Error);
		Model->PartsBuilt = OutParts;
		if (!OutParts)
		{
			Error = FString::Printf(TEXT("no part of the NPC was placed: %s"), *Error);
			return nullptr;
		}
		if (!ActorProbeFinish(World, *Instance.DataFiles, Model, Error))
		{
			return nullptr;
		}
		Model->BuildMs = int32((FPlatformTime::Seconds() - Start) * 1000.0);
		Assets->Models.Add(Key, Model);
		return Model;
	}

	// The flat way the grid is laid out: the way the camera looked, its pitch taken out.
	FVector ActorProbeForward(const FRotator& View)
	{
		return ActorProbeFlat(View.Vector());
	}

	// The view of the run is taken from the player before anything is placed: the pawn of the start moves (it falls to
	// the ground of the cell, or flies), and a camera that moves takes the copies out of the frame they are measured
	// and shot in.
	void ActorProbeHoldView(UWorld* World, FMwProbeRun& Run)
	{
		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (!Controller || !Pawn)
		{
			return;
		}
		// No input of the player: neither the way of the pawn nor the look of the camera.
		Controller->SetIgnoreMoveInput(true);
		Controller->SetIgnoreLookInput(true);
		Controller->DisableInput(Controller);
		if (UCharacterMovementComponent* Walk = Pawn->FindComponentByClass<UCharacterMovementComponent>())
		{
			// A character is hung in the air where the camera is put: left walking or falling it would drop to the
			// ground and take the camera with it.
			Run.PreviousMode = Walk->MovementMode;
			Walk->SetMovementMode(MOVE_Flying);
			Walk->Velocity = FVector::ZeroVector;
			Walk->StopMovementImmediately();
		}
		else if (UPawnMovementComponent* Movement = Pawn->GetMovementComponent())
		{
			// The fly pawn of the map: its own movement, no gravity, but the speed the start left in it.
			Movement->StopMovementImmediately();
		}
		Run.Pawn = Pawn;
		Run.bHeld = true;
	}

	// The view back to the player when the run is over: the volume of the probe is gone and the pawn moves as before.
	void ActorProbeReleaseView(UWorld* World, FMwProbeRun& Run)
	{
		if (Run.Volume.IsValid())
		{
			Run.Volume->Destroy();
		}
		if (!Run.bHeld)
		{
			return;
		}
		if (APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr)
		{
			Controller->ResetIgnoreInputFlags();
			Controller->EnableInput(Controller);
		}
		if (APawn* Pawn = Run.Pawn.Get())
		{
			if (UCharacterMovementComponent* Walk = Pawn->FindComponentByClass<UCharacterMovementComponent>())
			{
				Walk->SetMovementMode(Run.PreviousMode);
			}
		}
	}

	// The camera of the run: the pawn is moved so that its own camera comes to From and looks along Rot (the eye of a
	// walking pawn hangs above the centre of its capsule, so the pawn itself does not come to From).
	void ActorProbePlaceCamera(UWorld* World, const FVector& From, const FRotator& Rot)
	{
		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (!Controller || !Pawn)
		{
			return;
		}
		// The turn first: the offset of the eye turns with the pawn, so the place to move it to is known only after it
		// has the pitch of the run.
		Pawn->SetActorRotation(Rot);
		Controller->SetControlRotation(Rot);
		const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
		const FVector Eye = Camera ? Camera->GetComponentLocation() - Pawn->GetActorLocation() : FVector::ZeroVector;
		Pawn->SetActorLocation(From - Eye, false, nullptr, ETeleportType::TeleportPhysics);
		Controller->SetViewTarget(Pawn);
	}

	// No motion blur on the frames of the run: an unbound post-process volume of its own, as AMwSky sets the look of
	// the map (the frames of a probe are judged by eye, and a moving camera smears them).
	void ActorProbeNoBlur(UWorld* World, FMwProbeRun& Run)
	{
		APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
		if (!Volume)
		{
			UE_LOG(LogMw, Warning, TEXT("actor_probe: no post-process volume: the frames keep their motion blur"));
			return;
		}
		Volume->bUnbound = true;
		Volume->Priority = ActorProbeVolumePriority;
		Volume->Settings.bOverride_MotionBlurAmount = true;
		Volume->Settings.MotionBlurAmount = 0.f;
		Run.Volume = Volume;
	}

	// Whether the copies of the run were drawn: the mesh of each seen recently by the renderer, and the centre of its
	// bounds inside the viewport. The proof that a frame shows what the probe spawned.
	void ActorProbeDrawn(UWorld* World, FMwProbeRun& Run)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		int32 SizeX = 0, SizeY = 0;
		if (Controller)
		{
			Controller->GetViewportSize(SizeX, SizeY);
		}
		int32 Rendered = 0, OnScreen = 0;
		for (int32 Index = 0; Index < Run.Actors.Num(); ++Index)
		{
			const AMwActorProbe* Actor = Run.Actors[Index].Get();
			const UPrimitiveComponent* Mesh = Actor ? Actor->ProbeMesh() : nullptr;
			const bool bRendered = Mesh && Mesh->WasRecentlyRendered(ActorProbeRenderedSeconds);
			FIntPoint Screen(-1, -1);
			bool bOnScreen = false;
			FVector2D Projected = FVector2D::ZeroVector;
			if (Controller && Actor && Controller->ProjectWorldLocationToScreen(Actor->ProbeBounds().GetCenter(), Projected))
			{
				Screen = FIntPoint(FMath::RoundToInt32(Projected.X), FMath::RoundToInt32(Projected.Y));
				bOnScreen = Screen.X >= 0 && Screen.Y >= 0 && Screen.X < SizeX && Screen.Y < SizeY;
			}
			Rendered += bRendered ? 1 : 0;
			OnScreen += bOnScreen ? 1 : 0;
			UE_LOG(LogMw, Display, TEXT("%s drawn index=%d rendered=%d screen=%d,%d on_screen=%d"), *Run.Tag,
				Index, bRendered ? 1 : 0, Screen.X, Screen.Y, bOnScreen ? 1 : 0);
		}
		UE_LOG(LogMw, Display, TEXT("%s drawn count=%d rendered=%d on_screen=%d"), *Run.Tag, Run.Actors.Num(), Rendered, OnScreen);
	}

	// What the sections of the first copy are really drawn with: a material whose parent is not compiled for skeletal
	// meshes is left out by the renderer of a USkeletalMeshComponent, which the drawn lines alone do not show (the gpu
	// way of the probe is then grey while the cpu way of the same actor is textured).
	void ActorProbeMaterials(const FMwProbeRun& Run)
	{
		const AMwActorProbe* Actor = Run.Actors.IsEmpty() ? nullptr : Run.Actors[0].Get();
		const UPrimitiveComponent* Mesh = Actor ? Actor->ProbeMesh() : nullptr;
		if (!Mesh)
		{
			return;
		}
		for (int32 Section = 0; Section < Mesh->GetNumMaterials(); ++Section)
		{
			UMaterialInterface* Material = Mesh->GetMaterial(Section);
			const UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
			const UMaterialInterface* Parent = Instance ? Instance->Parent : nullptr;
			UE_LOG(LogMw, Display, TEXT("%s material index=%d name=%s parent=%s"), *Run.Tag, Section,
				Material ? *Material->GetName() : TEXT("none"),
				Parent ? *Parent->GetName() : TEXT("none"));
		}
	}

	// The water the copies must keep out of: the water of the interior that is loaded, else the sea of the island map.
	double ActorProbeWaterZ(UWorld* World)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (!It->InteriorFile.IsEmpty() && It->Environment.IsSet() && It->Environment->WaterHeight.IsSet())
			{
				return MwCoords::ToUePosition(FVector(0.0, 0.0, It->Environment->WaterHeight.GetValue())).Z;
			}
		}
		const TOptional<double> Sea = AMwGameMode::MwWaterLevelZ(false, TOptional<double>());
		return Sea.IsSet() ? Sea.GetValue() : TNumericLimits<double>::Lowest();
	}

	// The point nearest to Middle whose ground is dry, within ActorProbeLandSearchCm of it. False when none is: the
	// run then keeps the point it was given.
	bool ActorProbeLandPoint(UWorld* World, const FVector& Middle, double WaterZ, FVector& Out)
	{
		double GroundZ = 0.0;
		if (MwProbeGroundZ(World, Middle, GroundZ) && GroundZ > WaterZ + ActorProbeLandMarginCm)
		{
			Out = Middle;
			return true;
		}
		// A square of points ActorProbeSpacingCm apart, the nearest dry one of them: the grid of a probe is small
		// next to a cell, so the land it is moved to is the land the camera was looking at.
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(ActorProbeLandSearchCm / ActorProbeSpacingCm));
		double Best = TNumericLimits<double>::Max();
		bool bFound = false;
		for (int32 Y = -Steps; Y <= Steps; ++Y)
		{
			for (int32 X = -Steps; X <= Steps; ++X)
			{
				if (X == 0 && Y == 0)
				{
					continue;
				}
				const double Distance = FMath::Square(double(X) * ActorProbeSpacingCm) + FMath::Square(double(Y) * ActorProbeSpacingCm);
				if (Distance >= Best)
				{
					continue;
				}
				const FVector Try = Middle + FVector(double(X) * ActorProbeSpacingCm, double(Y) * ActorProbeSpacingCm, 0.0);
				if (MwProbeGroundZ(World, Try, GroundZ) && GroundZ > WaterZ + ActorProbeLandMarginCm)
				{
					Best = Distance;
					Out = Try;
					bFound = true;
				}
			}
		}
		return bFound;
	}

	// The camera the copies are put in front of.
	bool ActorProbeCamera(UWorld* World, FVector& OutLocation, FRotator& OutRotation)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		if (!Controller)
		{
			return false;
		}
		if (Controller->PlayerCameraManager)
		{
			OutLocation = Controller->PlayerCameraManager->GetCameraLocation();
			OutRotation = Controller->PlayerCameraManager->GetCameraRotation();
			return true;
		}
		const APawn* Pawn = Controller->GetPawn();
		if (!Pawn)
		{
			return false;
		}
		OutLocation = Pawn->GetActorLocation();
		OutRotation = Controller->GetControlRotation();
		return true;
	}

	// What a run shows, in the log: the model file or the NPC record.
	FString ActorProbeSubject(const FMwProbeRun& Run)
	{
		return Run.Npc.IsEmpty() ? FString::Printf(TEXT("model=%s"), *Run.File) : FString::Printf(TEXT("npc=%s"), *Run.Npc);
	}

	// The end of a run that could not start: one error line, the exit code the command asked for, false to stop.
	bool ActorProbeFailed(const FMwProbeRun& Run, const FString& Why)
	{
		UE_LOG(LogMw, Error, TEXT("%s build %s mode=%s failed: %s"), *Run.Tag, *ActorProbeSubject(Run), *Run.Way, *Why);
		if (Run.bQuit)
		{
			// Only a forced exit keeps the failure status on Windows (as in CrawlDone).
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
		return false;
	}

	// The animation of a run (runtime step 17): the KF of the model, the bones of its mesh it drives, and the group
	// the copies play. The KF is read once per model and shared by every copy; the run only keeps the loop of the
	// group, which the frames of a cycle are spread over.
	bool ActorProbeAnim(FMwProbeRun& Run, const FMwDataFiles& Files)
	{
		if (!Run.Model->Anim.IsValid())
		{
			FString AnimError;
			Run.Model->Anim = MwAnimSource::Load(Files, Run.Model->Skeleton, AnimError);
			if (!Run.Model->Anim)
			{
				return ActorProbeFailed(Run, FString::Printf(TEXT("animation of %s: %s"), *Run.Model->Skeleton, *AnimError));
			}
			MwAnimSource::Bind(*Run.Model->Anim, Run.Model->Skinned, Run.Model->AnimBinding);
		}
		MwAnim::FGroup Loop;
		if (!Run.Model->Anim->Group(Run.Group, Loop))
		{
			return ActorProbeFailed(Run, FString::Printf(TEXT("no group %s in %s"), *Run.Group,
		                                                 *Run.Model->Anim->FilesLabel()));
		}
		Run.LoopStart = Loop.LoopStart;
		Run.LoopStop = Loop.LoopStop;
		if (Run.Cycle > 1 && Run.Freeze < 0.0f)
		{
			// The frames of a cycle hold the copies at a time of the group; the cycle itself moves them along it.
			Run.Freeze = Run.LoopStart;
		}
		UE_LOG(LogMw, Display, TEXT("%s anim kf=%s group=%s loop=%.3f..%.3f bones=%d/%d held=%d"), *Run.Tag,
			*Run.Model->Anim->FilesLabel(), *Run.Group, Run.LoopStart, Run.LoopStop, Run.Model->AnimBinding.Matched,
			Run.Model->Anim->NumBones(), Run.Freeze >= 0.0f ? 1 : 0);
		return true;
	}

	// The PNG of the frame of the cycle: the shot asked for, with the number of the frame before its suffix.
	FString ActorProbeCycleShot(const FMwProbeRun& Run, int32 Index)
	{
		const FString Extension = FPaths::GetExtension(Run.Shot, true);
		return FString::Printf(TEXT("%s_%d%s"), *FPaths::GetBaseFilename(Run.Shot, false), Index, *Extension);
	}

	// The copies at the time of the loop that the frame Index of the cycle shows (runtime step 17).
	void ActorProbeSetCycleTime(FMwProbeRun& Run, int32 Index)
	{
		const float At = Run.LoopStart + (Run.LoopStop - Run.LoopStart) * (float(Index) / float(Run.Cycle));
		for (int32 Copy = 0; Copy < Run.Actors.Num(); ++Copy)
		{
			if (AMwActorProbe* Actor = Run.Actors[Copy].Get())
			{
				Actor->SetAnimTime(At);
			}
		}
	}

	// One step of mw.actor_probe: the stage the run has reached is worked and moved on; false when the run is over,
	// the copies measured and drawn and the control frame asked for (or when the run could not start).
	bool ActorProbeStep(FMwProbeRun& Run)
	{
		UWorld* World = ProbeGameWorld();
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		if (!Instance || !Mode || !Mode->IsSceneReady())
		{
			// The scene of the map is not up yet: wait for it.
			if (--Run.WaitFrames > 0)
			{
				return true;
			}
			return ActorProbeFailed(Run, TEXT("the scene of the map is not ready"));
		}
		if (Run.Stage == ActorProbeStageModel)
		{
			Run.Stage = ActorProbeStageSpawn;
			// The Data Files of the run (already open when the world was built from them, but a map that took its
			// meshes from the cache has them closed).
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives))
			{
				return ActorProbeFailed(Run, Instance->DataFilesError.IsEmpty() ? TEXT("no Data Files") : *Instance->DataFilesError);
			}
			// An NPC is assembled from its record and its BODY records: the content of the load order is needed too.
			if (!Run.Npc.IsEmpty() && (!Instance->EnsureContent(Paths.ContentFiles) || !Instance->Content.IsValid()))
			{
				return ActorProbeFailed(Run, Instance->ContentError.IsEmpty() ? TEXT("no Content") : *Instance->ContentError);
			}
			FString Error;
			Run.Model = Run.Npc.IsEmpty()
				? ActorProbeModel(World, *Instance->DataFiles, Run.File, Run.Way, Error)
				: ActorProbeNpcModel(World, *Instance, Run.Npc, Run.Way, Error, Run.Parts);
			if (!Run.Model)
			{
				return ActorProbeFailed(Run, FString::Printf(TEXT("%s: %s"), *ActorProbeSubject(Run), *Error));
			}
			if (Run.Npc.IsEmpty())
			{
				UE_LOG(LogMw, Display, TEXT("%s build model=%s mode=%s ms=%d bones=%d sections_from=%d sections=%d vertices=%d"), *Run.Tag,
					*Run.File, *Run.Way, Run.Model->BuildMs, Run.Model->Bones, Run.Model->SectionsFrom, Run.Model->SectionsBuilt, Run.Model->Vertices);
			}
			else
			{
				UE_LOG(LogMw, Display, TEXT("%s build npc=%s mode=%s parts=%d ms=%d bones=%d sections_from=%d sections=%d vertices=%d"), *Run.Tag,
					*Run.Npc, *Run.Way, Run.Parts, Run.Model->BuildMs, Run.Model->Bones, Run.Model->SectionsFrom, Run.Model->SectionsBuilt, Run.Model->Vertices);
			}
			if (Run.bAnim && !ActorProbeAnim(Run, *Instance->DataFiles))
			{
				return false;
			}
			return true;
		}
		if (Run.Stage == ActorProbeStageSpawn)
		{
			FVector Camera;
			FRotator View;
			if (!ActorProbeCamera(World, Camera, View))
			{
				if (--Run.WaitFrames > 0)
				{
					return true;
				}
				return ActorProbeFailed(Run, TEXT("no camera to lay the grid in front of"));
			}
			// The view is taken from the player before the copies are put: what follows places the camera once, and a
			// pawn that keeps moving would walk the copies out of it.
			ActorProbeHoldView(World, Run);
			const int32 Side = int32(FMath::CeilToDouble(FMath::Sqrt(double(Run.Count))));
			Run.Forward = ActorProbeForward(View);
			FVector Middle = Camera + Run.Forward * ActorProbeCameraCm;
			// The point the camera looks at can be water (the start of Seyda Neen at -2,-9 is): the copies are put on
			// dry ground near it, so the run shows actors standing, not swimming.
			const double WaterZ = ActorProbeWaterZ(World);
			FVector Land = Middle;
			if (ActorProbeLandPoint(World, Middle, WaterZ, Land) && !Land.Equals(Middle, 1.0))
			{
				UE_LOG(LogMw, Display, TEXT("%s land from=%s to=%s water=%.0f"), *Run.Tag, *Middle.ToString(), *Land.ToString(), WaterZ);
			}
			else if (Land.Equals(Middle, 1.0))
			{
				UE_LOG(LogMw, Display, TEXT("%s land at=%s water=%.0f"), *Run.Tag, *Middle.ToString(), WaterZ);
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("%s: no dry ground within %.0f cm of %s: the copies stand where they were put"), *Run.Tag,
					ActorProbeLandSearchCm, *Middle.ToString());
			}
			Middle = Land;
			Run.BeforeMemory = int64(FPlatformMemory::GetStats().UsedPhysical);
			FVector First = FVector::ZeroVector;
			int32 Stood = 0;
			for (int32 Copy = 0; Copy < Run.Count; ++Copy)
			{
				const FVector Point = MwProbeGridPoint(Middle, Run.Forward, Copy, Side);
				FActorSpawnParameters Params;
				Params.Name = MakeUniqueObjectName(World, AMwActorProbe::StaticClass(), FName(*FString::Printf(TEXT("MwActorProbe_%d"), Copy)));
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				AMwActorProbe* Actor = World->SpawnActor<AMwActorProbe>(AMwActorProbe::StaticClass(), FTransform(Point), Params);
				if (!Actor)
				{
					UE_LOG(LogMw, Warning, TEXT("%s: copy %d not spawned"), *Run.Tag, Copy);
					continue;
				}
				if (Run.Way == ActorProbeGpu)
				{
					Actor->ShowGpu(Run.Model->Mesh, Run.Model->Materials);
					if (Run.bAnim)
					{
						// The phase of a copy is seeded by its place on the grid, as the phase of an actor of the world is
						// seeded by its reference: the copies do not all breathe in step.
						const float Phase = MwAnimSource::PhaseOf(FString::Printf(TEXT("%s_%d"), *ActorProbeSubject(Run), Copy), Point);
						if (!Actor->PlayAnim(Run.Model->Anim, Run.Model->AnimBinding, Run.Group, Phase, Run.Freeze))
						{
							UE_LOG(LogMw, Warning, TEXT("%s: copy %d: no animation"), *Run.Tag, Copy);
						}
					}
				}
				else
				{
					Actor->ShowCpu(Run.Model);
				}
				// Every copy stands on the ground under its point of the grid, not on the height of the camera the
				// start left it at.
				double GroundZ = 0.0;
				if (MwProbeGroundZ(World, Point, GroundZ))
				{
					Actor->SetActorLocation(MwProbeStandPoint(Actor->ProbeBounds(), Actor->GetActorLocation(), GroundZ), false, nullptr, ETeleportType::TeleportPhysics);
					++Stood;
					if (GroundZ <= WaterZ + ActorProbeLandMarginCm)
					{
						UE_LOG(LogMw, Warning, TEXT("%s: copy %d stands %.0f cm under the water at %s"), *Run.Tag, Copy, WaterZ - GroundZ, *Point.ToString());
					}
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("%s: copy %d: no ground within %.0f cm of %s"), *Run.Tag, Copy, ActorProbeTraceDownCm, *Point.ToString());
				}
				if (Run.Actors.IsEmpty())
				{
					First = Actor->GetActorLocation();
				}
				Run.Actors.Add(Actor);
				const FBox Box = Actor->ProbeBounds();
				if (Run.Bounds.IsSet())
				{
					*Run.Bounds += Box;
				}
				else
				{
					Run.Bounds = Box;
				}
			}
			if (!Run.Bounds.IsSet())
			{
				return ActorProbeFailed(Run, TEXT("no copy of the model was spawned"));
			}
			Run.Stage = ActorProbeStageCamera;
			UE_LOG(LogMw, Display, TEXT("%s spawn %s mode=%s count=%d grid=%dx%d first=%s stood=%d bounds=%s"), *Run.Tag,
				*ActorProbeSubject(Run), *Run.Way, Run.Count, Side, Side, *First.ToString(), Stood, *Run.Bounds->ToString());
			return true;
		}
		if (Run.Stage == ActorProbeStageCamera)
		{
			// The grid was laid out in front of wherever the camera happened to be; the camera of the run is put at a
			// fixed point looking at the centre of the copies, so every run of the probe shows the same thing.
			const FTransform Look = MwProbeCameraView(Run.Bounds.GetValue(), Run.Forward,
				Run.CameraCm > 0.0 ? Run.CameraCm : ActorProbeCameraCm);
			ActorProbePlaceCamera(World, Look.GetLocation(), Look.Rotator());
			ActorProbeNoBlur(World, Run);
			Run.SettleFrames = ActorProbeSettleFrames;
			Run.SettleWait = ActorProbeIdleFrames;
			Run.Stage = ActorProbeStageSettle;
			UE_LOG(LogMw, Display, TEXT("%s camera %s mode=%s at=%s pitch=%.1f ground=%.0f settle=%d"), *Run.Tag,
				*ActorProbeSubject(Run), *Run.Way, *Look.GetLocation().ToString(), Look.Rotator().Pitch, Run.Bounds->Min.Z, ActorProbeSettleFrames);
			return true;
		}
		if (Run.Stage == ActorProbeStageSettle)
		{
			// The settle is not counted while the ring of cells around the new point is still loading (as mw.shots
			// waits after a camera cut), but it does not wait for a ring that never comes idle.
			const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			if (Loader && !Loader->IsIdle() && --Run.SettleWait > 0)
			{
				return true;
			}
			if (--Run.SettleFrames > 0)
			{
				return true;
			}
			Run.Stage = ActorProbeStageMeasure;
			Run.Last = FPlatformTime::Seconds();
			return true;
		}
		if (Run.Stage == ActorProbeStageMeasure)
		{
			// The frame numbers are read the way mw.fly reads them: the time since the last step, the engine's own
			// game-thread time and the GPU cycles of the frame that ended.
			const double Now = FPlatformTime::Seconds();
			Run.FrameMs += (Now - Run.Last) * 1000.0;
			Run.Last = Now;
			Run.GameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
			Run.GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			++Run.Frames;
			if (--Run.FramesLeft > 0)
			{
				return true;
			}
			const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
			const double Taken = Run.Frames > 0 ? double(Run.Frames) : 1.0;
			UE_LOG(LogMw, Display, TEXT("%s done %s mode=%s count=%d frames=%d frame_ms=%.3f game_thread_ms=%.3f gpu_ms=%.3f mem_used_mb=%.0f mem_delta_mb=%.0f"), *Run.Tag,
				*ActorProbeSubject(Run), *Run.Way, Run.Count, Run.Frames, Run.FrameMs / Taken, Run.GameMs / Taken, Run.GpuMs / Taken,
				double(Memory.UsedPhysical) / (1024.0 * 1024.0), double(int64(Memory.UsedPhysical) - Run.BeforeMemory) / (1024.0 * 1024.0));
			// The proof that the copies were really drawn, before the control frame is asked for.
			ActorProbeDrawn(World, Run);
			ActorProbeMaterials(Run);
			if (!Run.Shot.IsEmpty())
			{
				// The control frame of the run, taken the way mw.shots takes its frames: the request is served at the end
				// of a later frame, so the copies and the camera stay until the frame is written.
				Run.Stage = ActorProbeStageShot;
				Run.ShotFrames = ActorProbeShotFrames;
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Run.Shot), true);
				FScreenshotRequest::RequestScreenshot(Run.Shot, false, false);
				UE_LOG(LogMw, Display, TEXT("%s shot file=%s"), *Run.Tag, *Run.Shot);
				return true;
			}
		}
		else if (Run.Stage == ActorProbeStageShot)
		{
			if (--Run.ShotFrames > 0)
			{
				return true;
			}
			if (Run.Cycle > 1)
			{
				// The frames of one loop of the group, the control frame taken (runtime step 17).
				Run.Stage = ActorProbeStageCycle;
				Run.CycleIndex = 0;
				Run.bCycleShot = false;
				ActorProbeSetCycleTime(Run, 0);
				Run.CycleFrames = ActorProbeCycleSettleFrames;
				UE_LOG(LogMw, Display, TEXT("%s cycle frames=%d loop=%.3f..%.3f"), *Run.Tag, Run.Cycle, Run.LoopStart, Run.LoopStop);
				return true;
			}
		}
		else if (Run.Stage == ActorProbeStageCycle)
		{
			// The copies are held at a time of the group: the pose is given a few frames to reach the mesh and the
			// renderer, the frame is asked for the way mw.shots asks for its own, and the next time of the loop is
			// set only when that frame is written.
			if (--Run.CycleFrames > 0)
			{
				return true;
			}
			if (!Run.bCycleShot)
			{
				const FString File = ActorProbeCycleShot(Run, Run.CycleIndex);
				FScreenshotRequest::RequestScreenshot(File, false, false);
				// The bones of the first copy say what the picture of the frame shows: the idle of the group has
				// carried them somewhere else than the frame before (runtime step 17). The turns matter as much as
				// the places: the idle of a creature turns its claws and hardly moves them.
				TArray<FTransform> Poses;
				if (AMwActorProbe* First = Run.Actors.Num() ? Run.Actors[0].Get() : nullptr)
				{
					First->AnimBonePoses(Poses);
				}
				double MaxMove = 0.0;
				double MaxTurn = 0.0;
				int32 Moved = 0;
				if (Run.CycleBones.Num() == Poses.Num())
				{
					for (int32 Bone = 0; Bone < Poses.Num(); ++Bone)
					{
						const double Distance = FVector::Dist(Poses[Bone].GetTranslation(), Run.CycleBones[Bone].GetTranslation());
						const double Turn = FMath::RadiansToDegrees(2.0 * FMath::Acos(
							FMath::Clamp(FMath::Abs(Poses[Bone].GetRotation() | Run.CycleBones[Bone].GetRotation()), 0.0, 1.0)));
						if (Distance > 0.5 || Turn > 1.0)
						{
							++Moved;
						}
						MaxMove = FMath::Max(MaxMove, Distance);
						MaxTurn = FMath::Max(MaxTurn, Turn);
					}
				}
				Run.CycleBones = Poses;
				UE_LOG(LogMw, Display, TEXT("%s cycle frame=%d at=%.3f at_bones=%d moved=%d max_cm=%.2f max_deg=%.2f first=%s file=%s"), *Run.Tag,
					Run.CycleIndex, Run.LoopStart + (Run.LoopStop - Run.LoopStart) * (float(Run.CycleIndex) / float(Run.Cycle)),
					Poses.Num(), Moved, MaxMove, MaxTurn,
					Poses.Num() ? *Poses[0].GetTranslation().ToString() : TEXT("none"), *File);
				Run.bCycleShot = true;
				Run.CycleFrames = ActorProbeShotFrames;
				return true;
			}
			Run.bCycleShot = false;
			if (++Run.CycleIndex >= Run.Cycle)
			{
				Run.Stage = ActorProbeStageEnd;
			}
			else
			{
				ActorProbeSetCycleTime(Run, Run.CycleIndex);
				Run.CycleFrames = ActorProbeCycleSettleFrames;
				return true;
			}
		}
		// The run is over: the view back to the player, the exit the command asked for, and false, so the ticker stops
		// and the done line stays a single one.
		ActorProbeReleaseView(World, Run);
		if (Run.bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(false, 0);
		}
		return false;
	}
}

// One run of either probe: the same stages and the same numbers, with the animation of runtime step 17 on
// (mw.anim_probe) or off (mw.actor_probe).
void MwActorProbeStart(const TArray<FString>& Args, bool bAnimProbe)
{
	const TCHAR* Name = bAnimProbe ? TEXT("mw.anim_probe") : TEXT("mw.actor_probe");
	FMwProbeRun Run;
	Run.Way = ActorProbeGpu;
	if (bAnimProbe)
	{
		Run.Tag = TEXT("anim_probe");
		Run.bAnim = true;
	}
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("model="), Run.File);
		FParse::Value(*Arg, TEXT("npc="), Run.Npc);
		FParse::Value(*Arg, TEXT("count="), Run.Count);
		FParse::Value(*Arg, TEXT("mode="), Run.Way);
		FParse::Value(*Arg, TEXT("frames="), Run.FramesLeft);
		FParse::Value(*Arg, TEXT("shot="), Run.Shot);
		FParse::Value(*Arg, TEXT("group="), Run.Group);
		FParse::Value(*Arg, TEXT("cycle="), Run.Cycle);
		FParse::Value(*Arg, TEXT("time="), Run.Freeze);
		FParse::Value(*Arg, TEXT("dist="), Run.CameraCm);
	}
	Run.bQuit = Args.Contains(TEXT("quit"));
	if (Args.Contains(TEXT("noanim")))
	{
		// The same copies, the same camera, no animation: what the idle of the step costs is the difference.
		Run.bAnim = false;
	}
	Run.Count = FMath::Max(Run.Count, 1);
	Run.FramesLeft = FMath::Max(Run.FramesLeft, 1);
	Run.Cycle = FMath::Max(Run.Cycle, 0);
	Run.Way = Run.Way.ToLower();
	Run.Npc = Run.Npc.ToLower();
	Run.Group = Run.Group.ToLower();
	if (!Run.Shot.IsEmpty())
	{
		Run.Shot = FPaths::ConvertRelativePathToFull(Run.Shot);
	}
	if ((Run.File.IsEmpty() && Run.Npc.IsEmpty()) || (Run.Way != ActorProbeGpu && Run.Way != ActorProbeCpu))
	{
		UE_LOG(LogMw, Warning, TEXT("%s: model=<path under Data Files> or npc=<id> count=<n> mode=%s or %s frames=<n> shot=<absolute file.png> [quit]"), Name, ActorProbeGpu, ActorProbeCpu);
		if (Run.bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
		return;
	}
	if (Run.Cycle > 1 && Run.Shot.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("%s: cycle=<n> needs shot=<absolute file.png>: the frames are written next to it"), Name);
		Run.Cycle = 0;
	}
	if (Run.bAnim && Run.Way != ActorProbeGpu)
	{
		// The cpu way of step 13 writes its own vertices from the bone poses; it has no anim instance to hold.
		UE_LOG(LogMw, Warning, TEXT("%s: mode=%s has no animation: the copies stand in the reference pose"), Name, ActorProbeCpu);
		Run.bAnim = false;
	}
	if (GActorProbeRun.IsValid())
	{
		UE_LOG(LogMw, Warning, TEXT("%s: a probe is already running (%s %s)"), Name, *GActorProbeRun->Way, *ActorProbeSubject(*GActorProbeRun));
		return;
	}
	UE_LOG(LogMw, Display, TEXT("%s start %s mode=%s count=%d frames=%d anim=%d group=%s cycle=%d"), *Run.Tag,
		*ActorProbeSubject(Run), *Run.Way, Run.Count, Run.FramesLeft, Run.bAnim ? 1 : 0, *Run.Group, Run.Cycle);
	GActorProbeRun = MakeShared<FMwProbeRun>(MoveTemp(Run));
	// -ExecCmds runs before the game world exists: wait for it, then work one stage per frame; false, and the run is
	// over, stops the ticker (the done line of a run is a single one).
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
	{
		FMwProbeRun& Run = *GActorProbeRun;
		const bool bAgain = ActorProbeStep(Run);
		if (!bAgain)
		{
			GActorProbeRun.Reset();
		}
		return bAgain;
	}));
}

static FAutoConsoleCommandWithWorldAndArgs GMwActorProbe(
	TEXT("mw.actor_probe"),
	TEXT("Shows copies of one skinned actor on the ground in front of the camera and measures the two ways of skinning "
		"them: mw.actor_probe model=<path under Data Files> count=<n> mode=gpu|cpu frames=<n, default 600> "
		"[shot=<absolute file.png>] [quit]; npc=<id> in place of model= shows a NPC_ record assembled from its body "
		"parts; the view is taken from the player (the pawn is stopped, motion blur is turned off) and the camera is "
		"placed to look at the centre of the copies, which are then logged as drawn or not; shot takes a control frame "
		"after that check; quit exits afterwards (code 1 when the actor cannot be built)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwActorProbeStart(Args, false);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwAnimProbe(
	TEXT("mw.anim_probe"),
	TEXT("Copies of one actor playing a group of their KF, measured the way mw.actor_probe measures them (runtime "
		"step 17): mw.anim_probe model=<path under Data Files>|npc=<id> count=<n> group=idle frames=<n, default 600> "
		"[shot=<absolute file.png>] [cycle=<frames of one loop to shoot>] [time=<held time of the group>] [noanim] "
		"[quit]; the KF of the model is the x-prefixed file of the same name, as OpenMW names it; cycle writes "
		"<shot>_<i>.png for every frame of the loop, with the copies held at that time of it; dist=<cm> stands the "
		"camera that far from the copies (the frames of a cycle are taken closer); noanim measures the "
		"same copies without animation"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwActorProbeStart(Args, true);
	}));
