#pragma once

#include "CoreMinimal.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Data/MwAnim.h"
#include "Data/MwNif.h"

class FMwDataFiles;

// Runtime step 17: the animation of one model - the keys of its KF read once and shared by every actor of that
// model, and the pose those keys give the bones of a skinned mesh at a time of a group. The rule of the keys is
// Data/MwAnim.cpp (OpenMW 0.48); what is added here is the part the world needs: which bone of the mesh a bone of
// the KF drives (Animation::addAnimSource, animation.cpp:617, matches them by name), and the time of the group an
// actor plays (Animation::play and reset, animation.cpp:863: a group repeats between its loop keys).
// The KF of a model is the model named the way OpenMW names it: the "x" name first
// (Misc::ResourceHelpers::correctActorModelPath), then the plain one, with a .kf suffix.

// Runtime step 18: an actor has more than one KF. npcanimation.cpp updateNpcBase:515-524 adds its sources in this
// order - the xbaseanim setting, then the skeleton of its race and sex when that is not the model drawn, then the
// model of the record, then the swim KF of an Argonian - and a creature gets its own (creatureanimation.cpp:39).
// A group is taken from the last source that has it (animation.cpp:815 play and :1093 getVelocity walk the
// sources backwards, "Look in reverse; last-inserted source has priority"), and only that source's controllers are
// put on the bones (Animation::resetActiveGroups). This is why a female NPC stands in an idle at all:
// xbase_anim_female.kf has idle4, idle5 and walkforward and no idle, so idle comes from xbase_anim.kf.

// One KF file of those layers.
struct FMwAnimLayer
{
	// The KF as Data Files names it, and the model it was found for.
	FString File;
	FString Model;
	// The parsed file: the blocks the keys of the bones live in.
	TSharedPtr<FMwNif> Nif;
	// The bones the KF drives: the name, the controller block and the keyframe data block (MwAnimBones, loadKf).
	TArray<MwAnim::FBone> Bones;
	// The groups of its text keys, lower cased as the keys are ("idle", "walk forward").
	TMap<FString, MwAnim::FGroup> Groups;
	// What reading and parsing the file cost, ms, and how many bones of it drive nothing of the model.
	int32 ParseMs = 0;

	// The group of a name, false when this KF has none of it.
	bool Group(const FString& Name, MwAnim::FGroup& Out) const;
};

// The animation of one model: its KF layers in the order the game adds them, shared by every actor of the model.
struct FMwAnimSource
{
	// The model these layers were found for.
	FString Model;
	// The last layer wins a group, so the order is the order of addAnimSource.
	TArray<TSharedPtr<FMwAnimLayer>> Layers;
	// What reading and parsing all of them cost, ms.
	int32 ParseMs = 0;

	// The group of a name over the layers: the last layer that has it answers, and OutLayer says which.
	bool Group(const FString& Name, MwAnim::FGroup& Out, int32& OutLayer) const;
	bool Group(const FString& Name, MwAnim::FGroup& Out) const;
	// The files of the layers, for one log line.
	FString FilesLabel() const;
	// How many bones the layers drive between them, for the log.
	int32 NumBones() const;
};

// The bones of one mesh a single layer drives: for every bone of that KF the bone of the mesh it names.
struct FMwAnimLayerBinding
{
	// Per bone of the KF: the index of the bone of the mesh, INDEX_NONE when the mesh has no bone of that name.
	// addAnimSource warns about those (animation.cpp:648) and leaves the bone alone.
	TArray<int32> MeshBone;
	int32 Matched = 0;
	int32 Unmatched = 0;
};

// The bones of one mesh the layers drive, and the bind pose of every bone of the mesh, which a bone no layer
// drives keeps.
struct FMwAnimBinding
{
	// Per layer of the source, in the same order.
	TArray<FMwAnimLayerBinding> Layers;
	// Per bone of the mesh: its pose in the reference (the pose the mesh was built in).
	TArray<FTransform> BindPoses;
	// Over all the layers: how many bones of a KF drive a bone of the mesh, and how many do not.
	int32 Matched = 0;
	int32 Unmatched = 0;
};

namespace MwAnimSource
{
	// The KF of a model: the model's path with a .kf suffix, the "x" name of the file first (the model of an actor
	// is corrected to the x-prefixed one when it exists, and the KF is named after the model that is used).
	FString KfFileOf(const FString& ModelFile);

	// The KF files of a person, in the order npcanimation.cpp adds its sources: the xbaseanim setting, the
	// skeleton of its race and sex when that is not the model drawn, the model itself, and the swim KF of an
	// Argonian (updateNpcBase:522 looks for a race whose id contains "argonian"). A file named twice is kept once,
	// at the place of its last mention, because the last source is the one that wins. No file is read here.
	TArray<FString> NpcLayerFiles(const FString& Skeleton, const FString& RaceSkeleton, const FString& RaceId);
	// The KF files of a creature: its own (creatureanimation.cpp:39), and the base KF before it when the record is
	// Bipedal (creatureanimation.cpp:38 adds the xbaseanim setting as a source of such a creature, so a bipedal
	// creature takes the groups its own KF lacks - a mudcrab has no idle of the base kind - from xbase_anim.kf).
	TArray<FString> CreatureLayerFiles(const FString& Model, bool bBipedal);

	// The layers of those KF files, read and parsed once per set of files and shared by every actor of it. Files
	// Data Files does not have are left out, as addSingleAnimSource leaves them out; null with Error when none of
	// them can be read. Thread safe: the builder's worker loads them too.
	TSharedPtr<FMwAnimSource> Load(const FMwDataFiles& Files, const FString& Model, TConstArrayView<FString> KfFiles,
	                               FString& Error);
	// The same for a model named by its NIF, with the layers of NpcLayerFiles(Model, Model, ""): the base skeleton
	// and the model itself.
	TSharedPtr<FMwAnimSource> Load(const FMwDataFiles& Files, const FString& ModelFile, FString& Error);

	// The bones of every layer on the bones of a mesh, by name and case-insensitive, as addAnimSource does.
	void Bind(const FMwAnimSource& Source, const FMwSkinnedMesh& Mesh, FMwAnimBinding& Out);

	// The local pose of every bone of the mesh at the time Value of a group of one layer: the bind pose of the
	// bone with the channels that layer's KF drives replaced (KeyframeController::operator() writes the node's own
	// rotation, position and scale, and leaves the ones its keys do not carry).
	void LocalPoses(const FMwAnimSource& Source, const FMwAnimBinding& Binding, int32 Layer, float Value,
	                TArray<FTransform>& OutPoses);

	// The pose of one bone of a KF in Unreal units and axes (the same conversion as the bind pose of the mesh).
	FTransform ToUe(const MwAnim::FPose& Pose);

	// The phase of an actor of the world inside its loop, seeded by its reference: the same reference gets the same
	// phase in every run, and the actors of a cell do not breathe in step (the owner's decision of 2026-10-18).
	float PhaseOf(const FString& Id, const FVector& At);

	// The time of the group at Phase (0..1 of the loop between its loop keys).
	float LoopTime(const MwAnim::FGroup& Group, float Phase);
	// The time of the group after Delta seconds of playing, wrapped between its loop keys.
	float AdvanceTime(const MwAnim::FGroup& Group, float Time, float Delta);
}
