#pragma once

#include "CoreMinimal.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Data/MwMaterialDesc.h"
#include "Data/MwSkin.h"

struct FMwNif;

// One NIF that dresses a skeleton, as OpenMW attaches a body part (components/sceneutil/attach.cpp). A skinned part
// keeps only the shapes whose name, or the name of a node above them, starts with Filter or "tri " + Filter (no
// filter: all), and finds their bones by name in the skeleton. A part without a skin hangs whole (its root's own
// transform kept) on the skeleton's bone AttachBone (none: on the skeleton's root space, as a creature's own
// shapes); on a bone whose name has "Left" in it, it is mirrored in x.
struct FMwSkinnedPart
{
	const FMwNif* Nif = nullptr;
	FString AttachBone;
	FString Filter;
};

// Skinned meshes from NIFs (runtime step 13). Every node of the skeleton NIF is a bone (the file's node pose is the
// reference pose, the root's own transform kept, as OpenMW keeps it). A skinned shape is placed by OpenMW's rule
// (MwSkin::SkinPoints) and weighted to its bones; a shape without a skin is rigid on its bone. Shapes are chosen as
// for static meshes (visible, not "Tri Shadow"); one section per shape, its slot described as the static path
// describes it (MwSlotRecordJson). Unreal axes, cm. The skeleton's own shapes are used only when the skeleton is
// also one of the parts.
bool MwPartsToSkinned(const FMwNif& Skeleton, TConstArrayView<FMwSkinnedPart> Parts, FMwSkinnedMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error);
// A creature: the NIF is its own skeleton and its only part.
bool MwNifToSkinned(const FMwNif& Nif, FMwSkinnedMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error);

// The vertices of a creature NIF in Morrowind axes and units, shape by shape in section order, with the block index
// of each shape (for mw.verify_skeletons).
bool MwNifSkinnedPoints(const FMwNif& Nif, TArray<int32>& OutShapeBlocks, TArray<TArray<FVector>>& OutPoints, FString& Error);

// A NIF node transform as MwSkin uses it.
MwSkin::FTransform3 MwNifTransformOf(const float Rotation[9], const FVector3f& Translation, float Scale);
// A Morrowind transform as an Unreal transform: rotation and position mirrored in Y, position in cm.
FTransform MwSkinToUe(const MwSkin::FTransform3& Transform);
