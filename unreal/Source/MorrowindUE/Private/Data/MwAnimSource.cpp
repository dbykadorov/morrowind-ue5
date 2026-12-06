#include "Data/MwAnimSource.h"
#include "Data/MwBodies.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Data/MwNifSkinned.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "MwLog.h"

namespace
{
	// The xbaseanim setting of the [Models] section of the OpenMW settings, and the extra source of an Argonian
	// (npcanimation.cpp:516 and :522). The setting names the x-prefixed model; its KF is the KF of
	// MwBodies::BaseAnimModel, which KfFileOf prefixes the same way.
	const TCHAR* GAnimBaseModel = TEXT("meshes/xbase_anim.nif");
	const TCHAR* GAnimArgonianSwim = TEXT("meshes/xargonian_swimkna.nif");

	// The layer sets read so far, by the KF files they are made of: one per set, shared by every actor whose
	// sources are those files (the key of the cache is lower case, as the paths of Data Files are).
	TMap<FString, TSharedPtr<FMwAnimSource>> GAnimSources;
	FCriticalSection GAnimSourcesLock;

	// The key of a list of KF files in the cache.
	FString MwAnimSourceKey(TConstArrayView<FString> Files)
	{
		TArray<FString> Lower;
		Lower.Reserve(Files.Num());
		for (const FString& File : Files)
		{
			Lower.Add(File.ToLower());
		}
		return FString::Join(Lower, TEXT("+"));
	}

	// The same KF without the "x" of its file name: the model of an actor is the x-prefixed one when Data Files
	// has it (Misc::ResourceHelpers::correctActorModelPath), and step 17 also accepted the plain name.
	FString MwAnimPlainKf(const FString& KfFile)
	{
		const FString Name = FPaths::GetCleanFilename(KfFile);
		if (!Name.StartsWith(TEXT("x")))
		{
			return KfFile;
		}
		const FString Path = FPaths::GetPath(KfFile);
		return Path.IsEmpty() ? Name.Mid(1) : Path / Name.Mid(1);
	}

	// One KF file read and parsed: its bones and its groups. Null with Error when it is not there (OutMissing) or
	// does not parse; addSingleAnimSource leaves a file the archives do not have without a word (animation.cpp:628).
	TSharedPtr<FMwAnimLayer> MwAnimLoadLayer(const FMwDataFiles& Files, const FString& Model, const FString& KfFile,
	                                         bool& OutMissing, FString& Error)
	{
		OutMissing = true;
		TArray<uint8> Bytes;
		FString File = KfFile;
		if (!Files.Read(File, Bytes))
		{
			const FString Plain = MwAnimPlainKf(KfFile);
			if (Plain == KfFile || !Files.Read(Plain, Bytes))
			{
				Error = FString::Printf(TEXT("no KF %s in Data Files"), *KfFile);
				return nullptr;
			}
			File = Plain;
		}
		OutMissing = false;
		const double Start = FPlatformTime::Seconds();
		TSharedPtr<FMwAnimLayer> Layer = MakeShared<FMwAnimLayer>();
		Layer->File = File;
		Layer->Model = Model;
		Layer->Nif = MakeShared<FMwNif>();
		if (!MwParseNif(Bytes, *Layer->Nif, Error))
		{
			Error = FString::Printf(TEXT("%s: %s"), *File, *Error);
			return nullptr;
		}
		MwAnim::MwAnimBones(*Layer->Nif, Layer->Bones);
		TArray<TPair<float, FString>> Keys;
		MwAnim::MwAnimTextKeys(*Layer->Nif, Keys);
		MwAnim::MwAnimGroups(Keys, Layer->Groups);
		Layer->ParseMs = int32((FPlatformTime::Seconds() - Start) * 1000.0);
		// A KF with no text keys or no controller is no source either (animation.cpp:633 addSingleAnimSource).
		if (Layer->Bones.IsEmpty() || Layer->Groups.IsEmpty())
		{
			Error = FString::Printf(TEXT("%s: %d bones, %d groups"), *File, Layer->Bones.Num(), Layer->Groups.Num());
			return nullptr;
		}
		return Layer;
	}
}

bool FMwAnimLayer::Group(const FString& Name, MwAnim::FGroup& Out) const
{
	const MwAnim::FGroup* Found = Groups.Find(Name.ToLower());
	if (!Found)
	{
		return false;
	}
	Out = *Found;
	return true;
}

bool FMwAnimSource::Group(const FString& Name, MwAnim::FGroup& Out, int32& OutLayer) const
{
	// animation.cpp:815 play and :1093 getVelocity: the sources are walked backwards and the first that has the
	// group owns it, and resetActiveGroups attaches only that source's controllers to the bones.
	const FString Key = Name.ToLower();
	for (int32 I = Layers.Num() - 1; I >= 0; --I)
	{
		if (Layers[I].IsValid() && Layers[I]->Group(Key, Out))
		{
			OutLayer = I;
			return true;
		}
	}
	return false;
}

bool FMwAnimSource::Group(const FString& Name, MwAnim::FGroup& Out) const
{
	int32 Layer = INDEX_NONE;
	return Group(Name, Out, Layer);
}

FString FMwAnimSource::FilesLabel() const
{
	TArray<FString> Names;
	for (const TSharedPtr<FMwAnimLayer>& Layer : Layers)
	{
		if (Layer.IsValid())
		{
			Names.Add(Layer->File);
		}
	}
	return FString::Join(Names, TEXT(","));
}

int32 FMwAnimSource::NumBones() const
{
	int32 Bones = 0;
	for (const TSharedPtr<FMwAnimLayer>& Layer : Layers)
	{
		if (Layer.IsValid())
		{
			Bones += Layer->Bones.Num();
		}
	}
	return Bones;
}

FString MwAnimSource::KfFileOf(const FString& ModelFile)
{
	// Animation::addAnimSource changes the suffix of the model to .kf; the model of an actor is the x-prefixed
	// file when Data Files has one (Misc::ResourceHelpers::correctActorModelPath), and Morrowind's actor KFs are
	// named after that file: meshes/xbase_anim.kf for meshes/base_anim.nif, meshes/r/xcavemudcrab.kf for the
	// mudcrab.
	const FString Kf = FPaths::ChangeExtension(ModelFile, TEXT("kf"));
	const FString Name = FPaths::GetCleanFilename(Kf);
	if (Name.StartsWith(TEXT("x")))
	{
		return Kf;
	}
	const FString Path = FPaths::GetPath(Kf);
	return Path.IsEmpty() ? TEXT("x") + Name : Path / (TEXT("x") + Name);
}

TArray<FString> MwAnimSource::NpcLayerFiles(const FString& Skeleton, const FString& RaceSkeleton,
	const FString& RaceId)
{
	// npcanimation.cpp updateNpcBase:515-524 adds the sources of a person in this order, and the last of them
	// wins a group. A file named twice is kept once, where it was named last: OpenMW compares the corrected
	// paths, so a male NPC whose skeleton is the base skeleton gets one source, not two.
	TArray<FString> Files;
	auto Add = [&Files](const FString& Model)
	{
		const FString Kf = KfFileOf(Model);
		if (Kf.IsEmpty())
		{
			return;
		}
		Files.Remove(Kf);
		Files.Add(Kf);
	};
	Add(FString(GAnimBaseModel));
	Add(RaceSkeleton);
	Add(Skeleton);
	// updateNpcBase:522: a race whose id contains "argonian" is animated by one KF more.
	if (RaceId.ToLower().Contains(TEXT("argonian")))
	{
		Add(FString(GAnimArgonianSwim));
	}
	return Files;
}

TArray<FString> MwAnimSource::CreatureLayerFiles(const FString& Model, bool bBipedal)
{
	// creatureanimation.cpp:39: the model of the record is its own skeleton and its own animation source.
	// :38 adds one source more before it for a creature whose record is Bipedal: the xbaseanim setting, which is
	// the base skeleton of the people (Settings: "xbaseanim" defaults to meshes/xbase_anim.nif). The KF of the
	// creature stays the last source either way, so its groups win; the base KF only fills the groups the
	// creature's own KF does not have. A creature whose model is the base skeleton gets one source, not two.
	TArray<FString> Files;
	auto Add = [&Files](const FString& ModelFile)
	{
		const FString Kf = KfFileOf(ModelFile);
		if (Kf.IsEmpty())
		{
			return;
		}
		Files.Remove(Kf);
		Files.Add(Kf);
	};
	if (bBipedal)
	{
		Add(FString(GAnimBaseModel));
	}
	Add(Model);
	return Files;
}

TSharedPtr<FMwAnimSource> MwAnimSource::Load(const FMwDataFiles& Files, const FString& Model,
	TConstArrayView<FString> KfFiles, FString& Error)
{
	const FString Key = MwAnimSourceKey(KfFiles);
	{
		FScopeLock Lock(&GAnimSourcesLock);
		if (const TSharedPtr<FMwAnimSource>* Found = GAnimSources.Find(Key))
		{
			return *Found;
		}
	}
	const double Start = FPlatformTime::Seconds();
	TSharedPtr<FMwAnimSource> Source = MakeShared<FMwAnimSource>();
	Source->Model = Model;
	int32 Missing = 0;
	for (const FString& Kf : KfFiles)
	{
		FString LayerError;
		bool bMissing = false;
		const TSharedPtr<FMwAnimLayer> Layer = MwAnimLoadLayer(Files, Model, Kf, bMissing, LayerError);
		if (!Layer)
		{
			// A source the archives do not have is not a source at all; one that is there and does not parse, or
			// has no keys, is worth saying so.
			if (!bMissing)
			{
				UE_LOG(LogMw, Warning, TEXT("anim source %s: %s"), *Kf, *LayerError);
			}
			++Missing;
			continue;
		}
		Source->Layers.Add(Layer);
	}
	Source->ParseMs = int32((FPlatformTime::Seconds() - Start) * 1000.0);
	if (Source->Layers.IsEmpty())
	{
		Error = FString::Printf(TEXT("no KF of %s in Data Files (%s)"), *Model, *FString::Join(KfFiles, TEXT(", ")));
		return nullptr;
	}
	int32 Bones = 0, Groups = 0;
	for (const TSharedPtr<FMwAnimLayer>& Layer : Source->Layers)
	{
		Bones += Layer->Bones.Num();
		Groups += Layer->Groups.Num();
	}
	UE_LOG(LogMw, Display, TEXT("anim source model=%s layers=%d/%d kf=%s bones=%d groups=%d ms=%d"), *Model,
		Source->Layers.Num(), KfFiles.Num(), *Source->FilesLabel(), Bones, Groups, Source->ParseMs);
	FScopeLock Lock(&GAnimSourcesLock);
	GAnimSources.Add(Key, Source);
	return Source;
}

TSharedPtr<FMwAnimSource> MwAnimSource::Load(const FMwDataFiles& Files, const FString& ModelFile, FString& Error)
{
	// The model stands for its own race skeleton: the base KF and its own, which is one when they are the same
	// file (the male base skeleton).
	return Load(Files, ModelFile, NpcLayerFiles(ModelFile, ModelFile, FString()), Error);
}

void MwAnimSource::Bind(const FMwAnimSource& Source, const FMwSkinnedMesh& Mesh, FMwAnimBinding& Out)
{
	Out = FMwAnimBinding();
	Out.BindPoses.SetNum(Mesh.Bones.Num());
	for (int32 B = 0; B < Mesh.Bones.Num(); ++B)
	{
		Out.BindPoses[B] = Mesh.Bones[B].LocalPose;
	}
	// addAnimSource: the name of the NiStringExtraData of the KF, lower cased, looked up in the node map of the
	// model, which is keyed by the lower-cased node name too. Every layer is matched again, because the bones of
	// the base skeleton are not the bones of a creature.
	TMap<FString, int32> ByName;
	for (int32 B = 0; B < Mesh.Bones.Num(); ++B)
	{
		const FString Name = Mesh.Bones[B].Name.ToString().ToLower();
		ByName.Add(Name, B);
	}
	Out.Layers.Reserve(Source.Layers.Num());
	for (const TSharedPtr<FMwAnimLayer>& Layer : Source.Layers)
	{
		// One entry per layer, in the order of the source, so an index of a group's layer finds its binding.
		FMwAnimLayerBinding& LayerBinding = Out.Layers.AddDefaulted_GetRef();
		if (!Layer.IsValid())
		{
			continue;
		}
		LayerBinding.MeshBone.SetNumUninitialized(Layer->Bones.Num());
		for (int32 K = 0; K < Layer->Bones.Num(); ++K)
		{
			const int32* Found = ByName.Find(Layer->Bones[K].Name.ToLower());
			LayerBinding.MeshBone[K] = Found ? *Found : INDEX_NONE;
			if (Found)
			{
				++LayerBinding.Matched;
				++Out.Matched;
			}
			else
			{
				// The warning addAnimSource writes for such a bone, once per model rather than per actor.
				++LayerBinding.Unmatched;
				++Out.Unmatched;
			}
		}
	}
}

FTransform MwAnimSource::ToUe(const MwAnim::FPose& Pose)
{
	// The rotation matrix of the quaternion, row by row as a NIF node stores it (a point v goes to R v), then the
	// mirror of the bind pose (MwSkinToUe): the keys and the nodes of the file are in the same space.
	MwSkin::FTransform3 Transform;
	const double X = double(Pose.Rotation.X), Y = double(Pose.Rotation.Y), Z = double(Pose.Rotation.Z),
		W = double(Pose.Rotation.W);
	Transform.R[0] = 1.0 - 2.0 * (Y * Y + Z * Z);
	Transform.R[1] = 2.0 * (X * Y - Z * W);
	Transform.R[2] = 2.0 * (X * Z + Y * W);
	Transform.R[3] = 2.0 * (X * Y + Z * W);
	Transform.R[4] = 1.0 - 2.0 * (X * X + Z * Z);
	Transform.R[5] = 2.0 * (Y * Z - X * W);
	Transform.R[6] = 2.0 * (X * Z - Y * W);
	Transform.R[7] = 2.0 * (Y * Z + X * W);
	Transform.R[8] = 1.0 - 2.0 * (X * X + Y * Y);
	Transform.T = FVector(Pose.Translation);
	Transform.S = Pose.Scale;
	return MwSkinToUe(Transform);
}

void MwAnimSource::LocalPoses(const FMwAnimSource& Source, const FMwAnimBinding& Binding, int32 LayerIndex,
	float Value, TArray<FTransform>& OutPoses)
{
	OutPoses = Binding.BindPoses;
	if (!Source.Layers.IsValidIndex(LayerIndex) || !Binding.Layers.IsValidIndex(LayerIndex))
	{
		return;
	}
	const TSharedPtr<FMwAnimLayer>& Layer = Source.Layers[LayerIndex];
	const FMwAnimLayerBinding& LayerBinding = Binding.Layers[LayerIndex];
	if (!Layer.IsValid() || !Layer->Nif.IsValid())
	{
		return;
	}
	for (int32 K = 0; K < Layer->Bones.Num(); ++K)
	{
		const int32 Bone = LayerBinding.MeshBone.IsValidIndex(K) ? LayerBinding.MeshBone[K] : INDEX_NONE;
		if (Bone == INDEX_NONE || !Binding.BindPoses.IsValidIndex(Bone))
		{
			continue;
		}
		const MwAnim::FBone& Driven = Layer->Bones[K];
		if (!Layer->Nif->Blocks.IsValidIndex(Driven.Controller) || !Layer->Nif->Blocks.IsValidIndex(Driven.Data))
		{
			continue;
		}
		const MwAnim::FPose Pose = MwAnim::MwAnimBonePose(Layer->Nif->Blocks[Driven.Controller],
		                                                  Layer->Nif->Blocks[Driven.Data], Value);
		// The node's own transform, with the channels the keys carry written over it - the controller of OpenMW
		// sets only the ones its NiKeyframeData has keys for.
		FTransform Local = Binding.BindPoses[Bone];
		if (Pose.Channels & MwAnim::RotationChannel)
		{
			Local.SetRotation(ToUe(Pose).GetRotation());
		}
		if (Pose.Channels & MwAnim::TranslationChannel)
		{
			Local.SetTranslation(MwCoords::ToUePosition(FVector(Pose.Translation)));
		}
		if (Pose.Channels & MwAnim::ScaleChannel)
		{
			Local.SetScale3D(FVector(Pose.Scale));
		}
		OutPoses[Bone] = Local;
	}
}

float MwAnimSource::PhaseOf(const FString& Id, const FVector& At)
{
	// The reference of the cell: its id and its place. Deterministic, so the frames of a run show the same phases
	// as its log, and different actors of one cell do not breathe in step.
	uint32 Hash = FCrc::MemCrc32(*Id, Id.Len() * sizeof(TCHAR));
	const int32 X = FMath::RoundToInt32(At.X), Y = FMath::RoundToInt32(At.Y);
	Hash = FCrc::MemCrc32(&X, sizeof(X), Hash);
	Hash = FCrc::MemCrc32(&Y, sizeof(Y), Hash);
	return float(Hash % 100000u) / 100000.0f;
}

float MwAnimSource::LoopTime(const MwAnim::FGroup& Group, float Phase)
{
	const float Span = Group.LoopStop - Group.LoopStart;
	return Span > 0.f ? Group.LoopStart + FMath::Clamp(Phase, 0.f, 1.f) * Span : Group.LoopStart;
}

float MwAnimSource::AdvanceTime(const MwAnim::FGroup& Group, float Time, float Delta)
{
	const float Span = Group.LoopStop - Group.LoopStart;
	if (Span <= 0.f)
	{
		return Group.LoopStart;
	}
	float Next = Time + Delta;
	if (Next < Group.LoopStart)
	{
		Next = Group.LoopStart;
	}
	if (Next >= Group.LoopStop)
	{
		// The group repeats between its loop keys (Animation::play: at mLoopStopTime the state is set back to
		// mLoopStartTime, as many times as the group has loops - idle has them without end).
		Next = Group.LoopStart + FMath::Fmod(Next - Group.LoopStart, Span);
	}
	return Next;
}
