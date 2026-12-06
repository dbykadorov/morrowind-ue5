#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;

// A skinned mesh ready for Unreal (runtime step 13): Unreal axes, cm. The vertices are where the bones in their
// reference pose put them (MwSkin::SkinPoints with the file's node pose), so Unreal's own inverse reference
// matrices undo exactly that pose.
struct FMwSkinnedBone
{
	FName Name;
	int32 Parent = INDEX_NONE;
	// Relative to the parent bone.
	FTransform LocalPose;
};

struct FMwSkinnedSection
{
	FName Slot;
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<FVector2f> UVs;
	TArray<uint32> Indices;
	// Per vertex: (bone index, weight); at most MaxInfluences kept, the strongest.
	TArray<TArray<TPair<int32, float>>> Influences;
};

struct FMwSkinnedMesh
{
	TArray<FMwSkinnedBone> Bones;
	TArray<FMwSkinnedSection> Sections;
};

namespace FMwSkeletalMeshBuilder
{
	constexpr int32 MaxInfluences = 4;

	// The most bones one section can name in its bone map: Build gives a section the bones of the whole mesh, and the
	// skin weight buffer of the engine holds a bone index in 8 bits while the mesh has up to 255 bones, in 16 bits
	// above that.
	constexpr int32 MaxSectionBones8 = 256;
	constexpr int32 MaxSectionBones16 = 65536;

	// The shapes of a skinned mesh that draw with the same material are joined into one section before the mesh is
	// built (runtime step 18: an NPC of 27 shapes costs about 27 draws, and 100 copies of it are 24 ms of a frame).
	// The slot of a section is the description of its material - texture, alpha, vertex colours, as MwNifSkinned
	// names it - and Build gives one material to one section, so the same slot means the same material instance and
	// the shapes of one slot can be drawn by one call. The vertices of the joined shapes follow one another and
	// their indices move with them; the bone of an influence stays the index of the bone in the mesh, which is what
	// the bone map of Build means, so the influences of a joined shape stay right. A join that would name more
	// bones than a section can hold starts a new section of the same material. MaxSectionBones 0 takes the width
	// Build will use. Returns the number of sections before the join; the mesh holds the number after it.
	int32 MergeSectionsByMaterial(FMwSkinnedMesh& Mesh, int32 MaxSectionBones = 0);

	// A skeletal mesh built without the editor: the reference skeleton, a skeleton asset and the render data of one
	// LOD filled by hand. Null with Error when the input is not usable.
	USkeletalMesh* Build(UObject* Outer, const FMwSkinnedMesh& Mesh, FString& Error);
}
