#include "World/MwNpcBuilder.h"
#include "World/MwAnimInstance.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwActorBox.h"
#include "Data/MwDataFiles.h"
#include "Data/MwNif.h"
#include "Data/MwNifSkinned.h"
#include "Data/MwSceneRules.h"
#include "Data/MwTextureSource.h"
#include "Data/MwMaterialRules.h"
#include "World/MwGfx.h"
#include "World/MwNormals.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"
#include "MwLog.h"

namespace
{
	// What an NPC is built from: the NIF it is skinned to and the parts placed on it, the KF files that animate
	// it, with the key that says it. Two NPCs of the same key share one mesh, so the key names everything the
	// build reads - the parts and the animation sources of the model alike.
	struct FMwNpcRecipe
	{
		FString Skeleton;
		TArray<MwBodies::FPart> Parts;
		// "slot=id" of what the NPC wears, "type=body" of every part and the part types an item hides, for the log
		// (FMwNpcModel).
		FString Worn;
		TArray<FString> PartList;
		TArray<FString> Hidden;
		// The KF files of the actor in the order npcanimation.cpp adds them (Data/MwAnimSource.h).
		TArray<FString> AnimFiles;
		FString Key;
	};

	// The recipe of an NPC from its record, the records of the content and what the reference wears (no file is read
	// here). The skeleton is the model of the record when it has one (a beast race: base_animKnA.nif) and that of its
	// race and sex otherwise; the parts are placed on it either way - npcanimation.cpp updateNpcBase sets the object
	// root to that model and then calls updateParts, so a beast race NPC still wears its hands, its hair and its
	// clothes. The parts are the ones Data/MwEquipment.h DressNpc chose for the reference: the clothes and armour it
	// wears over the skin of its race, the parts an item hides left out (runtime step 19). Its animation sources are
	// the base KF, the KF of the skeleton of its race and sex, the KF of its own model and the swim KF of an Argonian
	// (updateNpcBase:515-524); they are part of the key because two NPCs built on the same mesh are not animated by
	// the same files when their race or their model differs.
	FMwNpcRecipe MwNpcRecipeOf(const FMwEsmNpc& Npc, const FMwEsmRace* Race, TConstArrayView<FMwEsmBodyPart> Bodies,
	                           const MwEquipment::FDress& Dress)
	{
		FMwNpcRecipe Recipe;
		Recipe.Skeleton = MwBodies::NpcSkeleton(Npc, Race);
		Recipe.Parts = Dress.Parts;
		Recipe.Worn = FString::Join(Dress.Worn, TEXT(","));
		Recipe.Hidden = Dress.Hidden;
		for (const MwBodies::FPart& Part : Dress.Parts)
		{
			Recipe.PartList.Add(FString::Printf(TEXT("%s=%s"), *Part.Type, *Part.Body));
		}
		static const FMwEsmRace NoRace;
		Recipe.AnimFiles = MwAnimSource::NpcLayerFiles(Recipe.Skeleton,
		                                               MwBodies::RaceSkeleton(Race ? *Race : NoRace, Npc.bFemale),
		                                               Npc.Race);
		FString Key = Recipe.Skeleton.ToLower();
		for (const MwBodies::FPart& Part : Recipe.Parts)
		{
			// The part type says the bone and the filter, the BODY record the model: both together say everything.
			// The parts a dressed NPC wears are part of the key the same way the parts of its race were before.
			Key += FString::Printf(TEXT("|%s=%s"), *Part.Type.ToLower(), *Part.Body.ToLower());
		}
		Key += TEXT("|anim=") + FString::Join(Recipe.AnimFiles, TEXT("+"));
		Recipe.Key = Key;
		return Recipe;
	}
}

const FMwNif* FMwNpcNifs::Get(const FString& Path, const TSharedPtr<const FMwDataFiles>& Files, FString& Error)
{
	const FString Key = Path.ToLower();
	FScopeLock Scope(&Lock);
	if (const TSharedPtr<FMwNif>* Found = Parsed.Find(Key))
	{
		return Found->Get();
	}
	if (const FString* Known = Bad.Find(Key))
	{
		Error = *Known;
		return nullptr;
	}
	TArray<uint8> BytesRead;
	if (!Files->Read(Path, BytesRead))
	{
		Error = FString::Printf(TEXT("%s is not in Data Files"), *Path);
		Bad.Add(Key, Error);
		return nullptr;
	}
	TSharedPtr<FMwNif> Nif = MakeShared<FMwNif>();
	if (!MwParseNif(BytesRead, *Nif, Error))
	{
		Error = FString::Printf(TEXT("%s: %s"), *Path, *Error);
		Bad.Add(Key, Error);
		return nullptr;
	}
	Parsed.Add(Key, Nif);
	ParsedSizes.Add(Key, BytesRead.Num());
	ParsedFileBytes += BytesRead.Num();
	return Nif.Get();
}

void FMwNpcNifs::Sweep(const TSet<FString>& Live)
{
	// A NIF no model is built from any more is dropped: the person that needed it went with its cell, and the next
	// one reads the file again when it arrives (runtime step 19, portion 6: the cache used to grow with every cell).
	FScopeLock Scope(&Lock);
	for (auto It = Parsed.CreateIterator(); It; ++It)
	{
		if (Live.Contains(It.Key()))
		{
			continue;
		}
		if (const int64* Size = ParsedSizes.Find(It.Key()))
		{
			ParsedFileBytes -= *Size;
		}
		ParsedSizes.Remove(It.Key());
		It.RemoveCurrent();
	}
}

int64 FMwNpcNifs::ParsedBytes() const
{
	FScopeLock Scope(const_cast<FCriticalSection*>(&Lock));
	return ParsedFileBytes;
}

int32 FMwNpcNifs::NumBad() const
{
	FScopeLock Scope(const_cast<FCriticalSection*>(&Lock));
	return Bad.Num();
}

int32 FMwNpcNifs::NumParsed() const
{
	FScopeLock Scope(const_cast<FCriticalSection*>(&Lock));
	return Parsed.Num();
}

bool UMwNpcBuilder::Initialize(TSharedPtr<const FMwDataFiles> InFiles, FString& Error, const FString& InCacheRoot)
{
	Files = InFiles;
	CacheRoot = InCacheRoot;
	if (!Files.IsValid())
	{
		Error = TEXT("no Data Files to read the body parts from");
		return false;
	}
	Nifs = MakeShared<FMwNpcNifs>();
	return Library.Initialize(Error);
}

FString UMwNpcBuilder::KeyOf(const FMwEsmNpc& Npc, const FMwEsmRace* Race, TConstArrayView<FMwEsmBodyPart> Bodies,
                             const MwEquipment::FDress& Dress) const
{
	return MwNpcRecipeOf(Npc, Race, Bodies, Dress).Key;
}

FString UMwNpcBuilder::CreatureModelOf(const FString& RecordModel)
{
	// The MODL of a CREA record is a path under meshes/ ("r\\CaveMudcrab.NIF"); the NIF of Data Files is named the
	// way the static meshes of the cells are named (MwWorldSubsystem.cpp: "meshes/" and a .nif suffix).
	return TEXT("meshes/") + FPaths::ChangeExtension(MwModelKey(RecordModel), TEXT("nif"));
}

FString UMwNpcBuilder::CreatureKeyOf(const FString& RecordModel, bool bBipedal)
{
	// The model and its KF layers: two creatures of one model are not animated by the same files when one record is
	// Bipedal and the other is not, and the key names everything the build reads.
	return FString(TEXT("creature:")) + CreatureModelOf(RecordModel).ToLower() + TEXT("|anim=")
	       + FString::Join(MwAnimSource::CreatureLayerFiles(CreatureModelOf(RecordModel), bBipedal), TEXT("+"));
}

FString UMwNpcBuilder::RequestCreature(const FString& RecordModel, bool bBipedal, UObject* Outer)
{
	const FString Model = CreatureModelOf(RecordModel);
	const FString Key = CreatureKeyOf(RecordModel, bBipedal);
	if (Models.Contains(Key) || FailedByKey.Contains(Key) || BuildsByKey.Contains(Key))
	{
		return Key;
	}
	TSharedPtr<FMwNpcBuild> Build = MakeShared<FMwNpcBuild>();
	Build->NpcId = FString(TEXT("creature ")) + Model;
	Build->Key = Key;
	Build->Skeleton = Model;
	Build->bCreature = true;
	// The KF layers of the creature: its own, and the base KF before it when the record is Bipedal
	// (creatureanimation.cpp:38-39).
	Build->AnimFiles = MwAnimSource::CreatureLayerFiles(Model, bBipedal);
	Build->Outer = Outer;
	Builds.Add(Build);
	BuildsByKey.Add(Key, Build);
	return Key;
}

FString UMwNpcBuilder::Request(const FMwEsmNpc& Npc, const FMwEsmRace* Race, TConstArrayView<FMwEsmBodyPart> Bodies,
	const MwEquipment::FDress& Dress, UObject* Outer)
{
	const FMwNpcRecipe Recipe = MwNpcRecipeOf(Npc, Race, Bodies, Dress);
	if (Models.Contains(Recipe.Key) || FailedByKey.Contains(Recipe.Key) || BuildsByKey.Contains(Recipe.Key))
	{
		return Recipe.Key;
	}
	TSharedPtr<FMwNpcBuild> Build = MakeShared<FMwNpcBuild>();
	Build->NpcId = Npc.Id;
	Build->Key = Recipe.Key;
	Build->Skeleton = Recipe.Skeleton;
	Build->Parts = Recipe.Parts;
	Build->Worn = Recipe.Worn;
	Build->PartList = Recipe.PartList;
	Build->Hidden = Recipe.Hidden;
	Build->AnimFiles = Recipe.AnimFiles;
	Build->Outer = Outer;
	Builds.Add(Build);
	BuildsByKey.Add(Recipe.Key, Build);
	return Recipe.Key;
}

const FMwNpcModel* UMwNpcBuilder::Find(const FString& Key) const
{
	const TSharedPtr<FMwNpcModel>* Found = Models.Find(Key);
	return Found ? Found->Get() : nullptr;
}

bool UMwNpcBuilder::Failed(const FString& Key, FString& Why) const
{
	const FString* Known = FailedByKey.Find(Key);
	if (!Known)
	{
		return false;
	}
	Why = *Known;
	return true;
}

bool UMwNpcBuilder::IsBuilding(const FString& Key) const
{
	return BuildsByKey.Contains(Key);
}

bool UMwNpcBuilder::StartSkinning(int32 MaxInFlight)
{
	bool bStarted = false;
	for (const TSharedPtr<FMwNpcBuild>& Build : Builds)
	{
		if (Build->Phase != FMwNpcBuild::EPhase::Queued)
		{
			continue;
		}
		if (MaxInFlight > 0 && SkinTasks.Num() >= MaxInFlight)
		{
			break;
		}
		Build->Phase = FMwNpcBuild::EPhase::Skinning;
		// The skinned data is the part of a build that touches no engine object: the NIFs it reads and the vertices
		// it places, so it goes to a worker and the game thread pays nothing for it. During play one at a time,
		// because that worker is the only reader of the NIF cache and the parts of one person share many files; the
		// cache is read under its own lock, so a blocking load may have several going at once.
		const TSharedPtr<FMwNpcNifs> Cache = Nifs;
		const TSharedPtr<const FMwDataFiles> Source = Files;
		const TArray<MwBodies::FPart> Parts = Build->Parts;
		const FString Skeleton = Build->Skeleton;
		const TArray<FString> AnimFiles = Build->AnimFiles;
		const bool bCreature = Build->bCreature;
		UE::Tasks::TTask<TSharedPtr<FSkinnedResult>> SkinTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Cache, Source, Parts, Skeleton, AnimFiles, bCreature]() -> TSharedPtr<FSkinnedResult>
		{
			TSharedPtr<FSkinnedResult> Out = MakeShared<FSkinnedResult>();
			const double Start = FPlatformTime::Seconds();
			FString Error;
			// The KF layers of the model (runtime step 18): read and matched here, so no frame pays for their keys;
			// one set of files, shared by every actor built from the same sources.
			auto LoadAnim = [&]()
			{
				if (!MwAnimIdleEnabled() || Out->Skinned.Bones.IsEmpty())
				{
					return;
				}
				FString AnimError;
				Out->Anim = MwAnimSource::Load(*Source, Skeleton, AnimFiles, AnimError);
				if (!Out->Anim)
				{
					UE_LOG(LogMw, Display, TEXT("npc build: no animation of %s: %s"), *Skeleton, *AnimError);
					return;
				}
				MwAnimSource::Bind(*Out->Anim, Out->Skinned, Out->AnimBinding);
			};
			const FMwNif* Skin = Cache->Get(Skeleton, Source, Error);
			if (!Skin)
			{
				Out->Error = FString::Printf(TEXT("skeleton %s: %s"), *Skeleton, *Error);
				return Out;
			}
			// The box an actor of this model collides with (Data/MwActorBox.h): the NiBoxBV of the NIF the mesh is
			// built from, which is the skeleton of a person and the model of a creature. Read here, while the parsed
			// NIF is at hand and no engine object is touched.
			{
				FMwActorBoxOptions Options;
				Options.bIsNpc = !bCreature;
				MwActorBoxOf(*Skin, Options, Out->ActorBox);
			}
			if (bCreature)
			{
				// A creature NIF is its own skeleton and its only part (MwNifToSkinned, the way the step 13 probe
				// drew the creatures it copied).
				if (!MwNifToSkinned(*Skin, Out->Skinned, Out->Slots, Error))
				{
					Out->Error = FString::Printf(TEXT("creature %s: %s"), *Skeleton, *Error);
					return Out;
				}
				Out->PartsPlaced = Out->Skinned.Sections.Num();
				for (const TPair<FName, FMwSlotDesc>& Slot : Out->Slots)
				{
					if (!Slot.Value.Texture.IsEmpty())
					{
						Out->TextureKeys.Add(MwTextureKey(Slot.Value.Texture));
					}
				}
				LoadAnim();
				Out->Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
				return Out;
			}
			TArray<UMwNpcBuilder::FPartEntry> Entries;
			for (const MwBodies::FPart& Part : Parts)
			{
				FString PartError;
				const FMwNif* Own = Cache->Get(Part.Model, Source, PartError);
				if (!Own)
				{
					// A part whose NIF is not there dresses nobody: the rest of the NPC is still built.
					UE_LOG(LogMw, Warning, TEXT("npc build: part %s: %s"), *Part.Body, *PartError);
					continue;
				}
				Entries.Add({{Own, Part.Bone, Part.Filter},
					FString::Printf(TEXT("%s %s (%s)"), *Part.Type, *Part.Body, *Part.Model)});
			}
			if (Entries.IsEmpty())
			{
				Out->Error = TEXT("no body part of the race to place");
				return Out;
			}
			Out->PartsPlaced = UMwNpcBuilder::PlaceParts(*Skin, Entries, Out->Skinned, Out->Slots, Error);
			if (!Out->PartsPlaced)
			{
				Out->Error = FString::Printf(TEXT("no part of the NPC was placed: %s"), *Error);
				return Out;
			}
			for (const TPair<FName, FMwSlotDesc>& Slot : Out->Slots)
			{
				if (!Slot.Value.Texture.IsEmpty())
				{
					Out->TextureKeys.Add(MwTextureKey(Slot.Value.Texture));
				}
			}
			LoadAnim();
			Out->Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
			return Out;
		});
		SkinTasks.Add({Build, MoveTemp(SkinTask)});
		bStarted = true;
	}
	return bStarted;
}

void UMwNpcBuilder::FinishSkinning()
{
	// The tasks in any order: a build whose worker is not done waits for the next frame, whatever the others did.
	for (int32 Index = SkinTasks.Num() - 1; Index >= 0; --Index)
	{
		if (!SkinTasks[Index].Task.IsCompleted())
		{
			continue;
		}
		const TSharedPtr<FSkinnedResult> Result = SkinTasks[Index].Task.GetResult();
		const TSharedPtr<FMwNpcBuild> Build = SkinTasks[Index].Build;
		SkinTasks.RemoveAtSwap(Index);
		if (!Result.IsValid())
		{
			Fail(Build, TEXT("the worker that places the parts gave nothing"));
			continue;
		}
		if (!Result->Error.IsEmpty())
		{
			Fail(Build, Result->Error);
			continue;
		}
		Build->Skinned = MoveTemp(Result->Skinned);
		Build->Slots = MoveTemp(Result->Slots);
		Build->TextureKeys = MoveTemp(Result->TextureKeys);
		Build->PartsPlaced = Result->PartsPlaced;
		Build->SkinMs = Result->Ms;
		Build->ActorBox = Result->ActorBox;
		Build->Anim = MoveTemp(Result->Anim);
		Build->AnimBinding = MoveTemp(Result->AnimBinding);
		Build->Phase = FMwNpcBuild::EPhase::Mesh;
		// The textures of the slots start reading now: a DDS is found, read and decoded on a worker, as the cells do
		// theirs; only the engine texture is made on the game thread, within the limit of the frame.
		for (const FString& Key : Build->TextureKeys)
		{
			StartTextureTask(Build, Key);
		}
	}
}

void UMwNpcBuilder::StartTextureTask(const TSharedPtr<FMwNpcBuild>& Build, const FString& Key)
{
	if (Textures.Contains(Key) || FailedTextures.Contains(Key) || TextureTasks.Contains(Key))
	{
		return;
	}
	const TSharedPtr<const FMwDataFiles> Source = Files;
	// The name to read is the one of the slot that asked for the key first; the key is the same name lower-cased.
	FString Name;
	for (const TPair<FName, FMwSlotDesc>& Slot : Build->Slots)
	{
		if (MwTextureKey(Slot.Value.Texture) == Key)
		{
			Name = Slot.Value.Texture;
			break;
		}
	}
	const MwGfx::FSettings Gfx = MwGfx::Current();
	const bool bMaterials = Gfx.bMaterials && !CacheRoot.IsEmpty();
	const bool bNormalTest = Gfx.bNormalTest;
	const bool bNormalBc5 = Gfx.bNormalBc5;
	const int32 NormalSource = Gfx.NormalSource;
	const FString Root = CacheRoot;
	TextureTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Source, Name, Key, bMaterials, bNormalTest, bNormalBc5, NormalSource, Root]() -> TSharedPtr<FNpcTexture>
	{
		TSharedPtr<FNpcTexture> Data = MakeShared<FNpcTexture>();
		FString Error;
		if (!MwLoadTexture(*Source, Name, Data->Loaded, Error))
		{
			UE_LOG(LogMw, Warning, TEXT("npc build: texture %s: %s"), *Name, *Error);
			return nullptr;
		}
		if (bMaterials)
		{
			bool bCached = false;
			MwNormalForTexture(Source.Get(), Name, Data->Loaded, Root, Key, bNormalTest, bNormalBc5, NormalSource, Data->Normal, Data->NormalBc5, bCached);
		}
		return Data;
	}));
}

bool UMwNpcBuilder::BuildOneTexture(FStepInfo& Info)
{
	for (auto It = TextureTasks.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsCompleted())
		{
			continue;
		}
		const FString Key = It.Key();
		const TSharedPtr<FNpcTexture> Data = It.Value().GetResult();
		It.RemoveCurrent();
		UTexture2D* Texture = nullptr;
		const FMwLoadedTexture* Loaded = Data.IsValid() ? &Data->Loaded : nullptr;
		if (Loaded)
		{
			// The texture of a body is read again by every NPC that wears it: built once and kept here. One per
			// frame, because making it is also work the render thread has to do for it.
			Texture = Loaded->Format != PF_Unknown
				? FMwTextureBuilder::BuildCompressed(Loaded->Format, Loaded->Blocks, TEXT("npcs/") + Key)
				: FMwTextureBuilder::Build(Loaded->Image, TEXT("npcs/") + Key);
			if (Texture)
			{
				Textures.Add(Key, Texture);
				TextureInfos.Add(Key, Loaded->Info);
				++Info.Textures;
				UTexture2D* Normal = Data->NormalBc5.Num() > 0
					? FMwTextureBuilder::BuildCompressed(PF_BC5, Data->NormalBc5, TEXT("npcs/N_") + Key)
					: Data->Normal.Mips.Num() > 0 ? FMwTextureBuilder::BuildLinear(Data->Normal, TEXT("npcs/N_") + Key) : nullptr;
				if (Normal)
				{
					NormalTextures.Add(Key, Normal);
				}
			}
		}
		if (!Texture)
		{
			FailedTextures.Add(Key);
		}
		return true;
	}
	return false;
}

bool UMwNpcBuilder::BuildOneMesh(FStepInfo& Info)
{
	for (const TSharedPtr<FMwNpcBuild>& Build : Builds)
	{
		if (Build->Phase != FMwNpcBuild::EPhase::Mesh)
		{
			continue;
		}
		FString Error;
		const double Start = FPlatformTime::Seconds();
		UObject* Outer = Build->Outer.Get();
		// The shapes of a body that draw with the same material are joined into one section before the mesh is built
		// (runtime step 18: Fargoth is 27 shapes, and 100 copies of him are about 2700 draws on the render thread).
		// The sections of Build->Skinned stay the sections of the built mesh, so the materials of FinishMaterials
		// still go with them.
		const int32 SectionsFrom = FMwSkeletalMeshBuilder::MergeSectionsByMaterial(Build->Skinned);
		USkeletalMesh* Mesh = FMwSkeletalMeshBuilder::Build(Outer ? Outer : GetTransientPackage(), Build->Skinned, Error);
		const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
		LastMeshMs = FMath::Max(LastMeshMs, Ms);
		if (!Mesh)
		{
			Fail(Build, Error);
			return true;
		}
		TSharedPtr<FMwNpcModel> Model = MakeShared<FMwNpcModel>();
		Model->Key = Build->Key;
		Model->Skeleton = Build->Skeleton;
		Model->Parts = Build->PartsPlaced;
		Model->bCreature = Build->bCreature;
		Model->ActorBox = Build->ActorBox;
		Model->SkinMs = Build->SkinMs;
		Model->MeshMs = Ms;
		Model->Mesh = Mesh;
		for (const FMwSkinnedSection& Section : Build->Skinned.Sections)
		{
			Model->Vertices += Section.Positions.Num();
		}
		Model->Bones = Build->Skinned.Bones.Num();
		Model->Sections = Build->Skinned.Sections.Num();
		Model->SectionsFrom = SectionsFrom;
		Model->Anim = Build->Anim;
		Model->AnimBinding = MoveTemp(Build->AnimBinding);
		Model->Worn = Build->Worn;
		Model->PartList = FString::Join(Build->PartList, TEXT(","));
		Meshes.Add(Mesh);
		Build->Model = Model;
		Build->Phase = FMwNpcBuild::EPhase::Materials;
		++Info.Meshes;
		return true;
	}
	return false;
}

bool UMwNpcBuilder::FinishMaterials(const TSharedPtr<FMwNpcBuild>& Build, FStepInfo& Info)
{
	bool bWaiting = false;
	for (const FString& Key : Build->TextureKeys)
	{
		if (Textures.Contains(Key) || FailedTextures.Contains(Key))
		{
			continue;
		}
		// The texture went with the last model that named it while this build waited (Release -> ReleaseKeys, runtime
		// step 19 portion 6): no other code would read it again, so the build would wait forever. Start its task here.
		// A task always ends in Textures or in FailedTextures (BuildOneTexture), so the wait cannot outlive the task.
		StartTextureTask(Build, Key);
		bWaiting = true;
	}
	if (bWaiting)
	{
		return false;
	}
	const double Start = FPlatformTime::Seconds();
	for (const FMwSkinnedSection& Section : Build->Skinned.Sections)
	{
		const FMwSlotDesc* Desc = Build->Slots.Find(Section.Slot);
		FString InstanceKey;
		UMaterialInterface* Material = Desc ? MaterialFor(*Desc, InstanceKey) : Library.Neutral();
		Build->Model->Materials.Add(Material);
		if (!InstanceKey.IsEmpty())
		{
			Build->Model->InstanceKeys.AddUnique(InstanceKey);
		}
		++Info.Materials;
	}
	// What the model holds by key: the textures its slots draw with and the NIFs its skeleton and parts were read
	// from. The counts are what lets them go when the last model that names one goes (runtime step 19, portion 6).
	for (const FString& Key : Build->TextureKeys)
	{
		Build->Model->TextureKeys.Add(Key);
	}
	Build->Model->NifPaths.Add(Build->Skeleton);
	for (const MwBodies::FPart& Part : Build->Parts)
	{
		Build->Model->NifPaths.Add(Part.Model);
	}
	Build->Model->MaterialMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	Models.Add(Build->Key, Build->Model);
	UseKeys(Build->Model);
	RebuildMaterials();
	UE_LOG(LogMw, Display,
		TEXT("npc build npc=%s %s=%s parts=%d bones=%d sections_from=%d sections=%d vertices=%d box=%s shape=%s worn=%s ms_skin=%.1f ms_mesh=%.1f ms_materials=%.1f"),
		*Build->NpcId, Build->bCreature ? TEXT("model") : TEXT("skeleton"), *Build->Model->Skeleton, Build->Model->Parts,
		Build->Model->Bones, Build->Model->SectionsFrom, Build->Model->Sections, Build->Model->Vertices,
		*FString::Printf(TEXT("%.0f,%.0f,%.0f"), Build->Model->ActorBox.HalfUe.X, Build->Model->ActorBox.HalfUe.Y,
			Build->Model->ActorBox.HalfUe.Z),
		MwActorBoxRules::ShapeName(Build->Model->ActorBox.Shape),
		Build->Worn.IsEmpty() ? TEXT("none") : *Build->Worn,
		Build->Model->SkinMs, Build->Model->MeshMs, Build->Model->MaterialMs);
	if (!Build->bCreature && !Build->PartList.IsEmpty())
	{
		// What the person is drawn with: the parts of its clothes over the skin of its race, in the order of the part
		// types, and the parts its clothes hide (runtime step 19). mw.npcs and mw.npc_shot name them per actor.
		UE_LOG(LogMw, Display, TEXT("npc parts npc=%s worn=%s hidden=%s parts=%s"), *Build->NpcId,
			Build->Worn.IsEmpty() ? TEXT("none") : *Build->Worn,
			Build->Hidden.IsEmpty() ? TEXT("none") : *FString::Join(Build->Hidden, TEXT(",")),
			*FString::Join(Build->PartList, TEXT(",")));
	}
	// The build is over: what the loader asks about is the model and, later, the failure of the key.
	for (int32 Index = 0; Index < Builds.Num(); ++Index)
	{
		if (Builds[Index] == Build)
		{
			Builds.RemoveAt(Index);
			break;
		}
	}
	BuildsByKey.Remove(Build->Key);
	Build->Phase = FMwNpcBuild::EPhase::Done;	// nothing of the build itself is used again
	return true;
}

void UMwNpcBuilder::FinishMaterialsPass(double BudgetMs, FStepInfo& Info)
{
	const double Start = FPlatformTime::Seconds();
	while ((FPlatformTime::Seconds() - Start) * 1000.0 < BudgetMs)
	{
		TSharedPtr<FMwNpcBuild> Next;
		for (const TSharedPtr<FMwNpcBuild>& Build : Builds)
		{
			if (Build->Phase == FMwNpcBuild::EPhase::Materials)
			{
				Next = Build;
				break;
			}
		}
		if (!Next || !FinishMaterials(Next, Info))
		{
			return;
		}
	}
}

double UMwNpcBuilder::Step(double BudgetMs, FStepInfo& Info, int32 MaxMeshes, int32 MaxTextures, int32 MaxSkinning)
{
	const double Start = FPlatformTime::Seconds();
	// Whether one more mesh or texture of this frame still fits its budget: with a limit of 0 or less there is no
	// count, only the budget.
	auto Fits = [Start, BudgetMs](int32 Done, int32 Max) { return Max > 0 ? Done < Max : (FPlatformTime::Seconds() - Start) * 1000.0 < BudgetMs; };
	// The data of the people whose parts were placed on the workers, and the next people onto those workers: neither
	// costs the game thread more than the pointers it moves.
	FinishSkinning();
	StartSkinning(MaxSkinning);
	// The skeletal meshes of the people, and only when the rest of the budget is expected to cover what a mesh has
	// cost so far: a build that starts near the end of the budget is what runs past it. A mesh is still built when
	// nothing has been built for a while, however costly meshes are, so a costly set of parts cannot stop the queue.
	for (int32 Built = 0; Fits(Built, MaxMeshes); ++Built)
	{
		if (BudgetMs - (FPlatformTime::Seconds() - Start) * 1000.0 < LastMeshMs && ++MeshStarved <= 8)
		{
			break;
		}
		if (!BuildOneMesh(Info))
		{
			break;
		}
		MeshStarved = 0;
	}
	// The textures of the people: the static path does them one per frame for the same reason, and a blocking load
	// does as many as its budget covers.
	for (int32 Built = 0; Fits(Built, MaxTextures); ++Built)
	{
		if (!BuildOneTexture(Info))
		{
			break;
		}
	}
	// The instances of the meshes that are ready: cheap each, but every new one is a shader map the render thread
	// has to know, so they stop at the budget too.
	FinishMaterialsPass(BudgetMs - (FPlatformTime::Seconds() - Start) * 1000.0, Info);
	return (FPlatformTime::Seconds() - Start) * 1000.0;
}

UMaterialInterface* UMwNpcBuilder::MaterialFor(const FMwSlotDesc& Desc, FString& OutKey)
{
	OutKey.Empty();
	const FString TextureKey = Desc.Texture.IsEmpty() ? FString() : MwTextureKey(Desc.Texture);
	UTexture2D* Texture = TextureKey.IsEmpty() ? nullptr : Textures.FindRef(TextureKey).Get();
	if (!Texture)
	{
		// No texture to draw with: the neutral material. The texture itself is built by BuildOneTexture, and a
		// texture that was not found is remembered, so this stays the answer for that slot.
		return Library.Neutral();
	}
	const FMwTextureInfo Info = TextureInfos.FindRef(TextureKey);
	const EMwAlpha Mode = MwAlphaMode(Desc.Alpha, Info);
	OutKey = MwInstanceKey(TextureKey, Mode, Desc.bVertexColors);
	// The remaster surface of runtime step 33 (M3c) when the texture has a normal map, as the static meshes have it.
	UTexture2D* Normal = NormalTextures.FindRef(TextureKey).Get();
	if (Normal && Library.HasPbr(Mode))
	{
		FMwMaterialRule Rule = MwMaterialRuleOf(TextureKey, false);
		const MwGfx::FSettings Gfx = MwGfx::Current();
		Rule.NormalStrength *= Gfx.NormalGain;
		if (!Gfx.bMaterialShading)
		{
			Rule.RoughBase = 0.85f;
			Rule.RoughRange = 0.f;
			Rule.Specular = 0.2f;
		}
		Rule.RoughRange *= Gfx.RoughSign;
		if (UMaterialInterface* Pbr = Library.FindOrCreatePbr(OutKey + TEXT("_pbr"), Mode, Desc.bVertexColors, Texture, Normal, Rule))
		{
			OutKey += TEXT("_pbr");
			return Pbr;
		}
	}
	UMaterialInterface* Material = Library.FindOrCreate(OutKey, Mode, Desc.bVertexColors, Texture);
	return Material ? Material : Library.Neutral();
}

void UMwNpcBuilder::UseKeys(const TSharedPtr<FMwNpcModel>& Model)
{
	for (const FString& Key : Model->TextureKeys)
	{
		++TextureUsers.FindOrAdd(Key);
	}
	for (const FString& Key : Model->InstanceKeys)
	{
		++InstanceUsers.FindOrAdd(Key);
	}
	for (const FString& Key : Model->NifPaths)
	{
		++NifUsers.FindOrAdd(Key);
	}
}

void UMwNpcBuilder::ReleaseKeys(const TSharedPtr<FMwNpcModel>& Model)
{
	// True when this was the last model naming the key: what the builder keeps for it goes with it.
	auto Last = [](TMap<FString, int32>& Users, const FString& Key) -> bool
	{
		int32* Found = Users.Find(Key);
		if (!Found)
		{
			return false;
		}
		if (--(*Found) > 0)
		{
			return false;
		}
		Users.Remove(Key);
		return true;
	};
	for (const FString& Key : Model->TextureKeys)
	{
		if (Last(TextureUsers, Key))
		{
			Textures.Remove(Key);
			NormalTextures.Remove(Key);
			TextureInfos.Remove(Key);
			FailedTextures.Remove(Key);
		}
	}
	for (const FString& Key : Model->InstanceKeys)
	{
		if (Last(InstanceUsers, Key))
		{
			Library.Drop(Key);
		}
	}
	for (const FString& Key : Model->NifPaths)
	{
		Last(NifUsers, Key);
	}
}

void UMwNpcBuilder::RebuildMaterials()
{
	Materials.Reset();
	for (const TPair<FString, TSharedPtr<FMwNpcModel>>& Pair : Models)
	{
		for (const TObjectPtr<UMaterialInterface>& Material : Pair.Value->Materials)
		{
			Materials.AddUnique(Material);
		}
	}
}

int32 UMwNpcBuilder::PlaceParts(const FMwNif& Skeleton, TConstArrayView<FPartEntry> Entries, FMwSkinnedMesh& Out,
	TMap<FName, FMwSlotDesc>& Slots, FString& Error)
{
	TArray<FMwSkinnedPart> Placed;
	Placed.Reserve(Entries.Num());
	for (const FPartEntry& Entry : Entries)
	{
		Placed.Add(Entry.Part);
	}
	if (MwPartsToSkinned(Skeleton, Placed, Out, Slots, Error))
	{
		return Placed.Num();
	}
	const FString Whole = Error;
	TArray<FMwSkinnedPart> Kept;
	for (const FPartEntry& Entry : Entries)
	{
		FMwSkinnedMesh One;
		TMap<FName, FMwSlotDesc> OneSlots;
		FString OneError;
		if (!MwPartsToSkinned(Skeleton, TConstArrayView<FMwSkinnedPart>(&Entry.Part, 1), One, OneSlots, OneError))
		{
			UE_LOG(LogMw, Warning, TEXT("npc build: part %s: %s"), *Entry.Name, *OneError);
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

void UMwNpcBuilder::DropSkinTask(const FMwNpcBuild* Build)
{
	for (int32 Index = SkinTasks.Num() - 1; Index >= 0; --Index)
	{
		if (SkinTasks[Index].Build.Get() == Build)
		{
			// The worker keeps its own copies of everything it reads and finishes harmlessly; nothing of the build
			// is read from it.
			SkinTasks.RemoveAtSwap(Index);
			return;
		}
	}
}

void UMwNpcBuilder::Fail(const TSharedPtr<FMwNpcBuild>& Build, const FString& Why)
{
	UE_LOG(LogMw, Warning, TEXT("npc build %s: %s"), *Build->NpcId, *Why);
	FailedByKey.Add(Build->Key, Why);
	for (int32 Index = 0; Index < Builds.Num(); ++Index)
	{
		if (Builds[Index] == Build)
		{
			Builds.RemoveAt(Index);
			break;
		}
	}
	BuildsByKey.Remove(Build->Key);
	DropSkinTask(Build.Get());
	Build->Phase = FMwNpcBuild::EPhase::Failed;
}

void UMwNpcBuilder::Release(const FString& Key)
{
	const TSharedPtr<FMwNpcModel>* Found = Models.Find(Key);
	if (!Found)
	{
		return;
	}
	const TSharedPtr<FMwNpcModel> Model = *Found;
	Models.Remove(Key);
	if (IsValid(Model->Mesh))
	{
		Meshes.Remove(Model->Mesh);
	}
	// The textures, the material instances and the NIFs no other model names go with it; the ones another person
	// still wears stay (runtime step 19, portion 6).
	ReleaseKeys(Model);
	RebuildMaterials();
	SweepNifs();
	// The person may be asked for again by another cell: the build starts over, its textures and NIFs are read again.
	FailedByKey.Remove(Key);
}

void UMwNpcBuilder::SweepNifs()
{
	// A worker skins with raw pointers into the NIF cache: while one runs, nothing of it is dropped.
	if (!Nifs.IsValid() || !SkinTasks.IsEmpty())
	{
		return;
	}
	TSet<FString> Live;
	for (const TPair<FString, TSharedPtr<FMwNpcModel>>& Pair : Models)
	{
		Live.Append(Pair.Value->NifPaths);
	}
	// A build that has not skinned yet reads the same NIFs: dropping them would only make the worker parse them
	// again (runtime step 19, portion 7: what a pending build names is not free).
	for (const TSharedPtr<FMwNpcBuild>& Build : Builds)
	{
		Live.Add(Build->Skeleton);
		for (const MwBodies::FPart& Part : Build->Parts)
		{
			Live.Add(Part.Model);
		}
	}
	Nifs->Sweep(Live);
}

void UMwNpcBuilder::Sweep(const TSet<FString>& Live)
{
	TArray<FString> Gone;
	for (const TPair<FString, TSharedPtr<FMwNpcModel>>& Pair : Models)
	{
		if (!Live.Contains(Pair.Key))
		{
			Gone.Add(Pair.Key);
		}
	}
	for (const FString& Key : Gone)
	{
		Release(Key);
	}
}

void UMwNpcBuilder::SweepBuilds(const TSet<FString>& Live)
{
	// A person whose cell is gone has nobody waiting for its model. The build goes; the worker that skins holds
	// its own copies of everything it reads, so a build dropped mid-task harms nothing.
	TArray<TSharedPtr<FMwNpcBuild>> Gone;
	for (const TSharedPtr<FMwNpcBuild>& Build : Builds)
	{
		if (!Live.Contains(Build->Key))
		{
			Gone.Add(Build);
		}
	}
	for (const TSharedPtr<FMwNpcBuild>& Build : Gone)
	{
		for (int32 Index = 0; Index < Builds.Num(); ++Index)
		{
			if (Builds[Index] == Build)
			{
				Builds.RemoveAt(Index);
				break;
			}
		}
		BuildsByKey.Remove(Build->Key);
		DropSkinTask(Build.Get());
		Build->Phase = FMwNpcBuild::EPhase::Failed;
	}
}

int32 UMwNpcBuilder::NumNifs() const
{
	return Nifs.IsValid() ? Nifs->NumParsed() : 0;
}

int64 UMwNpcBuilder::TextureBytes() const
{
	int64 Bytes = 0;
	for (const TPair<FString, TObjectPtr<UTexture2D>>& Pair : Textures)
	{
		Bytes += FMwTextureBuilder::PlatformBytes(Pair.Value);
	}
	for (const TPair<FString, TObjectPtr<UTexture2D>>& Pair : NormalTextures)
	{
		Bytes += FMwTextureBuilder::PlatformBytes(Pair.Value);
	}
	return Bytes;
}

int32 UMwNpcBuilder::ModelVertices() const
{
	int32 Verts = 0;
	for (const TPair<FString, TSharedPtr<FMwNpcModel>>& Pair : Models)
	{
		Verts += Pair.Value->Vertices;
	}
	return Verts;
}

FString UMwNpcBuilder::LiveString() const
{
	return FString::Printf(TEXT("npc_models=%d npc_tex=%d npc_tex_mb=%.0f npc_mats=%d npc_inst=%d npc_meshes=%d npc_verts=%d "
		"npc_nifs=%d npc_nif_mb=%.0f npc_builds=%d npc_skin=%d npc_tex_tasks=%d npc_failed=%d npc_bad_nifs=%d"),
		Models.Num(), Textures.Num(), TextureBytes() / (1024.0 * 1024.0), Materials.Num(), Library.NumInstances(),
		Meshes.Num(), ModelVertices(),
		NumNifs(), Nifs.IsValid() ? Nifs->ParsedBytes() / (1024.0 * 1024.0) : 0.0,
		Builds.Num(), SkinTasks.Num(), TextureTasks.Num(), FailedByKey.Num(), Nifs.IsValid() ? Nifs->NumBad() : 0);
}
