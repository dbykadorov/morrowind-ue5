#pragma once

#include "CoreMinimal.h"
#include "Build/MwMaterialLibrary.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Data/MwAnimSource.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "MwActorProbe.generated.h"

class UMaterialInterface;
class UPrimitiveComponent;
class USkeletalMesh;
class UWorld;
class USkeletalMeshComponent;
class UProceduralMeshComponent;
class UTexture2D;
class UMwAnimInstance;

// Runtime step 13: the two ways of showing a skinned actor, measured against each other by mw.actor_probe.
//   gpu: a USkeletalMeshComponent with the USkeletalMesh of FMwSkeletalMeshBuilder, no animation (the reference
//        pose): the engine skins it on the GPU.
//   cpu: a UProceduralMeshComponent whose vertices are skinned on the CPU every frame from the bone poses and the
//        influences of FMwSkinnedMesh - the cost the animation of stage 2 will have.
// A model is built once per (file, way) and shared by every copy of the probe (World/MwActorProbe.cpp); an NPC
// record assembled from its body parts the same way, once per (id, way).
// A run also takes the view it measures: the pawn of the player is stopped, the copies stand on the ground of the
// cell, and the camera is placed at a fixed point looking at them, so the measured frames and the control frame show
// the same thing (World/MwActorProbe.cpp).

// The component-space pose of every bone from its local pose (a bone hangs on its parent, bone 0 on the component).
void MwBoneComponentSpace(const TArray<FMwSkinnedBone>& Bones, TConstArrayView<FTransform> LocalPoses, TArray<FTransform>& OutComponentSpace);
// For every bone the matrix a vertex weighted to it goes through: the pose of the bone in the reference undone, then
// its current component-space pose. Under the reference poses every matrix is the identity.
void MwSkinningMatrices(TConstArrayView<FTransform> ReferenceSpace, TConstArrayView<FTransform> ComponentSpace, TArray<FMatrix>& OutSkinning);
// The NIF an NPC is skinned to, as OpenMW chooses it: the model of the record when it has one (a creature-like
// NPC), else the base skeleton of its sex. A Data Files path: lower case, forward slashes.
FString MwNpcSkeletonFile(const FString& RecordModel, bool bFemale);

// The geometry of a probe run: the copies on a square grid ActorProbeSpacingCm apart, the camera of the run
// ActorProbeCameraCm from the centre of that grid horizontally and ActorProbeCameraUpCm above the ground the copies
// stand on, pitched down at the centre of their bounds.
inline constexpr double ActorProbeSpacingCm = 200.0;
inline constexpr double ActorProbeCameraCm = 600.0;
inline constexpr double ActorProbeCameraUpCm = 200.0;
// The ray that finds the ground under a point of the grid: from ActorProbeTraceUpCm above it to
// ActorProbeTraceDownCm under it.
inline constexpr double ActorProbeTraceUpCm = 5000.0;
inline constexpr double ActorProbeTraceDownCm = 5000.0;

// The place of one copy on the grid: Side by Side points centred on Middle, the rows along Forward (only its flat
// direction is used) and the columns across it.
FVector MwProbeGridPoint(const FVector& Middle, const FVector& Forward, int32 Index, int32 Side);
// Where an actor at Location goes so that the bottom of its Bounds stands on GroundZ: only its own Z changes.
FVector MwProbeStandPoint(const FBox& Bounds, const FVector& Location, double GroundZ);
// The ground under a point of the grid: the first hit of that ray on the visibility channel (the terrain and the
// models of the cells answer to it). False when nothing does: the copy then keeps the height it was spawned at.
bool MwProbeGroundZ(UWorld* World, const FVector& Point, double& OutZ);
// The camera of a run seen from the grid: the transform (rotation, location) of a camera ActorProbeCameraCm back
// along Forward from the centre of Bounds, ActorProbeCameraUpCm above the ground its bottom is on, looking at the
// centre. The pitch is down, so the copies fill the frame instead of the sky.
FTransform MwProbeCameraView(const FBox& Bounds, const FVector& Forward, double DistanceCm = ActorProbeCameraCm);

// One section skinned on the CPU, as MwSkin::SkinPoints places it: position = the sum over the influences of
// weight * (BoneComponentSpace * InverseReference) applied to the reference position, normals the same without
// translation. A vertex no bone weights keeps its reference position.
void MwSkinSection(const FMwSkinnedSection& Section, TConstArrayView<FMatrix> Skinning, TArray<FVector>& OutPositions, TArray<FVector>& OutNormals);

// The arrays the cpu way gives UpdateMeshSection for one section: the topology, UVs, colours and tangents once, the
// positions and normals of the frame written into them every frame.
struct FMwProbeSection
{
	TArray<FVector> Positions;
	TArray<FVector> Normals;
	TArray<FVector2D> Uvs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<int32> Indices;
};

// One model of the probe: the data every copy shares, built once per (file, way) or per (npc, way).
struct FMwProbeModel
{
	// The file under Data Files, or the lower-cased id of the NPC_ record it was assembled from.
	FString File;
	FString Way;
	// The skinned data of the file (bones, sections, slot names).
	FMwSkinnedMesh Skinned;
	// What every slot of it is made of (MwNifSkinned): the texture and the alpha mode of its material.
	TMap<FName, FMwSlotDesc> Slots;
	// The bones of the reference pose in component space; the current poses are the reference ones (no animation
	// yet), and the matrices of the frame are made from them.
	TArray<FTransform> ReferenceSpace;
	TArray<FTransform> LocalPoses;
	TArray<FTransform> ComponentSpace;
	TArray<FMatrix> Skinning;
	// The gpu way: the mesh of FMwSkeletalMeshBuilder and one material per section.
	TObjectPtr<USkeletalMesh> Mesh = nullptr;
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	// The textures of those materials, kept while the model lives.
	TArray<TObjectPtr<UTexture2D>> Textures;
	// The cpu way: one procedural section per shape.
	TArray<FMwProbeSection> Sections;
	// The NIF the mesh was built from: the file of a model of a file, the skeleton of an NPC (the KF of runtime
	// step 17 is named after it).
	FString Skeleton;
	// The KF of the model and the bones of the mesh it drives (runtime step 17): loaded when a run asks for
	// animation, shared by every copy of the model.
	TSharedPtr<FMwAnimSource> Anim;
	FMwAnimBinding AnimBinding;
	int32 BuildMs = 0;
	int32 Vertices = 0;
	int32 Bones = 0;
	int32 SectionsBuilt = 0;
	// The sections the skinned data had before the shapes of one material were joined into them (runtime step 18).
	int32 SectionsFrom = 0;
	// The parts the model was assembled from: one for a NIF that is its own skeleton, several for a person.
	int32 PartsBuilt = 0;
};

// An actor showing one skinned model in one of the two ways.
UCLASS()
class AMwActorProbe : public AActor
{
	GENERATED_BODY()

public:
	AMwActorProbe();

	virtual void Tick(float DeltaSeconds) override;

	// The gpu way: the shared mesh, one material per section, no animation.
	void ShowGpu(USkeletalMesh* Mesh, TConstArrayView<TObjectPtr<UMaterialInterface>> InMaterials);
	// The cpu way: the shared model skinned into a procedural mesh every frame.
	void ShowCpu(const TSharedPtr<FMwProbeModel>& Model);
	// The cpu skinning of one frame: the bone poses to component space, the matrices, the vertices, UpdateMeshSection.
	void SkinCpu();
	// The idle of runtime step 17: the KF of the model on an anim instance of the copy's own. FreezeTime at or above
	// 0 holds the copy at that time of the group instead of playing it.
	UMwAnimInstance* PlayAnim(const TSharedPtr<FMwAnimSource>& Source, const FMwAnimBinding& Binding,
		const FString& Group, float Phase, float FreezeTime);
	// The time of the group a held copy is put at (the frames of a cycle).
	void SetAnimTime(float Time);
	// The local pose of the bones the KF drives, in the order of the bones of the KF: the frames of a cycle are
	// told apart by these poses as well as by the picture (the idle of a creature turns its bones, it hardly
	// moves them).
	void AnimBonePoses(TArray<FTransform>& OutPoses) const;
	// The component the copy is drawn with: the skeletal mesh of the gpu way, the procedural mesh of the cpu way.
	UPrimitiveComponent* ProbeMesh() const;
	// The bounds of the copy: its mesh component answers to no collision (the copies are only shown), and the bounds of
	// an actor leave such components out unless they are asked for.
	FBox ProbeBounds() const { return GetComponentsBoundingBox(true); }

private:
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> GpuComponent;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> CpuComponent;
	TSharedPtr<FMwProbeModel> Model;
	// The animation of the copy, when the run asked for one.
	UPROPERTY()
	TObjectPtr<UMwAnimInstance> AnimInstance;
};

// The probe's own material library and the models it built, rooted for the whole process: nothing else keeps the
// meshes, materials and textures of a model alive. The UPROPERTY arrays are what the collector sees; the model
// structs only point at the same objects.
UCLASS()
class UMwProbeAssets : public UObject
{
	GENERATED_BODY()

public:
	FMwMaterialLibrary Library;
	TMap<FString, TSharedPtr<FMwProbeModel>> Models;

	UPROPERTY()
	TArray<TObjectPtr<USkeletalMesh>> Meshes;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	UPROPERTY()
	TArray<TObjectPtr<UTexture2D>> Textures;
};
